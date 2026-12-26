#!/usr/bin/env bash
# SPDX-License-Identifier: MPL-2.0
# Sync tracked working-tree files (including submodules) into a stable build context.
set -euo pipefail

usage() {
  cat <<'EOF'
Usage: packaging/snap/build.sh [--context DIR] [--clean]

  --context DIR   Stable generated context outside this checkout (default: user cache).
  --clean         Clean the cached plotjuggler part before building.
  -h, --help      Show this help.

Copies tracked files (with local edits) and initialized submodules into the build
context, omitting .git, .qt, .worktrees, build directories and untracked files,
and removes stale files left over from earlier runs. Works from git worktrees.
Packages are written to packaging/snap/dist/. Builds use LXD.
EOF
}

fail() { echo "snap build: ${*}" >&2; exit 1; }

packaging=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)
root=$(cd -- "${packaging}/../.." && pwd -P)
context=
clean=false

while ((${#})); do
  case "${1}" in
    --context)
      ((${#} >= 2)) && [[ -n "${2}" ]] || fail "${1} needs a value"
      context=${2}
      shift 2 ;;
    --clean) clean=true; shift ;;
    -h|--help) usage; exit 0 ;;
    *) fail "unknown argument: ${1} (see --help)" ;;
  esac
done

context=${context:-${HOME}/.cache/plotjuggler-snap}
context=$(realpath -m -- "${context}")
case "${context}/" in "${root}/"*) fail "context must be outside checkout: ${context}" ;; esac

if [[ ! -f "${root}/3rdparty/Qt-Advanced-Docking/CMakeLists.txt" || \
      ! -f "${root}/3rdparty/doomgeneric/LICENSE" || \
      ! -f "${root}/3rdparty/splot/scene/CMakeLists.txt" ]]; then
  fail "submodules missing; run: git submodule update --init --recursive"
fi

# Compute the snap version on the host so git worktrees (whose .git file points
# outside LXD) and release tag overrides resolve consistently.
# shellcheck disable=SC1091
. "${root}/versions.env"
tag=$(git -C "${root}" describe --tags --exact-match HEAD 2>/dev/null || true)
if [[ "${tag}" =~ ^v?[0-9]+\.[0-9]+\.[0-9]+([-.+].*)?$ ]]; then
  snap_version="${tag#v}"
else
  revision=$(git -C "${root}" rev-parse --short HEAD)
  snap_version="${PJ_APP_VERSION}-g${revision}"
fi

mkdir -p "${context}"
files_list=$(mktemp)
trap 'rm -f -- "${files_list}"' EXIT

# Collect tracked files (including initialized submodules) that still exist in
# the working tree, sync them while preserving mtimes, and prune stale files.
python3 - "${root}" "${context}" "${files_list}" <<'PY'
import os
import subprocess
import sys
from pathlib import Path

root = Path(sys.argv[1])
context = Path(sys.argv[2])
list_path = Path(sys.argv[3])

raw = subprocess.check_output(
    ["git", "-C", str(root), "ls-files", "--recurse-submodules", "-z"]
)
tracked = []
keep = set()
for entry in raw.split(b"\0"):
    if not entry:
        continue
    rel = entry.decode("utf-8", "surrogateescape")
    if os.path.lexists(root / rel):
        tracked.append(entry)
        keep.add(rel)

list_path.write_bytes(b"\0".join(tracked) + (b"\0" if tracked else b""))

for dirpath, dirnames, filenames in os.walk(context, topdown=False):
    cur = Path(dirpath)
    rel_dir = cur.relative_to(context)
    if rel_dir.parts and rel_dir.parts[0] == "snap":
        continue
    for name in filenames:
        rel_file = (rel_dir / name).as_posix() if rel_dir != Path(".") else name
        if rel_file not in keep:
            (cur / name).unlink()
    if cur != context:
        try:
            cur.rmdir()
        except OSError:
            pass
PY

rsync -a --from0 --files-from="${files_list}" "${root}/" "${context}/"
rm -rf "${context}/snap"
cp -a "${context}/packaging/snap/." "${context}/snap/"
printf '%s\n' "${snap_version}" > "${context}/snap/local/.snap-version"
echo "Build context: ${context} (version ${snap_version})"
mkdir -p "${packaging}/dist"
cd "${context}"
if [[ "${clean}" == true ]]; then
  snapcraft clean plotjuggler --use-lxd
fi
snapcraft pack --use-lxd
mv -- plotjuggler4_*.snap "${packaging}/dist/"
