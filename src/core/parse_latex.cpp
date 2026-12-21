#include "parse.hpp"

#include "math_unicode.hpp"

#include <string>
#include <vector>

namespace fex
{
namespace
{

using namespace detail;

struct AsciiSym
{
    char ch;
    uint32_t cp;
    AtomClass cls;
};

struct SpaceCmd
{
    std::string_view cmd;
    float mu;
};

struct EscapedSym
{
    std::string_view cmd;
    uint32_t cp;
    AtomClass cls;
};

struct OverUnderCmd
{
    std::string_view cmd;
    OverUnderKind kind;
    bool has_annotation;
};

struct StyleCmd
{
    std::string_view cmd;
    MathStyle style;
};

// clang-format off
constexpr AsciiSym kAsciiSyms[] = {
    {'+', '+',     AtomClass::Bin},   {'-', 0x2212u, AtomClass::Bin},
    {'*', 0x22C5u, AtomClass::Bin},   {'=', '=',     AtomClass::Rel},
    {'<', '<',     AtomClass::Rel},   {'>', '>',     AtomClass::Rel},
    {':', ':',     AtomClass::Rel},   {',', ',',     AtomClass::Punct},
    {';', ';',     AtomClass::Punct}, {'!', '!',     AtomClass::Close},
};

constexpr SpaceCmd kSpaces[] = {
    {",", 3.0f}, {":", 4.0f}, {";", 5.0f}, {"!", -3.0f}, {" ", 6.0f}, {"quad", 18.0f}, {"qquad", 36.0f},
};

constexpr EscapedSym kEscaped[] = {
    {"{", '{', AtomClass::Open}, {"}", '}', AtomClass::Close},
    {"|", 0x2016u, AtomClass::Ord}, {"%", '%', AtomClass::Ord},
};

constexpr std::string_view kSizingHints[] = {
    "big", "Big", "bigg", "Bigg", "bigl", "bigr", "Bigl", "Bigr", "biggl", "biggr", "Biggl", "Biggr",
};

constexpr OverUnderCmd kOverUnder[] = {
    {"overline", OverUnderKind::Overline, false},     {"underline", OverUnderKind::Underline, false},
    {"overbrace", OverUnderKind::Overbrace, false},   {"underbrace", OverUnderKind::Underbrace, false},
    {"overset", OverUnderKind::Overset, true},        {"underset", OverUnderKind::Underset, true},
};

constexpr StyleCmd kStyles[] = {
    {"displaystyle", MathStyle::Display},
    {"textstyle", MathStyle::Text},
    {"scriptstyle", MathStyle::Script},
    {"scriptscriptstyle", MathStyle::ScriptScript},
};
// clang-format on

class LatexParser
{
  public:
    LatexParser(std::string_view input, Arena& arena) : s_(input), arena_(arena)
    {
    }

    ParseResult parse()
    {
        skip_ws();
        if (pos_ >= s_.size())
        {
            fail(0, "empty input");
            return result();
        }
        Node* root = parse_sequence(0, {});
        skip_ws();
        if (ok_ && pos_ < s_.size())
        {
            fail(pos_, std::string("unexpected character '") + s_[pos_] + "'");
        }
        if (!ok_)
        {
            return result();
        }
        return {root, true, 0, {}};
    }

  private:
    std::string_view s_;
    size_t pos_ = 0;
    Arena& arena_;
    int nesting_ = 0;
    bool ok_ = true;
    size_t err_off_ = 0;
    std::string err_msg_;

    void skip_ws()
    {
        while (pos_ < s_.size())
        {
            const char c = s_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
            {
                ++pos_;
            }
            else if (c == '%')
            {
                while (pos_ < s_.size() && s_[pos_] != '\n')
                {
                    ++pos_;
                }
            }
            else
            {
                break;
            }
        }
    }

    void fail(size_t off, std::string msg)
    {
        if (ok_)
        {
            ok_ = false;
            err_off_ = off;
            err_msg_ = std::move(msg);
        }
    }

    ParseResult result() const
    {
        return {nullptr, ok_, err_off_, err_msg_};
    }

    static bool is_alpha(char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    }

