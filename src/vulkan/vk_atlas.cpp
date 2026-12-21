#include "vk_atlas.hpp"

#include <stb_truetype.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace fex::vk_detail
{

uint32_t GlyphAtlas::quantize_px(float px_size)
{
    // The clamp only guards the integer conversion: glyphs that large do not fit the atlas anyway.
    const float clamped = std::clamp(px_size, 1.0f, 8192.0f);
    return static_cast<uint32_t>(std::lround(clamped * 4.0f));
}

bool GlyphAtlas::init(DeviceMemoryPool& pool, const MathFont* font, uint32_t atlas_size, uint32_t frame_slots)
{
    const VulkanFunctions& vk = pool.functions();
    font_ = font;
    atlas_size_ = std::max<uint32_t>(256u, atlas_size);

    if (!create_image_2d(pool, atlas_size_, atlas_size_, VK_FORMAT_R8_UNORM,
                         VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, image_, view_, image_mem_))
    {
        return false;
    }

    auto sci = vk_init<VkSamplerCreateInfo>(VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO);
    sci.magFilter = VK_FILTER_LINEAR;
    sci.minFilter = VK_FILTER_LINEAR;
    sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sci.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sci.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (vk.CreateSampler(pool.device(), &sci, nullptr, &sampler_) != VK_SUCCESS)
    {
        return false;
    }

    // One region holds a completely refilled atlas.
    staging_slot_size_ = VkDeviceSize(atlas_size_) * atlas_size_;
    void* mapped = nullptr;
    if (!create_buffer(pool, staging_slot_size_ * frame_slots, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, staging_buf_,
                       staging_mem_, &mapped, /*force_dedicated=*/true))
    {
        return false;
    }
    staging_ptr_ = static_cast<uint8_t*>(mapped);
    layout_ready_ = false;
    select_slot(0);
    clear();
    return true;
}

void GlyphAtlas::shutdown(DeviceMemoryPool& pool)
{
    const VulkanFunctions& vk = pool.functions();
    const VkDevice device = pool.device();
    vk.DestroySampler(device, sampler_, nullptr);
    vk.DestroyImageView(device, view_, nullptr);
    vk.DestroyImage(device, image_, nullptr);
    vk.DestroyBuffer(device, staging_buf_, nullptr);
    pool.free(image_mem_);
    pool.free(staging_mem_); // also unmaps it
    *this = GlyphAtlas{};
}

void GlyphAtlas::clear()
{
    shelf_x_ = 1;
    shelf_y_ = 1;
    shelf_h_ = 0;
    entries_.clear();
}

bool GlyphAtlas::pack_rect(int w, int h, int& out_x, int& out_y)
{
    constexpr int pad = 1;
    const int pw = w + pad;
    const int ph = h + pad;
    const int max_dim = static_cast<int>(atlas_size_) - 1;

    if (shelf_x_ + pw > max_dim)
    {
        shelf_x_ = 1;
        shelf_y_ += shelf_h_ + pad;
        shelf_h_ = 0;
    }
    if (shelf_y_ + ph > max_dim || pw > max_dim)
    {
        return false;
    }
    out_x = shelf_x_;
    out_y = shelf_y_;
    shelf_x_ += pw;
    shelf_h_ = std::max(shelf_h_, ph);
    return true;
}

const AtlasEntry* GlyphAtlas::find(uint32_t glyph_id, float px_size) const
{
    GlyphKey key{glyph_id, quantize_px(px_size)};
    auto it = entries_.find(key);
    return it == entries_.end() ? nullptr : &it->second;
}

bool GlyphAtlas::prepare_glyphs(const VulkanFunctions& vk, VkCommandBuffer cmd, const DrawList& dl, float font_size_px)
{
    const auto* fi = static_cast<const stbtt_fontinfo*>(font_->stb_fontinfo());
    if (!fi)
    {
        return false;
    }
    const float inv_upm = 1.0f / static_cast<float>(font_->units_per_em());
    const float inv_atlas = 1.0f / static_cast<float>(atlas_size_);

    const VkDeviceSize staging_base = staging_slot_size_ * slot_;

    bool complete = true;
    std::vector<VkBufferImageCopy> regions;

    for (const auto& g : dl.glyphs)
    {
        const float px = font_size_px * g.scale;
        const GlyphKey key{g.glyph_id, quantize_px(px)};
        if (entries_.contains(key))
        {
            continue;
        }
        const float s = (static_cast<float>(key.quantized_px_x4) * 0.25f) * inv_upm;
        int ix0 = 0, iy0 = 0, ix1 = 0, iy1 = 0;
        stbtt_GetGlyphBitmapBox(fi, static_cast<int>(g.glyph_id), s, s, &ix0, &iy0, &ix1, &iy1);
        const int bw = ix1 - ix0;
        const int bh = iy1 - iy0;
        if (bw <= 0 || bh <= 0)
        {
            entries_[key] = AtlasEntry{0, 0, 0, 0, ix0, iy0, 0, 0, true};
            continue;
        }

        const VkDeviceSize bytes = static_cast<VkDeviceSize>(bw) * static_cast<VkDeviceSize>(bh);
        const VkDeviceSize offset = (staging_cursor_ + 3ull) & ~3ull;
        int ax = 0, ay = 0;
        if (offset + bytes > staging_slot_size_ || !pack_rect(bw, bh, ax, ay))
        {
            complete = false;
            break;
        }

        uint8_t* pixels = staging_ptr_ + staging_base + offset;
        std::memset(pixels, 0, static_cast<size_t>(bytes));
        stbtt_MakeGlyphBitmap(fi, pixels, bw, bh, bw, s, s, static_cast<int>(g.glyph_id));

        VkBufferImageCopy region{};
        region.bufferOffset = staging_base + offset;
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageOffset = {ax, ay, 0};
        region.imageExtent = {static_cast<uint32_t>(bw), static_cast<uint32_t>(bh), 1};
        regions.push_back(region);
        staging_cursor_ = offset + bytes;

        AtlasEntry e{};
        e.u0 = static_cast<float>(ax) * inv_atlas;
        e.v0 = static_cast<float>(ay) * inv_atlas;
        e.u1 = static_cast<float>(ax + bw) * inv_atlas;
        e.v1 = static_cast<float>(ay + bh) * inv_atlas;
        e.ix0 = ix0;
        e.iy0 = iy0;
        e.width = bw;
        e.height = bh;
        e.empty = false;
        entries_[key] = e;
    }

    if (!regions.empty())
    {
        cmd_transition_image(vk, cmd, image_,
                             layout_ready_ ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                             VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                             layout_ready_ ? VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_2_NONE,
                             layout_ready_ ? VK_ACCESS_2_SHADER_SAMPLED_READ_BIT : VK_ACCESS_2_NONE,
                             VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);

        vk.CmdCopyBufferToImage(cmd, staging_buf_, image_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                static_cast<uint32_t>(regions.size()), regions.data());

        cmd_transition_image(vk, cmd, image_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                             VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                             VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        layout_ready_ = true;
    }
    else if (!layout_ready_)
    {
        cmd_transition_image(vk, cmd, image_, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                             VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                             VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        layout_ready_ = true;
    }
    return complete;
}

} // namespace fex::vk_detail
