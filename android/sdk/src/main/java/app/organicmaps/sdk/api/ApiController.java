package app.organicmaps.sdk.api;

import android.net.Uri;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.Size;

public final class ApiController
{
  public static native void nativeClearApiPoints();

  /** Parses Android map URIs, including the offline variant advertised by the Android hosts. */
  public static @RequestType int parseAndSetApiUrl(@NonNull Uri uri)
  {
    if ("geo.offline".equals(uri.getScheme()))
      uri = uri.buildUpon().scheme("geo").build();
    return nativeParseAndSetApiUrl(uri.toString());
  }

  private static native @RequestType int nativeParseAndSetApiUrl(@NonNull String url);
  @Nullable
  @Size(2)
  public static native double[] nativeParseLatLon(@NonNull String url);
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