    std::string_view scan_command_name(size_t start) const
    {
        if (start >= s_.size())
        {
            return {};
        }
        if (!is_alpha(s_[start]))
        {
            return s_.substr(start, 1);
        }
        size_t i = start;
        while (i < s_.size() && is_alpha(s_[i]))
        {
            ++i;
        }
        return s_.substr(start, i - start);
    }

    std::string_view read_command_name()
    {
        const std::string_view cmd = scan_command_name(pos_ + 1);
        pos_ += 1 + cmd.size();
        return cmd;
    }

    std::string_view peek_command_name() const
    {
        return (pos_ < s_.size() && s_[pos_] == '\\') ? scan_command_name(pos_ + 1) : std::string_view{};
    }

    Node* parse_enclosed(char close)
    {
        ++pos_;
        Node* inner = parse_sequence(close, {});
        skip_ws();
        if (pos_ >= s_.size() || s_[pos_] != close)
        {
            fail(pos_, std::string("expected closing '") + close + "'");
            return nullptr;
        }
        ++pos_;
        return inner;
    }

    uint32_t parse_delimiter_spec()
    {
        skip_ws();
        if (pos_ >= s_.size())
        {
            fail(pos_, "expected delimiter");
            return 0;
        }
        if (s_[pos_] == '\\')
        {
            const size_t cmd_off = pos_;
            const std::string_view cmd = read_command_name();
            if (cmd == "|")
            {
                return 0x2016u;
            }
            uint32_t cp = 0;
            if (lookup_delimiter(cmd, cp))
            {
                return cp;
            }
            fail(cmd_off, "unknown delimiter '\\" + std::string(cmd) + "'");
            return 0;
        }
        const char c = s_[pos_++];
        uint32_t cp = 0;
        return lookup_delimiter(std::string_view(&c, 1), cp) ? cp
                                                             : static_cast<uint32_t>(static_cast<unsigned char>(c));
    }

    Node* parse_group_arg()
    {
        skip_ws();
        if (pos_ >= s_.size())
        {
            fail(pos_, "expected argument");
            return nullptr;
        }
        return s_[pos_] == '{' ? parse_enclosed('}') : parse_atom();
    }

    std::string read_braced_raw()
    {
        skip_ws();
        if (pos_ >= s_.size() || s_[pos_] != '{')
        {
            fail(pos_, "expected '{'");
            return {};
        }
        const size_t start = ++pos_;
        int depth = 1;
        while (pos_ < s_.size() && depth > 0)
        {
            if (s_[pos_] == '{')
            {
                ++depth;
            }
            else if (s_[pos_] == '}' && --depth == 0)
            {
                break;
            }
            ++pos_;
        }
        if (depth != 0)
        {
            fail(start, "unclosed '{'");
            return {};
        }
        std::string out(s_.substr(start, pos_ - start));
        ++pos_; // '}'
        return out;
    }

    Node* parse_sequence(char stop_char, std::string_view stop_cmd, bool stop_on_cell = false, bool stop_on_row = false)
    {
        std::vector<Node*> items;
        while (ok_)
        {
            skip_ws();
            if (pos_ >= s_.size())
            {
                break;
            }
            const char c = s_[pos_];
            if ((stop_char != 0 && c == stop_char) || (stop_char == 0 && c == '}') || (stop_on_cell && c == '&'))
            {
                break;
            }
            if (c == '\\')
            {
                const std::string_view pcmd = peek_command_name();
                if ((!stop_cmd.empty() && pcmd == stop_cmd) || (stop_on_row && pcmd == "\\") ||
                    (stop_cmd.empty() && pcmd == "end"))
                {
                    break;
                }
            }

            Node* base = parse_atom();
            if (!ok_ || !base)
            {
                break;
            }

            Node* sub = nullptr;
            Node* sup = nullptr;
            LimitsMode limits = LimitsMode::Auto;
            bool has_scripts = false;
            std::vector<Node*> primes;

            while (ok_)
            {
                skip_ws();
                if (pos_ >= s_.size())
                {
                    break;
                }
                const char sc = s_[pos_];
                if (sc == '_' || sc == '^')
                {
                    ++pos_;
                    (sc == '_' ? sub : sup) = parse_group_arg();
                    has_scripts = true;
                }
                else if (sc == '\'')
                {
                    ++pos_;
                    primes.push_back(make_symbol(arena_, 0x2032u, AtomClass::Ord, MathVariant::Normal));
                }
                else if (sc == '\\')
                {
                    const auto pcmd = peek_command_name();
                    if (pcmd == "limits" || pcmd == "nolimits")
                    {
                        read_command_name();
                        limits = (pcmd == "limits") ? LimitsMode::Limits : LimitsMode::NoLimits;
                    }
                    else
                    {
                        break;
                    }
                }
                else
                {
                    break;
                }
            }

            if (!primes.empty())
            {
                sup = merge_primes_into_sup(arena_, sup, primes);
                has_scripts = true;
            }
            if (has_scripts)
            {
                base = make_scripts(arena_, base, sub, sup, limits);
            }
            items.push_back(base);
        }
        return simplify_row(arena_, items.data(), static_cast<uint32_t>(items.size()));
    }

