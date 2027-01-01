# Building

- [System requirements](#system-requirements)
- [Getting sources](#getting-sources)
- [Desktop](#desktop-app)
- [Android](#android-app)
- [iOS](#ios-app)
- [Troubleshooting](#troubleshooting)
- [Map data and styles](#map-data-and-styles)

## System requirements

To build and run Organic Maps you'll need a machine with at least 4GB of RAM. Download and disk requirements depend
on the target platform, build type, and selected clone options.

For _Windows_ you need to have [Git for Windows](https://git-scm.com/download/win) installed and Git bash available in the PATH.

## Getting sources

First get the source code. The repository and its submodules are large, so use the
[clone options](#special-cases-options) that suit your bandwidth and disk space.

For _Windows_, it's necessary to enable symlink support:
1. Activate _Windows Development Mode_ to enable symlinks globally:
  - Windows 10: _Settings_ -> _Update and Security_ -> _For Developers_ -> _Activate Developer Mode_
  - Windows 11: _Settings_ -> _Privacy and Security_ -> _For Developers_ -> _Activate Developer Mode_
2. Enable [symlinks](https://git-scm.com/docs/git-config#Documentation/git-config.txt-coresymlinks) support in git. The easiest way is to reinstall the latest [Git for Windows](https://git-scm.com/download/win) with the "Enable Symlinks" checkbox checked. If you don't want to reinstall Git, then you can add `-c core.symlinks=true` parameter to the clone command below to enable symlinks for the repository.

```bash
git config --global core.symlinks true
```

Clone the repository including all submodules (see [Special cases options](#special-cases-options) below):

(if you plan to contribute and propose pull requests then use a web interface at https://github.com/organicmaps/organicmaps to fork the repository first and use your fork's URL in the command below)

```bash
git clone --recurse-submodules --shallow-submodules https://github.com/organicmaps/organicmaps.git
```

Go into the cloned repository:
```bash
cd organicmaps
```

### Special cases options

If you're only doing a one-off build or your internet bandwidth or disk space is limited, add following options to the `git clone` command:

- a `--filter=blob:limit=128k` option to make a _partial clone_. Blob files over 128KB are downloaded on demand;
  this is suitable for general development.

- a `--depth=1` option to make a _shallow copy_ (and possibly `--no-single-branch` to retain all branches rather
  than only `master`). This omits history and is suitable for one-off builds.

If you mistakenly did a `git clone` without checking out submodules, you can run `git submodule update --init --recursive`. If you don't want to clone complete submodules, you can add `--depth=1` to the update command.

## Desktop app

### Preparing

You need a Linux or a macOS machine to build a desktop version of Organic Maps. [Windows](#windows) users can use the [WSL](https://learn.microsoft.com/en-us/windows/wsl/) (Windows Subsystem for Linux) and follow ["Linux or Mac"](#linux-or-mac) steps described below.

### Linux or macOS

Ensure that you have at least 20GB of free space.

Install CMake (**3.22.1** minimum), Python **3.11+**, Qt 6, and the other dependencies.

Installing *ccache* can speed up active development.

Location on Linux uses GIO callbacks, so the Qt app needs Qt's GLib event dispatcher. It is the default
when Qt is built with GLib; don't set `QT_NO_GLIB=1`.

#### Ubuntu

##### Fully supported versions

_Ubuntu 24.04 or newer:_

```bash
sudo apt update && sudo apt install -y \
    build-essential \
    cmake \
    ninja-build \
    python3 \
    qt6-base-dev \
    qt6-l10n-tools \
    qt6-tools-dev \
    qt6-translations-l10n \
    libc++-dev \
    libfreetype-dev \
    libgeoclue-2-dev \
    libglvnd-dev \
    libgl1-mesa-dev \
    libharfbuzz-dev \
    libicu-dev \
    libqt6svg6-dev \
    libsqlite3-dev \
    zlib1g-dev
```

##### Workarounds for older Ubuntu versions

| Software  | Minimum version | Impacted Ubuntu release | Workaround                                                  |
| --------- | --------------- | ----------------------- | ----------------------------------------------------------- |
| CMake     | `3.22.1`        | `20.04` and older       | Install newer `cmake` from [PPA](https://apt.kitware.com/) or from `snap`<br> with `sudo snap install --classic cmake` |
| Python    | `3.11`          | `22.04` and older       | Install Python 3.11+ and activate a virtual environment created with it |
| FreeType  | `2.13.1`        | `22.04` and older       | Install newer `libfreetype6` and `libfreetype-dev` from [PPA](https://launchpad.net/~reviczky/+archive/ubuntu/freetype) |
| GeoClue   | `2.5.7`         | `20.04` and older       | Install newer `geoclue-2.0` from [PPA](https://launchpad.net/~savoury1/+archive/ubuntu/backports) |
| Qt 6      | `6.4.0`         | `22.04` and older       | Build and install Qt 6.4 manually |

#### Linux Mint

Check which Ubuntu version is the `PACKAGE BASE` for your Linux Mint release [here](https://www.linuxmint.com/download_all.php),
and apply the [Ubuntu workarounds accordingly](#workarounds-for-older-ubuntu-versions).

#### Fedora

```bash
sudo dnf install -y \
    cmake \
    gcc \
    gcc-c++ \
    ninja-build \
    freetype-devel \
    geoclue2-devel \
    libicu-devel \
    libstdc++-devel \
    mesa-libGL-devel \
    libglvnd-devel \
    qt6-qtbase-devel \
    qt6-qtsvg-devel \
    qt6-qttools-devel \
    qt6-qttranslations \
    sqlite-devel
```

#### Alpine

```bash
sudo apk add \
    cmake \
    freetype-dev \
    g++ \
    geoclue-dev \
    icu-dev \
    mesa-gl \
    ninja-build \
    qt6-qtbase-dev \
    qt6-qtsvg-dev \
    qt6-qttools-dev \
    qt6-qttranslations \
    samurai \
    sqlite-dev
```

#### macOS

```bash
brew install cmake ninja qt@6
```

#### Optional developer sandbox

The developer graphics sandbox is enabled by default. Qt-only and command-line
builds can omit it and its GLFW/ImGui dependencies with `-DBUILD_DEV_SANDBOX=OFF`.
Selecting `--target desktop` alone does not skip CMake's dependency discovery.

On Linux the sandbox currently uses X11. Install these additional development
packages only when building it:

| Distribution | Packages |
| --- | --- |
| Ubuntu | `libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev` |
| Fedora | `libXrandr-devel libXinerama-devel libXcursor-devel libXi-devel` |
| Alpine | `libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev` |

To enable the sandbox again in an existing build directory, configure with
`-DBUILD_DEV_SANDBOX=ON` and build the `dev_sandbox` target.

#### Note: Homebrew (Linuxbrew) Qt6 on Linux with NVIDIA

Installing Qt6 via Homebrew (Linuxbrew) on a Linux machine that uses the
NVIDIA proprietary graphics driver is **not recommended**. Linuxbrew's Qt6 is
built with a `DT_RPATH` entry that forces its bundled Mesa `libGL.so.1` to be
loaded at runtime, bypassing the system libglvnd dispatcher. The app silently
falls back to software rendering (`llvmpipe`) and then crashes in
`qtoglcontextfactory.cpp` when creating an offscreen GL surface.

Prefer the distribution's Qt6 packages listed in the sections above. If
Linuxbrew's Qt6 must be used, preload the system libGL at runtime:

```bash
LD_PRELOAD=/usr/lib/x86_64-linux-gnu/libGL.so.1 ./OrganicMaps   # Debian/Ubuntu
LD_PRELOAD=/usr/lib64/libGL.so.1 ./OrganicMaps                  # Fedora/RHEL
```

### Windows

Native Windows builds are compiled and unit-tested by CI with MSVC (see the `windows-2025-vs2026` in `.github/workflows/build-cmake.yaml` and `ci-windows` presets in `CMakePresets.json`). Contributions are welcome.

You'll need to have Python 3.11+ (`python3`), cmake, ninja, and Qt 6 in the PATH, and Visual Studio 2022 or newer (or its Build Tools) installed. Use [Visual Studio Developer Command Prompt](https://learn.microsoft.com/en-us/visualstudio/ide/reference/command-prompt-powershell?view=vs-2022) or generate Visual Studio project files with CMake to build the project.

Alternatively, WSL (Windows Subsystem for Linux) can be used to run GUI applications.

#### Windows 11 (WSL)

To run Linux GUI apps, you'll need to [install a driver](https://learn.microsoft.com/en-us/windows/wsl/tutorials/gui-apps) matching your system. This enables a virtual GPU allowing hardware-accelerated OpenGL rendering.
- [Intel GPU Driver](https://www.intel.com/content/www/us/en/download/19344/intel-graphics-windows-dch-drivers.html)
- [AMD GPU Driver](https://www.amd.com/en/support)
- [NVIDIA GPU DRIVER](https://www.nvidia.com/Download/index.aspx?lang=en-us)

Once a GPU driver is installed and you have [built the app](#building-1) you should be able to [run](#running) it without any additional steps.

#### Windows 10 (WSL)

For Windows 10 you should do these steps (taken from [here](https://techcommunity.microsoft.com/t5/windows-dev-appconsult/running-wsl-gui-apps-on-windows-10/ba-p/1493242), check this blog post if you have any problems):
1. Download and install [VcXsrv Windows X Server](https://sourceforge.net/projects/vcxsrv/).
2. Run _XLaunch_ app to launch X Server. During settings make sure "Disable access control" checkbox is selected.
3. (optionally) Click "Save configuration" and save configuration to some file (for example to _config.xlaunch_). With this you will be able to quickly run the desktop app in the future.
4. When asked about firewall, allow access for both public and private networks.
5. Add this line:
    ```bash
    export DISPLAY=$(ip route|awk '/^default/{print $3}'):0.0
    ```
    to _/etc/bash.bashrc_ file.
6. Restart WSL.

Now when you want to run the desktop app you just need to first launch the X Server on Windows (for example, by running previously saved _config.xlaunch_ file) and then you should be able to [build](#building-1) and [run](#running) the app from WSL.

Running X Server is also required to run `generate_symbols.sh` script when you change icons for [styles](STYLES.md)


### Building

The recommended way to configure and build is with [CMake presets](https://cmake.org/cmake/help/latest/manual/cmake-presets.7.html),
run from the repository root. List configure/build/test presets with
`cmake --list-presets=all`; list only test presets with `ctest --list-presets`.

To configure and build the desktop app in Debug (binaries go into `build/debug`):

```bash
cmake --preset debug -DBUILD_DEV_SANDBOX=OFF
cmake --build --preset debug --target desktop
```

Use `--preset release` for an optimized build (binaries in `build/release`). Other
presets include `relwithdebinfo`, `debug-no-unity` (disables Unity batching for
lower peak memory), `coverage`, and `xcode` (macOS only; generates an Xcode
project, needed for `dev_sandbox` and Metal shader development).

On macOS `dev_sandbox` also needs Xcode's separately downloaded Metal toolchain.
Install it with `xcodebuild -downloadComponent MetalToolchain`, otherwise CMake
skips the target with a warning and the rest of the build proceeds as usual.

Besides _desktop_ there are other targets like _generator_tool_; pass them to
`--target`, or omit `--target` to build everything.

Alternatively, the `tools/unix/build_omim.sh` wrapper builds into
`../omim-build-<buildtype>` (run with `-h` for options, `-d`/`-r` for Debug/Release):

```bash
tools/unix/build_omim.sh -r desktop
```

#### Build issues

- If you get "not enough memory" errors during builds, you may disable
  [CMake Unity Builds](https://cmake.org/cmake/help/latest/prop_tgt/UNITY_BUILD.html) by passing
  `-DCMAKE_UNITY_BUILD=OFF` option to `cmake` invocation. Or you can reduce Unity build batch size from
  the default `50` to a lower value (`2`-`16`) by passing `-DCMAKE_UNITY_BUILD_BATCH_SIZE=8`.
  Note that these changes may significantly increase the build time.

### Running

A preset build puts binaries in `build/<preset>` (e.g. `build/release`); the
`build_omim.sh` wrapper uses `../omim-build-<buildtype>` instead.

A desktop app binary is `OrganicMaps`. To run e.g. a release version built with the
`release` preset:

_Linux:_

```bash
build/release/OrganicMaps
```

_macOS:_

```bash
build/release/OrganicMaps.app/Contents/MacOS/OrganicMaps
```

On Linux, close older `OMaps` instances before the first `OrganicMaps` launch.
It moves legacy directories under the XDG config and data roots to
`OrganicMaps`. Populated destinations, symlinked legacy directories, and
failed moves leave the old data intact for manual recovery.

### Testing

Configure and compile all unit tests in Debug mode:

```bash
cmake --preset debug -DBUILD_DEV_SANDBOX=OFF
cmake --build --preset debug
```

Run the unit tests (the `debug` test preset filters to the `omim-test` label and
excludes the suites that are [known to be broken](https://github.com/organicmaps/organicmaps/issues?q=is%3Aissue+is%3Aopen+label%3ATests) on CI):

```bash
ctest --preset debug
```

Live OSM tests are off by default because they create and edit data on the OpenStreetMap development server.
Use a separate build directory to keep them out of your regular test runs.

```bash
cmake --preset debug -B build/osm-live -DBUILD_OSM_LIVE_TESTS=ON -DBUILD_DEV_SANDBOX=OFF
cmake --build build/osm-live --target osm_auth_tests
ctest --test-dir build/osm-live -L '^osm-live$' --no-tests=error --output-on-failure
```

Rendering tests need offscreen GL, so they are run via a separate preset:

```bash
ctest --preset drape-debug
```

OpenGL tests are enabled by default and fail if a working context is unavailable.
Configure with `-DBUILD_OPENGL_TESTS=OFF` to exclude them while keeping CPU tests and offline shader compilation tests.
Windows CI disables GL tests until a suitable rendering backend is configured; see [#14007](https://github.com/organicmaps/organicmaps/issues/14007).
On macOS, use the native Cocoa platform (`QT_QPA_PLATFORM=cocoa`). On headless Linux, install `xvfb`,
`xauth`, and Mesa's software drivers, then run:

```bash
QT_QPA_PLATFORM=xcb LIBGL_ALWAYS_SOFTWARE=true \
  xvfb-run -a -s '-screen 0 1280x1024x24 -noreset' ctest --preset drape-debug
```

On Linux, `location_service_tests` start a private D-Bus bus and need the `dbus-daemon` executable
(the `dbus-daemon` package on Ubuntu, Debian and Fedora, `dbus` on Arch and Alpine). A running system bus
or `dbus-broker` alone is not enough.

To run a limited set of tests, use `-R <regex>` flag. To exclude some tests, use `-E <regex>` flag:

```bash
cd build/debug
ctest -R "base_tests|coding_tests" --output-on-failure
ctest -L "omim-test" -E "base_tests|coding_tests" --output-on-failure
```

Some tests [are known to be broken](https://github.com/organicmaps/organicmaps/issues?q=is%3Aissue+is%3Aopen+label%3ATests) and disabled on CI.

To skip building tests, configure with `-DBUILD_TESTING=OFF`.

### Test Coverage

To generate a test coverage report you'll need [gcovr](https://gcovr.com) and gcov tools installed.

| Platform | `gcovr` | `gcov` tools |
|----------|---------|--------------|
| **Linux** | `pip3 install gcovr` | **GCC:** `sudo apt install gcc`<br>**Clang:** `sudo apt install llvm` |
| **macOS** | `brew install gcovr` | **Apple Clang:** already included with Xcode Command Line Tools.<br>**LLVM Clang:** `brew install llvm` |

Steps to generate coverage report:

1. Configure with the `coverage` preset (enables `COVERAGE_REPORT`):
   ```bash
   cmake --preset coverage
   ```
2. Compile unit tests: `cmake --build --preset coverage`.
3. Run unit tests: `ctest --preset coverage`.
4. Run coverage report generation:
   ```bash
   cmake --build --preset coverage --target omim_coverage
   ```
5. Report can be found in the `build/coverage/coverage_report` folder.

### Debug commands

Organic Maps has some "hidden" debug commands that you can trigger by entering them into the search box.

For example you can switch theme which is very useful for checking [styles](STYLES.md) changes.
To switch themes you can enter this commands:
- `?light` - Day theme
- `?dark` - Night theme
- `?vlight` - Day theme for vehicle navigation
- `?vdark` - Night theme for vehicle navigation
- `?olight` - Outdoors day theme
- `?odark` - Outdoors night theme

There are also other commands for turning on/off isolines, anti-aliasing, etc. Check [DEBUG_COMMANDS.md](DEBUG_COMMANDS.md) to learn about them.

### More options

To make the desktop app display maps in a different language add a `-lang` option, e.g. for the Russian language:

```bash
build/release/OrganicMaps -lang ru
```

By default `OrganicMaps` expects a repository's `data` folder to be present in the current working directory, add a `-data_path` option to override it.

Check `OrganicMaps -help` for a list of all run-time options.

When running the desktop app with lots of maps, increase the open files limit. In macOS the default value is only 256.
Use `ulimit -n 2000`, put it into `~/.bash_profile` to apply it to all new sessions.
In macOS to increase this limit globally, add `limit maxfiles 2048 2048` to `/etc/launchd.conf`
and run

```bash
echo 'ulimit -n 2048' | sudo tee -a /etc/profile
```

If you have Qt installed in an unusual directory, use `QT_PATH` variable (`SET (QT_PATH "your-path-to-qt")`). You can skip building tests
with `-DBUILD_TESTING=OFF`. You would need 1.5 GB of memory
to compile the `stats` module.

The `build_omim.sh` script basically runs these commands:
```bash
    cmake <path_to_omim> -DCMAKE_BUILD_TYPE={Debug|Release}
    <make or ninja> [<target>] -j <number_of_processes>
```

## Android app

### Preparing

Linux, macOS, or Windows should work to build Organic Maps for Android.

Ensure that you have at least 30GB of free space and Python 3.11+ installed.

Install [Android Studio](https://developer.android.com/studio).

Run Android Studio and open the project in `android/` directory!
This is important, otherwise the following menus won't be visible.

Configure Android Studio:

- Open "SDK Manager" (under "More Actions" in a welcome screen or a three-dot menu in a list of recent projects screen or "Tools" top menu item in an open project).
- Switch to "SDK Tools" tab.
- Check "Show Package Details" checkbox.
- Select "CMake" version **3.22.1** or higher.
- Click "Apply" and wait for downloads and installation to finish.
- In the left pane menu select "Appearance & Behavior > System Settings > Memory Settings".
- Set "IDE max heap size" to 2048MB or more (otherwise the Studio might get stuck on "Updating indexes" when opening the project).

Configure the repository with Android SDK paths. You can do it either by [setting](https://developer.android.com/tools#environment-variables) a global environment variable pointing at your Android SDK:

```
ANDROID_HOME=<here is the absolute path to the root folder of your Android SDK installation>
```

or by running the following script, that creates `android/local.properties` file with the line `sdk.dir=<path to your Android SDK>` in it:

_Linux:_

```bash
./tools/android/set_up_android.py --sdk $HOME/Android/Sdk
```

_macOS:_

```bash
./tools/android/set_up_android.py --sdk $HOME/Library/Android/Sdk
```

_Windows 10:_ no action needed, should work out of the box.


### Set up the emulator

Set up a virtual device to use [emulator](https://developer.android.com/studio/run/emulator) ("Tools > Device Manager") or [use a hardware device for debugging](https://developer.android.com/studio/run/device).
For the emulator its recommended to choose the latest supported API Level system image. Use ABI _x86_64_ for Intel-based processors and _arm64-v8a_ for ARM-based processors (e.g. M1/M2 Macs).


### Building

There is a matrix of different build variants:

- _Type_:
  - `Debug` is a debug version with all checks enabled.
  - `Beta` is a manual pre-release build for testing.
  - `Release` is a fully optimized version for app stores.

- _Flavor_:
  - `Web` is a light APK without any bundled maps.
  - `Google` is a full Google Play store version including a low-zoom overview world map.
  - `Fdroid` is a version for publishing on the [F-Droid](https://f-droid.org/) open source apps store (no bundled maps and no Google services).
  - ...and other flavors like `Huawei`.

You can choose a build variant in Android Studio's "Build > Select Build Variant..." menu. There you can also choose a target architecture (Active ABI) like _x86_64_ (for e.g. emulator) or _arm64-v8a_ (many modern devices).
In order to build the "googleBeta" variant, you need a special key which only the core developers have. For community members who want to contribute, the best selection is "googleDebug", "fdroidDebug" or "fdroidBeta" depending on the use case.
The Active ABI can be set to "arm64-v8a".

To build and run the app in the emulator or on a hardware device use a "Run > Run (android)" menu item or press the Play / Debug button on the top right of the IDE.

To build a redistributable APK use a "Build > Build Bundle(s) / APK(s) > Build APK(s)" menu item. Generated APKs are stored in `build/outputs/apk/`.

See also https://developer.android.com/studio/run.


### Debugging

To enable logging in case of crashes, after installing a debug version, run:

```bash
adb shell pm grant app.organicmaps.debug android.permission.READ_LOGS
```


### Android Auto Development

Android Auto can be developed and tested without having a physical device by using [Desktop Head Unit (DHU)](https://developer.android.com/training/cars/testing/dhu). Go to Android Studio > Tools -> SDK Manager -> SDK Tools and enable "Android Auto Desktop Head Unit".

[Android Auto App](https://play.google.com/store/apps/details?id=com.google.android.projection.gearhead) is required for Auto functionality. The app should be installed from Google Play before connecting a phone to the Desktop Head Unit or a real car. Android Auto doesn't work on phones without Google Play Services.

To run Android Auto, connect the phone using USB cable and run the Desktop Head Unit with `--usb` flag:

```
~/Library/Android/sdk/extras/google/auto/desktop-head-unit --usb
```

```
[REDACTED]
[I]: Found device 'SAMSUNG SAMSUNG_Android XXXXXXXXX' in accessory mode (vid=18d1, pid=2d01).
[I]: Found accessory: ifnum: 0, rd_ep: 129, wr_ep: 1
[I]: Attaching to USB device...
[I]: Attached!
```

Organic Maps icon will appear in the application list in DHU.

### More options

#### Building from the command line

First configure `PATH` to prefer `cmake` from the Android SDK instead of the default system install:

_Linux:_

```bash
export PATH=$HOME/Android/Sdk/cmake/3.22.1/bin:$PATH
```

_macOS:_

```bash
export PATH=$HOME/Library/Android/Sdk/cmake/3.22.1/bin:$PATH
```

Check if you have a system-wide Java Runtime Environment (JRE) installed:

```bash
java -version
```

If your system doesn't have a JRE installed or Java version is less than 21 (OpenJDK)
or you want command line builds to use a JRE version bundled with the Studio
then set the `JAVA_HOME` environment variable:

_Linux:_

```bash
export JAVA_HOME=<path-to-android-studio-installation>/android-studio/jre
```

_macOS:_

```bash
export JAVA_HOME=<path-to-android-studio-installation>/Contents/jre/Contents/Home
```

Run the builds from the android subdirectory of the repository:

```bash
cd android
```

To build, install and run e.g. a _Web Debug_ version on your device/emulator:

```bash
./gradlew runWebDebug
```

Or to compile a redistributable _Fdroid Beta_ APK for testing:

```bash
./gradlew assembleFdroidBeta
```

Or to build _Beta_ APKs for all _Flavors_:

```bash
./gradlew assembleBeta
```

Run `./gradlew tasks` to see all possible build variants.

Intermediate files for each build (_Type_ + _Flavor_ + target arch) take ~3-4.5Gb of space.
To remove all intermediate build files run `./gradlew clean`.

By default the build will run for all 3 target architectures: _arm64-v8a_, _armeabi-v7a_ and _x86_64_. To speed up your build include only the arch you need by adding e.g. a `-Parm64` option to the gradle build command (other options are `-Parm32` for _armeabi-v7a_, `-Px64` for _x86_64_ and `-Px86` for _x86_).

To create separate APKs for all target arches add a `-PsplitAPK` option (by default all arches are combined in one "fat" APK).

Adding a `-Ppch` (use precompiled headers) option makes builds ~15% faster.

If building makes your computer slow and laggy, then try lowering the priority of the build process by adding a `--priority=low` option and/or add a `-Pnjobs=<N>` option to limit the number of parallel processes.

See also https://developer.android.com/studio/build/building-cmdline.

To add any of those options to in-studio builds list them in "Command-line Options" in "File > Settings... > Build, Execution, Deployment > Compiler"

#### Reduce resource usage

If you are low on RAM, disk space or traffic there are ways to reduce system requirements:
- exclude the `cpp` folder from indexing - if you do not make any work on the C++ code, this will greatly improve the start-up performance and the ram usage of Android Studio; Click on the `Project` tab on the left, find the `cpp` folder (should be next to the `java` folder), right click on it and select `Mark Directory as` -> `Excluded` (red folder icon), then restart Android Studio;
- in Android Studio enable "File > Power Save Mode";
- disable the "Android NDK Support" plugin in "Settings -> Plugins" completely and use another IDE (Visual Studio Code, Qt Creator, etc.) for editing C++ code instead;
- don't install Android Studio, run builds and emulator from command line (download [command line tools](https://developer.android.com/studio#command-line-tools-only) first and then use the [`sdkmanager`](https://developer.android.com/tools/sdkmanager) tool to install all required packages: `platform-tools`, `build-tools`, a [right version](#preparing-1) of `cmake`, maybe `emulator`...; then [set env vars](https://developer.android.com/tools#environment-variables));
- build only for target arches you actually need, e.g. `arm64`;
- for debugging use an older emulated device with low RAM and screen resolution, e.g. "Nexus S";
- make sure the emulator uses [hardware acceleration](https://developer.android.com/studio/run/emulator-acceleration);
- don't use emulator, debug on a hardware device instead.

#### Alternatives for working with C++ code

Android Studio has issues in parsing the C++ part of the project, please let us know if you know how to resolve it. As a workaround, for working C++ suggestions, you may use:

- [Qt Creator](https://www.qt.io/product/development-tools)
- [Xcode](https://developer.apple.com/xcode/)
- [CLion](https://www.jetbrains.com/clion/)

For Xcode, run `cmake --preset xcode` to generate the project (`build/xcode/omim.xcodeproj`); CLion and Qt Creator read `CMakePresets.json` directly (pick the `debug` preset).

#### Enable Vulkan Validation

Set `app.organicmaps.enableVulkanDiagnostics=ON` in `gradle.properties`. Validation layers are
downloaded automatically and packed into the app.

Gradle supplies the validation libraries. Remove any `libVkLayer_khronos_validation.so` files from
`android/app/src/main/jniLibs/` so source-set copies do not override the selected dependency.
Keep all other JNI libraries in place.

```bash
find android/app/src/main/jniLibs -name libVkLayer_khronos_validation.so -delete 2>/dev/null
```

If you build the app from command line, the parameter can be passed via command line.

E.g.
```
./gradlew -Parm64 -Papp.organicmaps.enableVulkanDiagnostics=ON runGoogleDebug
```

#### Enable tracing
1. Set `app.organicmaps.enableTrace=ON` in `gradle.properties`.
2. Follow the guide https://perfetto.dev/docs/quickstart/android-tracing to set-up Perfetto
Example of command line for running system tracing:
```
./record_android_trace -a app.organicmaps.debug -o trace_file.perfetto-trace -t 30s -b 64mb sched freq idle am wm gfx view binder_driver hal dalvik camera input res memory
```

## iOS app

### Preparing

Building Organic Maps for iOS requires a Mac.

Ensure that you have at least 20GB of free space.

After [getting all sources](#getting-sources), please make sure that Command Line Tools are installed:

```bash
xcode-select --install
```

Then, install [Xcode](https://apps.apple.com/app/xcode/id497799835?mt=12) from the App Store.

Enroll in the [Apple Developer Program](https://developer.apple.com/programs/) (you can run Organic Maps in Simulator without this step).

### Configuring Xcode

Set up your developer account and add certificates:

- Open Xcode.
- Click "Xcode" → "Preferences".
- Open "Account" tab.
- Enter account credentials from the previous step.
- Click "Manage Certificates".
- Click "+" and choose "Apple Development".
- You may also need to register your Mac in your Apple Developer account.

Reconfigure the project to use your developer signing keys:

- Open `xcode/omim.xcworkspace` in Xcode.
- Click on "Maps" project.
- Open "Signing & Capabilities" tab.
- Choose a unique bundle identifier (not app.organicmaps.debug) and your team.
- Select "Automatically manage signing".

If you want to run Organic Maps on a real device, you have to remove the CarPlay entitlement. Open `iphone/Maps/OMaps-Debug.entitlements`
and remove the `com.apple.developer.carplay-maps` entry. Now you can sign your app again in the "Signing & Capabilities" tab. Testing CarPlay
on a real device requires [requesting entitlements from Apple](https://developer.apple.com/documentation/carplay/requesting_carplay_entitlements).

### Building and running

Open `xcode/omim.xcworkspace` in Xcode.

Select "OMaps" product scheme.

- Choose "Your Mac (Designed for iPad)" to run on Mac without using Simulator.
- Choose either "iPhone _" or "iPad _" to run in the Simulator.

Compile and run the project ("Product" → "Run").

## Troubleshooting

### General

- If the build fails with missing files from submodules (for example `3party/...` or `data/...`),
  make sure all submodules are initialized and updated:
  ```bash
  git submodule update --init --recursive
  ```
  For a shallow checkout use `git submodule update --init --recursive --depth=1`.

- If CMake complains about an unsupported or too old version, install CMake **3.22.1** or newer
  (see the per-platform instructions above; on Ubuntu use the Kitware PPA or snap).

- If Qt 6 is not found, install the Qt 6 development packages for your platform or point CMake at
  your Qt installation with `-DQT_PATH=/path/to/qt` (or set the `QT_PATH` variable).

### Desktop

- "not enough memory" during build: disable or reduce CMake Unity Builds:
  `-DCMAKE_UNITY_BUILD=OFF` or `-DCMAKE_UNITY_BUILD_BATCH_SIZE=8`.

- On Linux with an NVIDIA proprietary driver, do not use Linuxbrew's Qt 6 (it forces Mesa's
  `libGL.so.1` and falls back to software rendering). Use the distribution's Qt 6 packages, or
  preload the system libGL: `LD_PRELOAD=/usr/lib/x86_64-linux-gnu/libGL.so.1 ./OrganicMaps`.

- Make sure the Qt GLib event dispatcher is enabled on Linux (do not set `QT_NO_GLIB=1`).

- Rendering tests need offscreen GL; run them with `QT_QPA_PLATFORM=offscreen` or via the
  `drape-debug` preset.

### Android

- "SDK location not found": set `ANDROID_HOME` or create `android/local.properties` with
  `sdk.dir=...` using `tools/android/set_up_android.py`.

- Command-line builds require Java 21+ (or the JRE bundled with Android Studio); set `JAVA_HOME`
  accordingly.

- Build only the architectures you need (e.g. `-Parm64`) to reduce memory and disk usage.

- Remove stale Vulkan validation layers:
  `find android/app/src/main/jniLibs -name libVkLayer_khronos_validation.so -delete`.

### iOS

- Signing errors: configure your developer account and team in Xcode ("Signing & Capabilities"),
  and use a unique bundle identifier.

- To run on a real device, remove the CarPlay entitlement from
  `iphone/Maps/OMaps-Debug.entitlements`.

## Map data and styles
See readme for the [map generator](https://github.com/organicmaps/organicmaps/blob/master/docs/MAPS.md) and [styles](https://github.com/organicmaps/organicmaps/blob/master/docs/STYLES.md) if you need to customize the map files and styles.
