# Android search with a personal Google Maps Demo Key

## Current and target behavior

`SearchFragment` normally sends text to the native `SearchEngine`; its results can be opened on the Organic Maps map or used as route start, finish, and stop points. `RoutingController` still calculates routes and the existing Android navigation code announces turns.

The Settings screen adds a **Google place search (personal prototype)** section. It opens Google's [Demo Key page](https://developers.google.com/maps/demo-key) and lets the user paste, change, or remove a key. The key is stored in the app's private preferences through `GoogleMapsDemoKey`; no Google sign-in or build-time key is needed. The key is never displayed in a Settings summary or written to Git. Search reads the saved key when the map returns to the foreground. With a key, Google search becomes the default; without one, only offline search is shown. No prompt appears at app startup. The Google WebView is created only for a search of at least three characters, so loading the app or Settings does not load Google's API.

The same search field drives both normal and route-point searches. A provider row switches between Google and offline search when a key is present. The Google list renders inside an Android `WebView` and keeps Google's own attribution. Selecting a result passes only its WGS84 latitude/longitude to `SearchFragment`. The fragment centers the Organic Maps map and opens a transient place page, or commits the coordinate through `RoutingController.onPoiSelected` when a route-point pick is pending. The UI Kit exposes the selected coordinate but does not expose the displayed place name, so the transient map point uses the search query as its label. Google result text is not copied into the native result list, map files, bookmarks, or search index.

Google mode waits one second after typing stops and only searches queries of at least three characters. Pressing Search submits immediately. Clearing the field clears the Google request. Switching providers cancels the previous provider's search. Google errors leave the offline provider switch available. No app account, API server, database, or identity model is added. Existing local maps and bookmarks retain their formats; existing export and restore paths remain applicable.

## Infrastructure and cost

The [Maps Demo Key](https://developers.google.com/maps/demo-key) is for personal prototyping, needs no billing, and currently pauses after 100 requests per day for each supported API. Google's supported list includes **Maps JavaScript API Places UI Kit**, which is why this branch uses WebView rather than the native Android Places SDK. Google's [service terms](https://cloud.google.com/maps-platform/terms/maps-service-terms) permit Places UI Kit alongside a non-Google map subject to its conditions. The [UI Kit field contract](https://developers.google.com/maps/documentation/javascript/adopt-places-ui-kit) limits the selection event to place ID, coordinate, and viewport; it does not expose display name. Demo Key quotas and eligibility can change. This is a personal prototype, not a commercial deployment path.

The component uses a local HTML document with an HTTPS base URL and loads Google's JavaScript from `maps.googleapis.com`. It does not use a raw Places Web Service response. The Java bridge accepts only finite latitude/longitude within valid ranges. Only the selected coordinate crosses into native Organic Maps code. A Google search request can still be spent after the user edits or closes the field because an in-flight browser request cannot be cancelled reliably. The Demo Key is visible to the client WebView and is subject to Google's application restriction model; compatibility of the WebView HTTPS referrer `https://appassets.androidplatform.net/` must be checked on a device.

The key is in the app's `SharedPreferences`, so normal device backup behavior may include it. Removing the key in Settings deletes the preference. The app does not collect Google account credentials.

## Contracts and implementation files

- `android/app/src/main/java/app/organicmaps/settings/SettingsPrefsFragment.java`: Settings entry, masked key editor, removal, and link to Google's key page.
- `android/app/src/main/java/app/organicmaps/search/GoogleMapsDemoKey.java`: local preference access.
- `android/app/src/main/java/app/organicmaps/search/GooglePlacesSearchView.java`: attributed UI Kit list, query binding, and selected-coordinate bridge.
- `android/app/src/main/java/app/organicmaps/search/SearchFragment.java`: provider switch, search lifecycle, place page, and route-point handoff.
- `android/app/src/main/res/layout/fragment_search.xml`: provider switch in the existing search sheet.

No network service or data migration is introduced. To roll back, remove the key in Settings or tap the offline provider row. Existing local data is unaffected.
