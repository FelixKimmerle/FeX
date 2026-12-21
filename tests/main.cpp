#include "arena.hpp"
#include "ast.hpp"
#include "font.hpp"
#include "layout.hpp"
#include "parse.hpp"
#include "render.hpp"
#include "term_preview.hpp"
#ifdef FEX_WITH_VULKAN
#include "vk_renderer.hpp"
#include "vulkan_host.hpp"
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

namespace
{

struct TestCase
{
    std::string name;
    std::function<void()> fn;
};

int g_failures = 0;
int g_current_failed = 0;

#define CHECK(cond)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(cond))                                                                                                   \
        {                                                                                                              \
            std::fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                     \
            ++g_current_failed;                                                                                        \
        }                                                                                                              \
    } while (0)

#define CHECK_EQ(a, b)                                                                                                 \
    do                                                                                                                 \
    {                                                                                                                  \
        auto va_ = (a);                                                                                                \
        auto vb_ = (b);                                                                                                \
        if (!(va_ == vb_))                                                                                             \
        {                                                                                                              \
            std::fprintf(stderr, "  FAIL %s:%d: %s != %s\n", __FILE__, __LINE__, #a, #b);                              \
            ++g_current_failed;                                                                                        \
        }                                                                                                              \
    } while (0)

void check_ast_equiv(const char* fex_src, const char* latex_src)
{
    fex::Arena a1, a2;
    auto rf = fex::parse_fex(fex_src, a1);
    auto rl = fex::parse_latex(latex_src, a2);
    if (!rf.ok)
    {
        std::fprintf(stderr, "  FAIL fex parse '%s' failed at %zu: %s\n", fex_src, rf.error_offset,
                     rf.error_message.c_str());
        ++g_current_failed;
        return;
    }
    if (!rl.ok)
    {
        std::fprintf(stderr, "  FAIL latex parse '%s' failed at %zu: %s\n", latex_src, rl.error_offset,
                     rl.error_message.c_str());
        ++g_current_failed;
        return;
    }
    if (!fex::ast_equal(rf.root, rl.root))
    {
        std::fprintf(stderr, "  FAIL AST mismatch:\n    fex:   %s\n      => %s\n    latex: %s\n      => %s\n", fex_src,
                     fex::dump_ast(rf.root).c_str(), latex_src, fex::dump_ast(rl.root).c_str());
        ++g_current_failed;
    }
}

fex::MathFont load_test_font()
{
    fex::MathFont font;
    std::string err;
    CHECK(font.load_default(&err));
    return font;
}

size_t count_ink_pixels(const fex::ImageRGBA& img, fex::ColorRGBA bg)
{
    size_t count = 0;
    for (size_t i = 0; i < img.pixels.size(); i += 4)
    {
        const int dr = std::abs(int(img.pixels[i + 0]) - int(bg.r));
        const int dg = std::abs(int(img.pixels[i + 1]) - int(bg.g));
        const int db = std::abs(int(img.pixels[i + 2]) - int(bg.b));
        const int da = std::abs(int(img.pixels[i + 3]) - int(bg.a));
        if (dr + dg + db + da > 16)
        {
            ++count;
        }
    }
    return count;
}

void test_arena()
{
    fex::Arena arena(1024);
    int* p1 = arena.alloc<int>(42);
    CHECK_EQ(*p1, 42);
    CHECK((reinterpret_cast<uintptr_t>(p1) % alignof(int)) == 0);

    double* arr = arena.alloc_array<double>(16);
    CHECK(arr != nullptr);
    CHECK((reinterpret_cast<uintptr_t>(arr) % alignof(double)) == 0);
    for (int i = 0; i < 16; ++i)
    {
        CHECK_EQ(arr[i], 0.0);
    }

    auto sv = arena.copy_string("hello fex");
    CHECK_EQ(sv, std::string_view("hello fex"));

    const size_t cap_before = arena.bytes_allocated();
    arena.reset();
    char* big = arena.alloc_array<char>(512);
    CHECK(big != nullptr);
    CHECK_EQ(arena.bytes_allocated(), cap_before);
}

void test_font_math_table()
{
    fex::MathFont font = load_test_font();
    CHECK(font.is_loaded());
    CHECK(font.has_math_table());
    CHECK_EQ(font.units_per_em(), 1000);

    const auto& mc = font.math();
    CHECK_EQ(mc.axis_height, 275);
    CHECK_EQ(mc.fraction_rule_thickness, 64);
    CHECK_EQ(mc.script_percent_scale_down, 80);
    CHECK_EQ(mc.script_script_percent_scale_down, 65);

    // cmap format 12 + BMP holes
    CHECK(font.glyph_for_codepoint(0x1D44Eu) != 0); // math italic a
    CHECK(font.glyph_for_codepoint(0x210Eu) != 0);  // Planck h
    CHECK(font.glyph_for_codepoint(0x211Du) != 0);  // blackboard R
    CHECK(font.glyph_for_codepoint(0x2211u) != 0);  // sum
    CHECK(font.glyph_for_codepoint(0x222Bu) != 0);  // int
    CHECK(font.glyph_for_codepoint(0x221Au) != 0);  // sqrt

    // BMP holes in map_math_codepoint
    CHECK_EQ(fex::map_math_codepoint('h', fex::MathVariant::Italic), 0x210Eu);
    CHECK_EQ(fex::map_math_codepoint('R', fex::MathVariant::Blackboard), 0x211Du);
    CHECK_EQ(fex::map_math_codepoint('N', fex::MathVariant::Blackboard), 0x2115u);
    CHECK_EQ(fex::map_math_codepoint('C', fex::MathVariant::Blackboard), 0x2102u);
    CHECK_EQ(fex::map_math_codepoint('F', fex::MathVariant::Calligraphic), 0x2131u);
    CHECK_EQ(fex::map_math_codepoint('Z', fex::MathVariant::Blackboard), 0x2124u);

    // Vertical constructions for extensible glyphs
    const uint32_t v_cps[] = {'(', 0x2211u, 0x222Bu, 0x221Au};
    for (uint32_t cp : v_cps)
    {
        const auto gid = font.glyph_for_codepoint(cp);
        const auto* vc = font.vertical_construction(gid);
        CHECK(vc != nullptr);
        if (vc)
        {
            CHECK(!vc->variants.empty() || !vc->assembly.empty());
        }
    }

    // Horizontal constructions for wide accents/braces
    const auto brace_gid = font.glyph_for_codepoint(0x23DEu);
    const auto* hc = font.horizontal_construction(brace_gid);
    CHECK(hc != nullptr);
    if (hc)
    {
        CHECK(!hc->variants.empty() || !hc->assembly.empty());
    }

    // Embedded default font contract
    {
        fex::MathFont emb;
        std::string err;
#ifdef FEX_EMBED_FONT
        CHECK(fex::MathFont::has_embedded_default_font());
        CHECK(emb.load_embedded_default(&err));
        CHECK_EQ(emb.path(), std::string("<embedded:DejaVuMathTeXGyre.ttf>"));
        CHECK(emb.has_math_table());
        CHECK_EQ(emb.math().axis_height, 275);
        CHECK_EQ(emb.math().fraction_rule_thickness, 64);
#else
        CHECK(!fex::MathFont::has_embedded_default_font());
        CHECK(!emb.load_embedded_default(&err));
        CHECK(!err.empty());
#endif
    }

    // Failed reload must not corrupt an already-loaded font
    {
        std::string err;
        CHECK(!font.load_memory_view({}, &err));
        CHECK(!err.empty());
        CHECK(font.is_loaded());
        CHECK(font.has_math_table());
    }
}

void test_dual_parser_equiv()
{
    check_ast_equiv("x = (-b +- sqrt(b^2 - 4ac))/(2a)", "x = \\frac{-b \\pm \\sqrt{b^2 - 4ac}}{2a}");
    check_ast_equiv("int_(-inf)^inf e^(-x^2) dx = sqrt(pi)", "\\int_{-\\infty}^{\\infty} e^{-x^2} dx = \\sqrt{\\pi}");
    check_ast_equiv("sum_(k=1)^inf 1/k^2 = pi^2/6", "\\sum_{k=1}^{\\infty} \\frac{1}{k^2} = \\frac{\\pi^2}{6}");
    check_ast_equiv("lim_(x->0) sin(x)/x = 1", "\\lim_{x \\to 0} \\frac{\\sin(x)}{x} = 1");
    check_ast_equiv("root(3, x+1)", "\\sqrt[3]{x+1}");
    check_ast_equiv("binom(n, k)", "\\binom{n}{k}");
    check_ast_equiv("pmat(a, b; c, d)", "\\begin{pmatrix} a & b \\\\ c & d \\end{pmatrix}");
    check_ast_equiv("cases(x, x >= 0; -x, x < 0)", "\\begin{cases} x & x \\ge 0 \\\\ -x & x < 0 \\end{cases}");
    check_ast_equiv("hat(x) + vec(v) in bb(R)^3", "\\hat{x} + \\vec{v} \\in \\mathbb{R}^3");
    check_ast_equiv("x_i^2", "x^2_i");
    check_ast_equiv("α ≤ ∑_(n=1)^∞ β_n", "\\alpha \\le \\sum_{n=1}^{\\infty} \\beta_n");
    check_ast_equiv("x_i^2", "x_{i}^{2}");
    check_ast_equiv("overbrace(a + b)^n", "\\overbrace{a + b}^{n}");
    check_ast_equiv("underbrace(a + b)_n", "\\underbrace{a + b}_{n}");
    check_ast_equiv("overline(x + y) + underline(z)", "\\overline{x + y} + \\underline{z}");
    check_ast_equiv("norm(v) + abs(x)", "\\left\\| v \\right\\| + \\left| x \\right|");
    check_ast_equiv("||v||", "\\left\\| v \\right\\|");
    check_ast_equiv("floor(x) + ceil(y)", "\\left\\lfloor x \\right\\rfloor + \\left\\lceil y \\right\\rceil");
    check_ast_equiv("aligned(a, = b + c; d, = e)", "\\begin{aligned} a &= b + c \\\\ d &= e \\end{aligned}");
    check_ast_equiv("n!/k!", "\\frac{n!}{k!}");
    check_ast_equiv("f''(x) = -f(x)", "f''(x) = -f(x)");
    check_ast_equiv("bmat(1, 0; 0, 1)", "\\begin{bmatrix} 1 & 0 \\\\ 0 & 1 \\end{bmatrix}");
    check_ast_equiv("overset(\"def\", =)", "\\overset{\\text{def}}{=}");
    check_ast_equiv("(del f)/(del x) + grad f", "\\frac{\\partial f}{\\partial x} + \\nabla f");
}

void test_parser_errors()
{
    fex::Arena arena;
    CHECK(!fex::parse_fex("", arena).ok);
    CHECK(!fex::parse_fex("   ", arena).ok);
    CHECK(!fex::parse_fex("(a+b", arena).ok);
    CHECK(!fex::parse_fex("a/", arena).ok);
    CHECK(!fex::parse_fex("/b", arena).ok);
    CHECK(!fex::parse_fex("x^", arena).ok);
    CHECK(!fex::parse_fex("a+b)", arena).ok);

    CHECK(!fex::parse_latex("", arena).ok);
    CHECK(!fex::parse_latex("\\frac{a}", arena).ok);
    CHECK(!fex::parse_latex("{a+b", arena).ok);
    CHECK(!fex::parse_latex("\\left( a", arena).ok);
    CHECK(!fex::parse_latex("\\begin{pmatrix} a \\end{bmatrix}", arena).ok);
}

void test_nesting_limit()
{
    auto repeat = [](const std::string& s, int n)
    {
        std::string out;
        for (int i = 0; i < n; ++i)
        {
            out += s;
        }
        return out;
    };
    const fex::MathFont font = load_test_font();
    fex::Arena arena;

    const auto nested = fex::parse_fex(repeat("(", 40) + "x" + repeat(")", 40), arena);
    CHECK(nested.ok);
    CHECK(fex::layout_equation(nested.root, font).glyphs.size() >= 81);

    // Without a limit, each of these overflows the stack in the parser or in the layout engine.
    const int n = 20000;
    CHECK(!fex::parse_fex(repeat("(", n) + "x" + repeat(")", n), arena).ok);
    CHECK(!fex::parse_fex("x^" + repeat("-", n) + "1", arena).ok);
    CHECK(!fex::parse_fex(repeat("sqrt(", n) + "x" + repeat(")", n), arena).ok);
    CHECK(!fex::parse_fex("1" + repeat("/2", n), arena).ok);
    CHECK(!fex::parse_latex(repeat("{", n) + "x" + repeat("}", n), arena).ok);
    CHECK(!fex::parse_latex(repeat("\\frac", n), arena).ok);
    CHECK(!fex::parse_latex(repeat("\\big", n) + "x", arena).ok);
}

void test_layout_invariants()
{
    fex::MathFont font = load_test_font();
    fex::Arena arena;

    auto check_finite = [](const fex::DrawList& dl)
    {
        CHECK(std::isfinite(dl.width) && dl.width > 0.0f);
        CHECK(std::isfinite(dl.ascent) && dl.ascent > 0.0f);
        CHECK(std::isfinite(dl.descent) && dl.descent >= 0.0f);
        for (const auto& g : dl.glyphs)
        {
            CHECK(std::isfinite(g.x) && std::isfinite(g.y) && std::isfinite(g.scale) && g.scale > 0.0f);
        }
        for (const auto& r : dl.rules)
        {
            CHECK(std::isfinite(r.x) && std::isfinite(r.y) && std::isfinite(r.w) && std::isfinite(r.h));
            CHECK(r.w > 0.0f && r.h > 0.0f);
        }
    };

    // Fraction: numerator y > bar y > denominator y
    {
        arena.reset();
        auto r = fex::parse_fex("a/b", arena);
        CHECK(r.ok);
        auto dl = fex::layout_equation(r.root, font);
        check_finite(dl);
        CHECK_EQ(dl.rules.size(), size_t(1));
        CHECK_EQ(dl.glyphs.size(), size_t(2));
        if (dl.rules.size() == 1 && dl.glyphs.size() == 2)
        {
            const float bar_y = dl.rules[0].y + 0.5f * dl.rules[0].h;
            CHECK(dl.glyphs[0].y > bar_y);
            CHECK(dl.glyphs[1].y < bar_y);
        }
    }

    // Big operator limits: Display puts above/below, Text puts to the right
    {
        arena.reset();
        auto r = fex::parse_fex("sum_(i=1)^n a_i", arena);
        CHECK(r.ok);
        auto dl_disp = fex::layout_equation(r.root, font, {fex::MathStyle::Display});
        auto dl_text = fex::layout_equation(r.root, font, {fex::MathStyle::Text});
        check_finite(dl_disp);
        check_finite(dl_text);
        CHECK(dl_disp.ascent > dl_text.ascent);
        CHECK(dl_disp.descent > dl_text.descent);
        CHECK(dl_text.width > dl_disp.width);
    }

    // Delimiter scaling: (a/b) taller than (a)
    {
        arena.reset();
        auto r1 = fex::parse_fex("(a)", arena);
        auto r2 = fex::parse_fex("(a/b)", arena);
        auto dl1 = fex::layout_equation(r1.root, font);
        auto dl2 = fex::layout_equation(r2.root, font);
        check_finite(dl1);
        check_finite(dl2);
        CHECK((dl2.ascent + dl2.descent) > (dl1.ascent + dl1.descent));
    }

    // Radical overbar above radicand and taller for frac inside sqrt
    {
        arena.reset();
        auto r1 = fex::parse_fex("sqrt(x)", arena);
        auto r2 = fex::parse_fex("sqrt(a/b)", arena);
        auto dl1 = fex::layout_equation(r1.root, font);
        auto dl2 = fex::layout_equation(r2.root, font);
        check_finite(dl1);
        check_finite(dl2);
        CHECK(!dl1.rules.empty());
        CHECK(!dl2.rules.empty());
        CHECK((dl2.ascent + dl2.descent) > (dl1.ascent + dl1.descent));
    }

    // Matrix: 2x2 pmat has distinct columns and rows
    {
        arena.reset();
        auto r = fex::parse_fex("pmat(a, b; c, d)", arena);
        CHECK(r.ok);
        auto dl = fex::layout_equation(r.root, font);
        check_finite(dl);
        CHECK(dl.glyphs.size() >= 6);
        float min_y = dl.glyphs[0].y, max_y = dl.glyphs[0].y;
        for (const auto& g : dl.glyphs)
        {
            min_y = std::min(min_y, g.y);
            max_y = std::max(max_y, g.y);
        }
        CHECK(max_y - min_y > 0.5f);
    }
}

void test_svg_and_cpu()
{
    fex::MathFont font = load_test_font();
    fex::Arena arena;
    auto r = fex::parse_fex("x = (-b +- sqrt(b^2 - 4ac))/(2a)", arena);
    CHECK(r.ok);
    auto dl = fex::layout_equation(r.root, font);

    fex::RenderOptions o32;
    o32.font_size_px = 32.0f;
    fex::RenderOptions o64;
    o64.font_size_px = 64.0f;

    const std::string svg = fex::export_svg(dl, font, o64);
    CHECK(svg.find("<svg") != std::string::npos);
    CHECK(svg.find("</svg>") != std::string::npos);
    CHECK(svg.find("<path") != std::string::npos);
    CHECK(svg.find("<rect") != std::string::npos);

    auto img32 = fex::rasterize_cpu(dl, font, o32);
    auto img64 = fex::rasterize_cpu(dl, font, o64);
    const auto m32 = fex::compute_target_metrics(dl, o32);
    const auto m64 = fex::compute_target_metrics(dl, o64);
    CHECK_EQ(img32.width, m32.width);
    CHECK_EQ(img32.height, m32.height);
    CHECK_EQ(img64.width, m64.width);
    CHECK_EQ(img64.height, m64.height);

    const size_t ink32 = count_ink_pixels(img32, o32.bg);
    const size_t ink64 = count_ink_pixels(img64, o64.bg);
    CHECK(ink32 > 50);
    CHECK(ink64 > ink32 * 2);

    // Multi-contour SVG check (`a`, `=`, `8` have multiple contours -> multiple 'Z' closures)
    {
        arena.reset();
        auto r2 = fex::parse_fex("a = 8", arena);
        CHECK(r2.ok);
        auto dl2 = fex::layout_equation(r2.root, font);
        const std::string svg2 = fex::export_svg(dl2, font, o64);
        size_t z_count = 0;
        for (char c : svg2)
        {
            if (c == 'Z')
            {
                ++z_count;
            }
        }
        CHECK(z_count >= 4);
    }
}

void test_cli_helpers()
{
    fex::MathFont font = load_test_font();
    fex::Arena arena;
    auto r = fex::parse_fex("x = (-b +- sqrt(b^2 - 4ac))/(2a)", arena);
    CHECK(r.ok);
    auto dl = fex::layout_equation(r.root, font);

    fex::RenderOptions opt;
    opt.font_size_px = 48.0f;
    opt.padding_px = 4.0f;
    auto img = fex::rasterize_cpu(dl, font, opt);

    const int max_cols = 40;
    const std::string braille = fex::cli::render_braille_preview(img, opt.bg, max_cols);
    CHECK(!braille.empty());

    bool saw_braille_utf8 = false;
    int col_in_line = 0;
    for (size_t i = 0; i < braille.size(); ++i)
    {
        const unsigned char b = static_cast<unsigned char>(braille[i]);
        if (b == '\n')
        {
            CHECK(col_in_line <= max_cols);
            col_in_line = 0;
            continue;
        }
        if ((b & 0xC0u) != 0x80u)
        {
            ++col_in_line;
        }
        if (b == 0xE2u && i + 2 < braille.size())
        {
            const unsigned char b1 = static_cast<unsigned char>(braille[i + 1]);
            if (b1 >= 0xA0u && b1 <= 0xA3u)
            {
                saw_braille_utf8 = true;
            }
        }
    }
    CHECK(saw_braille_utf8);

    // Blank image returns empty string
    fex::ImageRGBA blank;
    blank.width = 16;
    blank.height = 16;
    blank.pixels.assign(16u * 16u * 4u, 255u);
    CHECK(fex::cli::render_braille_preview(blank, {255, 255, 255, 255}, 40).empty());

    // Highlight lengths match input byte lengths
    const std::pair<const char*, bool> hl_cases[] = {
        {"x = sqrt(a) + \"hi\" + 42", false},
        {"\\frac{a}{b} + \\pi", true},
        {":w out.png", false},
    };
    for (const auto& [line, is_latex] : hl_cases)
    {
        const std::string s(line);
        auto colors = fex::cli::highlight_equation(s, is_latex);
        CHECK_EQ(colors.size(), s.size());
    }

    // Completions
    auto sq = fex::cli::complete_equation("sq", false);
    CHECK(std::find(sq.begin(), sq.end(), "sqrt") != sq.end());

    auto al = fex::cli::complete_equation("al", false);
    CHECK(std::find(al.begin(), al.end(), "alpha") != al.end());
    CHECK(std::find(al.begin(), al.end(), "aligned") != al.end());

    auto lf = fex::cli::complete_equation("\\f", true);
    CHECK(std::find(lf.begin(), lf.end(), "\\frac") != lf.end());
    CHECK(std::find(lf.begin(), lf.end(), "\\forall") != lf.end());
}

#ifdef FEX_WITH_VULKAN
const char* const kRenderExprs[] = {
    "x = (-b +- sqrt(b^2 - 4ac))/(2a)",
    "sum_(k=1)^inf 1/k^2 = pi^2/6",
    "int_(-inf)^inf e^(-x^2) dx = sqrt(pi)",
    "pmat(a, b; c, d)",
};

void check_same_as_cpu(fex::VulkanRenderer& vk, const fex::EquationTexture& tex, const fex::DrawList& dl,
                       const fex::MathFont& font, const fex::RenderOptions& opt, const char* what)
{
    const auto cpu = fex::rasterize_cpu(dl, font, opt);
    const auto gpu = vk.readback_rgba(tex);
    CHECK_EQ(gpu.width, cpu.width);
    CHECK_EQ(gpu.height, cpu.height);
    CHECK_EQ(gpu.pixels.size(), cpu.pixels.size());
    CHECK(count_ink_pixels(gpu, opt.bg) > 50);
    double sum_abs = 0.0;
    for (size_t i = 0; i < std::min(gpu.pixels.size(), cpu.pixels.size()); ++i)
    {
        sum_abs += std::abs(int(gpu.pixels[i]) - int(cpu.pixels[i]));
    }
    const double mean_abs = sum_abs / static_cast<double>(std::max<size_t>(1, cpu.pixels.size()));
    if (mean_abs >= 2.0)
    {
        std::fprintf(stderr, "  FAIL mean abs diff %.3f to the CPU rasterizer for '%s' at %.0f px\n", mean_abs, what,
                     static_cast<double>(opt.font_size_px));
        ++g_current_failed;
    }
}

void test_vulkan_renderer()
{
    fex::MathFont font = load_test_font();
    fex::VulkanRenderer vk;
    fex::VulkanConfig cfg;
    cfg.enable_validation = true;
    std::string err;
    if (!vk.init(font, cfg, &err))
    {
        std::fprintf(stderr, "  FAIL VulkanRenderer::init failed: %s\n", err.c_str());
        ++g_current_failed;
        return;
    }

    fex::Arena arena;
    fex::RenderOptions opt;
    opt.font_size_px = 64.0f;

    for (const char* expr : kRenderExprs)
    {
        arena.reset();
        auto r = fex::parse_fex(expr, arena);
        CHECK(r.ok);
        auto dl = fex::layout_equation(r.root, font);
        auto tex = vk.render_to_texture(dl, opt);
        check_same_as_cpu(vk, tex, dl, font, opt, expr);
        vk.destroy_texture(tex);
        CHECK(!tex);

        fex::RenderOptions light_text = opt;
        light_text.fg = {0xF4, 0xC0, 0x40, 0xFF};
        light_text.bg = {0x18, 0x18, 0x1B, 0xFF};
        tex = vk.render_to_texture(dl, light_text);
        check_same_as_cpu(vk, tex, dl, font, light_text, "light text");
        vk.destroy_texture(tex);
    }

    // Multi-size batch + pool reuse check
    {
        arena.reset();
        auto r = fex::parse_fex("x = (-b +- sqrt(b^2 - 4ac))/(2a)", arena);
        auto dl = fex::layout_equation(r.root, font);
        const float sizes[] = {32.0f, 64.0f, 128.0f};
        auto texs = vk.render_size_levels(dl, sizes, opt);
        CHECK_EQ(texs.size(), size_t(3));
        if (texs.size() == 3)
        {
            CHECK(texs[0].width < texs[1].width && texs[1].width < texs[2].width);
            for (auto& t : texs)
            {
                auto img = vk.readback_rgba(t);
                CHECK(count_ink_pixels(img, opt.bg) > 20);
                vk.destroy_texture(t);
            }
        }
        // Re-allocate to exercise coalesced DeviceMemoryPool reuse
        auto again = vk.render_size_levels(dl, sizes, opt);
        CHECK_EQ(again.size(), size_t(3));
        for (auto& t : again)
        {
            vk.destroy_texture(t);
        }
    }

    CHECK_EQ(vk.validation_error_count(), 0u);
    vk.shutdown();
    CHECK_EQ(vk.validation_error_count(), 0u);

    // An atlas that is too small for all sizes together is refilled in between; too large equations fail.
    cfg.glyph_atlas_size = 256;
    CHECK(vk.init(font, cfg, &err));
    arena.reset();
    const auto dl = fex::layout_equation(fex::parse_fex(kRenderExprs[0], arena).root, font);
    const float sizes[] = {60.0f, 62.0f, 64.0f, 66.0f, 68.0f, 70.0f};
    auto texs = vk.render_size_levels(dl, sizes, opt);
    CHECK_EQ(texs.size(), std::size(sizes));
    for (size_t i = 0; i < texs.size(); ++i)
    {
        opt.font_size_px = sizes[i];
        check_same_as_cpu(vk, texs[i], dl, font, opt, "refilled atlas");
        vk.destroy_texture(texs[i]);
    }
    opt.font_size_px = 600.0f; // larger than the atlas
    CHECK(!vk.render_to_texture(dl, opt));
    opt.font_size_px = 1.0e6f; // larger than any texture
    CHECK(!vk.render_to_texture(dl, opt));
    vk.shutdown();
    CHECK_EQ(vk.validation_error_count(), 0u);
}

// The renderer on the device of a host application: enqueue() + record() into the host's frames.
void test_vulkan_host_device()
{
    const fex::MathFont font = load_test_font();
    VulkanHost host;
    std::string err;
    if (!host.init(err))
    {
        std::fprintf(stderr, "  FAIL VulkanHost::init failed: %s\n", err.c_str());
        ++g_current_failed;
        return;
    }
    {
        fex::VulkanRenderer vk;
        fex::VulkanConfig cfg;
        cfg.external = host.handles();
        cfg.frames_in_flight = VulkanHost::kFramesInFlight;
        cfg.glyph_atlas_size = 256; // fills up again and again
        CHECK(vk.init(font, cfg, &err));

        struct Item
        {
            fex::DrawList dl;
            fex::RenderOptions opt;
            fex::EquationTexture tex;
        };
        std::vector<Item> items;
        fex::Arena arena;
        for (int frame = 0; frame < 12; ++frame)
        {
            for (const char* expr : kRenderExprs)
            {
                arena.reset();
                Item item;
                item.dl = fex::layout_equation(fex::parse_fex(expr, arena).root, font);
                item.opt.font_size_px = 30.0f + static_cast<float>(frame);
                item.tex = vk.enqueue(item.dl, item.opt);
                CHECK(static_cast<bool>(item.tex));
                items.push_back(std::move(item));
            }
            host.frame(vk);
        }
        // Destroying an equation that still waits for its turn, and one that never fits.
        auto dropped = vk.enqueue(items[0].dl, items[0].opt);
        vk.destroy_texture(dropped);
        fex::RenderOptions huge;
        huge.font_size_px = 600.0f;
        auto never = vk.enqueue(items[0].dl, huge);
        for (int frame = 0; frame < 60; ++frame)
        {
            host.frame(vk);
        }
        for (auto& item : items)
        {
            check_same_as_cpu(vk, item.tex, item.dl, font, item.opt, "host frame");
            vk.destroy_texture(item.tex);
        }
        CHECK_EQ(count_ink_pixels(vk.readback_rgba(never), huge.bg), size_t(0));
    }
    CHECK_EQ(host.validation_errors, 0u);
}
#endif

} // namespace

