#include "arena.hpp"
#include "ast.hpp"
#include "cli_io.hpp"
#include "font.hpp"
#include "layout.hpp"
#include "parse.hpp"
#include "render.hpp"
#include "repl.hpp"
#include "terminal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <numeric>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{

void print_usage(const char* argv0)
{
    std::fprintf(stderr,
                 "Usage: %s [options] [expression]\n"
                 "       %s [options] -- <expression that starts with '-'>\n"
                 "\n"
                 "Options:\n"
                 "  -o, --output <path>        Output .png or .svg path\n"
                 "  -i, --interactive          Start Helix-style interactive REPL\n"
                 "  -l, --latex                Parse input as LaTeX math subset\n"
                 "  -s, --size <px>            Font size in px (default: 64)\n"
                 "      --sizes <a,b,c>        Render multiple size levels in one GPU batch\n"
                 "  -b, --backend <mode>       vulkan | cpu | svg (default: by file name, vulkan if available)\n"
                 "      --font <path>          TrueType (.ttf) math font path (overrides FEX_FONT/default)\n"
                 "      --fg <#RRGGBB[AA]>     Foreground color (default: #111111FF)\n"
                 "      --bg <#RRGGBB[AA]>     Background color (default: #FFFFFFFF)\n"
                 "      --dark                 White text on #18181BFF\n"
                 "      --transparent          Transparent background (#00000000)\n"
                 "      --pad <px>             Padding in px (default: 16)\n"
                 "      --inline               Use inline Text style instead of Display\n"
                 "      --dump-ast             Print parsed AST to stdout\n"
                 "      --bench [N]            Run timing benchmark\n"
                 "      --validate             Enable Vulkan validation layers\n"
                 "  -h, --help                 Show this help\n",
                 argv0, argv0);
}

constexpr std::string_view kLongOptions[] = {
    "--output", "--interactive", "--latex", "--size",   "--sizes",    "--backend", "--font",     "--fg",   "--bg",
    "--dark",   "--transparent", "--pad",   "--inline", "--dump-ast", "--bench",   "--validate", "--help",
};

[[noreturn]] void fail(const std::string& message)
{
    std::fprintf(stderr, "fex: %s\n", message.c_str());
    std::exit(1);
}

// Number of inserted, removed and replaced characters between two words.
size_t edit_distance(std::string_view a, std::string_view b)
{
    std::vector<size_t> row(b.size() + 1);
    std::iota(row.begin(), row.end(), size_t{0});
    for (size_t i = 1; i <= a.size(); ++i)
    {
        size_t diagonal = std::exchange(row[0], i);
        for (size_t j = 1; j <= b.size(); ++j)
        {
            const size_t replaced = diagonal + (a[i - 1] == b[j - 1] ? 0 : 1);
            diagonal = std::exchange(row[j], std::min({row[j] + 1, row[j - 1] + 1, replaced}));
        }
    }
    return row.back();
}

// The option that `arg` is probably meant to be: "--out", "--ouptut" and "-output" are --output. Empty if none.
std::string_view similar_option(std::string_view arg)
{
    const std::string_view word = arg.substr(std::min(arg.find_first_not_of('-'), arg.size()));
    if (word.size() < 3 || word.find_first_not_of("abcdefghijklmnopqrstuvwxyz-") != std::string_view::npos)
    {
        return {}; // more likely math: -x^2
    }
    const std::string name = "--" + std::string(word);
    const size_t max_typos = word.size() < 5 ? 1 : 2;
    for (const std::string_view option : kLongOptions)
    {
        if (option.starts_with(name) || edit_distance(option, name) <= max_typos)
        {
            return option;
        }
    }
    return {};
}

[[noreturn]] void fail_unknown_option(const std::string& arg)
{
    const std::string_view similar = similar_option(arg);
    if (!similar.empty())
    {
        fail("unknown option '" + arg + "', did you mean " + std::string(similar) + "?");
    }
    fail("unknown option '" + arg +
         "', see --help. An equation that starts with '-' goes after '--': fex -o out.png -- '" + arg + "'");
}

bool is_file_name(std::string_view arg)
{
    return fex::cli::ends_with_ci(arg, ".png") || fex::cli::ends_with_ci(arg, ".svg") ||
           fex::cli::has_unsupported_extension(arg);
}

