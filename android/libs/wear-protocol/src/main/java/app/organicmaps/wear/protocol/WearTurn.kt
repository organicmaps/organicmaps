package app.organicmaps.wear.protocol

/** Names are sent to the watch: renaming a value hides its arrow on a peer with another app version. */
enum class WearTurn {
    STRAIGHT,
    RIGHT,
    SHARP_RIGHT,
    SLIGHT_RIGHT,
    LEFT,
    SHARP_LEFT,
    SLIGHT_LEFT,
    U_TURN_LEFT,
    U_TURN_RIGHT,
    ROUNDABOUT,
    DESTINATION,
    EXIT_HIGHWAY_LEFT,
    EXIT_HIGHWAY_RIGHT,
}
