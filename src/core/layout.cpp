#include "layout.hpp"

#include "math_unicode.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace fex
{
namespace
{

struct Box
{
    float width = 0.0f;
    float ascent = 0.0f;
    float descent = 0.0f; // positive downward magnitude
    float italic_corr = 0.0f;
    AtomClass atom_class = AtomClass::Ord;
    std::vector<GlyphInstance> glyphs;
    std::vector<RuleRect> rules;

    void shift(float dx, float dy)
    {
        for (auto& g : glyphs)
        {
            g.x += dx;
            g.y += dy;
        }
        for (auto& r : rules)
        {
            r.x += dx;
            r.y += dy;
        }
    }

    void append(const Box& other, float dx, float dy)
    {
        glyphs.reserve(glyphs.size() + other.glyphs.size());
        for (auto g : other.glyphs)
        {
            g.x += dx;
            g.y += dy;
            glyphs.push_back(g);
        }
        rules.reserve(rules.size() + other.rules.size());
        for (auto r : other.rules)
        {
            r.x += dx;
            r.y += dy;
            rules.push_back(r);
        }
    }

    void include_y_range(float y_top, float y_bot)
    {
        if (y_top > ascent)
        {
            ascent = y_top;
        }
        if (-y_bot > descent)
        {
            descent = -y_bot;
        }
    }
};

bool is_display_style(MathStyle s)
{
    return s == MathStyle::Display || s == MathStyle::DisplayCramped;
}

bool is_cramped(MathStyle s)
{
    return (static_cast<uint8_t>(s) & 1u) != 0;
}

MathStyle cramp(MathStyle s)
{
    return static_cast<MathStyle>(static_cast<uint8_t>(s) | 1u);
}

MathStyle sup_style(MathStyle s)
{
    const bool c = is_cramped(s);
    switch (s)
    {
    case MathStyle::Display:
    case MathStyle::DisplayCramped:
    case MathStyle::Text:
    case MathStyle::TextCramped:
        return c ? MathStyle::ScriptCramped : MathStyle::Script;
    default:
        return c ? MathStyle::ScriptScriptCramped : MathStyle::ScriptScript;
    }
}

MathStyle sub_style(MathStyle s)
{
    switch (s)
    {
    case MathStyle::Display:
    case MathStyle::DisplayCramped:
    case MathStyle::Text:
    case MathStyle::TextCramped:
        return MathStyle::ScriptCramped;
    default:
        return MathStyle::ScriptScriptCramped;
    }
}

MathStyle frac_num_style(MathStyle s)
{
    switch (s)
    {
    case MathStyle::Display:
    case MathStyle::DisplayCramped:
        return is_cramped(s) ? MathStyle::TextCramped : MathStyle::Text;
    case MathStyle::Text:
    case MathStyle::TextCramped:
        return is_cramped(s) ? MathStyle::ScriptCramped : MathStyle::Script;
    default:
        return MathStyle::ScriptScriptCramped;
    }
}

MathStyle frac_den_style(MathStyle s)
{
    switch (s)
    {
    case MathStyle::Display:
    case MathStyle::DisplayCramped:
        return MathStyle::TextCramped;
    case MathStyle::Text:
    case MathStyle::TextCramped:
        return MathStyle::ScriptCramped;
    default:
        return MathStyle::ScriptScriptCramped;
    }
}

// TeX spacing table in mu (18 mu = 1 em). Negative value means only in Display/Text styles.
// Rows = left atom class, Cols = right atom class: Ord, Op, Bin, Rel, Open, Close, Punct, Inner
constexpr int8_t kSpaceMu[8][8] = {
    // Ord Op Bin Rel Open Close Punct Inner
    {0, 3, -4, -5, 0, 0, 0, -3},     // Ord
    {3, 3, 0, -5, 0, 0, 0, -3},      // Op
    {-4, -4, 0, 0, -4, 0, 0, -4},    // Bin
    {-5, -5, 0, 0, -5, 0, 0, -5},    // Rel
    {0, 0, 0, 0, 0, 0, 0, 0},        // Open
    {0, 3, -4, -5, 0, 0, 0, -3},     // Close
    {-3, -3, 0, -3, -3, -3, -3, -3}, // Punct
    {-3, 3, -4, -5, -3, 0, -3, -3},  // Inner
};

class LayoutEngine
{
  public:
    LayoutEngine(const MathFont& font, const LayoutOptions& opt)
        : font_(font), mc_(font.math()), color_(opt.default_color)
    {
    }

    DrawList run(const Node* root, MathStyle base_style)
    {
        DrawList dl;
        dl.axis_height = mc_.to_em(mc_.axis_height);
        if (!root)
        {
            return dl;
        }
        Box b = layout_node(root, base_style);
        dl.glyphs = std::move(b.glyphs);
        dl.rules = std::move(b.rules);
        dl.width = std::max(0.0f, b.width);
        dl.ascent = std::max(0.0f, b.ascent);
        dl.descent = std::max(0.0f, b.descent);
        return dl;
    }

  private:
    const MathFont& font_;
    const MathConstants& mc_;
    uint32_t color_;

    float style_scale(MathStyle s) const
    {
        switch (s)
        {
        case MathStyle::Display:
        case MathStyle::DisplayCramped:
        case MathStyle::Text:
        case MathStyle::TextCramped:
            return 1.0f;
        case MathStyle::Script:
        case MathStyle::ScriptCramped:
            return static_cast<float>(mc_.script_percent_scale_down) / 100.0f;
        case MathStyle::ScriptScript:
        case MathStyle::ScriptScriptCramped:
            return static_cast<float>(mc_.script_script_percent_scale_down) / 100.0f;
        }
        return 1.0f;
    }

    float mu_to_em(float mu, MathStyle s) const
    {
        return (mu / 18.0f) * style_scale(s);
    }

    float atom_space(AtomClass left, AtomClass right, MathStyle s) const
    {
        const int8_t raw = kSpaceMu[static_cast<size_t>(left)][static_cast<size_t>(right)];
        if (raw == 0)
        {
            return 0.0f;
        }
        if (raw < 0)
        {
            if (s != MathStyle::Display && s != MathStyle::DisplayCramped && s != MathStyle::Text &&
                s != MathStyle::TextCramped)
            {
                return 0.0f;
            }
            return mu_to_em(static_cast<float>(-raw), s);
        }
        return mu_to_em(static_cast<float>(raw), s);
    }

    Box make_glyph_box(uint32_t gid, float scale, AtomClass cls) const
    {
        Box b;
        b.atom_class = cls;
        if (gid == 0)
        {
            return b;
        }
        const GlyphMetrics gm = font_.glyph_metrics(gid);
        b.width = gm.advance_em * scale;
        b.ascent = std::max(0.0f, gm.y1_em * scale);
        b.descent = std::max(0.0f, -gm.y0_em * scale);
        b.italic_corr = gm.italic_corr_em * scale;
        b.glyphs.push_back(GlyphInstance{gid, 0.0f, 0.0f, scale, color_});
        return b;
    }

    void center_on_axis_box(Box& b, float axis_y) const
    {
        const float mid = 0.5f * (b.ascent - b.descent);
        const float dy = axis_y - mid;
        b.shift(0.0f, dy);
        b.ascent += dy;
        b.descent -= dy;
    }

    static float measure_assembly_advance(const std::vector<GlyphPart>& assembly, size_t repeat, float inv_upm,
                                          float scale, float min_overlap)
    {
        float total = 0.0f;
        bool first = true;
        float prev_end = 0.0f;
        for (const auto& part : assembly)
        {
            const size_t copies = part.is_extender ? repeat : 1;
            for (size_t k = 0; k < copies; ++k)
            {
                const float full = static_cast<float>(part.full_advance) * inv_upm * scale;
                const float sc = static_cast<float>(part.start_connector) * inv_upm * scale;
                const float ec = static_cast<float>(part.end_connector) * inv_upm * scale;
                if (!first)
                {
                    const float max_ov = std::min(prev_end, sc);
                    const float ov = std::max(std::min(max_ov, min_overlap), max_ov * 0.5f);
                    total -= ov;
                }
                total += full;
                prev_end = ec;
                first = false;
            }
        }
        return total;
    }

    static size_t choose_assembly_repeat(const std::vector<GlyphPart>& assembly, float target_advance, float inv_upm,
                                         float scale, float min_overlap)
    {
        const bool has_extender = std::any_of(assembly.begin(), assembly.end(),
                                              [](const GlyphPart& p)
                                              {
                                                  return p.is_extender;
                                              });
        if (!has_extender)
        {
            return 0;
        }
        size_t repeat = 0;
        while (repeat < 64 &&
               measure_assembly_advance(assembly, repeat, inv_upm, scale, min_overlap) + 1e-4f < target_advance)
        {
            ++repeat;
        }
        return repeat;
    }

    Box wrap_with_delimiters(const Box& inner, uint32_t left_cp, uint32_t right_cp, float target_h, float pad_x,
                             float scale) const
    {
        Box out;
        out.atom_class = AtomClass::Inner;
        float x = 0.0f;
        out.ascent = inner.ascent;
        out.descent = inner.descent;

        if (left_cp != 0)
        {
            Box lb = build_vertical_glyph(left_cp, target_h, scale, true, AtomClass::Open);
            out.append(lb, x, 0.0f);
            out.ascent = std::max(out.ascent, lb.ascent);
            out.descent = std::max(out.descent, lb.descent);
            x += lb.width + pad_x;
        }
        out.append(inner, x, 0.0f);
        x += inner.width;
        if (right_cp != 0)
        {
            x += pad_x;
            Box rb = build_vertical_glyph(right_cp, target_h, scale, true, AtomClass::Close);
            out.append(rb, x, 0.0f);
            out.ascent = std::max(out.ascent, rb.ascent);
            out.descent = std::max(out.descent, rb.descent);
            x += rb.width;
        }
        out.width = x;
        return out;
    }

    // Builds a vertical glyph variant or multi-piece GlyphAssembly at least `target_h` em tall,
    // centered on `axis_height` (or anchored at bottom=0 if center_on_axis == false).
    Box build_vertical_glyph(uint32_t cp, float target_h, float scale, bool center_on_axis, AtomClass cls) const
    {
        const uint32_t base_gid = font_.glyph_for_codepoint(cp);
        if (base_gid == 0)
        {
            Box fallback;
            fallback.atom_class = cls;
            return fallback;
        }

        const auto* gc = font_.vertical_construction(base_gid);
        if (gc)
        {
            // 1. Try pre-drawn size variants (smallest one >= target_h)
            for (const auto& v : gc->variants)
            {
                const float vh = mc_.to_em_u(v.advance) * scale;
                if (vh + 1e-4f >= target_h)
                {
                    Box vb = make_glyph_box(v.glyph_id, scale, cls);
                    if (center_on_axis)
                    {
                        center_on_axis_box(vb, mc_.to_em(mc_.axis_height) * scale);
                    }
                    return vb;
                }
            }

            // 2. Multi-piece GlyphAssembly
            if (!gc->assembly.empty())
            {
                const float inv_upm = 1.0f / static_cast<float>(mc_.units_per_em);
                const float min_overlap = font_.min_connector_overlap_em() * scale;
                const size_t repeat = choose_assembly_repeat(gc->assembly, target_h, inv_upm, scale, min_overlap);

                Box ab;
                ab.atom_class = cls;
                float cursor_y = 0.0f;
                bool first = true;
                float prev_end = 0.0f;
                float max_w = 0.0f;
                float min_y = 0.0f;
                float max_y = 0.0f;

                for (const auto& part : gc->assembly)
                {
                    const size_t copies = part.is_extender ? repeat : 1;
                    for (size_t k = 0; k < copies; ++k)
                    {
                        const GlyphMetrics pm = font_.glyph_metrics(part.glyph_id);
                        const float full = static_cast<float>(part.full_advance) * inv_upm * scale;
                        const float sc = static_cast<float>(part.start_connector) * inv_upm * scale;
                        const float ec = static_cast<float>(part.end_connector) * inv_upm * scale;
                        if (!first)
                        {
                            const float max_ov = std::min(prev_end, sc);
                            const float ov = std::max(std::min(max_ov, min_overlap), max_ov * 0.5f);
                            cursor_y -= ov;
                        }
                        const float y_off = cursor_y - pm.y0_em * scale;
                        ab.glyphs.push_back(GlyphInstance{part.glyph_id, 0.0f, y_off, scale, color_});
                        max_w = std::max(max_w, pm.advance_em * scale);
                        if (first)
                        {
                            min_y = cursor_y;
                        }
                        max_y = std::max(max_y, cursor_y + full);
                        cursor_y += full;
                        prev_end = ec;
                        first = false;
                    }
                }

                ab.width = max_w;
                ab.italic_corr = static_cast<float>(gc->italic_correction) * inv_upm * scale;
                const float total_h = max_y - min_y;
                if (center_on_axis)
                {
                    const float axis = mc_.to_em(mc_.axis_height) * scale;
                    const float dy = axis - 0.5f * (min_y + max_y);
                    ab.shift(0.0f, dy);
                    ab.ascent = std::max(0.0f, max_y + dy);
                    ab.descent = std::max(0.0f, -(min_y + dy));
                }
                else
                {
                    ab.ascent = std::max(0.0f, total_h);
                    ab.descent = 0.0f;
                }
                return ab;
            }
        }

        // Fallback: largest variant or scaled base glyph
        Box b = make_glyph_box(base_gid, scale, cls);
        const float cur_h = b.ascent + b.descent;
        if (cur_h > 1e-4f && target_h > cur_h * 1.15f)
        {
            const float s_extra = target_h / cur_h;
            b = make_glyph_box(base_gid, scale * s_extra, cls);
        }
        if (center_on_axis)
        {
            center_on_axis_box(b, mc_.to_em(mc_.axis_height) * scale);
        }
        return b;
    }

    // Horizontal glyph variant / assembly (wide accents, over/underbraces)
    Box build_horizontal_glyph(uint32_t cp, float target_w, float scale, AtomClass cls) const
    {
        const uint32_t base_gid = font_.glyph_for_codepoint(cp);
        if (base_gid == 0)
        {
            return {};
        }
        const auto* gc = font_.horizontal_construction(base_gid);
        if (gc)
        {
            for (const auto& v : gc->variants)
            {
                const float vw = mc_.to_em_u(v.advance) * scale;
                if (vw + 1e-4f >= target_w)
                {
                    return make_glyph_box(v.glyph_id, scale, cls);
                }
            }
            if (!gc->assembly.empty())
            {
                const float inv_upm = 1.0f / static_cast<float>(mc_.units_per_em);
                const float min_overlap = font_.min_connector_overlap_em() * scale;
                const size_t repeat = choose_assembly_repeat(gc->assembly, target_w, inv_upm, scale, min_overlap);
                Box ab;
                ab.atom_class = cls;
                float cursor_x = 0.0f;
                bool first = true;
                float prev_end = 0.0f;
                for (const auto& part : gc->assembly)
                {
                    const size_t copies = part.is_extender ? repeat : 1;
                    for (size_t k = 0; k < copies; ++k)
                    {
                        const GlyphMetrics pm = font_.glyph_metrics(part.glyph_id);
                        const float full = static_cast<float>(part.full_advance) * inv_upm * scale;
                        const float sc = static_cast<float>(part.start_connector) * inv_upm * scale;
                        const float ec = static_cast<float>(part.end_connector) * inv_upm * scale;
                        if (!first)
                        {
                            const float max_ov = std::min(prev_end, sc);
                            const float ov = std::max(std::min(max_ov, min_overlap), max_ov * 0.5f);
                            cursor_x -= ov;
                        }
                        ab.glyphs.push_back(GlyphInstance{part.glyph_id, cursor_x, 0.0f, scale, color_});
                        ab.include_y_range(pm.y1_em * scale, pm.y0_em * scale);
                        cursor_x += full;
                        prev_end = ec;
                        first = false;
                    }
                }
                ab.width = cursor_x;
                return ab;
            }
            if (!gc->variants.empty())
            {
                return make_glyph_box(gc->variants.back().glyph_id, scale, cls);
            }
        }
        return make_glyph_box(base_gid, scale, cls);
    }

    Box layout_node(const Node* n, MathStyle s) const
    {
        if (!n)
        {
            return {};
        }
        switch (n->kind)
        {
        case NodeKind::Row:
            return layout_row(n, s);
        case NodeKind::Symbol:
            return layout_symbol(n, s);
        case NodeKind::Text:
            return layout_text(n, s);
        case NodeKind::Frac:
            return layout_frac(n, s);
        case NodeKind::Sqrt:
            return layout_sqrt(n, s);
        case NodeKind::Scripts:
            return layout_scripts(n, s);
        case NodeKind::Delimited:
            return layout_delimited(n, s);
        case NodeKind::Accent:
            return layout_accent(n, s);
        case NodeKind::OverUnder:
            return layout_over_under(n, s);
        case NodeKind::Matrix:
            return layout_matrix(n, s);
        case NodeKind::Space: {
            Box b;
            b.width = mu_to_em(n->space.mu, s);
            return b;
        }
        case NodeKind::StyleChange:
            return layout_node(n->style_change.body, n->style_change.style);
        }
        return {};
    }

    Box layout_row(const Node* n, MathStyle s) const
    {
        const uint32_t count = n->row.count;
        if (count == 0)
        {
            return {};
        }

        // First pass: resolve effective atom classes (contextual Bin -> Ord per TeX rule 5/6)
        std::vector<AtomClass> classes(count);
        for (uint32_t i = 0; i < count; ++i)
        {
            classes[i] = n->row.items[i] ? n->row.items[i]->atom_class : AtomClass::Ord;
        }
        for (uint32_t i = 0; i < count; ++i)
        {
            if (classes[i] != AtomClass::Bin)
            {
                continue;
            }
            const bool prev_forces_ord = (i == 0) || classes[i - 1] == AtomClass::Bin ||
                                         classes[i - 1] == AtomClass::Op || classes[i - 1] == AtomClass::Rel ||
                                         classes[i - 1] == AtomClass::Open || classes[i - 1] == AtomClass::Punct;
            const bool next_forces_ord = (i + 1 == count) || classes[i + 1] == AtomClass::Rel ||
                                         classes[i + 1] == AtomClass::Close || classes[i + 1] == AtomClass::Punct;
            if (prev_forces_ord || next_forces_ord)
            {
                classes[i] = AtomClass::Ord;
            }
        }

        Box out;
        float cursor_x = 0.0f;
        bool have_prev = false;
        AtomClass prev_cls = AtomClass::Ord;
        float prev_ic = 0.0f;

        for (uint32_t i = 0; i < count; ++i)
        {
            const Node* child = n->row.items[i];
            if (!child)
            {
                continue;
            }
            const bool is_space = child->kind == NodeKind::Space;
            Box cb = layout_node(child, s);
            if (!is_space && have_prev)
            {
                // Apply TeX 8x8 inter-atom spacing.
                cursor_x += atom_space(prev_cls, classes[i], s);
            }
            out.append(cb, cursor_x, 0.0f);
            out.ascent = std::max(out.ascent, cb.ascent);
            out.descent = std::max(out.descent, cb.descent);
            cursor_x += cb.width;
            if (!is_space)
            {
                have_prev = true;
                prev_cls = classes[i];
                prev_ic = cb.italic_corr;
            }
        }
        out.width = cursor_x;
        out.italic_corr = prev_ic;
        out.atom_class = AtomClass::Ord;
        return out;
    }

    Box layout_symbol(const Node* n, MathStyle s) const
    {
        const float sc = style_scale(s);
        uint32_t cp = map_math_codepoint(n->symbol.codepoint, n->symbol.variant);
        uint32_t gid = font_.glyph_for_codepoint(cp);
        if (gid == 0 && cp != n->symbol.codepoint)
        {
            gid = font_.glyph_for_codepoint(n->symbol.codepoint);
        }
        if (n->symbol.is_large_op)
        {
            if (is_display_style(s))
            {
                const float min_h = mc_.to_em_u(mc_.display_operator_min_height) * sc;
                return build_vertical_glyph(n->symbol.codepoint, min_h, sc, /*center_on_axis=*/true, AtomClass::Op);
            }
            Box b = make_glyph_box(gid, sc, AtomClass::Op);
            center_on_axis_box(b, mc_.to_em(mc_.axis_height) * sc);
            return b;
        }
        return make_glyph_box(gid, sc, n->atom_class);
    }

    Box layout_text(const Node* n, MathStyle s) const
    {
        const float sc = style_scale(s);
        const std::string_view sv = n->text_view();
        Box out;
        out.atom_class = n->atom_class;
        float cursor_x = 0.0f;
        size_t pos = 0;
        while (pos < sv.size())
        {
            const uint32_t raw_cp = detail::decode_utf8(sv, pos);
            if (raw_cp == ' ')
            {
                cursor_x += 0.25f * sc;
                continue;
            }
            const uint32_t mapped = map_math_codepoint(raw_cp, n->text.variant);
            uint32_t gid = font_.glyph_for_codepoint(mapped);
            if (gid == 0)
            {
                gid = font_.glyph_for_codepoint(raw_cp);
            }
            Box gb = make_glyph_box(gid, sc, n->atom_class);
            out.append(gb, cursor_x, 0.0f);
            out.ascent = std::max(out.ascent, gb.ascent);
            out.descent = std::max(out.descent, gb.descent);
            cursor_x += gb.width;
        }
        out.width = cursor_x;
        return out;
    }

    Box layout_frac(const Node* n, MathStyle s) const
    {
        const float sc = style_scale(s);
        const bool disp = is_display_style(s);
        const float axis = mc_.to_em(mc_.axis_height) * sc;
        const float rule_t = n->frac.has_bar ? mc_.to_em(mc_.fraction_rule_thickness) * sc : 0.0f;

        Box num = layout_node(n->frac.num, frac_num_style(s));
        Box den = layout_node(n->frac.den, frac_den_style(s));

        float u =
            mc_.to_em(disp ? mc_.fraction_numerator_display_style_shift_up : mc_.fraction_numerator_shift_up) * sc;
        float v =
            mc_.to_em(disp ? mc_.fraction_denominator_display_style_shift_down : mc_.fraction_denominator_shift_down) *
            sc;
        if (n->frac.has_bar)
        {
            const float num_gap_min =
                mc_.to_em(disp ? mc_.fraction_num_display_style_gap_min : mc_.fraction_numerator_gap_min) * sc;
            const float den_gap_min =
                mc_.to_em(disp ? mc_.fraction_denom_display_style_gap_min : mc_.fraction_denominator_gap_min) * sc;
            const float bar_top = axis + 0.5f * rule_t;
            const float bar_bot = axis - 0.5f * rule_t;
            if ((u - num.descent) - bar_top < num_gap_min)
            {
                u = bar_top + num_gap_min + num.descent;
            }
            if (bar_bot - (den.ascent - v) < den_gap_min)
            {
                v = den.ascent + den_gap_min - bar_bot;
            }
        }
        else
        {
            const float gap_min = mc_.to_em(disp ? mc_.stack_display_style_gap_min : mc_.stack_gap_min) * sc;
            const float cur_gap = (u - num.descent) - (den.ascent - v);
            if (cur_gap < gap_min)
            {
                const float delta = 0.5f * (gap_min - cur_gap);
                u += delta;
                v += delta;
            }
        }

        const float pad_x = n->frac.has_bar ? 0.12f * sc : 0.0f;
        const float inner_w = std::max(num.width, den.width);
        const float bar_w = inner_w + 2.0f * pad_x;

        Box out;
        out.atom_class = AtomClass::Inner;
        const float num_x = 0.5f * (bar_w - num.width);
        const float den_x = 0.5f * (bar_w - den.width);
        out.append(num, num_x, u);
        out.append(den, den_x, -v);
        if (n->frac.has_bar)
        {
            out.rules.push_back(RuleRect{0.0f, axis - 0.5f * rule_t, bar_w, rule_t, color_});
        }

        out.width = bar_w;
        out.ascent = std::max(u + num.ascent, axis + 0.5f * rule_t);
        out.descent = std::max(v + den.descent, 0.5f * rule_t - axis);
        return out;
    }

    Box layout_sqrt(const Node* n, MathStyle s) const
    {
        const float sc = style_scale(s);
        const bool disp = is_display_style(s);
        const float rule_t = mc_.to_em(mc_.radical_rule_thickness) * sc;
        const float gap = mc_.to_em(disp ? mc_.radical_display_style_vertical_gap : mc_.radical_vertical_gap) * sc;
        const float extra_asc = mc_.to_em(mc_.radical_extra_ascender) * sc;

        Box body = layout_node(n->sqrt.body, cramp(s));
        const float target_h = body.ascent + body.descent + gap + rule_t;
        Box rad = build_vertical_glyph(0x221Au, target_h, sc, /*center_on_axis=*/false, AtomClass::Ord);

        // Align the bottom of the radical sign below the radicand with balanced clearance
        const float rad_h = rad.ascent + rad.descent;
        const float rad_bot = -(body.descent + 0.5f * std::max(0.0f, rad_h - target_h));
        const float rad_top = rad_bot + rad_h;
        const float bar_y = std::max(body.ascent + gap, rad_top - rule_t);
        const float rad_shift_y = (bar_y + rule_t) - rad.ascent;
        rad.shift(0.0f, rad_shift_y);

        const float body_pad_r = 0.08f * sc;
        const float body_x = rad.width;
        const float bar_w = body.width + body_pad_r;
        const float overbar_join = std::min(rad.width * 0.08f, rule_t * 0.75f);

        Box core;
        core.append(rad, 0.0f, 0.0f);
        core.append(body, body_x, 0.0f);
        core.rules.push_back(RuleRect{rad.width - overbar_join, bar_y, bar_w + overbar_join, rule_t, color_});
        core.width = rad.width + bar_w;
        core.ascent = bar_y + rule_t + extra_asc;
        core.descent = std::max(body.descent, -(rad_shift_y - rad.descent));
        core.atom_class = AtomClass::Ord;

        if (!n->sqrt.degree)
        {
            return core;
        }

        Box deg = layout_node(n->sqrt.degree, MathStyle::ScriptScript);
        const float kern_before = mc_.to_em(mc_.radical_kern_before_degree) * sc;
        const float kern_after = mc_.to_em(mc_.radical_kern_after_degree) * sc;
        const float raise_pct = static_cast<float>(mc_.radical_degree_bottom_raise_percent) / 100.0f;
        const float deg_y = -core.descent + raise_pct * (core.ascent + core.descent);

        const float core_x = std::max(0.0f, kern_before + deg.width + kern_after);
        const float deg_x = std::max(0.0f, core_x - kern_after - deg.width);

        Box out;
        out.atom_class = AtomClass::Ord;
        out.append(deg, deg_x, deg_y);
        out.append(core, core_x, 0.0f);
        out.width = core_x + core.width;
        out.ascent = std::max(core.ascent, deg_y + deg.ascent);
        out.descent = std::max(core.descent, -(deg_y - deg.descent));
        return out;
    }

    Box layout_scripts(const Node* n, MathStyle s) const
    {
        const float sc = style_scale(s);
        const Node* base_node = n->scripts.base;
        Box base = layout_node(base_node, s);

        bool use_limits = false;
        if (n->scripts.limits == LimitsMode::Limits)
        {
            use_limits = true;
        }
        else if (n->scripts.limits == LimitsMode::NoLimits)
        {
            use_limits = false;
        }
        else if (is_display_style(s) && detail::is_default_limits_base(base_node))
        {
            use_limits = true;
        }

        if (use_limits)
        {
            Box sup_b = n->scripts.sup ? layout_node(n->scripts.sup, sup_style(s)) : Box{};
            Box sub_b = n->scripts.sub ? layout_node(n->scripts.sub, sub_style(s)) : Box{};
            const float ic = base.italic_corr;
            const float max_w = std::max({base.width, sup_b.width, sub_b.width});

            Box out;
            out.atom_class = base.atom_class;
            const float base_x = 0.5f * (max_w - base.width);
            out.append(base, base_x, 0.0f);
            out.ascent = base.ascent;
            out.descent = base.descent;

            if (n->scripts.sup)
            {
                const float gap = std::max(mc_.to_em(mc_.upper_limit_gap_min) * sc,
                                           mc_.to_em(mc_.upper_limit_baseline_rise_min) * sc - sup_b.descent);
                const float sup_y = base.ascent + gap + sup_b.descent;
                const float sup_x = 0.5f * (max_w - sup_b.width) + 0.5f * ic;
                out.append(sup_b, sup_x, sup_y);
                out.ascent = std::max(out.ascent, sup_y + sup_b.ascent);
            }
            if (n->scripts.sub)
            {
                const float gap = std::max(mc_.to_em(mc_.lower_limit_gap_min) * sc,
                                           mc_.to_em(mc_.lower_limit_baseline_drop_min) * sc - sub_b.ascent);
                const float sub_y = -(base.descent + gap + sub_b.ascent);
                const float sub_x = 0.5f * (max_w - sub_b.width) - 0.5f * ic;
                out.append(sub_b, sub_x, sub_y);
                out.descent = std::max(out.descent, -(sub_y - sub_b.descent));
            }
            out.width = max_w;
            return out;
        }

        // Standard side-scripts (TeX Rule 18)
        Box sup_b = n->scripts.sup ? layout_node(n->scripts.sup, sup_style(s)) : Box{};
        Box sub_b = n->scripts.sub ? layout_node(n->scripts.sub, sub_style(s)) : Box{};
        const float space_after = mc_.to_em(mc_.space_after_script) * sc;
        const bool is_char = (base_node && base_node->kind == NodeKind::Symbol && !base_node->symbol.is_large_op);

        float u = 0.0f;
        float v = 0.0f;
        if (!is_char)
        {
            u = std::max(0.0f, base.ascent - mc_.to_em(mc_.superscript_baseline_drop_max) * sc);
            v = std::max(0.0f, base.descent + mc_.to_em(mc_.subscript_baseline_drop_min) * sc);
        }

        if (n->scripts.sup)
        {
            const float shift_up =
                mc_.to_em(is_cramped(s) ? mc_.superscript_shift_up_cramped : mc_.superscript_shift_up) * sc;
            const float sup_min = mc_.to_em(mc_.superscript_bottom_min) * sc;
            u = std::max({u, shift_up, sup_min + sup_b.descent});
        }
        if (n->scripts.sub)
        {
            const float shift_down = mc_.to_em(mc_.subscript_shift_down) * sc;
            const float sub_top_max = mc_.to_em(mc_.subscript_top_max) * sc;
            v = std::max({v, shift_down, sub_b.ascent - sub_top_max});
        }
        if (n->scripts.sup && n->scripts.sub)
        {
            const float gap_min = mc_.to_em(mc_.sub_superscript_gap_min) * sc;
            const float cur_gap = (u - sup_b.descent) - (sub_b.ascent - v);
            if (cur_gap < gap_min)
            {
                const float delta = gap_min - cur_gap;
                v += delta;
                const float max_sup_bot = mc_.to_em(mc_.superscript_bottom_max_with_subscript) * sc;
                const float psi = max_sup_bot - (u - sup_b.descent);
                if (psi > 0.0f)
                {
                    u += psi;
                    v -= psi;
                }
            }
        }

        Box out;
        out.atom_class = base.atom_class;
        out.append(base, 0.0f, 0.0f);
        out.ascent = base.ascent;
        out.descent = base.descent;

        float right_w = 0.0f;
        const float sup_x = base.width + base.italic_corr;
        // For integrals/large ops, tuck subscript slightly left by italic correction
        const float sub_x = (base_node && base_node->kind == NodeKind::Symbol && base_node->symbol.is_large_op)
                                ? std::max(base.width - base.italic_corr, 0.0f)
                                : base.width;
        if (n->scripts.sup)
        {
            out.append(sup_b, sup_x, u);
            out.ascent = std::max(out.ascent, u + sup_b.ascent);
            right_w = std::max(right_w, sup_x + sup_b.width + space_after);
        }
        if (n->scripts.sub)
        {
            out.append(sub_b, sub_x, -v);
            out.descent = std::max(out.descent, v + sub_b.descent);
            right_w = std::max(right_w, sub_x + sub_b.width + space_after);
        }
        out.width = std::max(base.width, right_w);
        return out;
    }

    Box layout_delimited(const Node* n, MathStyle s) const
    {
        const float sc = style_scale(s);
        const float axis = mc_.to_em(mc_.axis_height) * sc;
        Box body = layout_node(n->delimited.body, s);

        const float above = body.ascent - axis;
        const float below = body.descent + axis;
        const float raw_h = 2.0f * std::max(above, below);
        const float min_h = is_display_style(s)
                                ? std::max(raw_h, mc_.to_em_u(mc_.delimited_sub_formula_min_height) * sc * 0.72f)
                                : raw_h;
        const float target_h = std::max(min_h, raw_h);
        return wrap_with_delimiters(body, n->delimited.left_cp, n->delimited.right_cp, target_h, 0.0f, sc);
    }

    Box layout_accent(const Node* n, MathStyle s) const
    {
        const float sc = style_scale(s);
        Box base = layout_node(n->accent.body, cramp(s));
        Box acc;
        if (n->accent.wide)
        {
            acc = build_horizontal_glyph(n->accent.accent_cp, base.width, sc, AtomClass::Ord);
        }
        else
        {
            const uint32_t gid = font_.glyph_for_codepoint(n->accent.accent_cp);
            acc = make_glyph_box(gid, sc, AtomClass::Ord);
        }

        // Compute horizontal accent alignment via MathTopAccentAttachment
        float base_attach = 0.5f * base.width;
        if (n->accent.body && n->accent.body->kind == NodeKind::Symbol && !base.glyphs.empty())
        {
            const GlyphMetrics gm = font_.glyph_metrics(base.glyphs[0].glyph_id);
            base_attach = gm.top_accent_x_em * sc;
        }
        float acc_attach = 0.5f * acc.width;
        if (!acc.glyphs.empty())
        {
            const GlyphMetrics am = font_.glyph_metrics(acc.glyphs[0].glyph_id);
            acc_attach = am.top_accent_x_em * sc;
        }

        const float acc_x = base_attach - acc_attach;
        const float base_h = std::min(base.ascent, mc_.to_em(mc_.accent_base_height) * sc);
        const float acc_y = base.ascent - base_h;

        Box out;
        out.atom_class = AtomClass::Ord;
        out.append(base, 0.0f, 0.0f);
        out.append(acc, acc_x, acc_y);
        out.width = base.width;
        out.ascent = std::max(base.ascent, acc_y + acc.ascent);
        out.descent = base.descent;
        return out;
    }

    Box layout_over_under(const Node* n, MathStyle s) const
    {
        const float sc = style_scale(s);
        Box body = layout_node(n->over_under.body, n->over_under.op_kind == OverUnderKind::Overline ? cramp(s) : s);

        Box out;
        out.atom_class = n->atom_class;

        if (n->over_under.op_kind == OverUnderKind::Overline)
        {
            const float gap = mc_.to_em(mc_.overbar_vertical_gap) * sc;
            const float t = mc_.to_em(mc_.overbar_rule_thickness) * sc;
            const float extra = mc_.to_em(mc_.overbar_extra_ascender) * sc;
            out.append(body, 0.0f, 0.0f);
            out.rules.push_back(RuleRect{0.0f, body.ascent + gap, body.width, t, color_});
            out.width = body.width;
            out.ascent = body.ascent + gap + t + extra;
            out.descent = body.descent;
            return out;
        }
        if (n->over_under.op_kind == OverUnderKind::Underline)
        {
            const float gap = mc_.to_em(mc_.underbar_vertical_gap) * sc;
            const float t = mc_.to_em(mc_.underbar_rule_thickness) * sc;
            const float extra = mc_.to_em(mc_.underbar_extra_descender) * sc;
            out.append(body, 0.0f, 0.0f);
            out.rules.push_back(RuleRect{0.0f, -(body.descent + gap + t), body.width, t, color_});
            out.width = body.width;
            out.ascent = body.ascent;
            out.descent = body.descent + gap + t + extra;
            return out;
        }
        if (n->over_under.op_kind == OverUnderKind::Overbrace || n->over_under.op_kind == OverUnderKind::Underbrace)
        {
            const bool over = n->over_under.op_kind == OverUnderKind::Overbrace;
            const uint32_t brace_cp = over ? 0x23DEu : 0x23DFu;
            Box br = build_horizontal_glyph(brace_cp, body.width, sc, AtomClass::Ord);
            const float gap = mc_.to_em(over ? mc_.overbar_vertical_gap : mc_.underbar_vertical_gap) * sc;
            const float w = std::max(body.width, br.width);
            out.append(body, 0.5f * (w - body.width), 0.0f);
            float br_y = over ? (body.ascent + gap + br.descent) : -(body.descent + gap + br.ascent);
            out.append(br, 0.5f * (w - br.width), br_y);
            out.ascent = over ? (br_y + br.ascent) : body.ascent;
            out.descent = over ? body.descent : -(br_y - br.descent);
            if (n->over_under.annotation)
            {
                Box ann = layout_node(n->over_under.annotation, MathStyle::Script);
                const float w2 = std::max(w, ann.width);
                if (w2 > w)
                {
                    out.shift(0.5f * (w2 - w), 0.0f);
                }
                const float ann_y = over ? (out.ascent + gap + ann.descent) : -(out.descent + gap + ann.ascent);
                out.append(ann, 0.5f * (w2 - ann.width), ann_y);
                out.ascent = std::max(out.ascent, ann_y + ann.ascent);
                out.descent = std::max(out.descent, -(ann_y - ann.descent));
                out.width = w2;
            }
            else
            {
                out.width = w;
            }
            return out;
        }

        // Overset / Underset
        const bool over = n->over_under.op_kind == OverUnderKind::Overset;
        Box ann = layout_node(n->over_under.annotation, MathStyle::Script);
        const float gap = mc_.to_em(over ? mc_.upper_limit_gap_min : mc_.lower_limit_gap_min) * sc;
        const float w = std::max(body.width, ann.width);
        out.append(body, 0.5f * (w - body.width), 0.0f);
        const float ann_y = over ? (body.ascent + gap + ann.descent) : -(body.descent + gap + ann.ascent);
        out.append(ann, 0.5f * (w - ann.width), ann_y);
        out.width = w;
        out.ascent = std::max(body.ascent, ann_y + ann.ascent);
        out.descent = std::max(body.descent, -(ann_y - ann.descent));
        return out;
    }

    Box layout_matrix(const Node* n, MathStyle s) const
    {
        const uint32_t R = n->matrix.rows;
        const uint32_t C = n->matrix.cols;
        if (R == 0 || C == 0)
        {
            return {};
        }

        const float sc = style_scale(s);
        const float axis = mc_.to_em(mc_.axis_height) * sc;
        const MathStyle cell_style =
            (n->matrix.is_aligned || n->matrix.is_cases) ? s : (is_display_style(s) ? MathStyle::Text : s);

        std::vector<Box> cells(size_t(R) * size_t(C));
        std::vector<float> col_w(C, 0.0f);
        std::vector<float> row_asc(R, 0.5f * sc);
        std::vector<float> row_desc(R, 0.2f * sc);

        for (uint32_t r = 0; r < R; ++r)
        {
            for (uint32_t c = 0; c < C; ++c)
            {
                Box b = layout_node(n->matrix.cells[r * C + c], cell_style);
                col_w[c] = std::max(col_w[c], b.width);
                row_asc[r] = std::max(row_asc[r], b.ascent);
                row_desc[r] = std::max(row_desc[r], b.descent);
                cells[r * C + c] = std::move(b);
            }
        }

        const float col_gap = n->matrix.is_aligned ? 0.2f * sc : (n->matrix.is_cases ? 0.9f * sc : 0.6f * sc);
        const float row_gap = 0.35f * sc;

        float total_w = 0.0f;
        for (uint32_t c = 0; c < C; ++c)
        {
            total_w += col_w[c];
            if (c + 1 < C)
            {
                total_w += col_gap;
            }
        }
        float total_h = 0.0f;
        for (uint32_t r = 0; r < R; ++r)
        {
            total_h += row_asc[r] + row_desc[r];
            if (r + 1 < R)
            {
                total_h += row_gap;
            }
        }

        Box grid;
        float top_y = axis + 0.5f * total_h;
        float cursor_y = top_y;
        for (uint32_t r = 0; r < R; ++r)
        {
            const float baseline_y = cursor_y - row_asc[r];
            float cursor_x = 0.0f;
            for (uint32_t c = 0; c < C; ++c)
            {
                const Box& b = cells[r * C + c];
                float dx = 0.0f;
                if (n->matrix.is_cases)
                {
                    dx = 0.0f; // left aligned
                }
                else if (n->matrix.is_aligned)
                {
                    dx = (c % 2 == 0) ? (col_w[c] - b.width) : 0.0f;
                }
                else
                {
                    dx = 0.5f * (col_w[c] - b.width);
                }
                grid.append(b, cursor_x + dx, baseline_y);
                cursor_x += col_w[c] + col_gap;
            }
            cursor_y -= row_asc[r] + row_desc[r] + row_gap;
        }
        grid.width = total_w;
        grid.ascent = std::max(0.0f, top_y);
        grid.descent = std::max(0.0f, -(axis - 0.5f * total_h));

        if (n->matrix.left_delim == 0 && n->matrix.right_delim == 0)
        {
            grid.atom_class = AtomClass::Ord;
            return grid;
        }

        const float pad_x = 0.1f * sc;
        const float target_h = total_h + 0.1f * sc;
        return wrap_with_delimiters(grid, n->matrix.left_delim, n->matrix.right_delim, target_h, pad_x, sc);
    }
};

} // namespace

DrawList layout_equation(const Node* root, const MathFont& font, const LayoutOptions& opt)
{
    LayoutEngine engine(font, opt);
    return engine.run(root, opt.base_style);
}

} // namespace fex
