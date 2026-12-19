#include "render.hpp"

#include <stb_truetype.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <string>

namespace fex
{
namespace
{

std::string format_hex_rgb(ColorRGBA c)
{
    char buf[16];
    std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", c.r, c.g, c.b);
    return buf;
}

} // namespace

std::string export_svg(const DrawList& dl, const MathFont& font, const RenderOptions& opt)
{
    const auto* fi = static_cast<const stbtt_fontinfo*>(font.stb_fontinfo());
    const float font_px = std::max(1.0f, opt.font_size_px);
    const float pad = std::max(0.0f, opt.padding_px);
    const TargetMetricsPx m = compute_target_metrics(dl, opt);
    const float inv_upm = 1.0f / static_cast<float>(font.units_per_em());

    std::string svg;
    svg.reserve(4096);
    char hdr[256];
    std::snprintf(hdr, sizeof(hdr),
                  "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%u\" height=\"%u\" viewBox=\"0 0 %u %u\">\n",
                  m.width, m.height, m.width, m.height);
    svg += hdr;

    if (opt.bg.a > 0)
    {
        char bg_buf[256];
        std::snprintf(bg_buf, sizeof(bg_buf),
                      "  <rect x=\"0\" y=\"0\" width=\"%u\" height=\"%u\" fill=\"%s\" fill-opacity=\"%.4f\"/>\n",
                      m.width, m.height, format_hex_rgb(opt.bg).c_str(), static_cast<double>(opt.bg.a) / 255.0);
        svg += bg_buf;
    }

    const std::string fg_hex = format_hex_rgb(opt.fg);
    const double fg_op = static_cast<double>(opt.fg.a) / 255.0;

    if (fi)
    {
        for (const auto& g : dl.glyphs)
        {
            stbtt_vertex* verts = nullptr;
            const int nverts = stbtt_GetGlyphShape(fi, static_cast<int>(g.glyph_id), &verts);
            if (nverts <= 0 || !verts)
            {
                continue;
            }
            const float s = (font_px * g.scale) * inv_upm;
            const float ox = pad + g.x * font_px;
            const float oy = pad + (dl.ascent - g.y) * font_px;

            std::string d;
            char seg[192];
            for (int i = 0; i < nverts; ++i)
            {
                const auto& v = verts[i];
                const double x = ox + static_cast<double>(v.x) * s;
                const double y = oy - static_cast<double>(v.y) * s;
                switch (v.type)
                {
                case STBTT_vmove:
                    if (!d.empty())
                    {
                        d += 'Z';
                    }
                    std::snprintf(seg, sizeof(seg), "M%.2f %.2f", x, y);
                    d += seg;
                    break;
                case STBTT_vline:
                    std::snprintf(seg, sizeof(seg), "L%.2f %.2f", x, y);
                    d += seg;
                    break;
                case STBTT_vcurve: {
                    const double cx = ox + static_cast<double>(v.cx) * s;
                    const double cy = oy - static_cast<double>(v.cy) * s;
                    std::snprintf(seg, sizeof(seg), "Q%.2f %.2f %.2f %.2f", cx, cy, x, y);
                    d += seg;
                    break;
                }
                case STBTT_vcubic: {
                    const double cx = ox + static_cast<double>(v.cx) * s;
                    const double cy = oy - static_cast<double>(v.cy) * s;
                    const double cx1 = ox + static_cast<double>(v.cx1) * s;
                    const double cy1 = oy - static_cast<double>(v.cy1) * s;
                    std::snprintf(seg, sizeof(seg), "C%.2f %.2f %.2f %.2f %.2f %.2f", cx, cy, cx1, cy1, x, y);
                    d += seg;
                    break;
                }
                default:
                    break;
                }
            }
            stbtt_FreeShape(fi, verts);
            if (!d.empty())
            {
                char path_buf[128];
                std::snprintf(path_buf, sizeof(path_buf), "  <path fill=\"%s\" fill-opacity=\"%.4f\" d=\"",
                              fg_hex.c_str(), fg_op);
                svg += path_buf;
                svg += d;
                svg += "Z\"/>\n";
            }
        }
    }

    for (const auto& r : dl.rules)
    {
        const double x = pad + r.x * font_px;
        const double y = pad + (dl.ascent - (r.y + r.h)) * font_px;
        const double w = r.w * font_px;
        const double h = std::max(1.0, static_cast<double>(r.h) * font_px);
        char rect_buf[256];
        std::snprintf(
            rect_buf, sizeof(rect_buf),
            "  <rect x=\"%.2f\" y=\"%.2f\" width=\"%.2f\" height=\"%.2f\" fill=\"%s\" fill-opacity=\"%.4f\"/>\n", x, y,
            w, h, fg_hex.c_str(), fg_op);
        svg += rect_buf;
    }

    svg += "</svg>\n";
    return svg;
}

bool write_svg(const std::string& path, const DrawList& dl, const MathFont& font, const RenderOptions& opt,
               std::string* err)
{
    const std::string svg = export_svg(dl, font, opt);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out)
    {
        if (err)
        {
            *err = "failed to open '" + path + "' for writing";
        }
        return false;
    }
    out.write(svg.data(), static_cast<std::streamsize>(svg.size()));
    if (!out.good())
    {
        if (err)
        {
            *err = "failed writing '" + path + "'";
        }
        return false;
    }
    return true;
}

} // namespace fex
