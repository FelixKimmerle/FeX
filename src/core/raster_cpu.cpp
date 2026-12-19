#include "render.hpp"

#include <stb_truetype.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace fex
{
namespace
{

// Source-over premultiplied compositing into a straight-alpha RGBA8 pixel buffer.
inline void blend_pixel(uint8_t* dst, ColorRGBA fg, float cov)
{
    const float src_a = (static_cast<float>(fg.a) / 255.0f) * cov;
    if (src_a <= 0.0f)
    {
        return;
    }
    const float dst_a = static_cast<float>(dst[3]) / 255.0f;
    const float out_a = src_a + dst_a * (1.0f - src_a);
    if (out_a <= 0.0f)
    {
        return;
    }
    const float sr = static_cast<float>(fg.r) / 255.0f;
    const float sg = static_cast<float>(fg.g) / 255.0f;
    const float sb = static_cast<float>(fg.b) / 255.0f;
    const float dr = static_cast<float>(dst[0]) / 255.0f;
    const float dg = static_cast<float>(dst[1]) / 255.0f;
    const float db = static_cast<float>(dst[2]) / 255.0f;

    const float or_ = (sr * src_a + dr * dst_a * (1.0f - src_a)) / out_a;
    const float og_ = (sg * src_a + dg * dst_a * (1.0f - src_a)) / out_a;
    const float ob_ = (sb * src_a + db * dst_a * (1.0f - src_a)) / out_a;

    dst[0] = static_cast<uint8_t>(std::clamp(std::lround(or_ * 255.0f), 0L, 255L));
    dst[1] = static_cast<uint8_t>(std::clamp(std::lround(og_ * 255.0f), 0L, 255L));
    dst[2] = static_cast<uint8_t>(std::clamp(std::lround(ob_ * 255.0f), 0L, 255L));
    dst[3] = static_cast<uint8_t>(std::clamp(std::lround(out_a * 255.0f), 0L, 255L));
}

} // namespace

ImageRGBA rasterize_cpu(const DrawList& dl, const MathFont& font, const RenderOptions& opt)
{
    const TargetMetricsPx m = compute_target_metrics(dl, opt);
    ImageRGBA img;
    img.width = m.width;
    img.height = m.height;
    img.pixels.resize(size_t(m.width) * size_t(m.height) * 4u);

    for (size_t i = 0; i < size_t(m.width) * size_t(m.height); ++i)
    {
        img.pixels[i * 4 + 0] = opt.bg.r;
        img.pixels[i * 4 + 1] = opt.bg.g;
        img.pixels[i * 4 + 2] = opt.bg.b;
        img.pixels[i * 4 + 3] = opt.bg.a;
    }

    const float font_px = std::max(1.0f, opt.font_size_px);
    const float pad = std::max(0.0f, opt.padding_px);
    const float inv_upm = 1.0f / static_cast<float>(font.units_per_em());
    const auto* fi = static_cast<const stbtt_fontinfo*>(font.stb_fontinfo());

    // Rasterize glyphs
    if (fi)
    {
        std::vector<uint8_t> scratch;
        for (const auto& g : dl.glyphs)
        {
            const float s = (font_px * g.scale) * inv_upm;
            const float ox = pad + g.x * font_px;
            const float oy = pad + (dl.ascent - g.y) * font_px;

            int ix0 = 0, iy0 = 0, ix1 = 0, iy1 = 0;
            stbtt_GetGlyphBitmapBox(fi, static_cast<int>(g.glyph_id), s, s, &ix0, &iy0, &ix1, &iy1);
            const int bw = ix1 - ix0;
            const int bh = iy1 - iy0;
            if (bw <= 0 || bh <= 0)
            {
                continue;
            }
            scratch.assign(size_t(bw) * size_t(bh), 0u);
            stbtt_MakeGlyphBitmap(fi, scratch.data(), bw, bh, bw, s, s, static_cast<int>(g.glyph_id));

            const int dst_x0 = static_cast<int>(std::lround(ox)) + ix0;
            const int dst_y0 = static_cast<int>(std::lround(oy)) + iy0;
            for (int y = 0; y < bh; ++y)
            {
                const int py = dst_y0 + y;
                if (py < 0 || py >= static_cast<int>(m.height))
                {
                    continue;
                }
                for (int x = 0; x < bw; ++x)
                {
                    const int px = dst_x0 + x;
                    if (px < 0 || px >= static_cast<int>(m.width))
                    {
                        continue;
                    }
                    const uint8_t a = scratch[size_t(y) * size_t(bw) + size_t(x)];
                    if (a > 0)
                    {
                        blend_pixel(&img.pixels[(size_t(py) * m.width + size_t(px)) * 4u], opt.fg,
                                    static_cast<float>(a) / 255.0f);
                    }
                }
            }
        }
    }

    // Rasterize filled rules with fractional edge coverage
    for (const auto& r : dl.rules)
    {
        const float x0 = pad + r.x * font_px;
        const float y0 = pad + (dl.ascent - (r.y + r.h)) * font_px;
        const float x1 = x0 + r.w * font_px;
        const float y1 = y0 + std::max(1.0f, r.h * font_px);

        const int px0 = std::max(0, static_cast<int>(std::floor(x0)));
        const int py0 = std::max(0, static_cast<int>(std::floor(y0)));
        const int px1 = std::min(static_cast<int>(m.width), static_cast<int>(std::ceil(x1)));
        const int py1 = std::min(static_cast<int>(m.height), static_cast<int>(std::ceil(y1)));
        for (int py = py0; py < py1; ++py)
        {
            const float cy = std::clamp(std::min(y1, float(py + 1)) - std::max(y0, float(py)), 0.0f, 1.0f);
            for (int px = px0; px < px1; ++px)
            {
                const float cx = std::clamp(std::min(x1, float(px + 1)) - std::max(x0, float(px)), 0.0f, 1.0f);
                const float cov = cx * cy;
                if (cov > 0.0f)
                {
                    blend_pixel(&img.pixels[(size_t(py) * m.width + size_t(px)) * 4u], opt.fg, cov);
                }
            }
        }
    }

    return img;
}

} // namespace fex
