# pj_scripting technical notes

What was observed, measured or reasoned behind the current code, with the conditions where they were recorded and the
change that would make it worth looking again. How the code works is in [ARCHITECTURE.md](./ARCHITECTURE.md). The
on-demand scripts' per-run costs and limits (binder cost per element, native operation cost per point, per-run setup,
allocation-cap overhead) are in `docs/derived_objects/ARCHITECTURE.md` "Reference numbers".

## CPython is linked shared

- **Observed:** with a static libpython, every stdlib C extension (`lib-dynload/*.so`: `math`, `zlib`, `_socket`, ...)
  failed to import with `undefined symbol: PyFloat_Type`. The extensions carry no copy of the interpreter and resolve
  `Py*` against the process when they are `dlopen`ed. `pj_app` links `--exclude-libs,ALL`, which marks static-archive
  symbols hidden, and ELF visibility only narrows, so `-rdynamic` cannot export them again. A shared libpython is not a
  static archive, so the flag does not touch it and the anti-interposition guard stays in force.
- **What the code does:** `cpython/*:shared=True` in `conanfile.txt` (on Windows the Conan recipe forces it anyway).
  `pj_app`'s `ExportedSymbolsGuard` test and `--selftest-python`, run against the packaged builds, pin both ends.
- **Dev caveat:** a user `LD_LIBRARY_PATH` naming another `libpython3.12.so.1.0` shadows the Conan one; the AppImage
  is immune (`AppRun.sh` puts `$APPDIR/usr/lib` first).
- **Re-test:** when the link flags of `pj_app` or the CPython packaging change.

## Time rebasing

- **Reasoning, with the arithmetic:** an absolute epoch in nanoseconds is about 2^60, so a double (53-bit mantissa)
  steps by 2^8 = 256 ns there and two samples 100 ns apart collapse to the same value. A double of seconds since the
  first sample steps by about 0.45 ps after an hour and stays at or under 1 ns up to about 97 days (2^23 s).
  `lua_time_precision_test.cpp` pins the 100 ns case through the node and shows the naive subtraction vanishing.
- **Consequence for the builtins:** quantities derived from a double time stay exact only inside that range
  ([FILTER_CLASS.md](./FILTER_CLASS.md) "Double-only engine limitations").

## Validate wait

- **What the code does:** `checkOnDemandScriptPython` waits `kPythonValidateWaitMillis` (100 ms) for its throwaway
  compile, then answers "unchecked" (the first run reports the error anyway).
- **Why 100 ms (reasoning from the figures below, not tuned):** an uncontended compile of a short script takes under
  1 ms natively and a few ms in the browser, so 100 ms is about 100 times that; it also covers 20 GIL switch intervals
  (5 ms each) behind a running pure-Python script, yet stays within what a check button may freeze the browser's main
  thread for. The interpreter's boot (0.13-0.24 s in the browser; machine not recorded) does not fit, so the first
  validate of a session boots it on the helper thread and is most likely unchecked.
- **Re-test:** if validate answers "unchecked" often after the boot, or the browser freeze is measured.

## Python allocation cap

- **Block table hash.** The cap keeps one record per live block in a table keyed by address shifted right by 4 (blocks
  are 16-byte aligned). The shift keeps neighbouring blocks in neighbouring buckets, which a loop of small allocations
  fills and empties in order; a mixing hash scattered them across cache lines and measured 2 to 4 times slower with a
  million live blocks. Homogeneous blocks of a few hundred bytes alias onto every n-th bucket and probe a few steps
  further: 1.3 times the bare loop. Machine not recorded. Re-test (and mix the high bits) if that aliasing shows in a
  profile.
- **Small blocks are always served.** CPython 3.12.7's `MAKE_FUNCTION` releases the code object twice when the function
  cannot be allocated (`Py_DECREF(codeobj)` then `goto error`; fixed in 3.14), so a refused small allocation crashes
  the interpreter. The cap therefore refuses only blocks of `kSmallestRefusedBlock` (1 KiB) or more, and a run of small
  objects is stopped at twice the cap by an asynchronous `MemoryError`. Re-test when the bundled CPython moves past the
  fix.
- **Single GIL.** The table's bookkeeping takes no lock under the GIL (the MEM and OBJ domains), which assumes one
  GIL: a script that creates a subinterpreter with its own GIL could break it. Accepted because scripts are trusted
  input. A free-threaded CPython has no such GIL; the per-domain flag in the table must then be false everywhere.

## Watchdog and helper threads are never joined

