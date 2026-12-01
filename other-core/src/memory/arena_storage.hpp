/**
 * \file memory/arena_storage.hpp
 **/
#ifndef OTHER_CORE_MEMORY_ARENA_STORAGE_HPP
#define OTHER_CORE_MEMORY_ARENA_STORAGE_HPP

#include <vector>

#include "memory/page.hpp"

namespace other {

  class frame_allocator;

  struct arena_storage {
    static inline constexpr size_t kMaxPages = 64;
    static inline constexpr size_t kMaxMemoryAllowed = kMaxPages * page::kPageSize;

    void cleanup(size_t page_count);
    void finalize();

    page* allocate_page(size_t idx);
    void free_page(size_t index);

    page* get_page(size_t idx);

    page* create_page();
    void destroy_page(page* p);

    frame_allocator* get_frame_allocator();

   private:
#ifdef OTHER_TEST_ENVIRONMENT
    friend class arena_test;
#endif
    // core arena
    page* pages[kMaxPages];
    // memory pools and other that want to manage their own memory
    /// a plain container, and it cannot be the arena's: this is the arena's own record of
    ///  its pages. it is changed with the arena's lock held, and the arena's containers
    ///  ask the arena for memory, which takes that lock again: the thread would wait for
    ///  itself. it is also needed to make the pages the arena's containers would be cut from
    std::vector<page*> requested_pages;
    frame_allocator* current_frame_allocator = nullptr;
  };

}  // namespace other

#endif  // OTHER_CORE_MEMORY_ARENA_STORAGE_HPP