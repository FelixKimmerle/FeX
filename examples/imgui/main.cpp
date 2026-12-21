// Type an equation, see it rendered: how to use FeX with Dear ImGui.
// The parts that matter are marked with "FeX:", everything else is an ordinary SDL3 + Vulkan + ImGui application.
#include "fex_imgui.hpp"
#include "vulkan_window.hpp"

#include "arena.hpp"
#include "embedded_font.hpp"
#include "layout.hpp"
#include "parse.hpp"
#include "render.hpp"

#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_vulkan.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>

namespace
{

struct Example
{
    const char* name;
    const char* fex;
    const char* latex;
};

constexpr Example kExamples[] = {
    {"Quadratic formula", "x = (-b +- sqrt(b^2 - 4ac))/(2a)", "x = \\frac{-b \\pm \\sqrt{b^2 - 4ac}}{2a}"},
    {"Gaussian integral", "int_(-oo)^oo e^(-x^2) dx = sqrt(pi)",
     "\\int_{-\\infty}^{\\infty} e^{-x^2} dx = \\sqrt{\\pi}"},
    {"Euler's identity", "e^(i pi) + 1 = 0", "e^{i \\pi} + 1 = 0"},
    {"Basel problem", "sum_(n=1)^oo 1/n^2 = pi^2/6", "\\sum_{n=1}^{\\infty} \\frac{1}{n^2} = \\frac{\\pi^2}{6}"},
    {"Limit", "lim_(n->oo) (1 + 1/n)^n = e", "\\lim_{n \\to \\infty} \\left(1 + \\frac{1}{n}\\right)^n = e"},
};

constexpr const char* kText =
    "Equations also flow inside of text: the solutions of $a x^2 + b x + c = 0$ are real when $b^2 - 4ac >= 0$, "
    "and a sum like $sum_(k=1)^n k = (n(n+1))/2$ keeps its baseline on the line around it.";

struct Options
{
    std::string screenshot; // render offscreen into this PNG and exit
    std::string source;
    int frames = 0; // exit after this many frames
    bool animate = false;
    bool cpu = false;
    bool validate = false;
};

struct Export
{
    struct App* app = nullptr;
    std::string path;
};

struct App
{
    fex::MathFont font;
    fex::ImGuiEquations math;
    std::string source = kExamples[0].fex;
    std::string shown_source; // the last one without an error stays visible while typing
    bool shown_latex = false;
    bool latex = false;
    bool display = true;
    bool show_metrics = false;
    float size = 48.0f;
    ImVec4 ink{0.93f, 0.94f, 0.97f, 1.0f};
    bool has_background = false; // otherwise transparent
    ImVec4 background{0.12f, 0.13f, 0.16f, 1.0f};
    std::string status;

