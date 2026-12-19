#include "font.hpp"

#include "embedded_font.hpp"
#include "otf_math.hpp"

#include <stb_truetype.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <utility>

namespace fex
{

struct MathFont::Impl
{
    stbtt_fontinfo info{};
};

MathFont::MathFont() : impl_(std::make_unique<Impl>())
{
}

MathFont::~MathFont() = default;

MathFont::MathFont(MathFont&&) noexcept = default;

MathFont& MathFont::operator=(MathFont&&) noexcept = default;

bool MathFont::has_embedded_default_font()
{
    return !detail::embedded_default_font_bytes().empty();
}

std::string MathFont::find_default_font()
{
    if (const char* env = std::getenv("FEX_FONT"))
    {
        if (*env && std::filesystem::exists(env))
        {
            return env;
        }
    }
    const char* const candidates[] = {
        "/usr/share/fonts/TTF/DejaVuMathTeXGyre.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuMathTeXGyre.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuMathTeXGyre.ttf",
        "/usr/share/fonts/dejavu/DejaVuMathTeXGyre.ttf",
        "/usr/share/fonts/noto/NotoSansMath-Regular.ttf",
        "/usr/share/fonts/truetype/noto/NotoSansMath-Regular.ttf",
        "/usr/share/fonts/google-noto/NotoSansMath-Regular.ttf",
        "/Library/Fonts/DejaVuMathTeXGyre.ttf",
        "/Library/Fonts/NotoSansMath-Regular.ttf",
        "C:/Windows/Fonts/DejaVuMathTeXGyre.ttf",
    };
    for (const char* p : candidates)
    {
        if (std::filesystem::exists(p))
        {
            return p;
        }
    }
    return {};
}

bool MathFont::init_from_buffer(const uint8_t* ptr, size_t size, std::string* err)
{
    if (!ptr || size == 0)
    {
        if (err)
        {
            *err = "empty font buffer";
        }
        return false;
    }

    stbtt_fontinfo tmp_info{};
    const int offset = stbtt_GetFontOffsetForIndex(ptr, 0);
    if (offset < 0 || !stbtt_InitFont(&tmp_info, ptr, offset))
    {
        if (err)
        {
            *err = "stbtt_InitFont failed (unsupported font format; use a TrueType .ttf font)";
        }
        return false;
    }

    if (!impl_)
    {
        impl_ = std::make_unique<Impl>();
    }
    impl_->info = tmp_info;

    auto parsed = detail::parse_opentype_math(ptr, size);
    has_math_ = parsed.has_math;
    math_ = parsed.constants;
    min_connector_overlap_ = parsed.min_connector_overlap;
    italics_corrections_ = std::move(parsed.italics_corrections);
    top_accent_attachments_ = std::move(parsed.top_accent_attachments);
    extended_shapes_ = std::move(parsed.extended_shapes);
    vertical_constructions_ = std::move(parsed.vertical_constructions);
    horizontal_constructions_ = std::move(parsed.horizontal_constructions);
    loaded_ = true;
    return true;
}

bool MathFont::load_file(const std::string& path, std::string* err)
{
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in)
    {
        if (err)
        {
            *err = "failed to open font file: " + path;
        }
        return false;
    }
    const std::streamsize sz = in.tellg();
    if (sz <= 0)
    {
        if (err)
        {
            *err = "font file is empty: " + path;
        }
        return false;
    }
    std::vector<uint8_t> bytes(static_cast<size_t>(sz));
    in.seekg(0, std::ios::beg);
    if (!in.read(reinterpret_cast<char*>(bytes.data()), sz))
    {
        if (err)
        {
            *err = "failed to read font file: " + path;
        }
        return false;
    }
    if (!load_memory(std::move(bytes), err))
    {
        return false;
    }
    path_ = path;
    return true;
}

bool MathFont::load_memory(std::vector<uint8_t> bytes, std::string* err)
{
    if (!init_from_buffer(bytes.data(), bytes.size(), err))
    {
        return false;
    }
    data_ = std::move(bytes);
    path_.clear();
    return true;
}

