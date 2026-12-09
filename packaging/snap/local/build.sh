#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
set -euo pipefail

src="${CRAFT_PART_SRC}"
# Working-tree version file copied by packaging/snap/build.sh.
# shellcheck disable=SC1091
. "${src}/versions.env"
work="${CRAFT_PART_BUILD}/snap-build"
build="${CRAFT_PART_BUILD}/build"
dest="${CRAFT_PART_INSTALL}"
mkdir -p "${work}"
if [[ ! -x "${work}/tools/bin/conan" ]]; then
  python3 -m venv "${work}/tools"
  "${work}/tools/bin/pip" install 'aqtinstall==3.3.0' 'conan==2.34.0' 'cmake==3.31.10'
fi
export PATH="${work}/tools/bin:${PATH}"
export CONAN_HOME="${work}/conan-home"

export CC=gcc-13 CXX=g++-13
conan profile detect --exist-ok

# Seed Conan's source download cache from the repo-hosted backup and add the
# ConanCenter mirror fallback so cold amd64/arm64 builds do not fail when
# zlib.net (HTTP 415) or sourceware.org (HTTP 403) refuses CI runner IPs.
if [[ -d "${src}/.github/conan/source-backup" ]]; then
  cache_dir="${work}/conan-source-cache"
  mkdir -p "${cache_dir}/s"
  find "${src}/.github/conan/source-backup" -maxdepth 1 -type f ! -name README.md \
    -exec cp -f {} "${cache_dir}/s/" \;
  conf="${CONAN_HOME}/global.conf"
  mkdir -p "${CONAN_HOME}"
  if [[ -f "${conf}" ]]; then
    grep -vE '^core\.sources:(download_cache|download_urls)=' "${conf}" > "${conf}.tmp" || true
    mv "${conf}.tmp" "${conf}"
  fi
  echo "core.sources:download_cache=${cache_dir}" >> "${conf}"
  echo 'core.sources:download_urls=["origin", "https://c3i.jfrog.io/artifactory/conan-center-backup-sources/"]' >> "${conf}"
fi

bash "${CRAFT_PART_BUILD}/scripts/install_qt6.sh"
case "${CRAFT_ARCH_BUILD_FOR}" in
  amd64) qt_kit=gcc_64 ;;
  arm64) qt_kit=gcc_arm64 ;;
  *) echo "Unsupported architecture: ${CRAFT_ARCH_BUILD_FOR}" >&2; exit 1 ;;
esac
qt="${CRAFT_PART_BUILD}/.qt/${PJ_QT_VERSION}/${qt_kit}"

PJ_INSTALLATION=snap \
PJ_VERSION="${SNAP_VERSION:-${PJ_APP_VERSION}}" \
PJ_BUILD_RASTER_HELPER=ON \
CMAKE_GENERATOR=Ninja \
bash "${CRAFT_PART_BUILD}/build.sh" --no-tests --no-demos --debug-info none

# Deploy the pj4 app and its notices (covers Qt modules/plugins, ICU, Conan, and vendored deps).
install -Dm755 "${build}/pj_app/plotjuggler4" "${dest}/usr/bin/plotjuggler4"
install -Dm755 "${build}/pj_app/pj-plugin-check" "${dest}/usr/bin/pj-plugin-check"
install -Dm644 "${build}/pj_app/THIRD_PARTY_NOTICES.txt" \
  "${dest}/usr/share/doc/plotjuggler/THIRD_PARTY_NOTICES.txt"
install -Dm644 "${src}/resources/svg/plotjuggler4.png" "${dest}/usr/share/plotjuggler/plotjuggler4.png"
install -Dm644 "${src}/LICENSE" "${dest}/usr/share/doc/plotjuggler/copyright"

retro="${dest}/usr/bin/3rdparty/retro"
wad=/usr/share/games/doom/doom1.wad
# Same pinned shareware WAD hash as .github/workflows/linux-appimage-release.yml.
echo "1d7d43be501e67d927e415e0b8f3e29c3bf33075e859721816f652a526cac771  ${wad}" | sha256sum -c -
install -Dm755 "${build}/raster/helper/pj-raster-helper" "${retro}/pj-raster-helper"
install -m644 "${wad}" "${retro}/base.wad"
install -m644 "${src}/3rdparty/retro/COPYING" \
  "${src}/3rdparty/retro/SOURCE-OFFER.txt" \
  "${src}/3rdparty/retro/SHAREWARE-LICENSE.txt" \
  "${src}/3rdparty/retro/README.md" "${retro}/"

# Stage the embedded CPython stdlib, dropping build-only static archives and unused GUI/pip modules.
pyhome=$(head -n1 "${build}/pj_python_home.txt")
mkdir -p "${dest}/usr/lib" "${dest}/usr/plugins"
cp -a "${pyhome}"/lib/python[0-9]*/ "${dest}/usr/lib/"
rm -rf "${dest}"/usr/lib/python[0-9]*/config-* \
  "${dest}"/usr/lib/python[0-9]*/idlelib \
  "${dest}"/usr/lib/python[0-9]*/tkinter \
  "${dest}"/usr/lib/python[0-9]*/ensurepip
find "${dest}"/usr/lib/python[0-9]* -type f \( -name '*.opt-1.pyc' -o -name '*.opt-2.pyc' \) -delete

# Stage curated desktop Qt plugins, Conan runtime libraries, and the transitive Qt/ICU DT_NEEDED closure.
conan_lib_dirs=$(
  LD_LIBRARY_PATH=""
  # shellcheck disable=SC1091
  . "${build}/conanrun.sh"
  printf '%s' "${LD_LIBRARY_PATH:-}"
)
python3 "${src}/snap/local/deploy_runtime.py" \
  --qt-dir "${qt}" \
  --dest "${dest}/usr" \
  --conan-lib-dirs "${conan_lib_dirs}" \
  --binary "${dest}/usr/bin/plotjuggler4" \
  --binary "${dest}/usr/bin/pj-plugin-check" \
  --binary "${retro}/pj-raster-helper"

# APT archives contain MIME XML; their post-install cache generation is not run
# when Snapcraft extracts stage-packages.
update-mime-database "${dest}/usr/share/mime"
