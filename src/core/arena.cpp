#include "arena.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace fex
{

Arena::Arena(size_t default_block_size) : default_block_size_(std::max<size_t>(default_block_size, 1024))
{
}

Arena::~Arena()
{
    for (auto& b : blocks_)
    {
        std::free(b.data);
    }
}

Arena::Arena(Arena&& other) noexcept
    : blocks_(std::move(other.blocks_)), current_block_(other.current_block_),
      default_block_size_(other.default_block_size_), total_capacity_(other.total_capacity_)
{
    other.current_block_ = 0;
    other.total_capacity_ = 0;
}

Arena& Arena::operator=(Arena&& other) noexcept
{
    if (this != &other)
    {
        for (auto& b : blocks_)
        {
            std::free(b.data);
        }
        blocks_ = std::move(other.blocks_);
        current_block_ = other.current_block_;
        default_block_size_ = other.default_block_size_;
        total_capacity_ = other.total_capacity_;
        other.current_block_ = 0;
        other.total_capacity_ = 0;
    }
    return *this;
}

void* Arena::alloc_bytes(size_t size, size_t align)
{
    if (size == 0)
    {
        size = 1;
    }
    if (align == 0 || (align & (align - 1)) != 0)
    {
        align = alignof(std::max_align_t);
    }

    auto align_up = [](uintptr_t p, size_t a)
    {
        return (p + (a - 1)) & ~(static_cast<uintptr_t>(a) - 1);
    };

    while (current_block_ < blocks_.size())
    {
        Block& blk = blocks_[current_block_];
        const uintptr_t base = reinterpret_cast<uintptr_t>(blk.data);
        const uintptr_t cur = base + blk.used;
        const uintptr_t aligned = align_up(cur, align);
        const size_t next_used = static_cast<size_t>(aligned - base) + size;
        if (next_used <= blk.size)
        {
            blk.used = next_used;
            return reinterpret_cast<void*>(aligned);
        }
        ++current_block_;
    }

    const size_t needed = size + align;
    const size_t block_size = std::max(default_block_size_, needed);
    uint8_t* raw = static_cast<uint8_t*>(std::malloc(block_size));
    if (!raw)
    {
        throw std::bad_alloc();
    }
    Block blk{raw, block_size, 0};
    const uintptr_t base = reinterpret_cast<uintptr_t>(blk.data);
    const uintptr_t aligned = align_up(base, align);
    blk.used = static_cast<size_t>(aligned - base) + size;
    blocks_.push_back(blk);
    current_block_ = blocks_.size() - 1;
    total_capacity_ += block_size;
    return reinterpret_cast<void*>(aligned);
}

std::string_view Arena::copy_string(std::string_view sv)
{
    if (sv.empty())
    {
        return {};
    }
    char* dst = static_cast<char*>(alloc_bytes(sv.size(), 1));
    std::memcpy(dst, sv.data(), sv.size());
    return std::string_view(dst, sv.size());
}

void Arena::reset()
{
    for (auto& b : blocks_)
    {
        b.used = 0;
    }
    current_block_ = 0;
}

} // namespace fex
