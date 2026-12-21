#include "vk_memory.hpp"

#include <algorithm>

namespace fex::vk_detail
{
namespace
{
VkDeviceSize align_up(VkDeviceSize val, VkDeviceSize alignment)
{
    if (alignment <= 1)
    {
        return val;
    }
    return (val + alignment - 1) & ~(alignment - 1);
}
} // namespace

void DeviceMemoryPool::init(const VulkanFunctions& vk, VkPhysicalDevice phys, VkDevice device,
                            VkDeviceSize default_block_size)
{
    vk_ = &vk;
    device_ = device;
    default_block_size_ = std::max<VkDeviceSize>(default_block_size, 1024ull * 1024ull);
    vk_->GetPhysicalDeviceMemoryProperties(phys, &mem_props_);
}

void DeviceMemoryPool::shutdown()
{
    if (device_ != VK_NULL_HANDLE)
    {
        for (auto& b : blocks_)
        {
            if (b.memory != VK_NULL_HANDLE)
            {
                vk_->FreeMemory(device_, b.memory, nullptr);
            }
        }
    }
    blocks_.clear();
    device_ = VK_NULL_HANDLE;
}

bool DeviceMemoryPool::find_memory_type(uint32_t type_bits, VkMemoryPropertyFlags required, uint32_t& out_index) const
{
    for (uint32_t i = 0; i < mem_props_.memoryTypeCount; ++i)
    {
        if ((type_bits & (1u << i)) != 0 && (mem_props_.memoryTypes[i].propertyFlags & required) == required)
        {
            out_index = i;
            return true;
        }
    }
    return false;
}

bool DeviceMemoryPool::allocate(const VkMemoryRequirements& reqs, VkMemoryPropertyFlags props,
                                MemoryAllocation& out_alloc, bool force_dedicated)
{
    uint32_t mem_type = 0;
    if (!find_memory_type(reqs.memoryTypeBits, props, mem_type))
    {
        return false;
    }

    const VkDeviceSize size = reqs.size;
    const VkDeviceSize align = std::max<VkDeviceSize>(reqs.alignment, 1);

    // Oversized or host-mapped allocation gets a dedicated block so vkMapMemory never overlaps.
    if (force_dedicated || size >= default_block_size_ / 2)
    {
        auto mai = vk_init<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
        mai.allocationSize = size;
        mai.memoryTypeIndex = mem_type;
        VkDeviceMemory mem = VK_NULL_HANDLE;
        if (vk_->AllocateMemory(device_, &mai, nullptr, &mem) != VK_SUCCESS)
        {
            return false;
        }
        out_alloc = MemoryAllocation{mem, 0, size, 0, mem_type, true};
        return true;
    }

    // Try existing blocks for this memory type.
    for (uint32_t bi = 0; bi < blocks_.size(); ++bi)
    {
        Block& blk = blocks_[bi];
        if (blk.memory_type_index != mem_type)
        {
            continue;
        }
        for (size_t ri = 0; ri < blk.free_ranges.size(); ++ri)
        {
            Range r = blk.free_ranges[ri];
            const VkDeviceSize aligned_off = align_up(r.offset, align);
            const VkDeviceSize pad = aligned_off - r.offset;
            if (pad <= r.size && size <= r.size - pad)
            {
                const VkDeviceSize end_used = aligned_off + size;
                const VkDeviceSize r_end = r.offset + r.size;
                blk.free_ranges.erase(blk.free_ranges.begin() + static_cast<std::ptrdiff_t>(ri));
                if (pad > 0)
                {
                    blk.free_ranges.push_back(Range{r.offset, pad});
                }
                if (end_used < r_end)
                {
                    blk.free_ranges.push_back(Range{end_used, r_end - end_used});
                }
                std::sort(blk.free_ranges.begin(), blk.free_ranges.end(),
                          [](const Range& a, const Range& b)
                          {
                              return a.offset < b.offset;
                          });
                out_alloc = MemoryAllocation{blk.memory, aligned_off, size, bi, mem_type, false};
                return true;
            }
        }
    }

    // Allocate a new block.
    auto mai = vk_init<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
    mai.allocationSize = default_block_size_;
    mai.memoryTypeIndex = mem_type;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    if (vk_->AllocateMemory(device_, &mai, nullptr, &mem) != VK_SUCCESS)
    {
        return false;
    }
    Block blk;
    blk.memory = mem;
    blk.size = default_block_size_;
    blk.memory_type_index = mem_type;
    if (size < default_block_size_)
    {
        blk.free_ranges.push_back(Range{size, default_block_size_ - size});
    }
    const uint32_t bi = static_cast<uint32_t>(blocks_.size());
    blocks_.push_back(std::move(blk));
    out_alloc = MemoryAllocation{mem, 0, size, bi, mem_type, false};
    return true;
}

void DeviceMemoryPool::free(const MemoryAllocation& alloc)
{
    if (alloc.memory == VK_NULL_HANDLE || device_ == VK_NULL_HANDLE)
    {
        return;
    }
    if (alloc.dedicated)
    {
        vk_->FreeMemory(device_, alloc.memory, nullptr);
        return;
    }
    if (alloc.block_index >= blocks_.size())
    {
        return;
    }
    Block& blk = blocks_[alloc.block_index];
    blk.free_ranges.push_back(Range{alloc.offset, alloc.size});
    std::sort(blk.free_ranges.begin(), blk.free_ranges.end(),
              [](const Range& a, const Range& b)
              {
                  return a.offset < b.offset;
              });

    // Coalesce adjacent free ranges.
    size_t write = 0;
    for (size_t i = 0; i < blk.free_ranges.size(); ++i)
    {
        if (write > 0 &&
            blk.free_ranges[write - 1].offset + blk.free_ranges[write - 1].size == blk.free_ranges[i].offset)
        {
            blk.free_ranges[write - 1].size += blk.free_ranges[i].size;
        }
        else
        {
            blk.free_ranges[write++] = blk.free_ranges[i];
        }
    }
    blk.free_ranges.resize(write);
}

} // namespace fex::vk_detail
