/**
 * \file tests/arena/arena_test.cpp
 */
#include "arena_test.hpp"

#include <atomic>
#include <random>
#include <thread>

#include "data-structures/std_container.hpp"

namespace other {

  static constexpr size_t expected_block_bytes(size_t user_size) {
    return free_list::bin_block_size(free_list::bin_index(user_size + arena::kHeaderSize));
  }

  namespace {

    // compile time tests
    constexpr size_t kTestBlockSize = 64;
    constexpr size_t kLargeBlockSize = 1024;
    static_assert(expected_block_bytes(kTestBlockSize) == 128, "64 + 16-byte header rounds to the 128 bin.");
    static_assert(expected_block_bytes(kLargeBlockSize) == 2048, "1024 + header rounds to the 2048 bin.");

    std::vector<size_t> generate_random_sizes(size_t count, size_t min_size, size_t max_size) {
      std::random_device rd;
      std::mt19937 gen{ rd() };
      std::uniform_int_distribution<size_t> dis(min_size, max_size);

      std::vector<size_t> sizes;
      sizes.reserve(count);
      for (size_t i = 0; i < count; ++i) {
        sizes.push_back(dis(gen));
      }
      return sizes;
    }

  }  // anonymous namespace

  void arena_test::print_current_page() {
    arena* a = subsystem<arena>::get();
    page* current_page = a->get_current_page();

    std::stringstream ss;
    if (current_page) {
      uint8_t* page_start = static_cast<uint8_t*>(current_page->data());
      for (size_t i = 0; i < current_page->cursor; ++i) {
        ss << std::format("0x{:02x} ", page_start[i]);
      }
      std::cout << "Current page data: " << ss.str() << std::endl;
    } else {
      std::cout << "No current page allocated." << std::endl;
    }
  }

  void arena_test::verify_alignment(void* ptr, size_t alignment) {
    uintptr_t addr = reinterpret_cast<uintptr_t>(ptr);
    EXPECT_EQ(addr % alignment, 0) << "Pointer is not aligned to " << alignment << " bytes: " << addr;
  }

  /// member of arena_test so it can reach arena::kAllocationTag through the test friendship
  void arena_test::verify_allocation_header(void* ptr, size_t size) {
    auto* header = static_cast<alloc_header*>(ptr) - 1;
    EXPECT_EQ(header->magic, arena::kAllocationTag) << "Allocation header magic is corrupt for " << ptr;
    EXPECT_EQ(header->user_size, size) << "Allocation header does not record the requested size.";
    EXPECT_EQ(header->bin, free_list::bin_index(size + arena::kHeaderSize)) << "Allocation header records the wrong bin.";
  }

  bool arena_test::taken_from_the_system(void* ptr) {
    const auto* header = static_cast<const alloc_header*>(ptr) - 1;
    return header->magic == arena::kAllocationTag && (header->flags & arena::kLargeAllocation) != 0 && header->bin == arena::kNoBin;
  }

  size_t arena_test::requested_size_of(void* ptr) {
    return arena::requested_size(static_cast<const alloc_header*>(ptr) - 1);
  }

  void arena_test::test_memory_boundaries(void* ptr, size_t size) {
    uintptr_t addr = reinterpret_cast<uintptr_t>(ptr);

    arena* a = subsystem<arena>::get();
    page* page = a->get_current_page();
    EXPECT_NE(page, nullptr) << "Current page is null during memory boundary test.";

    /// free-list hits may come from older pages (suite shares one arena), so the
    ///  page-span property is only checkable for pointers the current page served
    const uintptr_t page_begin = reinterpret_cast<uintptr_t>(page->data());
    const uintptr_t page_end = page_begin + page::kPageSize;
    if (addr < page_begin || addr >= page_end) {
      return;
    }
    EXPECT_GE(addr, page_begin + arena::kHeaderSize) << "Pointer is inside the first block's header region.";
    EXPECT_LE(addr + size, page_end) << "Pointer payload exceeds page end address.";
  }

  void* arena_test::allocate_and_verify(size_t size) {
    void* ptr = subsystem<arena>::get()->allocate(size);
    EXPECT_NE(ptr, nullptr) << "Allocation failed for size " << size;

    allocations.push_back({ ptr, size, 0 });

    verify_alignment(ptr, kAlignment);
    test_memory_boundaries(ptr, size);
    verify_arena_state();
    return ptr;
  }

