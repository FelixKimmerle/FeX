#include "parse.hpp"

#include "math_unicode.hpp"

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

struct FexOp
{
    std::string_view text;
    uint32_t cp;
    AtomClass cls;
};

struct DelimCall
{
    std::string_view name;
    uint32_t left_cp;
    uint32_t right_cp;
};

struct OverUnderCall
{
    std::string_view name;
    OverUnderKind kind;
    size_t min_args;
    size_t max_args;
    bool swap_args;
};

// Longest-match order: 3-char operators precede 2-char operators.
// clang-format off
constexpr std::string_view kMultiOps[] = {
    "<=>", "<->", "|->", "...",
    "..",  "<=",  ">=",  "!=",  "~=",  "==",  "+-",  "-+",  "->",  "<-",  "=>",  "||",
};

constexpr FexOp kFexOps[] = {
    {"+",   '+',     AtomClass::Bin},   {"-",   0x2212u, AtomClass::Bin},
    {"+-",  0x00B1u, AtomClass::Bin},   {"-+",  0x2213u, AtomClass::Bin},
    {"*",   0x22C5u, AtomClass::Bin},   {"=",   '=',     AtomClass::Rel},
    {"==",  0x2261u, AtomClass::Rel},   {"<",   '<',     AtomClass::Rel},
    {">",   '>',     AtomClass::Rel},   {"<=",  0x2264u, AtomClass::Rel},
    {">=",  0x2265u, AtomClass::Rel},   {"!=",  0x2260u, AtomClass::Rel},
    {"~=",  0x2248u, AtomClass::Rel},   {"->",  0x2192u, AtomClass::Rel},
    {"<-",  0x2190u, AtomClass::Rel},   {"=>",  0x21D2u, AtomClass::Rel},
    {"<=>", 0x21D4u, AtomClass::Rel},   {"<->", 0x2194u, AtomClass::Rel},
    {"|->", 0x21A6u, AtomClass::Rel},   {":",   ':',     AtomClass::Rel},
    {",",   ',',     AtomClass::Punct}, {";",   ';',     AtomClass::Punct},
};

constexpr DelimCall kDelimCalls[] = {
    {"abs",   '|',     '|'},
    {"norm",  0x2016u, 0x2016u},
    {"floor", 0x230Au, 0x230Bu},
    {"ceil",  0x2308u, 0x2309u},
    {"angle", 0x27E8u, 0x27E9u},
};

constexpr OverUnderCall kOverUnderCalls[] = {
    {"overline",   OverUnderKind::Overline,   1, 1, false},
    {"over",       OverUnderKind::Overline,   1, 1, false},
    {"underline",  OverUnderKind::Underline,  1, 1, false},
    {"under",      OverUnderKind::Underline,  1, 1, false},
    {"overbrace",  OverUnderKind::Overbrace,  1, 2, false},
    {"underbrace", OverUnderKind::Underbrace, 1, 2, false},
    {"overset",    OverUnderKind::Overset,    2, 2, true},
    {"underset",   OverUnderKind::Underset,   2, 2, true},
};
// clang-format on

const FexOp* lookup_fex_op(std::string_view text)
{
    for (const auto& op : kFexOps)
    {
        if (op.text == text)
        {
            return &op;
        }
    }
    return nullptr;
}

