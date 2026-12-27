package app.organicmaps.sdk.util;

import androidx.annotation.NonNull;
import androidx.fragment.app.FragmentManager;
import java.util.concurrent.TimeUnit;

public final class NetworkPolicy
{
  // Ordinals are persisted in Config.
  public enum Type
  {
    ASK,
    ALWAYS,
    NEVER,
    NOT_TODAY,
    TODAY
  }

  public static final int NONE = -1;

  public static void checkNetworkPolicy(@NonNull DialogPresenter dialogPresenter,
                                        @NonNull FragmentManager fragmentManager,
                                        @NonNull NetworkPolicyListener listener)
  {
    final Type policy = currentPolicy();
    if (policy == Type.ASK)
      dialogPresenter.showDialog(fragmentManager, listener);
    else
      listener.onResult(policy == Type.ALWAYS);
  }

  public static boolean getCurrentNetworkUsageStatus()
  {
    return currentPolicy() == Type.ALWAYS;
  }

  private static Type currentPolicy()
  {
    if (ConnectionState.INSTANCE.isWifiConnected())
      return Type.ALWAYS;
    if (!ConnectionState.INSTANCE.isMobileConnected())
      return Type.NEVER;

    final Type type = Config.getUseMobileDataSettings();
    if (type == Type.ASK || type == Type.NEVER)
      return type;
    if (type == Type.NOT_TODAY)
      return isToday() ? Type.NEVER : Type.ASK;
    if (type == Type.TODAY && !isToday())
      return Type.ASK;
    if (ConnectionState.INSTANCE.isInRoaming() && !Config.getMobileDataRoaming())
      return Type.ASK;
    return Type.ALWAYS;
  }

  private static boolean isToday()
  {
    long timestamp = Config.getMobileDataTimeStamp();
    return TimeUnit.MILLISECONDS.toDays(System.currentTimeMillis() - timestamp) < 1;
  }

  private NetworkPolicy() {}

  public interface NetworkPolicyListener
  {
    void onResult(boolean allowed);
  }

  public interface DialogPresenter
  {
    void showDialog(@NonNull FragmentManager fragmentManager, @NonNull NetworkPolicy.NetworkPolicyListener listener);
  }
}
