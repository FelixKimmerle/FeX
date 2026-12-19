// TrueType math font loader exposing OpenType MATH metrics and glyph constructions.
#pragma once

#include "ast.hpp"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace fex
{

// OpenType MATH v1.0 MathConstants table values (stored in font design units).
struct MathConstants
{
    int units_per_em = 1000;

    int16_t script_percent_scale_down = 80;
    int16_t script_script_percent_scale_down = 65;
    uint16_t delimited_sub_formula_min_height = 1333;
    uint16_t display_operator_min_height = 1333;

    int16_t math_leading = 0;
    int16_t axis_height = 250;
    int16_t accent_base_height = 450;
    int16_t flattened_accent_base_height = 650;

    int16_t subscript_shift_down = 250;
    int16_t subscript_top_max = 400;
    int16_t subscript_baseline_drop_min = 100;

    int16_t superscript_shift_up = 380;
    int16_t superscript_shift_up_cramped = 300;
    int16_t superscript_bottom_min = 120;
    int16_t superscript_baseline_drop_max = 250;

    int16_t sub_superscript_gap_min = 160;
    int16_t superscript_bottom_max_with_subscript = 400;
    int16_t space_after_script = 50;

    int16_t upper_limit_gap_min = 100;
    int16_t upper_limit_baseline_rise_min = 250;
    int16_t lower_limit_gap_min = 100;
    int16_t lower_limit_baseline_drop_min = 300;

    int16_t stack_top_shift_up = 450;
    int16_t stack_top_display_style_shift_up = 650;
    int16_t stack_bottom_shift_down = 350;
    int16_t stack_bottom_display_style_shift_down = 600;
    int16_t stack_gap_min = 150;
    int16_t stack_display_style_gap_min = 350;

    int16_t stretch_stack_top_shift_up = 450;
    int16_t stretch_stack_bottom_shift_down = 350;
    int16_t stretch_stack_gap_above_min = 100;
    int16_t stretch_stack_gap_below_min = 100;

    int16_t fraction_numerator_shift_up = 400;
    int16_t fraction_numerator_display_style_shift_up = 650;
    int16_t fraction_denominator_shift_down = 350;
    int16_t fraction_denominator_display_style_shift_down = 650;
    int16_t fraction_numerator_gap_min = 60;
    int16_t fraction_num_display_style_gap_min = 150;
    int16_t fraction_rule_thickness = 50;
    int16_t fraction_denominator_gap_min = 60;
    int16_t fraction_denom_display_style_gap_min = 150;

    int16_t skewed_fraction_horizontal_gap = 350;
    int16_t skewed_fraction_vertical_gap = 100;

    int16_t overbar_vertical_gap = 150;
    int16_t overbar_rule_thickness = 50;
    int16_t overbar_extra_ascender = 50;

    int16_t underbar_vertical_gap = 150;
    int16_t underbar_rule_thickness = 50;
    int16_t underbar_extra_descender = 50;

    int16_t radical_vertical_gap = 100;
    int16_t radical_display_style_vertical_gap = 150;
    int16_t radical_rule_thickness = 50;
    int16_t radical_extra_ascender = 50;
    int16_t radical_kern_before_degree = 277;
    int16_t radical_kern_after_degree = -555;
    int16_t radical_degree_bottom_raise_percent = 60;

    float to_em(int16_t v) const
    {
        return static_cast<float>(v) / static_cast<float>(units_per_em);
    }

    float to_em_u(uint16_t v) const
    {
        return static_cast<float>(v) / static_cast<float>(units_per_em);
    }
};

struct GlyphPart
{
    uint16_t glyph_id = 0;
    uint16_t start_connector = 0;
    uint16_t end_connector = 0;
    uint16_t full_advance = 0;
    bool is_extender = false;
};

struct GlyphVariant
{
    uint16_t glyph_id = 0;
    uint16_t advance = 0;
};

struct GlyphConstruction
{
    std::vector<GlyphVariant> variants;
    std::vector<GlyphPart> assembly;
    int16_t italic_correction = 0;
};

struct GlyphMetrics
{
    float advance_em = 0.0f;
    // Bounding box in Y-up em units relative to glyph origin/baseline.
    float x0_em = 0.0f;
    float y0_em = 0.0f;
    float x1_em = 0.0f;
    float y1_em = 0.0f;
    float italic_corr_em = 0.0f;
    float top_accent_x_em = 0.0f;
    bool has_top_accent = false;
    bool is_extended_shape = false;
};

// Maps an ASCII / Greek base codepoint into the requested Unicode Mathematical Alphanumeric
// block (including BMP holes such as U+210E, U+211D, U+2115, U+2131, etc.).
uint32_t map_math_codepoint(uint32_t cp, MathVariant variant);

class MathFont
{
  public:
    MathFont();
    ~MathFont();

    MathFont(const MathFont&) = delete;
    MathFont& operator=(const MathFont&) = delete;
    MathFont(MathFont&&) noexcept;
    MathFont& operator=(MathFont&&) noexcept;

    bool load_file(const std::string& path, std::string* err = nullptr);
    bool load_memory(std::vector<uint8_t> bytes, std::string* err = nullptr);
    // Loads without copying; caller must keep backing storage alive while MathFont is in use.
    bool load_memory_view(std::span<const uint8_t> bytes, std::string* err = nullptr);
    bool load_embedded_default(std::string* err = nullptr);
    // Precedence: FEX_FONT env var -> embedded default font -> system font search.
    bool load_default(std::string* err = nullptr);

    static bool has_embedded_default_font();
    static std::string find_default_font();

    bool is_loaded() const
    {
        return loaded_ && impl_ != nullptr;
    }
    bool has_math_table() const
    {
        return has_math_;
    }
    int units_per_em() const
    {
        return math_.units_per_em;
    }
    const MathConstants& math() const
    {
        return math_;
    }
    uint16_t min_connector_overlap() const
    {
        return min_connector_overlap_;
    }
    float min_connector_overlap_em() const
    {
        return static_cast<float>(min_connector_overlap_) / static_cast<float>(math_.units_per_em);
    }

    uint32_t glyph_for_codepoint(uint32_t cp) const;
    GlyphMetrics glyph_metrics(uint32_t gid) const;
    const GlyphConstruction* vertical_construction(uint32_t gid) const;
    const GlyphConstruction* horizontal_construction(uint32_t gid) const;

    // Opaque pointer to internal stbtt_fontinfo so public headers stay stb-free.
    const void* stb_fontinfo() const;

    const std::string& path() const
    {
        return path_;
    }

  private:
    bool init_from_buffer(const uint8_t* ptr, size_t size, std::string* err);

    struct Impl;
    std::vector<uint8_t> data_;
    std::string path_;
    bool loaded_ = false;
    bool has_math_ = false;
    MathConstants math_{};
    uint16_t min_connector_overlap_ = 0;

    std::unordered_map<uint16_t, int16_t> italics_corrections_;
    std::unordered_map<uint16_t, int16_t> top_accent_attachments_;
    std::unordered_map<uint16_t, bool> extended_shapes_;
    std::unordered_map<uint16_t, GlyphConstruction> vertical_constructions_;
    std::unordered_map<uint16_t, GlyphConstruction> horizontal_constructions_;

    std::unique_ptr<Impl> impl_;
};

} // namespace fex
