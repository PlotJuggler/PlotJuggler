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
# parent. Exits 2, touching nothing, when one of those files has uncommitted changes.
#
# Only a behavioural failure on the base counts: a case that fails its assertions or crashes.
# Exits 1 when the base does not build with the new tests (write them against the base's API,
# then change the API in the fix), when a new case did not run, timed out or was not run on the
# base (a hang proves nothing: give the case its own deadline), or when every new case passes on
# the base. A case that passes on the base beside one that fails is a guard, and is listed as
# such. A case in tests/<stem>.cpp whose ctest test runs the whole <stem> binary (no per-case
# registration) runs through GTEST_FILTER. Writes the result to $GITHUB_STEP_SUMMARY when set.
# The build is left with the base's objects: the next ./build.sh recompiles the restored
# sources. Runs the cases through ./test.sh (offscreen): a case that skips without a display
# reads as a pass.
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
# Each entry is "<file> <Suite.Name>".
mapfile -t entries < <(git diff -U0 "$base" HEAD -- '*/tests/*' '*_test.cpp' |
  sed -nE -e 's#^\+\+\+ b/(.*)#F \1#p' \
    -e 's/^\+[[:space:]]*TEST(_F|_P)?\([[:space:]]*([A-Za-z0-9_]+)[[:space:]]*,[[:space:]]*([A-Za-z0-9_]+)[[:space:]]*\).*/C \2.\3/p' |
  awk '$1 == "F" { f = $2; next } { print f, $2 }' | sort -u)
cases=()
for e in "${entries[@]}"; do cases+=("${e#* }"); done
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
  report "fail-on-base: the base does not build with the new tests, so they show no behaviour. Write them against the base's API first."
  exit 1
fi

# Per ctest entry: "<name> <Passed|Failed|Timeout|NotRun>". A crash reads as Failed.
results=$(./test.sh -R "${regex}" --timeout 120 2>&1 || true)
echo "${results}" | tail -n 40
outcomes=$(echo "${results}" | sed -nE \
  -e 's/.*Test +#[0-9]+: ([^ ]+) \.+ +Passed.*/\1 Passed/p' \
  -e 's/.*Test +#[0-9]+: ([^ ]+) \.+.*Timeout.*/\1 Timeout/p' \
  -e 's/.*Test +#[0-9]+: ([^ ]+) \.+.*Not Run.*/\1 NotRun/p' \
  -e 's/.*Test +#[0-9]+: ([^ ]+) \.+.*(\*\*\*Failed|\*\*\*Exception|[^*]Failed).*/\1 Failed/p')

# Cases ctest does not list one by one: the ctest test that runs their file's whole binary, with no
# arguments. "<n>: Test command: <path>" precedes "Test #<n>: <name>" in ctest's listing.
declare -A whole=()
while read -r stem name; do whole["${stem}"]="${name}"; done < <(cd build && ctest -N -V 2>/dev/null | awk '
  /^[0-9]+: Test command: [^ ]+$/ { split($0, a, ":"); n = a[1]; m = split($NF, p, "/"); cmd[n] = p[m] }
  /^ *Test +#[0-9]+: / { n = $2; sub("#", "", n); sub(":", "", n); if (n in cmd) print cmd[n], $3 }' || true)
declare -A outcome=()
for e in "${entries[@]}"; do
  file="${e% *}" case="${e#* }"
  pat="[./]${case//./\\.}(/.*)?"
  got=$(echo "${outcomes}" | grep -E "^[^ ]*${pat} " | awk '{print $2}' | sort -u | paste -sd, - || true)
  if [[ -z "${got}" ]]; then
    name="${whole[$(basename "${file}" .cpp)]-}"
    if [[ -n "${name}" ]]; then
      out=$(GTEST_FILTER="*${case}*" ./test.sh -R "^${name}\$" -V --timeout 120 2>&1 || true)
      if grep -q "\[  FAILED  \] .*${case}" <<<"${out}"; then got=Failed
      elif grep -q "\[       OK \] .*${case}" <<<"${out}"; then got=Passed
      elif grep -q "Timeout" <<<"${out}"; then got=Timeout
      elif grep -qE "\*\*\*Exception|Child aborted|SegFault" <<<"${out}"; then got=Failed
      fi
    fi
  fi
  outcome["${case}"]="${got:-NotRun}"
done

failed=() passed=() other=()
for c in "${!outcome[@]}"; do
  case "${outcome[$c]}" in
    *Failed*) failed+=("$c") ;;
    Passed) passed+=("$c") ;;
    *) other+=("$c (${outcome[$c]})") ;;
  esac
done

if [[ ${#other[@]} -gt 0 ]]; then
  report "fail-on-base: new case(s) that did not run to a result on the base ${base}, which proves nothing: ${other[*]}"
  report "fail-on-base: register each case with ctest, and give a case that can hang its own deadline."
  exit 1
fi
if [[ ${#failed[@]} -eq 0 ]]; then
  report "fail-on-base: every new case passes on the base ${base}, so none proves the fix: ${passed[*]}"
  exit 1
fi
report "fail-on-base: on the base ${base}, ${#failed[@]} new case(s) fail: ${failed[*]}"
[[ ${#passed[@]} -gt 0 ]] && report "fail-on-base: guards that also pass on the base: ${passed[*]}"
exit 0
