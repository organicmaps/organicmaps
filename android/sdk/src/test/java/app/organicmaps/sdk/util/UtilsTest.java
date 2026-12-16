package app.organicmaps.sdk.util;

import static org.junit.Assert.assertSame;
import static org.junit.Assert.fail;

import java.io.Closeable;
import java.io.IOException;
import org.junit.Test;

public class UtilsTest
{
  @Test
  public void closeIgnoringEpermPropagatesOtherIoErrors()
  {
    final IOException failure = new IOException("close failed");
    final Closeable resource = () ->
    {
      throw failure;
    };
    try
    {
      Utils.closeIgnoringEperm(resource, "test resource");
      fail("A non-EPERM close error must be propagated");
    }
    catch (IOException e)
    {
      assertSame(failure, e);
    }
  }
}
