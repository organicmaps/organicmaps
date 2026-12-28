# Map styling and icons

Here is the basic workflow to update styles:
1. Edit the styles file you want, e.g. [`Roads.mapcss`](../data/styles/default/include/Roads.mapcss)
2. Run the `tools/unix/generate_drules.sh` script
3. Test how your changes look in the app
4. Commit your edits and files changed by the script
5. Send a pull request!

Please prepend `[styles]` to your commit message and add [Developers Certificate of Origin](CONTRIBUTING.md#legal-requirements) to it.
Files changed by the script should be added as a separate `[styles] Regenerated` commit.

Please check [a list of current styling issues](https://github.com/organicmaps/organicmaps/issues?q=is%3Aopen+is%3Aissue+label%3AStyles)
and ["icons wanted" issues](https://github.com/organicmaps/organicmaps/issues?q=is%3Aopen+is%3Aissue+label%3AIcons+label%3A%22Good+first+issue%22).

An overview of currently used icons can be found in the [Wiki](https://github.com/organicmaps/organicmaps/wiki/Icons).

## Requirements

To work with styles first [clone the OM repository](INSTALL.md#getting-sources).

To run the `generate_symbols.sh` script install `optipng` also, e.g. for Ubuntu
```
sudo apt install optipng
```

If you use WSL on Windows 10 you might need to run [X Server](INSTALL.md#windows-10-wsl) before running `generate_symbols.sh`

## Files

Map styles are defined in text files located in `data/styles/default/include/`:
* Forests, rivers, buildings, etc. [`Basemap.mapcss`](../data/styles/default/include/Basemap.mapcss)
* Their text labels [`Basemap_label.mapcss`](../data/styles/default/include/Basemap_label.mapcss)
* Roads, bridges, foot and bicycle paths, etc. [`Roads.mapcss`](../data/styles/default/include/Roads.mapcss)
* Their text labels [`Roads_label.mapcss`](../data/styles/default/include/Roads_label.mapcss)
* Icons for POIs and other features [`Icons.mapcss`](../data/styles/default/include/Icons.mapcss)
* City-specific subway networks [`Subways.mapcss`](../data/styles/default/include/Subways.mapcss)
* Light (default) theme colors: [`light/colors.mapcss`](../data/styles/default/light/colors.mapcss)
* Dark/night theme colors: [`dark/colors.mapcss`](../data/styles/default/dark/colors.mapcss)
* Priorities of overlays (icons, captions..) [`priorities_4_overlays.prio.txt`](../data/styles/default/include/priorities_4_overlays.prio.txt)
* Priorities of lines and areas [`priorities_3_FG.prio.txt`](../data/styles/default/include/priorities_3_FG.prio.txt), [`priorities_2_BG-top.prio.txt`](../data/styles/default/include/priorities_2_BG-top.prio.txt), [`priorities_1_BG-by-size.prio.txt`](../data/styles/default/include/priorities_1_BG-by-size.prio.txt)

There is a separate set of these style files for the navigation mode in `data/styles/vehicle/`.

Icons are stored in [`data/styles/default/light/symbols/`](../data/styles/default/light/symbols/) and their dark/night counterparts are in [`data/styles/default/dark/symbols/`](../data/styles/default/dark/symbols/).

## How to add a new icon

1. Add an svg icon to `data/styles/default/light/symbols/` (and to `dark` too)
preferably look for icons in [collections OM uses already](../data/copyright.html#icons)
2. Add icon rendering/visibility rules into `data/styles/default/include/Icons.mapcss` and to "navigation style" `data/styles/vehicle/include/Icons.mapcss`
3. Run `tools/unix/generate_symbols.sh` to add new icons into skin files
4. Run `tools/unix/generate_drules.sh` to generate drawing rules for the new icons
5. [Test](#testing-your-changes) your changes

## How to add a new map feature / POI type

1. Add it into `data/mapcss-mapping.csv` (or better replace existing `deprecated` line) to make OM import it from OSM
2. If necessary merge similar tags in via `data/replaced_tags.txt`
3. Define a priority for the new feature type in e.g. [`priorities_4_overlays.prio.txt`](../data/styles/default/include/priorities_4_overlays.prio.txt) and/or other priorities files
4. Add a new icon (see [above](#how-to-add-a-new-icon)) and/or other styling (area, line..)
5. If a new POI should be OSM-addable/editable then add it to `data/editor.config`
6. Add new type translation into `data/strings/types_strings.txt`
7. Add search keywords into `data/categories.txt`
8. Run `tools/unix/generate_localizations.sh` to validate and distribute translations into iOS and Android
9. Add new or fix current classifier tests at `/generator/generator_tests/osm_type_tests.cpp` if you can
10. [Test](#testing-your-changes) your changes
11. Relax and wait for the next maps update :)

## Testing your changes

The [desktop app](INSTALL.md#desktop-app) includes **Designer mode**. Open a
MapCSS file, edit its sources and click **Build style** to see changes on the map.

### Start Designer

On Linux and macOS, download the Designer archive from the artifacts of a
successful [CMake workflow run](https://github.com/organicmaps/organicmaps/actions/workflows/build-cmake.yaml)
on `master`. Unpack it and run `./designer.sh` to open Default Light. To open
another style, run e.g. `./designer.sh data/styles/vehicle/dark/style.mapcss`.
Edit the files inside the package's `data/styles/` directory.

The package needs `python3` on `PATH`. Linux also needs compatible Qt 6 and
C++ runtime libraries. The macOS app and helpers share bundled Qt frameworks.
See the package's `README.md` for platform requirements.

To start from a checkout, run these commands from the repository root.
Use Python 3 (`python` on Windows, `python3` elsewhere). The MapCSS compiler
needs no extra Python packages. Windows requires a development checkout
because Direct and Store builds omit the style sources and helper tools.

```
cmake --preset debug
cmake --build --preset debug --target desktop generator_tool style_tests
# macOS
./build/debug/OrganicMaps.app/Contents/MacOS/OrganicMaps --designer data/styles/default/light/style.mapcss
# Linux
./build/debug/OrganicMaps --designer data/styles/default/light/style.mapcss
# Windows (PowerShell)
.\build\debug\OrganicMaps.exe --designer data/styles/default/light/style.mapcss
```

The six supported paths are `data/styles/{default,outdoors,vehicle}/{light,dark}/style.mapcss`.
The selected style stays active during navigation, system theme changes and
debug searches. The Outdoors switch and night-mode preference are unavailable.

To create a package locally, run `tools/unix/package_designer.sh <build-dir> [<output-parent-dir>]`.
It replaces the `OrganicMaps-Designer/` subdirectory of the chosen parent
(the build directory by default). Save any edits in that package first.

### Preview and export

- **Build style** compiles the selected family's light and dark variants.
  Both share the same rules and can differ only in colors. Put structural edits
  in the family's shared includes. All families use the SVGs in
  `data/styles/default/{light,dark}/symbols/`, so add new icons to both themes.
  Designer rebuilds both sets of atlases and reloads the style after search
  and tile readers finish. Startup also builds the style
- **Show debug rectangles** toggles the renderer's overlay outlines
- **Style statistics** and **Run tests** use the last successful build
- **Export style for phone** exports the last successful family and both sets
  of atlases into a `styles/` folder. Choose a separate output directory.
  Designer asks before replacing an existing package

Copy the whole exported folder to the device.

- Android — `<storage>/Android/data/app.organicmaps/files/styles/`
- iOS — Files → On My iPhone → Organic Maps → `styles/`

The override contains `drules_<family>.bin` and `symbols/<dpi>/<theme>/`.
MapCSS colors and dashes are part of the drawing rules. The device uses its
bundled `colors.txt` and `patterns.txt` to allocate textures. Changes to
those reservation files or the type definitions require an app rebuild.

### Rebuild map indexes

Use **Recalculate geometry index** after making features visible at lower zooms.
Narrowing a zoom range takes effect with **Build style** alone. Recalculation
compiles saved sources for all three light variants and merges their zoom
ranges into `drules_merged.bin`. It closes the app to release the maps,
runs `generator_tool --generate_index=true` and reopens Designer on success.
The automatic rebuild preference runs this sequence after each build.

Designer processes maps directly inside writable version directories up to
the current catalog version, including linked directories. It skips coast
maps. A dated writable copy of World keeps the bundled map intact. A newer
bundled World supersedes older editable copies. Each map is replaced only
after its index succeeds. Allow enough space for a temporary copy of the
largest map and its index. If a later map fails, earlier replacements remain.

Reindexing requires geometry at the requested zoom. For experiments,
`generator_tool --designer` widens geometry generation ranges by up to
three zoom levels when generating a map from OpenStreetMap. [Regenerate the
map](MAPS.md) for missing geometry or new or reclassified features.

### Prepare a contribution

In a checkout, Designer publishes compiled rules and atlases under `data/`.
Compiler intermediates stay in temporary directories. Type definitions remain
fixed while maps are open. To change types, close Designer, edit
`mapcss-mapping.csv`, run `tools/unix/generate_drules.sh` and regenerate
affected maps before reopening Designer.

Before committing, run `tools/unix/generate_drules.sh` and
`tools/unix/generate_symbols.sh`. These regenerate the tracked text dumps,
visibility and priority files, remove unused colors and patterns, and optimize
the PNGs. To discard experimental visibility changes, restore the sources
and recalculate again or replace the reindexed maps. Git does not restore
ignored maps under `data/<version>/`.

## Technical details

Map style files syntax is based on [MapCSS/0.2](https://wiki.openstreetmap.org/wiki/MapCSS/0.2),
though the specification is not supported in full and there are OM-specific extensions to it.

The `tools/unix/generate_drules.sh` script uses a customized version of [Kothic](https://github.com/organicmaps/kothic)
stylesheet processor to compile MapCSS files into binary drawing rules files `data/drules_*.bin`.
The processor also produces text versions of these files (`data/drules_*.txt`) to ease debugging.

The `tools/unix/generate_symbols.sh` script assembles all icons into atlases for each density and theme
(`data/symbols/<dpi>/{light,dark}/symbols.png` and `symbols.xml`).