  void arena_test::test_allocation_pattern(const std::vector<size_t>& sizes) {
    // TODO: allocate blocks per sizes pattern, fill w/ unique pattern, verify intact
    // TODO: test deallocation in various orders (LIFO, FIFO, random)
  }

  void arena_test::simulate_memory_pressure() {
    // TODO: allocate until pages are exhausted, verify OOM handling
    // TODO: test arena behavior under extreme memory pressure
  }

  void arena_test::verify_arena_state() {
    size_t total_allocated = 0;
    size_t total_block_bytes = 0;
    for (const auto& alloc : allocations) {
      total_allocated += alloc.size;
      total_block_bytes += expected_block_bytes(alloc.size);
    }

    arena* a = subsystem<arena>::get();

    /// restricted to testing >= b/c arena is used for some of the testing infrastructure
    //  that's probably a horrible idea and we should refactor but it is what it is for now
    ASSERT_GE(a->total_allocations, allocations.size()) << "Total allocations do not match recorded allocations.";
    ASSERT_GE(a->live_allocations, allocations.size()) << "Requested memory does not match recorded allocations.";
    ASSERT_GE(a->requested_memory, total_allocated) << "Requested memory does not match recorded allocations.";
    /// used_memory is a live gauge (decremented on free), so the only valid invariant
    ///  is against the blocks this test currently holds
    ASSERT_GE(a->used_memory, total_block_bytes) << "Total allocated memory does not match recorded allocations.";

    ASSERT_LE(a->allocated_memory, arena_storage::kMaxMemoryAllowed) << "Allocated memory exceeds maximum allowed limit.";
    ASSERT_LE(a->page_allocation_cursor, a->storage.kMaxPages) << "Page allocation cursor exceeds maximum number pages.";
    ASSERT_NE(a->get_current_page(), nullptr) << "Current page is null after verification.";

    auto* current_page = a->get_current_page();
    /// allocations may be served from recycled free-list bins rather than the bump
    ///  cursor, so the cursor carries no relation to this test's live bytes
    ASSERT_GE(current_page->cursor, 0) << "Current page cursor is negative.";
    /// a page that is exactly full is as it should be: a block of the largest size cut from
    ///  a page that was half used ends where the page does
    ASSERT_LE(current_page->cursor, page::kPageSize) << "Current page cursor exceeds page size limit.";
  }

  /// allocation source (bump cursor vs recycled bin) depends on prior tests, so this checks
  ///  the allocation contract (header, counters, usability, recycling), not placement
  TEST_F(arena_test, basic_allocation) {
    arena* a = subsystem<arena>::get();
    ASSERT_NE(a, nullptr);

    const arena::stats before = a->get_stats();

    void* ptr = a->allocate(kTestBlockSize);
    ASSERT_NE(ptr, nullptr) << "Allocation failed for size " << kTestBlockSize;
    verify_alignment(ptr, kAlignment);
    verify_allocation_header(ptr, kTestBlockSize);

    uint64_t& value = *static_cast<uint64_t*>(ptr);
    value = 0xDEADBEEF;  // Fill with a test pattern
    EXPECT_EQ(value, 0xDEADBEEF);

    /// counter deltas are exact here (single-threaded, no other arena users between snapshots)
    const arena::stats allocated = a->get_stats();
    EXPECT_EQ(allocated.total_allocations, before.total_allocations + 1);
    EXPECT_EQ(allocated.live_allocations, before.live_allocations + 1);
    EXPECT_EQ(allocated.requested_memory, before.requested_memory + kTestBlockSize);
    EXPECT_EQ(allocated.used_memory, before.used_memory + expected_block_bytes(kTestBlockSize));

    a->free(ptr, kTestBlockSize);
    const arena::stats freed = a->get_stats();
    EXPECT_EQ(freed.total_allocations, before.total_allocations + 1) << "total_allocations is cumulative and must survive the free.";
    EXPECT_EQ(freed.live_allocations, before.live_allocations);
    EXPECT_EQ(freed.used_memory, before.used_memory);

    /// the free-list is LIFO, so the freed block sits at the head of its bin and the next
    ///  same-size allocation must recycle it
    void* recycled = a->allocate(kTestBlockSize);
    EXPECT_EQ(recycled, ptr) << "Freed block was not recycled for a same-bin allocation.";
    a->free(recycled, kTestBlockSize);
  }

