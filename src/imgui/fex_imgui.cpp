#include "fex_imgui.hpp"

#include "arena.hpp"
#include "layout.hpp"
#include "parse.hpp"
#include "render.hpp"

#include <imgui_internal.h>
#ifdef FEX_IMGUI_VULKAN
#include <imgui_impl_vulkan.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fex
{
namespace
{

// ImGui font sizes span ascent + descent, which is more than one em. This matches the letter size of common fonts.
constexpr float kEmPerFontSize = 0.88f;
constexpr float kPaddingPx = 2.0f; // room for antialiasing and italic overhang
constexpr float kMaxTexturePx = 8192.0f;
constexpr ColorRGBA kWhite = {0xFF, 0xFF, 0xFF, 0xFF};
constexpr ColorRGBA kTransparent = {0x00, 0x00, 0x00, 0x00};
constexpr ImU32 kErrorColor = IM_COL32(235, 80, 80, 255);

struct CachedEquation
{
    ImGuiEquation eq;
    int last_used = 0;
    ImTextureData* pixels = nullptr; // CPU path
#ifdef FEX_IMGUI_VULKAN
    EquationTexture texture{};
    VkDescriptorSet descriptor = VK_NULL_HANDLE;
#endif
};

// One word or equation of a text() line.
struct TextPiece
{
    std::string_view text;
    const ImGuiEquation* eq = nullptr; // null: plain text
    float width = 0.0f;
    float ascent = 0.0f;
    float descent = 0.0f;
    float space_before = 0.0f;
    bool line_break_before = false;
};

float pixels_per_unit()
{
    const ImGuiWindow* window = ImGui::GetCurrentWindowRead();
    const ImGuiViewport* viewport = window ? window->Viewport : ImGui::GetMainViewport();
    return viewport && viewport->FramebufferScale.x > 0.0f ? viewport->FramebufferScale.x : 1.0f;
}

// Textures are drawn 1:1, so their corner has to lie on a pixel.
ImVec2 snap_to_pixel(ImVec2 pos)
{
    const float scale = pixels_per_unit();
    return {std::round(pos.x * scale) / scale, std::round(pos.y * scale) / scale};
}

void draw(const ImGuiEquation& eq, ImVec2 pos, ImU32 color)
{
    pos = snap_to_pixel(pos);
    ImGui::GetWindowDrawList()->AddImage(eq.texture, pos, {pos.x + eq.size.x, pos.y + eq.size.y}, {0, 0}, {1, 1},
                                         color);
}

ImU32 ink_color(const ImGuiEquationStyle& style)
{
    return style.color != 0 ? style.color : ImGui::GetColorU32(ImGuiCol_Text);
}

} // namespace

struct ImGuiEquations::Impl
{
    ImGuiEquationsConfig cfg;
    MathFont own_font;
    const MathFont* font = nullptr;
    std::string fallback_reason;
    Arena arena;
    std::unordered_map<std::string, CachedEquation> cache;
    std::vector<ImTextureData*> dying; // CPU textures the ImGui backend has not destroyed yet
    std::string key;                   // reused to avoid an allocation per lookup
    int frame = 0;                     // Vulkan: recorded frames, CPU: ImGui's frame count
#ifdef FEX_IMGUI_VULKAN
    VulkanRenderer renderer;
#endif

    bool uses_vulkan() const
    {
#ifdef FEX_IMGUI_VULKAN
        return renderer.is_initialized();
#else
        return false;
#endif
    }

    void build(CachedEquation& entry, std::string_view source, const ImGuiEquationStyle& style, float em_px,
               float scale)
    {
        ImGuiEquation& eq = entry.eq;
        arena.reset();
        const ParseResult parsed = style.latex ? parse_latex(source, arena) : parse_fex(source, arena);
        if (!parsed.ok)
        {
            eq.error = parsed.error_message;
            eq.error_offset = parsed.error_offset;
            return;
        }

        LayoutOptions layout;
        layout.base_style = style.math_style;
        DrawList dl = layout_equation(parsed.root, *font, layout);
        RenderOptions opt;
        opt.font_size_px = em_px;
        opt.padding_px = kPaddingPx;
        opt.fg = kWhite; // tinted by ImGui, so that one texture serves all colors
        opt.bg = kTransparent;
        if (std::max(dl.width, dl.ascent + dl.descent) * em_px + 2.0f * kPaddingPx > kMaxTexturePx)
        {
            eq.error = "equation is too large";
            return;
        }

        const TargetMetricsPx metrics = compute_target_metrics(dl, opt);
        eq.size = {static_cast<float>(metrics.width) / scale, static_cast<float>(metrics.height) / scale};
        eq.baseline = metrics.baseline_y_px / scale;
#ifdef FEX_IMGUI_VULKAN
        if (uses_vulkan())
        {
            entry.texture = renderer.enqueue(std::move(dl), opt);
            if (entry.texture)
            {
                entry.descriptor =
                    ImGui_ImplVulkan_AddTexture(entry.texture.mask_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                eq.texture = ImTextureRef((ImTextureID)entry.descriptor);
            }
            eq.ok = entry.descriptor != VK_NULL_HANDLE;
            eq.error = eq.ok ? "" : "out of GPU memory";
            return;
        }
#endif
        create_pixels(entry, rasterize_cpu(dl, *font, opt));
    }

    static void create_pixels(CachedEquation& entry, const ImageRGBA& img)
    {
        if ((ImGui::GetIO().BackendFlags & ImGuiBackendFlags_RendererHasTextures) == 0)
        {
            entry.eq.error = "the ImGui renderer backend does not support ImGuiBackendFlags_RendererHasTextures";
            return;
        }
        ImTextureData* tex = IM_NEW(ImTextureData)();
        tex->Create(ImTextureFormat_RGBA32, static_cast<int>(img.width), static_cast<int>(img.height));
        for (size_t i = 0; i < img.pixels.size(); i += 4)
        {
            // White also where nothing is drawn: the texture filter must not mix in black.
            tex->Pixels[i + 0] = tex->Pixels[i + 1] = tex->Pixels[i + 2] = 0xFF;
            tex->Pixels[i + 3] = img.pixels[i + 3];
        }
        ImGui::RegisterUserTexture(tex);
        entry.pixels = tex;
        entry.eq.texture = tex->GetTexRef();
        entry.eq.ok = true;
    }

    // The GPU must be done with the texture.
    void release(CachedEquation& entry, bool backend_alive)
    {
        if (entry.pixels)
        {
            entry.pixels->WantDestroyNextFrame = true;
            dying.push_back(entry.pixels);
        }
#ifdef FEX_IMGUI_VULKAN
        if (entry.descriptor != VK_NULL_HANDLE && backend_alive)
        {
            ImGui_ImplVulkan_RemoveTexture(entry.descriptor);
        }
        renderer.destroy_texture(entry.texture);
#else
        (void)backend_alive;
#endif
    }

    void delete_dying(bool all)
    {
        std::erase_if(dying,
                      [&](ImTextureData* tex)
                      {
                          if (!all && tex->Status != ImTextureStatus_Destroyed)
                          {
                              return false;
                          }
                          ImGui::UnregisterUserTexture(tex);
                          IM_DELETE(tex);
                          return true;
                      });
    }

    void free_unused()
    {
#ifdef FEX_IMGUI_VULKAN
        const int keep = std::max(cfg.keep_frames, static_cast<int>(cfg.frames_in_flight) + 1);
#else
        const int keep = std::max(cfg.keep_frames, 1);
#endif
        std::erase_if(cache,
                      [&](auto& item)
                      {
                          const bool unused = item.second.last_used + keep < frame;
                          if (unused)
                          {
                              release(item.second, /*backend_alive=*/true);
                          }
                          return unused;
                      });
        delete_dying(/*all=*/false);
    }

    // Splits `text` at spaces, line breaks and $equations$. Pieces without a space in between stay together.
    std::vector<TextPiece> split_text(std::string_view text, const ImGuiEquationStyle& style, ImGuiEquations& math)
    {
        const float font_ascent = ImGui::GetFontBaked()->Ascent;
        const float font_descent = ImGui::GetFontSize() - font_ascent;
        const float space = ImGui::CalcTextSize(" ").x;
        ImGuiEquationStyle inline_style = style;
        inline_style.math_style = MathStyle::Text;

        std::vector<TextPiece> pieces;
        float pending_space = 0.0f;
        bool pending_break = false;
        auto add = [&](std::string_view part, bool is_math)
        {
            TextPiece p;
            p.text = part;
            p.eq = is_math ? &math.get(part, inline_style) : nullptr;
            const bool drawable = p.eq && p.eq->ok;
            p.width = drawable ? p.eq->size.x : ImGui::CalcTextSize(part.data(), part.data() + part.size()).x;
            p.ascent = drawable ? p.eq->baseline : font_ascent;
            p.descent = drawable ? p.eq->size.y - p.eq->baseline : font_descent;
            p.space_before = std::exchange(pending_space, 0.0f);
            p.line_break_before = std::exchange(pending_break, false);
            pieces.push_back(p);
        };

        size_t i = 0;
        while (i < text.size())
        {
            const char c = text[i];
            if (c == ' ' || c == '\n')
            {
                pending_space += c == ' ' ? space : 0.0f;
                if (c == '\n')
                {
                    if (pending_break)
                    {
                        add({}, false); // an empty line
                    }
                    pending_break = true;
                }
                ++i;
                continue;
            }
            const size_t closing = c == '$' ? text.find('$', i + 1) : std::string_view::npos;
            if (closing != std::string_view::npos)
            {
                add(text.substr(i + 1, closing - i - 1), true);
                i = closing + 1;
                continue;
            }
            const bool escaped = c == '\\' && i + 1 < text.size() && text[i + 1] == '$';
            const size_t start = escaped ? i + 1 : i;
            size_t end = start + 1;
            while (end < text.size() && std::strchr(" \n$\\", text[end]) == nullptr)
            {
                ++end;
            }
            add(text.substr(start, end - start), false);
            i = end;
        }
        return pieces;
    }

    void draw_text_line(const TextPiece* first, const TextPiece* last, ImU32 color)
    {
        ImVec2 size{0.0f, 0.0f};
        float ascent = 0.0f;
        float descent = 0.0f;
        for (const TextPiece* p = first; p != last; ++p)
        {
            size.x += (p == first ? 0.0f : p->space_before) + p->width;
            ascent = std::max(ascent, p->ascent);
            descent = std::max(descent, p->descent);
        }
        size.y = ascent + descent;

        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const ImRect bounds(pos, {pos.x + size.x, pos.y + size.y});
        ImGui::ItemSize(size, 0.0f);
        if (!ImGui::ItemAdd(bounds, 0))
        {
            return;
        }
        const float font_ascent = ImGui::GetFontBaked()->Ascent;
        float x = pos.x;
        for (const TextPiece* p = first; p != last; ++p)
        {
            x += p == first ? 0.0f : p->space_before;
            if (p->eq && p->eq->ok)
            {
                draw(*p->eq, {x, pos.y + ascent - p->ascent}, color);
            }
            else if (!p->text.empty())
            {
                ImGui::GetWindowDrawList()->AddText({x, pos.y + ascent - font_ascent}, p->eq ? kErrorColor : color,
                                                    p->text.data(), p->text.data() + p->text.size());
            }
            x += p->width;
        }
    }
};

ImGuiEquations::ImGuiEquations() : impl_(std::make_unique<Impl>())
{
}

ImGuiEquations::~ImGuiEquations()
{
    shutdown();
}

bool ImGuiEquations::init(const ImGuiEquationsConfig& cfg, std::string* err)
{
    shutdown();
    impl_->cfg = cfg;
    impl_->font = cfg.font;
    if (!impl_->font)
    {
        if (!impl_->own_font.load_default(err))
        {
            return false;
        }
        impl_->font = &impl_->own_font;
    }
#ifdef FEX_IMGUI_VULKAN
    if (cfg.vulkan.device != VK_NULL_HANDLE)
    {
        VulkanConfig vulkan;
        vulkan.external = cfg.vulkan;
        vulkan.frames_in_flight = cfg.frames_in_flight;
        impl_->renderer.init(*impl_->font, vulkan, &impl_->fallback_reason);
        return true;
    }
#endif
    impl_->fallback_reason = "no Vulkan device given";
    return true;
}

void ImGuiEquations::shutdown()
{
    if (ImGui::GetCurrentContext())
    {
        for (auto& [key, entry] : impl_->cache)
        {
            impl_->release(entry, /*backend_alive=*/false);
        }
        impl_->delete_dying(/*all=*/true);
    }
    impl_ = std::make_unique<Impl>();
}

const ImGuiEquation& ImGuiEquations::get(std::string_view source, const ImGuiEquationStyle& style)
{
    Impl& d = *impl_;
    if (!d.uses_vulkan() && d.frame != ImGui::GetFrameCount())
    {
        d.frame = ImGui::GetFrameCount();
        d.free_unused();
    }

    const float scale = pixels_per_unit();
    const float em = style.size > 0.0f ? style.size : ImGui::GetFontSize() * kEmPerFontSize;
    const float em_px = std::max(1.0f, em * scale);

    d.key.assign(source);
    d.key.push_back(style.latex ? 'L' : 'F');
    d.key.push_back(static_cast<char>('0' + static_cast<int>(style.math_style)));
    d.key.append(reinterpret_cast<const char*>(&em_px), sizeof(em_px));
    d.key.append(reinterpret_cast<const char*>(&scale), sizeof(scale));
    const auto [it, is_new] = d.cache.try_emplace(d.key);
    it->second.last_used = d.frame;
    if (is_new)
    {
        if (d.font)
        {
            d.build(it->second, source, style, em_px, scale);
        }
        else
        {
            it->second.eq.error = "ImGuiEquations::init() was not called";
        }
    }
    return it->second.eq;
}

bool ImGuiEquations::equation(std::string_view source, const ImGuiEquationStyle& style)
{
    const ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems)
    {
        return true;
    }
    const ImGuiEquation& eq = get(source, style);
    if (!eq.ok)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, kErrorColor);
        ImGui::TextUnformatted(source.data(), source.data() + source.size());
        ImGui::PopStyleColor();
        ImGui::SetItemTooltip("%s", eq.error.c_str());
        return false;
    }

    // ImGui aligns items by the top of their text, which here is a line of text on the same baseline.
    const float text_top = std::max(0.0f, eq.baseline - ImGui::GetFontBaked()->Ascent);
    ImVec2 pos = window->DC.CursorPos;
    pos.y += std::max(0.0f, window->DC.CurrLineTextBaseOffset - text_top);
    ImGui::ItemSize(eq.size, text_top);
    if (ImGui::ItemAdd(ImRect(pos, {pos.x + eq.size.x, pos.y + eq.size.y}), 0))
    {
        draw(eq, pos, ink_color(style));
    }
    return true;
}

