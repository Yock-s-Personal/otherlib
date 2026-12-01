/**
 * \file memory/arena.hpp
 **/
#ifndef OTHER_CORE_MEMORY_ARENA_HPP
#define OTHER_CORE_MEMORY_ARENA_HPP

#include <cstdint>
#ifndef OTHERENV_WINDOWS
  #include <cstddef>
#endif
#include <mutex>

#include "core/profiler.hpp"
#include "core/subsystem.hpp"
#include "memory/arena_storage.hpp"
#include "memory/free_list.hpp"
#include "memory/page.hpp"

namespace other {

  struct page;
  class frame_allocator;

  struct alloc_header {
    uint32_t user_size;  // caller requested size
    uint8_t bin;
    uint8_t flags;
    uint16_t magic;
    uint64_t reserved;  // padded size (padded to 16 bytes)
  };
  static_assert(sizeof(alloc_header) == 16, "Header must preserve 16-byte user alignment.");
  static_assert(sizeof(alloc_header) == page::kAlignment, "user pointer = block + header must stay aligned.");
  static_assert(sizeof(alloc_header) == free_list::kMinBlockSize / 2, "free_node must exactly overlay alloc_header (see design-c-free-list §1).");
  static_assert(free_list::kMinBlockSize == 2 * page::kAlignment, "blocks must advance cursors in 2*alignment steps.");

  class arena : public subsystem<arena> {
   public:
    constexpr static inline size_t kHeaderSize = sizeof(alloc_header);
    /// the most one request is given from a page. a larger one is taken from the system on
    ///  its own and given back to it when freed: a block is cut from one page, and pages are
    ///  separate pieces of memory, so nothing larger than this could ever be cut
    constexpr static inline size_t kLargestBlockRequest = free_list::bin_block_size(free_list::kNumBins - 1) - kHeaderSize;

    /// consistent snapshot of the allocation counters (diagnostics/soak testing)
    struct stats {
      size_t total_allocations = 0;
      size_t live_allocations = 0;
      size_t requested_memory = 0;
      size_t used_memory = 0;
      /// the live ones that were taken from the system on their own, and the bytes they
      ///  hold. both are counted in the numbers above as well
      size_t large_allocations = 0;
      size_t large_memory = 0;
    };

    arena() = default;
    ~arena();

    stats get_stats();

    static void* allocate(size_t size, size_t alignment = page::kAlignment);
    static void free(void* ptr, size_t size);
    static void free(void* ptr);

    static page* request_memory_page();
    static void free_memory_page(page* p);

    static frame_allocator* get_frame_allocator();

    void* request_region(size_t size, size_t alignment = page::kAlignment);
    void free_region(void* ptr);

    page* get_current_page();

   private:
    // unique tag to help debug memory issues
    constexpr static inline uint16_t kAllocationTag = 0xA11C;
    /// alloc_header::flags of a request taken from the system on its own
    constexpr static inline uint8_t kLargeAllocation = 0x01;
    /// alloc_header::bin of one: no list of freed blocks takes it
    constexpr static inline uint8_t kNoBin = 0xFF;

    /// in front of the header of a request taken from the system: the arena's list of the
    ///  ones it holds, so that what is still held when the arena goes is given back
    struct large_block {
      large_block* prev = nullptr;
      large_block* next = nullptr;
      size_t user_size = 0;
      size_t total_size = 0;
    };
    static_assert(sizeof(large_block) % page::kAlignment == 0, "the header behind a large_block must stay aligned.");

    PROFILE_MUTEX_TYPE(std::mutex, arena_mutex);
    page* current_page = nullptr;

    arena_storage storage;
    free_list freelist;
    size_t page_allocation_cursor = 0;
    size_t total_allocations = 0;
    size_t allocated_memory = 0;
    size_t requested_memory = 0;
    size_t used_memory = 0;

    size_t live_allocations = 0;

    large_block* large_blocks = nullptr;
    size_t large_allocations = 0;
    size_t large_memory = 0;

    void* allocate_large(size_t size);
    void free_large(alloc_header* header);
    static size_t requested_size(const alloc_header* header);

    void* bump(size_t size);
    void handle_spillover();
    void allocate_page();

#ifdef OTHER_TEST_ENVIRONMENT
    friend class arena_test;
#endif
    // #ifdef OTHER_MEMORY_DEBUG
    //     static void report_allocation(void* ptr, std::size_t size);
    // #endif
  };

}  // namespace other

OTHER_DEPENDENT_SUBSYSTEM(
  other::arena,
  subsystem_profile::kLogger);

#endif  // OTHER_CORE_MEMORY_ARENA_HPP
