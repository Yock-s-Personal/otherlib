/**
 * \file memory/arena.cpp
 **/
#include "memory/arena.hpp"

#include <cstdint>
#include <limits>
#include <new>

#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "memory/arena_storage.hpp"
#include "memory/page.hpp"

#if 1
  #define USE_NEW_ALLOCATION
#endif

namespace other {

  arena::~arena() {
    PROFILE_SECTION("arena::~arena");
    while (large_blocks != nullptr) {
      large_block* next = large_blocks->next;
      ::operator delete(large_blocks, std::align_val_t{ page::kAlignment });
      large_blocks = next;
    }
    large_allocations = 0;
    large_memory = 0;
    freelist.cleanup();
    storage.cleanup(page_allocation_cursor);
    storage.finalize();
    page_allocation_cursor = 0;
  }

  void* arena::allocate(size_t size, size_t alignment) {
    PROFILE_SECTION_VERBOSE("arena::allocate");
    OTHER_ASSERT(size > 0, "arena::allocate called with size 0.");
    OTHER_ASSERT(alignment <= page::kAlignment, "arena supports alignment <= {} (requested {}).", page::kAlignment, alignment);

    auto& instance = instance_ref();
    if (size > kLargestBlockRequest) {
      return instance.allocate_large(size);
    }
    std::lock_guard lock(instance.arena_mutex);

    const size_t bin = free_list::bin_index(size + sizeof(alloc_header));
    void* block = nullptr;
    {
      block = instance.freelist.pop(bin);
      if (block == nullptr) {
        block = instance.bump(free_list::bin_block_size(bin));
      }
      instance.live_allocations++;
      instance.total_allocations++;
      instance.requested_memory += size;
      instance.used_memory += free_list::bin_block_size(bin);
    }

    auto* header = static_cast<alloc_header*>(block);
    header->user_size = static_cast<uint32_t>(size);
    header->bin = static_cast<uint8_t>(bin);
    header->flags = 0;
    header->magic = kAllocationTag;
    PROFILE_ALLOCATION(header + 1, size);

    void* mem = header + 1;
    OTHER_ASSERT((reinterpret_cast<uintptr_t>(mem) & (page::kAlignment - 1)) == 0, "arena produced a misaligned pointer {:p}.", mem);
    return mem;
  }

  void arena::free(void* ptr, std::size_t size) {
    PROFILE_SECTION_VERBOSE("arena::free");
    if (ptr != nullptr) {
      auto* header = static_cast<alloc_header*>(ptr) - 1;
      OTHER_ASSERT(header->magic == kAllocationTag, "arena::free called on a pointer the arena does not own.");
      OTHER_ASSERT(requested_size(header) == size, "arena::free size mismatch: allocated {}, freed {}.", requested_size(header), size);
    }
    free(ptr);
  }

  void arena::free(void* ptr) {
    PROFILE_SECTION_VERBOSE("arena::free");
    if (ptr == nullptr) {
      return;
    }
    auto* header = static_cast<alloc_header*>(ptr) - 1;
    OTHER_ASSERT(header->magic == kAllocationTag, "arena::free called on a pointer the arena does not own.");
    PROFILE_DEALLOCATION(ptr);

    auto& instance = instance_ref();
    if ((header->flags & kLargeAllocation) != 0) {
      instance.free_large(header);
      return;
    }
    std::lock_guard lock_arena_mutex(instance.arena_mutex);
    /// the free-list node overlays the header (see the static_asserts in arena.hpp),
    ///  so the bin must be read before push clobbers it
    const uint8_t bin = header->bin;
    instance.freelist.push(bin, header);
    instance.live_allocations--;
    instance.used_memory -= free_list::bin_block_size(bin);
  }

  page* arena::request_memory_page() {
    auto& instance = instance_ref();
    std::lock_guard lock(instance.arena_mutex);
    return instance.storage.create_page();
  }

  void arena::free_memory_page(page* p) {
    auto& instance = instance_ref();
    std::lock_guard lock(instance.arena_mutex);
    instance.storage.destroy_page(p);
  }

  frame_allocator* arena::get_frame_allocator() {
    auto& instance = instance_ref();
    std::lock_guard lock(instance.arena_mutex);
    auto* f = instance.storage.get_frame_allocator();
    OTHER_ASSERT(f != nullptr, "Failed to create frame allocator.");
    return f;
  }

  arena::stats arena::get_stats() {
    std::lock_guard lock(arena_mutex);
    return stats{
      .total_allocations = total_allocations,
      .live_allocations = live_allocations,
      .requested_memory = requested_memory,
      .used_memory = used_memory,
      .large_allocations = large_allocations,
      .large_memory = large_memory,
    };
  }

