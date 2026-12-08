<!-- SPDX-License-Identifier: MPL-2.0 -->

# Sanitizer lanes

PJ4's four build lanes are `none`, `asan` (ASan + UBSan), `tsan`
(ThreadSanitizer) and `msan` (MemorySanitizer).
`build.sh` and `packaging/appimage/build_in_docker.sh` accept
`--sanitize none|asan|tsan|msan`, `test.sh` accepts `none|asan|tsan` (the `msan`
lane runs its tests inside `build.sh`); `PJ_SANITIZE` is the environment
equivalent and the command-line option wins. The default is `none`.

| Diagnostic lane | Selector | Build tree | Coverage |
| --- | --- | --- | --- |
| ASan + UBSan | `asan` | `build/asan` | Memory access, lifetimes, leaks, undefined behavior and vector bounds; full test suite. |
| ThreadSanitizer (TSan) | `tsan` | `build/tsan` | The app and the whole configured test suite; plugins and SDK via the container. |
| MemorySanitizer (MSan) | `msan` | `build/msan` | The Qt-free `pj_datastore` closure only. |

## One builder image, two compilers

CI and the container wrapper run every diagnostic lane in the existing
`pj4-appimage-builder` container (Ubuntu 22.04); a host without Clang runs `asan`
and `tsan` with its own GCC (see the GCC fallback below). There is no
sanitizer-specific image: the local builder already contains Qt and the
Release Conan dependency closure, and every lane reuses them. The instrumented
lanes rebuild PJ4 and the pinned SDK from source.

| Lanes | Compiler |
| --- | --- |
| Ordinary builds, packaging, release | **GCC 11.4**, the image default and the compiler PJ4 ships with |
| `asan`, `tsan`, `msan` | **Clang 22** from LLVM's apt repository, provisioned per run |
| `asan`, `tsan` on a host without a recent enough Clang | the host **GCC** (the GCC fallback below) |

The instrumented lanes do not use GCC 11:

- **ThreadSanitizer.** GCC 11's TSan runtime has no `pthread_cond_clockwait`
  interceptor (GCC PR 101978), and GCC 11's libstdc++ uses exactly that call for
  every `condition_variable::wait_for` on `steady_clock`. TSan never sees the
  wait release the mutex and reports a *double lock* at the next lock of it.
  Clang's runtime intercepts the call.
- **MemorySanitizer** exists only in Clang.
- **One compiler for all instrumentation.** Code instrumented for one compiler's
  sanitizer runtime cannot be loaded into a process running another's, so the
  app, the SDK sources and the plugins are all built with the same Clang. The
  GCC fallback keeps that rule by building no plugins: its process holds only
  GCC-instrumented code.

Clang comes from LLVM's apt repository (apt.llvm.org), not from Ubuntu 22.04's
archive, whose newest is clang-15. Clang 15 fails twice: it cannot compile C++20
lambda captures of structured bindings, which the plugins use, and its shared
ThreadSanitizer runtime crashes at startup. The instrumented lanes need that
shared runtime (see [`PjSanitizers.cmake`](../cmake/PjSanitizers.cmake)): `pj_app`
links `--exclude-libs,ALL` and the SDK links every plugin and parser module with
`-z defs`, and neither works with Clang's default static runtime. Only the major
version is pinned (`PJ_SANITIZER_CLANG_VERSION`): apt.llvm.org publishes point
releases of that branch, so the exact build can move within it.

Clang compiles against the image's **GCC 11 libstdc++ headers**, the ones the
shipped build and the prebuilt Qt and Conan packages use, so instrumented binaries
link against the unchanged dependency closure. The Conan profile stays GCC 11 for
the same reason: only PJ4, the SDK sources and the plugin targets are compiled by
Clang.

