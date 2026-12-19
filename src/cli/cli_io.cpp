#include "cli_io.hpp"

#include "arena.hpp"
#include "parse.hpp"
#ifdef FEX_WITH_VULKAN
#include "vk_renderer.hpp"
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

namespace fex::cli
{

std::vector<float> parse_sizes_list(std::string_view sv)
{
    std::vector<float> out;
    size_t start = 0;
    while (start <= sv.size())
    {
        const size_t comma = sv.find(',', start);
        const std::string_view part =
            comma == std::string_view::npos ? sv.substr(start) : sv.substr(start, comma - start);
        if (!part.empty())
        {
            char* end = nullptr;
            std::string tmp(part);
            const float val = std::strtof(tmp.c_str(), &end);
            if (end != tmp.c_str() && val > 0.0f)
            {
                out.push_back(val);
            }
        }
        if (comma == std::string_view::npos)
        {
            break;
        }
        start = comma + 1;
    }
    return out;
}

std::string make_sized_path(const std::string& base_path, float sz)
{
    std::filesystem::path p(base_path);
    const std::string stem = p.stem().string();
    const std::string ext = p.extension().string();
    char buf[32];
    if (sz == std::floor(sz))
    {
        std::snprintf(buf, sizeof(buf), "_%d", static_cast<int>(sz));
    }
    else
    {
        std::snprintf(buf, sizeof(buf), "_%.1f", static_cast<double>(sz));
    }
    return (p.parent_path() / (stem + buf + ext)).string();
}

bool ends_with_ci(std::string_view s, std::string_view suffix)
{
    if (s.size() < suffix.size())
    {
        return false;
    }
    const size_t off = s.size() - suffix.size();
    for (size_t i = 0; i < suffix.size(); ++i)
    {
        char a = s[off + i];
        char b = suffix[i];
        if (a >= 'A' && a <= 'Z')
        {
            a = static_cast<char>(a - 'A' + 'a');
        }
        if (b >= 'A' && b <= 'Z')
        {
            b = static_cast<char>(b - 'A' + 'a');
        }
        if (a != b)
        {
            return false;
        }
    }
    return true;
}

bool load_font_or_default(std::string& font_path, MathFont& font, std::string* err)
{
    if (font_path.empty())
    {
        font_path = MathFont::find_default_font();
    }
    if (font_path.empty())
    {
        if (err)
        {
            *err = "no math font found (pass --font <path.ttf> or set FEX_FONT)";
        }
        return false;
    }
    return font.load_file(font_path, err);
}

#ifdef FEX_WITH_VULKAN
SaveResult save_equation_outputs(const DrawList& dl, const MathFont& font, const std::string& backend,
                                 const std::string& output_path, std::span<const float> sizes, const RenderOptions& opt,
                                 VulkanRenderer* vk_opt, bool validate)
#else
SaveResult save_equation_outputs(const DrawList& dl, const MathFont& font, const std::string& backend,
                                 const std::string& output_path, std::span<const float> sizes, const RenderOptions& opt)
#endif
{
    SaveResult res;
    if (output_path.empty())
    {
        res.error = "output path is empty";
        return res;
    }

    const std::string effective = backend.empty() ? (ends_with_ci(output_path, ".svg") ? "svg"
#ifdef FEX_WITH_VULKAN
                                                                                       : "vulkan")
#else
                                                                                       : "cpu")
#endif
                                                  : backend;

    if (effective == "svg")
    {
        if (!write_svg(output_path, dl, font, opt, &res.error))
        {
            return res;
        }
        res.written_files.push_back(output_path);
        res.ok = true;
        return res;
    }

    if (effective == "cpu")
    {
        if (!sizes.empty())
        {
            for (float sz : sizes)
            {
                RenderOptions o = opt;
                o.font_size_px = sz;
                auto img = rasterize_cpu(dl, font, o);
                const std::string out_p = make_sized_path(output_path, sz);
                if (!write_png(out_p, img, &res.error))
                {
                    return res;
                }
                res.written_files.push_back(out_p + " (" + std::to_string(img.width) + "x" +
                                            std::to_string(img.height) + ")");
            }
            res.ok = true;
            return res;
        }
        auto img = rasterize_cpu(dl, font, opt);
        if (!write_png(output_path, img, &res.error))
        {
            return res;
        }
        res.written_files.push_back(output_path + " (" + std::to_string(img.width) + "x" + std::to_string(img.height) +
                                    ")");
        res.ok = true;
        return res;
    }

