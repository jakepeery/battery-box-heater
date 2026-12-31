// Free memory that data can actually use.
//
// ESP.getFreeHeap() and ESP.getMaxAllocHeap() also count about 43 KB of instruction memory on
// this chip, which new and malloc can't use. With them, the web server's low-memory check
// passed while a 2.6 KB reply couldn't be allocated, and the controller crashed (2026-12-28).
#pragma once
#include <esp_heap_caps.h>

namespace memory {

constexpr uint32_t USABLE = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;

inline uint32_t total() { return heap_caps_get_total_size(USABLE); }
inline uint32_t freeNow() { return heap_caps_get_free_size(USABLE); }
inline uint32_t lowest() { return heap_caps_get_minimum_free_size(USABLE); }  // since the start
inline uint32_t largestBlock() { return heap_caps_get_largest_free_block(USABLE); }

}  // namespace memory