bool MathFont::load_memory_view(std::span<const uint8_t> bytes, std::string* err)
{
    if (!init_from_buffer(bytes.data(), bytes.size(), err))
    {
        return false;
    }
    data_.clear();
    path_.clear();
    return true;
}

bool MathFont::load_embedded_default(std::string* err)
{
    const auto bytes = detail::embedded_default_font_bytes();
    if (bytes.empty())
    {
        if (err)
        {
            *err = "no embedded default math font (built with --no-embed-font)";
        }
        return false;
    }
    if (!load_memory_view(bytes, err))
    {
        return false;
    }
    path_ = "<embedded:" + std::string(detail::embedded_default_font_name()) + ">";
    return true;
}

bool MathFont::load_default(std::string* err)
{
    if (const char* env = std::getenv("FEX_FONT"))
    {
        if (*env)
        {
            return load_file(env, err);
        }
    }
    if (has_embedded_default_font())
    {
        return load_embedded_default(err);
    }
    const std::string p = find_default_font();
    if (!p.empty())
    {
        return load_file(p, err);
    }
    if (err)
    {
        *err = "no math font found (pass --font <path.ttf>, set FEX_FONT, or build with --embed-font)";
    }
    return false;
}

uint32_t MathFont::glyph_for_codepoint(uint32_t cp) const
{
    if (!loaded_ || !impl_)
    {
        return 0;
    }
    const int gid = stbtt_FindGlyphIndex(&impl_->info, static_cast<int>(cp));
    return gid > 0 ? static_cast<uint32_t>(gid) : 0u;
}

GlyphMetrics MathFont::glyph_metrics(uint32_t gid) const
{
    GlyphMetrics m{};
    if (!loaded_ || !impl_ || gid == 0)
    {
        return m;
    }
    const float inv_upm = 1.0f / static_cast<float>(math_.units_per_em);
    int advance = 0, lsb = 0;
    stbtt_GetGlyphHMetrics(&impl_->info, static_cast<int>(gid), &advance, &lsb);
    m.advance_em = static_cast<float>(advance) * inv_upm;

    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    if (stbtt_GetGlyphBox(&impl_->info, static_cast<int>(gid), &x0, &y0, &x1, &y1))
    {
        m.x0_em = static_cast<float>(x0) * inv_upm;
        m.y0_em = static_cast<float>(y0) * inv_upm;
        m.x1_em = static_cast<float>(x1) * inv_upm;
        m.y1_em = static_cast<float>(y1) * inv_upm;
    }

    const uint16_t gid16 = static_cast<uint16_t>(gid);
    if (auto it = italics_corrections_.find(gid16); it != italics_corrections_.end())
    {
        m.italic_corr_em = static_cast<float>(it->second) * inv_upm;
    }
    if (auto it = top_accent_attachments_.find(gid16); it != top_accent_attachments_.end())
    {
        m.top_accent_x_em = static_cast<float>(it->second) * inv_upm;
        m.has_top_accent = true;
    }
    else
    {
        m.top_accent_x_em = 0.5f * (m.x0_em + m.x1_em);
        m.has_top_accent = false;
    }
    if (auto it = extended_shapes_.find(gid16); it != extended_shapes_.end())
    {
        m.is_extended_shape = it->second;
    }
    return m;
}

const GlyphConstruction* MathFont::vertical_construction(uint32_t gid) const
{
    if (gid > 0xFFFFu)
    {
        return nullptr;
    }
    auto it = vertical_constructions_.find(static_cast<uint16_t>(gid));
    return it == vertical_constructions_.end() ? nullptr : &it->second;
}

const GlyphConstruction* MathFont::horizontal_construction(uint32_t gid) const
{
    if (gid > 0xFFFFu)
    {
        return nullptr;
    }
    auto it = horizontal_constructions_.find(static_cast<uint16_t>(gid));
    return it == horizontal_constructions_.end() ? nullptr : &it->second;
}

const void* MathFont::stb_fontinfo() const
{
    return (loaded_ && impl_) ? static_cast<const void*>(&impl_->info) : nullptr;
}

} // namespace fex
