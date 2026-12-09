#!/usr/bin/env bash
# SPDX-License-Identifier: MPL-2.0
# Run as a desktop user with the classic snap, host Mesa, Xvfb and Weston.
set -euo pipefail

repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../../.." && pwd -P)
work=$(mktemp -d)
trap 'rm -rf -- "${work}"' EXIT
export XDG_CONFIG_HOME="${work}/config"
export XDG_DATA_HOME="${work}/data"
export XDG_CACHE_HOME="${work}/cache"
export PJ_DISABLE_TELEMETRY=1
export LIBGL_ALWAYS_SOFTWARE=1

snap_root="/snap/plotjuggler4/current"
bundled_plugins="${snap_root}/usr/lib/plotjuggler/plugins"
extensions="${XDG_DATA_HOME}/PlotJuggler/PlotJuggler4/extensions"

QT_QPA_PLATFORM=offscreen timeout 30 snap run plotjuggler4 --version
timeout 30 snap run plotjuggler4 --selftest-python

# Verify the plugin-admission helper is installed and runs (usage exit code 2).
plugin_check="${snap_root}/usr/bin/pj-plugin-check"
[[ -x "${plugin_check}" ]] || { echo "Missing or non-executable ${plugin_check}" >&2; exit 1; }
usage_rc=0
"${plugin_check}" >/dev/null 2>&1 || usage_rc=$?
if [[ "${usage_rc}" -ne 2 ]]; then
  echo "Expected pj-plugin-check usage exit 2, got ${usage_rc}." >&2
  exit 1
fi

# Exercise first-launch startup under X11 and verify every bundled extension seeded.
QT_QPA_PLATFORM=xcb timeout 60 xvfb-run -a --server-args='-screen 0 1280x800x24' \
  snap run plotjuggler4 --nosplash --test-data \
  --layout "${repo}/packaging/smoke/render_fixture.pj4.xml" --exit-after-layout

bundled_count=0
missing=()
for plugin_dir in "${bundled_plugins}"/*; do
  [[ -d "${plugin_dir}" ]] || continue
  bundled_count=$((bundled_count + 1))
  plugin_id=$(basename "${plugin_dir}")
  if [[ ! -d "${extensions}/${plugin_id}" ]]; then
    missing+=("${plugin_id}")
  fi
done
if [[ "${bundled_count}" -eq 0 ]]; then
  echo "Expected bundled plugins under ${bundled_plugins}." >&2
  exit 1
fi
if [[ "${#missing[@]}" -gt 0 ]]; then
  echo "Bundled extensions failed to seed (${#missing[@]}/${bundled_count} missing): ${missing[*]}" >&2
  exit 1
fi

# packaging/smoke/render_check.sh captures output to a file; keep snap-run's streams
# on a pipe so its output is captured reliably across the snap launcher boundary.
# shellcheck disable=SC2016 # Arguments are expanded by the child Bash.
QT_QPA_PLATFORM=xcb timeout 120 xvfb-run -a --server-args='-screen 0 1280x800x24' \
  sh "${repo}/packaging/smoke/render_check.sh" \
  bash -o pipefail -c 'snap run plotjuggler4 "${@}" 2>&1 | cat' --

# shellcheck disable=SC2016 # Arguments are expanded by the child Bash.
timeout 120 sh "${repo}/packaging/smoke/wayland_check.sh" \
  bash -o pipefail -c 'snap run plotjuggler4 "${@}" 2>&1 | cat' --

echo "Snap startup, Python, pj-plugin-check, ${bundled_count} bundled extensions, X11 and Wayland rendering passed."
