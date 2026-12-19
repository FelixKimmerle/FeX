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

// Optional caller-owned Vulkan handles for zero-copy integration inside a host GUI application.
struct ExternalVulkanDevice
{
    VkPhysicalDevice physical_device = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue graphics_queue = VK_NULL_HANDLE;
    uint32_t graphics_queue_family = 0;
};

struct VulkanConfig
{
    ExternalVulkanDevice external{};
    bool enable_validation = false;
    bool prefer_cpu_device = false;
    uint32_t glyph_atlas_size = 2048;
    uint32_t memory_block_mb = 16;
};

// GPU-resident equation texture (layout: VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL).
struct EquationTexture
{
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    uint32_t width = 0;
    uint32_t height = 0;
    float baseline_y_px = 0.0f;
    float font_size_px = 0.0f;
    uint64_t internal_handle = 0;
};

struct DirectDrawTarget
{
    VkImageView color_view = VK_NULL_HANDLE;
    uint32_t target_width = 0;
    uint32_t target_height = 0;
    float offset_x_px = 0.0f;
    float offset_y_px = 0.0f;
    bool begin_end_rendering = false;
    bool clear_target = false;
    RenderOptions options{};
};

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

    // Zero-copy GUI mode: prepare missing glyph uploads into `cmd` before beginning rendering,
    // then record instanced glyph + rule draws directly into the caller's command buffer.
    void prepare_glyphs(VkCommandBuffer cmd, const DrawList& dl, float font_size_px);
    void record_draw(VkCommandBuffer cmd, const DrawList& dl, const DirectDrawTarget& target);

    // Zero-copy offscreen texture generation (GPU-resident, no CPU readback).
    EquationTexture render_to_texture(const DrawList& dl, const RenderOptions& opt = {});
    std::vector<EquationTexture> render_size_levels(const DrawList& dl, std::span<const float> font_sizes_px,
                                                    const RenderOptions& base_opt = {});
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
