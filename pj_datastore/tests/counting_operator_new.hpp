// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
//
// Replaces the global operator new and delete with ones that count allocations, for the executables that measure what
// the store allocates. Replacement functions are not inline: include this header in exactly one source file of an
// executable, or the link fails on duplicate symbols. pj_datastore is a static library, so its allocations go through
// these too, on MSVC as well. Not for sanitizer builds: their runtimes own operator new.

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <new>

namespace PJ::test {

struct AllocationCounts {
  uint64_t all = 0;
  uint64_t large = 0;  // of at least the size countAllocationsOfAtLeast() set
};

namespace detail {
inline std::atomic<uint64_t> allocations{0};
inline std::atomic<uint64_t> large_allocations{0};
inline std::atomic<std::size_t> large_size{std::numeric_limits<std::size_t>::max()};

inline void note(std::size_t size) noexcept {
  allocations.fetch_add(1, std::memory_order_relaxed);
  if (size >= large_size.load(std::memory_order_relaxed)) {
    large_allocations.fetch_add(1, std::memory_order_relaxed);
  }
}

inline void* allocate(std::size_t size) noexcept {
  note(size);
  return std::malloc(size == 0 ? 1 : size);
}

inline void* allocateAligned(std::size_t size, std::align_val_t align) noexcept {
  note(size);
  const auto alignment = static_cast<std::size_t>(align);
#if defined(_MSC_VER)
  return _aligned_malloc(size == 0 ? 1 : size, alignment);
#else
  void* p = nullptr;
  return posix_memalign(&p, alignment < sizeof(void*) ? sizeof(void*) : alignment, size == 0 ? 1 : size) == 0 ? p
                                                                                                              : nullptr;
#endif
}

inline void freeAligned(void* p) noexcept {
#if defined(_MSC_VER)
  _aligned_free(p);
#else
  std::free(p);
#endif
}
}  // namespace detail

/// From now on, counts allocations of `bytes` or more apart in AllocationCounts::large.
inline void countAllocationsOfAtLeast(std::size_t bytes) noexcept {
  detail::large_size.store(bytes, std::memory_order_relaxed);
}

[[nodiscard]] inline AllocationCounts allocationCounts() noexcept {
  return {
      detail::allocations.load(std::memory_order_relaxed), detail::large_allocations.load(std::memory_order_relaxed)};
}

}  // namespace PJ::test

void* operator new(std::size_t size) {
  if (void* p = PJ::test::detail::allocate(size)) {
    return p;
  }
  throw std::bad_alloc();
}
void* operator new[](std::size_t size) {
  if (void* p = PJ::test::detail::allocate(size)) {
    return p;
  }
  throw std::bad_alloc();
}
void* operator new(std::size_t size, const std::nothrow_t& /*tag*/) noexcept {
  return PJ::test::detail::allocate(size);
}
void* operator new[](std::size_t size, const std::nothrow_t& /*tag*/) noexcept {
  return PJ::test::detail::allocate(size);
}
void* operator new(std::size_t size, std::align_val_t align) {
  if (void* p = PJ::test::detail::allocateAligned(size, align)) {
    return p;
  }
  throw std::bad_alloc();
}
void* operator new[](std::size_t size, std::align_val_t align) {
  if (void* p = PJ::test::detail::allocateAligned(size, align)) {
    return p;
  }
  throw std::bad_alloc();
}
void* operator new(std::size_t size, std::align_val_t align, const std::nothrow_t& /*tag*/) noexcept {
  return PJ::test::detail::allocateAligned(size, align);
}
void* operator new[](std::size_t size, std::align_val_t align, const std::nothrow_t& /*tag*/) noexcept {
  return PJ::test::detail::allocateAligned(size, align);
}

void operator delete(void* p) noexcept {
  std::free(p);
}
void operator delete[](void* p) noexcept {
  std::free(p);
}
void operator delete(void* p, std::size_t /*size*/) noexcept {
  std::free(p);
}
void operator delete[](void* p, std::size_t /*size*/) noexcept {
  std::free(p);
}
void operator delete(void* p, const std::nothrow_t& /*tag*/) noexcept {
  std::free(p);
}
void operator delete[](void* p, const std::nothrow_t& /*tag*/) noexcept {
  std::free(p);
}
void operator delete(void* p, std::align_val_t /*align*/) noexcept {
  PJ::test::detail::freeAligned(p);
}
void operator delete[](void* p, std::align_val_t /*align*/) noexcept {
  PJ::test::detail::freeAligned(p);
}
void operator delete(void* p, std::size_t /*size*/, std::align_val_t /*align*/) noexcept {
  PJ::test::detail::freeAligned(p);
}
void operator delete[](void* p, std::size_t /*size*/, std::align_val_t /*align*/) noexcept {
  PJ::test::detail::freeAligned(p);
}
void operator delete(void* p, std::align_val_t /*align*/, const std::nothrow_t& /*tag*/) noexcept {
  PJ::test::detail::freeAligned(p);
}
void operator delete[](void* p, std::align_val_t /*align*/, const std::nothrow_t& /*tag*/) noexcept {
  PJ::test::detail::freeAligned(p);
}