The commands below run from the checkout root in a prepared builder shell,
with Qt available under `.qt/<PJ_QT_VERSION>/gcc_64` and the Conan cache
available. Test-only shells use `--entrypoint bash`: the default container
entrypoint always builds and packages an AppImage. See the
[AppImage build guide](../packaging/appimage/README.md#build--verify-in-docker)
for the existing builder and packaging setup. Keep each tree in its build
environment; Conan paths embedded by a container build need that container at
test time too.

CI runs the three lanes as one matrix job in `.github/workflows/sanitizers.yml`,
off the pull-request path: nightly on the default branch, skipped when it has
not moved since the previous nightly run (`main-changed.yml`), and on manual
dispatch. It uses the same `ubuntu-22.04` runner as `linux-ci.yml`,
restoring its Qt and Conan caches; each lane has its own ccache key so
instrumented objects cannot seed another lane, and only nightly runs save it.
After its suite, the ASan lane runs the operation driver
(`pj_app/tests/operation_driver_test.cpp`) on seeds that change every run,
through `scripts/ci/operation_driver_seeds.sh`: the test binary with
`test.sh`'s environment and a time budget per seed, since ctest's per-case
timeout is shorter than a long sequence under ASan. A failing seed, or one
whose run did not reach the driver's closing line, is reported with the
`PJ_DRIVER_SEED` and `PJ_DRIVER_STEPS` values that replay it:
`scripts/ci/operation_driver_seeds.sh asan <seed> 1 <steps>`.

Modern host kernels can give sanitizer runtimes an incompatible address-space
layout, causing startup aborts before any test runs. The sanitizer CI job
includes this host-side setting; apply it on the Docker host when needed too:

```bash
sudo sysctl -w vm.mmap_rnd_bits=28
```

Clang is installed per run, **not baked into the builder image**: baking it
would force every developer through an image rebuild that re-bakes Qt and the
whole Conan closure. `build_in_docker.sh` adds apt.llvm.org and installs
`clang-<v>` with `libclang-rt-<v>-dev` (the sanitizer runtimes) and `llvm-<v>`
(for `llvm-symbolizer`, linked onto `PATH`) in both the plugin and the app
container of every instrumented lane (`PJ_SANITIZER_CLANG_VERSION`, default
`22`); the CI sanitizer job does the same on the runner. The symbolizer is not
optional: GCC's runtimes symbolize internally, Clang's only through an external
`llvm-symbolizer`. Without it every frame is a bare address, and no `leak:` or
`race:` suppression can match one. The `msan` lane additionally builds its instrumented libc++ into a
persistent volume, once per LLVM release: the build is stamped with the
compiler's version and redone when that changes.

## Local lanes without Clang: the GCC fallback

`build.sh --sanitize asan|tsan` compiles with Clang when `clang++` on `PATH` is at
least `PJ_SANITIZER_CLANG_VERSION` (the pinned major, default 22). Otherwise it
compiles with the host GCC when `gcc` and `g++` are at least `SANITIZER_GCC_MIN`
(15, the oldest verified), prints one line naming GCC and why Clang was passed
over (`PJ_DRY_RUN=1` shows it too), and refuses anything older with the reason.
`msan` always needs Clang. Apart from the compiler the lane is the Clang lane: the
same Conan install and CMake configure, the same `build/asan` and `build/tsan`
trees, ccache, and `test.sh --sanitize`. A tree changes compiler when a suitable
`clang++` appears on or leaves `PATH`; CMake then resets the cache and the tree
rebuilds from scratch.

```bash
./build.sh --sanitize asan
./test.sh --sanitize asan -j4 -R '^pj_datastore_tests\.'
./build.sh --sanitize tsan              # builds, then runs the whole suite
./test.sh --sanitize tsan -j4 -R 'engine_concurrency|engine_thread_safety'
```

GCC 15's TSan runtime intercepts `pthread_cond_clockwait`, so the GCC 11 false
double lock above does not occur. GCC links its own shared `libasan`/`libtsan`,
which is what `PjSanitizers.cmake` asks Clang for with `-shared-libsan`. Limits:

- **No `msan`**: MemorySanitizer exists only in Clang.
- **PJ4 and the SDK only.** Plugins built by the container's Clang cannot load
  into a GCC-instrumented process; plugin coverage stays with
  `build_in_docker.sh`.
- **Suppression names.** GCC's runtime symbolizes with its built-in symbolizer,
  which prints an inlined frame by its short name (`impl`, `runFunctor`), so the
  per-site `race:` entries in `tsan.supp`, written against Clang's qualified
  `QCallableObject<…>` frames, never match. CMake records the compiler as
  `PJ_TSAN_COMPILER_ID` in the tree's cache, and for a GNU tree `test.sh` appends
  [`tsan-gcc.supp`](../cmake/sanitizers/tsan-gcc.supp), the GCC twins of those
  entries, writing the joined file to `build/tsan/tsan-gcc-combined.supp` (TSan
  reads one suppressions file). Clang trees and CI never read it. A hand-written
  `TSAN_OPTIONS` on a GCC tree replaces that default and must name the joined
  file itself. A report from a queued call's destruction (`~QCallableObject`,
  `impl`, then the lambda's destructor) names its site only by file and line, so
  no twin matches it and GCC reports it: check it against the site's entry in
  `tsan.supp`, or rerun the case on the Clang lane, before treating it as a new
  race.
- **Uninstrumented-library noise.** A TSan report whose stack has no PJ4 frame,
  such as one in `dbus_connection_get_is_connected` inside `libdbus`, comes from
  uninstrumented libraries and is not a PJ4 race. Its usual cause is a session's
  `QT_IM_MODULES=…;ibus` loading Qt's D-Bus input plugin, which `test.sh` clears.
  Run a Qt binary by hand under TSan with `setarch -R` and without
  `QT_IM_MODULES`, as `test.sh` does.

## Ordinary build (`none`)

```bash
./build.sh --sanitize none
./test.sh --sanitize none --timeout 120
```

This uses `build/` without compiler sanitizers. `test.sh` supplies its headless
Qt environment but adds no sanitizer runtime defaults.

## ASan + UBSan

```bash
./build.sh --sanitize asan
./test.sh --sanitize asan --timeout 120
```

Always run this suite through `test.sh`: it selects `build/asan` and installs
the runtime environment and suppression paths. Bare CTest neither selects
that tree nor supplies those defaults. Extra arguments pass through to CTest,
for example `./test.sh --sanitize asan -R '^pj_scripting\.'`.

`test.sh` runs offscreen, where every QRhi display case skips, and no CI lane
runs them instrumented. Before merging a change to QRhi resource lifetimes or
failure handling, run the GPU lifetime and failure runners under ASan locally, on
Mesa's software rasterizers: llvmpipe for the `.opengl` passes, lavapipe (via
`VK_ICD_FILENAMES`) for the `.vulkan` ones. `--display` runs them inside a private
Xvfb instead of `offscreen`, and `PJ_REQUIRE_GPU_TESTS=1` turns a skip into a failure.
They need a session bus (`dbus-run-session`): without one, Qt's D-Bus client on
xcb leaks a libdbus read buffer in every process and LeakSanitizer fails each
case:

