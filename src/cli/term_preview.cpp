#include "term_preview.hpp"

#include "parse.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <unordered_set>

namespace fex::cli
{
namespace
{

void append_utf8(std::string& out, uint32_t cp)
{
    if (cp < 0x80u)
    {
        out.push_back(static_cast<char>(cp));
    }
    else if (cp < 0x800u)
    {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
    else if (cp < 0x10000u)
    {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

int pixel_contrast(const uint8_t* p, ColorRGBA bg)
{
    return std::abs(int(p[0]) - int(bg.r)) + std::abs(int(p[1]) - int(bg.g)) + std::abs(int(p[2]) - int(bg.b)) +
           std::abs(int(p[3]) - int(bg.a));
}

bool is_alpha(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool is_digit(char c)
{
    return c >= '0' && c <= '9';
}

bool is_op_char(char c)
{
    switch (c)
    {
    case '+':
    case '-':
    case '*':
    case '/':
    case '^':
    case '_':
    case '=':
    case '<':
    case '>':
    case '!':
    case '~':
    case '|':
    case '&':
    case ',':
    case ';':
    case ':':
    case '\'':
        return true;
    default:
        return false;
    }
}

const std::unordered_set<std::string_view>& func_set()
{
    static const std::unordered_set<std::string_view> s = []()
    {
        std::unordered_set<std::string_view> out;
        for (auto name : known_function_names())
        {
            out.insert(name);
        }
        return out;
    }();
    return s;
}

const std::unordered_set<std::string_view>& op_set()
{
    static const std::unordered_set<std::string_view> s = []()
    {
        std::unordered_set<std::string_view> out;
        for (auto name : known_operator_names())
        {
            out.insert(name);
        }
        return out;
    }();
    return s;
}

const std::unordered_set<std::string_view>& sym_set()
{
    static const std::unordered_set<std::string_view> s = []()
    {
        std::unordered_set<std::string_view> out;
        for (auto name : known_symbol_names())
        {
            out.insert(name);
        }
        out.insert("quad");
        out.insert("qquad");
        return out;
    }();
    return s;
}

} // namespace

std::string render_braille_preview(const ImageRGBA& img, ColorRGBA bg, int max_cols)
{
    if (img.width == 0 || img.height == 0 || img.pixels.size() < size_t(img.width) * size_t(img.height) * 4u)
    {
        return {};
    }

    constexpr int threshold = 110;

    // Find tight inked bounding box so we don't emit blank margins.
    uint32_t min_x = img.width;
    uint32_t min_y = img.height;
    uint32_t max_x = 0;
    uint32_t max_y = 0;
    bool any_ink = false;
    for (uint32_t y = 0; y < img.height; ++y)
    {
        for (uint32_t x = 0; x < img.width; ++x)
        {
            const uint8_t* p = &img.pixels[(size_t(y) * img.width + size_t(x)) * 4u];
            if (pixel_contrast(p, bg) >= threshold)
            {
                any_ink = true;
                min_x = std::min(min_x, x);
                min_y = std::min(min_y, y);
                max_x = std::max(max_x, x);
                max_y = std::max(max_y, y);
            }
        }
    }
    if (!any_ink)
    {
        return {};
    }

    const uint32_t crop_w = (max_x - min_x) + 1u;
    const uint32_t crop_h = (max_y - min_y) + 1u;

    const int safe_cols = std::max(10, max_cols);
    const int max_sub_w = safe_cols * 2;
    const float scale = crop_w > static_cast<uint32_t>(max_sub_w) ? float(max_sub_w) / float(crop_w) : 1.0f;

    const int out_sub_w = std::max(2, static_cast<int>(std::ceil(float(crop_w) * scale)));
    const int out_sub_h = std::max(4, static_cast<int>(std::ceil(float(crop_h) * scale)));
    const int cols = (out_sub_w + 1) / 2;
    const int rows = (out_sub_h + 3) / 4;

    auto sample_on = [&](int sx, int sy) -> bool
    {
        const float src_x0 = float(min_x) + float(sx) / scale;
        const float src_y0 = float(min_y) + float(sy) / scale;
        const float src_x1 = float(min_x) + float(sx + 1) / scale;
        const float src_y1 = float(min_y) + float(sy + 1) / scale;

        const uint32_t x0 =
            static_cast<uint32_t>(std::clamp(static_cast<int>(std::floor(src_x0)), 0, int(img.width) - 1));
        const uint32_t y0 =
            static_cast<uint32_t>(std::clamp(static_cast<int>(std::floor(src_y0)), 0, int(img.height) - 1));
        const uint32_t x1 =
            static_cast<uint32_t>(std::clamp(static_cast<int>(std::ceil(src_x1)), int(x0) + 1, int(img.width)));
        const uint32_t y1 =
            static_cast<uint32_t>(std::clamp(static_cast<int>(std::ceil(src_y1)), int(y0) + 1, int(img.height)));

        int max_c = 0;
        for (uint32_t y = y0; y < y1; ++y)
        {
            for (uint32_t x = x0; x < x1; ++x)
            {
                const uint8_t* p = &img.pixels[(size_t(y) * img.width + size_t(x)) * 4u];
                const int c = pixel_contrast(p, bg);
                if (c > max_c)
                {
                    max_c = c;
                }
            }
        }
        return max_c >= threshold;
    };

    // Braille dot bit layout:
    //   col0: row0=0x01, row1=0x02, row2=0x04, row3=0x40
    //   col1: row0=0x08, row1=0x10, row2=0x20, row3=0x80
    constexpr uint8_t kDots[4][2] = {
        {0x01u, 0x08u},
        {0x02u, 0x10u},
        {0x04u, 0x20u},
        {0x40u, 0x80u},
    };

    std::string out;
    out.reserve(static_cast<size_t>(rows) * (static_cast<size_t>(cols) * 3u + 1u));
    for (int r = 0; r < rows; ++r)
    {
        std::string row_str;
        int last_non_blank = -1;
        for (int c = 0; c < cols; ++c)
        {
            uint8_t mask = 0;
            for (int dy = 0; dy < 4; ++dy)
            {
                for (int dx = 0; dx < 2; ++dx)
                {
                    const int sx = c * 2 + dx;
                    const int sy = r * 4 + dy;
                    if (sx < out_sub_w && sy < out_sub_h && sample_on(sx, sy))
                    {
                        mask |= kDots[dy][dx];
                    }
                }
            }
            if (mask != 0)
            {
                last_non_blank = c;
            }
            append_utf8(row_str, 0x2800u + static_cast<uint32_t>(mask));
        }
        if (last_non_blank >= 0)
        {
            const size_t keep_bytes = static_cast<size_t>(last_non_blank + 1) * 3u;
            row_str.resize(keep_bytes);
            out += row_str;
        }
        out.push_back('\n');
    }
    return out;
}

std::vector<std::string> highlight_equation(const std::string& line, bool latex_mode)
{
    std::vector<std::string> colors(line.size());
    if (line.empty())
    {
        return colors;
    }

    auto paint = [&](size_t b, size_t e, const char* sgr)
    {
        for (size_t i = b; i < e && i < colors.size(); ++i)
        {
            colors[i] = sgr;
        }
    };

    if (line[0] == ':')
    {
        size_t end = line.find(' ');
        if (end == std::string::npos)
        {
            end = line.size();
        }
        paint(0, end, "1;36");
        return colors;
    }

    const auto& funcs = func_set();
    const auto& ops = op_set();
    const auto& syms = sym_set();

    size_t i = 0;
    while (i < line.size())
    {
        const char c = line[i];
        if (c == '"')
        {
            const size_t start = i++;
            while (i < line.size() && line[i] != '"')
            {
                if (line[i] == '\\' && i + 1 < line.size())
                {
                    i += 2;
                }
                else
                {
                    ++i;
                }
            }
            if (i < line.size())
            {
                ++i;
            }
            paint(start, i, "32");
            continue;
        }
        if (is_digit(c))
        {
            const size_t start = i++;
            while (i < line.size() && (is_digit(line[i]) || line[i] == '.'))
            {
                ++i;
            }
            paint(start, i, "36");
            continue;
        }
        if (latex_mode && c == '\\')
        {
            const size_t start = i++;
            if (i < line.size() && is_alpha(line[i]))
            {
                while (i < line.size() && is_alpha(line[i]))
                {
                    ++i;
                }
            }
            else if (i < line.size())
            {
                ++i;
            }
            const std::string_view cmd(line.data() + start + 1, i - start - 1);
            if (syms.contains(cmd))
            {
                paint(start, i, "35");
            }
            else
            {
                paint(start, i, "34");
            }
            continue;
        }
        if (is_alpha(c))
        {
            const size_t start = i++;
            while (i < line.size() && is_alpha(line[i]))
            {
                ++i;
            }
            if (!latex_mode)
            {
                const std::string_view word(line.data() + start, i - start);
                if (funcs.contains(word) || ops.contains(word))
                {
                    paint(start, i, "34");
                }
                else if (syms.contains(word))
                {
                    paint(start, i, "35");
                }
            }
            continue;
        }
        if (is_op_char(c))
        {
            paint(i, i + 1, "33");
            ++i;
            continue;
        }
        ++i;
    }

    return colors;
}

std::vector<std::string> complete_equation(const std::string& prefix, bool latex_mode)
{
    std::vector<std::string> out;
    std::unordered_set<std::string> seen;

    auto add_if_match = [&](std::string cand)
    {
        if (cand.starts_with(prefix) && seen.insert(cand).second)
        {
            out.push_back(std::move(cand));
        }
    };

    if (latex_mode)
    {
        const bool has_slash = !prefix.empty() && prefix[0] == '\\';
        const std::string p = has_slash ? prefix : ("\\" + prefix);
        auto add_latex = [&](std::string_view name)
        {
            std::string full = "\\" + std::string(name);
            if (full.starts_with(p) && seen.insert(full).second)
            {
                out.push_back(has_slash ? std::move(full) : std::string(name));
            }
        };
        for (auto s : known_symbol_names())
        {
            add_latex(s);
        }
        for (auto o : known_operator_names())
        {
            add_latex(o);
        }
        const char* const extra[] = {
            "frac",   "dfrac",    "tfrac",     "binom",        "sqrt",       "left",    "right",     "begin",
            "end",    "text",     "mathrm",    "mathbf",       "mathbb",     "mathcal", "mathfrak",  "mathtt",
            "mathsf", "hat",      "widehat",   "bar",          "vec",        "tilde",   "widetilde", "dot",
            "ddot",   "overline", "underline", "overbrace",    "underbrace", "overset", "underset",  "quad",
            "qquad",  "limits",   "nolimits",  "operatorname",
        };
        for (const char* e : extra)
        {
            add_latex(e);
        }
    }
    else
    {
        for (auto f : known_function_names())
        {
            add_if_match(std::string(f));
        }
        for (auto o : known_operator_names())
        {
            add_if_match(std::string(o));
        }
        for (auto s : known_symbol_names())
        {
            add_if_match(std::string(s));
        }
        add_if_match("quad");
        add_if_match("qquad");
    }

    std::sort(out.begin(), out.end());
    return out;
}

bool is_callable_name(const std::string& name, bool latex_mode)
{
    if (latex_mode)
    {
        return false;
    }
    return func_set().contains(name);
}

} // namespace fex::cli
