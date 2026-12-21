// Lightweight Vulkan memory suballocator and synchronization2 image barrier helpers.
#pragma once

#include "vk_functions.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace fex::vk_detail
{

template <typename T> inline T vk_init(VkStructureType stype)
{
    T out{};
    out.sType = stype;
    return out;
}

inline void cmd_transition_images(const VulkanFunctions& vk, VkCommandBuffer cmd, std::span<const VkImage> images,
                                  VkImageLayout old_layout, VkImageLayout new_layout, VkPipelineStageFlags2 src_stage,
                                  VkAccessFlags2 src_access, VkPipelineStageFlags2 dst_stage, VkAccessFlags2 dst_access)
{
    if (images.empty())
    {
        return;
    }
    std::vector<VkImageMemoryBarrier2> barriers;
    barriers.reserve(images.size());
    for (VkImage image : images)
    {
        auto b = vk_init<VkImageMemoryBarrier2>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2);
        b.srcStageMask = src_stage;
        b.srcAccessMask = src_access;
        b.dstStageMask = dst_stage;
        b.dstAccessMask = dst_access;
        b.oldLayout = old_layout;
        b.newLayout = new_layout;
        b.image = image;
        b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        barriers.push_back(b);
    }
    auto dep = vk_init<VkDependencyInfo>(VK_STRUCTURE_TYPE_DEPENDENCY_INFO);
    dep.imageMemoryBarrierCount = static_cast<uint32_t>(barriers.size());
    dep.pImageMemoryBarriers = barriers.data();
    vk.CmdPipelineBarrier2(cmd, &dep);
}

inline void cmd_transition_image(const VulkanFunctions& vk, VkCommandBuffer cmd, VkImage image,
                                 VkImageLayout old_layout, VkImageLayout new_layout, VkPipelineStageFlags2 src_stage,
                                 VkAccessFlags2 src_access, VkPipelineStageFlags2 dst_stage, VkAccessFlags2 dst_access)
{
    cmd_transition_images(vk, cmd, std::span<const VkImage>(&image, 1), old_layout, new_layout, src_stage, src_access,
                          dst_stage, dst_access);
}

struct MemoryAllocation
{
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize offset = 0;
    VkDeviceSize size = 0;
    uint32_t block_index = 0;
    uint32_t memory_type_index = 0;
    bool dedicated = false;
};

// Lightweight slab/block suballocator per Vulkan memory type to prevent hitting
// maxMemoryAllocationCount when caching many equation textures across size levels.
class DeviceMemoryPool
{
  public:
    void init(const VulkanFunctions& vk, VkPhysicalDevice phys, VkDevice device, VkDeviceSize default_block_size);
    void shutdown();

    const VulkanFunctions& functions() const
    {
        return *vk_;
    }
    VkDevice device() const
    {
        return device_;
    }

    bool find_memory_type(uint32_t type_bits, VkMemoryPropertyFlags required, uint32_t& out_index) const;
    bool allocate(const VkMemoryRequirements& reqs, VkMemoryPropertyFlags props, MemoryAllocation& out_alloc,
                  bool force_dedicated = false);
    void free(const MemoryAllocation& alloc);

  private:
    struct Range
    {
        VkDeviceSize offset = 0;
        VkDeviceSize size = 0;
    };

    struct Block
    {
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkDeviceSize size = 0;
        uint32_t memory_type_index = 0;
        std::vector<Range> free_ranges;
    };

    const VulkanFunctions* vk_ = nullptr;
    VkDevice device_ = VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties mem_props_{};
    VkDeviceSize default_block_size_ = 16ull * 1024ull * 1024ull;
    std::vector<Block> blocks_;
};

inline bool create_buffer(DeviceMemoryPool& pool, VkDeviceSize size, VkBufferUsageFlags usage,
                          VkMemoryPropertyFlags props, VkBuffer& out_buf, MemoryAllocation& out_mem,
                          void** out_mapped = nullptr, bool force_dedicated = false)
{
    const VulkanFunctions& vk = pool.functions();
    const VkDevice device = pool.device();
    auto bci = vk_init<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
    bci.size = size;
    bci.usage = usage;
    VkBuffer buf = VK_NULL_HANDLE;
    if (vk.CreateBuffer(device, &bci, nullptr, &buf) != VK_SUCCESS)
    {
        return false;
    }
    VkMemoryRequirements reqs{};
    vk.GetBufferMemoryRequirements(device, buf, &reqs);
    MemoryAllocation mem{};
    if (!pool.allocate(reqs, props, mem, force_dedicated))
    {
        vk.DestroyBuffer(device, buf, nullptr);
        return false;
    }
    vk.BindBufferMemory(device, buf, mem.memory, mem.offset);
    if (out_mapped && vk.MapMemory(device, mem.memory, mem.offset, size, 0, out_mapped) != VK_SUCCESS)
    {
        vk.DestroyBuffer(device, buf, nullptr);
        pool.free(mem);
        return false;
    }
    out_buf = buf;
    out_mem = mem;
    return true;
}

inline bool create_image_2d(DeviceMemoryPool& pool, uint32_t w, uint32_t h, VkFormat fmt, VkImageUsageFlags usage,
                            VkImage& out_img, VkImageView& out_view, MemoryAllocation& out_mem)
{
    const VulkanFunctions& vk = pool.functions();
    const VkDevice device = pool.device();
    auto ici = vk_init<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = fmt;
    ici.extent = {w, h, 1};
    ici.mipLevels = 1;
    ici.arrayLayers = 1;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = usage;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkImage img = VK_NULL_HANDLE;
    if (vk.CreateImage(device, &ici, nullptr, &img) != VK_SUCCESS)
    {
        return false;
    }
    VkMemoryRequirements reqs{};
    vk.GetImageMemoryRequirements(device, img, &reqs);
    MemoryAllocation mem{};
    if (!pool.allocate(reqs, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, mem))
    {
        vk.DestroyImage(device, img, nullptr);
        return false;
    }
    vk.BindImageMemory(device, img, mem.memory, mem.offset);

    auto vci = vk_init<VkImageViewCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO);
    vci.image = img;
    vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vci.format = fmt;
    vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageView view = VK_NULL_HANDLE;
    if (vk.CreateImageView(device, &vci, nullptr, &view) != VK_SUCCESS)
    {
        vk.DestroyImage(device, img, nullptr);
        pool.free(mem);
        return false;
    }
    out_img = img;
    out_view = view;
    out_mem = mem;
    return true;
}

} // namespace fex::vk_detail
