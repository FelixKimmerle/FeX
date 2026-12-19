// Lightweight Vulkan memory suballocator and synchronization2 image barrier helpers.
#pragma once

#include <vulkan/vulkan.h>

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

inline void cmd_transition_images(VkCommandBuffer cmd, std::span<const VkImage> images, VkImageLayout old_layout,
                                  VkImageLayout new_layout, VkPipelineStageFlags2 src_stage, VkAccessFlags2 src_access,
                                  VkPipelineStageFlags2 dst_stage, VkAccessFlags2 dst_access)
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
    vkCmdPipelineBarrier2(cmd, &dep);
}

inline void cmd_transition_image(VkCommandBuffer cmd, VkImage image, VkImageLayout old_layout, VkImageLayout new_layout,
                                 VkPipelineStageFlags2 src_stage, VkAccessFlags2 src_access,
                                 VkPipelineStageFlags2 dst_stage, VkAccessFlags2 dst_access)
{
    cmd_transition_images(cmd, std::span<const VkImage>(&image, 1), old_layout, new_layout, src_stage, src_access,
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
    void init(VkPhysicalDevice phys, VkDevice device, VkDeviceSize default_block_size);
    void shutdown();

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

    VkPhysicalDevice phys_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties mem_props_{};
    VkDeviceSize default_block_size_ = 16ull * 1024ull * 1024ull;
    std::vector<Block> blocks_;
};

} // namespace fex::vk_detail
