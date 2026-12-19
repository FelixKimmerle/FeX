#include "repl.hpp"

#include "arena.hpp"
#include "ast.hpp"
#include "cli_io.hpp"
#include "layout.hpp"
#include "lineedit.hpp"
#include "parse.hpp"
#include "term_preview.hpp"
#include "terminal.hpp"
#ifdef FEX_WITH_VULKAN
#include "vk_renderer.hpp"
#endif

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace fex::cli
{
namespace
{

std::string default_history_path()
{
    if (const char* xdg = std::getenv("XDG_DATA_HOME"))
    {
        if (*xdg)
        {
            return (std::filesystem::path(xdg) / "fex" / "history").string();
        }
    }
    if (const char* home = std::getenv("HOME"))
    {
        if (*home)
        {
            return (std::filesystem::path(home) / ".local" / "share" / "fex" / "history").string();
        }
    }
    return {};
}

std::string trim(std::string_view sv)
{
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n'))
    {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n'))
    {
        sv.remove_suffix(1);
    }
    return std::string(sv);
}

void print_save_result(const SaveResult& res)
{
    if (!res.ok)
    {
        std::printf("error: %s\n", res.error.c_str());
        return;
    }
    for (const auto& f : res.written_files)
    {
        std::printf("wrote %s\n", f.c_str());
    }
}

void print_repl_help()
{
    std::printf("Commands:\n"
                "  :help                      Show this help\n"
                "  :w <path>                  Write last equation (.png or .svg)\n"
                "  :svg <path>                Export last equation as SVG\n"
                "  :sizes <a,b,c> <path>      Render multiple size levels\n"
                "  :fex | :latex              Switch input parser\n"
                "  :size <px>                 Set font size in px\n"
                "  :pad <px>                  Set padding in px\n"
                "  :dark | :light | :transparent   Set color theme\n"
                "  :inline | :display         Toggle inline Text / Display style\n"
                "  :backend <vulkan|cpu|svg>  Switch render backend\n"
                "  :font <path.ttf>           Load another TrueType MATH font\n"
                "  :ast                       Print canonical AST of last equation\n"
                "  :bench [N]                 Benchmark last equation\n"
                "  :q | :quit                 Exit (or Ctrl-D on empty line)\n"
                "\n"
                "Helix keys:\n"
                "  Esc normal mode, i/a/I/A insert, h/l/w/b/e/gh/gl move/select,\n"
                "  mi(/ma(/ms(/md(/mr([/mm brackets, d/c/y/p/P/R edit, u/U undo/redo,\n"
                "  k/j history, Ctrl-k/Ctrl-j prefix history, Tab complete.\n");
}

} // namespace

int run_repl(MathFont& font, ReplOptions opt)
{
    if (opt.backend.empty())
    {
#ifdef FEX_WITH_VULKAN
        opt.backend = "vulkan";
#else
        opt.backend = "cpu";
#endif
    }

    Arena last_arena;
    Arena preview_arena;
    std::string last_expr;
    std::string last_ast;
    DrawList last_dl;
    bool has_last = false;
    bool last_was_latex = opt.latex;

#ifdef FEX_WITH_VULKAN
    VulkanRenderer vk;
#endif

    auto make_layout_opts = [&]() -> LayoutOptions
    {
        LayoutOptions lopt;
        lopt.base_style = opt.inline_style ? MathStyle::Text : MathStyle::Display;
        lopt.default_color = opt.render.fg.pack();
        return lopt;
    };

    auto save_last = [&](const std::string& backend, const std::string& path, std::span<const float> sizes)
    {
#ifdef FEX_WITH_VULKAN
        print_save_result(save_equation_outputs(last_dl, font, backend, path, sizes, opt.render, &vk, opt.validate));
#else
        print_save_result(save_equation_outputs(last_dl, font, backend, path, sizes, opt.render));
#endif
    };

    edit::Callbacks cb;
    cb.highlight = [&](const std::string& line) -> std::vector<std::string>
    {
        return highlight_equation(line, opt.latex);
    };
    cb.preview = [&](const std::string& line) -> std::optional<std::string>
    {
        const std::string trimmed = trim(line);
        if (trimmed.empty() || trimmed[0] == ':')
        {
            return std::nullopt;
        }
        preview_arena.reset();
        const ParseResult pr = opt.latex ? parse_latex(trimmed, preview_arena) : parse_fex(trimmed, preview_arena);
        if (!pr.ok)
        {
            return "error @" + std::to_string(pr.error_offset) + ": " + pr.error_message;
        }
        const DrawList dl = layout_equation(pr.root, font, make_layout_opts());
        const TargetMetricsPx m = compute_target_metrics(dl, opt.render);
        char buf[160];
        std::snprintf(buf, sizeof(buf), "ok · %zu glyphs · %zu rules · %ux%u px", dl.glyphs.size(), dl.rules.size(),
                      m.width, m.height);
        return std::string(buf);
    };
    cb.complete = [&](const std::string& prefix) -> std::vector<std::string>
    {
        return complete_equation(prefix, opt.latex);
    };
    cb.is_function = [&](const std::string& name) -> bool
    {
        return is_callable_name(name, opt.latex);
    };
    cb.commands = {
        "help",        "w",      "svg",     "sizes",   "fex",  "latex", "size",  "pad", "dark", "light",
        "transparent", "inline", "display", "backend", "font", "ast",   "bench", "q",   "quit",
    };
    cb.file_commands = {"w", "svg", "font"};

    edit::LineEditor editor(std::move(cb));
    const std::string hist_path = default_history_path();
    if (!hist_path.empty())
    {
        editor.load_history(hist_path);
    }

    std::printf("FeX interactive (%s, backend=%s, size=%.0fpx) — :help for commands, Esc for Helix mode\n",
                opt.latex ? "latex" : "fex", opt.backend.c_str(), static_cast<double>(opt.render.font_size_px));

    const std::string prompt_insert = "\x1b[32m❯\x1b[0m ";
    const std::string prompt_normal = "\x1b[34m❮\x1b[0m ";

    while (true)
    {
        const auto line_opt = editor.read(prompt_insert, prompt_normal);
        if (!line_opt.has_value())
        {
            break;
        }
        const std::string line = trim(*line_opt);
        if (line.empty())
        {
            continue;
        }

        editor.add_history(line);
        if (!hist_path.empty())
        {
            editor.save_history_line(hist_path, line);
        }

        if (line[0] == ':')
        {
            std::istringstream iss(line.substr(1));
            std::string cmd;
            iss >> cmd;
            std::string rest;
            std::getline(iss, rest);
            rest = trim(rest);

            if (cmd == "q" || cmd == "quit")
            {
                break;
            }
            else if (cmd == "help")
            {
                print_repl_help();
            }
            else if (cmd == "fex")
            {
                opt.latex = false;
                std::printf("parser: fex\n");
            }
            else if (cmd == "latex")
            {
                opt.latex = true;
                std::printf("parser: latex\n");
            }
            else if (cmd == "inline")
            {
                opt.inline_style = true;
                std::printf("style: inline (Text)\n");
            }
            else if (cmd == "display")
            {
                opt.inline_style = false;
                std::printf("style: display\n");
            }
            else if (cmd == "dark")
            {
                opt.render.fg = {0xF4, 0xF4, 0xF5, 0xFF};
                opt.render.bg = {0x18, 0x18, 0x1B, 0xFF};
                std::printf("theme: dark\n");
            }
            else if (cmd == "light")
            {
                opt.render.fg = {0x11, 0x11, 0x11, 0xFF};
                opt.render.bg = {0xFF, 0xFF, 0xFF, 0xFF};
                std::printf("theme: light\n");
            }
            else if (cmd == "transparent")
            {
                opt.render.bg = {0x00, 0x00, 0x00, 0x00};
                std::printf("background: transparent\n");
            }
            else if (cmd == "size")
            {
                const float px = std::strtof(rest.c_str(), nullptr);
                if (px > 0.0f)
                {
                    opt.render.font_size_px = px;
                    std::printf("font size: %.1f px\n", static_cast<double>(px));
                }
                else
                {
                    std::printf("usage: :size <px>\n");
                }
            }
            else if (cmd == "pad")
            {
                const float px = std::strtof(rest.c_str(), nullptr);
                if (px >= 0.0f)
                {
                    opt.render.padding_px = px;
                    std::printf("padding: %.1f px\n", static_cast<double>(px));
                }
                else
                {
                    std::printf("usage: :pad <px>\n");
                }
            }
            else if (cmd == "backend")
            {
                if (rest == "vulkan" || rest == "cpu" || rest == "svg")
                {
                    opt.backend = rest;
                    std::printf("backend: %s\n", opt.backend.c_str());
                }
                else
                {
                    std::printf("usage: :backend <vulkan|cpu|svg>\n");
                }
            }
            else if (cmd == "font")
            {
                if (rest.empty())
                {
                    std::printf("font: %s\n", opt.font_path.c_str());
                }
                else
                {
                    MathFont next_font;
                    std::string err;
                    if (!next_font.load_file(rest, &err))
                    {
                        std::printf("error: %s\n", err.c_str());
                    }
                    else
                    {
#ifdef FEX_WITH_VULKAN
                        vk.shutdown();
#endif
                        font = std::move(next_font);
                        opt.font_path = rest;
                        std::printf("loaded font: %s\n", rest.c_str());
                    }
                }
            }
            else if (cmd == "ast")
            {
                std::printf("%s\n", has_last ? last_ast.c_str() : "no equation yet");
            }
            else if (cmd == "svg")
            {
                if (!has_last)
                {
                    std::printf("no equation yet\n");
                }
                else if (rest.empty())
                {
                    std::printf("usage: :svg <path>\n");
                }
                else
                {
                    save_last("svg", rest, {});
                }
            }
            else if (cmd == "w")
            {
                if (!has_last)
                {
                    std::printf("no equation yet\n");
                }
                else if (rest.empty())
                {
                    std::printf("usage: :w <path>\n");
                }
                else
                {
                    const std::string chosen = ends_with_ci(rest, ".svg") ? "svg" : opt.backend;
                    save_last(chosen, rest, {});
                }
            }
            else if (cmd == "sizes")
            {
                if (!has_last)
                {
                    std::printf("no equation yet\n");
                }
                else
                {
                    std::istringstream ss(rest);
                    std::string sizes_arg;
                    std::string base_path;
                    ss >> sizes_arg >> base_path;
                    const auto sizes = parse_sizes_list(sizes_arg);
                    if (sizes.empty() || base_path.empty())
                    {
                        std::printf("usage: :sizes <a,b,c> <path>\n");
                    }
                    else
                    {
                        save_last(opt.backend, base_path, sizes);
                    }
                }
            }
            else if (cmd == "bench")
            {
                if (!has_last)
                {
                    std::printf("no equation yet\n");
                }
                else
                {
                    int n = 1000;
                    if (!rest.empty())
                    {
                        const long parsed_n = std::strtol(rest.c_str(), nullptr, 10);
                        if (parsed_n > 0)
                        {
                            n = static_cast<int>(parsed_n);
                        }
                    }
#ifdef FEX_WITH_VULKAN
                    run_equation_benchmark(last_expr, last_was_latex, font, make_layout_opts(), opt.render, last_dl, n,
                                           &vk, opt.validate);
#else
                    run_equation_benchmark(last_expr, last_was_latex, font, make_layout_opts(), opt.render, last_dl, n);
#endif
                }
            }
            else
            {
                std::printf("unknown command ':%s' (try :help)\n", cmd.c_str());
            }
            continue;
        }

        // Parse, lay out, and display a Braille preview immediately using the CPU rasterizer.
        last_arena.reset();
        const ParseResult pr = opt.latex ? parse_latex(line, last_arena) : parse_fex(line, last_arena);
        if (!pr.ok)
        {
            std::printf("\x1b[31merror at %zu:\x1b[0m %s\n", pr.error_offset, pr.error_message.c_str());
            continue;
        }

        last_expr = line;
        last_was_latex = opt.latex;
        last_ast = dump_ast(pr.root);
        last_dl = layout_equation(pr.root, font, make_layout_opts());
        has_last = true;

        RenderOptions prev_opt;
        prev_opt.font_size_px = 48.0f;
        prev_opt.padding_px = 4.0f;
        prev_opt.fg = {0x11, 0x11, 0x11, 0xFF};
        prev_opt.bg = {0xFF, 0xFF, 0xFF, 0xFF};
        const ImageRGBA img = rasterize_cpu(last_dl, font, prev_opt);
        const int max_cols = std::max(20, term::width() - 2);
        const std::string braille = render_braille_preview(img, prev_opt.bg, max_cols);
        if (!braille.empty())
        {
            std::fwrite(braille.data(), 1, braille.size(), stdout);
        }
        const TargetMetricsPx m = compute_target_metrics(last_dl, opt.render);
        std::printf("\x1b[2m%zu glyphs · %zu rules · %ux%u px @ %.0fpx\x1b[0m\n", last_dl.glyphs.size(),
                    last_dl.rules.size(), m.width, m.height, static_cast<double>(opt.render.font_size_px));
    }

    return 0;
}

} // namespace fex::cli
