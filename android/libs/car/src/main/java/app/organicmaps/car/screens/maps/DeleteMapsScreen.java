package app.organicmaps.car.screens.maps;

import androidx.annotation.NonNull;
import androidx.car.app.CarContext;
import androidx.car.app.model.Action;
import androidx.car.app.model.CarColor;
import androidx.car.app.model.CarIcon;
import androidx.car.app.model.Header;
import androidx.car.app.model.MessageTemplate;
import androidx.car.app.model.Template;
import androidx.core.graphics.drawable.IconCompat;
import app.organicmaps.car.R;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.car.screens.BaseScreen;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.downloader.MapManager;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.util.StringUtils;
import java.util.ArrayList;
import java.util.List;

public class DeleteMapsScreen extends BaseScreen
{
  public static final String MARKER = "DeleteMapsScreen";

  @NonNull
  private final CountryItem mRoot;
  @NonNull
  private final List<CountryItem> mMaps;

  /**
   * @param rootId the map or the folder to delete.
   * @param mapIds leaf ids of its downloaded maps.
   */
  public DeleteMapsScreen(@NonNull CarContext context, @NonNull OrganicMaps organicMapsContext, @NonNull String rootId,
                          @NonNull String[] mapIds)
  {
    super(context, organicMapsContext);
    setMarker(MARKER);
    mRoot = CountryItem.fill(rootId);
    mMaps = new ArrayList<>(mapIds.length);
    for (final String id : mapIds)
      mMaps.add(CountryItem.fill(id));
  }

  @NonNull
  @Override
  protected Template onGetTemplateImpl()
  {
    final MessageTemplate.Builder builder = new MessageTemplate.Builder(getText());
    builder.setIcon(new CarIcon.Builder(IconCompat.createWithResource(getCarContext(), R.drawable.ic_delete)).build());
    builder.setHeader(
        new Header.Builder()
            .setStartHeaderAction(Action.BACK)
            .setTitle(getCarContext().getString(mMaps.size() == 1 ? R.string.downloader_delete_map : R.string.delete))
            .build());
    builder.addAction(new Action.Builder()
                          .setTitle(getCarContext().getString(R.string.delete))
                          .setBackgroundColor(CarColor.RED)
                          .setOnClickListener(this::onDeleteClicked)
                          .build());
    builder.addAction(new Action.Builder()
                          .setTitle(getCarContext().getString(R.string.cancel))
                          .setOnClickListener(this::finish)
                          .build());
    return builder.build();
  }

  @NonNull
  private String getText()
  {
    boolean hasEditorChanges = false;
    for (final CountryItem map : mMaps)
      hasEditorChanges |= MapManager.nativeHasUnsavedEditorChanges(map.id);
    // Unlike the sum of the maps sizes, the folder size counts the shared terrain once.
    final String sizeStr = StringUtils.getFileSizeString(getCarContext(), mRoot.size);
    final StringBuilder text = new StringBuilder();
    if (mMaps.size() == 1)
      text.append(mMaps.get(0).name).append("\n").append(sizeStr);
    else
      text.append(mRoot.name)
          .append("\n")
          .append(getCarContext().getString(R.string.downloader_status_maps))
          .append(" (")
          .append(mMaps.size())
          .append("): ")
          .append(sizeStr);
    if (hasEditorChanges)
      text.append("\n\n").append(getCarContext().getString(R.string.downloader_delete_map_dialog));
    return text.toString();
  }

  private void onDeleteClicked()
  {
    // Navigation may have started after this screen was opened.
    if (!RoutingController.get().isNavigating())
    {
      for (final CountryItem map : mMaps)
      {
        // Deletion is synchronous, the downloads of the map have to be cancelled first.
        MapManager.cancel(map.id);
        MapManager.nativeDelete(map.id);
      }
    }
    finish();
  }
}
