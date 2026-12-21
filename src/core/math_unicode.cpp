#include "math_unicode.hpp"

#include "font.hpp"
#include "parse.hpp"

namespace fex
{
namespace
{

struct VariantBases
{
    uint32_t upper = 0;
    uint32_t lower = 0;
    uint32_t digit = 0;
    uint32_t greek_upper = 0;
    uint32_t greek_lower = 0;
};

struct CodepointHole
{
    MathVariant variant;
    uint32_t src;
    uint32_t dst;
};

// clang-format off
constexpr VariantBases kVariantBases[] = {
    {},                                               // Auto
    {},                                               // Normal
    {0x1D434u, 0x1D44Eu, 0x00000u, 0x1D6E2u, 0x1D6FCu}, // Italic
    {0x1D400u, 0x1D41Au, 0x1D7CEu, 0x1D6A8u, 0x1D6C2u}, // Bold
    {0x1D468u, 0x1D482u, 0x00000u, 0x1D71Cu, 0x1D736u}, // BoldItalic
    {0x1D538u, 0x1D552u, 0x1D7D8u, 0x00000u, 0x00000u}, // Blackboard
    {0x1D49Cu, 0x1D4B6u, 0x00000u, 0x00000u, 0x00000u}, // Calligraphic
    {0x1D504u, 0x1D51Eu, 0x00000u, 0x00000u, 0x00000u}, // Fraktur
    {0x1D670u, 0x1D68Au, 0x1D7F6u, 0x00000u, 0x00000u}, // Monospace
    {0x1D5A0u, 0x1D5BAu, 0x1D7E2u, 0x00000u, 0x00000u}, // Sans
};

constexpr CodepointHole kCodepointHoles[] = {
    // Italic BMP hole + Greek/partial variants
    {MathVariant::Italic, 'h',    0x210Eu}, {MathVariant::Italic, 0x2202, 0x1D715u},
    {MathVariant::Italic, 0x03F5, 0x1D716u}, {MathVariant::Italic, 0x03D1, 0x1D717u},
    {MathVariant::Italic, 0x03F0, 0x1D718u}, {MathVariant::Italic, 0x03D5, 0x1D719u},
    {MathVariant::Italic, 0x03F1, 0x1D71Au}, {MathVariant::Italic, 0x03D6, 0x1D71Bu},
    // Bold nabla/partial
    {MathVariant::Bold, 0x2207, 0x1D6C1u}, {MathVariant::Bold, 0x2202, 0x1D6DBu},
    // Blackboard BMP holes
    {MathVariant::Blackboard, 'C', 0x2102u}, {MathVariant::Blackboard, 'H', 0x210Du},
    {MathVariant::Blackboard, 'N', 0x2115u}, {MathVariant::Blackboard, 'P', 0x2119u},
    {MathVariant::Blackboard, 'Q', 0x211Au}, {MathVariant::Blackboard, 'R', 0x211Du},
    {MathVariant::Blackboard, 'Z', 0x2124u},
    // Calligraphic BMP holes
    {MathVariant::Calligraphic, 'B', 0x212Cu}, {MathVariant::Calligraphic, 'E', 0x2130u},
    {MathVariant::Calligraphic, 'F', 0x2131u}, {MathVariant::Calligraphic, 'H', 0x210Bu},
    {MathVariant::Calligraphic, 'I', 0x2110u}, {MathVariant::Calligraphic, 'L', 0x2112u},
    {MathVariant::Calligraphic, 'M', 0x2133u}, {MathVariant::Calligraphic, 'R', 0x211Bu},
    {MathVariant::Calligraphic, 'e', 0x212Fu}, {MathVariant::Calligraphic, 'g', 0x210Au},
    {MathVariant::Calligraphic, 'o', 0x2134u},
    // Fraktur BMP holes
    {MathVariant::Fraktur, 'C', 0x212Du}, {MathVariant::Fraktur, 'H', 0x210Cu},
    {MathVariant::Fraktur, 'I', 0x2111u}, {MathVariant::Fraktur, 'R', 0x211Cu},
    {MathVariant::Fraktur, 'Z', 0x2128u},
};
// clang-format on

} // namespace

uint32_t map_math_codepoint(uint32_t cp, MathVariant variant)
{
    const bool is_upper = cp >= 'A' && cp <= 'Z';
    const bool is_lower = cp >= 'a' && cp <= 'z';
    const bool is_digit = cp >= '0' && cp <= '9';
    const bool is_greek_upper = cp >= 0x0391 && cp <= 0x03A9;
    const bool is_greek_lower = cp >= 0x03B1 && cp <= 0x03C9;

    if (variant == MathVariant::Auto)
    {
        const bool greek_var =
            cp == 0x03F5 || cp == 0x03D1 || cp == 0x03D5 || cp == 0x03F0 || cp == 0x03F1 || cp == 0x03D6;
        variant = (is_upper || is_lower || is_greek_lower || greek_var) ? MathVariant::Italic : MathVariant::Normal;
    }

    const size_t idx = static_cast<size_t>(variant);
    if (variant == MathVariant::Normal || idx >= sizeof(kVariantBases) / sizeof(kVariantBases[0]))
    {
        return cp;
    }

    for (const auto& h : kCodepointHoles)
    {
        if (h.variant == variant && h.src == cp)
        {
            return h.dst;
        }
    }

    const VariantBases& b = kVariantBases[idx];
    if (is_upper && b.upper)
    {
        return b.upper + (cp - 'A');
    }
    if (is_lower && b.lower)
    {
        return b.lower + (cp - 'a');
    }
    if (is_digit && b.digit)
    {
        return b.digit + (cp - '0');
    }
    if (is_greek_upper && b.greek_upper)
    {
        return b.greek_upper + (cp - 0x0391u);
    }
    if (is_greek_lower && b.greek_lower)
    {
        return b.greek_lower + (cp - 0x03B1u);
    }
    return cp;
}

namespace detail
{
namespace
{

using AC = AtomClass;
using MV = MathVariant;

// clang-format off
constexpr SymbolInfo kSymbols[] = {
    // Lowercase Greek
    {"alpha", 0x03B1, AC::Ord, MV::Auto},   {"beta", 0x03B2, AC::Ord, MV::Auto},
    {"gamma", 0x03B3, AC::Ord, MV::Auto},   {"delta", 0x03B4, AC::Ord, MV::Auto},
    {"epsilon", 0x03F5, AC::Ord, MV::Auto}, {"varepsilon", 0x03B5, AC::Ord, MV::Auto},
    {"eps", 0x03F5, AC::Ord, MV::Auto},     {"zeta", 0x03B6, AC::Ord, MV::Auto},
    {"eta", 0x03B7, AC::Ord, MV::Auto},     {"theta", 0x03B8, AC::Ord, MV::Auto},
    {"vartheta", 0x03D1, AC::Ord, MV::Auto},{"iota", 0x03B9, AC::Ord, MV::Auto},
    {"kappa", 0x03BA, AC::Ord, MV::Auto},   {"lambda", 0x03BB, AC::Ord, MV::Auto},
    {"mu", 0x03BC, AC::Ord, MV::Auto},      {"nu", 0x03BD, AC::Ord, MV::Auto},
    {"xi", 0x03BE, AC::Ord, MV::Auto},      {"omicron", 0x03BF, AC::Ord, MV::Auto},
    {"pi", 0x03C0, AC::Ord, MV::Auto},      {"varpi", 0x03D6, AC::Ord, MV::Auto},
    {"rho", 0x03C1, AC::Ord, MV::Auto},     {"varrho", 0x03F1, AC::Ord, MV::Auto},
    {"sigma", 0x03C3, AC::Ord, MV::Auto},   {"varsigma", 0x03C2, AC::Ord, MV::Auto},
    {"tau", 0x03C4, AC::Ord, MV::Auto},     {"upsilon", 0x03C5, AC::Ord, MV::Auto},
    {"phi", 0x03D5, AC::Ord, MV::Auto},     {"varphi", 0x03C6, AC::Ord, MV::Auto},
    {"chi", 0x03C7, AC::Ord, MV::Auto},     {"psi", 0x03C8, AC::Ord, MV::Auto},
    {"omega", 0x03C9, AC::Ord, MV::Auto},
    // Uppercase Greek
    {"Alpha", 0x0391},   {"Beta", 0x0392},    {"Gamma", 0x0393},   {"Delta", 0x0394},
    {"Epsilon", 0x0395}, {"Zeta", 0x0396},    {"Eta", 0x0397},     {"Theta", 0x0398},
    {"Iota", 0x0399},    {"Kappa", 0x039A},   {"Lambda", 0x039B},  {"Mu", 0x039C},
    {"Nu", 0x039D},      {"Xi", 0x039E},      {"Omicron", 0x039F}, {"Pi", 0x03A0},
    {"Rho", 0x03A1},     {"Sigma", 0x03A3},   {"Tau", 0x03A4},     {"Upsilon", 0x03A5},
    {"Phi", 0x03A6},     {"Chi", 0x03A7},     {"Psi", 0x03A8},     {"Omega", 0x03A9},
    // Big operators
    {"sum", 0x2211, AC::Op, MV::Normal, true},       {"prod", 0x220F, AC::Op, MV::Normal, true},
    {"coprod", 0x2210, AC::Op, MV::Normal, true},    {"int", 0x222B, AC::Op, MV::Normal, true},
    {"iint", 0x222C, AC::Op, MV::Normal, true},      {"iiint", 0x222D, AC::Op, MV::Normal, true},
    {"oint", 0x222E, AC::Op, MV::Normal, true},      {"bigcup", 0x22C3, AC::Op, MV::Normal, true},
    {"bigcap", 0x22C2, AC::Op, MV::Normal, true},    {"bigoplus", 0x2A01, AC::Op, MV::Normal, true},
    {"bigotimes", 0x2A02, AC::Op, MV::Normal, true}, {"bigvee", 0x22C1, AC::Op, MV::Normal, true},
    {"bigwedge", 0x22C0, AC::Op, MV::Normal, true},
    // Binary ops
    {"pm", 0x00B1, AC::Bin},       {"mp", 0x2213, AC::Bin},     {"times", 0x00D7, AC::Bin},
    {"div", 0x00F7, AC::Bin},      {"cdot", 0x22C5, AC::Bin},   {"ast", 0x2217, AC::Bin},
    {"star", 0x22C6, AC::Bin},     {"circ", 0x2218, AC::Bin},   {"bullet", 0x2219, AC::Bin},
    {"oplus", 0x2295, AC::Bin},    {"ominus", 0x2296, AC::Bin}, {"otimes", 0x2297, AC::Bin},
    {"cup", 0x222A, AC::Bin},      {"cap", 0x2229, AC::Bin},    {"setminus", 0x2216, AC::Bin},
    {"wedge", 0x2227, AC::Bin},    {"vee", 0x2228, AC::Bin},    {"land", 0x2227, AC::Bin},
    {"lor", 0x2228, AC::Bin},      {"cross", 0x00D7, AC::Bin},  {"xor", 0x2295, AC::Bin},
    // Relations
    {"le", 0x2264, AC::Rel},       {"leq", 0x2264, AC::Rel},    {"ge", 0x2265, AC::Rel},
    {"geq", 0x2265, AC::Rel},      {"ne", 0x2260, AC::Rel},     {"neq", 0x2260, AC::Rel},
    {"approx", 0x2248, AC::Rel},   {"equiv", 0x2261, AC::Rel},  {"sim", 0x223C, AC::Rel},
    {"simeq", 0x2243, AC::Rel},    {"cong", 0x2245, AC::Rel},   {"propto", 0x221D, AC::Rel},
    {"in", 0x2208, AC::Rel},       {"notin", 0x2209, AC::Rel},  {"ni", 0x220B, AC::Rel},
    {"subset", 0x2282, AC::Rel},   {"subseteq", 0x2286, AC::Rel}, {"supset", 0x2283, AC::Rel},
    {"supseteq", 0x2287, AC::Rel}, {"perp", 0x22A5, AC::Rel},   {"parallel", 0x2225, AC::Rel},
    {"mid", 0x2223, AC::Rel},      {"ll", 0x226A, AC::Rel},     {"gg", 0x226B, AC::Rel},
    // Arrows
    {"to", 0x2192, AC::Rel},             {"rightarrow", 0x2192, AC::Rel},
    {"leftarrow", 0x2190, AC::Rel},      {"gets", 0x2190, AC::Rel},
    {"leftrightarrow", 0x2194, AC::Rel}, {"Rightarrow", 0x21D2, AC::Rel},
    {"Leftarrow", 0x21D0, AC::Rel},      {"Leftrightarrow", 0x21D4, AC::Rel},
    {"iff", 0x21D4, AC::Rel},            {"implies", 0x21D2, AC::Rel},
    {"mapsto", 0x21A6, AC::Rel},         {"uparrow", 0x2191, AC::Rel},
    {"downarrow", 0x2193, AC::Rel},
    // Misc symbols
    {"infty", 0x221E},     {"inf", 0x221E},      {"oo", 0x221E},       {"partial", 0x2202},
    {"nabla", 0x2207},     {"forall", 0x2200},   {"exists", 0x2203},   {"nexists", 0x2204},
    {"neg", 0x00AC},       {"lnot", 0x00AC},     {"emptyset", 0x2205}, {"varnothing", 0x2205},
    {"empty", 0x2205},     {"ell", 0x2113},      {"hbar", 0x210F},     {"aleph", 0x2135},
    {"cdots", 0x22EF, AC::Inner}, {"ldots", 0x2026, AC::Inner}, {"dots", 0x2026, AC::Inner},
    {"vdots", 0x22EE},     {"ddots", 0x22F1, AC::Inner}, {"prime", 0x2032},
    {"angle", 0x2220},     {"degree", 0x00B0},   {"del", 0x2202},      {"grad", 0x2207},
};

struct OpEntry
{
    std::string_view name;
    bool has_limits;
};

constexpr OpEntry kOperators[] = {
    {"lim", true},     {"limsup", true},  {"liminf", true},  {"max", true},   {"min", true},   {"sup", true},
    {"inf_op", true},  {"argmax", true},  {"argmin", true},  {"sin", false},  {"cos", false},  {"tan", false},
    {"cot", false},    {"sec", false},    {"csc", false},    {"asin", false}, {"acos", false}, {"atan", false},
    {"arcsin", false}, {"arccos", false}, {"arctan", false}, {"sinh", false}, {"cosh", false}, {"tanh", false},
    {"coth", false},   {"ln", false},     {"log", false},    {"lg", false},   {"exp", false},  {"det", false},
    {"dim", false},    {"ker", false},    {"deg", false},    {"gcd", false},  {"hom", false},  {"arg", false},
    {"Pr", true},      {"Re", false},     {"Im", false},     {"Tr", false},   {"rank", false}, {"mod", false},
    {"sgn", false},
};

struct AccentEntry { std::string_view name; uint32_t cp; bool wide; };
constexpr AccentEntry kAccents[] = {
    {"hat", 0x0302u, false},   {"widehat", 0x0302u, true},   {"bar", 0x0304u, false},
    {"vec", 0x20D7u, false},   {"tilde", 0x0303u, false},    {"widetilde", 0x0303u, true},
    {"dot", 0x0307u, false},   {"ddot", 0x0308u, false},     {"acute", 0x0301u, false},
    {"grave", 0x0300u, false}, {"breve", 0x0306u, false},    {"check", 0x030Cu, false},
};

struct DelimEntry { std::string_view name; uint32_t cp; };
constexpr DelimEntry kDelimiters[] = {
    {".", 0u},        {"(", '('},        {")", ')'},        {"[", '['},       {"]", ']'},
    {"{", '{'},       {"lbrace", '{'},   {"}", '}'},        {"rbrace", '}'},  {"|", '|'},
    {"vert", '|'},    {"Vert", 0x2016u}, {"||", 0x2016u},   {"langle", 0x27E8u},
    {"rangle", 0x27E9u}, {"lfloor", 0x230Au}, {"rfloor", 0x230Bu},
    {"lceil", 0x2308u},  {"rceil", 0x2309u},
};

struct VariantEntry { std::string_view name; MathVariant variant; };
constexpr VariantEntry kVariants[] = {
    {"bf", MV::Bold},     {"bold", MV::Bold},     {"mathbf", MV::Bold},
    {"bb", MV::Blackboard}, {"mathbb", MV::Blackboard},
    {"cal", MV::Calligraphic}, {"mathcal", MV::Calligraphic},
    {"frak", MV::Fraktur}, {"mathfrak", MV::Fraktur},
    {"rm", MV::Normal},   {"up", MV::Normal},     {"mathrm", MV::Normal},
    {"it", MV::Italic},   {"mathit", MV::Italic},
    {"mono", MV::Monospace}, {"tt", MV::Monospace}, {"mathtt", MV::Monospace},
    {"sans", MV::Sans},   {"sf", MV::Sans},       {"mathsf", MV::Sans},
};

struct MatrixEntry { std::string_view name; bool fex_name; MatrixSpec spec; };
constexpr MatrixEntry kMatrixSpecs[] = {
    {"mat",     true,  {}},
    {"matrix",  false, {}},
    {"pmat",    true,  {'(', ')'}},
    {"pmatrix", false, {'(', ')'}},
    {"bmat",    true,  {'[', ']'}},
    {"bmatrix", false, {'[', ']'}},
    {"Bmat",    true,  {'{', '}'}},
    {"Bmatrix", false, {'{', '}'}},
    {"vmat",    true,  {'|', '|'}},
    {"vmatrix", false, {'|', '|'}},
    {"Vmat",    true,  {0x2016u, 0x2016u}},
    {"Vmatrix", false, {0x2016u, 0x2016u}},
    {"cases",   true,  {'{', 0, true, false}},
    {"aligned", true,  {0, 0, false, true}},
    {"align",   false, {0, 0, false, true}},
    {"align*",  false, {0, 0, false, true}},
};
// clang-format on

Node* alloc_node(Arena& arena, NodeKind kind, AtomClass cls = AtomClass::Ord)
{
    Node* n = arena.alloc<Node>();
    n->kind = kind;
    n->atom_class = cls;
    return n;
}

Node* non_null(Arena& arena, Node* n)
{
    return n ? n : make_row(arena, nullptr, 0);
}

} // namespace

const SymbolInfo* lookup_symbol(std::string_view name)
{
    for (const auto& s : kSymbols)
    {
        if (s.name == name)
        {
            return &s;
        }
    }
    return nullptr;
}

bool lookup_operator(std::string_view name, bool& has_limits)
{
    for (const auto& o : kOperators)
    {
        if (o.name == name)
        {
            has_limits = o.has_limits;
            return true;
        }
    }
    return false;
}

bool lookup_accent(std::string_view name, uint32_t& out_cp, bool& default_wide)
{
    for (const auto& a : kAccents)
    {
        if (a.name == name)
        {
            out_cp = a.cp;
            default_wide = a.wide;
            return true;
        }
    }
    return false;
}

bool lookup_delimiter(std::string_view name, uint32_t& out_cp)
{
    for (const auto& d : kDelimiters)
    {
        if (d.name == name)
        {
            out_cp = d.cp;
            return true;
        }
    }
    return false;
}

bool lookup_variant(std::string_view name, MathVariant& out_variant)
{
    for (const auto& v : kVariants)
    {
        if (v.name == name)
        {
            out_variant = v.variant;
            return true;
        }
    }
    return false;
}

bool lookup_matrix_spec(std::string_view name, MatrixSpec& out, bool fex_only)
{
    for (const auto& m : kMatrixSpecs)
    {
        if (m.name == name && (!fex_only || m.fex_name))
        {
            out = m.spec;
            return true;
        }
    }
    return false;
}

Node* apply_variant(Node* n, MathVariant v)
{
    if (!n)
    {
        return n;
    }
    switch (n->kind)
    {
    case NodeKind::Symbol:
        if (n->atom_class == AtomClass::Ord)
        {
            n->symbol.variant = v;
        }
        break;
    case NodeKind::Text:
        n->text.variant = v;
        break;
    case NodeKind::Row:
        for (uint32_t i = 0; i < n->row.count; ++i)
        {
            apply_variant(n->row.items[i], v);
        }
        break;
    default:
        break;
    }
    return n;
}

Node* build_matrix_from_rows(Arena& arena, const std::vector<std::vector<Node*>>& rows, const MatrixSpec& spec)
{
    uint32_t max_cols = 0;
    for (const auto& r : rows)
    {
        if (r.size() > max_cols)
        {
            max_cols = static_cast<uint32_t>(r.size());
        }
    }
    const uint32_t num_rows = static_cast<uint32_t>(rows.size());
    Node** cells = arena.alloc_array<Node*>(size_t(num_rows) * size_t(max_cols));
    for (uint32_t r = 0; r < num_rows; ++r)
    {
        for (uint32_t c = 0; c < max_cols; ++c)
        {
            cells[r * max_cols + c] = (c < rows[r].size()) ? rows[r][c] : make_row(arena, nullptr, 0);
        }
    }
    return make_matrix(arena, num_rows, max_cols, cells, spec.left_delim, spec.right_delim, spec.is_cases,
                       spec.is_aligned);
}

Node* merge_primes_into_sup(Arena& arena, Node* sup, const std::vector<Node*>& primes)
{
    if (primes.empty())
    {
        return sup;
    }
    if (!sup)
    {
        return simplify_row(arena, primes.data(), static_cast<uint32_t>(primes.size()));
    }
    std::vector<Node*> combined;
    combined.reserve(1 + primes.size());
    combined.push_back(sup);
    combined.insert(combined.end(), primes.begin(), primes.end());
    return simplify_row(arena, combined.data(), static_cast<uint32_t>(combined.size()));
}

Node* make_row(Arena& arena, Node* const* items, uint32_t count)
{
    Node* n = alloc_node(arena, NodeKind::Row);
    if (count > 0)
    {
        Node** arr = arena.alloc_array<Node*>(count);
        for (uint32_t i = 0; i < count; ++i)
        {
            arr[i] = items[i];
        }
        n->row = {arr, count};
    }
    else
    {
        n->row = {nullptr, 0};
    }
    return n;
}

Node* simplify_row(Arena& arena, Node* const* items, uint32_t count)
{
    return (count == 1 && items[0]) ? items[0] : make_row(arena, items, count);
}

Node* make_symbol(Arena& arena, uint32_t cp, AtomClass cls, MathVariant var, bool large_op)
{
    Node* n = alloc_node(arena, NodeKind::Symbol, cls);
    n->symbol = {cp, var, large_op};
    return n;
}

Node* make_unicode_symbol(Arena& arena, uint32_t cp)
{
    for (const auto& s : kSymbols)
    {
        if (s.codepoint == cp)
        {
            return make_symbol(arena, cp, s.atom_class, s.variant, s.is_large_op);
        }
    }
    return make_symbol(arena, cp, AtomClass::Ord, MathVariant::Normal);
}

Node* make_text(Arena& arena, std::string_view text, MathVariant var, bool is_op, AtomClass cls)
{
    std::string_view copied = arena.copy_string(text);
    Node* n = alloc_node(arena, NodeKind::Text, cls);
    n->text = {copied.data(), static_cast<uint32_t>(copied.size()), var, is_op};
    return n;
}

Node* make_frac(Arena& arena, Node* num, Node* den, bool has_bar)
{
    Node* n = alloc_node(arena, NodeKind::Frac, AtomClass::Inner);
    n->frac = {non_null(arena, num), non_null(arena, den), has_bar};
    return n;
}

Node* make_sqrt(Arena& arena, Node* body, Node* degree)
{
    Node* n = alloc_node(arena, NodeKind::Sqrt);
    n->sqrt = {non_null(arena, body), degree};
    return n;
}

Node* make_scripts(Arena& arena, Node* base, Node* sub, Node* sup, LimitsMode limits)
{
    Node* n = alloc_node(arena, NodeKind::Scripts, base ? base->atom_class : AtomClass::Ord);
    n->scripts = {non_null(arena, base), sub, sup, limits};
    return n;
}

Node* make_delimited(Arena& arena, uint32_t left_cp, uint32_t right_cp, Node* body)
{
    Node* n = alloc_node(arena, NodeKind::Delimited, AtomClass::Inner);
    n->delimited = {left_cp, right_cp, non_null(arena, body)};
    return n;
}

Node* make_accent(Arena& arena, uint32_t accent_cp, Node* body, bool wide)
{
    Node* n = alloc_node(arena, NodeKind::Accent);
    n->accent = {accent_cp, non_null(arena, body), wide};
    return n;
}

Node* make_over_under(Arena& arena, OverUnderKind kind, Node* body, Node* annotation)
{
    const AtomClass cls =
        (kind == OverUnderKind::Overbrace || kind == OverUnderKind::Underbrace) ? AtomClass::Op : AtomClass::Ord;
    Node* n = alloc_node(arena, NodeKind::OverUnder, cls);
    n->over_under = {kind, non_null(arena, body), annotation};
    return n;
}

Node* make_matrix(Arena& arena, uint32_t rows, uint32_t cols, Node** cells, uint32_t left_delim, uint32_t right_delim,
                  bool is_cases, bool is_aligned)
{
    const AtomClass cls = (left_delim != 0 || right_delim != 0) ? AtomClass::Inner : AtomClass::Ord;
    Node* n = alloc_node(arena, NodeKind::Matrix, cls);
    n->matrix = {rows, cols, cells, left_delim, right_delim, is_cases, is_aligned};
    return n;
}

Node* make_space(Arena& arena, float mu)
{
    Node* n = alloc_node(arena, NodeKind::Space);
    n->space = {mu};
    return n;
}

Node* make_style(Arena& arena, MathStyle style, Node* body)
{
    Node* n = alloc_node(arena, NodeKind::StyleChange, body ? body->atom_class : AtomClass::Ord);
    n->style_change = {style, non_null(arena, body)};
    return n;
}

bool is_default_limits_base(const Node* base)
{
    if (!base)
    {
        return false;
    }
    if (base->kind == NodeKind::Symbol && base->symbol.is_large_op)
    {
        const uint32_t cp = base->symbol.codepoint;
        // Integrals default to side scripts (nolimits) in TeX.
        return cp != 0x222Bu && cp != 0x222Cu && cp != 0x222Du && cp != 0x222Eu;
    }
    if (base->kind == NodeKind::Text && base->text.is_operator)
    {
        bool has_limits = false;
        return lookup_operator(base->text_view(), has_limits) && has_limits;
    }
    return base->kind == NodeKind::OverUnder && (base->over_under.op_kind == OverUnderKind::Overbrace ||
                                                 base->over_under.op_kind == OverUnderKind::Underbrace);
}

uint32_t decode_utf8(std::string_view sv, size_t& pos)
{
    if (pos >= sv.size())
    {
        return 0;
    }
    const unsigned char c0 = static_cast<unsigned char>(sv[pos]);
    if (c0 < 0x80u)
    {
        ++pos;
        return c0;
    }
    if ((c0 & 0xE0u) == 0xC0u && pos + 1 < sv.size())
    {
        const unsigned char c1 = static_cast<unsigned char>(sv[pos + 1]);
        pos += 2;
        return ((c0 & 0x1Fu) << 6) | (c1 & 0x3Fu);
    }
    if ((c0 & 0xF0u) == 0xE0u && pos + 2 < sv.size())
    {
        const unsigned char c1 = static_cast<unsigned char>(sv[pos + 1]);
        const unsigned char c2 = static_cast<unsigned char>(sv[pos + 2]);
        pos += 3;
        return ((c0 & 0x0Fu) << 12) | ((c1 & 0x3Fu) << 6) | (c2 & 0x3Fu);
    }
    if ((c0 & 0xF8u) == 0xF0u && pos + 3 < sv.size())
    {
        const unsigned char c1 = static_cast<unsigned char>(sv[pos + 1]);
        const unsigned char c2 = static_cast<unsigned char>(sv[pos + 2]);
        const unsigned char c3 = static_cast<unsigned char>(sv[pos + 3]);
        pos += 4;
        return ((c0 & 0x07u) << 18) | ((c1 & 0x3Fu) << 12) | ((c2 & 0x3Fu) << 6) | (c3 & 0x3Fu);
    }
    ++pos;
    return 0xFFFDu;
}

} // namespace detail

std::vector<std::string_view> known_symbol_names()
{
    std::vector<std::string_view> out;
    out.reserve(sizeof(detail::kSymbols) / sizeof(detail::kSymbols[0]));
    for (const auto& s : detail::kSymbols)
    {
        out.push_back(s.name);
    }
    return out;
}

std::vector<std::string_view> known_operator_names()
{
    std::vector<std::string_view> out;
    out.reserve(sizeof(detail::kOperators) / sizeof(detail::kOperators[0]));
    for (const auto& o : detail::kOperators)
    {
        out.push_back(o.name);
    }
    return out;
}

std::vector<std::string_view> known_function_names()
{
    return {
        "sqrt",      "root",       "frac",    "binom",    "choose", "abs",      "norm",  "floor",     "ceil",
        "angle",     "grp",        "hat",     "widehat",  "bar",    "vec",      "tilde", "widetilde", "dot",
        "ddot",      "acute",      "grave",   "breve",    "check",  "overline", "over",  "underline", "under",
        "overbrace", "underbrace", "overset", "underset", "txt",    "text",     "bf",    "bold",      "bb",
        "cal",       "frak",       "rm",      "up",       "it",     "mono",     "sans",  "mat",       "pmat",
        "bmat",      "Bmat",       "vmat",    "Vmat",     "cases",  "aligned",
    };
}

} // namespace fex
