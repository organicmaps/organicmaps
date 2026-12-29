# DirtRoam release preparation

For local builds, use the [iPhone and CarPlay instructions](INSTALL.md#ios-app).
The workflows below describe the inherited store tooling.
The iOS Release configuration still uses upstream identifiers and services.
Check the `app_identifier` in [`xcode/fastlane/Deliverfile`](../xcode/fastlane/Deliverfile) before running Fastlane.
The Android artifact names in these examples match the existing workflows.

Before using any store workflow for DirtRoam, check the app and extension IDs,
signing team, entitlements, store listing, screenshots, service endpoints and workflow destinations.
Use credentials and repositories controlled by the DirtRoam maintainer.
Keep API keys out of source control. Local metadata checks can run without uploading a build.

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

The Fastlane wrapper reads the App Store API key from `xcode/keys/appstore.json`.

It expects the screenshots checkout at `screenshots/` in the repository root.

Download metadata:

```bash
./xcode/fastlane.sh download_metadata
```

Download screenshots:

```bash
./xcode/fastlane.sh download_screenshots
```

## Google Play

### Upload metadata and screenshots to Google Play

Use [GitHub Actions](../.github/workflows/android-release-metadata.yaml).

### Uploading a new version to Google Play

Use [GitHub Actions](../.github/workflows/android-release.yaml).

With `google` checked, Android Release submits the phone build for a staged production rollout (10% by default). Complete the rollout in Play Console.

**First Wear OS release**

1. Use an Android Release run with `google` checked and `wear` unchecked. This publishes the phone bundle and saves the watch bundle. Extract `wear-google-release.aab` from the `OrganicMaps-<phone version code>-wear-google-release.aab` artifact.
2. Add the [Wear OS form factor](https://support.google.com/googleplay/android-developer/answer/13295490) in Play Console. Declare the watch's `specialUse` service under App content → Foreground service permissions. Put Wear OS screenshots in `android/<locale>/graphics/wear-screenshots/` in the screenshots repository and update the shared listing with [Android Release Metadata](../.github/workflows/android-release-metadata.yaml).
3. Upload the watch bundle to a closed test track, complete testing and opt in to Wear OS under Advanced settings → Form factors.
4. Once all phone users can update to a version with Wear OS support, promote the tested watch bundle to the Wear OS production track in Play Console. Review the release notes and select **Start rollout**.

For subsequent builds, check both `google` and `wear` to create a Wear OS production draft. If the release with the highest version code on that track has notes, Gradle Play Publisher copies them into the draft. Add or update the notes before rolling out the draft manually.

If only the Wear OS upload fails, upload the watch artifact of the run manually instead of re-running the job: a re-run publishes the phone bundle again, and Google Play rejects its already used version code.

### Decoding logs and stack traces from Google Play builds

Google Play and Google beta builds are optimized by R8 to reduce the shipped code and to meet the Play Console [optimization targets](https://support.google.com/googleplay/android-developer/answer/18852573), which apply to apps with more than 10 MB of DEX code. Class names in the inherited Android package and most method names stay readable, but source file names, line numbers, lambda and third-party names can be decoded only with the `mapping.txt` of the exact build. Other flavors (web, F-Droid, Huawei) are not optimized and need no mapping.

Crashes and ANRs in Google Play Console are decoded automatically because the mapping is bundled into the aab. To decode logs attached by users:

1. Take the version from the last `App version:` line before the event in the log file, e.g. `2026.12.02-1-Google`. Its version code is `YYMMDDNN`, e.g. `26120201`. The line is written every time the app starts logging, so a file that survived an app update has several versions.
2. Download the `OrganicMaps-<version code>-google-release-mapping.txt` artifact (a zip with `mapping.txt`) of the [Android Release](../.github/workflows/android-release.yaml) run for the `<version>-android` tag, e.g. `2026.12.02-1-android`. For beta builds, take `OrganicMaps-<version code>-google-beta-mapping.txt` of the [Android Beta](../.github/workflows/android-beta.yaml) run. Artifacts expire 60 days after the run. For older Google Play releases, download the mapping in Play Console: App bundle explorer → the version → Downloads → ReTrace mapping file. Beta mappings have no other source, so ask testers with an older beta to reproduce the issue on a recent one. The `# pg_map_id:` header of the mapping must match the `r8-map-id-<id>` source file name in stack traces.
3. Run `retrace` from the Android SDK command-line tools. The regex decodes both stack traces and the `<class>.<method>:<line>` prefix that the logger adds to messages. R8 inlines methods, so the method in a raw log line can be an outer caller; retrace prints such a line once per inlined frame, the real caller first:

   ```bash
   $ANDROID_HOME/cmdline-tools/latest/bin/retrace --regex '(?:.*?\bat\s+%c\.%m\s*\(%S\)\p{Z}*(?:~\[.*\])?)|(?:.*? %c\.%m:%l: .*)|(?:\s*(?:(?:Caused by|Suppressed):\s+)?%c(?::.*)?)|(?:(?:(?:%c|.*)?[:"]\s+)?%c(?::.*)?)' mapping.txt app.log
   ```

Wear OS logs need the mapping of the watch app, which is optimized separately from the phone app and updates independently of it. Watch logs have no `App version:` line, so take the version code of the watch build that produced the log and drop its trailing `1` to get the artifact code (e.g. `261228081` → `26122808`). For release builds, extract `BUNDLE-METADATA/com.android.tools.build.obfuscation/proguard.map` from `wear-google-release.aab` of the `OrganicMaps-<artifact code>-wear-google-release.aab` artifact and use it as `mapping.txt` in step 3. For beta builds, take `OrganicMaps-<artifact code>-wear-google-beta-mapping.txt` of the Android Beta run.

### Uploading a new version to Huawei AppGallery

Use [GitHub Actions](../.github/workflows/android-release.yaml).

### Checking metadata

Use [GitHub Actions](../.github/workflows/android-check-metadata.yaml).

Checking locally:

```bash
./tools/python/check_store_metadata.py android
```

### Downloading metadata and screenshots from Google Play

The script reads the Google Play API key from `android/google-play.json`.

It expects the screenshots checkout at `screenshots/` in the repository root.

Download metadata:

```bash
./tools/android/download_googleplay_metadata.sh
```
