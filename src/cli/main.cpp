#include "arena.hpp"
#include "ast.hpp"
#include "cli_io.hpp"
#include "font.hpp"
#include "layout.hpp"
#include "parse.hpp"
#include "render.hpp"
#include "repl.hpp"
#include "terminal.hpp"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <unistd.h>
#include <vector>

namespace
{

void print_usage(const char* argv0)
{
    std::fprintf(stderr,
                 "Usage: %s [options] [expression]\n"
                 "\n"
                 "Options:\n"
                 "  -o, --output <path>        Output .png or .svg path\n"
                 "  -i, --interactive          Start Helix-style interactive REPL\n"
                 "  -l, --latex                Parse input as LaTeX math subset\n"
                 "  -s, --size <px>            Font size in px (default: 64)\n"
                 "      --sizes <a,b,c>        Render multiple size levels in one GPU batch\n"
                 "  -b, --backend <mode>       vulkan | cpu | svg\n"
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
                 argv0);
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

    for (int i = 1; i < argc; ++i)
    {
        const std::string_view arg = argv[i];
        auto need_val = [&](const char* opt) -> const char*
        {
            if (i + 1 >= argc)
            {
                std::fprintf(stderr, "fex: missing value for %s\n", opt);
                std::exit(1);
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
            output_path = need_val("--output");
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
            ropt.font_size_px = std::strtof(need_val("--size"), nullptr);
        }
        else if (arg == "--sizes")
        {
            sizes = fex::cli::parse_sizes_list(need_val("--sizes"));
            if (sizes.empty())
            {
                std::fprintf(stderr, "fex: invalid --sizes list\n");
                return 1;
            }
        }
        else if (arg == "-b" || arg == "--backend")
        {
            backend = need_val("--backend");
        }
        else if (arg == "--font")
        {
            font_path = need_val("--font");
        }
        else if (arg == "--fg")
        {
            const char* v = need_val("--fg");
            if (!fex::ColorRGBA::parse_hex(v, ropt.fg))
            {
                std::fprintf(stderr, "fex: invalid hex color '%s'\n", v);
                return 1;
            }
        }
        else if (arg == "--bg")
        {
            const char* v = need_val("--bg");
            if (!fex::ColorRGBA::parse_hex(v, ropt.bg))
            {
                std::fprintf(stderr, "fex: invalid hex color '%s'\n", v);
                return 1;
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
            ropt.padding_px = std::strtof(need_val("--pad"), nullptr);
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
        else if (!arg.empty() && arg[0] == '-' && expr.empty())
        {
            std::fprintf(stderr, "fex: unknown option '%s'\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        }
        else
        {
            if (!expr.empty())
            {
                expr += ' ';
            }
            expr += arg;
        }
    }

    if (expr.empty() && !interactive && !isatty(STDIN_FILENO))
    {
        std::ostringstream ss;
        ss << std::cin.rdbuf();
        expr = ss.str();
    }
    while (!expr.empty() && (expr.back() == '\n' || expr.back() == '\r'))
    {
        expr.pop_back();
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

    if (expr.empty())
    {
        print_usage(argv[0]);
        return 1;
    }

    fex::Arena arena;
    fex::ParseResult pr = use_latex ? fex::parse_latex(expr, arena) : fex::parse_fex(expr, arena);
    if (!pr.ok)
    {
        std::fprintf(stderr, "fex: parse error at offset %zu: %s\n", pr.error_offset, pr.error_message.c_str());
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
        std::fprintf(stderr, "fex: specify -o <output.png|output.svg> (or --dump-ast / --bench)\n");
        return 1;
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
