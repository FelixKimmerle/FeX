// libFuzzer target for everything that reads equation text: both parsers, the layout engine and SVG export.
//
//     CXX=clang++ ./nobcpp --fuzz --no-vulkan
//     mkdir -p /tmp/fex-corpus
//     export UBSAN_OPTIONS=halt_on_error=1
//     ./build/debug-fuzz/fuzz_parsers -dict=tests/fuzz/fex.dict -max_len=1024 /tmp/fex-corpus tests/fuzz/corpus
//
// New inputs go into the first directory; tests/fuzz/corpus is the checked-in seed set. Replay a finding with
// ./build/debug-fuzz/fuzz_parsers crash-<hash>, and turn it into a case in tests/main.cpp.

#include "arena.hpp"
#include "ast.hpp"
#include "font.hpp"
#include "layout.hpp"
#include "parse.hpp"
#include "render.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace
{

void require(bool condition, const char* what)
{
    if (!condition)
    {
        std::fprintf(stderr, "invariant violated: %s\n", what);
        std::abort();
    }
}

const fex::MathFont& font()
{
    static const fex::MathFont loaded = []
    {
        fex::MathFont f;
        require(f.load_default(), "default font loads");
        return f;
    }();
    return loaded;
}

void check(const fex::ParseResult& parsed, std::string_view text)
{
    if (!parsed.ok)
    {
        require(!parsed.error_message.empty(), "errors have a message");
        require(parsed.error_offset <= text.size(), "error offsets lie within the input");
        return;
    }
    require(fex::ast_equal(parsed.root, parsed.root), "an AST equals itself");
    (void)fex::dump_ast(parsed.root);
    const fex::DrawList dl = fex::layout_equation(parsed.root, font());
    require(std::isfinite(dl.width) && std::isfinite(dl.ascent) && std::isfinite(dl.descent), "extents are finite");
    for (const auto& g : dl.glyphs)
    {
        require(std::isfinite(g.x) && std::isfinite(g.y) && g.scale > 0.0f, "glyphs are placed");
    }
    if (dl.glyphs.size() < 64) // keep each run fast
    {
        (void)fex::export_svg(dl, font());
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    const std::string_view text(reinterpret_cast<const char*>(data), size);
    fex::Arena arena;
    check(fex::parse_fex(text, arena), text);
    arena.reset();
    check(fex::parse_latex(text, arena), text);
    return 0;
}
