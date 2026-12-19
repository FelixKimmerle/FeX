// Accessors for the optional build-time embedded default TrueType math font.
#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace fex::detail
{

std::span<const uint8_t> embedded_default_font_bytes();
std::string_view embedded_default_font_name();

} // namespace fex::detail
