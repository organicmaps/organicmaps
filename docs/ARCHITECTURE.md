# Android Google Places UI Kit experiment

## Current architecture

`MwmActivity` renders the OpenStreetMap-based map through `MapController`. `SearchFragment` sends text to the native `SearchEngine`; `SearchResult` carries a name and WGS84 latitude/longitude. Route start, finish, and stop picks enter `RoutingController.onPoiSelected`. The native engine calculates routes, and the existing Android navigation and sound code announces turns. Bookmarks, downloaded maps, and saved route points stay local.

## Target architecture

This branch keeps the Organic Maps renderer, route engine, and spoken instructions. A Google-flavor-only search mode embeds the Android [Places UI Kit Place Search component](https://developers.google.com/maps/documentation/places/android-sdk/place-search-ui-kit) inside the existing search sheet. The component owns and attributes its Google result list. It accepts a text query and returns a selected `Place` through `PlaceSearchFragmentListener`. The app uses that place's display name and WGS84 location to open the existing place page or to create a route start, finish, or stop `MapObject`. If the selected place has no location, it cannot become a route point. No raw Places API Text Search response is mixed into Organic Maps' result list.

The Google component and the Organic Maps search engine are separate providers behind the existing search entry points. Search generation numbers discard callbacks from older queries. Offline search remains available when Google search is disabled or unavailable. The map must visually distinguish the Google results and preserve the UI Kit's Google Maps attribution. Place data is not added to Organic Maps map files, bookmarks, or the native search index. There is no app account, database, or identity change.

Google's [current service terms](https://cloud.google.com/maps-platform/terms/maps-service-terms) explicitly allow Places UI Kit with a non-Google map, subject to attribution, caching, and third-party-use restrictions. This exception does not apply to ordinary Places API content. The UI Kit and its selected-place callback must be checked on a device before using a location for Organic Maps routing.

## Infrastructure and cost

The [Android Places UI Kit setup](https://developers.google.com/maps/documentation/places/android-sdk/places-ui-kit-get-started) requires a Google Cloud project, API key, enabled Places UI Kit API, and billing. The [Place Search component is billed when its search binding changes](https://developers.google.com/maps/documentation/places/android-sdk/place-search-ui-kit); it has a monthly no-cost allowance, then charges may apply. The key must be restricted and supplied through local build configuration, never committed. Google also offers a [no-billing demo key](https://developers.google.com/maps/demo-key) for supported prototypes, but it has a 100-request daily limit per supported API and is not an unlimited Android Places UI Kit option.

No Google SDK or key is currently added to this branch. Implementation is waiting for explicit approval of a billing-capable dependency, as required by the project's instructions.
