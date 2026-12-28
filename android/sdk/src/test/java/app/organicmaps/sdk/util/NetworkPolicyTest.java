package app.organicmaps.sdk.util;

import static org.junit.Assert.assertEquals;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.when;

import android.content.Context;
import android.net.ConnectivityManager;
import android.net.NetworkInfo;
import androidx.fragment.app.FragmentManager;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.TimeUnit;
import org.junit.Test;

public class NetworkPolicyTest
{
  private enum Decision
  {
    ALLOW,
    DENY,
    ASK
  }

  private static void check(Decision expected)
  {
    final List<Decision> decisions = new ArrayList<>();
    NetworkPolicy.checkNetworkPolicy((fm, listener)
                                         -> decisions.add(Decision.ASK),
                                     mock(FragmentManager.class),
                                     allowed -> decisions.add(allowed ? Decision.ALLOW : Decision.DENY));
    assertEquals(List.of(expected), decisions);
    assertEquals(expected == Decision.ALLOW, NetworkPolicy.getCurrentNetworkUsageStatus());
  }

  @SuppressWarnings("deprecation")
  @Test
  public void interactiveAndBackgroundChecksShareTheSameMobilePolicy()
  {
    final Context context = mock(Context.class);
    final ConnectivityManager manager = mock(ConnectivityManager.class);
    when(context.getSystemService(Context.CONNECTIVITY_SERVICE)).thenReturn(manager);
    ConnectionState.INSTANCE.initialize(context);
    check(Decision.DENY);
    final NetworkInfo network = mock(NetworkInfo.class);
    when(manager.getActiveNetworkInfo()).thenReturn(network);
    when(network.isConnected()).thenReturn(true);
    when(network.getType()).thenReturn(ConnectivityManager.TYPE_WIFI);
    check(Decision.ALLOW);
    when(network.getType()).thenReturn(ConnectivityManager.TYPE_MOBILE);
    try (var config = mockStatic(Config.class))
    {
      config.when(Config::getUseMobileDataSettings).thenReturn(NetworkPolicy.Type.ASK);
      check(Decision.ASK);
      config.when(Config::getUseMobileDataSettings).thenReturn(NetworkPolicy.Type.NEVER);
      check(Decision.DENY);
      config.when(Config::getUseMobileDataSettings).thenReturn(NetworkPolicy.Type.ALWAYS);
      check(Decision.ALLOW);
      when(network.isRoaming()).thenReturn(true);
      check(Decision.ASK);
      config.when(Config::getMobileDataRoaming).thenReturn(true);
      check(Decision.ALLOW);
      for (NetworkPolicy.Type type : List.of(NetworkPolicy.Type.TODAY, NetworkPolicy.Type.NOT_TODAY))
      {
        config.when(Config::getUseMobileDataSettings).thenReturn(type);
        config.when(Config::getMobileDataTimeStamp).thenReturn(System.currentTimeMillis());
        check(type == NetworkPolicy.Type.TODAY ? Decision.ALLOW : Decision.DENY);
        config.when(Config::getMobileDataTimeStamp).thenReturn(System.currentTimeMillis() - TimeUnit.DAYS.toMillis(1));
        check(Decision.ASK);
      }
    }
  }
}
