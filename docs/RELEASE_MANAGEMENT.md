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

Google Play and Google beta builds are optimized by R8 to meet the Play Console [optimization requirements](https://support.google.com/googleplay/android-developer/answer/17492799). Organic Maps class names and most method names stay readable, but source file names, line numbers, lambda and third-party names can be decoded only with the `mapping.txt` of the exact build. Other flavors (web, F-Droid, Huawei) are not optimized and need no mapping.

Crashes and ANRs in Google Play Console are decoded automatically because the mapping is bundled into the aab. To decode logs attached by users:

1. Take the version from the `App version:` line at the top of the log file, e.g. `2026.12.02-1-Google`. Its version code is `YYMMDDNN`, e.g. `26120201`.
2. Download the `OrganicMaps-<version code>-google-release-mapping.txt` artifact (a zip with `mapping.txt`) of the [Android Release](../.github/workflows/android-release.yaml) run for the `<version>-android` tag, e.g. `2026.12.02-1-android`. For beta builds, take `OrganicMaps-<version code>-google-beta-mapping.txt` of the [Android Beta](../.github/workflows/android-beta.yaml) run. Artifacts expire after the repository retention period (90 days at most); for older Google Play releases, download the mapping in Play Console: App bundle explorer → the version → Downloads → ReTrace mapping file. The `# pg_map_id:` header of the mapping must match the `r8-map-id-<id>` source file name in stack traces.
3. Run `retrace` from the Android SDK command-line tools. The regex decodes both stack traces and the `<class>.<method>:<line>` prefix that the logger adds to messages:

   ```bash
   $ANDROID_HOME/cmdline-tools/latest/bin/retrace --regex '(?:.*?\bat\s+%c\.%m\s*\(%S\)\p{Z}*(?:~\[.*\])?)|(?:.*? %c\.%m:%l: .*)|(?:(?:(?:%c|.*)?[:"]\s+)?%c(?::.*)?)' mapping.txt app.log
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
