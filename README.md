<p align="center">
  <img src="iphone/Maps/Resources/Images.xcassets/LaunchScreen/DirtRoamLaunchMark.imageset/DirtRoamLaunchMark.svg" width="84" height="84" alt="">
</p>

# DirtRoam

DirtRoam is an off-road mapping and navigation app for iPhone. Draw a route or import a GPX file, preview the terrain, and follow the track in either direction. On the trail, record your drive and mark river crossings, gates, or obstacles for the next trip.

DirtRoam is an independent fork of [Organic Maps](https://github.com/organicmaps/organicmaps). Its map renderer, routing engine, and offline maps build on the work of the [Organic Maps Project](https://organicmaps.app/) and its contributors.

## Screenshots

| Topographic map | Terrain and weather layers | Ford depth and difficulty |
| :---: | :---: | :---: |
| ![A winding road across shaded terrain with contour lines](docs/dirtroam/screenshots/map.png) | ![Outdoor map with terrain enabled and the 3D view off](docs/dirtroam/screenshots/layers.png) | ![Marking a ford with a difficulty rating and observed water depth](docs/dirtroam/screenshots/ford.png) |
| **Waypoint types** | **Vehicle setup** | **Settings** |
| ![Waypoint symbols grouped by terrain, access, navigation, and convoy support](docs/dirtroam/screenshots/waypoints.png) | ![A five-door Suzuki Jimny selected as the map marker](docs/dirtroam/screenshots/vehicle.png) | ![Settings for the vehicle, CarPlay, map layers, and offline maps](docs/dirtroam/screenshots/settings.png) |

Captured in English on an iPhone 17 Pro Max simulator. The iPhone interface also supports Spanish, French, Brazilian Portuguese, and Simplified Chinese. DirtRoam follows the language selected for the app in iOS.

## Try a route

1. Open **My routes** and choose **Import GPX** to load a file or **Create route** to place points on the map.
2. Open the route to review distance, ascent, waypoints, and the elevation profile when elevation data is available.
3. Tap **Show on map**. In the preview, **Advance** follows the track to the next waypoint. Orange marks the remaining section. A dashed line shows the part you’ve covered. Tap **Pause** or move the map to stop playback.
4. Tap **Map → Start route** and choose a direction. To clear the preview and keep the route in your library, tap **×**.

## On the trail

| Control | What it does |
| --- | --- |
| **Layers** | Use terrain shading and contours in a flat map view. Turn on **3D view** for perspective. Rain and wind layers need a connection. |
| **Mark** | Save a waypoint with a type, name, and note. Add a difficulty rating or record the observed depth of a ford in centimeters. |
| **Points** | Edit or delete waypoints and choose which routes’ points appear on the map. |
| **Record** | Start, pause, and save a track. |
| **Settings** | Choose a vehicle, calibrate the inclinometer, and manage offline maps. |

You can view a map online before downloading a region. A GPX file stores the track and its waypoints. For map coverage without a signal, download the region separately under **Settings → Offline maps** before leaving.

## Run on iPhone

Development focuses on iOS. This repository also retains the upstream Android and desktop clients.

1. Follow the [build guide](docs/INSTALL.md) to get the source and dependencies.
2. From the repository root, run `tools/unix/dirtroam-ios-check.sh` to check your local setup.
3. Open `xcode/omim.xcworkspace` in Xcode, select the `OMaps` scheme in **Debug**, choose an iPhone simulator, and run the app.
4. Follow the [iPhone and CarPlay test guide](docs/dirtroam/README.md) to check map rendering, waypoint handling, and elevation. The [sample GPX](docs/dirtroam/simulacion.gpx) contains a synthetic track for testing.

CarPlay integration is in development. Testing in a vehicle requires a signing profile with the CarPlay navigation entitlement.

## Development

- [Repository structure](docs/STRUCTURE.md)
- [Contributing](docs/CONTRIBUTING.md)
- [Roadmap](docs/ROADMAP.md)
- [Report a DirtRoam issue](https://github.com/SeaWar741/DirtRoam/issues)

## Credits and licenses

Open **Settings → Credits and licenses** in DirtRoam to see the original project, map and weather providers, and third-party notices.

- **Upstream code** comes from the [Organic Maps Project](https://organicmaps.app/) and its [contributors](CONTRIBUTORS). This fork retains the [original notices](NOTICE).
- **Map data** © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright). Online topographic maps use SRTM elevation data and the [OpenTopoMap](https://opentopomap.org/about) map style (CC BY-SA).
- **Weather and elevation** features use data from [Open-Meteo](https://open-meteo.com/) and [RainViewer](https://www.rainviewer.com/).
- **Code and dependencies** are covered by the [Apache 2.0 license](LICENSE), [third-party notices](data/copyright.html), and [bundled licenses](LICENSES/).
