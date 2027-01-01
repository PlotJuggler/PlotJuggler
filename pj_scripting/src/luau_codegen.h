// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
//
// Desktop native-codegen helpers for Luau (filters, marker rules, and on-demand object scripts).
// Header-only and free of pj_datastore, pj_tf, and Qt so pj_scripting_core stays standalone (conanfile.py).
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

struct lua_State;

// MSan treats uninstrumented JIT machine code as uninitialized writes, so codegen stays off under MSan.
#if defined(PJ_LUAU_CODEGEN)
#if defined(__has_feature)
#if __has_feature(memory_sanitizer)
#define PJ_LUAU_CODEGEN_ACTIVE 0
#else
#define PJ_LUAU_CODEGEN_ACTIVE 1
#endif
#else
#define PJ_LUAU_CODEGEN_ACTIVE 1
#endif
#else
#define PJ_LUAU_CODEGEN_ACTIVE 0
#endif

#if PJ_LUAU_CODEGEN_ACTIVE
#include "Luau/CodeGen.h"
#endif

namespace PJ::scripting::detail {

// 128 KiB is a multiple of macOS arm64's 16 KiB page size and keeps Windows VirtualAlloc(MEM_COMMIT) from committing
// Luau's 4 MiB default per filter instance.
inline constexpr std::size_t kStandaloneBlockSize = std::size_t{128} << 10;
inline constexpr std::size_t kStandaloneMaxTotalSize = std::size_t{8} << 20;

// Larger per-thread pool for cached on-demand object scripts. Luau's CodeAllocator never reuses freed pages, so once
// a thread fills kObjectMaxTotalSize, object_script.cpp closes and recreates its ThreadState.
inline constexpr std::size_t kObjectBlockSize = std::size_t{512} << 10;
inline constexpr std::size_t kObjectMaxTotalSize = std::size_t{16} << 20;

enum class CodeGenStatus {
  kCompiled,
  kAllocationFailed,
  kSkipped,
};

// Process-wide counter of native compilations that bound at least one function (for tests).
inline std::atomic<std::uint64_t>& codegenCompiledCount() {
  static std::atomic<std::uint64_t> count{0};
  return count;
}

inline bool codegenSupported() {
#if PJ_LUAU_CODEGEN_ACTIVE
  static const bool supported = Luau::CodeGen::isSupported();
  return supported;
#else
  return false;
#endif
}

// Attaches a standalone native-codegen context to `L` when the host CPU and OS support it; leaves execution on the
// interpreter otherwise (for example, pre-AVX x86-64 CPUs or denied executable pages). Luau deletes the context
// automatically inside lua_close(L).
inline void enableStandaloneCodeGen(
    lua_State* L, std::size_t block_size = kStandaloneBlockSize, std::size_t max_total_size = kStandaloneMaxTotalSize) {
#if PJ_LUAU_CODEGEN_ACTIVE
  if (L != nullptr && codegenSupported()) {
    Luau::CodeGen::create(L, block_size, max_total_size, nullptr, nullptr);
  }
#else
  (void)L;
  (void)block_size;
  (void)max_total_size;
#endif
}

// Compiles the Luau function at stack slot `idx` and its nested functions natively when codegen is enabled on `L`.
// Returns kCompiled only when at least one function was actually bound (Luau returns Success with empty output when
// every proto fails lowering or hits a heuristic limit).
inline CodeGenStatus compileStandaloneNative(lua_State* L, int idx) {
#if PJ_LUAU_CODEGEN_ACTIVE
  if (L == nullptr || !Luau::CodeGen::isNativeExecutionEnabled(L)) {
    return CodeGenStatus::kSkipped;
  }
  Luau::CodeGen::CompilationStats stats{};
  const Luau::CodeGen::CompilationResult res = Luau::CodeGen::compile(L, idx, 0, &stats);
  if (res.result == Luau::CodeGen::CodeGenCompilationResult::AllocationFailed) {
    return CodeGenStatus::kAllocationFailed;
  }
  if (res.result == Luau::CodeGen::CodeGenCompilationResult::Success && stats.functionsBound > 0) {
    codegenCompiledCount().fetch_add(1, std::memory_order_relaxed);
    return CodeGenStatus::kCompiled;
  }
  return CodeGenStatus::kSkipped;
#else
  (void)L;
  (void)idx;
  return CodeGenStatus::kSkipped;
#endif
}

}  // namespace PJ::scripting::detail
