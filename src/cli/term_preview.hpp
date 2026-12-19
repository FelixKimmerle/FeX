// Terminal Unicode Braille preview rendering, syntax highlighting, and Tab completion.
#pragma once

#include "render.hpp"

#include <string>
#include <vector>

namespace fex::cli
{

// Converts a rasterized RGBA8 equation image into Unicode Braille (2x4 dots per cell),
// scaled to fit within `max_cols` terminal columns with top/bottom blank margins trimmed.
std::string render_braille_preview(const ImageRGBA& img, ColorRGBA bg, int max_cols);

// Returns one ANSI SGR color code string per byte in `line` (always size == line.size()).
std::vector<std::string> highlight_equation(const std::string& line, bool latex_mode);

// Returns sorted completion candidates matching `prefix`.
std::vector<std::string> complete_equation(const std::string& prefix, bool latex_mode);

// Returns true if completing `name` should append an opening '('.
bool is_callable_name(const std::string& name, bool latex_mode);

} // namespace fex::cli