```bash
./build.sh --sanitize asan
PJ_REQUIRE_GPU_TESTS=1 VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.x86_64.json \
  dbus-run-session -- ./test.sh --sanitize asan --display --timeout 300 \
  -R '^(scene3d_rhi_failure_test|scene3d_rhi_marker_cache_test|scene3d_rhi_model_cache_test|rhi_dock_lifecycle_test|rhi_mixed_dock_test|plot_rhi_render_test)\.(opengl|vulkan)\.'
```

[`PjSanitizers.cmake`](../cmake/PjSanitizers.cmake) enables
`-fsanitize=address`, `-fsanitize=undefined`, frame pointers, and
`-fno-sanitize-recover=all`. UBSan findings terminate the process.
`PJ_SANITIZE_CONTAINERS=ON` adds the libstdc++ annotations
`_GLIBCXX_SANITIZE_STD_ALLOCATOR=1` and `_GLIBCXX_SANITIZE_VECTOR=1`, which
detect accesses beyond a vector's size even within its capacity. They are off
by default: the definitions must agree across every translation unit exchanging
vectors, the prebuilt Conan packages were built without them, and with them on
the lane reports a Luau ODR false positive. `build.sh` passes the option on
every configure (default `OFF`), so a stale cache entry cannot turn them back on.
The ASan lane defaults to `PJ_DEBUG_INFO=lines` for symbolized reports.