  TEST_F(arena_test, alignment_requirements) {
    void* ptr = allocate_and_verify(kTestBlockSize);
    ASSERT_NE(ptr, nullptr) << "Allocation failed for size " << kTestBlockSize;

    verify_alignment(ptr, kAlignment);
    test_memory_boundaries(ptr, kTestBlockSize);

    // Check that the pointer is aligned to the required alignment
    uintptr_t addr = reinterpret_cast<uintptr_t>(ptr);
    EXPECT_EQ(addr % kAlignment, 0) << "Pointer is not aligned to " << kAlignment << " bytes: " << addr;
  }

  TEST_F(arena_test, null_pointer_deallocation) {
    arena* a = subsystem<arena>::get();
    ASSERT_NO_THROW(a->free(nullptr, kTestBlockSize)) << "Deallocating null pointer should be perfectly safe.";
  }

  TEST_F(arena_test, arena_maintains_16byte_alignment_after_multiple_allocations) {
    const size_t num_allocations = 10;
    std::vector<void*> pointers;

    for (size_t i = 0; i < num_allocations; ++i) {
      void* ptr = allocate_and_verify(rand() % kTestBlockSize + 1);
      ASSERT_NE(ptr, nullptr) << "Allocation failed for size " << kTestBlockSize;
      pointers.push_back(ptr);
    }

    for (void* ptr : pointers) {
      verify_alignment(ptr, kAlignment);
    }
  }

  /// regression: request_region used to lock arena_mutex and then call allocate(),
  ///  which locks it again - this test would hang instead of passing
  TEST_F(arena_test, request_region_returns_usable_memory) {
    arena* a = subsystem<arena>::get();
    ASSERT_NE(a, nullptr);

    void* region = a->request_region(kLargeBlockSize, kAlignment);
    ASSERT_NE(region, nullptr);
    verify_alignment(region, kAlignment);

    std::memset(region, 0xAB, kLargeBlockSize);
    a->free_region(region);
  }

  TEST_F(arena_test, the_largest_request_a_page_gives_is_still_cut_from_a_page) {
    arena* a = subsystem<arena>::get();
    const arena::stats before = a->get_stats();

    void* ptr = a->allocate(arena::kLargestBlockRequest);
    ASSERT_NE(ptr, nullptr);
    verify_allocation_header(ptr, arena::kLargestBlockRequest);
    EXPECT_FALSE(taken_from_the_system(ptr));
    EXPECT_EQ(requested_size_of(ptr), arena::kLargestBlockRequest);
    EXPECT_EQ(a->get_stats().large_allocations, before.large_allocations);

    a->free(ptr, arena::kLargestBlockRequest);
    EXPECT_EQ(a->get_stats().used_memory, before.used_memory);
  }

  /// regression: a request of one byte more ended the process, which is what a texture of
  ///  2048 x 2048 asks for
  TEST_F(arena_test, a_request_over_the_largest_block_is_taken_from_the_system_and_given_back) {
    arena* a = subsystem<arena>::get();
    for (const size_t size : { arena::kLargestBlockRequest + 1, size_t{ 2048 } * 2048 * 4, size_t{ 64 } * 1024 * 1024 }) {
      const arena::stats before = a->get_stats();

      void* ptr = a->allocate(size);
      ASSERT_NE(ptr, nullptr) << size;
      verify_alignment(ptr, kAlignment);
      EXPECT_TRUE(taken_from_the_system(ptr));
      EXPECT_EQ(requested_size_of(ptr), size);

      /// all of it is there to be written
      auto* bytes = static_cast<uint8_t*>(ptr);
      std::memset(bytes, 0x5A, size);
      EXPECT_EQ(bytes[0], 0x5A);
      EXPECT_EQ(bytes[size - 1], 0x5A);

      const arena::stats held = a->get_stats();
      EXPECT_EQ(held.total_allocations, before.total_allocations + 1);
      EXPECT_EQ(held.live_allocations, before.live_allocations + 1);
      EXPECT_EQ(held.requested_memory, before.requested_memory + size);
      EXPECT_EQ(held.large_allocations, before.large_allocations + 1);
      EXPECT_GE(held.large_memory, before.large_memory + size);
      EXPECT_EQ(held.used_memory - before.used_memory, held.large_memory - before.large_memory);

      a->free(ptr, size);
      const arena::stats freed = a->get_stats();
      EXPECT_EQ(freed.live_allocations, before.live_allocations);
      EXPECT_EQ(freed.used_memory, before.used_memory);
      EXPECT_EQ(freed.large_allocations, before.large_allocations);
      EXPECT_EQ(freed.large_memory, before.large_memory);
    }
  }

