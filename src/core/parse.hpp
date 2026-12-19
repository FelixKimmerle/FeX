// Dual equation parsers (FeX keyboard syntax + LaTeX subset) and keyword metadata.
#pragma once

#include "arena.hpp"
#include "ast.hpp"

#include <string_view>
#include <vector>

namespace fex
{

// Keyboard-oriented FeX syntax (minimal Shift / backslash on US 75% layouts).
ParseResult parse_fex(std::string_view input, Arena& arena);

// Standard LaTeX math subset targeting the exact same AST.
ParseResult parse_latex(std::string_view input, Arena& arena);

// Read-only keyword metadata for CLI highlighting and Tab completion.
std::vector<std::string_view> known_symbol_names();
std::vector<std::string_view> known_operator_names();
std::vector<std::string_view> known_function_names();

} // namespace fex
