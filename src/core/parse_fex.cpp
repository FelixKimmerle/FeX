#include "parse.hpp"

#include "math_unicode.hpp"

#include <cctype>
#include <string>
#include <vector>

namespace fex
{
namespace
{

using namespace detail;

enum class TokKind
{
    End,
    Number,
    Ident,
    String,
    Op, // single or multi-char punctuation / operator
};

struct Token
{
    TokKind kind = TokKind::End;
    std::string_view text;
    size_t offset = 0;
};

bool is_ident_start(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool is_ident_cont(char c)
{
    return is_ident_start(c);
}

bool is_digit(char c)
{
    return c >= '0' && c <= '9';
}

std::vector<Token> tokenize(std::string_view input, bool& ok, size_t& err_off, std::string& err_msg)
{
    std::vector<Token> toks;
    size_t i = 0;
    while (i < input.size())
    {
        const char c = input[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
        {
            ++i;
            continue;
        }
        // UTF-8 non-ASCII character
        if (static_cast<unsigned char>(c) >= 0x80u)
        {
            const size_t start = i;
            decode_utf8(input, i);
            toks.push_back({TokKind::Op, input.substr(start, i - start), start});
            continue;
        }
        if (is_digit(c))
        {
            const size_t start = i;
            while (i < input.size() && is_digit(input[i]))
            {
                ++i;
            }
            if (i + 1 < input.size() && input[i] == '.' && is_digit(input[i + 1]))
            {
                ++i;
                while (i < input.size() && is_digit(input[i]))
                {
                    ++i;
                }
            }
            toks.push_back({TokKind::Number, input.substr(start, i - start), start});
            continue;
        }
        if (is_ident_start(c))
        {
            const size_t start = i;
            while (i < input.size() && is_ident_cont(input[i]))
            {
                ++i;
            }
            toks.push_back({TokKind::Ident, input.substr(start, i - start), start});
            continue;
        }
        if (c == '"')
        {
            const size_t start = i++;
            while (i < input.size() && input[i] != '"')
            {
                if (input[i] == '\\' && i + 1 < input.size())
                {
                    i += 2;
                }
                else
                {
                    ++i;
                }
            }
            if (i >= input.size())
            {
                ok = false;
                err_off = start;
                err_msg = "unterminated string literal";
                return toks;
            }
            ++i; // closing quote
            toks.push_back({TokKind::String, input.substr(start, i - start), start});
            continue;
        }

        // Longest-match multi-char operators
        const std::string_view rem = input.substr(i);
        const char* const multi3[] = {"<=>", "<->", "|->", "..."};
        bool matched = false;
        for (const char* m : multi3)
        {
            if (rem.starts_with(m))
            {
                toks.push_back({TokKind::Op, rem.substr(0, 3), i});
                i += 3;
                matched = true;
                break;
            }
        }
        if (matched)
        {
            continue;
        }

        const char* const multi2[] = {"..", "<=", ">=", "!=", "~=", "==", "+-", "-+", "->", "<-", "=>", "||"};
        for (const char* m : multi2)
        {
            if (rem.starts_with(m))
            {
                toks.push_back({TokKind::Op, rem.substr(0, 2), i});
                i += 2;
                matched = true;
                break;
            }
        }
        if (matched)
        {
            continue;
        }

        toks.push_back({TokKind::Op, rem.substr(0, 1), i});
        ++i;
    }

    toks.push_back({TokKind::End, {}, input.size()});
    ok = true;
    return toks;
}

class FexParser
{
  public:
    FexParser(std::vector<Token> toks, Arena& arena) : toks_(std::move(toks)), arena_(arena)
    {
    }

    ParseResult parse()
    {
        if (peek().kind == TokKind::End)
        {
            fail(0, "empty input");
            return result();
        }
        Node* root = parse_expr({});
        if (ok_ && peek().kind != TokKind::End)
        {
            fail(peek().offset, "unexpected token '" + std::string(peek().text) + "'");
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
    std::vector<Token> toks_;
    size_t pos_ = 0;
    Arena& arena_;
    bool ok_ = true;
    size_t err_off_ = 0;
    std::string err_msg_;
    int pipe_depth_ = 0;

    const Token& peek(size_t ahead = 0) const
    {
        const size_t idx = pos_ + ahead;
        return idx < toks_.size() ? toks_[idx] : toks_.back();
    }

    const Token& advance()
    {
        const Token& t = peek();
        if (pos_ + 1 < toks_.size())
        {
            ++pos_;
        }
        return t;
    }

    bool match_op(std::string_view op)
    {
        if (peek().kind == TokKind::Op && peek().text == op)
        {
            advance();
            return true;
        }
        return false;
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

    static bool is_stop_token(const Token& t, const std::vector<std::string_view>& stops, int pipe_depth)
    {
        if (t.kind == TokKind::End)
        {
            return true;
        }
        if (t.kind == TokKind::Op)
        {
            if (t.text == ")" || t.text == "]" || t.text == "}")
            {
                return true;
            }
            if (t.text == "|" && pipe_depth > 0)
            {
                return true;
            }
            for (auto s : stops)
            {
                if (t.text == s)
                {
                    return true;
                }
            }
        }
        return false;
    }

    static bool is_relation_token(const Token& t)
    {
        if (t.kind == TokKind::Op)
        {
            const auto s = t.text;
            return s == "=" || s == "<" || s == ">" || s == "<=" || s == ">=" || s == "!=" || s == "~=" || s == "==" ||
                   s == "->" || s == "<-" || s == "=>" || s == "<=>" || s == "<->" || s == "|->" || s == "," ||
                   s == ":";
        }
        if (t.kind == TokKind::Ident)
        {
            if (const auto* sym = lookup_symbol(t.text))
            {
                return sym->atom_class == AtomClass::Rel;
            }
        }
        return false;
    }

    static bool is_additive_token(const Token& t)
    {
        if (t.kind == TokKind::Op)
        {
            return t.text == "+" || t.text == "-" || t.text == "+-" || t.text == "-+";
        }
        if (t.kind == TokKind::Ident)
        {
            return t.text == "pm" || t.text == "mp";
        }
        return false;
    }

    static bool is_explicit_mul_token(const Token& t)
    {
        if (t.kind == TokKind::Op)
        {
            return t.text == "*";
        }
        if (t.kind == TokKind::Ident)
        {
            return t.text == "cdot" || t.text == "times" || t.text == "div" || t.text == "circ";
        }
        return false;
    }

    Node* strip_outer_parens(Node* n) const
    {
        if (n && n->kind == NodeKind::Delimited && n->delimited.left_cp == '(' && n->delimited.right_cp == ')')
        {
            return n->delimited.body;
        }
        return n;
    }

    Node* parse_rel_or_add_sym(const Token& t)
    {
        const auto s = t.text;
        if (t.kind == TokKind::Ident)
        {
            if (const auto* sym = lookup_symbol(s))
            {
                return make_symbol(arena_, sym->codepoint, sym->atom_class, sym->variant, sym->is_large_op);
            }
        }
        if (s == "+")
        {
            return make_symbol(arena_, '+', AtomClass::Bin, MathVariant::Normal);
        }
        if (s == "-")
        {
            return make_symbol(arena_, 0x2212u, AtomClass::Bin, MathVariant::Normal);
        }
        if (s == "+-")
        {
            return make_symbol(arena_, 0x00B1u, AtomClass::Bin, MathVariant::Normal);
        }
        if (s == "-+")
        {
            return make_symbol(arena_, 0x2213u, AtomClass::Bin, MathVariant::Normal);
        }
        if (s == "*")
        {
            return make_symbol(arena_, 0x22C5u, AtomClass::Bin, MathVariant::Normal);
        }
        if (s == "=")
        {
            return make_symbol(arena_, '=', AtomClass::Rel, MathVariant::Normal);
        }
        if (s == "==")
        {
            return make_symbol(arena_, 0x2261u, AtomClass::Rel, MathVariant::Normal);
        }
        if (s == "<")
        {
            return make_symbol(arena_, '<', AtomClass::Rel, MathVariant::Normal);
        }
        if (s == ">")
        {
            return make_symbol(arena_, '>', AtomClass::Rel, MathVariant::Normal);
        }
        if (s == "<=")
        {
            return make_symbol(arena_, 0x2264u, AtomClass::Rel, MathVariant::Normal);
        }
        if (s == ">=")
        {
            return make_symbol(arena_, 0x2265u, AtomClass::Rel, MathVariant::Normal);
        }
        if (s == "!=")
        {
            return make_symbol(arena_, 0x2260u, AtomClass::Rel, MathVariant::Normal);
        }
        if (s == "~=")
        {
            return make_symbol(arena_, 0x2248u, AtomClass::Rel, MathVariant::Normal);
        }
        if (s == "->")
        {
            return make_symbol(arena_, 0x2192u, AtomClass::Rel, MathVariant::Normal);
        }
        if (s == "<-")
        {
            return make_symbol(arena_, 0x2190u, AtomClass::Rel, MathVariant::Normal);
        }
        if (s == "=>")
        {
            return make_symbol(arena_, 0x21D2u, AtomClass::Rel, MathVariant::Normal);
        }
        if (s == "<=>")
        {
            return make_symbol(arena_, 0x21D4u, AtomClass::Rel, MathVariant::Normal);
        }
        if (s == "<->")
        {
            return make_symbol(arena_, 0x2194u, AtomClass::Rel, MathVariant::Normal);
        }
        if (s == "|->")
        {
            return make_symbol(arena_, 0x21A6u, AtomClass::Rel, MathVariant::Normal);
        }
        if (s == ",")
        {
            return make_symbol(arena_, ',', AtomClass::Punct, MathVariant::Normal);
        }
        if (s == ":")
        {
            return make_symbol(arena_, ':', AtomClass::Rel, MathVariant::Normal);
        }
        return make_symbol(arena_, static_cast<uint32_t>(s[0]), AtomClass::Ord, MathVariant::Normal);
    }

    // Parses a flat sequence of atoms, operators, fractions, scripts until a closing/stop token.
    // Fraction '/' binds tighter than juxtaposition and additive/relation operators,
    // while unary prefix '+'/'-' inside scripts works cleanly via parse_script_arg().
    Node* parse_expr(const std::vector<std::string_view>& stops)
    {
        std::vector<Node*> items;
        while (ok_ && !is_stop_token(peek(), stops, pipe_depth_))
        {
            const Token& t = peek();
            if (is_relation_token(t) || is_additive_token(t) || is_explicit_mul_token(t))
            {
                advance();
                items.push_back(parse_rel_or_add_sym(t));
                continue;
            }
            if (t.kind == TokKind::Op && t.text == "/")
            {
                if (items.empty())
                {
                    fail(t.offset, "missing numerator before '/'");
                    return nullptr;
                }
                advance();
                if (is_stop_token(peek(), stops, pipe_depth_))
                {
                    fail(t.offset, "missing denominator after '/'");
                    return nullptr;
                }
                Node* num = strip_outer_parens(items.back());
                items.pop_back();
                Node* den = parse_frac_operand();
                if (!ok_)
                {
                    return nullptr;
                }
                den = strip_outer_parens(den);
                items.push_back(make_frac(arena_, num, den, true));
                continue;
            }
            if (t.kind == TokKind::Op && t.text == ";")
            {
                advance();
                items.push_back(make_symbol(arena_, ';', AtomClass::Punct, MathVariant::Normal));
                continue;
            }

            // Otherwise parse a term (primary + postfix scripts/primes/factorial).
            // Wait: if an identifier expands into multiple letters (like `4ac` -> `a`, `c`),
            // only attach scripts/fraction to the LAST letter so `b^2 - 4ac` matches LaTeX!
            parse_term_into(items, stops);
        }
        return simplify_row(arena_, items.data(), static_cast<uint32_t>(items.size()));
    }

    // Parses one operand of '/' (e.g. `k^2`, `(2a)`, `x`, `6`).
    Node* parse_frac_operand()
    {
        if (!ok_)
        {
            return nullptr;
        }
        const Token& t = peek();
        if (t.kind == TokKind::Op && (t.text == "+" || t.text == "-"))
        {
            advance();
            Node* op = parse_rel_or_add_sym(t);
            Node* rest = parse_frac_operand();
            Node* pair[2] = {op, rest};
            return make_row(arena_, pair, 2);
        }
        std::vector<Node*> tmp;
        parse_term_into(tmp, {});
        if (!ok_ || tmp.empty())
        {
            fail(t.offset, "expected denominator expression after '/'");
            return nullptr;
        }
        return simplify_row(arena_, tmp.data(), static_cast<uint32_t>(tmp.size()));
    }

    // Parses one script argument (`_arg` or `^arg`), allowing unary +/- and stripping outer parens.
    Node* parse_script_arg()
    {
        if (!ok_)
        {
            return nullptr;
        }
        const Token& t = peek();
        if (t.kind == TokKind::End || (t.kind == TokKind::Op && (t.text == ")" || t.text == "]" || t.text == "}")))
        {
            fail(t.offset, "missing script argument");
            return nullptr;
        }
        if (t.kind == TokKind::Op && (t.text == "+" || t.text == "-"))
        {
            advance();
            Node* op = parse_rel_or_add_sym(t);
            Node* rest = parse_script_arg();
            if (!ok_)
            {
                return nullptr;
            }
            Node* pair[2] = {op, rest};
            return make_row(arena_, pair, 2);
        }
        std::vector<Node*> tmp;
        parse_primary_into(tmp, /*allow_script_call=*/false);
        if (!ok_ || tmp.empty())
        {
            fail(t.offset, "expected script argument");
            return nullptr;
        }
        // Only strip outer parens when the whole script argument is one parenthesized group
        if (tmp.size() == 1)
        {
            return strip_outer_parens(tmp[0]);
        }
        return simplify_row(arena_, tmp.data(), static_cast<uint32_t>(tmp.size()));
    }

    void parse_term_into(std::vector<Node*>& out, const std::vector<std::string_view>& /*stops*/)
    {
        std::vector<Node*> atoms;
        parse_primary_into(atoms, /*allow_script_call=*/true);
        if (!ok_ || atoms.empty())
        {
            return;
        }

        // Attach postfix scripts (`_`, `^`), primes (`'`), and factorials (`!`) to the last atom.
        Node* last = atoms.back();
        atoms.pop_back();

        Node* sub = nullptr;
        Node* sup = nullptr;
        bool has_scripts = false;
        std::vector<Node*> primes;

        while (ok_ && peek().kind == TokKind::Op)
        {
            const auto op = peek().text;
            if (op == "_")
            {
                advance();
                Node* s = parse_script_arg();
                if (!ok_)
                {
                    return;
                }
                sub = s;
                has_scripts = true;
            }
            else if (op == "^")
            {
                advance();
                Node* s = parse_script_arg();
                if (!ok_)
                {
                    return;
                }
                sup = s;
                has_scripts = true;
            }
            else if (op == "'")
            {
                advance();
                primes.push_back(make_symbol(arena_, 0x2032u, AtomClass::Ord, MathVariant::Normal));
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
            last = make_scripts(arena_, last, sub, sup, LimitsMode::Auto);
        }

        for (auto* a : atoms)
        {
            out.push_back(a);
        }

        std::vector<Node*> bangs;
        while (ok_ && match_op("!"))
        {
            bangs.push_back(make_symbol(arena_, '!', AtomClass::Close, MathVariant::Normal));
        }
        if (!bangs.empty() && peek().kind == TokKind::Op && peek().text == "/")
        {
            std::vector<Node*> combined;
            combined.push_back(last);
            for (auto* b : bangs)
            {
                combined.push_back(b);
            }
            out.push_back(make_row(arena_, combined.data(), static_cast<uint32_t>(combined.size())));
        }
        else
        {
            out.push_back(last);
            for (auto* b : bangs)
            {
                out.push_back(b);
            }
        }
    }

    // Parses one primary element (which may expand to multiple nodes, e.g. `42` or `ac` or `sin(x)`).
    void parse_primary_into(std::vector<Node*>& out, bool allow_script_call)
    {
        if (!ok_)
        {
            return;
        }
        const Token t = advance();

        if (t.kind == TokKind::Number)
        {
            for (char c : t.text)
            {
                out.push_back(make_symbol(arena_, static_cast<uint32_t>(c), AtomClass::Ord, MathVariant::Normal));
            }
            return;
        }

        if (t.kind == TokKind::String)
        {
            std::string_view inner = t.text.substr(1, t.text.size() - 2);
            std::string unescaped;
            unescaped.reserve(inner.size());
            for (size_t i = 0; i < inner.size(); ++i)
            {
                if (inner[i] == '\\' && i + 1 < inner.size())
                {
                    unescaped.push_back(inner[++i]);
                }
                else
                {
                    unescaped.push_back(inner[i]);
                }
            }
            out.push_back(make_text(arena_, unescaped, MathVariant::Normal, false, AtomClass::Ord));
            return;
        }

        if (t.kind == TokKind::Op)
        {
            if (t.text == "(")
            {
                Node* body = parse_expr({")"});
                if (!match_op(")"))
                {
                    fail(peek().offset, "expected closing ')'");
                    return;
                }
                out.push_back(make_delimited(arena_, '(', ')', body));
                return;
            }
            if (t.text == "[")
            {
                Node* body = parse_expr({"]"});
                if (!match_op("]"))
                {
                    fail(peek().offset, "expected closing ']'");
                    return;
                }
                out.push_back(make_delimited(arena_, '[', ']', body));
                return;
            }
            if (t.text == "{")
            {
                Node* body = parse_expr({"}"});
                if (!match_op("}"))
                {
                    fail(peek().offset, "expected closing '}'");
                    return;
                }
                out.push_back(make_delimited(arena_, '{', '}', body));
                return;
            }
            if (t.text == "|")
            {
                ++pipe_depth_;
                Node* body = parse_expr({"|"});
                --pipe_depth_;
                if (!match_op("|"))
                {
                    fail(peek().offset, "expected closing '|'");
                    return;
                }
                out.push_back(make_delimited(arena_, '|', '|', body));
                return;
            }
            if (t.text == "||")
            {
                Node* body = parse_expr({"||"});
                if (!match_op("||"))
                {
                    fail(peek().offset, "expected closing '||'");
                    return;
                }
                out.push_back(make_delimited(arena_, 0x2016u, 0x2016u, body));
                return;
            }
            if (t.text == "...")
            {
                out.push_back(make_symbol(arena_, 0x2026u, AtomClass::Inner, MathVariant::Normal));
                return;
            }
            if (t.text == "..")
            {
                out.push_back(make_symbol(arena_, 0x22EFu, AtomClass::Inner, MathVariant::Normal));
                return;
            }
            if (static_cast<unsigned char>(t.text[0]) >= 0x80u)
            {
                size_t p = 0;
                uint32_t cp = decode_utf8(t.text, p);
                out.push_back(make_symbol(arena_, cp, AtomClass::Ord, MathVariant::Normal));
                return;
            }
            fail(t.offset, "unexpected operator '" + std::string(t.text) + "'");
            return;
        }

        // Identifier / keyword / function call
        const std::string_view name = t.text;
        const bool next_is_lparen = peek().kind == TokKind::Op && peek().text == "(";

        if (next_is_lparen)
        {
            if (name == "sqrt")
            {
                auto args = parse_call_args(1, 1, t.offset);
                if (!ok_)
                {
                    return;
                }
                out.push_back(make_sqrt(arena_, args[0], nullptr));
                return;
            }
            if (name == "root")
            {
                auto args = parse_call_args(2, 2, t.offset);
                if (!ok_)
                {
                    return;
                }
                out.push_back(make_sqrt(arena_, args[1], args[0]));
                return;
            }
            if (name == "frac")
            {
                auto args = parse_call_args(2, 2, t.offset);
                if (!ok_)
                {
                    return;
                }
                out.push_back(make_frac(arena_, args[0], args[1], true));
                return;
            }
            if (name == "binom" || name == "choose")
            {
                auto args = parse_call_args(2, 2, t.offset);
                if (!ok_)
                {
                    return;
                }
                out.push_back(make_frac(arena_, args[0], args[1], false));
                return;
            }
            if (name == "grp")
            {
                auto args = parse_call_args(1, 1, t.offset);
                if (!ok_)
                {
                    return;
                }
                out.push_back(args[0]);
                return;
            }
            if (name == "abs")
            {
                auto args = parse_call_args(1, 1, t.offset);
                if (!ok_)
                {
                    return;
                }
                out.push_back(make_delimited(arena_, '|', '|', args[0]));
                return;
            }
            if (name == "norm")
            {
                auto args = parse_call_args(1, 1, t.offset);
                if (!ok_)
                {
                    return;
                }
                out.push_back(make_delimited(arena_, 0x2016u, 0x2016u, args[0]));
                return;
            }
            if (name == "floor")
            {
                auto args = parse_call_args(1, 1, t.offset);
                if (!ok_)
                {
                    return;
                }
                out.push_back(make_delimited(arena_, 0x230Au, 0x230Bu, args[0]));
                return;
            }
            if (name == "ceil")
            {
                auto args = parse_call_args(1, 1, t.offset);
                if (!ok_)
                {
                    return;
                }
                out.push_back(make_delimited(arena_, 0x2308u, 0x2309u, args[0]));
                return;
            }
            if (name == "angle")
            {
                auto args = parse_call_args(1, 1, t.offset);
                if (!ok_)
                {
                    return;
                }
                out.push_back(make_delimited(arena_, 0x27E8u, 0x27E9u, args[0]));
                return;
            }

            // Accents
            uint32_t acc_cp = 0;
            bool acc_wide = false;
            if (lookup_accent(name, acc_cp, acc_wide))
            {
                auto args = parse_call_args(1, 1, t.offset);
                if (!ok_)
                {
                    return;
                }
                out.push_back(make_accent(arena_, acc_cp, args[0], acc_wide));
                return;
            }

            // Over/under constructs
            if (name == "overline" || name == "over")
            {
                auto args = parse_call_args(1, 1, t.offset);
                if (!ok_)
                {
                    return;
                }
                out.push_back(make_over_under(arena_, OverUnderKind::Overline, args[0], nullptr));
                return;
            }
            if (name == "underline" || name == "under")
            {
                auto args = parse_call_args(1, 1, t.offset);
                if (!ok_)
                {
                    return;
                }
                out.push_back(make_over_under(arena_, OverUnderKind::Underline, args[0], nullptr));
                return;
            }
            if (name == "overbrace")
            {
                auto args = parse_call_args(1, 2, t.offset);
                if (!ok_)
                {
                    return;
                }
                out.push_back(
                    make_over_under(arena_, OverUnderKind::Overbrace, args[0], args.size() > 1 ? args[1] : nullptr));
                return;
            }
            if (name == "underbrace")
            {
                auto args = parse_call_args(1, 2, t.offset);
                if (!ok_)
                {
                    return;
                }
                out.push_back(
                    make_over_under(arena_, OverUnderKind::Underbrace, args[0], args.size() > 1 ? args[1] : nullptr));
                return;
            }
            if (name == "overset")
            {
                auto args = parse_call_args(2, 2, t.offset);
                if (!ok_)
                {
                    return;
                }
                out.push_back(make_over_under(arena_, OverUnderKind::Overset, args[1], args[0]));
                return;
            }
            if (name == "underset")
            {
                auto args = parse_call_args(2, 2, t.offset);
                if (!ok_)
                {
                    return;
                }
                out.push_back(make_over_under(arena_, OverUnderKind::Underset, args[1], args[0]));
                return;
            }

            // Text & style variants
            if (name == "txt" || name == "text")
            {
                auto args = parse_call_args(1, 1, t.offset);
                if (!ok_)
                {
                    return;
                }
                out.push_back(apply_variant(args[0], MathVariant::Normal));
                return;
            }
            MathVariant var = MathVariant::Auto;
            if (lookup_variant(name, var))
            {
                auto args = parse_call_args(1, 1, t.offset);
                if (!ok_)
                {
                    return;
                }
                out.push_back(apply_variant(args[0], var));
                return;
            }

            // Matrices / cases / aligned
            MatrixSpec mspec{};
            if (lookup_matrix_spec(name, mspec) && name != "matrix" && name != "pmatrix" && name != "bmatrix" &&
                name != "Bmatrix" && name != "vmatrix" && name != "Vmatrix" && name != "align" && name != "align*")
            {
                Node* m = parse_matrix_call(mspec, t.offset);
                if (ok_)
                {
                    out.push_back(m);
                }
                return;
            }
        }

        // Known spacing keywords
        if (name == "quad")
        {
            out.push_back(make_space(arena_, 18.0f));
            return;
        }
        if (name == "qquad")
        {
            out.push_back(make_space(arena_, 36.0f));
            return;
        }

        // Named operators (sin, cos, lim, ...)
        bool has_limits = false;
        if (lookup_operator(name, has_limits))
        {
            Node* op_node = make_text(arena_, name, MathVariant::Normal, true, AtomClass::Op);
            if (allow_script_call && !has_limits && peek().kind == TokKind::Op && peek().text == "(")
            {
                // Bundle `sin(x)` so `sin(x)/x` produces `Frac(Row(sin, (x)), x)`.
                advance(); // '('
                Node* body = parse_expr({")"});
                if (!match_op(")"))
                {
                    fail(peek().offset, "expected closing ')'");
                    return;
                }
                Node* pair[2] = {op_node, make_delimited(arena_, '(', ')', body)};
                out.push_back(make_row(arena_, pair, 2));
                return;
            }
            out.push_back(op_node);
            return;
        }

        // Named symbols (Greek, big ops, misc)
        if (const auto* sym = lookup_symbol(name))
        {
            out.push_back(make_symbol(arena_, sym->codepoint, sym->atom_class, sym->variant, sym->is_large_op));
            return;
        }

        // Unknown alphabetic run: split into individual italic letter symbols so `4ac` and `dx`
        // produce identical ASTs to LaTeX!
        for (char c : name)
        {
            out.push_back(make_symbol(arena_, static_cast<uint32_t>(c), AtomClass::Ord, MathVariant::Auto));
        }
    }

    std::vector<Node*> parse_call_args(size_t min_args, size_t max_args, size_t call_off)
    {
        std::vector<Node*> args;
        if (!match_op("("))
        {
            fail(peek().offset, "expected '('");
            return args;
        }
        if (!(peek().kind == TokKind::Op && peek().text == ")"))
        {
            while (ok_)
            {
                Node* a = parse_expr({",", ")"});
                args.push_back(a);
                if (match_op(","))
                {
                    continue;
                }
                break;
            }
        }
        if (!match_op(")"))
        {
            fail(peek().offset, "expected closing ')' in call");
            return args;
        }
        if (args.size() < min_args || args.size() > max_args)
        {
            fail(call_off, "wrong number of arguments");
        }
        return args;
    }

    Node* parse_matrix_call(const MatrixSpec& spec, size_t call_off)
    {
        if (!match_op("("))
        {
            fail(call_off, "expected '(' for matrix");
            return nullptr;
        }
        std::vector<std::vector<Node*>> rows;
        rows.emplace_back();
        while (ok_ && !(peek().kind == TokKind::Op && peek().text == ")"))
        {
            Node* cell = parse_expr({",", "&", ";", ")"});
            rows.back().push_back(cell ? cell : make_row(arena_, nullptr, 0));
            if (match_op(",") || match_op("&"))
            {
                continue;
            }
            if (match_op(";"))
            {
                rows.emplace_back();
                continue;
            }
            break;
        }
        if (!match_op(")"))
        {
            fail(peek().offset, "expected closing ')' for matrix");
            return nullptr;
        }
        return build_matrix_from_rows(arena_, rows, spec);
    }
};

} // namespace

ParseResult parse_fex(std::string_view input, Arena& arena)
{
    bool tok_ok = false;
    size_t err_off = 0;
    std::string err_msg;
    auto toks = tokenize(input, tok_ok, err_off, err_msg);
    if (!tok_ok)
    {
        ParseResult r;
        r.ok = false;
        r.error_offset = err_off;
        r.error_message = std::move(err_msg);
        return r;
    }
    FexParser parser(std::move(toks), arena);
    return parser.parse();
}

} // namespace fex
