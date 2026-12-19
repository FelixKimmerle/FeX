# FeX

A small, ultra-fast C++20 math equation layout and rendering engine built with [nobcpp](https://github.com/FelixKimmerle/nobcpp).

FeX parses either a keyboard-oriented syntax (designed for 10-finger touch typing on a US 75% keyboard without constant `\` and `{}` stretches) or a standard LaTeX math subset into the same AST, lays out equations using OpenType `MATH` table metrics and TeX Appendix G rules, and outputs:

- **Zero-copy Vulkan 1.3 offscreen textures** (`VkImage` / `VkImageView` in `VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL`) or direct command-buffer drawing inside a host GUI app—no CPU readback required.
- **CPU RGBA8 rasterization / PNG export** (`stb_truetype` + `stb_image_write`).
- **Self-contained vector SVG export** (TrueType glyph `<path>` outlines and `<rect>` rules).
- **Interactive Helix-style CLI** with live parse/size feedback, syntax highlighting, Tab completion, and terminal Braille previews.

## Examples

Rendered with FeX's Vulkan 1.3 backend at `--size 64` with `--transparent` backgrounds (automatically switching between light and `--dark` themes). Vector output example: [docs/examples/quadratic.svg](docs/examples/quadratic.svg).

**Quadratic formula** — `x = (-b +- sqrt(b^2 - 4ac))/(2a)`

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/examples/quadratic_dark.png">
  <img alt="Quadratic formula" src="docs/examples/quadratic.png" width="338">
</picture>

**Basel sum** — `sum_(k=1)^inf 1/k^2 = pi^2/6`

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/examples/basel_dark.png">
  <img alt="Basel sum" src="docs/examples/basel.png" width="213">
</picture>

**Gaussian integral** — `int_(-inf)^inf e^(-x^2) dx = sqrt(pi)`

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/examples/gaussian_dark.png">
  <img alt="Gaussian integral" src="docs/examples/gaussian.png" width="289">
</picture>

**Sinc limit** — `lim_(x->0) sin(x)/x = 1`

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/examples/limit_dark.png">
  <img alt="Sinc limit" src="docs/examples/limit.png" width="250">
</picture>

**Matrix and cases** — `pmat(a, b; c, d) = cases(x, x >= 0; -x, x < 0)`

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/examples/matrix_cases_dark.png">
  <img alt="Matrix and cases" src="docs/examples/matrix_cases.png" width="350">
</picture>

**Accents, blackboard bold, and cube root** — `hat(x) + vec(v) in bb(R)^3 + root(3, (a+b)/c)`

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/examples/misc_dark.png">
  <img alt="Accents, blackboard bold, and cube root" src="docs/examples/misc.png" width="344">
</picture>

## Architecture

```text
FeX syntax ──┐
             ├──▶ Arena-allocated Math AST ──▶ OpenType MATH + Appendix G Layout ──▶ Flat DrawList
LaTeX subset ┘                                                                             │
                                                                    ┌──────────────────────┼──────────────────────┐
                                                                    ▼                      ▼                      ▼
                                                              Vulkan 1.3              CPU rasterizer         Vector SVG
                                                           (offscreen VkImage      (RGBA8 / PNG, CLI      (<path> + <rect>,
                                                            or record_draw)            fallback)           zero font dep)
```

Everything is split cleanly into two targets with headers co-located next to their `.cpp` files:

- **`src/core/` (`fex_core`)** — zero GPU dependencies: `arena`, `ast`, `parse_fex`, `parse_latex`, `math_unicode`, `otf_math`, `font`, `layout`, `export_svg`, `raster_cpu`, `stb_impl`.
- **`src/vulkan/` (`fex_vulkan`)** — optional Vulkan 1.3 backend (dynamic rendering + `synchronization2`, pooled `VkDeviceMemory` suballocator, shelf-packed `R8_UNORM` glyph atlas, instanced SSBO shaders compiled to embedded SPIR-V via `glslc`).
- **`src/cli/` (`fex`)** — one-shot CLI renderer, benchmarking tool, and Helix-style interactive REPL (with terminal/editor code adapted from [term-calc](https://github.com/FelixKimmerle/term-calc)).

## Requirements

- C++20 compiler (GCC or Clang)
- `git` (for `nobcpp` to fetch `stb` on first build, pinned in `nobcpp.lock`)
- `curl` and `tar` or `unzip` (for `nobcpp` to fetch `DejaVuMathTeXGyre.ttf` on first build when `--embed-font` is enabled, which is the default)
- No system math font installation is required by default: `DejaVuMathTeXGyre.ttf` is fetched and embedded into `fex_core` so FeX works out-of-the-box on Linux, macOS, and Windows. Pass `--no-embed-font` to omit the ~578 KB embedded font and rely on `--font`, `FEX_FONT`, or installed system `.ttf` math fonts.
- Optional for Vulkan 1.3 backend: Vulkan headers/loader (`pkg-config vulkan`) and `glslc` (shaderc)

## Building

```sh
c++ -std=c++20 -o nobcpp nobcpp.cpp   # once; nobcpp rebuilds itself afterwards
./nobcpp release                      # build/release/fex
./nobcpp run tests                    # debug build + unit & Vulkan validation tests
./nobcpp --no-vulkan run tests        # core + CLI tests without Vulkan
./nobcpp --no-embed-font run tests    # build without embedding the default font
./nobcpp warnings                     # replay compiler warnings (should be 0)
```

### Font Precedence

When loading the math font, FeX resolves in this order:

1. `--font <path.ttf>` (or REPL `:font <path.ttf>`)
2. `FEX_FONT` environment variable
3. Embedded `DejaVuMathTeXGyre.ttf` (enabled by default; disable with `--no-embed-font`)
4. System `.ttf` math font search (`DejaVuMathTeXGyre.ttf` or `NotoSansMath-Regular.ttf` in common Linux, macOS, and Windows font directories)

### Fonts & Licenses

By default, `nobcpp` downloads [DejaVu Fonts v2.37](https://github.com/dejavu-fonts/dejavu-fonts/releases/tag/version_2_37) (`dejavu-fonts-ttf-2.37.zip`) and embeds `ttf/DejaVuMathTeXGyre.ttf` (TrueType `MATH` table with quadratic `glyf` outlines, compatible with `stb_truetype`). DejaVu Math TeX Gyre is distributed under the Bitstream Vera Fonts license / DejaVu public-domain changes and the GUST Font License; the full `LICENSE` file is included in the fetched `dejavu-fonts-ttf-2.37` archive under `build/_deps/src/`.

## CLI Usage

### One-shot rendering

```sh
# FeX syntax -> PNG (uses Vulkan by default when compiled with Vulkan)
./build/release/fex 'x = (-b +- sqrt(b^2 - 4ac))/(2a)' -o quadratic.png

# Batch multiple size levels in a single GPU submission
./build/release/fex 'sum_(k=1)^inf 1/k^2 = pi^2/6' --sizes 32,64,128 -o basel.png

# Standard LaTeX input -> self-contained SVG
./build/release/fex -l '\frac{-b \pm \sqrt{b^2 - 4ac}}{2a}' -o quadratic.svg

# Dark / transparent themes, CPU backend, AST dump, benchmarking
./build/release/fex --dark 'int_(-inf)^inf e^(-x^2) dx = sqrt(pi)' -o gaussian_dark.png
./build/release/fex --transparent -b cpu 'pmat(a, b; c, d)' -o mat.png
./build/release/fex --dump-ast 'lim_(x->0) sin(x)/x = 1'
./build/release/fex --bench 'x = (-b +- sqrt(b^2 - 4ac))/(2a)'
```

Passing `-` or piping via stdin reads the expression from stdin:

```sh
echo 'root(3, (a+b)/c)' | ./build/release/fex -o root.png
```

### Interactive Helix-style mode

Run `./build/release/fex` on a TTY (or pass `-i` / `--interactive`) to open the interactive editor:

- **Live status** below the prompt parses and lays out in microseconds as you type (`ok · N glyphs · M rules · WxH px` or error offset).
- **Braille preview** renders each submitted equation straight into the terminal using Unicode Braille (`U+2800`–`U+28FF`).
- **Syntax highlighting & Tab completion** driven directly from the parser's symbol, operator, and function tables.
- **History** saved to `~/.local/share/fex/history` (or `$XDG_DATA_HOME/fex/history`).
- **Lazy Vulkan init:** startup stays instant; Vulkan only initializes when `:w`, `:sizes`, or `:bench` requests it.

```text
❯ x = (-b +- sqrt(b^2 - 4ac))/(2a)
⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⢰⡟⠋⠉⠉⠉⢩⣭⣭⡍⠉⠉⠉⠉⠉⠉⠉⠉⠉⠉⠉⠉⠉⠉⠉⠉⠉⠉⠉⠉⠉⠉⠁
⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⣻⣇⣀⡀⠀⠀⠀⢠⡄⠀⠀⠀⠀⠀⠀⣼⠃⠘⣿⣃⣀⠈⢁⣼⠇⠀⠀⠀⠀⠀⠀⠀⠀⠀⢠⣾⣿⠀⠀⢀⣀⣀⠀⢀⣀⣀⡀
⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⣤⣤⣤⣤⣤⠀⣿⠋⢹⡷⠀⠰⠶⢾⡷⠶⠆⠀⠘⢻⣧⡿⠀⢸⡿⠉⣿⠶⠿⠷⠇⠀⠀⣤⣤⣤⣤⡄⠀⢠⣿⣹⣿⡀⣼⡟⢹⡟⢰⣿⠉⠛⠁
⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠰⠿⠶⠿⠁⠀⠠⣶⣾⣷⣶⡆⠀⠀⠈⣿⠃⠀⠾⠷⠾⠟⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠈⠹⠿⠿⠇⠻⠷⠿⠷⠘⠿⠶⠟
⠻⣿⣾⠋⠀⠀⠶⠶⠶⠶⠶⠀⠀⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤⣤
⣼⠻⣿⡄⠀⠀⠛⠛⠛⠛⠛⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⢠⡶⢶⣦
⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠈⠁⣴⡿⠀⣴⡾⢻⡇
⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⢠⣾⣯⣶⠀⣿⣤⣿⡇
14 glyphs · 2 rules · 685x190 px @ 64px
```

#### Keybindings

- **Insert mode (default):** arrows, `Home`/`End`, `Ctrl-A`/`E`, `Ctrl-W`, `Ctrl-U`, `Tab` completion, `Ctrl-K`/`Ctrl-J` prefix history search, `Enter` render, `Esc` normal mode.
- **Helix normal mode:** `h`/`l` move, `w`/`b`/`e`/`gh`/`gl`/`f<c>`/`t<c>` select, `x` line, `v` extend, `;`/`Alt-;` collapse/flip, `mm` matching bracket, `mi(`/ `ma(`/ `ms(`/ `md(`/ `mr([` surround, `d`/`c`/`y`/`p`/`P`/`R` edit, `u`/`U` undo/redo, `k`/`j` history, `:` command.

#### REPL commands

| Command | Action |
|---|---|
| `:help` | Show commands and key hints |
| `:w <path>` | Save last equation to `.png` or `.svg` (active backend) |
| `:svg <path>` | Export last equation as SVG |
| `:sizes <a,b,c> <path>` | Save multiple size levels (`path_32.png`, `path_64.png`, ...) |
| `:fex` / `:latex` | Switch input parser |
| `:size <px>` / `:pad <px>` | Set font size or padding |
| `:dark` / `:light` / `:transparent` | Switch color theme |
| `:inline` / `:display` | Toggle `Text` vs `Display` style |
| `:backend <vulkan\|cpu\|svg>` | Switch render backend |
| `:font <path.ttf>` | Reload math font |
| `:ast` | Print canonical AST of last equation |
| `:bench [N]` | Benchmark parse, layout, CPU raster, and Vulkan offscreen |
| `:q` / `:quit` | Exit (or `Ctrl-D` on empty line) |

## FeX Syntax Reference

Both parsers target the exact same AST and are cross-checked in `tests/main.cpp`.

| Concept | FeX | LaTeX subset |
|---|---|---|
| Fraction | `(x+1)/(x-1)`, `frac(a, b)` | `\frac{x+1}{x-1}` |
| Root | `sqrt(x)`, `root(3, x+1)` | `\sqrt{x}`, `\sqrt[3]{x+1}` |
| Scripts & primes | `x_i^2`, `x_(i+1)^(n-1)`, `e^-x`, `f''(x)` | `x_i^2`, `x_{i+1}^{n-1}`, `e^{-x}`, `f''(x)` |
| Factorial fraction | `n!/k!` | `\frac{n!}{k!}` |
| Binomial | `binom(n, k)` | `\binom{n}{k}` |
| Big operators | `sum_(k=1)^inf`, `int_(-inf)^inf`, `prod_(i=1)^n` | `\sum_{k=1}^{\infty}`, `\int_{-\infty}^{\infty}`, `\prod_{i=1}^{n}` |
| Limits & funcs | `lim_(x->0) sin(x)/x` | `\lim_{x \to 0} \frac{\sin(x)}{x}` |
| Relations & arrows | `<= >= != ~= == +- -+ -> <- => <=> \|->` | `\le \ge \neq \approx \equiv \pm \mp \to \leftarrow \Rightarrow \Leftrightarrow \mapsto` |
| Aliases | `inf`, `oo`, `del`, `grad`, `empty`, `cross`, `xor` | `\infty`, `\partial`, `\nabla`, `\emptyset`, `\times`, `\oplus` |
| Auto-sizing delims | `(a/b)`, `[x]`, `abs(x)`, `norm(v)`, `\|\|v\|\|`, `floor(x)`, `ceil(y)`, `angle(u)` | `\left(\frac{a}{b}\right)`, `\left\|v\right\|`, `\left\lfloor x\right\rfloor`, ... |
| Accents | `hat(x)`, `widehat(ab)`, `bar(x)`, `vec(v)`, `tilde(x)`, `dot(x)`, `ddot(x)` | `\hat{x}`, `\widehat{ab}`, `\bar{x}`, `\vec{v}`, `\tilde{x}`, `\dot{x}`, `\ddot{x}` |
| Over / under | `overline(x)`, `underline(x)`, `overbrace(a+b)^n`, `underbrace(a+b)_n`, `overset("def", =)` | `\overline{x}`, `\underline{x}`, `\overbrace{a+b}^{n}`, `\underbrace{a+b}_{n}`, `\overset{\text{def}}{=}` |
| Font variants | `bf(x)`, `bb(R)`, `cal(F)`, `frak(g)`, `rm(d)`, `mono(x)`, `sans(A)` | `\mathbf{x}`, `\mathbb{R}`, `\mathcal{F}`, `\mathfrak{g}`, `\mathrm{d}`, `\mathtt{x}`, `\mathsf{A}` |
| Matrices & grids | `pmat(a, b; c, d)`, `bmat(...)`, `Bmat(...)`, `vmat(...)`, `Vmat(...)`, `cases(x, x>=0; -x, x<0)`, `aligned(a, = b+c; d, = e)` | `\begin{pmatrix}...\end{pmatrix}`, `\begin{cases}...\end{cases}`, `\begin{aligned}...\end{aligned}` |
| Text | `"for all "` or `txt("text")` | `\text{for all }` |

Notes on FeX syntax rules:
- Unknown multi-letter runs (like `4ac` or `dx`) split into individual italic symbols so they match LaTeX math semantics (`4 a c`, `d x`).
- `/` strips one outer layer of `(...)` on numerator and denominator; scripts `_`/`^` strip one outer layer of `(...)`.
- Known non-limit operators immediately followed by `(` (like `sin(x)`) bind together so `sin(x)/x` forms a single fraction.

## Using FeX as a Library (`nobcpp`)

Include `fex_build.hpp` via `nob::Scope`:

```cpp
#include "nobcpp.hpp"
#include "../FeX/fex_build.hpp"

int main(int argc, char** argv)
{
    nob::rebuild_self(__FILE__, argc, argv, {"nobcpp.hpp", "../FeX/fex_build.hpp"});
    nob::Build b(argc, argv);
    b.flags.std = 20;

    auto fex = add_fex(b.scope("../FeX"));
    auto app = b.executable("my_app", "src");
    app->link(fex.core);
    if (fex.vulkan)
    {
        app->link(fex.vulkan);
    }
    return b.run();
}
```

Or fetch it as a dependency with `b.nobcpp(b.fetch("FeX", {.git = "..."}), {.targets = {"fex_core", "fex_vulkan"}})`.

### Minimal C++ usage

```cpp
#include "arena.hpp"
#include "font.hpp"
#include "layout.hpp"
#include "parse.hpp"
#include "render.hpp"
#include "vk_renderer.hpp"

fex::MathFont font;
font.load_default();

fex::Arena arena;
auto parsed = fex::parse_fex("x = (-b +- sqrt(b^2 - 4ac))/(2a)", arena);
auto dl = fex::layout_equation(parsed.root, font);

// Vector SVG (no GPU needed)
std::string svg = fex::export_svg(dl, font);

// Offscreen GPU textures at multiple size levels (zero CPU readback)
fex::VulkanRenderer vk;
fex::VulkanConfig cfg{};
// Optional: pass cfg.external = {physical_device, device, queue, queue_family}
// to borrow a GUI app's VkDevice, or call vk.prepare_glyphs() + vk.record_draw()
// directly on your own VkCommandBuffer.
vk.init(font, cfg);
const float sizes[] = {32.0f, 64.0f, 128.0f};
auto textures = vk.render_size_levels(dl, sizes); // VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
// Bind textures[i].view in your UI/engine, then later:
for (auto& t : textures)
{
    vk.destroy_texture(t);
}
```

## Benchmarks

Measured with `./build/release/fex --bench` (AMD Radeon RX 9070 XT, RADV, 64px, `DejaVuMathTeXGyre.ttf`, 1000 parse/layout iterations, 100 raster iterations):

| Equation | Parse | Layout | CPU raster | Vulkan offscreen (no readback) |
|---|---:|---:|---:|---:|
| `x = (-b +- sqrt(b^2 - 4ac))/(2a)` (`14` glyphs, `2` rules) | `2.81 us` | `1.33 us` | `481.17 us` | `62.60 us` |
| `sum_(k=1)^inf 1/k^2 = pi^2/6` (`12` glyphs, `2` rules) | `2.51 us` | `1.18 us` | `364.44 us` | `64.52 us` |

## Testing & Formatting

```sh
./nobcpp run tests
./nobcpp --no-vulkan run tests
clang-format -i nobcpp.cpp fex_build.hpp tools/*.cpp src/core/*.hpp src/core/*.cpp src/vulkan/*.hpp src/vulkan/*.cpp src/cli/*.hpp src/cli/*.cpp tests/*.cpp
```