    void draw();
    void draw_input();
    void draw_preview(float height);
    void draw_examples();
    void export_file(const std::string& path);
    void ask_export_path();
};

void App::draw()
{
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::Begin("FeX", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);
    const float em = ImGui::GetFontSize();
    ImGui::BeginChild("examples", {em * 16.0f, 0.0f}, ImGuiChildFlags_Borders);
    draw_examples();
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("equation");
    draw_input();
    draw_preview(ImGui::GetContentRegionAvail().y - em * 7.5f);
    // FeX: text with inline equations.
    math.text(kText);
    ImGui::Spacing();
    ImGui::TextDisabled("%s, %zu equations cached, %.0f fps",
                        math.uses_vulkan() ? "GPU renderer" : ("CPU rasterizer: " + math.fallback_reason()).c_str(),
                        math.cached_count(), ImGui::GetIO().Framerate);
    ImGui::EndChild();
    ImGui::End();
}

void App::draw_examples()
{
    ImGui::SeparatorText("Examples");
    for (const Example& example : kExamples)
    {
        ImGui::PushID(example.name);
        // FeX: an equation is an ordinary item, here on top of a Selectable.
        fex::ImGuiEquationStyle style;
        style.size = ImGui::GetFontSize() * 1.1f;
        const fex::ImGuiEquation& eq = math.get(example.fex, style);
        const float height = ImGui::GetTextLineHeightWithSpacing() + eq.size.y + ImGui::GetStyle().ItemSpacing.y;
        const ImVec2 start = ImGui::GetCursorPos();
        ImGui::SetNextItemAllowOverlap();
        if (ImGui::Selectable("##select", false, ImGuiSelectableFlags_None, {0.0f, height}))
        {
            source = latex ? example.latex : example.fex;
        }
        const ImVec2 next = ImGui::GetCursorPos();
        ImGui::SetCursorPos(start);
        ImGui::BeginGroup();
        ImGui::TextDisabled("%s", example.name);
        math.equation(example.fex, style);
        ImGui::EndGroup();
        ImGui::SetCursorPos(next);
        ImGui::Dummy({0.0f, 0.0f});
        ImGui::PopID();
    }
}

void App::draw_input()
{
    const float em = ImGui::GetFontSize();
    ImGui::InputTextMultiline("##source", &source, {-FLT_MIN, em * 5.0f}, ImGuiInputTextFlags_WordWrap);

    if (ImGui::RadioButton("FeX", !latex))
    {
        latex = false;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("LaTeX", latex))
    {
        latex = true;
    }
    ImGui::SameLine(0.0f, em * 1.5f);
    ImGui::Checkbox("Display style", &display);
    ImGui::SameLine();
    ImGui::Checkbox("Metrics", &show_metrics);

    ImGui::SetNextItemWidth(em * 8.0f);
    ImGui::SliderFloat("Size", &size, 8.0f, 200.0f, "%.0f px");
    ImGui::SameLine();
    ImGui::ColorEdit4("Color", &ink.x, ImGuiColorEditFlags_NoInputs);
    ImGui::SameLine(0.0f, em * 1.5f);
    ImGui::Checkbox("Background", &has_background);
    ImGui::SameLine();
    ImGui::BeginDisabled(!has_background);
    ImGui::ColorEdit4("##background", &background.x, ImGuiColorEditFlags_NoInputs);
    ImGui::EndDisabled();
    ImGui::SameLine(0.0f, em * 1.5f);
    if (ImGui::Button("Export..."))
    {
        ask_export_path();
    }
}

void App::draw_preview(float height)
{
    fex::ImGuiEquationStyle style;
    style.latex = latex;
    style.math_style = display ? fex::MathStyle::Display : fex::MathStyle::Text;
    style.size = size;
    style.color = ImGui::GetColorU32(ink);

    // FeX: get() reports errors and the size before anything is drawn.
    const fex::ImGuiEquation& typed = math.get(source, style);
    if (typed.ok)
    {
        shown_source = source;
        shown_latex = latex;
        ImGui::TextDisabled("%s", status.empty() ? "No errors" : status.c_str());
    }
    else
    {
        const std::string before = source.substr(0, typed.error_offset);
        const auto column = 1 + std::count_if(before.begin(), before.end(),
                                              [](char c)
                                              {
                                                  return (c & 0xC0) != 0x80; // counts UTF-8 characters
                                              });
        ImGui::TextColored({0.95f, 0.4f, 0.4f, 1.0f}, "Column %d: %s", static_cast<int>(column), typed.error.c_str());
    }

    ImGui::PushStyleColor(ImGuiCol_ChildBg, has_background ? background : ImGui::GetStyleColorVec4(ImGuiCol_ChildBg));
    ImGui::BeginChild("preview", {0.0f, std::max(height, 80.0f)}, ImGuiChildFlags_Borders,
                      ImGuiWindowFlags_HorizontalScrollbar);
    ImGui::PopStyleColor();
    style.latex = shown_latex;
    const fex::ImGuiEquation& eq = math.get(shown_source, style);
    if (eq.ok)
    {
        const ImVec2 space = ImGui::GetContentRegionAvail();
        const ImVec2 cursor = ImGui::GetCursorPos();
        ImGui::SetCursorPos({cursor.x + std::max(0.0f, (space.x - eq.size.x) / 2.0f),
                             cursor.y + std::max(0.0f, (space.y - eq.size.y) / 2.0f)});
        math.equation(shown_source, style);
        if (show_metrics)
        {
            const ImVec2 min = ImGui::GetItemRectMin();
            const ImVec2 max = ImGui::GetItemRectMax();
            ImDrawList* draw_list = ImGui::GetWindowDrawList();
            draw_list->AddRect(min, max, IM_COL32(90, 150, 255, 160));
            draw_list->AddLine({min.x, min.y + eq.baseline}, {max.x, min.y + eq.baseline}, IM_COL32(255, 110, 90, 200));
        }
    }
    ImGui::EndChild();
}

// The exported file has the size, style and colors of the preview.
void App::export_file(const std::string& path)
{
    fex::Arena arena;
    const fex::ParseResult parsed =
        shown_latex ? fex::parse_latex(shown_source, arena) : fex::parse_fex(shown_source, arena);
    if (!parsed.ok)
    {
        return;
    }
    const auto to_rgba = [](const ImVec4& color)
    {
        const ImU32 c = ImGui::ColorConvertFloat4ToU32(color);
        const auto channel = [c](int shift)
        {
            return static_cast<uint8_t>(c >> shift);
        };
        return fex::ColorRGBA{channel(IM_COL32_R_SHIFT), channel(IM_COL32_G_SHIFT), channel(IM_COL32_B_SHIFT),
                              channel(IM_COL32_A_SHIFT)};
    };
    fex::RenderOptions opt;
    opt.font_size_px = size;
    opt.fg = to_rgba(ink);
    opt.bg = has_background ? to_rgba(background) : fex::ColorRGBA{0, 0, 0, 0};
    fex::LayoutOptions layout;
    layout.base_style = display ? fex::MathStyle::Display : fex::MathStyle::Text;
    layout.default_color = opt.fg.pack();
    const fex::DrawList dl = fex::layout_equation(parsed.root, font, layout);

    std::string err;
    const bool ok = path.ends_with(".svg") ? fex::write_svg(path, dl, font, opt, &err)
                                           : fex::write_png(path, fex::rasterize_cpu(dl, font, opt), &err);
    status = ok ? "Saved " + path : err;
}

void App::ask_export_path()
{
    static constexpr SDL_DialogFileFilter kFilters[] = {{"PNG image", "png"}, {"SVG image", "svg"}};
    auto on_path = [](void* user, const char* const* files, int filter)
    {
        std::unique_ptr<Export> job(static_cast<Export*>(user));
        if (!files || !files[0])
        {
            return; // canceled
        }
        job->path = files[0];
        if (!job->path.ends_with(".png") && !job->path.ends_with(".svg"))
        {
            job->path += filter == 1 ? ".svg" : ".png";
        }
        // This may run on another thread.
        SDL_RunOnMainThread(
            [](void* ptr)
            {
                const std::unique_ptr<Export> done(static_cast<Export*>(ptr));
                done->app->export_file(done->path);
            },
            job.release(), false);
    };
    SDL_ShowSaveFileDialog(on_path, new Export{this, {}}, SDL_GetKeyboardFocus(), kFilters, 2, "equation.png");
}

void load_ui_font()
{
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->AddFontDefaultVector();
    // The input may contain Unicode math: take what the UI font lacks from the math font.
    const auto bytes = fex::detail::embedded_default_font_bytes();
    if (!bytes.empty())
    {
        ImFontConfig cfg;
        cfg.MergeMode = true;
        cfg.FontDataOwnedByAtlas = false;
        io.Fonts->AddFontFromMemoryTTF(const_cast<uint8_t*>(bytes.data()), static_cast<int>(bytes.size()), 0.0f, &cfg);
    }
}

bool parse_options(int argc, char** argv, Options& opt)
{
    for (int i = 1; i < argc; ++i)
    {
        const std::string_view arg = argv[i];
        const bool has_value = i + 1 < argc;
        if (arg == "--screenshot" && has_value)
        {
            opt.screenshot = argv[++i];
        }
        else if (arg == "--frames" && has_value)
        {
            opt.frames = std::atoi(argv[++i]);
        }
        else if (arg == "--animate")
        {
            opt.animate = true;
        }
        else if (arg == "--cpu")
        {
            opt.cpu = true;
        }
        else if (arg == "--validate")
        {
            opt.validate = true;
        }
        else if (!arg.starts_with("--") && opt.source.empty())
        {
            opt.source = arg;
        }
        else
        {
            std::fprintf(stderr,
                         "usage: fex_gui [options] [equation]\n"
                         "  --animate           change the size in every frame, so nothing comes from the cache\n"
                         "  --cpu               draw the equations with the CPU rasterizer\n"
                         "  --screenshot <png>  render the interface into a file, without a window\n"
                         "  --frames <n>        exit after n frames\n"
                         "  --validate          enable the Vulkan validation layer, fail on errors\n");
            return false;
        }
    }
    return true;
}

int run(const Options& opt, VulkanWindow& window, App& app)
{
    std::string err;
    VulkanWindow::Config window_cfg;
    window_cfg.title = "FeX";
    window_cfg.offscreen = !opt.screenshot.empty();
    window_cfg.validate = opt.validate;
    if (!window.init(window_cfg, err) || !app.font.load_default(&err))
    {
        std::fprintf(stderr, "fex_gui: %s\n", err.c_str());
        if (!window_cfg.offscreen)
        {
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "FeX", err.c_str(), window.sdl_window());
        }
        return 1;
    }

