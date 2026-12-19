#include "ast.hpp"

#include <cmath>
#include <cstdio>

namespace fex
{
namespace
{

const char* atom_class_name(AtomClass c)
{
    switch (c)
    {
    case AtomClass::Ord:
        return "ord";
    case AtomClass::Op:
        return "op";
    case AtomClass::Bin:
        return "bin";
    case AtomClass::Rel:
        return "rel";
    case AtomClass::Open:
        return "open";
    case AtomClass::Close:
        return "close";
    case AtomClass::Punct:
        return "punct";
    case AtomClass::Inner:
        return "inner";
    }
    return "?";
}

const char* variant_name(MathVariant v)
{
    switch (v)
    {
    case MathVariant::Auto:
        return "auto";
    case MathVariant::Normal:
        return "normal";
    case MathVariant::Italic:
        return "italic";
    case MathVariant::Bold:
        return "bold";
    case MathVariant::BoldItalic:
        return "bolditalic";
    case MathVariant::Blackboard:
        return "bb";
    case MathVariant::Calligraphic:
        return "cal";
    case MathVariant::Fraktur:
        return "frak";
    case MathVariant::Monospace:
        return "mono";
    case MathVariant::Sans:
        return "sans";
    }
    return "?";
}

const char* limits_name(LimitsMode m)
{
    switch (m)
    {
    case LimitsMode::Auto:
        return "auto";
    case LimitsMode::Limits:
        return "limits";
    case LimitsMode::NoLimits:
        return "nolimits";
    }
    return "?";
}

const char* style_name(MathStyle s)
{
    switch (s)
    {
    case MathStyle::Display:
        return "display";
    case MathStyle::DisplayCramped:
        return "display'";
    case MathStyle::Text:
        return "text";
    case MathStyle::TextCramped:
        return "text'";
    case MathStyle::Script:
        return "script";
    case MathStyle::ScriptCramped:
        return "script'";
    case MathStyle::ScriptScript:
        return "scriptscript";
    case MathStyle::ScriptScriptCramped:
        return "scriptscript'";
    }
    return "?";
}

const char* over_under_name(OverUnderKind k)
{
    switch (k)
    {
    case OverUnderKind::Overline:
        return "overline";
    case OverUnderKind::Underline:
        return "underline";
    case OverUnderKind::Overbrace:
        return "overbrace";
    case OverUnderKind::Underbrace:
        return "underbrace";
    case OverUnderKind::Overset:
        return "overset";
    case OverUnderKind::Underset:
        return "underset";
    }
    return "?";
}

void append_cp(std::string& out, uint32_t cp)
{
    char buf[16];
    std::snprintf(buf, sizeof(buf), "U+%04X", cp);
    out += buf;
}

void dump_node(const Node* n, std::string& out)
{
    if (!n)
    {
        out += "nil";
        return;
    }

    switch (n->kind)
    {
    case NodeKind::Row:
        out += "(row";
        for (uint32_t i = 0; i < n->row.count; ++i)
        {
            out += ' ';
            dump_node(n->row.items[i], out);
        }
        out += ')';
        break;
    case NodeKind::Symbol:
        out += "(sym ";
        append_cp(out, n->symbol.codepoint);
        out += ' ';
        out += atom_class_name(n->atom_class);
        if (n->symbol.variant != MathVariant::Auto)
        {
            out += ' ';
            out += variant_name(n->symbol.variant);
        }
        if (n->symbol.is_large_op)
        {
            out += " large";
        }
        out += ')';
        break;
    case NodeKind::Text:
        out += n->text.is_operator ? "(op \"" : "(text \"";
        out.append(n->text.data, n->text.len);
        out += '"';
        if (n->text.variant != MathVariant::Normal && n->text.variant != MathVariant::Auto)
        {
            out += ' ';
            out += variant_name(n->text.variant);
        }
        out += ')';
        break;
    case NodeKind::Frac:
        out += n->frac.has_bar ? "(frac " : "(binom ";
        dump_node(n->frac.num, out);
        out += ' ';
        dump_node(n->frac.den, out);
        out += ')';
        break;
    case NodeKind::Sqrt:
        out += "(sqrt ";
        if (n->sqrt.degree)
        {
            out += "[";
            dump_node(n->sqrt.degree, out);
            out += "] ";
        }
        dump_node(n->sqrt.body, out);
        out += ')';
        break;
    case NodeKind::Scripts:
        out += "(scripts ";
        if (n->scripts.limits != LimitsMode::Auto)
        {
            out += limits_name(n->scripts.limits);
            out += ' ';
        }
        dump_node(n->scripts.base, out);
        out += " sub:";
        dump_node(n->scripts.sub, out);
        out += " sup:";
        dump_node(n->scripts.sup, out);
        out += ')';
        break;
    case NodeKind::Delimited:
        out += "(delim ";
        append_cp(out, n->delimited.left_cp);
        out += ' ';
        dump_node(n->delimited.body, out);
        out += ' ';
        append_cp(out, n->delimited.right_cp);
        out += ')';
        break;
    case NodeKind::Accent:
        out += n->accent.wide ? "(wideaccent " : "(accent ";
        append_cp(out, n->accent.accent_cp);
        out += ' ';
        dump_node(n->accent.body, out);
        out += ')';
        break;
    case NodeKind::OverUnder:
        out += '(';
        out += over_under_name(n->over_under.op_kind);
        out += ' ';
        dump_node(n->over_under.body, out);
        if (n->over_under.annotation)
        {
            out += ' ';
            dump_node(n->over_under.annotation, out);
        }
        out += ')';
        break;
    case NodeKind::Matrix: {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "(matrix %ux%u ", n->matrix.rows, n->matrix.cols);
        out += buf;
        append_cp(out, n->matrix.left_delim);
        out += ' ';
        append_cp(out, n->matrix.right_delim);
        if (n->matrix.is_cases)
        {
            out += " cases";
        }
        if (n->matrix.is_aligned)
        {
            out += " aligned";
        }
        for (uint32_t r = 0; r < n->matrix.rows; ++r)
        {
            out += " [";
            for (uint32_t c = 0; c < n->matrix.cols; ++c)
            {
                if (c > 0)
                {
                    out += ", ";
                }
                dump_node(n->matrix.cells[r * n->matrix.cols + c], out);
            }
            out += ']';
        }
        out += ')';
        break;
    }
    case NodeKind::Space: {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "(space %.2fmu)", static_cast<double>(n->space.mu));
        out += buf;
        break;
    }
    case NodeKind::StyleChange:
        out += "(style ";
        out += style_name(n->style_change.style);
        out += ' ';
        dump_node(n->style_change.body, out);
        out += ')';
        break;
    }
}

} // namespace

