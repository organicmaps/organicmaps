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
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

public class DeleteMapsScreen extends BaseScreen
{
  public static final String MARKER = "DeleteMapsScreen";

  @NonNull
  private final String mRootName;
  @NonNull
  private List<String> mMapIds;
  private boolean mActionHandled;

  /**
   * @param rootId the map or the folder to delete.
   * @param mapIds leaf ids of its downloaded maps.
   */
  public DeleteMapsScreen(@NonNull CarContext context, @NonNull OrganicMaps organicMapsContext, @NonNull String rootId,
                          @NonNull String[] mapIds)
  {
    super(context, organicMapsContext);
    setMarker(MARKER);
    mRootName = MapManager.nativeGetName(rootId);
    mMapIds = new ArrayList<>(List.of(mapIds));
  }

  @NonNull
  @Override
  protected Template onGetTemplateImpl()
  {
    final boolean hasEditorChanges = hasEditorChanges(mMapIds);
    final List<String> displayedMapIds = Collections.unmodifiableList(new ArrayList<>(mMapIds));
    final boolean displayedEditorChanges = hasEditorChanges;
    final MessageTemplate.Builder builder =
        new MessageTemplate.Builder(getText(displayedMapIds, displayedEditorChanges));
    builder.setIcon(new CarIcon.Builder(IconCompat.createWithResource(getCarContext(), R.drawable.ic_delete)).build());
    builder.setHeader(
        new Header.Builder()
            .setStartHeaderAction(Action.BACK)
            .setTitle(getCarContext().getString(mMapIds.size() == 1 ? R.string.downloader_delete_map : R.string.delete))
            .build());
    if (!displayedMapIds.isEmpty())
    {
      builder.addAction(new Action.Builder()
                            .setTitle(getCarContext().getString(R.string.delete))
                            .setBackgroundColor(CarColor.RED)
                            .setOnClickListener(() -> onDeleteClicked(displayedMapIds, displayedEditorChanges))
                            .build());
    }
    builder.addAction(new Action.Builder()
                          .setTitle(getCarContext().getString(R.string.cancel))
                          .setOnClickListener(this::onCancelClicked)
                          .build());
    return builder.build();
  }

  @NonNull
  private String getText(@NonNull List<String> mapIds, boolean hasEditorChanges)
  {
    final StringBuilder text = new StringBuilder();
    if (mapIds.size() == 1)
      text.append(MapManager.nativeGetName(mapIds.get(0)));
    else
      text.append(mRootName)
          .append("\n")
          .append(getCarContext().getString(R.string.downloader_status_maps))
          .append(" (")
          .append(mapIds.size())
          .append(")");
    if (hasEditorChanges)
      text.append("\n\n").append(getCarContext().getString(R.string.downloader_delete_map_dialog));
    return text.toString();
  }

  private static boolean hasEditorChanges(@NonNull List<String> mapIds)
  {
    for (final String id : mapIds)
    {
      if (MapManager.nativeHasUnsavedEditorChanges(id))
        return true;
    }
    return false;
  }

  @NonNull
  private List<String> getPresentMapIds()
  {
    final List<String> present = new ArrayList<>();
    for (final String id : mMapIds)
    {
      if (CountryItem.fill(id).present)
        present.add(id);
    }
    return present;
  }

  private void onDeleteClicked(@NonNull List<String> confirmedMapIds, boolean confirmedEditorChanges)
  {
    if (!claimAction())
      return;

    final List<String> presentMapIds = getPresentMapIds();
    final boolean editorChanges = hasEditorChanges(presentMapIds);
    if (!presentMapIds.equals(confirmedMapIds) || editorChanges != confirmedEditorChanges)
    {
      mMapIds = presentMapIds;
      invalidate();
      mActionHandled = false;
      return;
    }

    if (RoutingController.get().isNavigating())
    {
      finish();
      return;
    }

    mActionHandled = true;
    for (final String id : confirmedMapIds)
    {
      // Deletion is synchronous, the downloads of the map have to be cancelled first.
      MapManager.cancel(id);
      MapManager.nativeDelete(id);
    }
    MapManager.setAutoDownloadLocked(true);
    finish();
  }

  private void onCancelClicked()
  {
    if (claimAction())
      finish();
  }

  private boolean claimAction()
  {
    if (mActionHandled || getScreenManager().getTop() != this)
      return false;
    mActionHandled = true;
    return true;
  }

  @Override
  public void onResume(@NonNull androidx.lifecycle.LifecycleOwner owner)
  {
    super.onResume(owner);
    mActionHandled = false;
  }
}