float parse_number(std::string_view option, const char* value, bool allow_zero)
{
    char* end = nullptr;
    const float number = std::strtof(value, &end);
    if (end == value || *end != '\0' || !std::isfinite(number) || number < 0.0f || (number == 0.0f && !allow_zero))
    {
        fail(std::string(option) + " needs a " + (allow_zero ? "number" : "positive number") + " in px, not '" + value +
             "'");
    }
    return number;
}

// Shows the equation with a marker below the error.
void print_parse_error(const std::string& expr, const fex::ParseResult& result, bool latex)
{
    std::fprintf(stderr, "fex: %s\n", result.error_message.c_str());
    if (expr.find('\n') == std::string::npos)
    {
        const auto end = expr.begin() + static_cast<std::ptrdiff_t>(std::min(result.error_offset, expr.size()));
        const auto column = std::count_if(expr.begin(), end,
                                          [](char c)
                                          {
                                              return (c & 0xC0) != 0x80; // counts UTF-8 characters
                                          });
        std::fprintf(stderr, "  %s\n  %*s^\n", expr.c_str(), static_cast<int>(column), "");
    }
    if (!latex && expr.find('\\') != std::string::npos)
    {
        std::fprintf(stderr, "This looks like LaTeX, which needs the option -l.\n");
    }
}

} // namespace