  void* arena::allocate_large(size_t size) {
    PROFILE_SECTION("arena::allocate_large");
    constexpr size_t kInFront = sizeof(large_block) + sizeof(alloc_header);
    OTHER_ASSERT(size <= std::numeric_limits<size_t>::max() - kInFront, "Allocation size {} cannot be asked of the system.", size);

    /// asked of the system before the lock is taken: it may take its time over this much
    const size_t total = kInFront + size;
    void* memory = ::operator new(total, std::align_val_t{ page::kAlignment }, std::nothrow);
    OTHER_ASSERT(memory != nullptr, "The system has no {} bytes for one allocation.", total);

    auto* block = new (memory) large_block{ .user_size = size, .total_size = total };
    auto* header = reinterpret_cast<alloc_header*>(block + 1);
    /// the size is kept whole in the block: the header has 32 bits for it
    header->user_size = static_cast<uint32_t>(size < std::numeric_limits<uint32_t>::max() ? size : std::numeric_limits<uint32_t>::max());
    header->bin = kNoBin;
    header->flags = kLargeAllocation;
    header->magic = kAllocationTag;
    header->reserved = 0;

    size_t held = 0;
    size_t held_bytes = 0;
    {
      std::lock_guard lock(arena_mutex);
      block->next = large_blocks;
      if (large_blocks != nullptr) {
        large_blocks->prev = block;
      }
      large_blocks = block;

      live_allocations++;
      total_allocations++;
      requested_memory += size;
      used_memory += total;
      held = ++large_allocations;
      large_memory += total;
      held_bytes = large_memory;
    }
    CORE_LOG_TRACE("[ARENA] {} bytes taken from the system for one allocation ({} such held, {} bytes).", size, held, held_bytes);
    PROFILE_ALLOCATION(header + 1, size);

    void* mem = header + 1;
    OTHER_ASSERT((reinterpret_cast<uintptr_t>(mem) & (page::kAlignment - 1)) == 0, "arena produced a misaligned pointer {:p}.", mem);
    return mem;
  }

  void arena::free_large(alloc_header* header) {
    PROFILE_SECTION("arena::free_large");
    auto* block = reinterpret_cast<large_block*>(header) - 1;
    {
      std::lock_guard lock(arena_mutex);
      if (block->prev != nullptr) {
        block->prev->next = block->next;
      } else {
        large_blocks = block->next;
      }
      if (block->next != nullptr) {
        block->next->prev = block->prev;
      }

      live_allocations--;
      used_memory -= block->total_size;
      large_allocations--;
      large_memory -= block->total_size;
    }
    /// so that freeing it again is seen, as far as the memory is still there to be read
    header->magic = 0;
    ::operator delete(block, std::align_val_t{ page::kAlignment });
  }

  size_t arena::requested_size(const alloc_header* header) {
    if ((header->flags & kLargeAllocation) != 0) {
      return (reinterpret_cast<const large_block*>(header) - 1)->user_size;
    }
    return header->user_size;
  }

  void* arena::request_region(size_t size, size_t alignment) {
    PROFILE_SECTION("arena::request_region");

    /// allocate() locks arena_mutex itself; taking it here first would self-deadlock
    void* region = allocate(size, alignment);
    OTHER_ASSERT(region != nullptr, "Failed to allocate aligned region.");
    return region;
  }

  void arena::free_region(void* ptr) {
    PROFILE_SECTION("arena::free_region");
    get_instance().free(ptr);
  }

  page* arena::get_current_page() {
    return instance_ref().current_page;
  }

  void* arena::bump(size_t size) {
    if (current_page == nullptr || current_page->cursor + size > page::kPageSize) {
      handle_spillover();
      allocate_page();
    }

    void* mem = current_page->get_ptr_at(current_page->cursor);
    current_page->cursor += size;

    return mem;
  }

  void arena::handle_spillover() {
    PROFILE_SECTION("arena::handle_spillover");
    /// caller holds arena_mutex
    // decompose the tail of outgoing page into pow2 blocks and assign them to a bin to avoid too much fragmentation
    if (current_page == nullptr) {
      return;
    }

    size_t cursor = current_page->cursor;
    while (page::kPageSize - cursor >= 32) {
      /// largest pow2 block that fits both the remaining space and the cursor's own alignment
      const size_t space = page::kPageSize - cursor;
      size_t block = size_t{ 1 } << (std::bit_width(space) - 1);

      const size_t cursor_align = cursor == 0 ? block : (size_t{ 1 } << std::countr_zero(cursor));
      block = block < cursor_align ? block : cursor_align;
      if (block < 32) {
        break;
      }

      freelist.push(free_list::bin_index(block), current_page->get_ptr_at(cursor));
      cursor += block;
    }
    current_page->cursor = page::kPageSize;
  }

  void arena::allocate_page() {
    OTHER_ASSERT(page_allocation_cursor < arena_storage::kMaxPages, "Exceeded maximum number of pages. Allocating page : {}.", page_allocation_cursor);
    PROFILE_SECTION("arena::allocate_page");

    if (current_page != nullptr) {
      CORE_LOG_TRACE("[ARENA] Finalized page allocation with {} bytes used.", current_page->cursor);
      CORE_LOG_TRACE("[ARENA] Total allocations so far: {}, total allocated memory: {} bytes.", total_allocations, allocated_memory);
      CORE_LOG_TRACE("[ARENA] Live allocations: {}.", live_allocations);
    }

    current_page = storage.allocate_page(page_allocation_cursor);
    OTHER_ASSERT(current_page != nullptr, "Failed to allocate page.");
    page_allocation_cursor++;

    CORE_LOG_TRACE("[ARENA] Allocated new page ({} of {})", page_allocation_cursor, arena_storage::kMaxPages);
  }

}  // namespace other