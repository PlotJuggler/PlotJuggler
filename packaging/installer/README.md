# PlotJuggler 4 — Windows installer (Qt Installer Framework)

A self-contained Windows installer for PJ4, built with the **Qt Installer
Framework** (IFW). Output is a single
offline `.exe`: a wizard that installs the app with a Start-Menu + Desktop
shortcut and a maintenance/uninstall tool. Tag-triggered releases name it
`PlotJuggler-<version>-Windows-x64.exe` (`-CleanReleaseName`, matching the
Linux AppImage's plain `PlotJuggler-<version>-<arch>.AppImage`); other builds
default to `PlotJuggler-<version>-Windows-x64.<short-commit>.exe`, stamped
with the built commit's short hash so otherwise-identical-looking dev
artifacts stay distinguishable.

The Windows release job also produces a portable ZIP from the same staged
application payload. Users extract it and run `bin\PlotJuggler4.exe` without
installing anything; see [Portable ZIP](#portable-zip).

## Layout

```
packaging/installer/
├── config.xml                                     # installer identity — version tokenised as __PJ_VERSION__
├── build_windows_installer.ps1                    # staging + binarycreator orchestrator (run on Windows)
├── build_windows_portable.ps1                     # ZIP of the staged payload
├── publish_update_repo.ps1                        # publishes IFW online update repository metadata
└── packages/
    └── io.plotjuggler.application/
        └── meta/
            ├── package.xml                        # component metadata — version tokenised
            ├── installscript.qs                   # shortcuts, per-user install, custom target-dir page
            ├── targetwidget.ui                    # the target-dir wizard page
            ├── license_mpl.txt                    # MPL-2.0 (PlotJuggler)
            └── license_lgpl.txt                   # LGPL-3.0 (Qt), verbatim
```

The **source tree is templated** (`__PJ_VERSION__` / `__PJ_RELEASE_DATE__`
placeholders) and never mutated by a build: the script renders the XMLs into
a scratch staging directory under `%TEMP%\pj4-installer-stage` and points
`binarycreator -p` at that staged `packages/` tree.

### Installed layout (prefix tree)

The staged payload mirrors the prefix layout the app discovers plugins from —
the same convention the Linux AppImage uses (`bin` beside `lib`):

```
<TargetDir>/                         # @ApplicationsDirX64@/PlotJuggler4
├── bin/
│   ├── PlotJuggler4.exe             # + pj-plugin-check.exe, Qt DLLs, Qt plugins, MSVC runtime, FFmpeg, CPython (+ Lib/, DLLs/, ._pth)
│   └── platforms/ …
├── licenses/                        # license_mpl.txt, license_lgpl.txt, THIRD_PARTY_NOTICES.txt
└── lib/plotjuggler/plugins/         # verified published plugins; app resolves bin/../lib/plotjuggler/plugins
    └── <registry-id>/
        ├── manifest.json
        └── *_plugin.dll
```

The app scans `bin/../lib/plotjuggler/plugins` (via `applicationDirPath`), so
bundled plugins MUST live there — dropping them next to the exe is not scanned.
Plugins load their Qt/FFmpeg/CPython DLLs from `bin/` (the exe's directory, which
Windows searches at load time); `windeployqt --dir bin` puts any plugin-only Qt
modules there too.

## Prerequisites on the Windows build host

- **PJ4 already built** (Release) with CPython enabled (via `.\build.bat` or `.\build.bat --minimal`; `conanfile.txt`
  already sets `cpython/*:shared=True` so `python3XX.dll` is built):
  ```powershell
  .\scripts\windows\install_qt6.ps1
  .\build.bat --minimal
  ```
- **The `msvc2022_64` Qt kit of `PJ_QT_VERSION`** (`versions.env`) — for `windeployqt.exe`. Auto-detected under `.qt`
  (the `scripts/windows/install_qt6.ps1` / aqt layout); otherwise pass `-QtDir`.
- **Qt Installer Framework tools, version `PJ_QT_IFW_VERSION`** (`versions.env`) — for `binarycreator.exe`.
  Install via the Qt Maintenance Tool, or `aqt install-tool --outputdir .qt windows desktop tools_ifw
  qt.tools.ifw.<version without its dot>` with the aqt commit `windows-release.yml` installs (aqt 3.3.0 did not
  find IFW 4.10 or 4.11). Auto-detected next to `-QtDir` (aqt `.qt\Tools`) and under `C:\Qt\Tools`, the pinned
  version first. An installer built with IFW older than 4.10 cannot be uninstalled from Windows Settings
  ([QTIFW-3330](https://qt-project.atlassian.net/browse/QTIFW-3330)): its maintenance tool opens and closes.
- **Network access to the plugin registry and the selected release artifacts.**
  Plugins are downloaded from `pj-plugin-registry` and their registry SHA-256 is
  mandatory. Use `-SkipPlugins` for an app-only installer, or point
  `-PluginRegistryUrl` at a local registry mirror.

## Conan packages in CI

The Windows CI and release workflows install with `-r=conancenter -r=plotjuggler-conan`
(`scripts/configure_conan_remote.sh` registers the second, which serves what ConanCenter lacks;
anonymous read is enough), keep `~/.conan2` in the Actions cache keyed on `conanfile.txt` and
`conan.lock` (the "Compute Conan cache key" step of `windows-ci.yml`), and build from source what
neither remote has. No workflow uploads Conan packages, so no JFrog credential is configured.

## Usage

From the repo root, after a Windows build of the app — a plain run downloads the
curated published plugins and produces the full installer:

```powershell
.\packaging\installer\build_windows_installer.ps1
```

`-QtDir` / `-IfwDir` are auto-detected (`.qt` first, then `C:\Qt`); pass them only
if Qt/IFW live elsewhere. `-Version` defaults to `PJ_APP_VERSION` from repo-root
`versions.env`; override with `-Version <x.y.z>`.

The script:

1. Locates the built `plotjuggler4.exe` / `pj_app.exe` under `-BuildDir`; stages
   it as `bin\PlotJuggler4.exe` in a scratch tree under `%TEMP%`.
2. Resolves every id in `-PluginIds` against `-PluginRegistryUrl` for
   `windows-x86_64`, downloads the published marketplace ZIP, verifies its
   mandatory SHA-256, checks the package manifest id/version, and unpacks it under
   `lib\plotjuggler\plugins\<registry-id>`. A missing or malformed whitelisted
   plugin fails the release; nothing is silently skipped.
3. Runs `windeployqt` over the exe **and every bundled plugin DLL** (`--dir bin`,
   so plugin-only Qt modules land in `bin`).
4. Copies the FFmpeg + CPython runtime DLLs from the Conan cache (both the
   downloaded `~/.conan2/p/<hash>/p/bin` and built-from-source
   `~/.conan2/p/b/<hash>/p/bin` layouts; everything else in the graph is static).
5. Copies the CPython `Lib/` + `DLLs/` (from the DLL's own dir — the Conan package
   nests them next to `python3XX.dll` on Windows) and either reuses the package's
   `python3XX._pth` or synthesizes one, so the embedded interpreter resolves its
   stdlib relative to the DLL instead of the build-machine `PYTHONHOME` baked into
   the binary.
6. Runs the staged app's `--validate-plugins` mode. This loads every downloaded
   DLL through the real runtime catalog and checks the embedded C-ABI manifest,
   instance/capability probe, dialog-vtable contract, exact registry id/version,
   and absence of non-whitelisted plugins. Any failure stops before packaging.
7. Renders `config.xml` / `package.xml` into the stage tree (version +
   release-date tokens substituted).
8. Runs `binarycreator` against the stage: `--hybrid` with `-UpdateUrl`, `--offline-only` without. Both installers
   carry their payload; from IFW 4.10 on, `--offline-only` strips `<RemoteRepositories>`, so only the hybrid one
   leaves a maintenance tool that can update.

Options: `-SkipPlugins` (fast core-only installer), `-PluginIds a,b,c` (override
the curated registry ids), `-PluginRegistryUrl <url-or-json-path>` (registry
source), `-PluginPlatform <key>` (defaults to `windows-x86_64`), and
`-CleanReleaseName` (name the output `PlotJuggler-<Version>-Windows-x64.exe`
instead of the commit-stamped default — used by release CI on tag builds).

The default whitelist is the `$PluginIds` default in `build_windows_installer.ps1`: the published
plugins the app is expected to ship with, including every plugin of the browser build
(`cmake/PjWasmOfficialPlugins.cmake`).

## Portable ZIP

After building the installer, package its staged payload with:

```powershell
$stage = Join-Path $env:TEMP "pj4-package-stage"
.\packaging\installer\build_windows_installer.ps1 -StageDir $stage
.\packaging\installer\build_windows_portable.ps1 `
    -StageDir $stage -OutFile ".\PlotJuggler4-Windows-x64-portable.zip"
```

The ZIP contains `bin/`, `lib/plotjuggler/plugins/` and `licenses/`: the MPL and
LGPL texts and `THIRD_PARTY_NOTICES.txt`, which the installer installs too
([Licences](../README.md#licences)). Qt, MSVC, FFmpeg, Python (including its
standard library), the plugin-check helper and bundled extensions all come
from the installer's validated staging tree. Installer metadata and its
maintenance tool are not part of the archive.

Extract the whole ZIP and run `bin\PlotJuggler4.exe`. Settings and downloaded
extensions use the normal per-user storage; this package does not move them
beside the executable. To update the application, extract a newer portable ZIP.

`windows-release.yml` builds both packages. The portable filename uses the
installer's version and optional commit stamp, with `-portable.zip` replacing
`.exe`. The job extracts it into a path containing spaces and runs the D3D11
render check and embedded-Python self-test with only System32 on the app's
`PATH`, before installing anything. Both packages are uploaded as workflow
artifacts; version-tag builds attach both to the GitHub Release.

## Install-time behaviour

- **Install directory** — the wizard offers `Program Files\PlotJuggler4`
  (`@ApplicationsDirX64@` in `config.xml`), which needs elevation; the installer
  asks for it when it writes there. The user can pick another directory.
- **Existing install** — if the target directory already contains a PJ4 install,
  the wizard refuses it and tells the user to uninstall first (`maintenancetool.exe`,
  "Remove all components", or Settings > Apps; an install made by PlotJuggler 4.2.2 or older keeps its IFW 4.7
  maintenance tool, which Settings cannot start on some Windows 11 machines). It does not run
  `maintenancetool purge` itself: started from the unelevated installer, the purge
  aborts under Program Files yet exits 0, and installing over the old tree left its
  files and a second Add/Remove Programs entry (IFW 4.7, Windows 11 with UAC).
- **Shortcuts** — Start Menu and Desktop link to `PlotJuggler4.exe`.

## Remote updates (maintenance tool)

Off unless a release opts in. `build_windows_installer.ps1` takes two
parameters that are set together:

| Parameter | Effect |
|---|---|
| `-UpdateUrl <url>` | Injects a `<RemoteRepositories>` entry into the staged `config.xml`, so the installed maintenance tool gains a "Update components" path pointing at `<url>`. |
| `-RepoOutDir <dir>` | Also runs `repogen` over the *same* staged packages tree, writing an IFW update repository there. |

They are generated from one staging run on purpose: the offline installer and
the update repository can then never describe different payloads for the same
version.

`publish_update_repo.ps1` uploads that repository to the R2 bucket that also
hosts the [apt repository](../deb/README.md#publishing-to-the-apt-repository),
under the path of the update URL (`windows/` in production). Release CI runs
both from `windows-release.yml`, gated on the repository variable
`PJ4_WINDOWS_UPDATE_URL` and using the same R2 secrets as the Linux side.
Without that variable the installer carries no update repository and nothing is
published.

### Rehearsing on a staging prefix

A tag is the only production trigger, so the path is rehearsed with a manual
run whose `update_url` input points somewhere users never look (the workflow
refuses the production URL):

```bash
gh workflow run windows-release.yml --ref <branch> \
  -f update_url=https://updates.plotjuggler.io/windows-staging -f version=4.0.1
# after it finishes, with <run-id> of the first run:
gh workflow run windows-release.yml --ref <branch> \
  -f update_url=https://updates.plotjuggler.io/windows-staging -f version=4.0.2 \
  -f update_check_from_run=<run-id>
```

The first run proves `repogen`, the `Updates.xml` assertion and the upload.
The second publishes 4.0.2, then its `update-check` job installs the first
run's 4.0.1 installer headlessly on a Windows runner and updates it through the
maintenance tool's command line (`check-updates`, `update`), asserting that
`components.xml` reports 4.0.2 afterwards. First it installs the same
installer with the update host blocked, proving an installer carrying
`<RemoteRepositories>` still installs offline. No Windows machine is needed. The
two runs share a concurrency group, so start the second only once the first
has finished. Each rehearsal needs version numbers never published to that
prefix before: archives go up immutable, and the publisher refuses to replace one
already published with different content; deleting `windows-staging/` from the bucket does not clear what the edge has
already cached.

The maintenance tool runs the component's `installscript.qs` too, so anything
there that only makes sense for a first install (the target-directory page,
the replace-existing-installation prompt) must return early unless
`installer.isInstaller()`; during an update, `TargetDir` is the installation
being updated.

`config.xml` itself stays clean — the block is injected at render time rather
than templated, so a build without `-UpdateUrl` has no `<RemoteRepositories>`
entry. An empty `<Url/>` would leave every maintenance tool polling nothing on
each launch.

### Upload order

The maintenance tool reads `Updates.xml` and then fetches the component
archives it names, so the publisher uploads archives first and `Updates.xml`
last. A tool polling mid-publish then sees an index older than the payload,
never one promising an archive that has not landed. (The apt publisher follows
the same rule for the same reason.)

### Before relying on it

- **The URL is compiled in at install time.** Only machines that installed a
  build already carrying `-UpdateUrl` can ever check for updates — turning
  this on does nothing for anyone who installed an earlier release.
- **What an older installer installs.** Built with IFW 4.7 and `--offline-only`, an installer carrying
  `<RemoteRepositories>` consulted the update repository while installing, so running it after a newer release was
  published installed the newer release. The `--hybrid` installers IFW 4.11 builds are documented as offline
  installers whose installation can be updated afterwards, so they should install their own payload; that has not
  been observed. The rehearsal's `update-check` pins the install to the older run's repository with
  `--set-temp-repository`, which reproduces a machine that installed earlier either way.
- **No delta updates.** The app is a single component of several hundred MB,
  so an update re-downloads the whole payload. The `.deb` behaves the same
  way; do not expect Chrome-style patching.
- **Integrity rests on TLS.** IFW has no signing mechanism comparable to the
  apt repository's detached GPG signature, so the trust anchor is the HTTPS
  certificate of the update host. Authenticode-signing the installer and
  maintenance tool is the usual complement — see the code-signing gap below.

## Known gaps

- **No code signing.** The `.exe` is unsigned, so SmartScreen warns on first
  run ("More info" → "Run anyway").
- **ROS 2 subscriber.** The ros2-stream build system is Linux-only, so ROS
  streaming is absent from the Windows installer.
- **Assistant Agent.** `toolbox-assistant-agent` is published for Windows, but
  its backends drive the `claude`/`codex` CLI through POSIX-only code, so it
  is bundled on Linux only (AppImage/.deb) and left out of the whitelist here.
