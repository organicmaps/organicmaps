# Windows desktop runtime staging

This document covers staging the Windows desktop runtime. Installers, signing,
package identities, the VCLibs dependency version, and update feeds are not
covered.

## Build and stage

Configure separate x64 MSVC/Qt build directories for each channel. Use the same
tested Qt installation for the build and `windeployqt`. Example:

```powershell
cmake --preset release -B build/windows-direct `
  -DBUILD_TESTING=OFF -DBUILD_DESIGNER=OFF `
  -DOMIM_WINDOWS_DISTRIBUTION=direct
cmake --build build/windows-direct --target desktop
cmake --install build/windows-direct --prefix dist/windows-direct `
  --component WindowsRuntime
```

Use a fresh staging prefix on each attempt. The install component puts `OrganicMaps.exe`
in the prefix root and immutable resources under `data/`, runs that Qt installation's
`windeployqt --release --no-compiler-runtime --no-translations`, and writes
`build-provenance.json` with file hashes, source commit, Qt version, and the map
catalog version. The resources shared with the macOS bundle are listed in
`qt/runtime_resources.txt`; the Windows stage also includes bundled ICU data.
`licenses/` contains the repository's license and notice files.
Qt's LGPLv3 and GPLv3 texts are staged under `licenses/LICENSES/Windows/` from
[`LICENSES/Windows`](../LICENSES/Windows).
The installer must declare the retail `Microsoft.VCLibs.140.00.UWPDesktop`
framework dependency matching the toolchain; staging does not install it.

The Windows Release CI job also uploads `WindowsDirect-unsigned-stage-<run id>`
from this component. Download it from the workflow run's Artifacts section and
extract it on another Windows x64 machine. Run `OrganicMaps.exe` from the extracted
folder; this artifact is a staged folder, not an installer or MSIX. The test
machine needs a compatible Visual C++ runtime already installed because the
MSIX-oriented stage omits compiler runtime files. CI fetches 128 commits to match
the version script's history window when counting commits on the release date.
Do not distribute this artifact as a release.

For a direct or Store distribution, Release, bundled third-party libraries,
and `BUILD_DESIGNER=OFF` are required. `tools/unix/version.sh windows_version`
generates `YYYY.MMDD.COUNT.0` for both channels, leaving the Store revision
component at zero. Development builds use the resources directory when it is
writable, otherwise `%LOCALAPPDATA%\OrganicMaps`. The `WindowsRuntime` component
is available only for direct and Store builds; development builds use the
regular install rules.

## User data and channel changes

Direct and Store builds use separate roots below the user's local application
data directory: `OrganicMaps\WindowsDirect` and `OrganicMaps\WindowsStore`.
Settings, downloaded maps, and launch logs go there. Startup cleanup keeps the
current log and nine recent logs; logs held by other instances are retried on
the next launch. The application does not move or
delete older developer data under adjacent `data/` or
`%LOCALAPPDATA%\OrganicMaps`. Package virtualization can change the physical
location seen by a packaged app; inspect it on an installed test system.

Before switching channels or uninstalling, open Bookmarks in the old app, select
each category, and export it as KMZ. Verify each file exists. Import the KMZ files
in the new app and check their contents before removing the old installation.
Bookmark export excludes settings and downloaded maps. Compatible map and terrain
files can be opened separately in the new installation. Keep the old installation
and export files until the import has been verified.

## File associations and updates

For MSIX, add the [file association extension](../qt/res/windows/map-file-associations.xml)
under the application's `Extensions` in the package manifest. The exe's Win32
compatibility manifest stays separate. An unpackaged installer can instead register
Open With handlers for `.mwm` and `.twm` with the quoted open command
`"<installation path>\OrganicMaps.exe" "%1"`. Leave the default app choice to the
user. The unsigned stage can be tested using **Open with → Choose another app**.

Set `-DOMIM_DESKTOP_UPDATE_URL=<channel update page>` when a verified installation
page is available for that distribution. This is the action offered if a map
requires a newer app. Builds without a configured link offer build instructions.

Verify both extensions from Explorer before and after launching the app, including
a selection with spaces and non-ASCII characters. Files should be imported by
the window that owns the selected distribution's storage directory.

## Required Windows validation

On clean Windows 11 x64 and Windows 10 22H2 test systems, copy the staged folder
away from the checkout, remove Qt from `PATH`, and launch as a normal user with a
read-only application directory. Check map rendering, HTTPS regional download,
bookmark persistence after restart, and log placement. Repeat with a non-ASCII
profile and launch path. Record any missing resources in the staging allowlist.
Validate world/catalog compatibility with a real regional download.
The Windows platform path code uses `A` APIs and fixed-size path buffers. Launch and
profile paths must fit those buffers in UTF-8; test non-ASCII paths within that
limit.
