// Color/image types and backend-independent SVG, CPU RGBA8, and PNG output functions.
#pragma once

#include "font.hpp"
#include "layout.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace fex
{

struct ColorRGBA
{
    uint8_t r = 0x11;
    uint8_t g = 0x11;
    uint8_t b = 0x11;
    uint8_t a = 0xFF;

    uint32_t pack() const
    {
        return (uint32_t(r) << 24) | (uint32_t(g) << 16) | (uint32_t(b) << 8) | uint32_t(a);
    }

    static ColorRGBA unpack(uint32_t packed)
    {
        return ColorRGBA{
            static_cast<uint8_t>((packed >> 24) & 0xFFu),
            static_cast<uint8_t>((packed >> 16) & 0xFFu),
            static_cast<uint8_t>((packed >> 8) & 0xFFu),
            static_cast<uint8_t>(packed & 0xFFu),
        };
    }

    // Parses "#RRGGBB" or "#RRGGBBAA" (leading '#' optional).
    static bool parse_hex(std::string_view sv, ColorRGBA& out);
};

struct RenderOptions
{
    float font_size_px = 64.0f;
    float padding_px = 16.0f;
    ColorRGBA fg = {0x11, 0x11, 0x11, 0xFF};
    ColorRGBA bg = {0xFF, 0xFF, 0xFF, 0xFF};
};

struct ImageRGBA
{
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> pixels; // tightly packed straight-alpha RGBA8
};

struct TargetMetricsPx
{
    uint32_t width = 1;
    uint32_t height = 1;
    float baseline_y_px = 0.0f;
};

// Shared exact pixel bounds calculation for SVG, CPU, and Vulkan backends.
TargetMetricsPx compute_target_metrics(const DrawList& dl, const RenderOptions& opt);

std::string export_svg(const DrawList& dl, const MathFont& font, const RenderOptions& opt = {});
bool write_svg(const std::string& path, const DrawList& dl, const MathFont& font, const RenderOptions& opt = {},
               std::string* err = nullptr);
ImageRGBA rasterize_cpu(const DrawList& dl, const MathFont& font, const RenderOptions& opt = {});
bool write_png(const std::string& path, const ImageRGBA& img, std::string* err = nullptr);

} // namespace fex
