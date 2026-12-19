#include "parse.hpp"

#include "math_unicode.hpp"

#include <string>
#include <vector>

namespace fex
{
namespace
{

using namespace detail;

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
        ParseResult r;
        r.root = root;
        r.ok = true;
        return r;
    }

  private:
    std::string_view s_;
    size_t pos_ = 0;
    Arena& arena_;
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
        ParseResult r;
        r.ok = ok_;
        r.error_offset = err_off_;
        r.error_message = err_msg_;
        return r;
    }

    static bool is_alpha(char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    }

    std::string_view read_command_name()
    {
        // Assumes s_[pos_] == '\\'
        ++pos_;
        if (pos_ >= s_.size())
        {
            return {};
        }
        if (!is_alpha(s_[pos_]))
        {
            const size_t start = pos_;
            ++pos_;
            return s_.substr(start, 1);
        }
        const size_t start = pos_;
        while (pos_ < s_.size() && is_alpha(s_[pos_]))
        {
            ++pos_;
        }
        return s_.substr(start, pos_ - start);
    }

    std::string_view peek_command_name() const
    {
        if (pos_ >= s_.size() || s_[pos_] != '\\' || pos_ + 1 >= s_.size())
        {
            return {};
        }
        size_t i = pos_ + 1;
        if (!is_alpha(s_[i]))
        {
            return s_.substr(i, 1);
        }
        const size_t start = i;
        while (i < s_.size() && is_alpha(s_[i]))
        {
            ++i;
        }
        return s_.substr(start, i - start);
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
        std::string_view sv(&c, 1);
        uint32_t cp = 0;
        if (lookup_delimiter(sv, cp))
        {
            return cp;
        }
        return static_cast<uint32_t>(static_cast<unsigned char>(c));
    }

    Node* parse_group_arg(bool required = true)
    {
        skip_ws();
        if (pos_ >= s_.size())
        {
            if (required)
            {
                fail(pos_, "expected argument");
            }
            return nullptr;
        }
        if (s_[pos_] == '{')
        {
            ++pos_;
            Node* inner = parse_sequence('}', {});
            skip_ws();
            if (pos_ >= s_.size() || s_[pos_] != '}')
            {
                fail(pos_, "expected closing '}'");
                return nullptr;
            }
            ++pos_;
            return inner;
        }
        // Single atom argument
        return parse_atom();
    }

    std::string read_braced_raw()
    {
        skip_ws();
        if (pos_ >= s_.size() || s_[pos_] != '{')
        {
            fail(pos_, "expected '{'");
            return {};
        }
        ++pos_;
        const size_t start = pos_;
        int depth = 1;
        while (pos_ < s_.size() && depth > 0)
        {
            if (s_[pos_] == '{')
            {
                ++depth;
            }
            else if (s_[pos_] == '}')
            {
                --depth;
                if (depth == 0)
                {
                    break;
                }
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

    Node* parse_optional_bracket_arg()
    {
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == '[')
        {
            ++pos_;
            Node* inner = parse_sequence(']', {});
            skip_ws();
            if (pos_ >= s_.size() || s_[pos_] != ']')
            {
                fail(pos_, "expected closing ']'");
                return nullptr;
            }
            ++pos_;
            return inner;
        }
        return nullptr;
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
            if (stop_char != 0 && c == stop_char)
            {
                break;
            }
            if (stop_on_cell && c == '&')
            {
                break;
            }
            if (c == '\\')
            {
                const std::string_view pcmd = peek_command_name();
                if (!stop_cmd.empty() && pcmd == stop_cmd)
                {
                    break;
                }
                if (stop_on_row && pcmd == "\\")
                {
                    break;
                }
                if (stop_cmd.empty() && pcmd == "end")
                {
                    break;
                }
            }

            // Unmatched closing brace stops top-level error cleanly
            if (stop_char == 0 && c == '}')
            {
                break;
            }

            Node* base = parse_atom();
            if (!ok_ || !base)
            {
                break;
            }

            // Attach postfix scripts (`_`, `^`), `\limits` / `\nolimits`, and primes (`'`).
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
                if (s_[pos_] == '_')
                {
                    ++pos_;
                    sub = parse_group_arg(true);
                    has_scripts = true;
                }
                else if (s_[pos_] == '^')
                {
                    ++pos_;
                    sup = parse_group_arg(true);
                    has_scripts = true;
                }
                else if (s_[pos_] == '\'')
                {
                    ++pos_;
                    primes.push_back(make_symbol(arena_, 0x2032u, AtomClass::Ord, MathVariant::Normal));
                }
                else if (s_[pos_] == '\\')
                {
                    const auto pcmd = peek_command_name();
                    if (pcmd == "limits")
                    {
                        read_command_name();
                        limits = LimitsMode::Limits;
                    }
                    else if (pcmd == "nolimits")
                    {
                        read_command_name();
                        limits = LimitsMode::NoLimits;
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
        skip_ws();
        if (pos_ >= s_.size())
        {
            fail(pos_, "unexpected end of input");
            return nullptr;
        }
        const char c = s_[pos_];

        if (c == '{')
        {
            ++pos_;
            Node* inner = parse_sequence('}', {});
            skip_ws();
            if (pos_ >= s_.size() || s_[pos_] != '}')
            {
                fail(pos_, "expected closing '}'");
                return nullptr;
            }
            ++pos_;
            return inner;
        }

        if (c == '\\')
        {
            return parse_command();
        }

        // UTF-8 symbol
        if (static_cast<unsigned char>(c) >= 0x80u)
        {
            const uint32_t cp = decode_utf8(s_, pos_);
            return make_symbol(arena_, cp, AtomClass::Ord, MathVariant::Normal);
        }

        // Explicit auto-sizing paired delimiters `(...)` and `[...]` matching FeX AST.
        if (c == '(')
        {
            ++pos_;
            Node* body = parse_sequence(')', {});
            skip_ws();
            if (pos_ >= s_.size() || s_[pos_] != ')')
            {
                fail(pos_, "expected closing ')'");
                return nullptr;
            }
            ++pos_;
            return make_delimited(arena_, '(', ')', body);
        }
        if (c == '[')
        {
            ++pos_;
            Node* body = parse_sequence(']', {});
            skip_ws();
            if (pos_ >= s_.size() || s_[pos_] != ']')
            {
                fail(pos_, "expected closing ']'");
                return nullptr;
            }
            ++pos_;
            return make_delimited(arena_, '[', ']', body);
        }

        ++pos_;
        if (c >= '0' && c <= '9')
        {
            return make_symbol(arena_, static_cast<uint32_t>(c), AtomClass::Ord, MathVariant::Normal);
        }
        if (is_alpha(c))
        {
            return make_symbol(arena_, static_cast<uint32_t>(c), AtomClass::Ord, MathVariant::Auto);
        }
        if (c == '+')
        {
            return make_symbol(arena_, '+', AtomClass::Bin, MathVariant::Normal);
        }
        if (c == '-')
        {
            return make_symbol(arena_, 0x2212u, AtomClass::Bin, MathVariant::Normal);
        }
        if (c == '*')
        {
            return make_symbol(arena_, 0x22C5u, AtomClass::Bin, MathVariant::Normal);
        }
        if (c == '=')
        {
            return make_symbol(arena_, '=', AtomClass::Rel, MathVariant::Normal);
        }
        if (c == '<')
        {
            return make_symbol(arena_, '<', AtomClass::Rel, MathVariant::Normal);
        }
        if (c == '>')
        {
            return make_symbol(arena_, '>', AtomClass::Rel, MathVariant::Normal);
        }
        if (c == ',')
        {
            return make_symbol(arena_, ',', AtomClass::Punct, MathVariant::Normal);
        }
        if (c == ';')
        {
            return make_symbol(arena_, ';', AtomClass::Punct, MathVariant::Normal);
        }
        if (c == ':')
        {
            return make_symbol(arena_, ':', AtomClass::Rel, MathVariant::Normal);
        }
        if (c == '!')
        {
            return make_symbol(arena_, '!', AtomClass::Close, MathVariant::Normal);
        }
        if (c == '.')
        {
            return make_symbol(arena_, '.', AtomClass::Ord, MathVariant::Normal);
        }
        if (c == '/')
        {
            return make_symbol(arena_, '/', AtomClass::Ord, MathVariant::Normal);
        }
        if (c == '|')
        {
            return make_symbol(arena_, '|', AtomClass::Ord, MathVariant::Normal);
        }
        if (c == ')' || c == ']')
        {
            fail(pos_ - 1, std::string("unexpected closing '") + c + "'");
            return nullptr;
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

        // Spacing commands
        if (cmd == ",")
        {
            return make_space(arena_, 3.0f);
        }
        if (cmd == ":")
        {
            return make_space(arena_, 4.0f);
        }
        if (cmd == ";")
        {
            return make_space(arena_, 5.0f);
        }
        if (cmd == "!")
        {
            return make_space(arena_, -3.0f);
        }
        if (cmd == " ")
        {
            return make_space(arena_, 6.0f);
        }
        if (cmd == "quad")
        {
            return make_space(arena_, 18.0f);
        }
        if (cmd == "qquad")
        {
            return make_space(arena_, 36.0f);
        }

        // Escaped delimiters
        if (cmd == "{")
        {
            return make_symbol(arena_, '{', AtomClass::Open, MathVariant::Normal);
        }
        if (cmd == "}")
        {
            return make_symbol(arena_, '}', AtomClass::Close, MathVariant::Normal);
        }
        if (cmd == "|")
        {
            return make_symbol(arena_, 0x2016u, AtomClass::Ord, MathVariant::Normal);
        }
        if (cmd == "%")
        {
            return make_symbol(arena_, '%', AtomClass::Ord, MathVariant::Normal);
        }

        // Sizing hints (ignored cleanly; auto-sizing handles delimiters)
        if (cmd == "big" || cmd == "Big" || cmd == "bigg" || cmd == "Bigg" || cmd == "bigl" || cmd == "bigr" ||
            cmd == "Bigl" || cmd == "Bigr" || cmd == "biggl" || cmd == "biggr" || cmd == "Biggl" || cmd == "Biggr")
        {
            return parse_atom();
        }

        // Fractions / binomials
        if (cmd == "frac" || cmd == "dfrac" || cmd == "tfrac")
        {
            Node* num = parse_group_arg(true);
            Node* den = parse_group_arg(true);
            return make_frac(arena_, num, den, true);
        }
        if (cmd == "binom" || cmd == "dbinom" || cmd == "tbinom")
        {
            Node* num = parse_group_arg(true);
            Node* den = parse_group_arg(true);
            return make_frac(arena_, num, den, false);
        }

        // Roots
        if (cmd == "sqrt")
        {
            Node* deg = parse_optional_bracket_arg();
            Node* body = parse_group_arg(true);
            return make_sqrt(arena_, body, deg);
        }

        // Extensible delimiters `\left ... \right`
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
            if (pos_ >= s_.size() || s_[pos_] != '\\' || peek_command_name() != "right")
            {
                fail(cmd_off, "expected matching '\\right'");
                return nullptr;
            }
            read_command_name();
            const uint32_t rd = parse_delimiter_spec();
            return make_delimited(arena_, ld, rd, body);
        }

        // Text / operatorname / font variants
        if (cmd == "text" || cmd == "textrm" || cmd == "mbox")
        {
            std::string raw = read_braced_raw();
            return make_text(arena_, raw, MathVariant::Normal, false, AtomClass::Ord);
        }
        if (cmd == "operatorname")
        {
            std::string raw = read_braced_raw();
            return make_text(arena_, raw, MathVariant::Normal, true, AtomClass::Op);
        }
        MathVariant var = MathVariant::Auto;
        if (lookup_variant(cmd, var))
        {
            Node* inner = parse_group_arg(true);
            return apply_variant(inner, var);
        }

        // Accents
        uint32_t acc_cp = 0;
        bool acc_wide = false;
        if (lookup_accent(cmd, acc_cp, acc_wide))
        {
            Node* inner = parse_group_arg(true);
            return make_accent(arena_, acc_cp, inner, acc_wide);
        }

        // Over/under
        if (cmd == "overline")
        {
            return make_over_under(arena_, OverUnderKind::Overline, parse_group_arg(true), nullptr);
        }
        if (cmd == "underline")
        {
            return make_over_under(arena_, OverUnderKind::Underline, parse_group_arg(true), nullptr);
        }
        if (cmd == "overbrace")
        {
            return make_over_under(arena_, OverUnderKind::Overbrace, parse_group_arg(true), nullptr);
        }
        if (cmd == "underbrace")
        {
            return make_over_under(arena_, OverUnderKind::Underbrace, parse_group_arg(true), nullptr);
        }
        if (cmd == "overset")
        {
            Node* top = parse_group_arg(true);
            Node* body = parse_group_arg(true);
            return make_over_under(arena_, OverUnderKind::Overset, body, top);
        }
        if (cmd == "underset")
        {
            Node* bot = parse_group_arg(true);
            Node* body = parse_group_arg(true);
            return make_over_under(arena_, OverUnderKind::Underset, body, bot);
        }

        // Style switches
        if (cmd == "displaystyle")
        {
            return make_style(arena_, MathStyle::Display, parse_sequence('}', {}));
        }
        if (cmd == "textstyle")
        {
            return make_style(arena_, MathStyle::Text, parse_sequence('}', {}));
        }
        if (cmd == "scriptstyle")
        {
            return make_style(arena_, MathStyle::Script, parse_sequence('}', {}));
        }
        if (cmd == "scriptscriptstyle")
        {
            return make_style(arena_, MathStyle::ScriptScript, parse_sequence('}', {}));
        }

        // Environments
        if (cmd == "begin")
        {
            return parse_environment(cmd_off);
        }

        // Delimiter symbols outside \left/\right
        uint32_t dcp = 0;
        if (lookup_delimiter(cmd, dcp) && cmd != "." && cmd != "(" && cmd != ")" && cmd != "[" && cmd != "]")
        {
            return make_symbol(arena_, dcp, AtomClass::Ord, MathVariant::Normal);
        }

        // Known upright operators
        bool has_limits = false;
        if (lookup_operator(cmd, has_limits))
        {
            return make_text(arena_, cmd, MathVariant::Normal, true, AtomClass::Op);
        }

        // Known symbols
        if (const auto* sym = lookup_symbol(cmd))
        {
            return make_symbol(arena_, sym->codepoint, sym->atom_class, sym->variant, sym->is_large_op);
        }

        fail(cmd_off, "unknown LaTeX command '\\" + std::string(cmd) + "'");
        return nullptr;
    }

    Node* parse_environment(size_t begin_off)
    {
        std::string env = read_braced_raw();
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

        std::vector<std::vector<Node*>> rows;
        rows.emplace_back();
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
            if (pos_ < s_.size() && s_[pos_] == '\\' && peek_command_name() == "\\")
            {
                read_command_name();
                rows.emplace_back();
                continue;
            }
            break;
        }

        skip_ws();
        if (pos_ >= s_.size() || s_[pos_] != '\\' || peek_command_name() != "end")
        {
            fail(begin_off, "expected '\\end{" + env + "}'");
            return nullptr;
        }
        read_command_name();
        std::string end_env = read_braced_raw();
        if (end_env != env)
        {
            fail(begin_off, "mismatched '\\end{" + end_env + "}' for '\\begin{" + env + "}'");
            return nullptr;
        }

        // Drop empty trailing row if environment ended with '\\'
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
