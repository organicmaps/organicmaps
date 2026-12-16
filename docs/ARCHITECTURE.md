# Android Google map experiment

## Current architecture

The Android app renders the map through `MapController` and the native Organic Maps framework. `SearchFragment` sends text to `SearchEngine.searchInteractive`; `SearchResult` carries a name and WGS84 latitude/longitude. Route start, finish, and stop picks go through `RoutingController.onPoiSelected`. The native Organic Maps engine calculates routes and the existing Android navigation and sound components announce turns. Saved maps and routes remain local.

## Target architecture for this branch

The Google flavor will render the active map with Google's Maps SDK and search with Places SDK Text Search. Search results must enter the existing search sheet and route-point picker as typed external places: display name, Google place ID, WGS84 latitude, and WGS84 longitude. A selected external place becomes a `MapObject` route point. Place IDs may be stored as stable references; other Google content must follow Google caching and attribution rules. No Google API key is committed. Build configuration reads the key from a local Gradle property. The F-Droid, Web, and Huawei flavors keep the original map and search.

Organic Maps remains the routing and spoken-instruction engine. A map adapter translates viewport, camera, selected point, GPS position, route geometry, and navigation state between the Google map widget and the native routing controller. The adapter owns only display and never changes route decisions. Route geometry must be exported from the native routing core through a narrow read-only API. Displayed route lines and spoken instructions must agree with the visible roads; a mismatch must block navigation or switch to the Organic Maps map. The Google map must display its attribution, while the route UI identifies Organic Maps as the routing provider.

There is no application database or user identity in this feature. Google searches send query text and optional location bias to Google; route points are passed to the existing native route controller. Existing bookmarks and downloaded maps remain in their current portable formats. No migration of user data is required.

## External contracts and infrastructure

- Android Places SDK Text Search: query string and optional location bias in; ranked place IDs, names, and WGS84 coordinates out. Search responses are discarded when a newer query starts.
- Android Maps SDK: WGS84 coordinates, camera state, markers, and route polyline in; camera and map taps out.
- Organic Maps route controller: start, finish, and stop coordinates in; route state, route geometry, and spoken turn events out.
- Local setup: `cd android && ./gradlew assembleGoogleDebug -Parm64` after supplying a restricted Google Maps Platform key. Google Cloud must enable Maps SDK for Android and Places API (New), and billing must be enabled. SDK versions and current usage caps must be verified before implementation.

This branch's Google SDK integration is deferred under the free-only requirement. Google Maps Platform requires a billing-enabled project and may charge when free usage caps are exceeded. No Google SDK or API key is added; the branch contains this design only.
