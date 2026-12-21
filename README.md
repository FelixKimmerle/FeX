# FeX

Small, fast C++20 math equation layout and rendering engine built with [nobcpp](https://github.com/FelixKimmerle/nobcpp), for Linux and Windows.

Parses a keyboard-friendly syntax (US 75% touch typing, minimal `\`/`{}`) or a LaTeX math subset into a shared AST, lays it out via OpenType `MATH` + TeX Appendix G rules, and outputs zero-copy Vulkan 1.3 textures, RGBA8/PNG, self-contained SVG, or terminal Braille previews.

## Examples

Rendered at `--size 64` on the Vulkan backend (auto light/dark). Vector example: [docs/examples/quadratic.svg](docs/examples/quadratic.svg).

**Quadratic formula:** `x = (-b +- sqrt(b^2 - 4ac))/(2a)`

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/FelixKimmerle/FeX/main/docs/examples/quadratic_dark.png">
  <source media="(prefers-color-scheme: light)" srcset="https://raw.githubusercontent.com/FelixKimmerle/FeX/main/docs/examples/quadratic.png">
  <img alt="Quadratic formula" src="https://raw.githubusercontent.com/FelixKimmerle/FeX/main/docs/examples/quadratic.png" width="338">
</picture>

**Basel sum:** `sum_(k=1)^inf 1/k^2 = pi^2/6`

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/FelixKimmerle/FeX/main/docs/examples/basel_dark.png">
  <source media="(prefers-color-scheme: light)" srcset="https://raw.githubusercontent.com/FelixKimmerle/FeX/main/docs/examples/basel.png">
  <img alt="Basel sum" src="https://raw.githubusercontent.com/FelixKimmerle/FeX/main/docs/examples/basel.png" width="213">
</picture>

**Gaussian integral:** `int_(-inf)^inf e^(-x^2) dx = sqrt(pi)`

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/FelixKimmerle/FeX/main/docs/examples/gaussian_dark.png">
  <source media="(prefers-color-scheme: light)" srcset="https://raw.githubusercontent.com/FelixKimmerle/FeX/main/docs/examples/gaussian.png">
  <img alt="Gaussian integral" src="https://raw.githubusercontent.com/FelixKimmerle/FeX/main/docs/examples/gaussian.png" width="289">
</picture>

**Sinc limit:** `lim_(x->0) sin(x)/x = 1`

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/FelixKimmerle/FeX/main/docs/examples/limit_dark.png">
  <source media="(prefers-color-scheme: light)" srcset="https://raw.githubusercontent.com/FelixKimmerle/FeX/main/docs/examples/limit.png">
  <img alt="Sinc limit" src="https://raw.githubusercontent.com/FelixKimmerle/FeX/main/docs/examples/limit.png" width="250">
</picture>

**Matrix and cases:** `pmat(a, b; c, d) = cases(x, x >= 0; -x, x < 0)`

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/FelixKimmerle/FeX/main/docs/examples/matrix_cases_dark.png">
  <source media="(prefers-color-scheme: light)" srcset="https://raw.githubusercontent.com/FelixKimmerle/FeX/main/docs/examples/matrix_cases.png">
  <img alt="Matrix and cases" src="https://raw.githubusercontent.com/FelixKimmerle/FeX/main/docs/examples/matrix_cases.png" width="350">
</picture>

**Accents, blackboard bold, and cube root:** `hat(x) + vec(v) in bb(R)^3 + root(3, (a+b)/c)`

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/FelixKimmerle/FeX/main/docs/examples/misc_dark.png">
  <source media="(prefers-color-scheme: light)" srcset="https://raw.githubusercontent.com/FelixKimmerle/FeX/main/docs/examples/misc.png">
  <img alt="Accents, blackboard bold, and cube root" src="https://raw.githubusercontent.com/FelixKimmerle/FeX/main/docs/examples/misc.png" width="344">
</picture>

## Targets

- **`src/core/` (`fex_core`):** GPU-free parsers, OpenType `MATH` loader, layout engine, SVG export, and CPU rasterizer (`stb`).
- **`src/vulkan/` (`fex_vulkan`):** optional Vulkan 1.3 backend (dynamic rendering, `synchronization2`, pooled allocator, `R8_UNORM` glyph atlas, embedded SPIR-V).
- **`src/imgui/` (`fex_imgui`):** equations as Dear ImGui items, see [below](#dear-imgui).
- **`src/cli/` (`fex`):** CLI renderer, benchmark, and Helix-style REPL (editor code adapted from [term-calc](https://github.com/FelixKimmerle/term-calc)).
- **`examples/imgui/` (`fex_gui`):** SDL3 + Dear ImGui application that renders while you type.

## Build & Fonts

Requires a C++20 compiler, `git` (`stb`), and `curl` + `tar`/`unzip` (default font). The Vulkan backend needs `glslc` or `glslangValidator` to build; the loader is opened at run time, without it `fex` renders on the CPU. On Windows, build with `clang-cl` (`set CXX=clang-cl`).

```sh
c++ -std=c++20 -o nobcpp nobcpp.cpp   # once; self-rebuilds afterwards
./nobcpp release                      # build/release/fex
./nobcpp release --gui run fex_gui    # ImGui example
./nobcpp run tests                    # debug + unit & Vulkan validation tests
./nobcpp --no-vulkan run tests        # without Vulkan
./nobcpp --no-embed-font run tests    # omit ~578 KB embedded default font
```

- **Font precedence:** `--font <path.ttf>` (or `:font`) → `FEX_FONT` → embedded `DejaVuMathTeXGyre.ttf` → system `.ttf` search (Linux/macOS/Windows).
- **Default font license:** [DejaVu Fonts v2.37](https://github.com/dejavu-fonts/dejavu-fonts/releases/tag/version_2_37) `DejaVuMathTeXGyre.ttf` (Bitstream Vera / DejaVu public-domain / GUST Font License; full `LICENSE` in `build/_deps/src/`).

## CLI Usage

```sh
./build/release/fex 'x = (-b +- sqrt(b^2 - 4ac))/(2a)' -o quadratic.png
./build/release/fex 'sum_(k=1)^inf 1/k^2 = pi^2/6' --sizes 32,64,128 -o basel.png
./build/release/fex -l '\frac{-b \pm \sqrt{b^2 - 4ac}}{2a}' -o quadratic.svg
./build/release/fex --dark --transparent 'int_(-inf)^inf e^(-x^2) dx = sqrt(pi)' -o gaussian.png
./build/release/fex --bench 'x = (-b +- sqrt(b^2 - 4ac))/(2a)'
echo 'root(3, (a+b)/c)' | ./build/release/fex -o root.png
```

Run `./build/release/fex` on a TTY (or `-i`) for the Helix-style interactive REPL with live parse/size status, completion, history, and Braille previews (`:help` lists commands and keys):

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

## Syntax

Both parsers produce the same AST (cross-checked in [tests/main.cpp](tests/main.cpp)):

| Concept | FeX | LaTeX subset |
|---|---|---|
| Fraction / root | `(x+1)/(x-1)`, `frac(a, b)`, `sqrt(x)`, `root(3, x)` | `\frac{x+1}{x-1}`, `\sqrt{x}`, `\sqrt[3]{x}` |
| Scripts / binom | `x_i^2`, `x_(i+1)^(n-1)`, `e^-x`, `f''(x)`, `n!/k!`, `binom(n, k)` | `x_i^2`, `x_{i+1}^{n-1}`, `e^{-x}`, `f''(x)`, `\frac{n!}{k!}`, `\binom{n}{k}` |
| Big ops / limits | `sum_(k=1)^inf`, `int_(-inf)^inf`, `prod_(i=1)^n`, `lim_(x->0) sin(x)/x` | `\sum_{k=1}^{\infty}`, `\int_{-\infty}^{\infty}`, `\prod_{i=1}^{n}`, `\lim_{x \to 0} \frac{\sin(x)}{x}` |
| Relations / aliases | `<= >= != ~= == +- -+ -> <- => <=> \|->`, `inf`, `oo`, `del`, `grad`, `empty`, `cross`, `xor` | `\le \ge \neq \approx \equiv \pm \mp \to \leftarrow \Rightarrow \Leftrightarrow \mapsto`, ... |
| Delimiters | `(a/b)`, `[x]`, `abs(x)`, `norm(v)`, `\|\|v\|\|`, `floor(x)`, `ceil(y)`, `angle(u)` | `\left(...\right)`, `\left\|v\right\|`, `\left\lfloor x\right\rfloor`, ... |
| Accents / bars | `hat`, `widehat`, `bar`, `vec`, `tilde`, `dot`, `ddot`, `overline`, `underline`, `overbrace`, `underbrace`, `overset`, `underset` | matching `\cmd{...}` |
| Variants / text | `bf`, `bb`, `cal`, `frak`, `rm`, `mono`, `sans`, `"text"`, `txt("text")` | `\mathbf`, `\mathbb`, `\mathcal`, `\mathfrak`, `\mathrm`, `\mathtt`, `\mathsf`, `\text` |
| Matrices / grids | `pmat(a, b; c, d)`, `bmat`, `Bmat`, `vmat`, `Vmat`, `cases(...)`, `aligned(...)` | `\begin{pmatrix}...\end{pmatrix}`, `cases`, `aligned` |

- Multi-letter runs (e.g. `4ac`, `dx`) split into italic symbols; `/` and `_`/`^` strip one outer `(...)` layer.
- Non-limit operators followed by `(` (e.g. `sin(x)/x`) bind tightly as one numerator.

## Library (`nobcpp` & C++)

Add via `nob::Scope` in `nobcpp.cpp` (or `b.nobcpp(b.fetch("FeX", {.git = "..."}), {.targets = {"fex_core", "fex_vulkan"}})`):

```cpp
auto fex = add_fex(b.scope("../FeX"));
app->link(fex.core);
if (fex.vulkan)
{
    app->link(fex.vulkan);
}
```

```cpp
fex::MathFont font;
font.load_default();

fex::Arena arena;
auto parsed = fex::parse_fex("x = (-b +- sqrt(b^2 - 4ac))/(2a)", arena);
auto dl = fex::layout_equation(parsed.root, font);

std::string svg = fex::export_svg(dl, font);

fex::VulkanRenderer vk;
vk.init(font);
const float sizes[] = {32.0f, 64.0f, 128.0f};
auto textures = vk.render_size_levels(dl, sizes); // SHADER_READ_ONLY_OPTIMAL, zero readback
for (auto& t : textures)
{
    vk.destroy_texture(t);
}
```

GUI applications pass their own device as `VulkanConfig::external` and render inside of their frames: `vk.enqueue(dl)` returns a texture at once, `vk.record(command_buffer)` draws all new ones, without submitting or waiting.

### Dear ImGui

<img alt="fex_gui" src="https://raw.githubusercontent.com/FelixKimmerle/FeX/main/docs/examples/gui.png" width="800">

```cpp
app->link(add_fex_imgui(b.scope("../FeX"), fex, imgui)); // nobcpp.cpp, with your own ImGui target
```

```cpp
fex::ImGuiEquations math; // after ImGui_ImplVulkan_Init()
math.init({.vulkan = {instance, physical_device, device, queue, queue_family, vkGetInstanceProcAddr}});

math.equation("x = (-b +- sqrt(b^2 - 4ac))/(2a)"); // an item, like ImGui::Text()
math.text("The area is $A = pi r^2$ for a radius $r$.");

math.record(command_buffer); // every frame, before the render pass with the ImGui draw data
```

Needs ImGui 1.92 or newer. Without a Vulkan 1.3 device, or with another ImGui backend, the CPU rasterizer draws the equations. [examples/imgui/main.cpp](examples/imgui/main.cpp) is a complete application.

## Benchmarks

`./build/release/fex --bench` (RX 9070 XT / RADV, 64px, `DejaVuMathTeXGyre.ttf`, 1000 parse/layout, 100 raster):

| Equation | Parse | Layout | CPU raster | Vulkan offscreen (no readback) |
|---|---:|---:|---:|---:|
| `x = (-b +- sqrt(b^2 - 4ac))/(2a)` (`14` glyphs, `2` rules) | `2.81 us` | `1.33 us` | `481.17 us` | `62.60 us` |
| `sum_(k=1)^inf 1/k^2 = pi^2/6` (`12` glyphs, `2` rules) | `2.51 us` | `1.18 us` | `364.44 us` | `64.52 us` |

Format with `clang-format -i nobcpp.cpp fex_build.hpp tools/*.cpp src/*/*.hpp src/*/*.cpp examples/*/*.?pp tests/*.?pp tests/fuzz/*.cpp`.

## License

FeX is released under the [MIT License](LICENSE). The embedded default font has its own license, see above.