    Node* parse_atom()
    {
        const NestingGuard guard(nesting_);
        if (nesting_ > kMaxNesting)
        {
            fail(pos_, "expression is nested too deeply");
            return nullptr;
        }
        skip_ws();
        if (pos_ >= s_.size())
        {
            fail(pos_, "unexpected end of input");
            return nullptr;
        }
        const char c = s_[pos_];
        if (c == '{')
        {
            return parse_enclosed('}');
        }
        if (c == '(' || c == '[')
        {
            const uint32_t close = c == '(' ? ')' : ']';
            Node* body = parse_enclosed(static_cast<char>(close));
            return body ? make_delimited(arena_, static_cast<uint32_t>(c), close, body) : nullptr;
        }
        if (c == '\\')
        {
            return parse_command();
        }
        if (static_cast<unsigned char>(c) >= 0x80u)
        {
            return make_symbol(arena_, decode_utf8(s_, pos_), AtomClass::Ord, MathVariant::Normal);
        }

        ++pos_;
        if (is_alpha(c))
        {
            return make_symbol(arena_, static_cast<uint32_t>(c), AtomClass::Ord, MathVariant::Auto);
        }
        if (c == ')' || c == ']')
        {
            fail(pos_ - 1, std::string("unexpected closing '") + c + "'");
            return nullptr;
        }
        for (const auto& entry : kAsciiSyms)
        {
            if (entry.ch == c)
            {
                return make_symbol(arena_, entry.cp, entry.cls, MathVariant::Normal);
            }
        }
        return make_symbol(arena_, static_cast<uint32_t>(c), AtomClass::Ord, MathVariant::Normal);
    }