  TEST_F(arena_test, large_requests_are_freed_in_any_order_and_leave_each_other_alone) {
    arena* a = subsystem<arena>::get();
    const arena::stats before = a->get_stats();

    const size_t sizes[] = { size_t{ 17 } * 1024 * 1024, size_t{ 20 } * 1024 * 1024, size_t{ 33 } * 1024 * 1024, size_t{ 18 } * 1024 * 1024 };
    uint8_t* held[4] = {};
    for (size_t i = 0; i < 4; ++i) {
      held[i] = static_cast<uint8_t*>(a->allocate(sizes[i]));
      ASSERT_NE(held[i], nullptr);
      std::memset(held[i], static_cast<int32_t>(0x10 + i), sizes[i]);
    }
    EXPECT_EQ(a->get_stats().large_allocations, before.large_allocations + 4);

    const auto is_whole = [&](size_t i) -> bool {
      const uint8_t pattern = static_cast<uint8_t>(0x10 + i);
      return held[i][0] == pattern && held[i][sizes[i] / 2] == pattern && held[i][sizes[i] - 1] == pattern;
    };
    /// one from the middle of the arena's list, then its head, then its tail
    a->free(held[1]);
    EXPECT_TRUE(is_whole(0) && is_whole(2) && is_whole(3));
    a->free(held[3], sizes[3]);
    EXPECT_TRUE(is_whole(0) && is_whole(2));
    a->free(held[0]);
    EXPECT_TRUE(is_whole(2));
    EXPECT_EQ(a->get_stats().large_allocations, before.large_allocations + 1);
    a->free(held[2]);

    const arena::stats after = a->get_stats();
    EXPECT_EQ(after.large_allocations, before.large_allocations);
    EXPECT_EQ(after.large_memory, before.large_memory);
    EXPECT_EQ(after.used_memory, before.used_memory);
  }

  /// what stopped the engine as a model was imported: a list that grows past the largest block
  TEST_F(arena_test, a_list_grows_past_the_largest_block_and_keeps_what_is_in_it) {
    arena* a = subsystem<arena>::get();
    const arena::stats before = a->get_stats();
    {
      constexpr size_t kCount = 3'000'000;
      ostd::vector<uint64_t> list;
      for (size_t i = 0; i < kCount; ++i) {
        list.push_back(i * 3);
      }
      ASSERT_EQ(list.size(), kCount);
      EXPECT_GT(list.capacity() * sizeof(uint64_t), arena::kLargestBlockRequest);
      EXPECT_EQ(list.front(), 0u);
      EXPECT_EQ(list[kCount / 2], (kCount / 2) * 3);
      EXPECT_EQ(list.back(), (kCount - 1) * 3);
      EXPECT_EQ(a->get_stats().large_allocations, before.large_allocations + 1);
    }
    EXPECT_EQ(a->get_stats().large_allocations, before.large_allocations);
    EXPECT_EQ(a->get_stats().large_memory, before.large_memory);
  }

  TEST_F(arena_test, large_requests_from_several_threads_at_once) {
    arena* a = subsystem<arena>::get();
    const arena::stats before = a->get_stats();

    constexpr size_t kThreads = 4;
    constexpr size_t kRounds = 12;
    std::atomic<size_t> wrong = 0;
    {
      std::vector<std::jthread> threads;
      for (size_t t = 0; t < kThreads; ++t) {
        threads.emplace_back([t, &wrong]() {
          for (size_t round = 0; round < kRounds; ++round) {
            const size_t size = arena::kLargestBlockRequest + 1 + (t * 1024 + round) * 4096;
            auto* bytes = static_cast<uint8_t*>(arena::allocate(size));
            const uint8_t pattern = static_cast<uint8_t>(t * 16 + round);
            bytes[0] = pattern;
            bytes[size - 1] = pattern;
            std::this_thread::yield();
            if (bytes[0] != pattern || bytes[size - 1] != pattern) {
              ++wrong;
            }
            arena::free(bytes, size);
          }
        });
      }
    }
    EXPECT_EQ(wrong.load(), 0u);

    const arena::stats after = a->get_stats();
    EXPECT_EQ(after.large_allocations, before.large_allocations);
    EXPECT_EQ(after.large_memory, before.large_memory);
    EXPECT_EQ(after.total_allocations, before.total_allocations + kThreads * kRounds);
  }

}  // namespace other