    // FeX: share the application's Vulkan device.
    fex::ImGuiEquationsConfig math_cfg;
    math_cfg.font = &app.font;
    math_cfg.frames_in_flight = VulkanWindow::kFramesInFlight;
    if (!opt.cpu)
    {
        math_cfg.vulkan = {window.instance(), window.physical_device(), window.device(),
                           window.queue(),    window.queue_family(),    vkGetInstanceProcAddr};
    }
    app.math.init(math_cfg);
    if (!opt.source.empty())
    {
        app.source = opt.source;
    }

    // A few frames let the layout settle, which depends on the previous frame.
    const int frame_limit = window_cfg.offscreen ? std::max(opt.frames, 5) : opt.frames;
    bool running = true;
    for (int frame = 0; running && (frame_limit == 0 || frame < frame_limit); ++frame)
    {
        SDL_Event event;
        while (SDL_PollEvent(&event))
        {
            ImGui_ImplSDL3_ProcessEvent(&event);
            running = running && event.type != SDL_EVENT_QUIT;
        }
        const VkCommandBuffer cmd = window.begin_frame();
        if (!cmd)
        {
            SDL_Delay(10);
            continue;
        }
        ImGui_ImplVulkan_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        if (opt.animate)
        {
            app.size = 60.0f + 40.0f * SDL_sinf(static_cast<float>(frame) * 0.02f);
        }
        app.draw();
        ImGui::Render();

        // FeX: renders new equations, before the render pass that shows them.
        app.math.record(cmd);
        window.begin_rendering();
        ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cmd);
        window.end_frame();
    }

    if (window_cfg.offscreen)
    {
        const ScreenPixels pixels = window.read_last_frame();
        const fex::ImageRGBA img{pixels.width, pixels.height, pixels.rgba};
        if (!fex::write_png(opt.screenshot, img, &err))
        {
            std::fprintf(stderr, "fex_gui: %s\n", err.c_str());
            return 1;
        }
    }
    std::printf("%s, %s\n", window.device_name().c_str(),
                app.math.uses_vulkan() ? "GPU renderer" : ("CPU rasterizer: " + app.math.fallback_reason()).c_str());
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    Options opt;
    if (!parse_options(argc, argv, opt))
    {
        return 2;
    }
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::GetStyle().FontSizeBase = 17.0f;
    load_ui_font();

    VulkanWindow window;
    App app;
    int result = run(opt, window, app);
    // FeX: shut down after the ImGui renderer backend, while the device and the ImGui context still exist.
    window.shutdown_imgui_backends();
    app.math.shutdown();
    ImGui::DestroyContext();
    window.shutdown();
    if (window.validation_errors() > 0)
    {
        std::fprintf(stderr, "fex_gui: %u validation errors\n", window.validation_errors());
        result = 1;
    }
    return result;
}
