// TeX Appendix G box layout engine producing a resolution-independent DrawList.
#pragma once

#include "ast.hpp"
#include "font.hpp"

#include <cstdint>
#include <vector>

namespace fex
{

// All coordinates are in em units: x points right, y points up, baseline is y = 0.
struct GlyphInstance
{
    uint32_t glyph_id = 0;
    float x = 0.0f;
    float y = 0.0f;
    float scale = 1.0f;
    uint32_t color = 0x111111FFu;
};

// (x, y) is the bottom-left corner in Y-up em units, h > 0.
struct RuleRect
{
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    uint32_t color = 0x111111FFu;
};

struct DrawList
{
    std::vector<GlyphInstance> glyphs;
    std::vector<RuleRect> rules;
    float width = 0.0f;
    float ascent = 0.0f;
    float descent = 0.0f; // positive downward magnitude
    float axis_height = 0.0f;
};

struct LayoutOptions
{
    MathStyle base_style = MathStyle::Display;
    uint32_t default_color = 0x111111FFu;
};

DrawList layout_equation(const Node* root, const MathFont& font, const LayoutOptions& opt = {});

} // namespace fex
