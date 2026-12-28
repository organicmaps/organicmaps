package app.organicmaps.routing;

import android.content.Context;
import android.content.DialogInterface;
import android.graphics.Typeface;
import android.os.Bundle;
import android.text.TextUtils;
import android.util.Pair;
import android.view.View;
import android.widget.Button;
import android.widget.TextView;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.appcompat.app.AlertDialog;
import androidx.fragment.app.Fragment;
import androidx.fragment.app.FragmentFactory;
import androidx.fragment.app.FragmentManager;
import app.organicmaps.MwmApplication;
import app.organicmaps.R;
import app.organicmaps.downloader.MapManagerHelper;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.downloader.MapManager;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.util.Utils;
import app.organicmaps.util.UiUtils;

public class RoutingErrorDialogFragment extends BaseRoutingErrorDialogFragment
{
  private static final String EXTRA_RESULT_CODE = "RouterResultCode";

  private int mResultCode;
  private String mMessage;
  private boolean mNeedMoreMaps;

  @Override
  void beforeDialogCreated(AlertDialog.Builder builder)
  {
    super.beforeDialogCreated(builder);

    final Context context = requireContext();
    ResultCodesHelper.ResourcesHolder resHolder = ResultCodesHelper.getDialogTitleSubtitle(
        context, MwmApplication.from(context).getLocationHelper(), mResultCode, mMissingMaps.size());
    Pair<String, String> titleMessage = resHolder.getTitleMessage();

    TextView titleView = new TextView(context);
    titleView.setText(titleMessage.first);
    titleView.setPaddingRelative(Utils.dimen(context, R.dimen.margin_base_plus),
                                 Utils.dimen(context, R.dimen.margin_base), Utils.dimen(context, R.dimen.margin_base),
                                 Utils.dimen(context, R.dimen.margin_half));
    titleView.setTextSize(18);
    titleView.setMaxLines(4);
    titleView.setEllipsize(TextUtils.TruncateAt.END);
    titleView.setTypeface(null, Typeface.BOLD);
    builder.setCustomTitle(titleView);

    mMessage = titleMessage.second;
    builder.setNegativeButton(resHolder.getCancelBtnResId(), null);
    if (ResultCodesHelper.isDownloadable(mResultCode, mMissingMaps.size()))
      builder.setPositiveButton(R.string.download, null);

    mNeedMoreMaps = ResultCodesHelper.isMoreMapsNeeded(mResultCode);
    if (mNeedMoreMaps)
      builder.setNegativeButton(R.string.later, null);
  }

  private View addMessage(View frame)
  {
    UiUtils.setTextAndHideIfEmpty(frame.findViewById(R.id.tv__message), mMessage);
    return frame;
  }

  @Override
  public void onDismiss(DialogInterface dialog)
  {
    // Dismissing a missing-maps prompt keeps planning; only a found route can be started.
    if (mNeedMoreMaps && mCancelled)
      mCancelled = false;

    super.onDismiss(dialog);
  }

  @Override
  View buildSingleMapView(CountryItem map)
  {
    return addMessage(super.buildSingleMapView(map));
  }

  @Override
  View buildMultipleMapView()
  {
    return addMessage(super.buildMultipleMapView());
  }

  private void startDownload()
  {
    if (!ownsCurrentRoute() || mMissingMaps.isEmpty())
    {
      retire();
      return;
    }

    MapManagerHelper.warnOn3g(requireActivity(), MapManager.nativeGetDownloadSize(mMapsArray, false /* withTerrain */),
                              this::showDownload);
  }

  private void showDownload()
  {
    // The mobile-data confirmation may outlive the prompt or its route.
    if (!ownsCurrentRoute())
      return;

    final FragmentManager manager = getParentFragmentManager();
    if (manager.isStateSaved() || manager.isDestroyed())
      return;

    final RoutingMapsDownloadFragment downloader = RoutingMapsDownloadFragment.create(
        manager.getFragmentFactory(), getAppContextOrThrow(), mMapsArray, routeRevision());
    downloader.show(manager, downloader.getClass().getSimpleName());
    retire();
  }

  @Override
  public void onStart()
  {
    super.onStart();
    if (!ownsCurrentRoute())
      return;

    final AlertDialog dlg = (AlertDialog) getDialog();
    Button button = dlg.getButton(AlertDialog.BUTTON_POSITIVE);
    if (button == null)
      return;

    button.setOnClickListener(v -> startDownload());
  }

  @Override
  public void onCancel(DialogInterface dialog)
  {
    mCancelled = true;
    super.onCancel(dialog);
  }

  @Override
  void parseArguments()
  {
    super.parseArguments();
    mResultCode = getArguments().getInt(EXTRA_RESULT_CODE);
  }

  public static void retireObsoleteDialogs(@NonNull FragmentManager manager)
  {
    retireIfObsolete(manager.findFragmentByTag(RoutingErrorDialogFragment.class.getSimpleName()));
    retireIfObsolete(manager.findFragmentByTag(RoutingMapsDownloadFragment.class.getSimpleName()));
  }

  private static void retireIfObsolete(@Nullable Fragment fragment)
  {
    if (fragment instanceof BaseRoutingErrorDialogFragment dialog && !dialog.ownsCurrentRoute())
      dialog.retire();
  }

  public static RoutingErrorDialogFragment create(@NonNull FragmentFactory factory, @NonNull Context context,
                                                  int resultCode, @Nullable String[] missingMaps)
  {
    final Bundle args = routeArguments(missingMaps, RoutingController.get().getRouteRevision());
    args.putInt(EXTRA_RESULT_CODE, resultCode);
    RoutingErrorDialogFragment res = (RoutingErrorDialogFragment) factory.instantiate(
        context.getClassLoader(), RoutingErrorDialogFragment.class.getName());
    res.setArguments(args);
    return res;
  }
}
