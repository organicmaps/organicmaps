package app.organicmaps.car.screens.maps.download;

import androidx.annotation.NonNull;
import androidx.car.app.model.Action;
import androidx.car.app.model.CarIcon;
import androidx.car.app.model.Header;
import androidx.car.app.model.MessageTemplate;
import androidx.car.app.model.Template;
import androidx.core.graphics.drawable.IconCompat;
import app.organicmaps.car.R;
import app.organicmaps.car.util.Colors;
import app.organicmaps.sdk.car.screens.BaseScreen;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.util.StringUtils;
import java.util.List;

public abstract class DownloadMapsScreen extends BaseScreen
{
  public static final String MARKER = "Downloader";

  private boolean mIsCancelActionDisabled = false;

  @NonNull
  private final List<CountryItem> mMissingMaps;

  DownloadMapsScreen(@NonNull final DownloadMapsScreenBuilder builder)
  {
    super(builder.mCarContext, builder.mOrganicMapsContext);
    setMarker(MARKER);
    setResult(false);

    mMissingMaps = DownloaderHelpers.getCountryItemsFromIds(builder.mMissingMaps);
  }

  @NonNull
  @Override
  protected final Template onGetTemplateImpl()
  {
    final MessageTemplate.Builder builder = new MessageTemplate.Builder(getText(getMapsSize(mMissingMaps)));
    final Header.Builder headerBuilder = new Header.Builder();
    headerBuilder.setStartHeaderAction(getHeaderAction());
    headerBuilder.setTitle(getTitle());

    builder.setHeader(headerBuilder.build());
    builder.setIcon(getIcon());
    builder.addAction(getDownloadAction());
    if (!mIsCancelActionDisabled)
      builder.addAction(getCancelAction());

    return builder.build();
  }

  @NonNull
  protected abstract String getTitle();

  @NonNull
  protected abstract String getText(@NonNull final String mapsSize);

  @NonNull
  protected abstract Action getHeaderAction();

  protected boolean shouldDownloadTerrain()
  {
    return true;
  }

  protected void disableCancelAction()
  {
    mIsCancelActionDisabled = true;
  }

  @NonNull
  protected List<CountryItem> getMissingMaps()
  {
    return mMissingMaps;
  }

  @NonNull
  private CarIcon getIcon()
  {
    return new CarIcon.Builder(IconCompat.createWithResource(getCarContext(), R.drawable.ic_download)).build();
  }

  @NonNull
  private Action getDownloadAction()
  {
    return new Action.Builder()
        .setFlags(Action.FLAG_DEFAULT)
        .setTitle(getCarContext().getString(R.string.download))
        .setBackgroundColor(Colors.BUTTON_ACCEPT)
        .setOnClickListener(this::onDownload)
        .build();
  }

  @NonNull
  private Action getCancelAction()
  {
    return new Action.Builder()
        .setTitle(getCarContext().getString(R.string.cancel))
        .setOnClickListener(this::finish)
        .build();
  }

  /** Whether the maps can be downloaded now. Checked on confirmation and while the downloader is shown. */
  protected boolean canDownload()
  {
    return true;
  }

  /** The maps to download on confirmation, their statuses may have changed since this screen was opened. */
  @NonNull
  protected List<CountryItem> getMapsToDownload()
  {
    return mMissingMaps;
  }

  private void onDownload()
  {
    // A repeated tap reaches this screen while the downloader is already shown.
    if (getScreenManager().getTop() != this)
      return;
    final List<CountryItem> maps = canDownload() ? getMapsToDownload() : List.of();
    if (maps.isEmpty())
    {
      finish();
      return;
    }
    if (!sameSelection(mMissingMaps, maps) || getDownloadSize(mMissingMaps) != getDownloadSize(maps))
    {
      mMissingMaps.clear();
      mMissingMaps.addAll(maps);
      invalidate();
      return;
    }
    getScreenManager().pushForResult(
        new DownloaderScreen(getCarContext(), getOrganicMapsContext(), maps, mIsCancelActionDisabled,
                             shouldDownloadTerrain(), this::canDownload),
        result -> {
          setResult(result);
          finish();
        });
  }

  private static boolean sameSelection(@NonNull List<CountryItem> expected, @NonNull List<CountryItem> actual)
  {
    if (expected.size() != actual.size())
      return false;
    for (int i = 0; i < expected.size(); ++i)
    {
      if (!expected.get(i).id.equals(actual.get(i).id))
        return false;
    }
    return true;
  }

  protected long getDownloadSize(@NonNull final List<CountryItem> countries)
  {
    return DownloaderHelpers.getMapsSize(countries, shouldDownloadTerrain());
  }

  @NonNull
  private String getMapsSize(@NonNull final List<CountryItem> countries)
  {
    return StringUtils.getFileSizeString(getCarContext(), getDownloadSize(countries));
  }
}
