// Monotonic chunked bump allocator for arena-owned AST nodes and parse strings.
#pragma once

#include <cstddef>
#include <cstdint>
#include <new>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace fex
{

// Monotonic chunked bump allocator for AST nodes and transient parse data.
// Call reset() between equations to reuse allocated blocks without hitting the heap.
class Arena
{
  public:
    explicit Arena(size_t default_block_size = 16 * 1024);
    ~Arena();

    Arena(const Arena&) = delete;
    Arena& operator=(const Arena&) = delete;
    Arena(Arena&& other) noexcept;
    Arena& operator=(Arena&& other) noexcept;

    void* alloc_bytes(size_t size, size_t align = alignof(std::max_align_t));

    template <typename T, typename... Args> T* alloc(Args&&... args)
    {
        static_assert(std::is_trivially_destructible_v<T>, "Arena only stores trivially destructible types");
        void* mem = alloc_bytes(sizeof(T), alignof(T));
        return ::new (mem) T(std::forward<Args>(args)...);
    }

    template <typename T> T* alloc_array(size_t count)
    {
        static_assert(std::is_trivially_destructible_v<T>, "Arena only stores trivially destructible types");
        if (count == 0)
        {
            return nullptr;
        }
        void* mem = alloc_bytes(sizeof(T) * count, alignof(T));
        T* ptr = static_cast<T*>(mem);
        for (size_t i = 0; i < count; ++i)
        {
            ::new (ptr + i) T{};
        }
        return ptr;
    }

    std::string_view copy_string(std::string_view sv);
    void reset();
    size_t bytes_allocated() const
    {
        return total_capacity_;
    }

  private:
    struct Block
    {
        uint8_t* data = nullptr;
        size_t size = 0;
        size_t used = 0;
    };

    std::vector<Block> blocks_;
    size_t current_block_ = 0;
    size_t default_block_size_ = 16 * 1024;
    size_t total_capacity_ = 0;
};

} // namespace fex
