package app.organicmaps.sdk.location;

import androidx.annotation.NonNull;

/**
 * Holds the Google-compatible factory registered by the optional location module at process startup.
 * Without that module the SDK uses Android's native providers.
 */
public final class GmsLocationProviderRegistry
{
  @NonNull
  private static volatile GmsLocationProviderFactory sFactory = new GmsLocationProviderFactoryStub();

  private GmsLocationProviderRegistry() {}

  public static void register(@NonNull GmsLocationProviderFactory factory)
  {
    sFactory = factory;
  }

  @NonNull
  static GmsLocationProviderFactory factory()
  {
    return sFactory;
  }
}
