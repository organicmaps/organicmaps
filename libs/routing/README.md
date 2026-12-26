# Routing

The in-app routing engine. This file keeps the notes which are hard to get from the code itself.

## Walking limit of transit routes

### What is limited

Only the public transport router (`VehicleType::Transit`) has a limit. It's checked by
`TransitWorldGraph::CheckLength()`, for the other routers `CheckLength()` always returns true.

It's a limit of the walking **cost in seconds**, not of the walking distance:

    weight - transitTime <= 100 min + 6 min per each km between the start and the finish (straight line)

E.g. it's 130 min if the finish is 5 km away from the start. A route with intermediate points has this limit for each
part between two points.

- `transitTime` is the riding time and the mean waiting time of the lines. It's free: a route can have any number of
  long rides.
- Everything else counts: footways with their climb and surface penalties, station entrances and transfers on foot,
  ferries from the road graph. The offroad parts at the start and at the finish are the most expensive ones, their
  weight speed is 0.5 km/h: 400 m cost 48 min.
- The alternative route has the walking cost multiplied by `EdgeEstimator::GetTransitWalkWeightFactor()`, so its limit
  is multiplied too. Its additional penalty per boarding also counts.

If no route is found, and the maps of its start and of its finish have the transit data, the result is
`TransitRouteNotFoundTooLongPedestrian`. The router doesn't know the exact reason, so it's also returned when the finish
is not reachable at all.

### How the bidirectional A\* uses it

`AStarAlgorithm::FindPathBidirectionalEx()` checks the limit twice:

1. For each wave. An edge is skipped if the path from the origin of this wave is over the limit.
2. For the joined path, when a wave comes to a vertex visited by the other one. Both parts can be within the limit, but
   not their sum. Such a path is not accepted.

The search stops when `TopDistance()` of both waves together reaches the length of the best accepted path. So usually it
stops soon after the waves meet.

If all the joined paths are over the limit, there is no accepted path to compare with. Then the search stops only when
one of the queues is empty. It can take many seconds in a big city: the rides are free, so a wave gets to almost any
stop and walks around it with the rest of its budget. The heuristic doesn't help here, it only changes the order of the
visited vertices.

### Known limitations

- A\* keeps one path per vertex, the best one by the weight. So it can miss a slower route with less walking, which is
  within the limit.
- The slow search is the price of the 2nd check. Without it, the search stops soon after the waves meet, but a route can
  have up to twice the limit.