std::string dump_ast(const Node* node)
{
    std::string out;
    dump_node(node, out);
    return out;
}

bool ast_equal(const Node* a, const Node* b)
{
    if (a == b)
    {
        return true;
    }
    if (!a || !b)
    {
        return false;
    }
    if (a->kind != b->kind || a->atom_class != b->atom_class)
    {
        return false;
    }

    switch (a->kind)
    {
    case NodeKind::Row:
        if (a->row.count != b->row.count)
        {
            return false;
        }
        for (uint32_t i = 0; i < a->row.count; ++i)
        {
            if (!ast_equal(a->row.items[i], b->row.items[i]))
            {
                return false;
            }
        }
        return true;
    case NodeKind::Symbol:
        return a->symbol.codepoint == b->symbol.codepoint && a->symbol.variant == b->symbol.variant &&
               a->symbol.is_large_op == b->symbol.is_large_op;
    case NodeKind::Text:
        return a->text.is_operator == b->text.is_operator && a->text.variant == b->text.variant &&
               a->text_view() == b->text_view();
    case NodeKind::Frac:
        return a->frac.has_bar == b->frac.has_bar && ast_equal(a->frac.num, b->frac.num) &&
               ast_equal(a->frac.den, b->frac.den);
    case NodeKind::Sqrt:
        return ast_equal(a->sqrt.body, b->sqrt.body) && ast_equal(a->sqrt.degree, b->sqrt.degree);
    case NodeKind::Scripts:
        return a->scripts.limits == b->scripts.limits && ast_equal(a->scripts.base, b->scripts.base) &&
               ast_equal(a->scripts.sub, b->scripts.sub) && ast_equal(a->scripts.sup, b->scripts.sup);
    case NodeKind::Delimited:
        return a->delimited.left_cp == b->delimited.left_cp && a->delimited.right_cp == b->delimited.right_cp &&
               ast_equal(a->delimited.body, b->delimited.body);
    case NodeKind::Accent:
        return a->accent.accent_cp == b->accent.accent_cp && a->accent.wide == b->accent.wide &&
               ast_equal(a->accent.body, b->accent.body);
    case NodeKind::OverUnder:
        return a->over_under.op_kind == b->over_under.op_kind && ast_equal(a->over_under.body, b->over_under.body) &&
               ast_equal(a->over_under.annotation, b->over_under.annotation);
    case NodeKind::Matrix:
        if (a->matrix.rows != b->matrix.rows || a->matrix.cols != b->matrix.cols ||
            a->matrix.left_delim != b->matrix.left_delim || a->matrix.right_delim != b->matrix.right_delim ||
            a->matrix.is_cases != b->matrix.is_cases || a->matrix.is_aligned != b->matrix.is_aligned)
        {
            return false;
        }
        for (uint32_t i = 0; i < a->matrix.rows * a->matrix.cols; ++i)
        {
            if (!ast_equal(a->matrix.cells[i], b->matrix.cells[i]))
            {
                return false;
            }
        }
        return true;
    case NodeKind::Space:
        return std::fabs(a->space.mu - b->space.mu) < 1e-4f;
    case NodeKind::StyleChange:
        return a->style_change.style == b->style_change.style && ast_equal(a->style_change.body, b->style_change.body);
    }
    return false;
}

} // namespace fex