The datastore's `sanitizer_selftest` runner includes death tests for a heap
use-after-free, signed integer overflow and, when the container annotations are
on, vector container-overflow. They
pass only when their child process dies with the expected diagnostic. A clean
child exit is a failure: it can mean the required instrumentation was lost.

## ThreadSanitizer

```bash
./build.sh --sanitize tsan
```

This builds **and runs** the app plus the whole configured test suite,
instrumented with `-fsanitize=thread`, in a separate `build/tsan` tree. `--tsan`
is a deprecated alias. The lane covers everything rather than a list of threaded
targets: a hand-maintained list stops covering new threaded code silently.

The suite runs through `test.sh` with `CTEST_PARALLEL_LEVEL` test processes at a
time (default 4; ctest still honours `RUN_SERIAL` and `RESOURCE_LOCK`). Parallel
runs carry timing failures a serial run does not: rerun a failure alone before
reading it as a race. The nightly CI lane runs serially. The numbers behind the
default are under Evidence.

The lane also runs through the container, where it exercises the plugins and the
SDK as well:

```bash
packaging/appimage/build_in_docker.sh --sanitize tsan --plugins-dir <plugins>
```

Both stages run even if the first reports something: a finding is the lane's
product, so aborting on it would leave the app suite unexercised. The recorded
status is re-raised at the end, and no AppImage is produced — a TSan tree is a
test lane.

### Two things TSan needs to run at all

**Address-space randomisation.** The TSan runtime reserves fixed shadow ranges and
aborts with `FATAL: ThreadSanitizer: unexpected memory mapping` before running a
single test when the kernel randomises mmap more widely than it expects. Current
kernels default `vm.mmap_rnd_bits` to 32, so on an untuned host *every* TSan
binary dies instantly. `build.sh` and `test.sh` disable randomisation for the
test process (`setarch -R`), which needs no host sysctl change.

**A relaxed seccomp profile in Docker.** The syscall that needs (`personality`)
is denied by Docker's default profile, so `build_in_docker.sh` passes
`--security-opt seccomp=unconfined` for the `tsan` and `msan` lanes only.

### Suppressions are not optional here

Qt, GLib and FFmpeg are consumed prebuilt. TSan sees happens-before edges from
pthread primitives even in uninstrumented libraries, but **not** ordering
established by their lock-free atomics, so it reports races that do not exist.
Measured on the full suite with Clang 22, `halt_on_error=0` so that every report
counts, not only the first per test process:

| Suppressions | Tests failing | Reports |
|---|---|---|
| `tsan.supp` without `called_from_lib:libQt6Core.so` | 391 | 390, 385 of them inside `libQt6Core` |
| `cmake/sanitizers/tsan.supp` | 1 | 1: the SDK's `JobControl::armWatchdog` race, a genuine bug fixed upstream |

Where the hand-off is a join on a worker PJ4 owns, the code tells TSan
about it instead of suppressing: `FileLoader` and `EnginePool` use
`PJ::tsan::release/acquire` (`pj_runtime/TsanAnnotations.h`) to pair the two sides
(a worker's last access with the `QThread::wait()` return; a task's submission
with its start on a `QThreadPool` thread), compiled only under TSan.
`StreamingSourceManager`'s and `FileLoader`'s worker posts to the GUI thread go through
`PJ::tsan::invokeQueued`, which gives each queued call a token of its own: one
token shared by every post would let a call that runs late inherit what the
worker wrote after posting it, and hide a real race with those writes.
`tsan_invoke_queued_selftest` (registered like `sanitizer_race_selftest` below,
passing only on a report naming its racy read) pins that.

Read `cmake/sanitizers/tsan.supp` before adding an entry. Each `called_from_lib`
must resolve to exactly ONE loaded library, and a pattern that matches several
is fatal — the binary exits 66, which breaks `gtest_discover_tests` and silently
takes the entire app stage down while the lane still looks like a normal run
with findings.

Two limits of those library entries matter:

