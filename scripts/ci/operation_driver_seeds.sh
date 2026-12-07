#!/usr/bin/env bash
# SPDX-License-Identifier: MPL-2.0
#
# Runs the operation driver (pj_app/tests/operation_driver_test.cpp) on seeds the suite does not fix:
#
#   scripts/ci/operation_driver_seeds.sh <none|asan> <first-seed> <count> <steps> [<seconds-per-seed>]
#
# Runs the pj_app_gui_tests binary itself, in the environment test.sh gives it, under `timeout`
# (default 600 s a seed): ctest gives every discovered case a 120 s TIMEOUT (pj_add_test_runner),
# which a long sequence under ASan exceeds, and --timeout does not raise it. A seed passes only
# when its run printed the driver's closing line: a skipped case exits 0 without one. Each failing
# seed is reported with the variables that replay it. Exits 1 when any seed failed.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
source "${ROOT}/versions.env"

[[ $# -ge 4 ]] || { sed -n '4,6p' "${BASH_SOURCE[0]}" >&2; exit 2; }
lane=$1 first=$2 count=$3 steps=$4 budget=${5:-600}
[[ "$lane" =~ ^(none|asan)$ ]] || { echo "lane must be none or asan (got '$lane')" >&2; exit 2; }
for value in "$first" "$count" "$steps" "$budget"; do
  [[ "$value" =~ ^[0-9]+$ ]] || { echo "seed, count, steps and seconds are whole numbers (got '$value')" >&2; exit 2; }
done
[[ "$count" =~ ^[1-9] && "$steps" =~ ^[1-9] && "$budget" =~ ^[1-9] ]] ||
  { echo "count, steps and seconds must be positive" >&2; exit 2; }
build="${ROOT}/build"
[[ "$lane" == none ]] || build+="/${lane}"

# As test.sh sets them.
export QT_QPA_PLATFORM=offscreen QT_IM_MODULE=""
export QT_PLUGIN_PATH="${ROOT}/.qt/${PJ_QT_VERSION}/gcc_64/plugins"
unset QT_IM_MODULES
if [[ "$lane" == asan ]]; then
  export ASAN_OPTIONS="${ASAN_OPTIONS-abort_on_error=1:print_stacktrace=1:detect_leaks=1}"
  export LSAN_OPTIONS="${LSAN_OPTIONS-suppressions=${ROOT}/cmake/sanitizers/lsan.supp}"
  export UBSAN_OPTIONS="${UBSAN_OPTIONS-print_stacktrace=1}"
  export PYTHONMALLOC="${PYTHONMALLOC-malloc}"
fi

log="$(mktemp)"
trap 'rm -f "$log"' EXIT
status=0
for ((i = 0; i < count; ++i)); do
  seed=$((first + i))
  # The driver replays PJ_DRIVER_SEED in its first instance only.
  rc=0
  (cd "${build}/pj_app" && PJ_DRIVER_SEED=${seed} PJ_DRIVER_STEPS=${steps} timeout -k 30 "${budget}" \
    ./pj_app_gui_tests --gtest_filter='Seeds/OperationDriverTest.RandomSequence/0') >"$log" 2>&1 || rc=$?
  if [[ $rc == 0 ]] && grep -q "^operation driver: seed ${seed}: ${steps} steps" "$log"; then
    grep "^operation driver: seed ${seed}: " "$log"
  else
    cat "$log"
    [[ $rc != 124 ]] || echo "seed ${seed}: timed out after ${budget} s"
    echo "::error::operation driver failed: PJ_DRIVER_SEED=${seed} PJ_DRIVER_STEPS=${steps} replays it"
    status=1
  fi
done
exit "${status}"
