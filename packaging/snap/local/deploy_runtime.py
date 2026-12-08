#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Stage PlotJuggler 4's desktop Qt plugins and linked Qt + Conan shared-library closure."""

import argparse
import os
import re
import shutil
import subprocess
from pathlib import Path

# Desktop Qt plugins required by the classic snap. Keep aligned with
# _PJ_QT_DESKTOP_NOTICE_PACKAGES in cmake/PjNotices.cmake so every shipped
# Qt plugin and library is covered by build/pj_app/THIRD_PARTY_NOTICES.txt.
REQUIRED_QT_PLUGINS = (
    "platforms/libqxcb.so",
    "platforms/libqwayland.so",
    "platforms/libqoffscreen.so",
    "platformthemes/libqgtk3.so",
    "platformthemes/libqxdgdesktopportal.so",
    "platforminputcontexts/libcomposeplatforminputcontextplugin.so",
    "xcbglintegrations/libqxcb-egl-integration.so",
    "xcbglintegrations/libqxcb-glx-integration.so",
    "wayland-decoration-client/libbradient.so",
    "wayland-graphics-integration-client/libqt-plugin-wayland-egl.so",
    "wayland-shell-integration/libxdg-shell.so",
    "imageformats/libqgif.so",
    "imageformats/libqico.so",
    "imageformats/libqjpeg.so",
    "imageformats/libqsvg.so",
    "iconengines/libqsvgicon.so",
    "tls/libqcertonlybackend.so",
    "tls/libqopensslbackend.so",
    "printsupport/libcupsprintersupport.so",
)

# Optional GNOME Adwaita Wayland client decorations (shipped in Qt's qtwayland module).
OPTIONAL_QT_PLUGINS = ("wayland-decoration-client/libadwaita.so",)

_NEEDED_RE = re.compile(r"\(NEEDED\)\s+Shared library:\s+\[([^\]]+)\]")


def read_dt_needed(elf_path: Path) -> list[str]:
    """Return DT_NEEDED SONAMEs for an ELF binary or shared library."""
    output = subprocess.check_output(["readelf", "-d", str(elf_path)], text=True)
    return _NEEDED_RE.findall(output)


def copy_entry(src: Path, dst: Path) -> None:
    """Copy a file or symlink into dst, replacing any prior target."""
    dst.parent.mkdir(parents=True, exist_ok=True)
    if dst.is_symlink() or dst.exists():
        dst.unlink()
    if src.is_symlink():
        os.symlink(os.readlink(src), dst)
    else:
        shutil.copy2(src, dst)


def copy_library_with_symlink_chain(src_dir: Path, soname: str, dst_dir: Path) -> Path:
    """Copy soname and every intermediate symlink in src_dir until its real file."""
    current = src_dir / soname
    seen: set[Path] = set()
    while True:
        if current in seen:
            raise ValueError(f"Symlink cycle while staging {soname} from {src_dir}")
        seen.add(current)
        if not (current.is_symlink() or current.exists()):
            raise FileNotFoundError(f"Missing library target {current} while staging {soname}")
        dst = dst_dir / current.name
        copy_entry(current, dst)
        if not current.is_symlink():
            return current
        link_target = os.readlink(current)
        next_path = (current.parent / link_target).resolve() if os.path.isabs(link_target) else current.parent / link_target
        if next_path.parent.resolve() != src_dir.resolve():
            # Link escapes src_dir: materialize the resolved target directly under dst.
            resolved = current.resolve()
            copy_entry(resolved, dst)
            return resolved
        current = src_dir / next_path.name


def stage_qt_plugins(qt_dir: Path, dest_usr: Path) -> list[Path]:
    """Copy the curated desktop Qt plugins and return their staged paths."""
    src_plugins = qt_dir / "plugins"
    dst_plugins = dest_usr / "plugins"
    staged: list[Path] = []
    for rel in REQUIRED_QT_PLUGINS:
        src = src_plugins / rel
        if not src.is_file():
            raise FileNotFoundError(f"Required Qt plugin missing from {qt_dir}: {rel}")
        dst = dst_plugins / rel
        copy_entry(src, dst)
        staged.append(dst)
    for rel in OPTIONAL_QT_PLUGINS:
        src = src_plugins / rel
        if src.is_file():
            dst = dst_plugins / rel
            copy_entry(src, dst)
            staged.append(dst)
    return staged


def stage_conan_libraries(conan_lib_dirs: list[Path], dest_lib: Path) -> list[Path]:
    """Copy runtime *.so* shared libraries from Conan lib dirs, preserving symlinks."""
    staged_real: list[Path] = []
    for lib_dir in conan_lib_dirs:
        if not lib_dir.is_dir():
            continue
        for entry in sorted(lib_dir.iterdir()):
            if ".so" not in entry.name:
                continue
            dst = dest_lib / entry.name
            copy_entry(entry, dst)
            if not entry.is_symlink() and entry.is_file():
                staged_real.append(dst)
    return staged_real


def stage_qt_library_closure(
    qt_dir: Path,
    dest_lib: Path,
    roots: list[Path],
    needed_reader=read_dt_needed,
) -> list[str]:
    """Walk DT_NEEDED from roots and stage every transitive Qt/ICU library from qt_dir/lib."""
    qt_lib = qt_dir / "lib"
    queue: list[Path] = list(roots)
    visited_files: set[Path] = set()
    staged_sonames: set[str] = set()

    while queue:
        elf = queue.pop()
        real_elf = elf.resolve()
        if real_elf in visited_files:
            continue
        visited_files.add(real_elf)
        for soname in needed_reader(real_elf):
            if soname in staged_sonames:
                continue
            candidate = qt_lib / soname
            if candidate.is_symlink() or candidate.is_file():
                staged_sonames.add(soname)
                real_lib = copy_library_with_symlink_chain(qt_lib, soname, dest_lib)
                queue.append(real_lib)

    return sorted(staged_sonames)


def deploy_runtime(
    qt_dir: Path,
    dest_usr: Path,
    binaries: list[Path],
    conan_lib_dirs: list[Path],
    needed_reader=read_dt_needed,
) -> list[str]:
    """Stage Qt plugins, Conan runtime libraries, and the transitive Qt library closure."""
    dest_lib = dest_usr / "lib"
    dest_lib.mkdir(parents=True, exist_ok=True)
    staged_plugins = stage_qt_plugins(qt_dir, dest_usr)
    staged_conan = stage_conan_libraries(conan_lib_dirs, dest_lib)
    roots = list(binaries) + staged_plugins + staged_conan
    return stage_qt_library_closure(qt_dir, dest_lib, roots, needed_reader=needed_reader)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qt-dir", type=Path, required=True)
    parser.add_argument("--dest", type=Path, required=True, help="Destination usr/ directory")
    parser.add_argument("--conan-lib-dirs", default="", help="Colon-separated Conan runtime lib dirs")
    parser.add_argument("--binary", type=Path, action="append", required=True)
    args = parser.parse_args()

    conan_dirs = [Path(d) for d in args.conan_lib_dirs.split(":") if d]
    staged_qt = deploy_runtime(args.qt_dir, args.dest, args.binary, conan_dirs)
    print(f"Staged {len(staged_qt)} Qt/ICU libraries: {', '.join(staged_qt)}", flush=True)


if __name__ == "__main__":
    main()
