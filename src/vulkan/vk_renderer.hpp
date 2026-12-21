// Zero-copy Vulkan 1.3 offscreen texture generator and direct command-buffer renderer.
#pragma once

#include "font.hpp"
#include "layout.hpp"
#include "render.hpp"

#include <vulkan/vulkan.h>

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace fex
{

// Handles of the host application's device, so that it can sample the textures without any copy.
// The device needs Vulkan 1.3 with the features dynamicRendering and synchronization2 enabled.
struct ExternalVulkanDevice
{
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice physical_device = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue graphics_queue = VK_NULL_HANDLE;
    uint32_t graphics_queue_family = 0;
    PFN_vkGetInstanceProcAddr get_instance_proc_addr = nullptr; // null: opens the system's Vulkan loader
};

struct VulkanConfig
{
    ExternalVulkanDevice external{}; // left empty: the renderer creates its own device
    uint32_t frames_in_flight = 1;   // only for record(): frames the host has on the GPU at once
    bool enable_validation = false;  // own device only
    bool prefer_cpu_device = false;  // own device only
    uint32_t glyph_atlas_size = 2048;
    uint32_t memory_block_mb = 16;
};

// GPU-resident equation texture (R8G8B8A8_UNORM, layout SHADER_READ_ONLY_OPTIMAL).
struct EquationTexture
{
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;      // colors as rendered, premultiplied alpha
    VkImageView mask_view = VK_NULL_HANDLE; // white with straight alpha: tint it when sampling (Dear ImGui)
    uint32_t width = 0;
    uint32_t height = 0;
    float baseline_y_px = 0.0f;
    float font_size_px = 0.0f;
    uint64_t internal_handle = 0;

    explicit operator bool() const
    {
        return image != VK_NULL_HANDLE;
    }
};

// `font` must outlive the renderer. Not thread safe.
class VulkanRenderer
{
  public:
    VulkanRenderer();
    ~VulkanRenderer();

    VulkanRenderer(const VulkanRenderer&) = delete;
    VulkanRenderer& operator=(const VulkanRenderer&) = delete;

    bool init(const MathFont& font, const VulkanConfig& cfg = {}, std::string* err = nullptr);
    void shutdown();

    bool is_initialized() const;

    // Immediate mode (tools, tests): submits to the queue and waits for the GPU.
    // Returns an empty texture / vector if the equation is too large.
    EquationTexture render_to_texture(const DrawList& dl, const RenderOptions& opt = {});
    std::vector<EquationTexture> render_size_levels(const DrawList& dl, std::span<const float> font_sizes_px,
                                                    const RenderOptions& base_opt = {});

    // Frame mode (GUI applications): enqueue() returns a texture that may be used in this frame's draw
    // data right away, record() writes the rendering of all enqueued textures into the host's command
    // buffer. Never submits or waits. Call record() once per frame, also when nothing is enqueued, outside
    // of a render pass and before the commands that sample the textures.
    EquationTexture enqueue(DrawList dl, const RenderOptions& opt = {});
    void record(VkCommandBuffer cmd);

    // Frees the texture at once: the GPU must be done with it.
    void destroy_texture(EquationTexture& tex);

    // Opt-in readback (CLI / tests only).
    ImageRGBA readback_rgba(const EquationTexture& tex);

    std::string device_name() const;
    uint32_t validation_error_count() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace fex
