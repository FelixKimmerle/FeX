#include "vk_atlas.hpp"

#include <stb_truetype.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace fex::vk_detail
{

uint32_t GlyphAtlas::quantize_px(float px_size)
{
    const float clamped = std::clamp(px_size, 1.0f, 512.0f);
    return static_cast<uint32_t>(std::max(1L, std::lround(clamped * 4.0f)));
}

bool GlyphAtlas::init(VkDevice device, DeviceMemoryPool& pool, const MathFont* font, uint32_t atlas_size)
{
    font_ = font;
    atlas_size_ = std::max<uint32_t>(256u, atlas_size);

    auto ici = vk_init<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = VK_FORMAT_R8_UNORM;
    ici.extent = {atlas_size_, atlas_size_, 1};
    ici.mipLevels = 1;
    ici.arrayLayers = 1;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(device, &ici, nullptr, &image_) != VK_SUCCESS)
    {
        return false;
    }

    VkMemoryRequirements reqs{};
    vkGetImageMemoryRequirements(device, image_, &reqs);
    if (!pool.allocate(reqs, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, image_mem_))
    {
        return false;
    }
    vkBindImageMemory(device, image_, image_mem_.memory, image_mem_.offset);

    auto vci = vk_init<VkImageViewCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO);
    vci.image = image_;
    vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vci.format = VK_FORMAT_R8_UNORM;
    vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(device, &vci, nullptr, &view_) != VK_SUCCESS)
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
    if (vkCreateSampler(device, &sci, nullptr, &sampler_) != VK_SUCCESS)
    {
        return false;
    }

    if (!ensure_staging_capacity(device, pool, 4ull * 1024ull * 1024ull))
    {
        return false;
    }

    layout_ready_ = false;
    shelf_x_ = 1;
    shelf_y_ = 1;
    shelf_h_ = 0;
    entries_.clear();
    return true;
}

void GlyphAtlas::shutdown(VkDevice device, DeviceMemoryPool& pool)
{
    if (device != VK_NULL_HANDLE)
    {
        if (sampler_ != VK_NULL_HANDLE)
        {
            vkDestroySampler(device, sampler_, nullptr);
        }
        if (view_ != VK_NULL_HANDLE)
        {
            vkDestroyImageView(device, view_, nullptr);
        }
        if (image_ != VK_NULL_HANDLE)
        {
            vkDestroyImage(device, image_, nullptr);
        }
        if (staging_ptr_)
        {
            vkUnmapMemory(device, staging_mem_.memory);
            staging_ptr_ = nullptr;
        }
        if (staging_buf_ != VK_NULL_HANDLE)
        {
            vkDestroyBuffer(device, staging_buf_, nullptr);
        }
    }
    pool.free(image_mem_);
    pool.free(staging_mem_);
    image_mem_ = {};
    staging_mem_ = {};
    sampler_ = VK_NULL_HANDLE;
    view_ = VK_NULL_HANDLE;
    image_ = VK_NULL_HANDLE;
    staging_buf_ = VK_NULL_HANDLE;
    staging_size_ = 0;
    staging_cursor_ = 0;
    entries_.clear();
    layout_ready_ = false;
}

bool GlyphAtlas::ensure_staging_capacity(VkDevice device, DeviceMemoryPool& pool, VkDeviceSize needed)
{
    if (staging_buf_ != VK_NULL_HANDLE && needed <= staging_size_)
    {
        return true;
    }
    const VkDeviceSize new_size = std::max(needed, staging_size_ * 2);
    auto bci = vk_init<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
    bci.size = new_size;
    bci.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    VkBuffer new_buf = VK_NULL_HANDLE;
    if (vkCreateBuffer(device, &bci, nullptr, &new_buf) != VK_SUCCESS)
    {
        return false;
    }
    VkMemoryRequirements reqs{};
    vkGetBufferMemoryRequirements(device, new_buf, &reqs);
    MemoryAllocation new_mem{};
    if (!pool.allocate(reqs, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, new_mem,
                       /*force_dedicated=*/true))
    {
        vkDestroyBuffer(device, new_buf, nullptr);
        return false;
    }
    vkBindBufferMemory(device, new_buf, new_mem.memory, new_mem.offset);
    void* mapped = nullptr;
    if (vkMapMemory(device, new_mem.memory, new_mem.offset, new_size, 0, &mapped) != VK_SUCCESS)
    {
        vkDestroyBuffer(device, new_buf, nullptr);
        pool.free(new_mem);
        return false;
    }

    // Note: staging buffer is allocated dedicated or only resized cleanly before recording new copies.
    if (staging_ptr_)
    {
        vkUnmapMemory(device, staging_mem_.memory);
    }
    if (staging_buf_ != VK_NULL_HANDLE)
    {
        vkDestroyBuffer(device, staging_buf_, nullptr);
        pool.free(staging_mem_);
    }

    staging_buf_ = new_buf;
    staging_mem_ = new_mem;
    staging_ptr_ = static_cast<uint8_t*>(mapped);
    staging_size_ = new_size;
    staging_cursor_ = 0;
    return true;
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

void GlyphAtlas::prepare_glyphs(VkCommandBuffer cmd, const DrawList& dl, float font_size_px)
{
    if (!font_ || image_ == VK_NULL_HANDLE)
    {
        return;
    }
    const auto* fi = static_cast<const stbtt_fontinfo*>(font_->stb_fontinfo());
    if (!fi)
    {
        return;
    }
    const float inv_upm = 1.0f / static_cast<float>(font_->units_per_em());
    const float inv_atlas = 1.0f / static_cast<float>(atlas_size_);

    std::vector<VkBufferImageCopy> regions;
    std::vector<uint8_t> scratch;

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
        const VkDeviceSize aligned_cur = (staging_cursor_ + 3ull) & ~3ull;
        if (aligned_cur + bytes > staging_size_)
        {
            // Staging full for this submission; skip remaining uploads cleanly.
            break;
        }

        int ax = 0, ay = 0;
        if (!pack_rect(bw, bh, ax, ay))
        {
            // Atlas full; keep existing entries intact.
            break;
        }

        scratch.assign(static_cast<size_t>(bytes), 0u);
        stbtt_MakeGlyphBitmap(fi, scratch.data(), bw, bh, bw, s, s, static_cast<int>(g.glyph_id));
        std::memcpy(staging_ptr_ + aligned_cur, scratch.data(), static_cast<size_t>(bytes));

        VkBufferImageCopy region{};
        region.bufferOffset = aligned_cur;
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageOffset = {ax, ay, 0};
        region.imageExtent = {static_cast<uint32_t>(bw), static_cast<uint32_t>(bh), 1};
        regions.push_back(region);
        staging_cursor_ = aligned_cur + bytes;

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

    if (regions.empty() && layout_ready_)
    {
        return;
    }

    if (!regions.empty())
    {
        cmd_transition_image(cmd, image_,
                             layout_ready_ ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                             VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                             layout_ready_ ? VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_2_NONE,
                             layout_ready_ ? VK_ACCESS_2_SHADER_SAMPLED_READ_BIT : VK_ACCESS_2_NONE,
                             VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);

        vkCmdCopyBufferToImage(cmd, staging_buf_, image_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                               static_cast<uint32_t>(regions.size()), regions.data());

        cmd_transition_image(cmd, image_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                             VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                             VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        layout_ready_ = true;
    }
    else if (!layout_ready_)
    {
        cmd_transition_image(cmd, image_, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                             VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                             VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        layout_ready_ = true;
    }
}

} // namespace fex::vk_detail
