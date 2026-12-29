# DirtRoam for iPhone and CarPlay

DirtRoam is an independent fork of the [Organic Maps Project](https://organicmaps.app/). The [main README](../../README.md) describes the app and credits the original project. You can also find notices and data sources in **Settings → Credits and licenses**.

To try the app, open `xcode/omim.xcworkspace` and run the `OMaps` scheme in **Debug**. The app appears as DirtRoam. The scheme and Swift module keep their original identifiers so existing tests can still find them.

## Set up your test environment

From the repository root, run `tools/unix/dirtroam-ios-check.sh --devices` to check dependencies, Metal, signing identities, and connected devices. This check is read-only. In a restricted environment, Xcode’s device service may report different results.

- **iPhone Simulator** lets you test the phone interface.
- **CarPlay Simulator** in Xcode 27.3 requires a physical iPhone connected over USB. Open Device Hub, select the iPhone, then choose **Device → CarPlay Simulator**. See the [Xcode 27.3 release notes](https://developer.apple.com/documentation/xcode-release-notes/xcode-27_3-release-notes).
- **Physical iPhone** builds need a signing team. In **Signing & Capabilities**, select your Apple development team for both the app and the widget extension. Debug uses `com.seawar741.dirtroam.debug` as a placeholder. If that identifier is taken, change the project’s `BUNDLE_IDENTIFIER` so the widget prefix changes with it. The selected team signs the development build.
- **CarPlay in a vehicle** requires the navigation entitlement on your App ID and a matching provisioning profile. For Debug, set `DIRTROAM_DEVICE_ENTITLEMENTS` to `DirtRoam-CarPlay.entitlements` and select the app’s profile. Keep the widget on its own profile. See [Apple’s CarPlay setup guide](https://developer.apple.com/documentation/carplay/preparing-your-ios-app-for-carplay-development).
- **Release** still uses some identifiers and services from the upstream project. Review them, the signing profiles, and third-party notices before distribution.

## How the iPhone map works

When you zoom into an area without a downloaded map, DirtRoam requests map images from `tile.openstreetmap.org`. The server receives tile coordinates that identify the area you’re viewing. DirtRoam reuses a temporary cache on the device. If you’ve saved a custom XYZ tile provider, it takes priority.

You can download a region’s full vector map separately. Automatic downloads are off by default. If you’ve already chosen a setting, the app keeps it.

The standard online map has its own colors and no contour lines. Downloaded maps use DirtRoam’s terrain style, with contour lines and hillshading where the data is available. Download the region before heading out if you plan to navigate offline or use the in-car map. Before distributing to a wider audience, check the [OSM tile usage policy](https://operations.osmfoundation.org/policies/tiles/) and your provider’s capacity.

## Layers, terrain, and altitude

- **Layers → Terrain** adds hillshading and contour lines at the current camera angle and zoom. Online, DirtRoam uses OpenTopoMap through zoom level 17. Zooming in further enlarges the image without adding detail. If a tile fails to load, the app checks the cache for the same area at the two preceding zoom levels before falling back to the standard map. Downloaded regions use local terrain data. Open **View all layers** to adjust each source separately.
- **3D view** tilts the camera. For a top-down terrain map, leave **Terrain** on and **3D view** off. Navigation starts in a top-down view by default. Change this in **Settings → Preferences → Tilt during navigation**.
- **3D model** opens a separate view of a square about 960 m across, centered on the map. Rotate, zoom, or change the vertical scale to inspect the terrain. If local elevation data is missing, the Debug build can ask for permission to fetch a grid of 81 samples from the [Open-Meteo elevation model](https://open-meteo.com/en/docs/elevation-api).
- Open **Weather layers** to check precipitation, wind, gusts, or visibility at nine locations across the visible area. You can combine precipitation with another layer. Refresh after panning to a new area. The timestamp shows when the weather data applies.
- **Rain radar** in Debug shows a recent RainViewer image where coverage is available. Use the top-down view. The app displays radar and weather estimates separately. A gap in radar coverage does not mean the sky is clear. External requests require an internet connection and share the area you’re viewing with the provider. Review the terms for [Open-Meteo](https://open-meteo.com/en/terms) and [RainViewer](https://www.rainviewer.com/api.html) before distribution.
- **Altitude** at the top of the map normally refers to the iPhone’s location. In **Preview**, it follows the arrow along the GPX track if the file includes elevations. If accuracy drops, check the age of the last reading. Older readings are for reference only. Terrain elevation at the center of the map and the GPX elevation profile may both differ from the phone’s altitude.

## Preview a GPX track

Preview moves an arrow along the saved track. It works independently of GPS, recording, and live navigation.

1. Open **My routes → Import GPX**, choose a route, then tap **Show on map**. The selected track appears in orange. Its saved color stays the same.
2. Check the next waypoint’s name and the distance to it along the track. Preview includes a waypoint if it’s visible, linked to the route, and within 100 m of the track. After the last waypoint, it shows the destination.
3. Tap **Advance**. The arrow follows the track to the next stop, leaving a dotted line behind it. Try **Pause**, pan the map, then tap **Advance** again. With **Reduce Motion** enabled, the arrow jumps directly to the next stop.
4. When the arrow reaches a waypoint, tap its label to open it. Try the compass to switch to north-up and the layers button to inspect the terrain.
5. Tap **Map** to return to the overview. **Start route** lets you choose a direction. Tap **X** to remove the track from the map and keep the GPX in **My routes**. The app keeps **Waypoints** filters separate.

## Check the interface in iPhone Simulator

In the scheme’s **Run → Options**, select an app language and relaunch. Test English, Spanish, French, Portuguese (Brazil), and Simplified Chinese. Check that the tab labels, route preview, and waypoint editor use the selected language. Saved names and GPX data should stay as entered. Restore the system language setting in the scheme when you finish.

- Open **Points** and tap the pin with a plus sign. The list should fill the screen and **Mark waypoint** should open as a half-height sheet. Close it and use the back arrow to return to the map. Repeat with a saved waypoint. **View on map** should center that waypoint without reopening the sheet.
- Tap a city name. The compact sheet should show the full name and all actions. Swipe up to see the coordinates and **Open in Another App**. Repeat in landscape and with a larger text size.
- Press and hold the map. Try **Show controls**. Press and hold again, select a place, then close the sheet. The five tabs, altitude indicator, **Mark** button, and side controls should reappear.
- With the app running in Xcode, choose **Simulate Location → Mexico City, Mexico**. If the sample includes a valid altitude, the app should label it as simulated. If the coordinates are valid but vertical accuracy is insufficient, the app should report that altitude is unavailable once the previous reading expires. Tapping the recenter button while waiting for the first location fix should keep the search active.

## Test on an iPhone

1. Open **My routes → Import GPX** and select a file. Check the thumbnail, distance, waypoint count, and elevation profile if the file includes elevations. The route details screen should let you show the track on the map and start in either direction.
2. In **Points**, check the groups and icons. Open a waypoint to see its coordinates. On a route with more than 12 waypoints, pan the map. The count on the route details screen should stay the same even when only a few labels fit.
3. In Debug, open **Settings → CarPlay → Route preview**. Use the slider to explore the track and elevation profile on the phone. This preview uses local data, shows an approximate position, and leaves navigation inactive. To test Apple’s templates, use CarPlay Simulator with an authorized iPhone.
4. In **Settings → Vehicle**, choose the model, door count, and map marker. Park on level ground and secure the iPhone in its mount. Open **Settings → Inclinometer**, choose the phone’s orientation, then tap **Set zero here**. The phone itself can be tilted. Check both axes and recalibrate if you move the mount. Sensor tests require a physical iPhone.
5. In **My routes**, tap **…** to hide a track. Check that the route stays in the list and that showing it again restores the track on the map. **Use a test GPX file for deletion tests.** Check that **Cancel** leaves the collection unchanged.
6. Importing a GPX with a single route links its waypoints to that route so you can delete them together. For older GPX imports, review any unlinked waypoints manually. You can select all of them before confirming. The app keeps personal waypoints and waypoints shared by multiple routes.
7. Check the day and night styles in **Settings → Appearance** and the notices in **Settings → Credits and licenses**. The attribution link should remain visible when you hide the map controls.

## Test in a parked vehicle or in CarPlay Simulator

1. On the iPhone, open a GPX file in DirtRoam. If you export from Wikiloc, share the GPX file. A link alone can’t import the track yet. Download the region and check terrain coverage before going offline.
2. In CarPlay, open **Routes**. Select a track and a direction. The first time you navigate, review the navigation notice on your iPhone while parked, then select the direction again.
3. If you’re more than 100 m from the chosen end of the track, the app offers road directions to that point. When you arrive, end road guidance and select the track again. Within 100 m, choose **Follow track** or **Follow in reverse** to follow the saved path. Guidance ends at the first gap in the track data. Elevation gain and loss come from the GPX file when it includes elevations.
4. While following a track, tap **Altitude** to check GPS altitude. The app shows it as unavailable unless it has a recent reading with vertical accuracy of 30 m or better. Switch between heading-up and north-up. Test zooming, panning, and recentering. Switch between day and night modes and check contour lines where data is available. Returning to the iPhone should restore your terrain preference.
5. Tap **Mark**, then **Ford**, **Gate**, **Obstacle**, or **Waypoint**. The app uses the location from the first tap. The confirmation gives you seven seconds to undo. The app rejects fixes older than five seconds or with horizontal uncertainty greater than 30 m. Check the **DirtRoam waypoints** collection.
6. End guidance and open a route again. Repeat with GPS off, with a route deleted after you open the menu, and with an interrupted CarPlay connection. Check that the iPhone retains control of any navigation session started on the phone.

### Simulator test file

[simulacion.gpx](simulacion.gpx) contains synthetic coordinates and elevations for checking the elevation profile and destination on a track without waypoints. Set the simulated location to the start at `19.3000, -99.2000` or the end at `19.3050, -99.1980`. **This file is for simulation only. Never use it for driving.**

## Current limitations

Reverse navigation follows an existing track from its end. The iPhone lets you select a vehicle and measure pitch and roll using the phone’s sensors. The vehicle profile identifies the model. Route calculations are the same for every vehicle.

Retracing a newly recorded path from any point and importing a Wikiloc link without a GPX file are still pending. CarPlay still needs validation on authorized hardware.
