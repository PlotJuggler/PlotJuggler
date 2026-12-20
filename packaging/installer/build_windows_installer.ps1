<#
.SYNOPSIS
  Build the PlotJuggler 4 Windows installer (Qt Installer Framework, offline).

.DESCRIPTION
  Stages the already-built pj_app.exe plus its runtime dependencies into a
  scratch packages tree, then runs binarycreator to produce one self-contained
  .exe. The source packages directory (packaging/installer/packages/) is NOT mutated by
  this script — everything is staged under $env:TEMP so a build never dirties
  the working tree.

    1. locate the built pj_app.exe under -BuildDir
    2. stage it under <stage>/packages/io.plotjuggler.application/data/bin/PlotJuggler4.exe
    3. resolve the curated plugin ids from pj-plugin-registry (unless
       -SkipPlugins), verify each published ZIP's SHA-256, and unpack it into
       data/lib/plotjuggler/plugins
    4. windeployqt the exe AND every bundled plugin DLL — matches PJ3 (a plugin can
       pull Qt modules the main exe does not)
    5. copy the FFmpeg + CPython + other Conan-shared runtime DLLs from the
       Conan cache that produced the build (constrained to package bin dirs)
    6. load every whitelisted plugin through the staged app and require an exact
       id/version match with no loader errors
    7. render config.xml / package.xml from templates into the stage tree
    8. binarycreator --offline-only -> PlotJuggler-<Version>-Windows-x64.exe
       (or, without -CleanReleaseName, PlotJuggler-<Version>-Windows-x64.<short-commit>.exe)

  This does NOT build the app or any plugins. Run it AFTER a Windows build of
  the app, e.g.
    conan install . --output-folder=build --build=missing \
        -s build_type=Release -s compiler.cppstd=20 \
        -o "cpython/*:shared=True"
    cmake --preset ... && cmake --build build --config Release

.PARAMETER BuildDir
  The PJ4 build directory (default: build). Searched for plotjuggler4.exe /
  pj_app.exe under Release/ (preferred) then RelWithDebInfo/.

.PARAMETER QtDir
  Qt kit dir that owns windeployqt.exe, e.g. C:\Qt\6.12.0\msvc2022_64.
  If empty, windeployqt is taken from PATH.

.PARAMETER IfwDir
  Directory containing binarycreator.exe. If empty, it is taken from PATH or
  auto-detected under C:\Qt\Tools\QtInstallerFramework\*\bin.

.PARAMETER SkipPlugins
  Skip downloading/bundling plugins for a fast core-only installer.

.PARAMETER PluginRegistryUrl
  Registry JSON URL (or local JSON path) used to resolve published plugin
  artifacts. Defaults to the development registry used by the marketplace.

.PARAMETER PluginIds
  Registry extension ids to bundle. Every requested id must have a valid artifact
  for -PluginPlatform; a missing entry, failed download, bad checksum, or malformed
  archive fails the installer build.

.PARAMETER PluginPlatform
  Registry platform key. The x64 Windows installer uses windows-x86_64.

.PARAMETER ConanHome
  Conan 2 cache root (default: %USERPROFILE%\.conan2). Source of the FFmpeg /
  CPython / other shared runtime DLLs that the build linked against.

.PARAMETER Version
  Installer version string, also used in the output file name. Default reads
  PJ_APP_VERSION from repo-root versions.env when present, otherwise falls
  back to the value hard-coded here.

.PARAMETER OutDir
  Where to write the installer .exe (default: current directory).

.PARAMETER CleanReleaseName
  Name the output PlotJuggler-<Version>-Windows-x64.exe instead of the default
  commit-stamped name, matching the Linux AppImage's plain
  PlotJuggler-<version>-<arch>.AppImage naming. Use for tag-triggered releases,
  where -Version is already the unique identifier; leave off for
  workflow_dispatch/dev builds, where the built commit's short hash
  disambiguates otherwise-identical-looking artifacts.

.PARAMETER StageDir
  Scratch directory for the staged package tree (default: $env:TEMP\pj4-installer-stage).
  Wiped at the start of every run.

