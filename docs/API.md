# Organic Maps API and deep links

## Route links v2

On Android and iOS, open the same route using `om://v2/…` or `https://omaps.app/v2/…`.
Each valid link replaces the current itinerary. Opening the same link twice keeps one set of stops.
When the initial build succeeds, the map fits the whole itinerary.

- `om://v2/dir?destination=lat,lon` previews a route. Set `origin=lat,lon` to choose a start. Omit it or use `origin=currentLocation` or `origin=current-location` to start from My Position
- `om://v2/nav?destination=lat,lon` requests navigation from My Position. It ignores a fixed or malformed `origin` and its `origin_name`. `dir_action=navigate` on `/v2/dir` has the same effect
- Navigation starts when the route is ready and the user has accepted the routing disclaimer. Editing the plan cancels automatic start. Use **Start** to navigate the edited route. Public transit always opens a preview, including requests to `/v2/nav`
- If CarPlay owns the map, a route link ends the car trip or preview and transfers routing to the phone

### Route parameters

Only `destination=lat,lon` is required. Coordinates are decimal degrees in latitude, longitude order.

| Parameter | Meaning |
| --- | --- |
| `mode` or `travelmode` | `drive` (default), `walk`, `bike` or `transit`. Aliases are `driving`, `car`, `vehicle`, `walking`, `pedestrian`, `bicycling` and `bicycle` |
| `origin_heading` | Preferred initial road direction from 0 to 360 degrees clockwise from north. East is 90 and west is 270 |
| `waypoints` | Up to 100 intermediate stops in URL order, e.g. `1,2%7C3,4` |
| `optimize=true` | Allow reordering when it shortens the straight-line distance. While waiting for My Position, the plan shows the original order |
| `origin_name`, `destination_name`, `waypoint_names` | Display names. Unnamed fixed points use coordinates |
| `waypoint_callbacks`, `destination_callback` | URLs to open when passing individual stops during navigation |
| `callback` | URL for the user's explicit return to the calling app |
| `ref_name` | Calling app name, parsed but not displayed |

Repeated parameters use their last value. `mode` and `travelmode` share one value.
Unknown fields are ignored. `api`, `avoid`, `ref`, `callback_label` and `origin_callback` have no effect.
The origin is a departure point, so it never triggers a stop callback.

### Lists and encoding

Separate waypoints, names and callbacks with `|` or `%7C`. The lists align by position.
For example, `waypoints=1,1||3,3&waypoint_names=A|B|C` gives stops A and C.
An empty coordinate slot discards its matching name and callback. Shorter lists leave later fields empty.
Whitespace around items is trimmed. Invalid UTF-8 or an embedded NUL discards only the affected name or callback.

Values are URL-decoded once. Encode the entire nested callback URL, including any percent escapes.
Use `%2B` for a plus and `%25` for a percent sign. An unencoded `&` starts another field and `#` starts the fragment.
A double-encoded pipe (`%257C`) decodes to the text `%7C` within one item.

### Callbacks and returning to the caller

Before building a route with automatic stop callbacks, Organic Maps asks whether to share arrivals.
The prompt lists the web origins and app URL schemes that can open. Choosing **No** keeps navigation and
the explicit **Back** action available. Choosing **Yes** enables callbacks for this itinerary, including
its remaining stops after recovery. Each new link requires a separate decision.

Use absolute URLs. Web callbacks must have an unambiguous HTTP or HTTPS origin with an ASCII host and
no credentials. Relative URLs and file URLs are ignored for both stop callbacks and **Back**. A custom scheme identifies the type of link.
The operating system chooses the app that handles it.

Stop callbacks open only during navigation. Reaching several stops at once delivers their links in order.
While the app is in the background, it keeps the latest pending callback for delivery on return.
Cancelling an unfinished route or replacing it discards the pending callback. Automatic completion
retains the final callback. Delivery is best effort. Make callbacks idempotent.

Use **Back** in the map menu or under the navigation settings button to open `callback`.
On iOS, close the preview to reach the map menu, or press Escape on a hardware keyboard.
Returning leaves active navigation running. Opening settings, switching apps and stopping navigation
do not launch a v2 return URL. A successful launch consumes the return URL. It does not survive a restart.

### Errors and retrying

Missing or malformed destinations, malformed waypoints, invalid preview origins, unknown modes,
invalid headings and more than 100 nonempty stops cause rejection before replacing the itinerary.

Route calculation can still fail when maps are missing or a coordinate is repeated.
After you download required maps, the app rebuilds the route as a preview. Tap **Start** to navigate.
The retry uses the planner’s usual direction and zoom behavior.
For routes from My Position, the app waits up to 30 seconds while it is acquiring a location.
The first fix starts calculation with the original heading, optimization and navigation request.
Editing or closing the route, opening another link or leaving the app ends the wait.

If location is unavailable or the wait expires, grant location access if needed and reopen the link
once you have a fix. A late fix cannot start navigation for an expired request.

### Examples

Preview a delivery route from a fixed origin.

```text
om://v2/dir?origin=52.5200,13.4050&origin_name=Warehouse%20Berlin&destination=52.5163,13.3777&destination_name=Warehouse%20Berlin%20(Return)&waypoints=52.5304,13.3850%7C52.5450,13.3920%7C52.5612,13.4150&waypoint_names=Anna%20Schmidt%7CBauer%20GmbH%7CM%C3%BCller%20Family&mode=drive&ref_name=DeliveryCo%20Driver&callback=delivery%3A%2F%2Fjob%2F4521%2Freturn
```

Navigate from My Position with callbacks at the first two stops and the destination.

```text
om://v2/nav?destination=52.5163,13.3777&destination_name=Warehouse%20Berlin%20(Return)&waypoints=52.5304,13.3850%7C52.5450,13.3920%7C52.5612,13.4150&waypoint_names=Anna%20Schmidt%7CBauer%20GmbH%7CM%C3%BCller%20Family&mode=drive&waypoint_callbacks=delivery%3A%2F%2Fstop%2F1%7Cdelivery%3A%2F%2Fstop%2F2&destination_callback=delivery%3A%2F%2Fdone&callback=delivery%3A%2F%2Fjob%2F4521%2Freturn
```

Open a bicycle preview via HTTPS.

```text
https://omaps.app/v2/dir?destination=47.38568,8.566878&waypoints=47.395084,8.552692%7C47.3890,8.5580&mode=bike
```

## Legacy two-point routes

Supply `sll`, `saddr`, `dll`, `daddr` and `type` in this order.

```text
om://route?v=1&sll=50.183933,8.942871&saddr=Start%20Point&dll=49.998912,8.278198&daddr=End%20Point&type=vehicle
```

Legacy route links also accept `appname`, `cll=lat,lon` and `backurl` for explicit return.
Use v2 for per-stop callbacks. On iOS the first legacy `backurl` query item wins and a literal plus is preserved.

On Android a legacy **map** link (`om://map?...&backurl=...`) can return automatically when the map activity
stops outside navigation, including activity recreation or opening another Organic Maps activity.
Launching a stop callback suppresses the next automatic return.
