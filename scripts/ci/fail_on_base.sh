#!/usr/bin/env bash
# SPDX-License-Identifier: MPL-2.0
#
# Shows that a fix's new tests fail without the fix:
#
#   scripts/ci/fail_on_base.sh [<base-ref>] [-- <build.sh args>...]
#
# Puts back the base version of every product file the change modifies (tests, docs and
# added files stay), rebuilds, runs the gtest cases the change adds, then restores the files.
# <base-ref> defaults to the merge-base with origin/main; CI passes the merge commit's first
# parent. Exits 2, touching nothing, when one of those files has uncommitted changes. Exits 1
# when every new case passes on the base: such a test proves nothing. A case
# that passes on the base beside one that fails is a guard, and is listed as such. Writes the
# result to $GITHUB_STEP_SUMMARY when set. The restored sources are newer than the build, so
# the next ./build.sh recompiles them. Runs the cases through ./test.sh (offscreen): a case that
# skips without a display reads as a pass.
set -euo pipefail

cd "$(git rev-parse --show-toplevel)"
base=""
if [[ $# -gt 0 && "$1" != "--" ]]; then
  base="$1"
  shift
fi
[[ "${1-}" == "--" ]] && shift
base="${base:-$(git merge-base HEAD origin/main)}"

report() {
  echo "$1"
  [[ -n "${GITHUB_STEP_SUMMARY-}" ]] && echo "$1" >>"${GITHUB_STEP_SUMMARY}"
  return 0
}

# TEST(Suite, Name), TEST_F and TEST_P lines the change adds; ctest registers them as
# <runner>.Suite.Name (a TEST_P as <runner>.Prefix/Suite.Name/<n>).
mapfile -t cases < <(git diff -U0 "$base" HEAD -- '*/tests/*' '*_test.cpp' |
  sed -nE 's/^\+[[:space:]]*TEST(_F|_P)?\([[:space:]]*([A-Za-z0-9_]+)[[:space:]]*,[[:space:]]*([A-Za-z0-9_]+)[[:space:]]*\).*/\2.\3/p' |
  sort -u)
if [[ ${#cases[@]} -eq 0 ]]; then
  report "fail-on-base: the change adds no gtest case."
  exit 0
fi

mapfile -t files < <(git diff --name-only --diff-filter=M "$base" HEAD -- . \
  ':(exclude)*/tests/*' ':(exclude)*_test.cpp' ':(exclude)*.md' ':(exclude)docs/*' ':(exclude).github/*')
if [[ ${#files[@]} -eq 0 ]]; then
  report "fail-on-base: the change modifies no product file, so there is no base to run against."
  exit 0
fi

regex=$(printf '[./]%s(/.*)?$|' "${cases[@]//./\\.}")
regex="${regex%|}"

# The trap restores HEAD's version: an uncommitted edit to one of these files would be lost.
if ! git diff --quiet HEAD -- "${files[@]}"; then
  report "fail-on-base: uncommitted changes to product files the run swaps out; commit them first:"
  git diff --name-only HEAD -- "${files[@]}"
  exit 2
fi
trap 'git checkout HEAD -- "${files[@]}"' EXIT
git checkout "$base" -- "${files[@]}"

if ! ./build.sh "$@" >build/fail_on_base_build.log 2>&1; then
  tail -n 30 build/fail_on_base_build.log
  report "fail-on-base: the base does not build with the new tests (${#cases[@]} cases), which counts as failing."
  exit 0
fi

log=$(./test.sh -R "${regex}" --no-tests=error --timeout 120 2>&1 || true)
echo "${log}" | tail -n 40
mapfile -t passed < <(echo "${log}" | sed -nE 's/.*Test +#[0-9]+: ([^ ]+) \.+ +Passed.*/\1/p')
mapfile -t failed < <(echo "${log}" | sed -nE 's/.*Test +#[0-9]+: ([^ ]+) \.+.*(\*\*\*|Failed|Exception|Timeout|Not Run).*/\1/p')

if [[ ${#failed[@]} -eq 0 ]]; then
  if [[ ${#passed[@]} -eq 0 ]]; then
    report "fail-on-base: none of the new cases ran on the base (${cases[*]}); check that they are registered."
  else
    report "fail-on-base: every new case passes on the base ${base}, so none proves the fix: ${passed[*]}"
  fi
  exit 1
fi
report "fail-on-base: on the base ${base}, ${#failed[@]} new case(s) fail: ${failed[*]}"
[[ ${#passed[@]} -gt 0 ]] && report "fail-on-base: guards that also pass on the base: ${passed[*]}"
missing=$((${#cases[@]} - ${#passed[@]} - ${#failed[@]}))
[[ ${missing} -gt 0 ]] && report "fail-on-base: ${missing} new case(s) did not run on the base (a runner or source the change adds)."
exit 0