.PARAMETER UpdateUrl
  Publish the installer with remote updates enabled, pointing the installed
  maintenance tool at this repository URL (e.g. https://apt.plotjuggler.io/windows).
  Omit it and the installer behaves exactly as before: the maintenance tool
  only uninstalls.

  This URL is compiled into the maintenance tool at INSTALL time, so it only
  ever reaches machines that installed a build which already carried it —
  turning it on does nothing for anyone who installed an earlier release.

.PARAMETER RepoOutDir
  Also run repogen over the same staged packages tree and write an IFW update
  repository here (wiped first). This is what -UpdateUrl points at once
  published; the two are set together in a release.

.NOTES
  Host requirements:
    - Qt 6.12.0 msvc2022_64 (windeployqt.exe) -- auto-found in .qt when present
    - Qt Installer Framework tools (binarycreator.exe), version PJ_QT_IFW_VERSION
      of versions.env -- see README.md, "Prerequisites on the Windows build host"
    - A populated Conan cache from the PJ4 build (FFmpeg + CPython DLLs)
    - Network access to the plugin registry and its published artifacts (unless
      -SkipPlugins or -PluginRegistryUrl points to a local registry mirror)
#>
param(
  [string]$BuildDir   = "build",
  [string]$QtDir      = "",
  [string]$IfwDir     = "",
  [switch]$SkipPlugins,
  [string]$PluginRegistryUrl = "https://raw.githubusercontent.com/PlotJuggler/pj-plugin-registry/refs/heads/development/registry.json",
  [string[]]$PluginIds = @(
    "mcap-loader", "csv-loader", "parquet-loader", "ulog-loader",
    "mp4-loader", "pointcloud-3d-loader",
    "dummy-streamer", "foxglove-bridge", "plotjuggler-bridge", "webrtc-client",
    "ros-parser", "protobuf-parser", "json-parser", "data-tamer-parser",
    "toolbox-quaternion", "toolbox-transform-editor", "toolbox-mosaico",
    "arrow-parser",
    # Also in the browser build (cmake/PjWasmOfficialPlugins.cmake).
    "toolbox-fft", "toolbox-anomaly-detector", "toolbox-data-exporter",
    "influx-parser", "navmap-parser", "candump-loader", "blf-loader", "mf4-loader"
  ),
  [string]$PluginPlatform = "windows-x86_64",
  [string]$ConanHome  = "$env:USERPROFILE\.conan2",
  [string]$Version    = "",
  [string]$OutDir     = ".",
  [string]$StageDir   = "",
  [switch]$CleanReleaseName,
  [string]$UpdateUrl  = "",
  [string]$RepoOutDir = ""
)

$ErrorActionPreference = "Stop"
function Info($m)  { Write-Host "[installer] $m" -ForegroundColor Cyan }
function Warn($m)  { Write-Host "[installer] WARNING: $m" -ForegroundColor Yellow }
function Die($m)   { Write-Host "[installer] ERROR: $m" -ForegroundColor Red; exit 1 }

$installerRoot = Split-Path -Parent $MyInvocation.MyCommand.Path      # ...\packaging\installer
$repoRoot      = Split-Path -Parent (Split-Path -Parent $installerRoot)
$pkgSrc        = Join-Path $installerRoot "packages\io.plotjuggler.application"
$configXmlSrc  = Join-Path $installerRoot "config.xml"
$packageXmlSrc = Join-Path $pkgSrc        "meta\package.xml"

# --- default version from versions.env -------------------------------------
if (-not $Version) {
  $versionsEnv = Join-Path $repoRoot "versions.env"
  if (Test-Path $versionsEnv) {
    $line = Get-Content $versionsEnv | Where-Object { $_ -match '^\s*PJ_APP_VERSION\s*=\s*(.+?)\s*$' } | Select-Object -First 1
    if ($line -and $Matches[1]) { $Version = $Matches[1] }
  }
}
if (-not $Version) { $Version = "3.999.1" }  # last-resort fallback
Info "target version: $Version"

# --- stage directory (scratch, wiped on every run) ------------------------
if (-not $StageDir) { $StageDir = Join-Path $env:TEMP "pj4-installer-stage" }
if (Test-Path $StageDir) { Remove-Item $StageDir -Recurse -Force }
$stagePackages = Join-Path $StageDir "packages"
$stagePkgRoot  = Join-Path $stagePackages "io.plotjuggler.application"
$stageMeta     = Join-Path $stagePkgRoot "meta"
$stageData     = Join-Path $stagePkgRoot "data"
# Prefix layout the installed app expects: <prefix>/bin holds the exe + all its
# runtime DLLs; plugins live in <prefix>/lib/plotjuggler/plugins, which the app
# resolves relative to the exe (bin -> ../lib/plotjuggler/plugins) and scans
# recursively. config.xml's TargetDir is <prefix>; $stageData maps to it.
$stageBin      = Join-Path $stageData "bin"
$stagePlugins  = Join-Path $stageData "lib\plotjuggler\plugins"
New-Item -ItemType Directory -Force -Path $stageMeta,$stageBin,$stagePlugins | Out-Null
Info "stage: $StageDir"

# --- resolve tools ---------------------------------------------------------
function Resolve-Exe([string]$name, [string]$hintDir) {
  if ($hintDir -and (Test-Path (Join-Path $hintDir $name))) { return (Join-Path $hintDir $name) }
  $cmd = Get-Command $name -ErrorAction SilentlyContinue
  if ($cmd) { return $cmd.Source }
  return $null
}

# Default -QtDir to the aqt layout inside the repo (.qt) when present, so a machine
# that installed Qt via scripts/install_qt6.sh / aqt needs no -QtDir.
if (-not $QtDir) {
  $pjQtVersion = (Select-String -Path (Join-Path $repoRoot "versions.env") -Pattern '^PJ_QT_VERSION=(.+)$').Matches[0].Groups[1].Value.Trim()
  $qtGuess = Join-Path $repoRoot ".qt\$pjQtVersion\msvc2022_64"
  if (Test-Path (Join-Path $qtGuess "bin\windeployqt.exe")) { $QtDir = $qtGuess; Info "auto-detected Qt: $QtDir" }
}
$qtBinDir = if ($QtDir) { Join-Path $QtDir "bin" } else { "" }
$windeployqt = Resolve-Exe "windeployqt.exe" $qtBinDir
if (-not $windeployqt) { Die "windeployqt.exe not found. Pass -QtDir <kit> (e.g. .qt\6.12.0\msvc2022_64 or C:\Qt\6.12.0\msvc2022_64) or add it to PATH." }
Info "windeployqt : $windeployqt"

# binarycreator and repogen ship in the same IFW bin directory, so one search
# serves both.
function Resolve-IfwTool([string]$name) {
  $found = Resolve-Exe $name $IfwDir
  if ($found) { return $found }
  # Search the usual IFW-tool locations. aqt lays them under <aqt-base>\Tools\
  # QtInstallerFramework, where <aqt-base> is two levels above the kit dir
  # (e.g. .qt\6.12.0\msvc2022_64 -> .qt); the Qt online installer uses C:\Qt\Tools.
  $ifwRoots = @()
  if ($QtDir) {
    $aqtBase = Split-Path -Parent (Split-Path -Parent $QtDir)
    if ($aqtBase) { $ifwRoots += (Join-Path $aqtBase "Tools\QtInstallerFramework") }
  }
  $ifwRoots += "C:\Qt\Tools\QtInstallerFramework"
  # The version versions.env pins comes first: sorted by name, 4.7 ranks above 4.11.
  $pjIfwVersion = (Select-String -Path (Join-Path $repoRoot "versions.env") -Pattern '^PJ_QT_IFW_VERSION=(.+)$').Matches[0].Groups[1].Value.Trim()
  foreach ($root in $ifwRoots) {
    $pinned = Join-Path $root "$pjIfwVersion\bin\$name"
    if (Test-Path $pinned) { return $pinned }
  }
  foreach ($root in $ifwRoots) {
    if (-not (Test-Path $root)) { continue }
    $cand = Get-ChildItem $root -Recurse -Filter $name -ErrorAction SilentlyContinue |
            Sort-Object FullName -Descending | Select-Object -First 1
    if ($cand) { return $cand.FullName }
  }
  return $null
}

$binarycreator = Resolve-IfwTool "binarycreator.exe"
if (-not $binarycreator) { Die "binarycreator.exe not found. Install the Qt Installer Framework tools (packaging/installer/README.md, "Prerequisites on the Windows build host") and/or pass -IfwDir." }
Info "binarycreator: $binarycreator"

# Resolved up front, not after the long staging run: a missing repogen should
# fail in the first seconds, not after windeployqt and the plugin downloads.
$repogen = ""
if ($RepoOutDir) {
  $repogen = Resolve-IfwTool "repogen.exe"
  if (-not $repogen) { Die "repogen.exe not found, but -RepoOutDir was given. It ships beside binarycreator in the Qt Installer Framework tools." }
  Info "repogen      : $repogen"
}

# --- locate the built app --------------------------------------------------
# Prefer Release (CI default), then RelWithDebInfo, then any config. The CMake
# target 'pj_app' has OUTPUT_NAME plotjuggler4; a pj_app.exe is accepted too.
function Find-AppExe {
  foreach ($cfg in @("Release","RelWithDebInfo","*")) {
    foreach ($name in @("plotjuggler4.exe","pj_app.exe")) {
      $glob = if ($cfg -eq "*") { $name } else { "$cfg\$name" }
      $hit = Get-ChildItem $BuildDir -Recurse -Filter $name -ErrorAction SilentlyContinue |
             Where-Object { $_.FullName -like "*\$glob" -or $cfg -eq "*" } |
             Sort-Object LastWriteTime -Descending | Select-Object -First 1
      if ($hit) { return $hit }
    }
  }
  return $null
}
$appExe = Find-AppExe
if (-not $appExe) { Die "plotjuggler4.exe / pj_app.exe not found under '$BuildDir'. Build PJ4 first (cmake --build build --config Release)." }
Info "app binary  : $($appExe.FullName)"

# --- stage the data payload ------------------------------------------------
$stagedExe = Join-Path $stageBin "PlotJuggler4.exe"
Copy-Item $appExe.FullName $stagedExe
Info "staged bin\PlotJuggler4.exe"

# The marketplace runs the first dlopen of a downloaded plugin inside
# pj-plugin-check rather than in the application process. ExtensionManager fails
# closed when the helper cannot be started, so an installer that omits it rejects
# every marketplace install. The helper must sit in the same directory as the
# application: the SDK opens plugin DLLs with LOAD_LIBRARY_SEARCH_DEFAULT_DIRS,
# which resolves their dependent DLLs against the loading executable's directory.
# It links no Qt, so windeployqt is not run over it.
$helperExe = Join-Path $appExe.Directory.FullName "pj-plugin-check.exe"
if (-not (Test-Path $helperExe)) {
  Die "pj-plugin-check.exe not found next to '$($appExe.FullName)'. Build the pj-plugin-check target first; without it the packaged app rejects every marketplace install."
}
Copy-Item $helperExe (Join-Path $stageBin "pj-plugin-check.exe")
Info "staged bin\pj-plugin-check.exe"

# Licences, installed with the app and carried by the portable ZIP: PlotJuggler's MPL-2.0, the LGPL-3.0 the installer
# pages show, and the third-party notices the build wrote (cmake/PjNotices.cmake), with every other licence text.
$stageLicenses = Join-Path $stageData "licenses"
New-Item -ItemType Directory -Force -Path $stageLicenses | Out-Null
$notices = Join-Path $BuildDir "pj_app\THIRD_PARTY_NOTICES.txt"
if (-not (Test-Path $notices)) { Die "$notices not found. Configure PJ4 first; the packages must ship it." }
Copy-Item $notices $stageLicenses
foreach ($name in @("license_mpl.txt", "license_lgpl.txt")) {
  Copy-Item (Join-Path $pkgSrc "meta\$name") $stageLicenses
}
Info "staged licenses\"

# --- download published plugins from pj-plugin-registry ---------------------------
# Plugin release ZIPs are the same marketplace artifacts the Linux AppImage bundles.
# They carry the plugin DLL + embedded-manifest sidecar and statically link their
# non-Qt dependencies, so the installer only needs to verify and unpack them.
function Read-PluginRegistry([string]$source) {
  try {
    if ($source -match '^[a-zA-Z][a-zA-Z0-9+.-]*://') {
      $remoteRegistry = Invoke-RestMethod -Uri $source
      return $remoteRegistry
    }
    if (-not (Test-Path -LiteralPath $source -PathType Leaf)) {
      Die "plugin registry not found: $source"
    }
    $localRegistry = Get-Content -LiteralPath $source -Raw | ConvertFrom-Json
    return $localRegistry
  } catch {
    Die "failed to read plugin registry '$source': $_"
  }
}

function Convert-Semver([string]$value, [string]$label) {
  $numeric = ($value -split '[-+]', 2)[0]
  try {
    return [System.Version]::Parse($numeric)
  } catch {
    Die "$label is not a numeric semantic version: '$value'"
  }
}

function Download-RegistryPlugins {
  Info "fetching plugin registry: $PluginRegistryUrl"
  $registry = Read-PluginRegistry $PluginRegistryUrl
  if (-not $registry -or -not $registry.extensions) {
    Die "plugin registry has no 'extensions' array: $PluginRegistryUrl"
  }

  $downloadRoot = Join-Path $StageDir "plugin-downloads"
  New-Item -ItemType Directory -Force -Path $downloadRoot | Out-Null
  $seen = @{}

  foreach ($id in $PluginIds) {
    if ($id -notmatch '^[A-Za-z0-9][A-Za-z0-9._-]*$') {
      Die "invalid plugin registry id '$id'"
    }
    if ($seen.ContainsKey($id)) { Die "duplicate plugin registry id '$id'" }
    $seen[$id] = $true

    # The registry keeps older releases of an id for older hosts: take the newest that ships our platform.
    $registryMatches = @($registry.extensions | Where-Object {
        $_.id -eq $id -and $_.platforms -and $_.platforms.PSObject.Properties[$PluginPlatform]
      })
    if ($registryMatches.Count -eq 0) {
      Die "plugin '$id' has no '$PluginPlatform' artifact in the registry"
    }
    foreach ($match in $registryMatches) {
      if (-not [string]$match.version) { Die "plugin '$id' has an empty registry version" }
    }
    $extension = $registryMatches |
      Sort-Object { Convert-Semver ([string]$_.version) "plugin '$id' registry version" } -Descending |
      Select-Object -First 1
    $extensionVersion = [string]$extension.version
    $platformProperty = $extension.platforms.PSObject.Properties[$PluginPlatform]
    $artifact = $platformProperty.Value
    $url = [string]$artifact.url
    $checksum = [string]$artifact.checksum
    if (-not $url) { Die "plugin '$id' has an empty '$PluginPlatform' URL" }
    $checksumMatch = [regex]::Match($checksum, '^sha256:([0-9a-fA-F]{64})$')
    if (-not $checksumMatch.Success) {
      Die "plugin '$id' has an invalid SHA-256 checksum: '$checksum'"
    }
    $expectedHash = $checksumMatch.Groups[1].Value.ToLowerInvariant()

    $zipPath = Join-Path $downloadRoot "$id.zip"
    Info "downloading plugin: $id $($extension.version)"
    try {
      Invoke-WebRequest -Uri $url -OutFile $zipPath -UseBasicParsing
    } catch {
      Die "failed to download plugin '$id' from '$url': $_"
    }
    $actualHash = (Get-FileHash -LiteralPath $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($actualHash -ne $expectedHash) {
      Die "checksum mismatch for plugin '$id' (want $expectedHash, got $actualHash)"
    }

    $unpackDir = Join-Path $downloadRoot "unpacked-$id"
    New-Item -ItemType Directory -Force -Path $unpackDir | Out-Null
    try {
      Expand-Archive -LiteralPath $zipPath -DestinationPath $unpackDir -Force
    } catch {
      Die "failed to unpack plugin '$id': $_"
    }

    # Official archives have one top-level <id>/ directory. Normalize that away
    # so the installed layout is always plugins/<id>/{manifest.json,*_plugin.dll}.
    $entries = @(Get-ChildItem -LiteralPath $unpackDir -Force)
    $payloadRoot = $unpackDir
    if ($entries.Count -eq 1 -and $entries[0].PSIsContainer) {
      $payloadRoot = $entries[0].FullName
    }
    $destination = Join-Path $stagePlugins $id
    New-Item -ItemType Directory -Force -Path $destination | Out-Null
    Get-ChildItem -LiteralPath $payloadRoot -Force |
      Copy-Item -Destination $destination -Recurse -Force

    $downloadedDlls = @(Get-ChildItem -LiteralPath $destination -Recurse -Filter "*_plugin.dll")
    if ($downloadedDlls.Count -eq 0) {
      Die "plugin '$id' archive contains no *_plugin.dll"
    }
    $manifests = @(Get-ChildItem -LiteralPath $destination -Recurse -Filter "manifest.json")
    if ($manifests.Count -ne 1) {
      Die "plugin '$id' archive must contain exactly one manifest.json (found $($manifests.Count))"
    }
    try {
      $packageManifest = Get-Content -LiteralPath $manifests[0].FullName -Raw | ConvertFrom-Json
    } catch {
      Die "plugin '$id' contains an invalid manifest.json: $_"
    }
    if ([string]$packageManifest.id -ne $id) {
      Die "plugin '$id' archive manifest declares id '$($packageManifest.id)'"
    }
    if ([string]$packageManifest.version -ne $extensionVersion) {
      Die "plugin '$id' archive version '$($packageManifest.version)' does not match registry version '$extensionVersion'"
    }
    $minimumHostVersion = [string]$packageManifest.min_plotjuggler_version
    if ($minimumHostVersion) {
      $minimumParsed = Convert-Semver $minimumHostVersion "plugin '$id' minimum PlotJuggler version"
      $hostParsed = Convert-Semver $Version "installer version"
      if ($minimumParsed -gt $hostParsed) {
        Die "plugin '$id' requires PlotJuggler $minimumHostVersion, but this installer is $Version"
      }
    }
    $resolvedPluginVersions[$id] = $extensionVersion
    Info "staged plugin: $id ($($downloadedDlls.Count) DLL(s))"
  }

  return @(Get-ChildItem -LiteralPath $stagePlugins -Recurse -Filter "*_plugin.dll" |
            Sort-Object FullName)
}

$resolvedPluginVersions = @{}
$pluginDlls = @()
if ($SkipPlugins) {
  Info "skipping plugins (-SkipPlugins) -> core-only installer"
} else {
  $pluginDlls = @(Download-RegistryPlugins)
  Info "staged $($pluginDlls.Count) plugin DLL(s) from $($PluginIds.Count) registry extension(s)"
}

# --- Qt deployment (Qt DLLs + Qt plugins + MSVC runtime) -------------------
# windeployqt has to be run over the exe AND every plugin DLL: a plugin can
# pull Qt modules (Qt Charts, Qt SVG, Qt QuickWidgets …) the main exe does
# not, and without walking each plugin those transitive Qt DLLs never land in
# the bundle — the classic "window doesn't render fully" symptom.
Info "running windeployqt on exe + plugins ..."
& $windeployqt --release --no-translations --compiler-runtime $stagedExe
if ($LASTEXITCODE -ne 0) { Die "windeployqt failed on the exe (exit $LASTEXITCODE)." }
# Only the bundled plugin DLLs — NOT every DLL in data\, which by now also holds the
# non-Qt files windeployqt itself dropped (D3Dcompiler_47.dll, opengl32sw.dll, …);
# running windeployqt over those makes it exit 1. Empty when -SkipPlugins.
foreach ($d in $pluginDlls) {
  # --dir $stageBin: the plugin lives under lib\..., but its extra Qt module DLLs
  # must land in bin\ next to the exe (the dir Windows searches at load time), not
  # next to the plugin — otherwise a plugin-only Qt module never resolves.
  & $windeployqt --dir $stageBin --release --no-translations $d.FullName
  # Warn, don't Die: a recursively-collected DLL that is not a Qt-linked plugin
  # makes windeployqt exit 1, which must not abort the whole bundle.
  if ($LASTEXITCODE -ne 0) { Warn "windeployqt on $($d.Name) returned $LASTEXITCODE -- harmless if it is not a Qt-linked plugin." }
}

# --- copy non-Qt runtime DLLs from the Conan cache -------------------------
# windeployqt only knows about Qt; Conan-shared deps are copied by hand.
#
# Constrain the search to Conan 2 package "bin" folders: both the downloaded
# layout (~/.conan2/p/<hash>/p/bin) and the built-from-source layout
# (~/.conan2/p/b/<hash>/p/bin, note the extra "b" segment). WITHOUT that
# constraint the recursive scan also picks up copies under a package's build
# tree (~/.conan2/p/b/<hash>/build/...), the "newest by mtime" may be one of
# those, and the sibling DLL copy pulls unrelated intermediates.
function Copy-ConanRuntime([string]$probeDll, [string]$label, [switch]$Required) {
  $hit = Get-ChildItem $ConanHome -Recurse -Filter $probeDll -ErrorAction SilentlyContinue |
         Where-Object { $_.FullName -match '\\p\\(?:b\\)?[^\\]+\\p\\bin\\' } |
         Sort-Object LastWriteTime -Descending | Select-Object -First 1
  if (-not $hit) {
    if ($Required) { Die "$label runtime not found in Conan cache ($ConanHome\p\[b\]*\p\bin\$probeDll). Was the build done with this cache?" }
    Warn "$label runtime ($probeDll) not found in Conan cache -- skipping (bundle it manually if the app needs it)."
    return
  }
  $srcDir = $hit.Directory.FullName
  $copied = 0
  foreach ($d in (Get-ChildItem $srcDir -Filter "*.dll")) { Copy-Item $d.FullName $stageBin -Force; $copied++ }
  Info "staged $copied $label DLL(s) from $srcDir"
}

Copy-ConanRuntime "avcodec*.dll" "FFmpeg"     -Required
Copy-ConanRuntime "python3*.dll" "CPython"    -Required
Copy-ConanRuntime "dav1d*.dll"   "libdav1d"           # AV1 decode via FFmpeg
Copy-ConanRuntime "draco*.dll"   "Draco"               # compressed pointcloud decode
Copy-ConanRuntime "zstd*.dll"    "zstd"
Copy-ConanRuntime "lz4*.dll"     "LZ4"
Copy-ConanRuntime "mcap*.dll"    "mcap"

# CPython needs its stdlib next to the DLL for the embedded interpreter to
# initialise. Copy Lib/, DLLs/ and any python3XX._pth from the same Conan
# package root as the python3XX.dll we just staged.
function Copy-CPythonStdlib {
  $pyDll = Get-ChildItem $ConanHome -Recurse -Filter "python3*.dll" -ErrorAction SilentlyContinue |
           Where-Object { $_.FullName -match '\\p\\(?:b\\)?[^\\]+\\p\\bin\\' } |
           Sort-Object LastWriteTime -Descending | Select-Object -First 1
  if (-not $pyDll) { Warn "CPython DLL missing -- stdlib bundling skipped."; return }
  # On Windows the Conan CPython package nests python3XX.dll, Lib/ (stdlib) and DLLs/
  # TOGETHER under <prefix>/bin — i.e. the stdlib lives in the DLL's OWN directory
  # (pj_scripting points PYTHONHOME there too). Look there, not one level up.
  $pyBin = $pyDll.Directory.FullName
  foreach ($sub in @("Lib", "DLLs")) {
    $src = Join-Path $pyBin $sub
    if (Test-Path $src) {
      Copy-Item $src $stageBin -Recurse -Force
      Info "staged CPython $sub/ from $src"
    } elseif ($sub -eq "Lib") {
      Warn "CPython Lib/ not found under $pyBin -- pj_scripting may fail to init the interpreter."
    }
  }
  # A pythonXX._pth next to the DLL makes CPython resolve its stdlib RELATIVE TO THE
  # DLL and ignore PYTHONHOME. That is what makes the interpreter portable: the
  # PJ_PYTHON_HOME baked into the binary is the build machine's Conan cache path,
  # which does not exist on the user's machine. Reuse the package's _pth if it ships
  # one; otherwise synthesize a minimal one named to match the DLL (python312.dll ->
  # python312._pth).
  $pth = Get-ChildItem $pyBin -Filter "python3*._pth" -ErrorAction SilentlyContinue | Select-Object -First 1
  if ($pth) {
    Copy-Item $pth.FullName $stageBin -Force
    Info "staged $($pth.Name)"
  } else {
    $pthName = [System.IO.Path]::GetFileNameWithoutExtension($pyDll.Name) + "._pth"
    Set-Content -Path (Join-Path $stageBin $pthName) -Value @(".", "Lib", "DLLs", "import site") -Encoding ASCII
    Info "generated $pthName (portable stdlib path, relative to the DLL)"
  }
}
Copy-CPythonStdlib

# --- prove every whitelisted plugin loads in the staged application ----------------
# Download/checksum success is not sufficient: this exercises the real host loader,
# embedded C-ABI manifest, instance creation/capability probe, dialog-vtable contract,
# and the final staged DLL search path. Missing, extra, wrong-version, or unloadable
# plugins make the release fail before binarycreator runs.
if ($pluginDlls.Count -gt 0) {
  $validationArgs = @("--validate-plugins", $stagePlugins)
  foreach ($id in $PluginIds) {
    $validationArgs += "--expect-plugin"
    $validationArgs += "$id=$($resolvedPluginVersions[$id])"
  }
  Info "validating $($PluginIds.Count) whitelisted plugin(s) with the staged app ..."
  # PlotJuggler4.exe is a GUI-subsystem binary: run bare, its report reaches no log. Piping hands it
  # real stdout/stderr handles; 'Continue' keeps its stderr lines from stopping the script.
  $prevEAP = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
  & $stagedExe @validationArgs 2>&1 | ForEach-Object { Write-Host "$_" }
  $validationExit = $LASTEXITCODE
  $ErrorActionPreference = $prevEAP
  if ($validationExit -ne 0) {
    Die "staged plugin validation failed (exit $validationExit)"
  }
}

# --- render config.xml + package.xml from source into the stage tree -------
# Templates carry a __PJ_VERSION__ token; the source XMLs stay clean so a
# build never dirties the working tree (the classic "why does my checkout
# look modified" trap).
function Render-Template([string]$src, [string]$dst) {
  (Get-Content -Raw $src) `
    -replace '__PJ_VERSION__', $Version `
    -replace '__PJ_RELEASE_DATE__', (Get-Date -Format 'yyyy-MM-dd') |
    Set-Content $dst
}
Render-Template $configXmlSrc  (Join-Path $StageDir "config.xml")
Render-Template $packageXmlSrc (Join-Path $stageMeta "package.xml")

# --- remote updates (optional) ---------------------------------------------
# Injected here rather than templated into config.xml so that a build without
# -UpdateUrl carries no <RemoteRepositories>: an empty <Url/> would leave every
# maintenance tool polling nothing on each launch.
if ($UpdateUrl) {
  $cfgPath = Join-Path $StageDir "config.xml"
  $closing = "</Installer>"
  $cfg = (Get-Content -Raw $cfgPath).TrimEnd()
  if (-not $cfg.EndsWith($closing)) { Die "config.xml does not end with $closing; cannot inject the update repository." }
  # Built by concatenation rather than -replace: a URL is substituted verbatim
  # here, while -replace would read a '$' in it as a capture-group reference.
  $block = @"

  <RemoteRepositories>
    <Repository>
      <Url>$UpdateUrl</Url>
      <Enabled>1</Enabled>
      <DisplayName>PlotJuggler 4 updates</DisplayName>
    </Repository>
  </RemoteRepositories>
$closing
"@
  Set-Content $cfgPath ($cfg.Substring(0, $cfg.Length - $closing.Length).TrimEnd() + $block)
  Info "remote updates: $UpdateUrl"
}

# Non-templated meta files (script, UI, licenses) go verbatim.
foreach ($f in Get-ChildItem (Join-Path $pkgSrc "meta") -File | Where-Object { $_.Name -ne "package.xml" }) {
  Copy-Item $f.FullName $stageMeta -Force
}

# --- build the installer ---------------------------------------------------
if (-not (Test-Path $OutDir)) { New-Item -ItemType Directory -Force -Path $OutDir | Out-Null }
if ($CleanReleaseName) {
  # Tag releases: -Version is already the unique identifier, so name the
  # artifact to match the Linux AppImage's plain PlotJuggler-<version>-<arch>.
  $outExe = Join-Path (Resolve-Path $OutDir) "PlotJuggler-$Version-Windows-x64.exe"
} else {
  # Dev/dispatch builds: stamp with the built commit's short hash so
  # otherwise-identical-looking artifacts stay distinguishable. Matches the
  # AppImage's -commit-hash suffix convention.
  $prevEAP = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
  $shortHash = (& git -C $repoRoot rev-parse --short HEAD 2>$null | Select-Object -First 1)
  $ErrorActionPreference = $prevEAP
  if (-not $shortHash) { Die "Could not resolve the built commit's hash in $repoRoot." }
  $shortHash = "$shortHash".Trim()
  $outExe = Join-Path (Resolve-Path $OutDir) "PlotJuggler-$Version-Windows-x64.$shortHash.exe"
}
# From IFW 4.10 on, --offline-only strips <RemoteRepositories> from the installer, and the installed
# maintenance tool then has nowhere to look for updates. --hybrid keeps them: the installer still installs
# its embedded payload without the network. It refuses a config.xml that names no repository.
$installerKind = if ($UpdateUrl) { "--hybrid" } else { "--offline-only" }
Info "running binarycreator $installerKind -> $outExe"
& $binarycreator $installerKind -c (Join-Path $StageDir "config.xml") -p $stagePackages $outExe
if ($LASTEXITCODE -ne 0) { Die "binarycreator failed (exit $LASTEXITCODE)." }

# --- update repository (optional) ------------------------------------------
# Generated from the SAME staged packages tree the installer was just built
# from, so the offline installer and the update repository can never describe
# different payloads for one version.
if ($RepoOutDir) {
  # repogen refuses to write into a populated directory without --update, and
  # a full regeneration is what gets published, so start clean.
  if (Test-Path $RepoOutDir) { Remove-Item $RepoOutDir -Recurse -Force }
  New-Item -ItemType Directory -Force -Path $RepoOutDir | Out-Null
  $repoAbs = (Resolve-Path $RepoOutDir).Path
  Info "running repogen -> $repoAbs"
  & $repogen -p $stagePackages $repoAbs
  if ($LASTEXITCODE -ne 0) { Die "repogen failed (exit $LASTEXITCODE)." }
  $updatesXml = Join-Path $repoAbs "Updates.xml"
  if (-not (Test-Path $updatesXml)) { Die "repogen produced no Updates.xml in $repoAbs." }
  # The version in Updates.xml is what a maintenance tool compares against the
  # installed one; a mismatch here means nobody is ever offered the update.
  if ((Get-Content -Raw $updatesXml) -notmatch [regex]::Escape("<Version>$Version</Version>")) {
    $found = (Select-String -Path $updatesXml -Pattern '<Version>.*?</Version>' -AllMatches).Matches.Value -join ", "
    Die "Updates.xml advertises [$found], not $Version."
  }
  Info "update repository: $repoAbs"
}

Info "DONE: $outExe"