- **Observed (Windows):** joining a thread at process exit deadlocks under the loader lock. The Python watchdog and the
  helper thread are started on first use and never joined, so their code must stay in a library the executable links,
  never an unloadable plugin.
- **Observed (browser):** a thread created while the main thread waits on it never starts, because Emscripten spawns its
  worker only once the main thread yields. `pj_app/src/main.cpp` calls `prestartPythonHelper()` at startup.

## `bandPower` memory

- **Observed:** pocketfft's Bluestein path (lengths with a large prime factor) needs about 76 bytes per sample in
  float32 (about 152 in double). Above a memory budget (700 MB desktop, 350 MB in the browser;
  `kBandPowerMemoryBudgetBytes`) the series is truncated to the largest even 11-smooth length, which needs about 12
  bytes per sample and drops well under 1% of the samples. The rule is `toolbox_fft`'s `fftLength` in
  pj-official-plugins, so a rule matches the plugin.
- **Precision:** the FFT runs in float32, about 1e-7 relative accuracy. Re-test if a rule needs more.

## Marker rule fuel

- **Observed:** a marker rule's fuel is spent at every Luau call and loop back-edge, so the longest series a rule can
  scan depends on its per-sample calls. Largest series under the fixed fuel alone (`BudgetLimits::setup_fuel`,
  default 20M, with `series_sample_fuel` at 0; one series, values switching every 1000 samples), and the time at that
  size:

  | Rule | Samples | Time |
  |---|---|---|
  | hand-written `startMarker`/`closeMarker` loop over `s:at(i)` | ~10M | 1.4 s |
  | `when(s):backgroundColor({...})` (value table) | ~10M | 0.5 s |
  | `when(s, above(x)):backgroundColor(...)` (any built-in condition) | ~10M | 0.5 s |
  | `when(s):backgroundColor(fn)`, `fn` returning an opts table | ~4M | 0.5 s |

- **What the code does about it:** the prelude reads samples through a native returning `t, v` (`s:at` builds a table
  per sample, about 80% of a scan's time), tests built-in conditions and indexes value tables inline in one loop,
  calls the action only where the result changes, and compares opts tables field by field without a loop. A version
  that called a closure per sample for the condition and another for the action reached 2.2M to 3.3M samples.
- **Per-sample cost:** a scan spends 2.0 fuel units per sample with a built-in condition or a hand-written `s:at(i)`
  loop, and 4.0 with a condition function such as the Marker Editor's Spike (`math.abs` inside it costs nothing:
  Luau runs it as a fastcall). Measured by bisecting `setup_fuel` over 200k samples.
- **What the code does about it:** each series a rule opens adds `BudgetLimits::series_sample_fuel` per sample, once
  per series (`l_series`), sized at twice a condition function's cost. The Spike rule over 5M samples then runs in
  ~0.5 s, and `local s = series("v") while true do end` over the same series still ends with the budget error in
  ~0.2 s.
- **Conditions:** desktop x86_64, `-O2`, Luau as pinned in `conanfile.txt`, measured with a scratch program and a
  scratch test over `pj_scripting_core`. Re-test if the fuel accounting or the Luau pin changes, or if a rule over
  long recordings hits "script exceeded its instruction budget"; a native scan loop would lift the limit to the
  condition function's own cost.

## Native point-cloud operations

- **Compaction visits set bits only.** A per-record bit test mispredicts on a real scan and cost twice the predicate
  pass (`record_walk.h`; scan and machine not recorded).
- **Struct-view recycling (Python binder).** A list walk frees and allocates one view block per element, and the
  allocator round trip was about a third of a list-element read (`python_object_binder.cpp`; conditions not recorded).
  Freed blocks are reused within a run and emptied at its end.
- **`downsample` sorts points by cube,** the main cost of the operation ("Reference numbers" in the derived-objects
  architecture); a radix sort over the key bits the cloud's extent uses is the upgrade if it shows in a profile.

## Windowed builtin filters

- **Measured (2026-12-07, i7-13700H, Linux, Release, `WindowedFiltersBench.NsPerSample` with `PJ_BENCH=1`: 200k
  samples through `LuaSisoTransform::calculateNextPoint`):** with running sums `moving_average`, `moving_rms` and
  `moving_variance` cost 360-380 ns per sample at window 100 and at window 1000, against 141 ns for `derivative`. The
  re-summing implementation they replace (kept in `builtin_golden_test.cpp` as the oracle) cost 1.6, 2.2 and 3.1 µs
  per sample at window 100 and 12.5, 18.6 and 27.7 µs at window 1000; `outlier_removal` went from 360 to 214 ns. Eager
  filters advance on the GUI thread at every flush of a file load, so this was GUI time. A constant signal (0.1, and
  1e6 + 0.1) costs 370-390 ns at both windows.
