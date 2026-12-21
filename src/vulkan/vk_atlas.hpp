// Shelf-packed R8_UNORM GPU glyph atlas backed by lazy stb_truetype rasterization.
#pragma once

#include "font.hpp"
#include "layout.hpp"
#include "vk_memory.hpp"

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace fex::vk_detail
{

struct AtlasEntry
{
    float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f;
    int ix0 = 0, iy0 = 0;
    int width = 0, height = 0;
    bool empty = false;
};

struct GlyphKey
{
    uint32_t glyph_id = 0;
    uint32_t quantized_px_x4 = 0; // round(font_size_px * scale * 4)

    bool operator==(const GlyphKey& o) const
    {
        return glyph_id == o.glyph_id && quantized_px_x4 == o.quantized_px_x4;
    }
};

struct GlyphKeyHash
{
    size_t operator()(const GlyphKey& k) const noexcept
    {
        return (static_cast<size_t>(k.glyph_id) * 0x9E3779B97F4A7C15ull) ^ static_cast<size_t>(k.quantized_px_x4);
    }
};

// Glyph pixels wait in a host-visible staging buffer with one region per frame in flight.
class GlyphAtlas
{
  public:
    bool init(DeviceMemoryPool& pool, const MathFont* font, uint32_t atlas_size, uint32_t frame_slots);
    void shutdown(DeviceMemoryPool& pool);

    VkImageView view() const
    {
        return view_;
    }
    VkSampler sampler() const
    {
        return sampler_;
    }

    // Ensures every glyph in `dl` at `font_size_px` is resident in the GPU atlas and records the
    // needed layout transitions and copies into `cmd`. False when the atlas or the staging region is full.
    bool prepare_glyphs(const VulkanFunctions& vk, VkCommandBuffer cmd, const DrawList& dl, float font_size_px);

    // Forgets all glyphs. Safe while earlier submissions still sample the atlas: the next upload waits for them.
    void clear();

    // Starts writing to the staging region of `slot`, which the GPU must be done with.
    void select_slot(uint32_t slot)
    {
        slot_ = slot;
        staging_cursor_ = 0;
    }
    VkDeviceSize staging_cursor() const
    {
        return staging_cursor_;
    }
    void rewind_staging(VkDeviceSize cursor)
    {
        staging_cursor_ = cursor;
    }

    const AtlasEntry* find(uint32_t glyph_id, float px_size) const;

    static uint32_t quantize_px(float px_size);

  private:
    bool pack_rect(int w, int h, int& out_x, int& out_y);

    const MathFont* font_ = nullptr;
    uint32_t atlas_size_ = 2048;
    VkImage image_ = VK_NULL_HANDLE;
    VkImageView view_ = VK_NULL_HANDLE;
    VkSampler sampler_ = VK_NULL_HANDLE;
    MemoryAllocation image_mem_{};
    bool layout_ready_ = false;

    VkBuffer staging_buf_ = VK_NULL_HANDLE;
    MemoryAllocation staging_mem_{};
    uint8_t* staging_ptr_ = nullptr;
    VkDeviceSize staging_slot_size_ = 0;
    VkDeviceSize staging_cursor_ = 0; // relative to the slot's region
    uint32_t slot_ = 0;

    int shelf_x_ = 1;
    int shelf_y_ = 1;
    int shelf_h_ = 0;

    std::unordered_map<GlyphKey, AtlasEntry, GlyphKeyHash> entries_;
};

} // namespace fex::vk_detail
