#include "embedded_font.hpp"

namespace fex::detail
{

#ifdef FEX_EMBED_FONT
namespace
{

// clang-format off
alignas(16) const uint8_t kEmbeddedMathFontData[] = {
#include "fex_default_font.inc"
};
// clang-format on

} // namespace

std::span<const uint8_t> embedded_default_font_bytes()
{
    return {kEmbeddedMathFontData, sizeof(kEmbeddedMathFontData)};
}

std::string_view embedded_default_font_name()
{
    return "DejaVuMathTeXGyre.ttf";
}
#else
std::span<const uint8_t> embedded_default_font_bytes()
{
    return {};
}

std::string_view embedded_default_font_name()
{
    return {};
}
#endif

} // namespace fex::detail
