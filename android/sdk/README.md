# Organic Maps Android SDK

The SDK embeds the Organic Maps renderer, offline search, downloads, bookmarks,
and routing in an Android application. Android 5.0 (API 21) is the minimum runtime.
Use the compile SDK from `propCompileSdkVersion` in [gradle.properties](../gradle.properties)
and the build JDK configured in the [SDK workflow](../../.github/workflows/android-sdk.yaml).
Java source and target compatibility remain 17.

SDK API stability is not guaranteed. See the
[SDK ownership and release policy](#sdk-release-consumer-checks).

## Dependencies and packaging

Use the same version for every `app.organicmaps.sdk` dependency:

```kotlin
dependencies {
    implementation("app.organicmaps.sdk:sdk:<version>")
    implementation("app.organicmaps.sdk:maps-world:<version>")
    coreLibraryDesugaring("com.android.tools:desugar_jdk_libs:<desugar-version>")
}

android {
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
        isCoreLibraryDesugaringEnabled = true
    }
    androidResources {
        noCompress += listOf("png", "mwm", "ttf", "packed_polygons.bin")
    }
}
```

Use the desugaring version from [libs.versions.toml](../gradle/libs.versions.toml).
The SDK needs in-place access to map files, fonts, and packed polygons, so leave them
uncompressed. PNG images are already compressed; storing them avoids redundant deflation.
The main AAR contains native libraries and the
engine's styles, fonts, and classifiers. `maps-world` adds overview maps; detailed
offline search and routing require downloaded region maps.

| Artifact | Purpose |
|---|---|
| `sdk` | Core framework, rendering, downloads, search, routing, bookmarks |
| `maps-world` | Bundled World and WorldCoasts overview maps |
| `location-core` | Location-provider interfaces, exposed transitively by `sdk` |
| `location-google` | Optional Google Play Services location provider |
| `location-foss` | Alternative microG location-provider implementation |
| `car` | Android Auto and Automotive rendering integration |
| `widgets-lanes` | Navigation lane widget |
| `widgets-speedlimit` | Speed-limit widget |

Choose at most one of `location-google` and `location-foss`: they provide the same
implementation classes. Without either, the SDK uses Android's native location
providers. Wear bridge modules are not part of this publication set.

## Initialization and activity recreation

Loading the `OrganicMaps` class loads the native library. Create one instance in
your `Application` to configure application-private settings. Call `init()` on
the main thread to create the framework and load maps asynchronously. Repeated
calls share the same map load. `arePlatformAndCoreInitialized()` reports the
initial platform and framework setup. The SDK publishes readiness after maps load.

`sdk.getMapsReadiness()` tracks map registration, search, editor and routing setup.
Query it with `isReady()` or register a one-shot task with `runWhenReady(task)`.
Tasks run on the main thread once maps are loaded, immediately if already ready.
Cancel pending tasks with `cancel(task)` when the activity or car session stops,
and register them again when it returns, including after recreation.

Preparing, editing, building or restoring a route before readiness is a contract error:
`RoutingController` throws before changing routing state, and native route building
also requires readiness. `Router.set()` can save a profile preference while maps load.
Until readiness, read it with `Router.getLastUsed()`: `Router.get()` requires initialized routing.
Handle `IOException` from `init()` by displaying an initialization error and avoiding
native API calls; readiness stays false after this failure. The constructor throws
`AssertionError` if its private settings directory cannot be created.

After readiness is reported, inflate a `MapView`, construct a `MapController`
before attaching the view to a window, and register the controller:

```java
MapController controller = new MapController(mapView, sdk.getLocationHelper(),
    renderingListener, unsupportedGraphicsCallback, false);
getLifecycle().addObserver(controller);
```

The controller forwards surface-related lifecycle events and releases rendering
callbacks when destroyed. The native framework is process-wide and outlives an
activity. `MapRenderingListener.onRenderingCreated()` reports engine creation;
`onRenderingRestored()` reports a surface resize or restoration. These are
separate from the completion of initial map loading.

Use `MapStyle.mark()` before renderer creation and `MapStyle.set()` when changing
an existing renderer. Forward system-bar and cutout insets through the controller's
widget-offset methods: compass offsets are from the right and top edges; bottom
widget offsets are from the left and bottom edges. Values are screen pixels.

## Location and selection

Location permissions in the SDK manifest are merged into the host, but the host
must request runtime permissions. Register a `LocationState.ModeChangeListener`
after framework initialization, update the position button, and start or stop
`sdk.getLocationHelper()` according to the mode and granted permissions.
`resumeLocationInForeground()` checks permission, renderer, and mode before
starting updates. Stop updates when the host no longer needs them.
Listener registration may precede renderer creation and does not replay the
current mode. Read or change the mode only after the renderer exists.

The Google-compatible backend can fall back to native providers when startup
stalls, an API error occurs, or fresh updates stop with precise permission.
Slow but working acquisition, such as a cold GPS start or indoor positioning,
can trigger the fallback too.
Recovery preserves the saved backend preference, and the next `start()` tries
the Google-compatible backend again. Initial acquisition remains bounded with
approximate permission too. After a usable fix, including a cached coarse fix,
coarse-only tracking has no loss deadline because Android can throttle updates
beyond the requested interval.
The normal update-timeout event still reaches listeners. If no native provider
is available, acquisition stops and `onLocationUnavailable()` lets the host
offer a retry, precise permission, or location settings. Its default handler
forwards to `onLocationUpdateTimeout()`. Call `resumeLocationInForeground()` when
the host returns or gains precise permission to recheck tracking deadlines.

Position mode and place-selection listeners are process-wide single listeners.
Register them for the active host and remove them when that host ends. Selection
callbacks provide `PlacePageData`; inspect its type before treating it as a
`MapObject`. A navigation application that continues in the background must own
its foreground service, notification, and background-location policy.

## Downloads and offline search

Use `SearchEngine.searchMaps()` to find catalogue regions. The returned region ID
can be passed to `MapManager.startDownload()`. Subscribe before requesting the
download and retain the slot returned by `nativeSubscribe()`; unsubscribe that
slot when its UI stops. Refresh the current `CountryItem` when UI resumes because
downloads can continue independently. Progress byte counts may have a zero total.
Check available storage, expose errors/retry/cancellation, and obtain the user's
agreement before starting a network download.

For POI search, add a `SearchListener`, then call `SearchEngine.INSTANCE.search()`.
Supply a new monotonically increasing request timestamp and ignore callbacks for
superseded requests. Each result update replaces the previous snapshot. If UI
filters suggestions, preserve each result's original native index for
`showResult()` or `selectResult()`. Cancelling a request does not retract callbacks
already queued. Remove listeners and invalidate request IDs when the host stops.

Coordinates used for search hints and `MapObject` positions are WGS84 degrees.
APIs accepting Mercator coordinates or screen pixels identify those explicitly.

## Routing

Attach one `RoutingController.Container` and call `restore()` to replay the current
state. Use `prepare(origin, destination, profile)` to build a plan asynchronously.
Implement `showRoutePlan(show)` to display the planning UI. Route calculation
starts independently of UI attachment; `restore()` replays deferred results
when the host returns.
Implement progress, build success, and `onCommonBuildError()` callbacks. A failed
build can return region IDs that must be downloaded before rebuilding. World
overview maps alone do not contain the road graph for detailed routing.

Enable the start action only after a successful build in planning mode. Starting
navigation requires a created map engine (`Map.isEngineCreated()`), a usable current
position and location updates. Stop or cancel through the controller. Detaching the
UI alone does not cancel navigation.
If the system refuses the host's navigation foreground service, call
`onNavigationStartFailed()`: routing returns to planning with the same itinerary,
and the container receives `onNavigationStartFailed()` once.
Call `onSaveState(container)` when the host saves its UI, `restore()` after
reattaching the active host, and `detach(container)` when that host stops. Only the
currently attached container can save or detach its UI, so late callbacks from a
previous host do not affect its replacement. Route state survives activity
recreation; the host still owns its controls, listener cleanup, and any background
service.

To navigate a saved track, select a point on it and call
`RoutingController.navigateTrack(trackId)`: it previews the connected section from
that point without downloaded road maps. Adjust the preview with
`setFollowTrackProfile(router)` and `updateFollowedTrackEntryAt(distanceMeters)`, then
call `start()` after the build succeeds. Navigation can begin after the host stops;
see `Container.onNavigationStartPending()`. Deleting the source track ends its route.

Use `RoutingController.addRoutingInfoListener()` for navigation updates after
location processing. Each event carries a measured speed with its route limit
and camera state. A null event clears live values when location is lost or
acquisition stops. During an outage, `getCachedRoutingInfo()` retains turns,
streets and remaining time, reformats distances in the current units and omits
speed, limits and alerts. Ending navigation clears the cache. If a map change
discards the followed road route, Android stops guidance and keeps the saved
itinerary. Registration does not replay events. Seed the display from the cache
when resuming and remove the listener when the host stops.

## Release consumers

The SDK packages consumer R8 rules for JNI access by name. Resource shrinking needs
separate checks: resources such as bookmark icons are resolved with `Resources.getIdentifier()`
(see `Icon` and `Utils`). Keep the map attribution visible and
include the project's existing [code](../../LICENSE) and
[binary-data](../../DATA_LICENSE.txt) licensing information in your integration.

## Documentation and local publication

Run these commands from `android/` with the build JDK configured in CI:

```bash
./gradlew -Parm64 sdkApiDocs
./gradlew -Parm64 -PsdkVersion=0.0.0-sdk-check publishSdkForChecks
```

`sdkApiDocs` produces a module index and API pages in `build/sdk-api/`. It uses the
same documentation jars as the Maven publications and checks that every public
module has an API index, core API pages exist, and local HTML files and anchors
resolve. Modules containing only assets or private provider implementations have
no public API pages. Generated entries without member details are shown as text.

`publishSdkForChecks` clears and republishes the SDK modules into `build/sdk-check/repository`.
Individual module publication tasks preserve the other modules in that repository.
It does not upload to Central or require Central credentials. `sdkVersion` can
override the normal date-based version for these checks; use a dedicated version
such as the one above so local checks are distinguishable from releases.

## SDK release consumer checks

The SDK is a side product of the main Organic Maps application. Application and
SDK code are authoritative; API stability is not guaranteed, and external
consumers must adapt when the SDK changes.

External consumer applications, their tests, and compatibility CI belong in the
[Android SDK examples](https://github.com/organicmaps/sdk-android) repository.
This repository's PR CI checks SDK documentation. The
[SDK release workflow](../../.github/workflows/android-sdk.yaml) checks artifact
packaging. Consumer compatibility does not gate changes to the main application
or SDK.

For every SDK release, once its artifacts are available on Maven Central, run the
`Android SDK Samples` workflow in `sdk-android` with the published version:

```sh
gh workflow run android-check.yaml --repo organicmaps/sdk-android -f 'sdk_version=<published-version>'
```

This builds and lints the examples, including their minified release APKs, and
runs their instrumentation tests against that version. Update consumers in
`sdk-android` when SDK changes require it, then rerun the check. Exercise minified
release APKs on a device when checking JNI, R8, or resource-shrinking behavior.

For optional source integration checks, follow the examples' README and pass the
absolute path to `android/build/sdk-check/repository` as `-PsdkRepository` with
the same `-PsdkVersion`. Match the producer ABI to the device or emulator.
