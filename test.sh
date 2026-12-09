#!/usr/bin/env bash
# Runs the full ctest suite headless (QT_QPA_PLATFORM=offscreen), whatever the
# session's display: no test may open a window on the desktop.
# --sanitize selects the build tree and runtime defaults; other arguments go to
# ctest. An explicit --test-dir takes precedence over the lane's build tree.
# --display runs the QRhi display runners, which skip offscreen: on Linux inside
# a private Xvfb (xvfb-run, xcb), never on the desktop. Run their passes serially
# (-L qrhi without -j), as CI does: they share the one virtual screen.
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "${SCRIPT_DIR}/versions.env"

PJ_SANITIZE="${PJ_SANITIZE-none}"
TEST_DIR=""
KEEP_DISPLAY=0
CTEST_ARGS=()

bad_value() { echo "$1" >&2; exit 2; }
set_sanitize() {
  [[ "$1" =~ ^(none|asan|tsan)$ ]] || bad_value "--sanitize/PJ_SANITIZE must be none, asan or tsan (got '$1')"
  PJ_SANITIZE="$1"
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --sanitize) set_sanitize "${2-}"; shift ;;
    --sanitize=*) set_sanitize "${1#--sanitize=}" ;;
    --display) KEEP_DISPLAY=1 ;;
    --test-dir)
      [[ $# -ge 2 && -n "$2" && "$2" != -* ]] || bad_value "--test-dir needs a directory"
      TEST_DIR="$2"
      shift
      ;;
    --test-dir=*)
      TEST_DIR="${1#--test-dir=}"
      [[ -n "$TEST_DIR" ]] || bad_value "--test-dir needs a directory"
      ;;
    *) CTEST_ARGS+=("$1") ;;
  esac
  shift
done
set_sanitize "$PJ_SANITIZE"

BUILD_DIR="${SCRIPT_DIR}/build"
[[ "$PJ_SANITIZE" == none ]] || BUILD_DIR+="/${PJ_SANITIZE}"
if [[ -z "$TEST_DIR" ]]; then
  TEST_DIR="$BUILD_DIR"
elif [[ "$(realpath -m -- "$TEST_DIR")" != "$(realpath -m -- "$BUILD_DIR")" ]]; then
  printf 'Warning: sanitizer lane "%s" selects "%s", but --test-dir "%s" wins; runtime options follow lane "%s".\n' \
    "$PJ_SANITIZE" "$BUILD_DIR" "$TEST_DIR" "$PJ_SANITIZE" >&2
fi
# Absolute, because paths derived from it go into TSAN_OPTIONS, read from each test's own directory.
TEST_DIR="$(realpath -m -- "$TEST_DIR")"

if [[ "$PJ_SANITIZE" != none ]]; then
  SUPPRESSION_FILE="${SCRIPT_DIR}/cmake/sanitizers/lsan.supp"
  # An explicitly empty caller value is intentional, too: use '-' rather than ':-'.
  # The leak suppression file goes to LSAN_OPTIONS only. ASan parses a
  # suppressions= file with its own grammar, rejects leak: entries, and aborts
  # every instrumented process with "failed to parse suppressions".
  export ASAN_OPTIONS="${ASAN_OPTIONS-abort_on_error=1:print_stacktrace=1:detect_leaks=1}"
  export LSAN_OPTIONS="${LSAN_OPTIONS-suppressions=${SUPPRESSION_FILE}}"
  export UBSAN_OPTIONS="${UBSAN_OPTIONS-print_stacktrace=1}"
  # Prebuilt Qt/GLib/FFmpeg are uninstrumented, so TSan cannot see their
  # lock-free ordering and reports races they do not have; without these the
  # PJ4 suite emits hundreds of reports, almost none in code we compile.
  # A GCC-built tree also needs tsan-gcc.supp (GCC's runtime names inlined frames
  # differently). TSan reads one suppressions file, so the two are joined in the tree.
  # Written under a private name and renamed, so a concurrent run never reads half a file.
  TSAN_SUPPRESSIONS="${SCRIPT_DIR}/cmake/sanitizers/tsan.supp"
  if [[ "$PJ_SANITIZE" == tsan ]] && grep -qx 'PJ_TSAN_COMPILER_ID:INTERNAL=GNU' "$TEST_DIR/CMakeCache.txt" 2>/dev/null; then
    combined="$TEST_DIR/tsan-gcc-combined.supp"
    cat "$TSAN_SUPPRESSIONS" "${SCRIPT_DIR}/cmake/sanitizers/tsan-gcc.supp" > "$combined.$$"
    mv -f "$combined.$$" "$combined"
    TSAN_SUPPRESSIONS="$combined"
  fi
  export TSAN_OPTIONS="${TSAN_OPTIONS-halt_on_error=1 history_size=4 suppressions=${TSAN_SUPPRESSIONS}}"
  # CPython's obmalloc pools hide individual allocations from ASan.
  export PYTHONMALLOC="${PYTHONMALLOC-malloc}"
fi

# --display: the QRhi display runners need a real QPA, which they never pick on
# their own. On Linux that is always a private Xvfb, never the desktop: a Wayland
# session would otherwise win over xvfb-run's DISPLAY. macOS has no virtual
# display, so there it is the desktop's cocoa.
DISPLAY_LAUNCH=()
if [[ "$KEEP_DISPLAY" == 0 ]]; then
  export QT_QPA_PLATFORM=offscreen
elif [[ "$(uname -s)" == Darwin ]]; then
  export QT_QPA_PLATFORM=cocoa
else
  command -v xvfb-run >/dev/null || { echo "test.sh --display needs xvfb-run (apt install xvfb)" >&2; exit 2; }
  unset WAYLAND_DISPLAY
  export QT_QPA_PLATFORM=xcb
  DISPLAY_LAUNCH=(xvfb-run -a)
fi
export QT_IM_MODULE=""
# Qt 6 also reads the plural list (a Wayland session sets "wayland;ibus"): its ibus entry would load
# a D-Bus input plugin into every test process, whose unsynchronized libdbus state floods TSan.
unset QT_IM_MODULES
QT_KIT=gcc_64
if [[ "$(uname -s)" == "Linux" ]]; then
  case "$(uname -m)" in
    x86_64) QT_KIT=gcc_64 ;;
    aarch64|arm64) QT_KIT=gcc_arm64 ;;
  esac
fi
export QT_PLUGIN_PATH="${SCRIPT_DIR}/.qt/${PJ_QT_VERSION}/${QT_KIT}/plugins"

# GCC's ThreadSanitizer aborts with "unexpected memory mapping" before running any
# test when the kernel's mmap randomisation is wider than its fixed shadow ranges
# (vm.mmap_rnd_bits=32 on current kernels). Disabling randomisation for the test
# process avoids a host sysctl change. The personality syscall it needs is denied
# by Docker's default seccomp profile, so if the call is refused, run unwrapped and
# let the runtime report rather than pretending the lane ran.
TSAN_LAUNCH=()
if [[ "$PJ_SANITIZE" == tsan ]] && setarch -R true >/dev/null 2>&1; then
  TSAN_LAUNCH=(setarch -R)
fi

# Emit --test-dir once; the last caller-supplied directory wins if repeated.
exec ${TSAN_LAUNCH[@]+"${TSAN_LAUNCH[@]}"} ${DISPLAY_LAUNCH[@]+"${DISPLAY_LAUNCH[@]}"} \
  ctest --test-dir "$TEST_DIR" --output-on-failure --no-tests=error "${CTEST_ARGS[@]}"
