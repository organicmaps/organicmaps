# Release Management

## Apple App Store

### Upload metadata and screenshots to the App Store

Use [GitHub Actions](../.github/workflows/ios-release.yaml).

### Check metadata

Use [GitHub Actions](../.github/workflows/ios-check-metadata.yaml).

Local check:

```bash
./tools/python/check_store_metadata.py ios
```

### Downloading screenshots from the App Store

Get xcode/keys/appstore.json - App Store API Key.

Get screenshots/ - a repository with screenshots.

Download metadata:

```bash
cd xcode
./fastlane download_metadata
```

Download screenshots:

```bash
cd xcode
./fastlane download_screenshots
```

## Google Play

### Upload metadata and screenshots to Google Play

Use [GitHub Actions](../.github/workflows/android-release-metadata.yaml).

### Uploading a new version to Google Play

Use [GitHub Actions](../.github/workflows/android-release.yaml).

Promote version to "Production" manually in Google Play Console.

### Decoding logs and stack traces from Google Play builds

Google Play and Google beta builds are optimized by R8 to reduce the shipped code and to meet the Play Console [optimization targets](https://support.google.com/googleplay/android-developer/answer/18852573), which apply to apps with more than 10 MB of DEX code. Organic Maps class names and most method names stay readable, but source file names, line numbers, lambda and third-party names can be decoded only with the `mapping.txt` of the exact build. Other flavors (web, F-Droid, Huawei) are not optimized and need no mapping.

Crashes and ANRs in Google Play Console are decoded automatically because the mapping is bundled into the aab. To decode logs attached by users:

1. Take the version from the last `App version:` line before the event in the log file, e.g. `2026.12.02-1-Google`. Its version code is `YYMMDDNN`, e.g. `26120201`. The line is written every time the app starts logging, so a file that survived an app update has several versions.
2. Download the `OrganicMaps-<version code>-google-release-mapping.txt` artifact (a zip with `mapping.txt`) of the [Android Release](../.github/workflows/android-release.yaml) run for the `<version>-android` tag, e.g. `2026.12.02-1-android`. For beta builds, take `OrganicMaps-<version code>-google-beta-mapping.txt` of the [Android Beta](../.github/workflows/android-beta.yaml) run. Artifacts expire 60 days after the run. For older Google Play releases, download the mapping in Play Console: App bundle explorer → the version → Downloads → ReTrace mapping file. Beta mappings have no other source, so ask testers with an older beta to reproduce the issue on a recent one. The `# pg_map_id:` header of the mapping must match the `r8-map-id-<id>` source file name in stack traces.
3. Run `retrace` from the Android SDK command-line tools. The regex decodes both stack traces and the `<class>.<method>:<line>` prefix that the logger adds to messages. R8 inlines methods, so the method in a raw log line can be an outer caller; retrace prints such a line once per inlined frame, the real caller first:

   ```bash
   $ANDROID_HOME/cmdline-tools/latest/bin/retrace --regex '(?:.*?\bat\s+%c\.%m\s*\(%S\)\p{Z}*(?:~\[.*\])?)|(?:.*? %c\.%m:%l: .*)|(?:\s*(?:(?:Caused by|Suppressed):\s+)?%c(?::.*)?)|(?:(?:(?:%c|.*)?[:"]\s+)?%c(?::.*)?)' mapping.txt app.log
   ```

### Uploading a new version to Huawei AppGallery

Use [GitHub Actions](../.github/workflows/android-release.yaml).

### Checking metadata

Use [GitHub Actions](../.github/workflows/android-check-metadata.yaml).

Checking locally:

```bash
./tools/python/check_store_metadata.py android
```

### Downloading metadata and screenshots from Google Play

Get `android/google-play.json` - Google Play API Key.

Get `screenshots/` - a repository with screenshots.

Download metadata:

```bash
./tools/android/download_googleplay_metadata.sh
```