- **They do not cover hand-offs through Qt.** A `QtConcurrent::run` task or a
  queued call is built on one thread and first touched on another, ordered by a
  `QMutex` inside `libQt6Core` that TSan cannot see, while the racing frames are
  Qt header templates and lambdas compiled into PJ4. Those are suppressed per
  site at the end of `tsan.supp`, each only after an audit of its report. A
  `race:` entry also hides a genuine race inside the function it names, so
  re-audit a site when its threading changes. A Qt built with
  `-fsanitize=thread` would make all of them unnecessary: its headers already
  carry the `__tsan_mutex_*` annotations, active only in an instrumented build.
- **`called_from_lib:libQt6Core.so` also bypasses TSan's deferred signal
  delivery.** TSan runs an asynchronous signal handler when the thread next
  passes through one of its interceptors, and calls from an ignored library skip
  them. `QProcess` learns that a child whose `exec` failed has exited through its
  `SIGCHLD` handler, so that path blocks forever; `plugin_check_runner_test`
  skips the case under TSan. Dropping the entry is not an alternative without an
  instrumented Qt: the suite then fails 391 tests, with 385 of its 390 reports
  inside `libQt6Core`.

The lane's test run goes through `test.sh`, which sets `halt_on_error=1` (stop
at the first race), `history_size=4` (retain more access history for the report)
and the suppression file, so rerunning a subset needs only a filter:

```bash
./test.sh --sanitize tsan --timeout 120 -R '^pj_datastore_tests\.'
```

Setting `TSAN_OPTIONS` yourself replaces those defaults wholesale, suppression
file included — pass the full string when you do.

The separately registered `sanitizer_race_selftest` deliberately races. CTest
passes it only when the output carries a `ThreadSanitizer: data race` report
(`PASS_REGULAR_EXPRESSION`), with
`TSAN_OPTIONS=halt_on_error=1:exitcode=66:abort_on_error=0`. An uninstrumented
clean exit fails, and so does a runtime startup abort that never reached the
race — the case a plain `WILL_FAIL` would have accepted. It is registered only when TSan
is on, and is the lane's proof that instrumentation is live rather than merely
linked. To exercise it explicitly:

```bash
cmake --build build/tsan --target sanitizer_race_selftest
./test.sh --sanitize tsan -R '^sanitizer_race_selftest$'
```

## MemorySanitizer

```bash
./build.sh --sanitize msan
packaging/appimage/build_in_docker.sh --sanitize msan
```

Covers the **Qt-free `pj_datastore` closure only**, and that is a hard limit
rather than a starting point.

MSan reports reads of memory it never observed being **written**. Uninstrumented
code that writes a buffer leaves the shadow poisoned, so the report fires later
inside *instrumented* code reading a value that was initialised correctly. That
is the opposite of ASan, where uninstrumented code is merely unchecked, and worse
than TSan, whose noise is filterable: **MSan registers no runtime suppressions
option at all**. Its only filter is a compile-time ignorelist over code you
compile. So every writer in the process must be instrumented, which rules out
prebuilt Qt and the GL stack that `dlopen`s a GPU driver. The root
`CMakeLists.txt` returns after `pj_datastore` for this lane.

Beyond the Clang every instrumented lane uses, it needs two things no other
lane does:

- **An instrumented libc++.** The distro package is an ordinary build; linking it
  makes every `std::` read report as uninitialised. `scripts/build_msan_libcxx.sh`
  builds one and fails if the result carries no `__msan_` symbols.
- **A dedicated Conan cache.** Sanitizer flags do not enter `package_id`, and
  `compiler.libcxx` is dropped for C-only packages, so a shared cache cannot
  distinguish an instrumented package from an ordinary one — in either direction.

It also needs PIE and constrained address-space randomisation, for the same
reason TSan does; see above. No AppImage is produced: this is a test lane.

`sanitizer_msan_selftest` deliberately reads uninitialised heap memory. CTest
passes it only on a `MemorySanitizer: use-of-uninitialized-value` report, so a
clean exit and a startup abort are both failures. Keep optimiser escapes out of
it: an inline-asm memory clobber unpoisons the buffer it reads, and the test
then passes vacuously.

## Runtime environment and suppressions

