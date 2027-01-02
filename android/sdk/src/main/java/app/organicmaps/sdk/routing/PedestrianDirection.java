package app.organicmaps.sdk.routing;

/** JNI matches native PedestrianDirection names, with None mapped to NoTurn. */
public enum PedestrianDirection
{
  NoTurn,
  GoStraight,
  TurnRight,
  TurnLeft,
  ReachedYourDestination
}