int main(int argc, char** argv)
{
    std::string expr;
    std::string output_path;
    std::string backend;
    std::string font_path;
    bool use_latex = false;
    bool interactive = false;
    bool dump_ast = false;
    bool inline_style = false;
    bool bench = false;
    bool validate = false;
    int bench_n = 1000;
    std::vector<float> sizes;
    fex::RenderOptions ropt;

    bool options_ended = false;
    auto add_to_expr = [&](std::string_view part)
    {
        if (!expr.empty())
        {
            expr += ' ';
        }
        expr += part;
    };

    for (int i = 1; i < argc; ++i)
    {
        const std::string_view arg = argv[i];
        if (options_ended)
        {
            add_to_expr(arg);
            continue;
        }
        auto need_val = [&]() -> const char*
        {
            if (i + 1 >= argc)
            {
                fail(std::string(arg) + " needs a value");
            }
            const std::string_view next = argv[i + 1];
            if (next.size() > 1 && next[0] == '-' && (next[1] < '0' || next[1] > '9') && next[1] != '.')
            {
                fail(std::string(arg) + " needs a value, but is followed by '" + argv[i + 1] + "'");
            }
            return argv[++i];
        };

        if (arg == "-h" || arg == "--help")
        {
            print_usage(argv[0]);
            return 0;
        }
        else if (arg == "-o" || arg == "--output")
        {
            output_path = need_val();
        }
        else if (arg == "-i" || arg == "--interactive")
        {
            interactive = true;
        }
        else if (arg == "-l" || arg == "--latex")
        {
            use_latex = true;
        }
        else if (arg == "-s" || arg == "--size")
        {
            ropt.font_size_px = parse_number(arg, need_val(), /*allow_zero=*/false);
        }
        else if (arg == "--sizes")
        {
            const std::string list = need_val();
            sizes = fex::cli::parse_sizes_list(list);
            if (sizes.empty())
            {
                fail("--sizes needs positive numbers like 32,64,128, not '" + list + "'");
            }
        }
        else if (arg == "-b" || arg == "--backend")
        {
            backend = need_val();
        }
        else if (arg == "--font")
        {
            font_path = need_val();
        }
        else if (arg == "--fg" || arg == "--bg")
        {
            const std::string v = need_val();
            fex::ColorRGBA& dst = (arg == "--fg") ? ropt.fg : ropt.bg;
            if (!fex::ColorRGBA::parse_hex(v, dst))
            {
                fail(std::string(arg) + " needs a color like #RRGGBB or #RRGGBBAA, not '" + v + "'");
            }
        }
        else if (arg == "--dark")
        {
            ropt.fg = {0xF4, 0xF4, 0xF5, 0xFF};
            ropt.bg = {0x18, 0x18, 0x1B, 0xFF};
        }
        else if (arg == "--transparent")
        {
            ropt.bg = {0x00, 0x00, 0x00, 0x00};
        }
        else if (arg == "--pad")
        {
            ropt.padding_px = parse_number(arg, need_val(), /*allow_zero=*/true);
        }
        else if (arg == "--inline")
        {
            inline_style = true;
        }
        else if (arg == "--dump-ast")
        {
            dump_ast = true;
        }
        else if (arg == "--bench")
        {
            bench = true;
            if (i + 1 < argc)
            {
                char* end = nullptr;
                long n = std::strtol(argv[i + 1], &end, 10);
                if (end != argv[i + 1] && *end == '\0' && n > 0)
                {
                    bench_n = static_cast<int>(n);
                    ++i;
                }
            }
        }
        else if (arg == "--validate")
        {
            validate = true;
        }
        else if (arg == "-")
        {
            std::ostringstream ss;
            ss << std::cin.rdbuf();
            expr = ss.str();
        }
        else if (arg == "--")
        {
            options_ended = true;
        }
        // After the start of an equation, "-y" may belong to it: fex x -y
        else if (arg.starts_with('-') && (expr.empty() || arg.starts_with("--") || !similar_option(arg).empty()))
        {
            fail_unknown_option(argv[i]);
        }
        else if (is_file_name(arg))
        {
            fail("'" + std::string(arg) + "' looks like a file name, did you mean -o " + std::string(arg) + "?");
        }
        else
        {
            add_to_expr(arg);
        }
    }

    if (expr.empty() && !interactive && !term::is_tty_in())
    {
        std::ostringstream ss;
        ss << std::cin.rdbuf();
        expr = ss.str();
    }
    while (!expr.empty() && (expr.back() == '\n' || expr.back() == '\r'))
    {
        expr.pop_back();
    }

    if (expr.empty() && !interactive && (!output_path.empty() || !term::is_tty_in()))
    {
        fail("no equation given, for example: fex 'x^2 + 1' -o out.png");
    }

    if (interactive || (expr.empty() && term::is_tty_in()))
    {
        fex::MathFont font;
        std::string err;
        if (!fex::cli::load_font_or_default(font_path, font, &err))
        {
            std::fprintf(stderr, "fex: %s\n", err.c_str());
            return 1;
        }
        fex::cli::ReplOptions r_opt;
        r_opt.font_path = font_path;
        r_opt.backend = backend;
        r_opt.latex = use_latex;
        r_opt.inline_style = inline_style;
        r_opt.validate = validate;
        r_opt.render = ropt;
        return fex::cli::run_repl(font, std::move(r_opt));
    }

    fex::Arena arena;
    fex::ParseResult pr = use_latex ? fex::parse_latex(expr, arena) : fex::parse_fex(expr, arena);
    if (!pr.ok)
    {
        print_parse_error(expr, pr, use_latex);
        return 1;
    }

    if (dump_ast)
    {
        std::printf("%s\n", fex::dump_ast(pr.root).c_str());
        if (output_path.empty() && !bench)
        {
            return 0;
        }
    }

    fex::MathFont font;
    std::string err;
    if (!fex::cli::load_font_or_default(font_path, font, &err))
    {
        std::fprintf(stderr, "fex: %s\n", err.c_str());
        return 1;
    }

    fex::LayoutOptions lopt;
    lopt.base_style = inline_style ? fex::MathStyle::Text : fex::MathStyle::Display;
    lopt.default_color = ropt.fg.pack();
    const fex::DrawList dl = fex::layout_equation(pr.root, font, lopt);

    if (bench)
    {
#ifdef FEX_WITH_VULKAN
        fex::cli::run_equation_benchmark(expr, use_latex, font, lopt, ropt, dl, bench_n, nullptr, validate);
#else
        fex::cli::run_equation_benchmark(expr, use_latex, font, lopt, ropt, dl, bench_n);
#endif
        if (output_path.empty())
        {
            return 0;
        }
    }

    const bool svg_stdout = output_path.empty() && (backend == "svg");
    if (svg_stdout)
    {
        const std::string svg = fex::export_svg(dl, font, ropt);
        std::fwrite(svg.data(), 1, svg.size(), stdout);
        return 0;
    }

    if (output_path.empty())
    {
        fail("no output file given, add for example: -o out.png");
    }

#ifdef FEX_WITH_VULKAN
    const auto saved = fex::cli::save_equation_outputs(dl, font, backend, output_path, sizes, ropt, nullptr, validate);
#else
    const auto saved = fex::cli::save_equation_outputs(dl, font, backend, output_path, sizes, ropt);
#endif
    if (!saved.ok)
    {
        std::fprintf(stderr, "fex: %s\n", saved.error.c_str());
        return 1;
    }
    return 0;
}