For either `asan` or `tsan`, `test.sh` supplies these defaults **only when the
variable is unset**. Caller values, including an explicitly empty value, are
preserved. These defaults are defined in `test.sh`; CI invokes the script
instead of duplicating them. The `none` lane adds no sanitizer defaults and
does not clear an inherited environment.

| Variable | Default | Reason |
| --- | --- | --- |
| `ASAN_OPTIONS` | `abort_on_error=1:print_stacktrace=1:detect_leaks=1` | Fail on memory errors, request traces and enable leak checking. No `suppressions=` here: ASan parses that file with its own grammar and aborts on `leak:` entries. |
| `LSAN_OPTIONS` | `suppressions=<absolute path to cmake/sanitizers/lsan.supp>` | Point LeakSanitizer, the only runtime that reads `leak:` entries, at the reviewed file. |
| `UBSAN_OPTIONS` | `print_stacktrace=1` | Show where the unrecoverable undefined behavior occurred. |
| `PYTHONMALLOC` | `malloc` | Bypass CPython's obmalloc pools so ASan can observe individual allocations instead of a whole pool as one block. |

The ASan/LSan/UBSan variables are also exported for `--sanitize tsan`, but
they do not enable those sanitizers in a TSan binary. TSan uses its own
`TSAN_OPTIONS` as described above.

For all selectors, `test.sh` sets `QT_QPA_PLATFORM=offscreen` to avoid visible
test windows, clears `QT_IM_MODULE` and `QT_IM_MODULES` to avoid an incompatible system input
plugin, and points `QT_PLUGIN_PATH` at the checkout's pinned Qt plugins.
An explicit `--test-dir DIR` overrides the selected directory, with a warning
if the paths differ; the runtime defaults still follow `--sanitize`.

The authoritative policy is in
[`cmake/sanitizers/README.md`](../cmake/sanitizers/README.md), with the shared
file at [`lsan.supp`](../cmake/sanitizers/lsan.supp). Its three entries cover the
deliberately retained CPython interpreter and released-GIL guards (a documented
lifetime decision matched by function, not a blanket Python suppression), the
`QOpenGLContext` Qt's `QOpenGLWidget` drops when a context cannot be created
on the offscreen platform (matched on the context's constructor, with no PJ4
frame in the stack), and the per-thread `QSettings` that `appSettings()` keeps
for its thread's lifetime by design (matched on `appSettings`).

Add a suppression only after an observed, symbolized leak report supports a
narrow match. Every pattern must have an immediately preceding comment with
its reason and exactly one category: `ours-by-design` for an intentional PJ4
lifetime, or `third-party` identifying the dependency and its lifetime issue.
Do not suppress fixable bugs, speculate about leaks, or add blanket Python/Qt
matches. Entries must be compatible with every runtime reading the shared
file and revisited when the relevant lifetime changes.

There are **no UBSan suppressions**: `-fno-sanitize-recover=all` makes the
handlers unrecoverable, so a runtime suppression file would promise an escape
hatch that does not work. Fix the undefined behavior.

## Instrumented AppImages

`packaging/appimage/build_in_docker.sh --sanitize asan --plugins-dir <plugins>`
produces `PlotJuggler-<version>-asan-<arch>.AppImage`: the app, the SDK built
from source and every bundled plugin instrumented, all compiled by the lane's
Clang, with Clang's shared sanitizer runtime (`libclang_rt.asan-<arch>.so`, which
also carries UBSan) and `libqoffscreen.so` bundled so it can run headless.

The executable links that runtime as a shared library (`-shared-libsan`) on
purpose. `pj_app` links `--exclude-libs,ALL`, and with Clang's default static
runtime that hides the sanitizer symbols every instrumented plugin needs: each
plugin then fails to load with `undefined symbol: __asan_report_load4`.

`AppRun.sh` sets `ASAN_OPTIONS=detect_leaks=0` for this artifact, keyed off a
payload marker so renaming the file keeps the default. That is deliberate: Qt and
plugin teardown leaks would bury a use-after-free report. Leak detection belongs
to the test lane, which runs through `test.sh`.