bool is_alpha(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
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
        if (is_alpha(c))
        {
            const size_t start = i;
            while (i < input.size() && is_alpha(input[i]))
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
                i += (input[i] == '\\' && i + 1 < input.size()) ? 2 : 1;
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

        const std::string_view rem = input.substr(i);
        bool matched = false;
        for (std::string_view m : kMultiOps)
        {
            if (rem.starts_with(m))
            {
                toks.push_back({TokKind::Op, rem.substr(0, m.size()), i});
                i += m.size();
                matched = true;
                break;
            }
        }
        if (!matched)
        {
            toks.push_back({TokKind::Op, rem.substr(0, 1), i});
            ++i;
        }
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
        return {root, true, 0, {}};
    }

  private:
    std::vector<Token> toks_;
    size_t pos_ = 0;
    Arena& arena_;
    bool ok_ = true;
    size_t err_off_ = 0;
    std::string err_msg_;
    int pipe_depth_ = 0;
    int nesting_ = 0;
    int chained_fracs_ = 0;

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
        return {nullptr, ok_, err_off_, err_msg_};
    }

    bool nesting_ok(size_t off)
    {
        if (nesting_ > kMaxNesting || chained_fracs_ > kMaxNesting)
        {
            fail(off, "expression is nested too deeply");
        }
        return ok_;
    }

    static bool is_stop_token(const Token& t, const std::vector<std::string_view>& stops, int pipe_depth)
    {
        if (t.kind == TokKind::End)
        {
            return true;
        }
        if (t.kind != TokKind::Op)
        {
            return false;
        }
        if (t.text == ")" || t.text == "]" || t.text == "}" || (t.text == "|" && pipe_depth > 0))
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
        return false;
    }

    static Node* strip_outer_parens(Node* n)
    {
        if (n && n->kind == NodeKind::Delimited && n->delimited.left_cp == '(' && n->delimited.right_cp == ')')
        {
            return n->delimited.body;
        }
        return n;
    }

    Node* try_make_infix_sym(const Token& t)
    {
        if (t.kind == TokKind::Op)
        {
            if (const auto* op = lookup_fex_op(t.text))
            {
                return make_symbol(arena_, op->cp, op->cls, MathVariant::Normal);
            }
            return nullptr;
        }
        if (t.kind == TokKind::Ident)
        {
            const auto s = t.text;
            const bool is_infix_ident =
                s == "pm" || s == "mp" || s == "cdot" || s == "times" || s == "div" || s == "circ";
            if (const auto* sym = lookup_symbol(s); sym && (is_infix_ident || sym->atom_class == AtomClass::Rel))
            {
                return make_symbol(arena_, sym->codepoint, sym->atom_class, sym->variant, sym->is_large_op);
            }
        }
        return nullptr;
    }

    Node* parse_expr(const std::vector<std::string_view>& stops)
    {
        std::vector<Node*> items;
        while (ok_ && !is_stop_token(peek(), stops, pipe_depth_))
        {
            const Token& t = peek();
            if (Node* sym = try_make_infix_sym(t))
            {
                advance();
                items.push_back(sym);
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
                // a/b/c/... nests one level per '/' without any parser recursion.
                chained_fracs_ += items.back()->kind == NodeKind::Frac ? 1 : 0;
                if (!nesting_ok(t.offset))
                {
                    return nullptr;
                }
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
                items.push_back(make_frac(arena_, num, strip_outer_parens(den), true));
                continue;
            }
            parse_term_into(items);
        }
        return simplify_row(arena_, items.data(), static_cast<uint32_t>(items.size()));
    }

    Node* parse_unary_prefix(const Token& t, bool is_script)
    {
        const NestingGuard guard(nesting_);
        if (!nesting_ok(t.offset))
        {
            return nullptr;
        }
        advance();
        Node* op = make_symbol(arena_, t.text == "-" ? 0x2212u : '+', AtomClass::Bin, MathVariant::Normal);
        Node* rest = is_script ? parse_script_arg() : parse_frac_operand();
        if (!ok_)
        {
            return nullptr;
        }
        Node* pair[2] = {op, rest};
        return make_row(arena_, pair, 2);
    }

    Node* parse_frac_operand()
    {
        if (!ok_)
        {
            return nullptr;
        }
        const Token& t = peek();
        if (t.kind == TokKind::Op && (t.text == "+" || t.text == "-"))
        {
            return parse_unary_prefix(t, /*is_script=*/false);
        }
        std::vector<Node*> tmp;
        parse_term_into(tmp);
        if (!ok_ || tmp.empty())
        {
            fail(t.offset, "expected denominator expression after '/'");
            return nullptr;
        }
        return simplify_row(arena_, tmp.data(), static_cast<uint32_t>(tmp.size()));
    }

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
            return parse_unary_prefix(t, /*is_script=*/true);
        }
        std::vector<Node*> tmp;
        parse_primary_into(tmp, /*allow_script_call=*/false);
        if (!ok_ || tmp.empty())
        {
            fail(t.offset, "expected script argument");
            return nullptr;
        }
        return tmp.size() == 1 ? strip_outer_parens(tmp[0])
                               : simplify_row(arena_, tmp.data(), static_cast<uint32_t>(tmp.size()));
    }

    void parse_term_into(std::vector<Node*>& out)
    {
        std::vector<Node*> atoms;
        parse_primary_into(atoms, /*allow_script_call=*/true);
        if (!ok_ || atoms.empty())
        {
            return;
        }

        // Attach postfix scripts (`_`, `^`), primes (`'`), and factorials (`!`) to the last atom
        // so `4ac` splits into italic letters matching LaTeX.
        Node* last = atoms.back();
        atoms.pop_back();

        Node* sub = nullptr;
        Node* sup = nullptr;
        bool has_scripts = false;
        std::vector<Node*> primes;

        while (ok_ && peek().kind == TokKind::Op)
        {
            const auto op = peek().text;
            if (op == "_" || op == "^")
            {
                advance();
                Node* s = parse_script_arg();
                if (!ok_)
                {
                    return;
                }
                (op == "_" ? sub : sup) = s;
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

        out.insert(out.end(), atoms.begin(), atoms.end());

        std::vector<Node*> bangs;
        while (ok_ && match_op("!"))
        {
            bangs.push_back(make_symbol(arena_, '!', AtomClass::Close, MathVariant::Normal));
        }
        if (!bangs.empty() && peek().kind == TokKind::Op && peek().text == "/")
        {
            std::vector<Node*> combined;
            combined.reserve(1 + bangs.size());
            combined.push_back(last);
            combined.insert(combined.end(), bangs.begin(), bangs.end());
            out.push_back(make_row(arena_, combined.data(), static_cast<uint32_t>(combined.size())));
        }
        else
        {
            out.push_back(last);
            out.insert(out.end(), bangs.begin(), bangs.end());
        }
    }

    Node* parse_bracketed(std::string_view close, uint32_t lcp, uint32_t rcp, bool is_pipe = false)
    {
        if (is_pipe)
        {
            ++pipe_depth_;
        }
        Node* body = parse_expr({close});
        if (is_pipe)
        {
            --pipe_depth_;
        }
        if (!match_op(close))
        {
            fail(peek().offset, "expected closing '" + std::string(close) + "'");
            return nullptr;
        }
        return make_delimited(arena_, lcp, rcp, body);
    }

    void parse_call_into(std::string_view name, size_t call_off, std::vector<Node*>& out)
    {
        std::vector<Node*> args;
        if (name == "sqrt")
        {
            if (parse_call_args(1, 1, call_off, args))
            {
                out.push_back(make_sqrt(arena_, args[0], nullptr));
            }
            return;
        }
        if (name == "root")
        {
            if (parse_call_args(2, 2, call_off, args))
            {
                out.push_back(make_sqrt(arena_, args[1], args[0]));
            }
            return;
        }
        if (name == "frac" || name == "binom" || name == "choose")
        {
            if (parse_call_args(2, 2, call_off, args))
            {
                out.push_back(make_frac(arena_, args[0], args[1], name == "frac"));
            }
            return;
        }
        if (name == "grp")
        {
            if (parse_call_args(1, 1, call_off, args))
            {
                out.push_back(args[0]);
            }
            return;
        }
        for (const auto& dc : kDelimCalls)
        {
            if (dc.name == name)
            {
                if (parse_call_args(1, 1, call_off, args))
                {
                    out.push_back(make_delimited(arena_, dc.left_cp, dc.right_cp, args[0]));
                }
                return;
            }
        }
        uint32_t acc_cp = 0;
        bool acc_wide = false;
        if (lookup_accent(name, acc_cp, acc_wide))
        {
            if (parse_call_args(1, 1, call_off, args))
            {
                out.push_back(make_accent(arena_, acc_cp, args[0], acc_wide));
            }
            return;
        }
        for (const auto& ou : kOverUnderCalls)
        {
            if (ou.name == name)
            {
                if (parse_call_args(ou.min_args, ou.max_args, call_off, args))
                {
                    Node* body = ou.swap_args ? args[1] : args[0];
                    Node* ann = ou.swap_args ? args[0] : (args.size() > 1 ? args[1] : nullptr);
                    out.push_back(make_over_under(arena_, ou.kind, body, ann));
                }
                return;
            }
        }
        MathVariant var = MathVariant::Auto;
        if (name == "txt" || name == "text")
        {
            var = MathVariant::Normal;
        }
        if (var == MathVariant::Normal || lookup_variant(name, var))
        {
            if (parse_call_args(1, 1, call_off, args))
            {
                out.push_back(apply_variant(args[0], var));
            }
            return;
        }
        MatrixSpec mspec{};
        if (lookup_matrix_spec(name, mspec, /*fex_only=*/true))
        {
            Node* m = parse_matrix_call(mspec, call_off);
            if (ok_)
            {
                out.push_back(m);
            }
            return;
        }
    }

    void parse_primary_into(std::vector<Node*>& out, bool allow_script_call)
    {
        const NestingGuard guard(nesting_);
        if (!ok_ || !nesting_ok(peek().offset))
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
            const std::string_view inner = t.text.substr(1, t.text.size() - 2);
            std::string unescaped;
            unescaped.reserve(inner.size());
            for (size_t i = 0; i < inner.size(); ++i)
            {
                unescaped.push_back((inner[i] == '\\' && i + 1 < inner.size()) ? inner[++i] : inner[i]);
            }
            out.push_back(make_text(arena_, unescaped, MathVariant::Normal, false, AtomClass::Ord));
            return;
        }
        if (t.kind == TokKind::Op)
        {
            Node* d = nullptr;
            if (t.text == "(")
            {
                d = parse_bracketed(")", '(', ')');
            }
            else if (t.text == "[")
            {
                d = parse_bracketed("]", '[', ']');
            }
            else if (t.text == "{")
            {
                d = parse_bracketed("}", '{', '}');
            }
            else if (t.text == "|")
            {
                d = parse_bracketed("|", '|', '|', /*is_pipe=*/true);
            }
            else if (t.text == "||")
            {
                d = parse_bracketed("||", 0x2016u, 0x2016u);
            }
            else if (t.text == "..." || t.text == "..")
            {
                d = make_symbol(arena_, t.text == "..." ? 0x2026u : 0x22EFu, AtomClass::Inner, MathVariant::Normal);
            }
            else if (static_cast<unsigned char>(t.text[0]) >= 0x80u)
            {
                size_t p = 0;
                d = make_symbol(arena_, decode_utf8(t.text, p), AtomClass::Ord, MathVariant::Normal);
            }
            else
            {
                fail(t.offset, "unexpected operator '" + std::string(t.text) + "'");
                return;
            }
            if (d)
            {
                out.push_back(d);
            }
            return;
        }

        const std::string_view name = t.text;
        if (peek().kind == TokKind::Op && peek().text == "(")
        {
            const size_t before = out.size();
            parse_call_into(name, t.offset, out);
            if (!ok_ || out.size() != before)
            {
                return;
            }
        }
        if (name == "quad" || name == "qquad")
        {
            out.push_back(make_space(arena_, name == "quad" ? 18.0f : 36.0f));
            return;
        }

        bool has_limits = false;
        if (lookup_operator(name, has_limits))
        {
            Node* op_node = make_text(arena_, name, MathVariant::Normal, true, AtomClass::Op);
            if (allow_script_call && !has_limits && match_op("("))
            {
                // Bundle `sin(x)` so `sin(x)/x` produces `Frac(Row(sin, (x)), x)`.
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
        if (const auto* sym = lookup_symbol(name))
        {
            out.push_back(make_symbol(arena_, sym->codepoint, sym->atom_class, sym->variant, sym->is_large_op));
            return;
        }
        for (char c : name)
        {
            out.push_back(make_symbol(arena_, static_cast<uint32_t>(c), AtomClass::Ord, MathVariant::Auto));
        }
    }

    bool parse_call_args(size_t min_args, size_t max_args, size_t call_off, std::vector<Node*>& args)
    {
        args.clear();
        if (!match_op("("))
        {
            fail(peek().offset, "expected '('");
            return false;
        }
        if (!(peek().kind == TokKind::Op && peek().text == ")"))
        {
            while (ok_)
            {
                args.push_back(parse_expr({",", ")"}));
                if (!match_op(","))
                {
                    break;
                }
            }
        }
        if (!match_op(")"))
        {
            fail(peek().offset, "expected closing ')' in call");
            return false;
        }
        if (args.size() < min_args || args.size() > max_args)
        {
            fail(call_off, "wrong number of arguments");
            return false;
        }
        return ok_;
    }

    Node* parse_matrix_call(const MatrixSpec& spec, size_t call_off)
    {
        if (!match_op("("))
        {
            fail(call_off, "expected '(' for matrix");
            return nullptr;
        }
        std::vector<std::vector<Node*>> rows(1);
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
        return {nullptr, false, err_off, std::move(err_msg)};
    }
    FexParser parser(std::move(toks), arena);
    return parser.parse();
}

} // namespace fex
