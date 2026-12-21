// Math AST node definitions, styles, equality checking, and canonical S-expression dump.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace fex
{

enum class AtomClass : uint8_t
{
    Ord = 0,
    Op = 1,
    Bin = 2,
    Rel = 3,
    Open = 4,
    Close = 5,
    Punct = 6,
    Inner = 7,
};

enum class MathVariant : uint8_t
{
    Auto = 0,
    Normal,
    Italic,
    Bold,
    BoldItalic,
    Blackboard,
    Calligraphic,
    Fraktur,
    Monospace,
    Sans,
};

enum class LimitsMode : uint8_t
{
    Auto = 0,
    Limits,
    NoLimits,
};

enum class MathStyle : uint8_t
{
    Display = 0,
    DisplayCramped = 1,
    Text = 2,
    TextCramped = 3,
    Script = 4,
    ScriptCramped = 5,
    ScriptScript = 6,
    ScriptScriptCramped = 7,
};

enum class NodeKind : uint8_t
{
    Row,
    Symbol,
    Text,
    Frac,
    Sqrt,
    Scripts,
    Delimited,
    Accent,
    OverUnder,
    Matrix,
    Space,
    StyleChange,
};

enum class OverUnderKind : uint8_t
{
    Overline,
    Underline,
    Overbrace,
    Underbrace,
    Overset,
    Underset,
};

struct Node;

// The payload of each NodeKind.
struct RowData
{
    Node** items;
    uint32_t count;
};

struct SymbolData
{
    uint32_t codepoint;
    MathVariant variant;
    bool is_large_op;
};

struct TextData
{
    const char* data;
    uint32_t len;
    MathVariant variant;
    bool is_operator;
};

struct FracData
{
    Node* num;
    Node* den;
    bool has_bar;
};

struct SqrtData
{
    Node* body;
    Node* degree;
};

struct ScriptsData
{
    Node* base;
    Node* sub;
    Node* sup;
    LimitsMode limits;
};

struct DelimitedData
{
    uint32_t left_cp;
    uint32_t right_cp;
    Node* body;
};

struct AccentData
{
    uint32_t accent_cp;
    Node* body;
    bool wide;
};

struct OverUnderData
{
    OverUnderKind op_kind;
    Node* body;
    Node* annotation;
};

struct MatrixData
{
    uint32_t rows;
    uint32_t cols;
    Node** cells;
    uint32_t left_delim;
    uint32_t right_delim;
    bool is_cases;
    bool is_aligned;
};

struct SpaceData
{
    float mu;
};

struct StyleChangeData
{
    MathStyle style;
    Node* body;
};

struct Node
{
    NodeKind kind = NodeKind::Row;
    AtomClass atom_class = AtomClass::Ord;

    union {
        RowData row;
        SymbolData symbol;
        TextData text;
        FracData frac;
        SqrtData sqrt;
        ScriptsData scripts;
        DelimitedData delimited;
        AccentData accent;
        OverUnderData over_under;
        MatrixData matrix;
        SpaceData space;
        StyleChangeData style_change;
    };

    Node() : kind(NodeKind::Row), atom_class(AtomClass::Ord), row{nullptr, 0}
    {
    }

    std::string_view text_view() const
    {
        return std::string_view(text.data, text.len);
    }
};

struct ParseResult
{
    Node* root = nullptr;
    bool ok = false;
    size_t error_offset = 0;
    std::string error_message;
};

// Deterministic S-expression representation for debugging and parser cross-checks.
std::string dump_ast(const Node* node);

// Deep structural equality check (used to verify FeX and LaTeX parsers emit identical ASTs).
bool ast_equal(const Node* a, const Node* b);

} // namespace fex
