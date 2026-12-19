#include "math_unicode.hpp"

#include "font.hpp"
#include "parse.hpp"

#include <cstring>

namespace fex
{

uint32_t map_math_codepoint(uint32_t cp, MathVariant variant)
{
    auto is_upper = [](uint32_t c)
    {
        return c >= 'A' && c <= 'Z';
    };
    auto is_lower = [](uint32_t c)
    {
        return c >= 'a' && c <= 'z';
    };
    auto is_digit = [](uint32_t c)
    {
        return c >= '0' && c <= '9';
    };
    auto is_greek_upper = [](uint32_t c)
    {
        return c >= 0x0391 && c <= 0x03A9;
    };
    auto is_greek_lower = [](uint32_t c)
    {
        return c >= 0x03B1 && c <= 0x03C9;
    };

    if (variant == MathVariant::Auto)
    {
        if (is_upper(cp) || is_lower(cp) || is_greek_lower(cp))
        {
            variant = MathVariant::Italic;
        }
        else if (cp == 0x03F5 || cp == 0x03D1 || cp == 0x03D5 || cp == 0x03F0 || cp == 0x03F1 || cp == 0x03D6)
        {
            variant = MathVariant::Italic;
        }
        else
        {
            variant = MathVariant::Normal;
        }
    }

    switch (variant)
    {
    case MathVariant::Auto:
    case MathVariant::Normal:
        return cp;

    case MathVariant::Italic:
        if (is_upper(cp))
        {
            return 0x1D434u + (cp - 'A');
        }
        if (cp == 'h')
        {
            return 0x210Eu; // Planck constant (BMP hole)
        }
        if (is_lower(cp))
        {
            return 0x1D44Eu + (cp - 'a');
        }
        if (is_greek_upper(cp))
        {
            return 0x1D6E2u + (cp - 0x0391u);
        }
        if (is_greek_lower(cp))
        {
            return 0x1D6FCu + (cp - 0x03B1u);
        }
        if (cp == 0x2202)
        {
            return 0x1D715u; // partial
        }
        if (cp == 0x03F5)
        {
            return 0x1D716u; // varepsilon
        }
        if (cp == 0x03D1)
        {
            return 0x1D717u; // vartheta
        }
        if (cp == 0x03F0)
        {
            return 0x1D718u; // varkappa
        }
        if (cp == 0x03D5)
        {
            return 0x1D719u; // varphi
        }
        if (cp == 0x03F1)
        {
            return 0x1D71Au; // varrho
        }
        if (cp == 0x03D6)
        {
            return 0x1D71Bu; // varpi
        }
        return cp;

    case MathVariant::Bold:
        if (is_upper(cp))
        {
            return 0x1D400u + (cp - 'A');
        }
        if (is_lower(cp))
        {
            return 0x1D41Au + (cp - 'a');
        }
        if (is_digit(cp))
        {
            return 0x1D7CEu + (cp - '0');
        }
        if (is_greek_upper(cp))
        {
            return 0x1D6A8u + (cp - 0x0391u);
        }
        if (is_greek_lower(cp))
        {
            return 0x1D6C2u + (cp - 0x03B1u);
        }
        if (cp == 0x2207)
        {
            return 0x1D6C1u;
        }
        if (cp == 0x2202)
        {
            return 0x1D6DBu;
        }
        return cp;

    case MathVariant::BoldItalic:
        if (is_upper(cp))
        {
            return 0x1D468u + (cp - 'A');
        }
        if (is_lower(cp))
        {
            return 0x1D482u + (cp - 'a');
        }
        if (is_greek_upper(cp))
        {
            return 0x1D71Cu + (cp - 0x0391u);
        }
        if (is_greek_lower(cp))
        {
            return 0x1D736u + (cp - 0x03B1u);
        }
        return cp;

    case MathVariant::Blackboard:
        switch (cp)
        {
        case 'C':
            return 0x2102u;
        case 'H':
            return 0x210Du;
        case 'N':
            return 0x2115u;
        case 'P':
            return 0x2119u;
        case 'Q':
            return 0x211Au;
        case 'R':
            return 0x211Du;
        case 'Z':
            return 0x2124u;
        default:
            break;
        }
        if (is_upper(cp))
        {
            return 0x1D538u + (cp - 'A');
        }
        if (is_lower(cp))
        {
            return 0x1D552u + (cp - 'a');
        }
        if (is_digit(cp))
        {
            return 0x1D7D8u + (cp - '0');
        }
        return cp;

    case MathVariant::Calligraphic:
        switch (cp)
        {
        case 'B':
            return 0x212Cu;
        case 'E':
            return 0x2130u;
        case 'F':
            return 0x2131u;
        case 'H':
            return 0x210Bu;
        case 'I':
            return 0x2110u;
        case 'L':
            return 0x2112u;
        case 'M':
            return 0x2133u;
        case 'R':
            return 0x211Bu;
        case 'e':
            return 0x212Fu;
        case 'g':
            return 0x210Au;
        case 'o':
            return 0x2134u;
        default:
            break;
        }
        if (is_upper(cp))
        {
            return 0x1D49Cu + (cp - 'A');
        }
        if (is_lower(cp))
        {
            return 0x1D4B6u + (cp - 'a');
        }
        return cp;

    case MathVariant::Fraktur:
        switch (cp)
        {
        case 'C':
            return 0x212Du;
        case 'H':
            return 0x210Cu;
        case 'I':
            return 0x2111u;
        case 'R':
            return 0x211Cu;
        case 'Z':
            return 0x2128u;
        default:
            break;
        }
        if (is_upper(cp))
        {
            return 0x1D504u + (cp - 'A');
        }
        if (is_lower(cp))
        {
            return 0x1D51Eu + (cp - 'a');
        }
        return cp;

    case MathVariant::Monospace:
        if (is_upper(cp))
        {
            return 0x1D670u + (cp - 'A');
        }
        if (is_lower(cp))
        {
            return 0x1D68Au + (cp - 'a');
        }
        if (is_digit(cp))
        {
            return 0x1D7F6u + (cp - '0');
        }
        return cp;

    case MathVariant::Sans:
        if (is_upper(cp))
        {
            return 0x1D5A0u + (cp - 'A');
        }
        if (is_lower(cp))
        {
            return 0x1D5BAu + (cp - 'a');
        }
        if (is_digit(cp))
        {
            return 0x1D7E2u + (cp - '0');
        }
        return cp;
    }

    return cp;
}

namespace detail
{

namespace
{
constexpr SymbolInfo kSymbols[] = {
    // Lowercase Greek
    {"alpha", 0x03B1, AtomClass::Ord, MathVariant::Auto, false},
    {"beta", 0x03B2, AtomClass::Ord, MathVariant::Auto, false},
    {"gamma", 0x03B3, AtomClass::Ord, MathVariant::Auto, false},
    {"delta", 0x03B4, AtomClass::Ord, MathVariant::Auto, false},
    {"epsilon", 0x03F5, AtomClass::Ord, MathVariant::Auto, false},
    {"varepsilon", 0x03B5, AtomClass::Ord, MathVariant::Auto, false},
    {"eps", 0x03F5, AtomClass::Ord, MathVariant::Auto, false},
    {"zeta", 0x03B6, AtomClass::Ord, MathVariant::Auto, false},
    {"eta", 0x03B7, AtomClass::Ord, MathVariant::Auto, false},
    {"theta", 0x03B8, AtomClass::Ord, MathVariant::Auto, false},
    {"vartheta", 0x03D1, AtomClass::Ord, MathVariant::Auto, false},
    {"iota", 0x03B9, AtomClass::Ord, MathVariant::Auto, false},
    {"kappa", 0x03BA, AtomClass::Ord, MathVariant::Auto, false},
    {"lambda", 0x03BB, AtomClass::Ord, MathVariant::Auto, false},
    {"mu", 0x03BC, AtomClass::Ord, MathVariant::Auto, false},
    {"nu", 0x03BD, AtomClass::Ord, MathVariant::Auto, false},
    {"xi", 0x03BE, AtomClass::Ord, MathVariant::Auto, false},
    {"omicron", 0x03BF, AtomClass::Ord, MathVariant::Auto, false},
    {"pi", 0x03C0, AtomClass::Ord, MathVariant::Auto, false},
    {"varpi", 0x03D6, AtomClass::Ord, MathVariant::Auto, false},
    {"rho", 0x03C1, AtomClass::Ord, MathVariant::Auto, false},
    {"varrho", 0x03F1, AtomClass::Ord, MathVariant::Auto, false},
    {"sigma", 0x03C3, AtomClass::Ord, MathVariant::Auto, false},
    {"varsigma", 0x03C2, AtomClass::Ord, MathVariant::Auto, false},
    {"tau", 0x03C4, AtomClass::Ord, MathVariant::Auto, false},
    {"upsilon", 0x03C5, AtomClass::Ord, MathVariant::Auto, false},
    {"phi", 0x03D5, AtomClass::Ord, MathVariant::Auto, false},
    {"varphi", 0x03C6, AtomClass::Ord, MathVariant::Auto, false},
    {"chi", 0x03C7, AtomClass::Ord, MathVariant::Auto, false},
    {"psi", 0x03C8, AtomClass::Ord, MathVariant::Auto, false},
    {"omega", 0x03C9, AtomClass::Ord, MathVariant::Auto, false},

    // Uppercase Greek
    {"Alpha", 0x0391, AtomClass::Ord, MathVariant::Normal, false},
    {"Beta", 0x0392, AtomClass::Ord, MathVariant::Normal, false},
    {"Gamma", 0x0393, AtomClass::Ord, MathVariant::Normal, false},
    {"Delta", 0x0394, AtomClass::Ord, MathVariant::Normal, false},
    {"Epsilon", 0x0395, AtomClass::Ord, MathVariant::Normal, false},
    {"Zeta", 0x0396, AtomClass::Ord, MathVariant::Normal, false},
    {"Eta", 0x0397, AtomClass::Ord, MathVariant::Normal, false},
    {"Theta", 0x0398, AtomClass::Ord, MathVariant::Normal, false},
    {"Iota", 0x0399, AtomClass::Ord, MathVariant::Normal, false},
    {"Kappa", 0x039A, AtomClass::Ord, MathVariant::Normal, false},
    {"Lambda", 0x039B, AtomClass::Ord, MathVariant::Normal, false},
    {"Mu", 0x039C, AtomClass::Ord, MathVariant::Normal, false},
    {"Nu", 0x039D, AtomClass::Ord, MathVariant::Normal, false},
    {"Xi", 0x039E, AtomClass::Ord, MathVariant::Normal, false},
    {"Omicron", 0x039F, AtomClass::Ord, MathVariant::Normal, false},
    {"Pi", 0x03A0, AtomClass::Ord, MathVariant::Normal, false},
    {"Rho", 0x03A1, AtomClass::Ord, MathVariant::Normal, false},
    {"Sigma", 0x03A3, AtomClass::Ord, MathVariant::Normal, false},
    {"Tau", 0x03A4, AtomClass::Ord, MathVariant::Normal, false},
    {"Upsilon", 0x03A5, AtomClass::Ord, MathVariant::Normal, false},
    {"Phi", 0x03A6, AtomClass::Ord, MathVariant::Normal, false},
    {"Chi", 0x03A7, AtomClass::Ord, MathVariant::Normal, false},
    {"Psi", 0x03A8, AtomClass::Ord, MathVariant::Normal, false},
    {"Omega", 0x03A9, AtomClass::Ord, MathVariant::Normal, false},

    // Big operators
    {"sum", 0x2211, AtomClass::Op, MathVariant::Normal, true},
    {"prod", 0x220F, AtomClass::Op, MathVariant::Normal, true},
    {"coprod", 0x2210, AtomClass::Op, MathVariant::Normal, true},
    {"int", 0x222B, AtomClass::Op, MathVariant::Normal, true},
    {"iint", 0x222C, AtomClass::Op, MathVariant::Normal, true},
    {"iiint", 0x222D, AtomClass::Op, MathVariant::Normal, true},
    {"oint", 0x222E, AtomClass::Op, MathVariant::Normal, true},
    {"bigcup", 0x22C3, AtomClass::Op, MathVariant::Normal, true},
    {"bigcap", 0x22C2, AtomClass::Op, MathVariant::Normal, true},
    {"bigoplus", 0x2A01, AtomClass::Op, MathVariant::Normal, true},
    {"bigotimes", 0x2A02, AtomClass::Op, MathVariant::Normal, true},
    {"bigvee", 0x22C1, AtomClass::Op, MathVariant::Normal, true},
    {"bigwedge", 0x22C0, AtomClass::Op, MathVariant::Normal, true},

    // Binary ops
    {"pm", 0x00B1, AtomClass::Bin, MathVariant::Normal, false},
    {"mp", 0x2213, AtomClass::Bin, MathVariant::Normal, false},
    {"times", 0x00D7, AtomClass::Bin, MathVariant::Normal, false},
    {"div", 0x00F7, AtomClass::Bin, MathVariant::Normal, false},
    {"cdot", 0x22C5, AtomClass::Bin, MathVariant::Normal, false},
    {"ast", 0x2217, AtomClass::Bin, MathVariant::Normal, false},
    {"star", 0x22C6, AtomClass::Bin, MathVariant::Normal, false},
    {"circ", 0x2218, AtomClass::Bin, MathVariant::Normal, false},
    {"bullet", 0x2219, AtomClass::Bin, MathVariant::Normal, false},
    {"oplus", 0x2295, AtomClass::Bin, MathVariant::Normal, false},
    {"ominus", 0x2296, AtomClass::Bin, MathVariant::Normal, false},
    {"otimes", 0x2297, AtomClass::Bin, MathVariant::Normal, false},
    {"cup", 0x222A, AtomClass::Bin, MathVariant::Normal, false},
    {"cap", 0x2229, AtomClass::Bin, MathVariant::Normal, false},
    {"setminus", 0x2216, AtomClass::Bin, MathVariant::Normal, false},
    {"wedge", 0x2227, AtomClass::Bin, MathVariant::Normal, false},
    {"vee", 0x2228, AtomClass::Bin, MathVariant::Normal, false},

    // Relations
    {"le", 0x2264, AtomClass::Rel, MathVariant::Normal, false},
    {"leq", 0x2264, AtomClass::Rel, MathVariant::Normal, false},
    {"ge", 0x2265, AtomClass::Rel, MathVariant::Normal, false},
    {"geq", 0x2265, AtomClass::Rel, MathVariant::Normal, false},
    {"ne", 0x2260, AtomClass::Rel, MathVariant::Normal, false},
    {"neq", 0x2260, AtomClass::Rel, MathVariant::Normal, false},
    {"approx", 0x2248, AtomClass::Rel, MathVariant::Normal, false},
    {"equiv", 0x2261, AtomClass::Rel, MathVariant::Normal, false},
    {"sim", 0x223C, AtomClass::Rel, MathVariant::Normal, false},
    {"simeq", 0x2243, AtomClass::Rel, MathVariant::Normal, false},
    {"cong", 0x2245, AtomClass::Rel, MathVariant::Normal, false},
    {"propto", 0x221D, AtomClass::Rel, MathVariant::Normal, false},
    {"in", 0x2208, AtomClass::Rel, MathVariant::Normal, false},
    {"notin", 0x2209, AtomClass::Rel, MathVariant::Normal, false},
    {"ni", 0x220B, AtomClass::Rel, MathVariant::Normal, false},
    {"subset", 0x2282, AtomClass::Rel, MathVariant::Normal, false},
    {"subseteq", 0x2286, AtomClass::Rel, MathVariant::Normal, false},
    {"supset", 0x2283, AtomClass::Rel, MathVariant::Normal, false},
    {"supseteq", 0x2287, AtomClass::Rel, MathVariant::Normal, false},
    {"perp", 0x22A5, AtomClass::Rel, MathVariant::Normal, false},
    {"parallel", 0x2225, AtomClass::Rel, MathVariant::Normal, false},
    {"mid", 0x2223, AtomClass::Rel, MathVariant::Normal, false},
    {"ll", 0x226A, AtomClass::Rel, MathVariant::Normal, false},
    {"gg", 0x226B, AtomClass::Rel, MathVariant::Normal, false},

    // Arrows
    {"to", 0x2192, AtomClass::Rel, MathVariant::Normal, false},
    {"rightarrow", 0x2192, AtomClass::Rel, MathVariant::Normal, false},
    {"leftarrow", 0x2190, AtomClass::Rel, MathVariant::Normal, false},
    {"gets", 0x2190, AtomClass::Rel, MathVariant::Normal, false},
    {"leftrightarrow", 0x2194, AtomClass::Rel, MathVariant::Normal, false},
    {"Rightarrow", 0x21D2, AtomClass::Rel, MathVariant::Normal, false},
    {"Leftarrow", 0x21D0, AtomClass::Rel, MathVariant::Normal, false},
    {"Leftrightarrow", 0x21D4, AtomClass::Rel, MathVariant::Normal, false},
    {"iff", 0x21D4, AtomClass::Rel, MathVariant::Normal, false},
    {"implies", 0x21D2, AtomClass::Rel, MathVariant::Normal, false},
    {"mapsto", 0x21A6, AtomClass::Rel, MathVariant::Normal, false},
    {"uparrow", 0x2191, AtomClass::Rel, MathVariant::Normal, false},
    {"downarrow", 0x2193, AtomClass::Rel, MathVariant::Normal, false},

    // Misc symbols
    {"infty", 0x221E, AtomClass::Ord, MathVariant::Normal, false},
    {"inf", 0x221E, AtomClass::Ord, MathVariant::Normal, false},
    {"oo", 0x221E, AtomClass::Ord, MathVariant::Normal, false},
    {"partial", 0x2202, AtomClass::Ord, MathVariant::Normal, false},
    {"nabla", 0x2207, AtomClass::Ord, MathVariant::Normal, false},
    {"forall", 0x2200, AtomClass::Ord, MathVariant::Normal, false},
    {"exists", 0x2203, AtomClass::Ord, MathVariant::Normal, false},
    {"nexists", 0x2204, AtomClass::Ord, MathVariant::Normal, false},
    {"neg", 0x00AC, AtomClass::Ord, MathVariant::Normal, false},
    {"emptyset", 0x2205, AtomClass::Ord, MathVariant::Normal, false},
    {"varnothing", 0x2205, AtomClass::Ord, MathVariant::Normal, false},
    {"ell", 0x2113, AtomClass::Ord, MathVariant::Normal, false},
    {"hbar", 0x210F, AtomClass::Ord, MathVariant::Normal, false},
    {"aleph", 0x2135, AtomClass::Ord, MathVariant::Normal, false},
    {"cdots", 0x22EF, AtomClass::Inner, MathVariant::Normal, false},
    {"ldots", 0x2026, AtomClass::Inner, MathVariant::Normal, false},
    {"dots", 0x2026, AtomClass::Inner, MathVariant::Normal, false},
    {"vdots", 0x22EE, AtomClass::Ord, MathVariant::Normal, false},
    {"ddots", 0x22F1, AtomClass::Inner, MathVariant::Normal, false},
    {"prime", 0x2032, AtomClass::Ord, MathVariant::Normal, false},
    {"angle", 0x2220, AtomClass::Ord, MathVariant::Normal, false},
    {"degree", 0x00B0, AtomClass::Ord, MathVariant::Normal, false},
    {"land", 0x2227, AtomClass::Bin, MathVariant::Normal, false},
    {"lor", 0x2228, AtomClass::Bin, MathVariant::Normal, false},
    {"lnot", 0x00AC, AtomClass::Ord, MathVariant::Normal, false},
    {"del", 0x2202, AtomClass::Ord, MathVariant::Normal, false},
    {"grad", 0x2207, AtomClass::Ord, MathVariant::Normal, false},
    {"empty", 0x2205, AtomClass::Ord, MathVariant::Normal, false},
    {"cross", 0x00D7, AtomClass::Bin, MathVariant::Normal, false},
    {"xor", 0x2295, AtomClass::Bin, MathVariant::Normal, false},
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
    if (name == "hat")
    {
        out_cp = 0x0302u;
        default_wide = false;
        return true;
    }
    if (name == "widehat")
    {
        out_cp = 0x0302u;
        default_wide = true;
        return true;
    }
    if (name == "bar")
    {
        out_cp = 0x0304u;
        default_wide = false;
        return true;
    }
    if (name == "vec")
    {
        out_cp = 0x20D7u;
        default_wide = false;
        return true;
    }
    if (name == "tilde")
    {
        out_cp = 0x0303u;
        default_wide = false;
        return true;
    }
    if (name == "widetilde")
    {
        out_cp = 0x0303u;
        default_wide = true;
        return true;
    }
    if (name == "dot")
    {
        out_cp = 0x0307u;
        default_wide = false;
        return true;
    }
    if (name == "ddot")
    {
        out_cp = 0x0308u;
        default_wide = false;
        return true;
    }
    if (name == "acute")
    {
        out_cp = 0x0301u;
        default_wide = false;
        return true;
    }
    if (name == "grave")
    {
        out_cp = 0x0300u;
        default_wide = false;
        return true;
    }
    if (name == "breve")
    {
        out_cp = 0x0306u;
        default_wide = false;
        return true;
    }
    if (name == "check")
    {
        out_cp = 0x030Cu;
        default_wide = false;
        return true;
    }
    return false;
}

bool lookup_delimiter(std::string_view name, uint32_t& out_cp)
{
    if (name == ".")
    {
        out_cp = 0u;
        return true;
    }
    if (name == "(")
    {
        out_cp = '(';
        return true;
    }
    if (name == ")")
    {
        out_cp = ')';
        return true;
    }
    if (name == "[")
    {
        out_cp = '[';
        return true;
    }
    if (name == "]")
    {
        out_cp = ']';
        return true;
    }
    if (name == "{" || name == "lbrace")
    {
        out_cp = '{';
        return true;
    }
    if (name == "}" || name == "rbrace")
    {
        out_cp = '}';
        return true;
    }
    if (name == "|" || name == "vert")
    {
        out_cp = '|';
        return true;
    }
    if (name == "Vert" || name == "||")
    {
        out_cp = 0x2016u;
        return true;
    }
    if (name == "langle")
    {
        out_cp = 0x27E8u;
        return true;
    }
    if (name == "rangle")
    {
        out_cp = 0x27E9u;
        return true;
    }
    if (name == "lfloor")
    {
        out_cp = 0x230Au;
        return true;
    }
    if (name == "rfloor")
    {
        out_cp = 0x230Bu;
        return true;
    }
    if (name == "lceil")
    {
        out_cp = 0x2308u;
        return true;
    }
    if (name == "rceil")
    {
        out_cp = 0x2309u;
        return true;
    }
    return false;
}

bool lookup_variant(std::string_view name, MathVariant& out_variant)
{
    if (name == "bf" || name == "bold" || name == "mathbf")
    {
        out_variant = MathVariant::Bold;
        return true;
    }
    if (name == "bb" || name == "mathbb")
    {
        out_variant = MathVariant::Blackboard;
        return true;
    }
    if (name == "cal" || name == "mathcal")
    {
        out_variant = MathVariant::Calligraphic;
        return true;
    }
    if (name == "frak" || name == "mathfrak")
    {
        out_variant = MathVariant::Fraktur;
        return true;
    }
    if (name == "rm" || name == "up" || name == "mathrm")
    {
        out_variant = MathVariant::Normal;
        return true;
    }
    if (name == "it" || name == "mathit")
    {
        out_variant = MathVariant::Italic;
        return true;
    }
    if (name == "mono" || name == "tt" || name == "mathtt")
    {
        out_variant = MathVariant::Monospace;
        return true;
    }
    if (name == "sans" || name == "sf" || name == "mathsf")
    {
        out_variant = MathVariant::Sans;
        return true;
    }
    return false;
}

bool lookup_matrix_spec(std::string_view name, MatrixSpec& out)
{
    out = MatrixSpec{};
    if (name == "mat" || name == "matrix")
    {
        return true;
    }
    if (name == "pmat" || name == "pmatrix")
    {
        out.left_delim = '(';
        out.right_delim = ')';
        return true;
    }
    if (name == "bmat" || name == "bmatrix")
    {
        out.left_delim = '[';
        out.right_delim = ']';
        return true;
    }
    if (name == "Bmat" || name == "Bmatrix")
    {
        out.left_delim = '{';
        out.right_delim = '}';
        return true;
    }
    if (name == "vmat" || name == "vmatrix")
    {
        out.left_delim = '|';
        out.right_delim = '|';
        return true;
    }
    if (name == "Vmat" || name == "Vmatrix")
    {
        out.left_delim = 0x2016u;
        out.right_delim = 0x2016u;
        return true;
    }
    if (name == "cases")
    {
        out.left_delim = '{';
        out.right_delim = 0;
        out.is_cases = true;
        return true;
    }
    if (name == "aligned" || name == "align" || name == "align*")
    {
        out.is_aligned = true;
        return true;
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
        return n;
    case NodeKind::Text:
        n->text.variant = v;
        return n;
    case NodeKind::Row:
        for (uint32_t i = 0; i < n->row.count; ++i)
        {
            apply_variant(n->row.items[i], v);
        }
        return n;
    default:
        return n;
    }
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
    for (auto* p : primes)
    {
        combined.push_back(p);
    }
    return simplify_row(arena, combined.data(), static_cast<uint32_t>(combined.size()));
}

Node* make_row(Arena& arena, Node* const* items, uint32_t count)
{
    Node* n = arena.alloc<Node>();
    n->kind = NodeKind::Row;
    n->atom_class = AtomClass::Ord;
    if (count > 0)
    {
        Node** arr = arena.alloc_array<Node*>(count);
        for (uint32_t i = 0; i < count; ++i)
        {
            arr[i] = items[i];
        }
        n->row.items = arr;
        n->row.count = count;
    }
    else
    {
        n->row.items = nullptr;
        n->row.count = 0;
    }
    return n;
}

Node* simplify_row(Arena& arena, Node* const* items, uint32_t count)
{
    if (count == 1 && items[0])
    {
        return items[0];
    }
    return make_row(arena, items, count);
}

Node* make_symbol(Arena& arena, uint32_t cp, AtomClass cls, MathVariant var, bool large_op)
{
    Node* n = arena.alloc<Node>();
    n->kind = NodeKind::Symbol;
    n->atom_class = cls;
    n->symbol.codepoint = cp;
    n->symbol.variant = var;
    n->symbol.is_large_op = large_op;
    return n;
}

Node* make_text(Arena& arena, std::string_view text, MathVariant var, bool is_op, AtomClass cls)
{
    std::string_view copied = arena.copy_string(text);
    Node* n = arena.alloc<Node>();
    n->kind = NodeKind::Text;
    n->atom_class = cls;
    n->text.data = copied.data();
    n->text.len = static_cast<uint32_t>(copied.size());
    n->text.variant = var;
    n->text.is_operator = is_op;
    return n;
}

Node* make_frac(Arena& arena, Node* num, Node* den, bool has_bar)
{
    Node* n = arena.alloc<Node>();
    n->kind = NodeKind::Frac;
    n->atom_class = AtomClass::Inner;
    n->frac.num = num ? num : make_row(arena, nullptr, 0);
    n->frac.den = den ? den : make_row(arena, nullptr, 0);
    n->frac.has_bar = has_bar;
    return n;
}

Node* make_sqrt(Arena& arena, Node* body, Node* degree)
{
    Node* n = arena.alloc<Node>();
    n->kind = NodeKind::Sqrt;
    n->atom_class = AtomClass::Ord;
    n->sqrt.body = body ? body : make_row(arena, nullptr, 0);
    n->sqrt.degree = degree;
    return n;
}

Node* make_scripts(Arena& arena, Node* base, Node* sub, Node* sup, LimitsMode limits)
{
    Node* n = arena.alloc<Node>();
    n->kind = NodeKind::Scripts;
    n->atom_class = base ? base->atom_class : AtomClass::Ord;
    n->scripts.base = base ? base : make_row(arena, nullptr, 0);
    n->scripts.sub = sub;
    n->scripts.sup = sup;
    n->scripts.limits = limits;
    return n;
}

Node* make_delimited(Arena& arena, uint32_t left_cp, uint32_t right_cp, Node* body)
{
    Node* n = arena.alloc<Node>();
    n->kind = NodeKind::Delimited;
    n->atom_class = AtomClass::Inner;
    n->delimited.left_cp = left_cp;
    n->delimited.right_cp = right_cp;
    n->delimited.body = body ? body : make_row(arena, nullptr, 0);
    return n;
}

Node* make_accent(Arena& arena, uint32_t accent_cp, Node* body, bool wide)
{
    Node* n = arena.alloc<Node>();
    n->kind = NodeKind::Accent;
    n->atom_class = AtomClass::Ord;
    n->accent.accent_cp = accent_cp;
    n->accent.body = body ? body : make_row(arena, nullptr, 0);
    n->accent.wide = wide;
    return n;
}

Node* make_over_under(Arena& arena, OverUnderKind kind, Node* body, Node* annotation)
{
    Node* n = arena.alloc<Node>();
    n->kind = NodeKind::OverUnder;
    n->atom_class =
        (kind == OverUnderKind::Overbrace || kind == OverUnderKind::Underbrace) ? AtomClass::Op : AtomClass::Ord;
    n->over_under.op_kind = kind;
    n->over_under.body = body ? body : make_row(arena, nullptr, 0);
    n->over_under.annotation = annotation;
    return n;
}

Node* make_matrix(Arena& arena, uint32_t rows, uint32_t cols, Node** cells, uint32_t left_delim, uint32_t right_delim,
                  bool is_cases, bool is_aligned)
{
    Node* n = arena.alloc<Node>();
    n->kind = NodeKind::Matrix;
    n->atom_class = (left_delim != 0 || right_delim != 0) ? AtomClass::Inner : AtomClass::Ord;
    n->matrix.rows = rows;
    n->matrix.cols = cols;
    n->matrix.cells = cells;
    n->matrix.left_delim = left_delim;
    n->matrix.right_delim = right_delim;
    n->matrix.is_cases = is_cases;
    n->matrix.is_aligned = is_aligned;
    return n;
}

Node* make_space(Arena& arena, float mu)
{
    Node* n = arena.alloc<Node>();
    n->kind = NodeKind::Space;
    n->atom_class = AtomClass::Ord;
    n->space.mu = mu;
    return n;
}

Node* make_style(Arena& arena, MathStyle style, Node* body)
{
    Node* n = arena.alloc<Node>();
    n->kind = NodeKind::StyleChange;
    n->atom_class = body ? body->atom_class : AtomClass::Ord;
    n->style_change.style = style;
    n->style_change.body = body ? body : make_row(arena, nullptr, 0);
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
        if (cp == 0x222Bu || cp == 0x222Cu || cp == 0x222Du || cp == 0x222Eu)
        {
            return false;
        }
        return true;
    }
    if (base->kind == NodeKind::Text && base->text.is_operator)
    {
        bool has_limits = false;
        if (lookup_operator(base->text_view(), has_limits))
        {
            return has_limits;
        }
    }
    if (base->kind == NodeKind::OverUnder &&
        (base->over_under.op_kind == OverUnderKind::Overbrace || base->over_under.op_kind == OverUnderKind::Underbrace))
    {
        return true;
    }
    return false;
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
