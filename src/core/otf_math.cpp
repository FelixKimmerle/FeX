#include "otf_math.hpp"

#include <vector>

namespace fex::detail
{
namespace
{

struct BigEndianReader
{
    const uint8_t* data = nullptr;
    size_t size = 0;

    bool in_bounds(size_t off, size_t count) const
    {
        return off <= size && count <= size - off;
    }

    bool u16(size_t off, uint16_t& out) const
    {
        if (!in_bounds(off, 2))
        {
            return false;
        }
        out = static_cast<uint16_t>((uint16_t(data[off]) << 8) | uint16_t(data[off + 1]));
        return true;
    }

    bool i16(size_t off, int16_t& out) const
    {
        uint16_t v = 0;
        if (!u16(off, v))
        {
            return false;
        }
        out = static_cast<int16_t>(v);
        return true;
    }

    bool u32(size_t off, uint32_t& out) const
    {
        if (!in_bounds(off, 4))
        {
            return false;
        }
        out = (uint32_t(data[off]) << 24) | (uint32_t(data[off + 1]) << 16) | (uint32_t(data[off + 2]) << 8) |
              uint32_t(data[off + 3]);
        return true;
    }

    bool mvr(size_t off, int16_t& val) const
    {
        // MathValueRecord = int16 value + uint16 deviceTableOffset (4 bytes)
        if (!in_bounds(off, 4))
        {
            return false;
        }
        return i16(off, val);
    }
};

std::vector<uint16_t> read_coverage(const BigEndianReader& r, size_t cov_off)
{
    std::vector<uint16_t> glyphs;
    uint16_t format = 0;
    if (!r.u16(cov_off, format))
    {
        return glyphs;
    }
    if (format == 1)
    {
        uint16_t count = 0;
        if (!r.u16(cov_off + 2, count) || !r.in_bounds(cov_off + 4, size_t(count) * 2))
        {
            return glyphs;
        }
        glyphs.reserve(count);
        for (uint16_t i = 0; i < count; ++i)
        {
            uint16_t gid = 0;
            r.u16(cov_off + 4 + size_t(i) * 2, gid);
            glyphs.push_back(gid);
        }
    }
    else if (format == 2)
    {
        uint16_t range_count = 0;
        if (!r.u16(cov_off + 2, range_count) || !r.in_bounds(cov_off + 4, size_t(range_count) * 6))
        {
            return glyphs;
        }
        for (uint16_t i = 0; i < range_count; ++i)
        {
            const size_t ro = cov_off + 4 + size_t(i) * 6;
            uint16_t start = 0, end = 0, start_idx = 0;
            r.u16(ro, start);
            r.u16(ro + 2, end);
            r.u16(ro + 4, start_idx);
            if (end < start)
            {
                continue;
            }
            const size_t needed = size_t(start_idx) + size_t(end - start) + 1;
            if (needed > glyphs.size())
            {
                glyphs.resize(needed, 0);
            }
            for (uint32_t g = start; g <= end; ++g)
            {
                glyphs[start_idx + (g - start)] = static_cast<uint16_t>(g);
            }
        }
    }
    return glyphs;
}

void read_value_table(const BigEndianReader& r, size_t table_off, std::unordered_map<uint16_t, int16_t>& dst)
{
    uint16_t cov_rel = 0, count = 0;
    if (!r.u16(table_off, cov_rel) || !r.u16(table_off + 2, count) || cov_rel == 0)
    {
        return;
    }
    auto glyphs = read_coverage(r, table_off + cov_rel);
    if (!r.in_bounds(table_off + 4, size_t(count) * 4))
    {
        return;
    }
    for (uint16_t i = 0; i < count && i < glyphs.size(); ++i)
    {
        int16_t val = 0;
        if (r.mvr(table_off + 4 + size_t(i) * 4, val))
        {
            dst[glyphs[i]] = val;
        }
    }
}

void read_constructions(const BigEndianReader& r, size_t var_off, size_t cov_rel, size_t offsets_off, uint16_t count,
                        std::unordered_map<uint16_t, GlyphConstruction>& dst)
{
    if (cov_rel == 0 || count == 0 || !r.in_bounds(offsets_off, size_t(count) * 2))
    {
        return;
    }
    auto glyphs = read_coverage(r, var_off + cov_rel);
    for (uint16_t i = 0; i < count && i < glyphs.size(); ++i)
    {
        uint16_t c_rel = 0;
        if (!r.u16(offsets_off + size_t(i) * 2, c_rel) || c_rel == 0)
        {
            continue;
        }
        const size_t c_off = var_off + c_rel;
        uint16_t asm_rel = 0, var_count = 0;
        if (!r.u16(c_off, asm_rel) || !r.u16(c_off + 2, var_count))
        {
            continue;
        }

        GlyphConstruction gc;
        if (r.in_bounds(c_off + 4, size_t(var_count) * 4))
        {
            gc.variants.reserve(var_count);
            for (uint16_t v = 0; v < var_count; ++v)
            {
                const size_t vo = c_off + 4 + size_t(v) * 4;
                GlyphVariant gv{};
                r.u16(vo, gv.glyph_id);
                r.u16(vo + 2, gv.advance);
                gc.variants.push_back(gv);
            }
        }

        if (asm_rel != 0)
        {
            const size_t a_off = c_off + asm_rel;
            int16_t ic = 0;
            uint16_t part_count = 0;
            if (r.mvr(a_off, ic) && r.u16(a_off + 4, part_count) && r.in_bounds(a_off + 6, size_t(part_count) * 10))
            {
                gc.italic_correction = ic;
                gc.assembly.reserve(part_count);
                for (uint16_t p = 0; p < part_count; ++p)
                {
                    const size_t po = a_off + 6 + size_t(p) * 10;
                    GlyphPart part{};
                    uint16_t flags = 0;
                    r.u16(po, part.glyph_id);
                    r.u16(po + 2, part.start_connector);
                    r.u16(po + 4, part.end_connector);
                    r.u16(po + 6, part.full_advance);
                    r.u16(po + 8, flags);
                    part.is_extender = (flags & 0x0001u) != 0;
                    gc.assembly.push_back(part);
                }
            }
        }

        dst[glyphs[i]] = std::move(gc);
    }
}

} // namespace

ParsedMathTable parse_opentype_math(const uint8_t* data, size_t size)
{
    ParsedMathTable out;
    BigEndianReader r{data, size};

    uint16_t num_tables = 0;
    if (!r.u16(4, num_tables) || !r.in_bounds(12, size_t(num_tables) * 16))
    {
        return out;
    }

    size_t head_off = 0, head_len = 0;
    size_t math_off = 0, math_len = 0;

    for (uint16_t i = 0; i < num_tables; ++i)
    {
        const size_t rec = 12 + size_t(i) * 16;
        uint32_t tag = 0, offset = 0, length = 0;
        r.u32(rec, tag);
        r.u32(rec + 8, offset);
        r.u32(rec + 12, length);
        if (!r.in_bounds(offset, length))
        {
            continue;
        }
        if (tag == 0x68656164u) // 'head'
        {
            head_off = offset;
            head_len = length;
        }
        else if (tag == 0x4D415448u) // 'MATH'
        {
            math_off = offset;
            math_len = length;
        }
    }

    if (head_len >= 20)
    {
        uint16_t upm = 1000;
        if (r.u16(head_off + 18, upm) && upm > 0)
        {
            out.units_per_em = upm;
            out.constants.units_per_em = upm;
        }
    }

    if (math_len < 10)
    {
        return out;
    }

    uint16_t major = 0, minor = 0, const_rel = 0, glyph_info_rel = 0, var_rel = 0;
    if (!r.u16(math_off, major) || !r.u16(math_off + 2, minor) || !r.u16(math_off + 4, const_rel) ||
        !r.u16(math_off + 6, glyph_info_rel) || !r.u16(math_off + 8, var_rel))
    {
        return out;
    }
    if (major != 1)
    {
        return out;
    }
    (void)minor;

    // 1. MathConstants (214 bytes exact)
    if (const_rel != 0 && r.in_bounds(math_off + const_rel, 214))
    {
        MathConstants& mc = out.constants;
        size_t p = math_off + const_rel;
        r.i16(p, mc.script_percent_scale_down);
        r.i16(p + 2, mc.script_script_percent_scale_down);
        r.u16(p + 4, mc.delimited_sub_formula_min_height);
        r.u16(p + 6, mc.display_operator_min_height);
        p += 8;

        int16_t* const records[] = {
            &mc.math_leading,
            &mc.axis_height,
            &mc.accent_base_height,
            &mc.flattened_accent_base_height,
            &mc.subscript_shift_down,
            &mc.subscript_top_max,
            &mc.subscript_baseline_drop_min,
            &mc.superscript_shift_up,
            &mc.superscript_shift_up_cramped,
            &mc.superscript_bottom_min,
            &mc.superscript_baseline_drop_max,
            &mc.sub_superscript_gap_min,
            &mc.superscript_bottom_max_with_subscript,
            &mc.space_after_script,
            &mc.upper_limit_gap_min,
            &mc.upper_limit_baseline_rise_min,
            &mc.lower_limit_gap_min,
            &mc.lower_limit_baseline_drop_min,
            &mc.stack_top_shift_up,
            &mc.stack_top_display_style_shift_up,
            &mc.stack_bottom_shift_down,
            &mc.stack_bottom_display_style_shift_down,
            &mc.stack_gap_min,
            &mc.stack_display_style_gap_min,
            &mc.stretch_stack_top_shift_up,
            &mc.stretch_stack_bottom_shift_down,
            &mc.stretch_stack_gap_above_min,
            &mc.stretch_stack_gap_below_min,
            &mc.fraction_numerator_shift_up,
            &mc.fraction_numerator_display_style_shift_up,
            &mc.fraction_denominator_shift_down,
            &mc.fraction_denominator_display_style_shift_down,
            &mc.fraction_numerator_gap_min,
            &mc.fraction_num_display_style_gap_min,
            &mc.fraction_rule_thickness,
            &mc.fraction_denominator_gap_min,
            &mc.fraction_denom_display_style_gap_min,
            &mc.skewed_fraction_horizontal_gap,
            &mc.skewed_fraction_vertical_gap,
            &mc.overbar_vertical_gap,
            &mc.overbar_rule_thickness,
            &mc.overbar_extra_ascender,
            &mc.underbar_vertical_gap,
            &mc.underbar_rule_thickness,
            &mc.underbar_extra_descender,
            &mc.radical_vertical_gap,
            &mc.radical_display_style_vertical_gap,
            &mc.radical_rule_thickness,
            &mc.radical_extra_ascender,
            &mc.radical_kern_before_degree,
            &mc.radical_kern_after_degree,
        };
        for (int16_t* dst : records)
        {
            r.mvr(p, *dst);
            p += 4;
        }
        r.i16(p, mc.radical_degree_bottom_raise_percent);
        out.has_math = true;
    }

    // 2. MathGlyphInfo
    if (glyph_info_rel != 0 && r.in_bounds(math_off + glyph_info_rel, 8))
    {
        const size_t gi = math_off + glyph_info_rel;
        uint16_t ic_rel = 0, ta_rel = 0, ext_rel = 0, kern_rel = 0;
        r.u16(gi, ic_rel);
        r.u16(gi + 2, ta_rel);
        r.u16(gi + 4, ext_rel);
        r.u16(gi + 6, kern_rel);
        (void)kern_rel;

        if (ic_rel != 0)
        {
            read_value_table(r, gi + ic_rel, out.italics_corrections);
        }
        if (ta_rel != 0)
        {
            read_value_table(r, gi + ta_rel, out.top_accent_attachments);
        }
        if (ext_rel != 0)
        {
            auto ext_glyphs = read_coverage(r, gi + ext_rel);
            for (uint16_t gid : ext_glyphs)
            {
                out.extended_shapes[gid] = true;
            }
        }
    }

    // 3. MathVariants
    if (var_rel != 0 && r.in_bounds(math_off + var_rel, 10))
    {
        const size_t vo = math_off + var_rel;
        uint16_t v_cov = 0, h_cov = 0, v_count = 0, h_count = 0;
        r.u16(vo, out.min_connector_overlap);
        r.u16(vo + 2, v_cov);
        r.u16(vo + 4, h_cov);
        r.u16(vo + 6, v_count);
        r.u16(vo + 8, h_count);

        const size_t v_offsets = vo + 10;
        const size_t h_offsets = v_offsets + size_t(v_count) * 2;
        read_constructions(r, vo, v_cov, v_offsets, v_count, out.vertical_constructions);
        read_constructions(r, vo, h_cov, h_offsets, h_count, out.horizontal_constructions);
    }

    return out;
}

} // namespace fex::detail