The `tsan` and `msan` lanes produce **no** AppImage. Both are test lanes, and an
instrumented binary from either needs its runtime environment tuned before it
will start, so shipping one would hand users an artifact that aborts on launch.

## Plugins in the ASan lane

`--sanitize asan --plugins-dir <source repo>` instruments the plugins too, and it is
not optional. AddressSanitizer's checks are compile-time instrumentation: an
instrumented app loading UNinstrumented plugins reports **nothing** for a
use-after-free inside a plugin, while the reverse aborts at startup with "ASan
runtime does not come first". A half-instrumented bundle looks healthy and is blind.

The wrapper therefore forwards `PJ_SANITIZE` into the plugin container, where
`build.sh --asan` instruments the plugin targets and `scripts/ensure_core.sh`
instruments `plotjuggler_sdk` through Conan's `tools.build:*` configuration. If the
plugins checkout does not understand `--asan`, the build **fails with exit 3**
rather than quietly producing uninstrumented plugins.

Each lane owns its Conan and ccache volumes (`pj4-appimage-plugin-conan-asan`,
`pj4-appimage-plugin-ccache-asan`) and its own staging directory
(`build/asan/plugins-built`). This is not tidiness: Conan's `tools.build:*` settings
do **not** participate in `package_id`, so an instrumented `plotjuggler_sdk` carries
the same id as the Release one and a shared cache would let one lane serve the
other's binaries with no error at all.

`--fresh` is lane-scoped for the same reason — `--sanitize asan --fresh` drops only
the instrumented volumes and leaves the Release cache intact. Use it the first time
you build the ASan plugin lane, or whenever a `--sdk-dir` run has left a custom SDK
in that cache (the build warns when it detects one).

## What is not covered

Qt and the prebuilt Conan dependency closure are **uninstrumented**, so errors
inside them are invisible to compiler sanitizer instrumentation. The SDK is
the deliberate exception: instrumented lanes build its pinned sources along
with PJ4. Passing these lanes does not establish that dependency internals
are clean.

The vendored **Qt-Advanced-Docking** library is compiled **without**
instrumentation in every sanitizer lane by default (`PJ_SANITIZE_QT_ADS=OFF`).
Its dock-manager teardown trips UBSan's vptr check inside its own destructors,
and it is third-party code we do not patch. Pass `-DPJ_SANITIZE_QT_ADS=ON` to
instrument it anyway.

**MemorySanitizer covers the Qt-free `pj_datastore` closure only** (see its
section above). The rest of the app would need an instrumented Qt, CPython and
dependency closure, which this single-image design does not build.

## Evidence

GCC fallback, measured 2026-12-08 with GCC 15.2 (Ubuntu 15.2.0-16ubuntu1) on a
ten-core slice (`taskset -c 0-9`) of a desktop shared with other build jobs, under
`host-job`'s 14 GB scope. Re-measure when the suite, the GCC major or the core
count changes.

- **Symbol names.** Full debug info (`-g2`) does not give GCC's inlined frames
  qualified names, and neither does `external_symbolizer_path` pointing at
  `llvm-symbolizer-21`: the runtime keeps its built-in symbolizer. Hence
  `tsan-gcc.supp`.
- **Parallel suite** (7415 cases): serial 1537 s; `-j4` 444 s and 440 s at a
  2.5 GB peak for the whole run (a third run through `build.sh`: 422 s, 2.7 GB); `-j8` 398 s and 392 s at 3.5 GB. Eight jobs fit
  but gain about a tenth on ten cores, and one `-j8` run had two extra timing
  failures, hence 4.
- **Parallel-only failures.** `PythonSandbox.SmallObjectsAreStoppedAtTwiceTheCap`
  timed out in its scope in four of five parallel runs and in no serial run. One
  `-j8` run also failed `extension_manager_test` (its 30 s waits) and
  `sanitizer_race_selftest`, which misses its race in about 1 of 30 runs under
  GCC TSan (7 of 200 direct runs).
- **ccache.** Removing `build/asan` and rebuilding took 72 s with 1355 of 1356
  compiles served from the cache (`base_dir` set, `hash_dir=false`); the first
  build of the lane took 39 minutes.
