package app.organicmaps.sdk.api;

import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.Size;

public final class ApiController
{
  public static native void nativeClearApiPoints();

  @NonNull
  public static native @RequestType int nativeParseAndSetApiUrl(String url);
  /**
   * Parses a {@code geo:} URI like the core parses geo links.
   *
   * @return null if the URI has neither a valid position nor a query
   */
  @Nullable
  public static native ParsedGeoUrl nativeParseGeoUrl(@NonNull String url);
  public static native ParsedRoutingData nativeGetParsedRoutingData();
  public static native ParsedSearchRequest nativeGetParsedSearchRequest();
  public static native @Nullable String nativeGetParsedAppName();
  public static native @Nullable String nativeGetParsedOAuth2Code();
  @Nullable
  @Size(2)
  public static native double[] nativeGetParsedCenterLatLon();
  public static native @Nullable String nativeGetParsedBackUrl();

  private ApiController()
  {
    throw new UnsupportedOperationException();
  }
}
