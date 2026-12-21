// Equations as Dear ImGui items. Needs Dear ImGui 1.92 or newer; examples/imgui is a complete application.
//
//     fex::ImGuiEquations math;                                 // after ImGui_ImplVulkan_Init()
//     math.init({.vulkan = {instance, physical_device, device, queue, queue_family, vkGetInstanceProcAddr}});
//
//     math.equation("x = (-b +- sqrt(b^2 - 4ac))/(2a)");        // anywhere between NewFrame() and Render()
//     math.text("The area is $A = pi r^2$ for a radius $r$.");
//
//     math.record(command_buffer);                              // every frame, before the render pass that
//     ImGui_ImplVulkan_RenderDrawData(..., command_buffer);     // draws the ImGui data
//
//     math.shutdown();                                          // GPU idle, after ImGui_ImplVulkan_Shutdown(),
//     ImGui::DestroyContext();                                  // before DestroyContext()
//
// With Vulkan 1.3 the equations are rendered on the GPU into textures ImGui samples directly. On an older
// device, or with another ImGui backend, the CPU rasterizer draws them and ImGui uploads the pixels.
#pragma once

#include "ast.hpp"
#include "font.hpp"

#ifdef FEX_IMGUI_VULKAN
#include "vk_renderer.hpp"
#endif

#include <imgui.h>

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>

namespace fex
{

struct ImGuiEquationsConfig
{
#ifdef FEX_IMGUI_VULKAN
    ExternalVulkanDevice vulkan{}; // left empty: CPU rasterizer
    uint32_t frames_in_flight = 2; // frames the application has on the GPU at once
#endif
    const MathFont* font = nullptr; // null: MathFont::load_default(). Must outlive the ImGuiEquations.
    int keep_frames = 120;          // cached equations are freed when not used for this many frames
};

struct ImGuiEquationStyle
{
    bool latex = false;                        // source is LaTeX instead of FeX syntax
    MathStyle math_style = MathStyle::Display; // text() always uses MathStyle::Text
    float size = 0.0f;                         // em size in ImGui units; 0: matches the current ImGui font
    ImU32 color = 0;                           // 0: ImGuiCol_Text
};

// An equation in the cache, in ImGui units. Draw `texture` tinted with the ink color.
struct ImGuiEquation
{
    bool ok = false;
    std::string error;
    size_t error_offset = 0; // into the source
    ImTextureRef texture{};
    ImVec2 size{};
    float baseline = 0.0f; // from the top
};

class ImGuiEquations
{
  public:
    ImGuiEquations();
    ~ImGuiEquations();
    ImGuiEquations(const ImGuiEquations&) = delete;
    ImGuiEquations& operator=(const ImGuiEquations&) = delete;

    // False only if there is no usable math font. Check uses_vulkan() / fallback_reason() for the backend.
    bool init(const ImGuiEquationsConfig& cfg = {}, std::string* err = nullptr);
    void shutdown();

    // Adds an item like ImGui::Text(), its baseline aligned with text on the same line. A source that
    // does not parse is shown in red with the message as tooltip, and returns false.
    bool equation(std::string_view source, const ImGuiEquationStyle& style = {});

    // Word-wrapped text with $equations$ in between, "\$" is a dollar sign.
    void text(std::string_view text, const ImGuiEquationStyle& style = {});

    // For custom drawing: the equation without adding an item. Valid until the next frame.
    const ImGuiEquation& get(std::string_view source, const ImGuiEquationStyle& style = {});

#ifdef FEX_IMGUI_VULKAN
    // Renders the equations that are new in this frame. Outside of a render pass, once per frame.
    void record(VkCommandBuffer cmd);
#endif

    bool uses_vulkan() const;
    const std::string& fallback_reason() const; // why Vulkan is not used, empty if it is
    size_t cached_count() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace fex