// Usage: tests [--no-gpu | <part of a test name>]
int main(int argc, char** argv)
{
    const std::string arg = argc > 1 ? argv[1] : "";
    const bool no_gpu = arg == "--no-gpu";
    const std::string filter = no_gpu ? "" : arg;
    const std::vector<TestCase> tests = {
        {"arena", test_arena},
        {"font_math_table", test_font_math_table},
        {"dual_parser_equiv", test_dual_parser_equiv},
        {"parser_errors", test_parser_errors},
        {"nesting_limit", test_nesting_limit},
        {"layout_invariants", test_layout_invariants},
        {"svg_and_cpu", test_svg_and_cpu},
        {"cli_helpers", test_cli_helpers},
#ifdef FEX_WITH_VULKAN
        {"vulkan_renderer", test_vulkan_renderer},
        {"vulkan_host_device", test_vulkan_host_device},
#endif
    };

    int ran = 0;
    for (const auto& t : tests)
    {
        if (t.name.find(filter) == std::string::npos || (no_gpu && t.name.starts_with("vulkan")))
        {
            continue;
        }
        ++ran;
        g_current_failed = 0;
        t.fn();
        if (g_current_failed == 0)
        {
            std::printf("[PASS] %s\n", t.name.c_str());
        }
        else
        {
            std::printf("[FAIL] %s (%d checks failed)\n", t.name.c_str(), g_current_failed);
            ++g_failures;
        }
    }

    std::printf("\n%d/%d test suites passed.\n", ran - g_failures, ran);
    return g_failures;
}