    if (effective == "vulkan")
    {
#ifdef FEX_WITH_VULKAN
        VulkanRenderer owned_vk;
        VulkanRenderer* vk = vk_opt;
        if (!vk)
        {
            VulkanConfig vkcfg;
            vkcfg.enable_validation = validate;
            if (!owned_vk.init(font, vkcfg, &res.error))
            {
                res.error = "Vulkan init failed: " + res.error;
                return res;
            }
            vk = &owned_vk;
        }
        else if (!vk->is_initialized())
        {
            VulkanConfig vkcfg;
            vkcfg.enable_validation = validate;
            if (!vk->init(font, vkcfg, &res.error))
            {
                res.error = "Vulkan init failed: " + res.error;
                return res;
            }
        }

        if (!sizes.empty())
        {
            auto textures = vk->render_size_levels(dl, sizes, opt);
            if (textures.size() != sizes.size())
            {
                res.error = "Vulkan render_size_levels failed";
                return res;
            }
            for (size_t i = 0; i < textures.size(); ++i)
            {
                auto img = vk->readback_rgba(textures[i]);
                vk->destroy_texture(textures[i]);
                const std::string out_p = make_sized_path(output_path, sizes[i]);
                if (!write_png(out_p, img, &res.error))
                {
                    return res;
                }
                res.written_files.push_back(out_p + " (" + std::to_string(img.width) + "x" +
                                            std::to_string(img.height) + ", vulkan)");
            }
            if (validate && vk->validation_error_count() > 0)
            {
                res.error = "Vulkan validation reported errors";
                return res;
            }
            res.ok = true;
            return res;
        }

        auto tex = vk->render_to_texture(dl, opt);
        if (tex.image == VK_NULL_HANDLE)
        {
            res.error = "Vulkan render_to_texture failed";
            return res;
        }
        auto img = vk->readback_rgba(tex);
        vk->destroy_texture(tex);
        if (!write_png(output_path, img, &res.error))
        {
            return res;
        }
        res.written_files.push_back(output_path + " (" + std::to_string(img.width) + "x" + std::to_string(img.height) +
                                    ", vulkan)");
        if (validate && vk->validation_error_count() > 0)
        {
            res.error = "Vulkan validation reported errors";
            return res;
        }
        res.ok = true;
        return res;
#else
        res.error = "built without Vulkan support (--no-vulkan)";
        return res;
#endif
    }

    res.error = "unknown backend '" + effective + "'";
    return res;
}

#ifdef FEX_WITH_VULKAN
void run_equation_benchmark(std::string_view expr, bool use_latex, const MathFont& font, const LayoutOptions& lopt,
                            const RenderOptions& ropt, const DrawList& dl, int iterations, VulkanRenderer* vk_opt,
                            bool validate)
#else
void run_equation_benchmark(std::string_view expr, bool use_latex, const MathFont& font, const LayoutOptions& lopt,
                            const RenderOptions& ropt, const DrawList& dl, int iterations)
#endif
{
    using Clock = std::chrono::steady_clock;
    auto us = [](Clock::time_point a, Clock::time_point b) -> double
    {
        return std::chrono::duration<double, std::micro>(b - a).count();
    };

    const int n = std::max(1, iterations);
    Arena arena;
    auto t0 = Clock::now();
    for (int i = 0; i < n; ++i)
    {
        arena.reset();
        auto r = use_latex ? parse_latex(expr, arena) : parse_fex(expr, arena);
        (void)r;
    }
    auto t1 = Clock::now();

    arena.reset();
    auto parsed = use_latex ? parse_latex(expr, arena) : parse_fex(expr, arena);
    auto t2 = Clock::now();
    for (int i = 0; i < n; ++i)
    {
        auto d = layout_equation(parsed.root, font, lopt);
        (void)d;
    }
    auto t3 = Clock::now();

    const int raster_n = std::max(1, n / 10);
    auto t4 = Clock::now();
    for (int i = 0; i < raster_n; ++i)
    {
        auto img = rasterize_cpu(dl, font, ropt);
        (void)img;
    }
    auto t5 = Clock::now();

    std::printf("Bench (%d parse/layout, %d raster) for '%.*s':\n", n, raster_n, static_cast<int>(expr.size()),
                expr.data());
    std::printf("  glyphs=%zu rules=%zu size=%.2f x %.2f em\n", dl.glyphs.size(), dl.rules.size(),
                static_cast<double>(dl.width), static_cast<double>(dl.ascent + dl.descent));
    std::printf("  parse:      %8.2f us/iter\n", us(t0, t1) / n);
    std::printf("  layout:     %8.2f us/iter\n", us(t2, t3) / n);
    std::printf("  cpu raster: %8.2f us/iter\n", us(t4, t5) / raster_n);

#ifdef FEX_WITH_VULKAN
    VulkanRenderer owned_vk;
    VulkanRenderer* vk = vk_opt;
    std::string err;
    bool vk_ready = false;
    if (vk && vk->is_initialized())
    {
        vk_ready = true;
    }
    else
    {
        VulkanConfig vkcfg;
        vkcfg.enable_validation = validate;
        VulkanRenderer* target_vk = vk ? vk : &owned_vk;
        vk_ready = target_vk->init(font, vkcfg, &err);
        if (vk_ready)
        {
            vk = target_vk;
        }
    }

    if (vk_ready)
    {
        // Warmup so atlas entries are cached before timing steady-state offscreen rendering.
        auto warm = vk->render_to_texture(dl, ropt);
        vk->destroy_texture(warm);

        auto t6 = Clock::now();
        for (int i = 0; i < raster_n; ++i)
        {
            auto tex = vk->render_to_texture(dl, ropt);
            vk->destroy_texture(tex);
        }
        auto t7 = Clock::now();
        std::printf("  vk offscreen (%s, no readback): %8.2f us/iter\n", vk->device_name().c_str(),
                    us(t6, t7) / raster_n);
        if (validate)
        {
            std::printf("  vk validation errors: %u\n", vk->validation_error_count());
        }
    }
    else
    {
        std::printf("  vk init failed: %s\n", err.c_str());
    }
#endif
}

} // namespace fex::cli
