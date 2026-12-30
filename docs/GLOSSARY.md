# Organic Maps glossary

**Organic Maps (OM)** is an offline maps app built on **OpenStreetMap (OSM)** data.
Spell out OpenStreetMap in user-facing text. OSM is fine in short Android release notes.

This guide uses **bold** for terms, quotes for [UI labels](../data/strings/strings.txt) and `code` for identifiers.
In reports, name the platform and quote the label you see.

- [Places and edits](#places-and-edits) · [Bookmarks and tracks](#bookmarks-and-tracks)
- [Routing and navigation](#routing-and-navigation) · [Location and direction](#location-and-direction)
- [Map features and search](#map-features-and-search) · [Map downloads and terrain](#map-downloads-and-terrain)
- [Settings and rendering](#settings-and-rendering) · [Code and contributions](#code-and-contributions)

## Places and edits

- **Place** — any location. A **point of interest (POI)** is a mapped place such as a café.
- **Place page (PP)** — details of the [selected item](../libs/map/place_page_info.hpp). Its compact form is the **place page preview**.
- **Track Place Page (TPP)** shows a selected track. **Recorded Track Place Page (RTPP)** shows a [recording in progress](../iphone/Maps/UI/PlacePage/PlacePageBuilder.swift).
- **Pin** or **marker** — a map symbol. A [**user mark**](../libs/map/user_mark.hpp) can represent a bookmark, search result, route point or warning.
- “Edit Bookmark” (Android) changes your saved place. “Edit Place” changes the [OSM feature](../libs/editor/osm_editor.hpp).
- **Changeset** — edits uploaded together to OpenStreetMap. An **OSM note** reports a map problem. A **bookmark description** belongs to your saved place.

## Bookmarks and tracks

- **List** — a collection in “Bookmarks and Tracks”. The core calls it a **category** ([`BookmarkCategory`](../libs/map/bookmark.hpp), [`kml::CategoryData`](../libs/kml/types.hpp)).
- **Bookmark** — a saved point.
- **Saved area** ([`kml::AreaData`](../libs/kml/area_data.hpp)) — one or more polygons saved as a single item in a bookmark list.
- **Polygon** ([`kml::AreaPolygon`](../libs/kml/area_data.hpp)) — a shape with an outer boundary and optional holes.
  See the [translation guide](TRANSLATIONS.md#saved-areas-and-polygons) for terms in other languages.
- **Track** — a path defined by ordered points, possibly with gaps. A [**track stop**](../libs/kml/types.hpp) is an intermediate point saved with it.
- **Route relation** — an OSM object grouping the parts of a route, such as a hiking trail.
  Selecting it can create a temporary [**relation track**](../libs/map/relation_track.hpp).
- “Record Track” logs positions independently of navigation. [**Track duration**](../libs/map/track_statistics.hpp) comes from timestamps. The router estimates **travel time**.
- “Hide” (Android) and “Hide from map” (iOS) hide a list’s contents on the map without deleting them.
  On iOS, “Recover” restores a list from “Recently Deleted Lists”.
- The [bookmark manager](../libs/map/bookmark_manager.cpp) stores lists in **KML** (Keyhole Markup Language). **KMZ** is zipped KML.

| [GPX import](../libs/kml/serdes_gpx.cpp) (GPS Exchange Format) | Organic Maps result |
| --- | --- |
| Waypoint `<wpt>` | Bookmark |
| Track `<trk>` | Track |
| Route `<rte>` | Track through the route points |
| Named intermediate route point `<rtept>` | Track stop |

## Routing and navigation

An **itinerary** is an ordered list of **route points**. A **route** is the calculated path between them.
In A → B → C, A is the start, B an **intermediate stop** and C the finish.
The router sees three [**checkpoints**](../libs/routing/checkpoints.hpp) and two **legs** (subroutes), A → B and B → C.

| Action | Result |
| --- | --- |
| Save a route | [`SaveRoute`](../libs/map/bookmark_manager.cpp) saves the path and intermediate stops as a **track**. [Reopening the itinerary for editing](https://github.com/organicmaps/organicmaps/issues/13524) is a feature request. |
| Resume a trip after a restart | **Route recovery** uses the remaining points stored by [`SaveRoutePoints`](../libs/map/routing_manager.cpp). |
| “Navigate” on a track (Android and iOS) | Opens a [track preview](../libs/map/routing_manager.hpp). Tap “Start” to request navigation. |
| “Route Along Track” (Qt) | Sets the track as a [guide for debug routing](../qt/draw_widget.cpp). |

- **Routing profile** — travel mode ([`RouterType`](../libs/routing/router.hpp)).
  [Qt](../qt/routing_settings_dialog.cpp) offers “Driving” (`Vehicle`), “Walking” (`Pedestrian`), “Cycling” (`Bicycle`) and “Public transport” (`Transit`). “Ruler” measures straight lines.
- **Routing options** such as “Avoid tolls” influence the path. “Route optimization” can reorder intermediate stops.
- **Weight** — the cost used to compare paths. Penalties can raise it without increasing travel time.
- **Alternative route** — another path for the same itinerary. [Distance-biased routing](../libs/routing/routing_options.hpp) favors shorter paths on reasonably fast roads. Slower roads keep their usual cost.
- **ETA** (estimated time of arrival) is a clock time (14:30). **Time remaining** is a duration (20 minutes).
  In routing code, [`EdgeEstimator::Purpose::ETA`](../libs/routing/edge_estimator.hpp) refers to travel time in seconds.
- **Route preview** shows the plan. **Navigation** follows the route. **Guidance** gives turn and lane instructions. **Rerouting** recalculates the path during navigation.
- **Track navigation** follows a connected section of the track. The [**approach**](../libs/routing/track_router.hpp) is a straight line to the **entry** where you join it.
- **Transit stop** — a place to board or leave public transport (PT). See the [proposal for offline timetables](https://github.com/organicmaps/organicmaps/issues/5331).

## Location and direction

- **Location fix** — a measured position. **Matching** projects it onto a road or route. **Extrapolation** estimates your position between fixes.
- **Course** — direction of travel ([`GpsInfo::m_bearing`](../libs/platform/location.hpp), degrees from true north).
- **Heading** — direction the device points (`CompassInfo::m_bearing`, radians from true north).
- **Bearing to a target** — the direction from one position to another. Specify true or magnetic north.
- **Coordinates** — `ms::LatLon` uses latitude then longitude in degrees. `m2::PointD` can hold [Mercator](../libs/geometry/mercator.hpp) coordinates or screen pixels.
- **Elevation** is height at a point. **Ascent** and **descent** are total elevation gain and loss along a path.
- “My Position” is your location. The camera can follow it even when navigation is off.

## Map features and search

The [generator](../generator/CLAUDE.md) converts **OSM elements** (nodes, ways and relations) and their **tags** (key-value pairs) into **map features**.
A feature is a point, line or area with one or more types in the [**classificator**](../libs/indexer/classificator.hpp), OM’s type hierarchy.

| Context | Café example |
| --- | --- |
| OSM tag | `amenity=cafe` |
| [Classificator path](../data/mapcss-mapping.csv) | `amenity\|cafe` |
| [Editor type](../data/editor.config) | `amenity-cafe` |
| [Localized type name](../data/strings/types_strings.txt) | `[type.amenity.cafe]` → “Cafe” |
| [Search category](../data/categories.txt) | `@category_eat` → “Where to eat” |

- [`FeatureID`](../libs/indexer/feature_decl.hpp) pairs a map ID with a feature index that can change after a map update. A **type index** identifies a type shared by many features.
- **Category** can mean a place type in the editor, a group of types in search or a list in bookmarks.
- [**Search modes**](../libs/map/search_api.cpp) — `Everywhere` for list results and suggestions, `Viewport` for the map, `Downloader` for regions and `Bookmarks` for saved places.
- **Query** — the text you enter. A **suggestion** completes it. The [parser](../libs/search/processor.cpp) treats `cafe` as a prefix and `cafe` followed by a space as a complete token.

## Map downloads and terrain

- **Region** — a [map catalog](../data/countries.json) entry. A `CountryId` can identify a subdivision. A **group** contains regions. A **leaf** represents one map.
- **MWM** (`.mwm`) — an offline vector map. `World` and `WorldCoasts` cover the globe. A **map diff** updates an older map.
- Report the **app version** and [**map data version**](../libs/platform/mwm_version.hpp) (`YYMMDD`) separately. The **MWM format version** describes the file layout.
- **Installed** means on disk. **Registered** means available to the core. [`OnDisk`](../libs/storage/storage_defines.hpp) means up to date. `OnDiskOutOfDate` means an update is available.
- **Terrain block** (TWM, `.twm`) — elevation data for a rectangle that [multiple regions can share](../libs/storage/terrain_grid.hpp).
  A region can show [“Downloading”](../libs/storage/storage.hpp) for terrain while its map is usable.

## Settings and rendering

- “Appearance” controls the theme. A [**map style**](../libs/indexer/map_style.hpp) combines Default, Outdoors or Vehicle with light or dark.
  [Android](../android/sdk/src/main/java/app/organicmaps/sdk/MapStyle.java) calls the light variants `Clear`, `OutdoorsClear` and `VehicleClear`.
- “Outdoors” selects a style. “Subway”, “Hiking” and “Cycling” show **layers** without changing the routing profile.
- “3D Terrain” ([`IsolinesEnabled`](../libs/map/framework.cpp)) can be on while [`IsolinesManager`](../libs/map/isolines_manager.hpp) reports `NoData` for missing terrain.
  **Contour lines** (isolines) connect points of equal elevation. **Hillshading** uses simulated light to show relief.
- “Perspective view” tilts the camera during navigation. The “3D buildings” setting gives buildings height.
- “Satellite Imagery” selects a source. “Satellite” toggles its **raster tiles**.
- “Map language” (Android and Qt) affects geographic names. “Transliterate into Latin alphabet” changes the script.
- **UI language** controls app text. “Voice Language” controls spoken guidance via **text-to-speech (TTS)**.
- **Viewport** — the map view. The **visible viewport** excludes areas covered by panels such as the place page.
- **Drape** renders the map with OpenGL, Vulkan or Metal. [**Drawing rules**](STYLES.md) are compiled from MapCSS.
- **Antialiasing** smooths jagged edges. Spell it out or name the technique, such as [SMAA](../libs/drape_frontend/postprocess_renderer.cpp). Reserve **AA** for Android Auto.

## Code and contributions

- **Core** — shared C++ [libraries](../libs/) coordinated by [`Framework`](../libs/map/framework.hpp).
  The [Android SDK](../android/sdk/README.md) connects to C++ through JNI. [CoreApi](../iphone/CoreApi/) is the iOS bridge.
- **Android Auto (AA)** and **CarPlay** project phone apps onto a car display. **Android Automotive OS (AAOS)** runs on the car itself.
- **Source files** include [map styles](STYLES.md) and [translations](TRANSLATIONS.md). **Generated files** include platform strings, drawing rules and `classificator.txt`.
- **Subsystem prefix** — the tag at the start of a [commit title](COMMIT_MESSAGES.md) or [pull request (PR) title](PR_GUIDE.md), such as `[routing]`.
