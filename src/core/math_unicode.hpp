// Shared symbol/operator tables, AST builders, and helpers used by both parsers.
#pragma once

#include "arena.hpp"
#include "ast.hpp"

#include <cstdint>
#include <string_view>
#include <vector>

namespace fex::detail
{

struct SymbolInfo
{
    std::string_view name;
    uint32_t codepoint;
    AtomClass atom_class = AtomClass::Ord;
    MathVariant variant = MathVariant::Normal;
    bool is_large_op = false;
};

// Looks up a named math symbol (Greek letters, operators, arrows, relations, big ops).
const SymbolInfo* lookup_symbol(std::string_view name);

// Looks up a named upright operator (sin, cos, lim, max, det, ...).
// Returns true and sets has_limits if the operator places limits above/below in Display style.
bool lookup_operator(std::string_view name, bool& has_limits);

// Looks up a named combining accent (hat, bar, vec, tilde, dot, ddot, ...).
bool lookup_accent(std::string_view name, uint32_t& out_cp, bool& default_wide);

// Looks up a delimiter keyword (langle, rangle, lfloor, rfloor, lceil, rceil, vert, Vert, ...).
bool lookup_delimiter(std::string_view name, uint32_t& out_cp);

// Looks up a math style variant name (bf/mathbf, bb/mathbb, cal/mathcal, ...).
bool lookup_variant(std::string_view name, MathVariant& out_variant);

struct MatrixSpec
{
    uint32_t left_delim = 0;
    uint32_t right_delim = 0;
    bool is_cases = false;
    bool is_aligned = false;
};

// Looks up a FeX or LaTeX matrix/grid specification (pmat, pmatrix, cases, aligned, ...).
bool lookup_matrix_spec(std::string_view name, MatrixSpec& out, bool fex_only = false);

// Shared parser helpers operating on arena-allocated AST nodes.
Node* apply_variant(Node* n, MathVariant v);
Node* build_matrix_from_rows(Arena& arena, const std::vector<std::vector<Node*>>& rows, const MatrixSpec& spec);
Node* merge_primes_into_sup(Arena& arena, Node* sup, const std::vector<Node*>& primes);

// AST builder helpers shared by both FeX and LaTeX parsers.
Node* make_row(Arena& arena, Node* const* items, uint32_t count);
Node* make_symbol(Arena& arena, uint32_t cp, AtomClass cls = AtomClass::Ord, MathVariant var = MathVariant::Auto,
                  bool large_op = false);
// A symbol typed as a Unicode character: same as its name if it has one ("∑" is sum, "α" is alpha).
Node* make_unicode_symbol(Arena& arena, uint32_t cp);
Node* make_text(Arena& arena, std::string_view text, MathVariant var = MathVariant::Normal, bool is_op = false,
                AtomClass cls = AtomClass::Ord);
Node* make_frac(Arena& arena, Node* num, Node* den, bool has_bar = true);
Node* make_sqrt(Arena& arena, Node* body, Node* degree = nullptr);
Node* make_scripts(Arena& arena, Node* base, Node* sub, Node* sup, LimitsMode limits = LimitsMode::Auto);
Node* make_delimited(Arena& arena, uint32_t left_cp, uint32_t right_cp, Node* body);
Node* make_accent(Arena& arena, uint32_t accent_cp, Node* body, bool wide);
Node* make_over_under(Arena& arena, OverUnderKind kind, Node* body, Node* annotation);
Node* make_matrix(Arena& arena, uint32_t rows, uint32_t cols, Node** cells, uint32_t left_delim, uint32_t right_delim,
                  bool is_cases, bool is_aligned);
Node* make_space(Arena& arena, float mu);
Node* make_style(Arena& arena, MathStyle style, Node* body);

// Normalizes a sequence of nodes into a single node (empty row if 0, direct node if 1).
Node* simplify_row(Arena& arena, Node* const* items, uint32_t count);

// Checks whether a node should default to Limits above/below in Display style.
bool is_default_limits_base(const Node* base);

// Decodes one UTF-8 codepoint from sv starting at pos; advances pos.
uint32_t decode_utf8(std::string_view sv, size_t& pos);

} // namespace fex::detail
