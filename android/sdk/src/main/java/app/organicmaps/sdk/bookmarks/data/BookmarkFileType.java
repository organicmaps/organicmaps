package app.organicmaps.sdk.bookmarks.data;

import android.net.Uri;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.WorkerThread;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.Locale;

/** Signature fallback for unnamed attachments. */
public final class BookmarkFileType
{
  private BookmarkFileType() {}

  public static final int PREFIX_SIZE = 512;

  /** Consumes up to {@link #PREFIX_SIZE} bytes. Reset the stream before copying. */
  @WorkerThread
  public static @Nullable String guessExtension(@NonNull InputStream stream, @NonNull Uri uri) throws IOException
  {
    byte[] buf = new byte[PREFIX_SIZE];
    int len = 0;
    while (len < buf.length)
    {
      final int n = stream.read(buf, len, buf.length - len);
      if (n <= 0)
        break;
      len += n;
    }
    if (len < 2)
      return null;

    // The low bytes of a map's 64-bit directory offset can look like "PK", "[" or "{".
    if (len >= 8 && buf[4] == 0 && buf[5] == 0 && buf[6] == 0 && buf[7] == 0)
      return null;
    if (buf[0] == 'P' && buf[1] == 'K')
      return ".kmz";

    int i = (len >= 3 && buf[0] == (byte) 0xEF && buf[1] == (byte) 0xBB && buf[2] == (byte) 0xBF) ? 3 : 0;
    while (i < len && (buf[i] == ' ' || buf[i] == '\t' || buf[i] == '\n' || buf[i] == '\r'))
      ++i;
    if (i >= len)
      return null;
    if (buf[i] == '{' || buf[i] == '[')
      return ".geojson";
    if (buf[i] == '<')
    {
      final String s = new String(buf, i, len - i, StandardCharsets.UTF_8).toLowerCase(Locale.ROOT);
      if (s.contains("<kml"))
        return ".kml";
      // WhatsApp can omit the type and extension, and a long XML prolog can hide the GPX tag.
      final String authority = uri.getAuthority();
      if (s.contains("<gpx") || (authority != null && authority.contains("com.whatsapp.provider.media")))
        return ".gpx";
    }
    return null;
  }
}