- **Constant windows (same bench):** a constant that is not dyadic leaves the rebuilt centre a few ulps off it, every
  value the same distance from the centre, and the drift test (mean more than three standard deviations from the
  centre) true at every sample: the sums were rebuilt at every sample, 5.2 µs at window 100 and 47.5 µs at window
  1000, slower than the re-sum. The drift test now also requires the mean to sit more than 1e-12 of the centre away
  from it; `WindowedFiltersEquivalence.ConstantSignalRebuildsOnlyPeriodically` counts the evictions between
  rebuilds, which the outputs alone cannot show.
- **Numerical traps, and what the code does (`builtin_filters.luau`, the comment above `initWindow`):** sums are
  shifted by a centre `k` and rebuilt from the ring every `window` evictions, when the mean drifts more than three
  standard deviations from `k`, and when the sum of squares falls below a thousandth of its peak since the last rebuild.
  Without the last two, a step of 1e6 over noise of 1e-3 left the variance off by 2% (the equivalence test fails);
  without any rebuild, drift fails it too. Values that are not finite or whose square overflows stay out of the sums,
  and the window is re-summed oldest first while one is in it, so NaN and Inf outputs match the re-sum exactly (finite
  values beyond 1e150 of both signs cancel differently in another order).
- **Re-test:** if the filter node's per-call overhead changes (the 140 ns floor dominates now), or if a signal shape
  shows a mismatch against the oracle: `WindowedFiltersEquivalence.*` compares within 1e-9 plus the oracle's own
  rounding floor.

## Luau native codegen

- **Measured (2026-12-31, i7-13700H, Linux, Release, `PJ_BENCH=1`, `StandaloneCodeGenContext`):**
  - `WindowedFiltersBench.NsPerSample` (total runtime 9.26 s → 5.77 s): `moving_average` w=100 bundled 258 → 111 ns
    (plain 1215 → 756 ns), w=1000 bundled 196 → 117 ns (plain 7880 → 6056 ns); `moving_rms` w=100 bundled
    202 → 115 ns (plain 1408 → 689 ns), w=1000 bundled 200 → 114 ns (plain 12835 → 5515 ns); `moving_variance`
    w=100 bundled 205 → 115 ns (plain 1761 → 1291 ns), w=1000 bundled 198 → 114 ns (plain 16784 → 11418 ns);
    constant signals 195–210 → 111–126 ns.
  - `ObjectScriptBench.SetupAndListIteration`: per-call setup stayed flat at 5.1 µs (`lua_ref` + `lua_clonefunction`
    reuses the compiled closure without re-running `luau_load` or `CodeGen::compile`), and 100k-element list iteration
    dropped 17.01 → 10.51 ms (local `list`) and 21.12 → 14.99 ms (field lookup). `SandboxedStateShareOfATrivialRun`
    stayed 5.2 → 5.3 µs.
- **Design choices and why:**
  - `StandaloneCodeGenContext` + `lua_clonefunction` over `ThreadState::L` replaces a per-thread `SharedCodeGenContext`
    + anchor VM: the latter added a second `lua_State*`, double `luau_load` on misses, and `luau_load` on hits
    (measured 5.1 → 9.5 µs trivial per-call setup). Because cached closures keep `env = state.L->gt` (frozen stdlib) and
    `lua_clonefunction` binds each clone to the run thread's writable `L->gt`, runs stay isolated.
  - `CodeAllocator::deallocate` never frees or reuses pages, so `object_script.cpp` caches compiled closures LRU (32
    entries, bytecode ≤ 64 KiB) and drops `ThreadState` on `AllocationFailed` when prior modules exist; an oversized
    single script failing on an empty pool goes into `skip_jit` instead of thrashing.
  - Standalone block size is 128 KiB (multiple of macOS arm64's 16 KiB page size; avoids committing Luau's 4 MiB
    default per filter instance on Windows `VirtualAlloc`). On-demand scripts use 512 KiB blocks / 16 MiB cap.
  - MSan stays interpreted because uninstrumented JIT machine code produces false uninitialized-memory reports.
  - macOS hardened runtime requires `com.apple.security.cs.allow-jit` for `MAP_JIT` executable pages.
- **Re-test:** when the Luau pin changes (especially if `CodeAllocator` gains page reuse or `budgetInterrupt` overhead
  changes), or on macOS arm64 / Windows x64 CI after enabling `allow-jit`.
