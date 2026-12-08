#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Bundle checksum-verified marketplace archives for PJ4's per-user startup seed."""

import argparse
import calendar
import hashlib
import json
import os
import re
import shutil
import stat
import tempfile
import urllib.request
import zipfile
from pathlib import Path, PurePosixPath


PLATFORMS = {"amd64": "linux-x86_64", "arm64": "linux-arm64"}
# The AppImage's set: keep in lockstep with BUNDLE_IDS in packaging/appimage/build_appimage.sh.
BUNDLE_IDS = (
    "csv-loader",
    "mcap-loader",
    "parquet-loader",
    "ulog-loader",
    "mp4-loader",
    "pointcloud-3d-loader",
    "dummy-streamer",
    "foxglove-bridge",
    "plotjuggler-bridge",
    "webrtc-client",
    "ros-parser",
    "protobuf-parser",
    "json-parser",
    "data-tamer-parser",
    "toolbox-quaternion",
    "toolbox-transform-editor",
    "toolbox-mosaico",
    "arrow-parser",
    "toolbox-fft",
    "toolbox-anomaly-detector",
    "toolbox-data-exporter",
    "influx-parser",
    "navmap-parser",
    "candump-loader",
    "blf-loader",
    "mf4-loader",
    "toolbox-assistant-agent",
    "ros2-topic-subscriber",
)


def version_key(version):
    """Order SemVer 2.0.0 versions; build metadata is ignored and pre-releases sort below releases."""
    core_and_pre = version.split("+", 1)[0]
    release, _, pre = core_and_pre.partition("-")
    numbers = tuple(int(part) for part in release.split("."))
    pre_parts = tuple((0, int(part)) if part.isdigit() else (1, part) for part in pre.split(".")) if pre else ()
    return numbers, not pre, pre_parts


def incompatibility(metadata, sdk_version):
    """Return why this build cannot load the extension, or None when it can.

    Matches evaluatePluginCompatibility in pj_marketplace/include/pj_marketplace/plugin_compatibility.hpp:
    min_plotjuggler_version is deprecated and never gates; min_sdk_required is the version gate.
    """
    minimum = metadata.get("min_sdk_required")
    if minimum and version_key(minimum) > version_key(sdk_version):
        return (
            f"{metadata['id']} {metadata['version']} requires min_sdk_required={minimum}; "
            f"build provides {sdk_version}"
        )
    return None


def select_release(releases, platform, sdk_version):
    """Pick the newest release that ships the platform and that this build can load.

    The registry keeps older releases of an id for older hosts.
    """
    usable = [
        release
        for release in releases
        if platform in release.get("platforms", {}) and not incompatibility(release, sdk_version)
    ]
    return max(usable, key=lambda release: version_key(release["version"]), default=None)


def install_extension(extension, platform, destination, sdk_version):
    """Download and validate one archive before copying its complete payload."""
    extension_id = extension["id"]
    artifact = extension["platforms"][platform]
    checksum = artifact.get("checksum", "")
    if not re.fullmatch(r"sha256:[0-9a-f]{64}", checksum):
        raise ValueError(f"Missing or invalid SHA256 for {extension_id}: {checksum!r}")
    url = artifact["url"]
    if not url.startswith("https://"):
        raise ValueError(f"Expected HTTPS archive for {extension_id}: {url!r}")
    print(f"Bundling {extension_id} {extension['version']} ({platform})", flush=True)
    with tempfile.TemporaryDirectory(prefix="pj-extension-") as temporary:
        work = Path(temporary)
        archive_path = work / "extension.zip"
        with urllib.request.urlopen(url, timeout=60) as response, archive_path.open("wb") as output:
            shutil.copyfileobj(response, output)
        with archive_path.open("rb") as archive_file:
            digest = hashlib.file_digest(archive_file, "sha256").hexdigest()
        expected_digest = checksum[7:]
        if digest != expected_digest:
            raise ValueError(
                f"SHA256 mismatch for {extension_id}: expected {expected_digest}, got {digest}"
            )
        unpacked = work / "unpacked"
        with zipfile.ZipFile(archive_path) as archive:
            for member in archive.infolist():
                path = PurePosixPath(member.filename)
                mode = member.external_attr >> 16
                if path.is_absolute() or ".." in path.parts or "\\" in member.filename or stat.S_ISLNK(mode):
                    raise ValueError(f"Unsafe archive entry: {member.filename}")
            archive.extractall(unpacked)
            for member in archive.infolist():
                if member.is_dir():
                    continue
                extracted = unpacked / member.filename
                mode = (member.external_attr >> 16) & 0o777
                if mode:
                    extracted.chmod(mode)
                # The app recognises an already-seeded bundled plugin by its library's size and
                # mtime: keep the archive's time, or every snap build looks like a new plugin.
                stamp = calendar.timegm(member.date_time)
                os.utime(extracted, (stamp, stamp))
        entries = list(unpacked.iterdir())
        payload = entries[0] if len(entries) == 1 and entries[0].is_dir() else unpacked
        manifest = json.loads((payload / "manifest.json").read_text())
        if manifest.get("id") != extension_id or manifest.get("version") != extension["version"]:
            raise ValueError(
                f"Manifest id/version mismatch for {extension_id}: "
                f"expected ({extension_id}, {extension['version']}), "
                f"got ({manifest.get('id')}, {manifest.get('version')})"
            )
        reason = incompatibility(manifest, sdk_version)
        if reason:
            raise ValueError(reason)
        target = destination / extension_id
        if target.exists():
            shutil.rmtree(target)
        shutil.copytree(payload, target)


def main():
    """Resolve the curated set from the registry for the build architecture."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("registry", type=Path)
    parser.add_argument("architecture", choices=PLATFORMS)
    parser.add_argument("destination", type=Path)
    parser.add_argument("--sdk-version", required=True)
    args = parser.parse_args()
    registry = json.loads(args.registry.read_text())
    platform = PLATFORMS[args.architecture]
    by_id: dict[str, list[dict]] = {}
    for extension in registry["extensions"]:
        by_id.setdefault(extension["id"], []).append(extension)
    for extension_id in BUNDLE_IDS:
        release = select_release(by_id.get(extension_id, ()), platform, args.sdk_version)
        if not release:
            raise ValueError(
                f"Registry has no {extension_id} for {platform} that SDK {args.sdk_version} can load"
            )
        install_extension(release, platform, args.destination, args.sdk_version)


if __name__ == "__main__":
    main()