    Node* parse_command()
    {
        const size_t cmd_off = pos_;
        const std::string_view cmd = read_command_name();
        if (cmd.empty())
        {
            fail(cmd_off, "trailing '\\'");
            return nullptr;
        }
        for (const auto& sp : kSpaces)
        {
            if (sp.cmd == cmd)
            {
                return make_space(arena_, sp.mu);
            }
        }
        for (const auto& es : kEscaped)
        {
            if (es.cmd == cmd)
            {
                return make_symbol(arena_, es.cp, es.cls, MathVariant::Normal);
            }
        }
        for (std::string_view hint : kSizingHints)
        {
            if (hint == cmd)
            {
                return parse_atom();
            }
        }
        if (cmd == "frac" || cmd == "dfrac" || cmd == "tfrac" || cmd == "binom" || cmd == "dbinom" || cmd == "tbinom")
        {
            Node* num = parse_group_arg();
            Node* den = parse_group_arg();
            return make_frac(arena_, num, den, cmd.ends_with("frac"));
        }
        if (cmd == "sqrt")
        {
            skip_ws();
            Node* deg = (pos_ < s_.size() && s_[pos_] == '[') ? parse_enclosed(']') : nullptr;
            return make_sqrt(arena_, parse_group_arg(), deg);
        }
        if (cmd == "left")
        {
            const uint32_t ld = parse_delimiter_spec();
            if (!ok_)
            {
                return nullptr;
            }
            Node* body = parse_sequence(0, "right");
            if (!ok_)
            {
                return nullptr;
            }
            skip_ws();
            if (peek_command_name() != "right")
            {
                fail(cmd_off, "expected matching '\\right'");
                return nullptr;
            }
            read_command_name();
            return make_delimited(arena_, ld, parse_delimiter_spec(), body);
        }
        if (cmd == "text" || cmd == "textrm" || cmd == "mbox" || cmd == "operatorname")
        {
            const bool is_op = cmd == "operatorname";
            return make_text(arena_, read_braced_raw(), MathVariant::Normal, is_op,
                             is_op ? AtomClass::Op : AtomClass::Ord);
        }
        MathVariant var = MathVariant::Auto;
        if (lookup_variant(cmd, var))
        {
            return apply_variant(parse_group_arg(), var);
        }
        uint32_t acc_cp = 0;
        bool acc_wide = false;
        if (lookup_accent(cmd, acc_cp, acc_wide))
        {
            return make_accent(arena_, acc_cp, parse_group_arg(), acc_wide);
        }
        for (const auto& ou : kOverUnder)
        {
            if (ou.cmd == cmd)
            {
                Node* ann = ou.has_annotation ? parse_group_arg() : nullptr;
                return make_over_under(arena_, ou.kind, parse_group_arg(), ann);
            }
        }
        for (const auto& st : kStyles)
        {
            if (st.cmd == cmd)
            {
                return make_style(arena_, st.style, parse_sequence('}', {}));
            }
        }
        if (cmd == "begin")
        {
            return parse_environment(cmd_off);
        }
        uint32_t dcp = 0;
        if (lookup_delimiter(cmd, dcp) && cmd != "." && cmd != "(" && cmd != ")" && cmd != "[" && cmd != "]")
        {
            return make_symbol(arena_, dcp, AtomClass::Ord, MathVariant::Normal);
        }
        bool has_limits = false;
        if (lookup_operator(cmd, has_limits))
        {
            return make_text(arena_, cmd, MathVariant::Normal, true, AtomClass::Op);
        }
        if (const auto* sym = lookup_symbol(cmd))
        {
            return make_symbol(arena_, sym->codepoint, sym->atom_class, sym->variant, sym->is_large_op);
        }

        fail(cmd_off, "unknown LaTeX command '\\" + std::string(cmd) + "'");
        return nullptr;
    }

    Node* parse_environment(size_t begin_off)
    {
        const std::string env = read_braced_raw();
        if (!ok_)
        {
            return nullptr;
        }
        MatrixSpec mspec{};
        if (!lookup_matrix_spec(env, mspec))
        {
            fail(begin_off, "unsupported environment '" + env + "'");
            return nullptr;
        }

        std::vector<std::vector<Node*>> rows(1);
        while (ok_)
        {
            Node* cell = parse_sequence(0, "end", /*stop_on_cell=*/true, /*stop_on_row=*/true);
            rows.back().push_back(cell ? cell : make_row(arena_, nullptr, 0));
            skip_ws();
            if (pos_ < s_.size() && s_[pos_] == '&')
            {
                ++pos_;
                continue;
            }
            if (peek_command_name() == "\\")
            {
                read_command_name();
                rows.emplace_back();
                continue;
            }
            break;
        }

        skip_ws();
        if (peek_command_name() != "end")
        {
            fail(begin_off, "expected '\\end{" + env + "}'");
            return nullptr;
        }
        read_command_name();
        const std::string end_env = read_braced_raw();
        if (end_env != env)
        {
            fail(begin_off, "mismatched '\\end{" + end_env + "}' for '\\begin{" + env + "}'");
            return nullptr;
        }

        // Drop empty trailing row if environment ended with '\\'.
        if (rows.size() > 1 && rows.back().size() == 1 && rows.back()[0]->kind == NodeKind::Row &&
            rows.back()[0]->row.count == 0)
        {
            rows.pop_back();
        }
        return build_matrix_from_rows(arena_, rows, mspec);
    }
};

} // namespace

ParseResult parse_latex(std::string_view input, Arena& arena)
{
    LatexParser parser(input, arena);
    return parser.parse();
}

} // namespace fex
