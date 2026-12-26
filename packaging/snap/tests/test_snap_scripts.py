#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Deterministic unit tests for PlotJuggler 4 snap packaging scripts."""

import importlib.util
import os
import stat
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SNAP_DIR = Path(__file__).resolve().parent.parent
LOCAL_DIR = SNAP_DIR / "local"
REPO_ROOT = SNAP_DIR.parent.parent


def _load_module(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    assert spec and spec.loader
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


install_extensions = _load_module("install_extensions", LOCAL_DIR / "install_extensions.py")
deploy_runtime = _load_module("deploy_runtime", LOCAL_DIR / "deploy_runtime.py")


class InstallExtensionsTests(unittest.TestCase):
    def test_version_key_handles_build_metadata_and_mixed_prerelease(self):
        vk = install_extensions.version_key
        self.assertEqual(vk("1.2.3+build.1"), vk("1.2.3+other"))
        self.assertLess(vk("1.2.3-1+meta"), vk("1.2.3-alpha+meta"))
        self.assertLess(vk("1.2.3-dev.2"), vk("1.2.3-dev.10"))
        self.assertLess(vk("1.2.3-rc.1"), vk("1.2.3"))

    def test_incompatibility_ignores_deprecated_min_plotjuggler_version(self):
        meta = {
            "id": "csv-loader",
            "version": "1.2.0",
            "min_plotjuggler_version": "not-a-version",
            "min_sdk_required": "1.0.0",
        }
        self.assertIsNone(install_extensions.incompatibility(meta, "1.0.0"))
        meta["min_plotjuggler_version"] = "999.0.0"
        self.assertIsNone(install_extensions.incompatibility(meta, "1.0.0"))

    def test_incompatibility_gates_on_min_sdk_required(self):
        meta = {
            "id": "csv-loader",
            "version": "2.0.0",
            "min_sdk_required": "2.0.0",
        }
        reason = install_extensions.incompatibility(meta, "1.5.0")
        self.assertIsNotNone(reason)
        self.assertIn("min_sdk_required=2.0.0", reason)

    def test_select_release_picks_newest_compatible_for_platform(self):
        releases = [
            {
                "id": "csv-loader",
                "version": "1.0.0",
                "min_sdk_required": "1.0.0",
                "platforms": {"linux-x86_64": {}},
            },
            {
                "id": "csv-loader",
                "version": "1.1.0+2026",
                "min_plotjuggler_version": "999.0.0",
                "min_sdk_required": "1.2.0",
                "platforms": {"linux-x86_64": {}},
            },
            {
                "id": "csv-loader",
                "version": "2.0.0",
                "min_sdk_required": "2.0.0",
                "platforms": {"linux-x86_64": {}},
            },
            {
                "id": "csv-loader",
                "version": "1.9.0",
                "min_sdk_required": "1.0.0",
                "platforms": {"linux-arm64": {}},
            },
        ]
        chosen = install_extensions.select_release(releases, "linux-x86_64", "1.2.0")
        self.assertIsNotNone(chosen)
        self.assertEqual(chosen["version"], "1.1.0+2026")


class DeployRuntimeTests(unittest.TestCase):
    def test_no_platform_theme_plugin_required(self):
        self.assertFalse(
            any(rel.startswith("platformthemes/") for rel in deploy_runtime.REQUIRED_QT_PLUGINS),
            "QT_QPA_PLATFORMTHEME=generic uses Qt's built-in theme and never loads platformthemes/ plugins",
        )

    def _make_fake_qt(self, qt_dir: Path, include_adwaita: bool = True) -> None:
        plugins = qt_dir / "plugins"
        for rel in deploy_runtime.REQUIRED_QT_PLUGINS:
            p = plugins / rel
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(b"ELF")
        if include_adwaita:
            for rel in deploy_runtime.OPTIONAL_QT_PLUGINS:
                p = plugins / rel
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_bytes(b"ELF")
        lib_dir = qt_dir / "lib"
        lib_dir.mkdir(parents=True, exist_ok=True)
        # Qt6Core -> transitive ICU + unused Qt6Quick (must NOT be copied).
        (lib_dir / "libQt6Core.so.6.12.0").write_bytes(b"core")
        os.symlink("libQt6Core.so.6.12.0", lib_dir / "libQt6Core.so.6")
        (lib_dir / "libicudata.so.73.2").write_bytes(b"icu")
        os.symlink("libicudata.so.73.2", lib_dir / "libicudata.so.73")
        (lib_dir / "libQt6Quick.so.6.12.0").write_bytes(b"quick")
        os.symlink("libQt6Quick.so.6.12.0", lib_dir / "libQt6Quick.so.6")

    def test_deploy_stages_required_plugins_conan_and_qt_closure_only(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            qt_dir = root / "qt"
            self._make_fake_qt(qt_dir, include_adwaita=True)

            conan_lib = root / "conan" / "lib"
            conan_lib.mkdir(parents=True)
            (conan_lib / "libpython3.12.so.1.0").write_bytes(b"py")
            os.symlink("libpython3.12.so.1.0", conan_lib / "libpython3.12.so")
            (conan_lib / "libpython3.12.a").write_bytes(b"static-ignored")

            bin_path = root / "dest" / "usr" / "bin" / "plotjuggler4"
            bin_path.parent.mkdir(parents=True)
            bin_path.write_bytes(b"app")

            needed_map = {
                bin_path.resolve(): ["libQt6Core.so.6", "libc.so.6"],
                (qt_dir / "lib" / "libQt6Core.so.6.12.0").resolve(): ["libicudata.so.73"],
            }

            staged_qt = deploy_runtime.deploy_runtime(
                qt_dir=qt_dir,
                dest_usr=root / "dest" / "usr",
                binaries=[bin_path],
                conan_lib_dirs=[conan_lib],
                needed_reader=lambda p: needed_map.get(p, []),
            )

            dest_lib = root / "dest" / "usr" / "lib"
            self.assertEqual(staged_qt, ["libQt6Core.so.6", "libicudata.so.73"])
            self.assertTrue((dest_lib / "libQt6Core.so.6").is_symlink())
            self.assertEqual(os.readlink(dest_lib / "libQt6Core.so.6"), "libQt6Core.so.6.12.0")
            self.assertTrue((dest_lib / "libQt6Core.so.6.12.0").is_file())
            self.assertTrue((dest_lib / "libicudata.so.73").is_symlink())
            self.assertTrue((dest_lib / "libicudata.so.73.2").is_file())
            self.assertFalse((dest_lib / "libQt6Quick.so.6").exists())
            self.assertTrue((dest_lib / "libpython3.12.so").is_symlink())
            self.assertTrue((dest_lib / "libpython3.12.so.1.0").is_file())
            self.assertFalse((dest_lib / "libpython3.12.a").exists())
            self.assertTrue((root / "dest" / "usr" / "plugins" / "wayland-decoration-client" / "libadwaita.so").is_file())

    def test_missing_required_plugin_fails(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            qt_dir = root / "qt"
            self._make_fake_qt(qt_dir)
            (qt_dir / "plugins" / "platforms" / "libqxcb.so").unlink()
            with self.assertRaises(FileNotFoundError):
                deploy_runtime.stage_qt_plugins(qt_dir, root / "dest" / "usr")


class SnapWrapperAndLauncherTests(unittest.TestCase):
    def test_build_wrapper_rejects_relative_context_inside_checkout(self):
        res = subprocess.run(
            ["bash", str(SNAP_DIR / "build.sh"), "--context", "./inside-ctx"],
            cwd=REPO_ROOT,
            capture_output=True,
            text=True,
        )
        self.assertNotEqual(res.returncode, 0)
        self.assertIn("context must be outside checkout", res.stderr)

    def test_build_wrapper_syncs_tracked_files_prunes_stale_and_works_in_worktree(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            ctx = tmp_path / "snap-ctx"
            ctx.mkdir()
            stale = ctx / "stale_old_file.txt"
            stale.write_text("stale")

            fake_bin = tmp_path / "fake-bin"
            fake_bin.mkdir()
            fake_snapcraft = fake_bin / "snapcraft"
            fake_snapcraft.write_text(
                "#!/usr/bin/env bash\n"
                "set -euo pipefail\n"
                "touch plotjuggler4_test.snap\n"
            )
            fake_snapcraft.chmod(0o755)

            env = os.environ.copy()
            env["PATH"] = f"{fake_bin}:{env['PATH']}"

            res = subprocess.run(
                ["bash", str(SNAP_DIR / "build.sh"), "--context", str(ctx)],
                cwd=REPO_ROOT,
                env=env,
                capture_output=True,
                text=True,
            )
            try:
                self.assertEqual(res.returncode, 0, msg=res.stderr)
                self.assertFalse(stale.exists(), "stale file in context was not pruned")
                self.assertFalse((ctx / ".git").exists(), ".git must not be copied into context")
                self.assertFalse((ctx / ".qt").exists(), ".qt must not be copied into context")
                self.assertFalse((ctx / ".worktrees").exists(), ".worktrees must not be copied")
                self.assertTrue((ctx / "3rdparty/Qt-Advanced-Docking/CMakeLists.txt").is_file())
                self.assertTrue((ctx / "3rdparty/doomgeneric/LICENSE").is_file())
                self.assertTrue((ctx / "3rdparty/splot/scene/CMakeLists.txt").is_file())
                self.assertTrue((ctx / "snap/snapcraft.yaml").is_file())
                snap_ver = (ctx / "snap/local/.snap-version").read_text().strip()
                self.assertTrue(len(snap_ver) > 0)
            finally:
                dist_snap = SNAP_DIR / "dist" / "plotjuggler4_test.snap"
                if dist_snap.exists():
                    dist_snap.unlink()

    def test_launcher_env(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            snap = root / "snap"

            fake_bin = snap / "usr/bin/plotjuggler4"
            fake_bin.parent.mkdir(parents=True)
            fake_bin.write_text(
                "#!/usr/bin/env bash\n"
                "printf 'PYTHONHOME=%s\\n' \"${PYTHONHOME:-}\"\n"
                "printf 'PLATFORMTHEME=%s\\n' \"${QT_QPA_PLATFORMTHEME:-}\"\n"
                "printf 'FONTCONFIG_FILE=%s\\n' \"${FONTCONFIG_FILE:-}\"\n"
                "printf 'FONTCONFIG_PATH=%s\\n' \"${FONTCONFIG_PATH:-}\"\n"
                "printf 'EGL_VENDORS=%s\\n' \"${__EGL_VENDOR_LIBRARY_DIRS:-}\"\n"
                "printf 'LIBGL_DRIVERS=%s\\n' \"${LIBGL_DRIVERS_PATH:-}\"\n"
                "printf 'GBM_BACKENDS=%s\\n' \"${GBM_BACKENDS_PATH:-}\"\n"
                "printf 'LIBVA_DRIVERS=%s\\n' \"${LIBVA_DRIVERS_PATH:-}\"\n"
                "printf 'DRIRC=%s\\n' \"${DRIRC_CONFIGDIR:-}\"\n"
                "printf 'GRPC=%s\\n' \"${GRPC_DEFAULT_SSL_ROOTS_FILE_PATH:-}\"\n"
                "printf 'LD=%s\\n' \"${LD_LIBRARY_PATH:-}\"\n"
                "printf 'ARGS=%s\\n' \"$*\"\n"
            )
            fake_bin.chmod(stat.S_IRWXU)

            env = {
                "PATH": os.environ["PATH"],
                "SNAP": str(snap),
                "SNAP_ARCH": "amd64",
                "PYTHONHOME": "/custom/py",
                "QT_QPA_PLATFORMTHEME": "gtk3",
                "__EGL_VENDOR_LIBRARY_DIRS": "/host/egl",
                "LIBGL_DRIVERS_PATH": "/host/dri",
                "GBM_BACKENDS_PATH": "/host/gbm",
                "LIBVA_DRIVERS_PATH": "/host/va",
                "DRIRC_CONFIGDIR": "/host/drirc",
            }
            res = subprocess.run(
                ["bash", str(LOCAL_DIR / "plotjuggler-launch"), "--version"],
                env=env,
                capture_output=True,
                text=True,
                check=True,
            )
            lines = dict(line.split("=", 1) for line in res.stdout.strip().splitlines())
            self.assertEqual(lines["PYTHONHOME"], "/custom/py")
            self.assertEqual(lines["ARGS"], "--version")
            self.assertFalse(lines["LD"].startswith(":"))
            self.assertFalse(lines["LD"].endswith(":"))

            self.assertEqual(lines["PLATFORMTHEME"], "generic")
            self.assertEqual(lines["FONTCONFIG_FILE"], f"{snap}/etc/fonts/fonts.conf")
            self.assertEqual(lines["FONTCONFIG_PATH"], f"{snap}/etc/fonts")
            self.assertEqual(
                lines["EGL_VENDORS"],
                f"{snap}/etc/glvnd/egl_vendor.d:{snap}/usr/share/glvnd/egl_vendor.d"
                ":/etc/glvnd/egl_vendor.d:/usr/share/glvnd/egl_vendor.d",
            )
            self.assertEqual(lines["LIBGL_DRIVERS"], f"{snap}/usr/lib/x86_64-linux-gnu/dri")
            self.assertEqual(lines["GBM_BACKENDS"], f"{snap}/usr/lib/x86_64-linux-gnu/gbm")
            self.assertEqual(lines["LIBVA_DRIVERS"], f"{snap}/usr/lib/x86_64-linux-gnu/dri")
            self.assertEqual(lines["DRIRC"], f"{snap}/usr/share/drirc.d")

            del env["PYTHONHOME"]
            env["SNAP_ARCH"] = "arm64"
            res2 = subprocess.run(
                ["bash", str(LOCAL_DIR / "plotjuggler-launch")],
                env=env,
                capture_output=True,
                text=True,
                check=True,
            )
            lines2 = dict(line.split("=", 1) for line in res2.stdout.strip().splitlines())
            self.assertEqual(lines2["PYTHONHOME"], f"{snap}/usr")
            self.assertEqual(lines2["LIBGL_DRIVERS"], f"{snap}/usr/lib/aarch64-linux-gnu/dri")
            self.assertEqual(lines2["GBM_BACKENDS"], f"{snap}/usr/lib/aarch64-linux-gnu/gbm")
            self.assertEqual(lines2["LIBVA_DRIVERS"], f"{snap}/usr/lib/aarch64-linux-gnu/dri")


if __name__ == "__main__":
    unittest.main()
