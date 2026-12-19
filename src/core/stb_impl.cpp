#include "render.hpp"

#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <algorithm>
#include <charconv>
#include <cmath>

namespace fex
{

bool ColorRGBA::parse_hex(std::string_view sv, ColorRGBA& out)
{
    if (!sv.empty() && sv.front() == '#')
    {
        sv.remove_prefix(1);
    }
    if (sv.size() != 6 && sv.size() != 8)
    {
        return false;
    }
    auto parse_byte = [](std::string_view s, uint8_t& dst)
    {
        unsigned int val = 0;
        auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), val, 16);
        if (ec != std::errc{} || ptr != s.data() + s.size() || val > 255u)
        {
            return false;
        }
        dst = static_cast<uint8_t>(val);
        return true;
    };
    ColorRGBA c{};
    if (!parse_byte(sv.substr(0, 2), c.r) || !parse_byte(sv.substr(2, 2), c.g) || !parse_byte(sv.substr(4, 2), c.b))
    {
        return false;
    }
    c.a = 0xFFu;
    if (sv.size() == 8 && !parse_byte(sv.substr(6, 2), c.a))
    {
        return false;
    }
    out = c;
    return true;
}

TargetMetricsPx compute_target_metrics(const DrawList& dl, const RenderOptions& opt)
{
    const float font_px = std::max(1.0f, opt.font_size_px);
    const float pad = std::max(0.0f, opt.padding_px);
    const float w_f = dl.width * font_px + 2.0f * pad;
    const float h_f = (dl.ascent + dl.descent) * font_px + 2.0f * pad;
    const uint32_t w = std::max<uint32_t>(1u, static_cast<uint32_t>(std::ceil(std::max(0.0f, w_f))));
    const uint32_t h = std::max<uint32_t>(1u, static_cast<uint32_t>(std::ceil(std::max(0.0f, h_f))));
    return TargetMetricsPx{w, h, pad + dl.ascent * font_px};
}

bool write_png(const std::string& path, const ImageRGBA& img, std::string* err)
{
    if (img.width == 0 || img.height == 0 || img.pixels.size() < size_t(img.width) * size_t(img.height) * 4u)
    {
        if (err)
        {
            *err = "invalid image buffer";
        }
        return false;
    }
    const int stride = static_cast<int>(img.width) * 4;
    if (!stbi_write_png(path.c_str(), static_cast<int>(img.width), static_cast<int>(img.height), 4, img.pixels.data(),
                        stride))
    {
        if (err)
        {
            *err = "stbi_write_png failed for " + path;
        }
        return false;
    }
    return true;
}

} // namespace fex
