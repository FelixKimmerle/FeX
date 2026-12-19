// Bounds-checked OpenType MATH v1.0 binary table parser for TrueType fonts.
#pragma once

#include "font.hpp"

#include <cstdint>
#include <unordered_map>

namespace fex::detail
{

struct ParsedMathTable
{
    bool has_math = false;
    int units_per_em = 1000;
    MathConstants constants{};
    uint16_t min_connector_overlap = 0;

    std::unordered_map<uint16_t, int16_t> italics_corrections;
    std::unordered_map<uint16_t, int16_t> top_accent_attachments;
    std::unordered_map<uint16_t, bool> extended_shapes;
    std::unordered_map<uint16_t, GlyphConstruction> vertical_constructions;
    std::unordered_map<uint16_t, GlyphConstruction> horizontal_constructions;
};

ParsedMathTable parse_opentype_math(const uint8_t* data, size_t size);

} // namespace fex::detail