void ImGuiEquations::text(std::string_view text, const ImGuiEquationStyle& style)
{
    if (ImGui::GetCurrentWindow()->SkipItems)
    {
        return;
    }
    const std::vector<TextPiece> pieces = impl_->split_text(text, style, *this);
    const float wrap_width = ImGui::GetContentRegionAvail().x;
    const ImU32 color = ink_color(style);

    ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, 0.0f);
    const TextPiece* const end = pieces.data() + pieces.size();
    const TextPiece* line = pieces.data();
    float line_width = 0.0f;
    const TextPiece* word = line;
    while (word != end)
    {
        // A word ends at the next piece that has a space or a line break before it.
        const TextPiece* word_end = word + 1;
        float word_width = word->width;
        while (word_end != end && word_end->space_before == 0.0f && !word_end->line_break_before)
        {
            word_width += word_end->width;
            ++word_end;
        }
        if (word != line && (word->line_break_before || line_width + word->space_before + word_width > wrap_width))
        {
            impl_->draw_text_line(line, word, color);
            line = word;
            line_width = 0.0f;
        }
        line_width += (word == line ? 0.0f : word->space_before) + word_width;
        word = word_end;
    }
    ImGui::PopStyleVar();
    if (line != end)
    {
        impl_->draw_text_line(line, end, color); // with the usual spacing below
    }
}

#ifdef FEX_IMGUI_VULKAN
void ImGuiEquations::record(VkCommandBuffer cmd)
{
    if (impl_->uses_vulkan())
    {
        impl_->renderer.record(cmd);
        ++impl_->frame;
        impl_->free_unused();
    }
}
#endif

bool ImGuiEquations::uses_vulkan() const
{
    return impl_->uses_vulkan();
}

const std::string& ImGuiEquations::fallback_reason() const
{
    return impl_->fallback_reason;
}

size_t ImGuiEquations::cached_count() const
{
    return impl_->cache.size();
}

} // namespace fex
