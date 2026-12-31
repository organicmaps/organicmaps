package app.organicmaps.car.screens.settings;

import androidx.annotation.NonNull;
import androidx.car.app.CarContext;
import androidx.car.app.model.Action;
import androidx.car.app.model.Header;
import androidx.car.app.model.Item;
import androidx.car.app.model.ItemList;
import androidx.car.app.model.ListTemplate;
import androidx.car.app.model.Row;
import androidx.car.app.model.Template;
import androidx.car.app.navigation.model.MapWithContentTemplate;
import androidx.lifecycle.Lifecycle;
import androidx.lifecycle.LifecycleOwner;
import app.organicmaps.car.R;
import app.organicmaps.car.screens.maps.view.MapsViewerScreen;
import app.organicmaps.car.util.ThemeUtils;
import app.organicmaps.car.util.UiHelpers;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.car.renderer.Renderer;
import app.organicmaps.sdk.car.screens.BaseMapScreen;

public class SettingsScreen extends BaseMapScreen
{
  @NonNull
  private final Runnable mOpenMapsViewer = this::openMapsViewer;

  public SettingsScreen(@NonNull CarContext carContext, @NonNull OrganicMaps organicMapsContext,
                        @NonNull Renderer surfaceRenderer)
  {
    super(carContext, organicMapsContext, surfaceRenderer);
  }

  @Override
  public void onStop(@NonNull LifecycleOwner owner)
  {
    // The viewer is opened only while Settings stays shown.
    getOrganicMapsContext().getMapsReadiness().cancel(mOpenMapsViewer);
    super.onStop(owner);
  }

  @NonNull
  @Override
  protected Template onGetTemplateImpl()
  {
    final MapWithContentTemplate.Builder builder = new MapWithContentTemplate.Builder();
    builder.setMapController(UiHelpers.createMapController(getCarContext(), getSurfaceRenderer(), getLocationHelper()));
    builder.setContentTemplate(createSettingsListTemplate());
    return builder.build();
  }

  @NonNull
  private Header createHeader()
  {
    final Header.Builder builder = new Header.Builder();
    builder.setStartHeaderAction(Action.BACK);
    builder.setTitle(getCarContext().getString(R.string.settings));
    return builder.build();
  }

  @NonNull
  private ListTemplate createSettingsListTemplate()
  {
    final ItemList.Builder builder = new ItemList.Builder();
    // Hosts show only 6 rows by default.
    builder.addItem(createThemeItem());
    builder.addItem(createMapItem());
    builder.addItem(createDownloadMapsItem());
    builder.addItem(createRoutingOptionsItem());
    builder.addItem(createHelpItem());
    return new ListTemplate.Builder().setHeader(createHeader()).setSingleList(builder.build()).build();
  }

  @NonNull
  private Item createThemeItem()
  {
    final Row.Builder builder = new Row.Builder();
    builder.setTitle(getCarContext().getString(R.string.pref_map_style_title));
    builder.addText(getCarContext().getString(ThemeUtils.getThemeMode(getCarContext()).getTitleId()));
    builder.setOnClickListener(
        () -> getScreenManager().push(new ThemeScreen(getCarContext(), getOrganicMapsContext(), getSurfaceRenderer())));
    builder.setBrowsable(true);
    return builder.build();
  }

  @NonNull
  private Item createMapItem()
  {
    final Row.Builder builder = new Row.Builder();
    builder.setTitle(getCarContext().getString(R.string.map));
    builder.setOnClickListener(()
                                   -> getScreenManager().push(new MapSettingsScreen(
                                       getCarContext(), getOrganicMapsContext(), getSurfaceRenderer())));
    builder.setBrowsable(true);
    return builder.build();
  }

  @NonNull
  private Item createDownloadMapsItem()
  {
    final Row.Builder builder = new Row.Builder();
    builder.setTitle(getCarContext().getString(R.string.download_maps));
    builder.setOnClickListener(() -> {
      if (getScreenManager().getTop() == this)
        getOrganicMapsContext().getMapsReadiness().runWhenReady(mOpenMapsViewer);
    });
    builder.setBrowsable(true);
    return builder.build();
  }

  /** The viewer reads the storage, which is filled while the maps are registered. */
  private void openMapsViewer()
  {
    if (getLifecycle().getCurrentState().isAtLeast(Lifecycle.State.STARTED) && getScreenManager().getTop() == this)
      getScreenManager().push(new MapsViewerScreen(getCarContext(), getOrganicMapsContext()));
  }

  @NonNull
  private Item createRoutingOptionsItem()
  {
    final Row.Builder builder = new Row.Builder();
    builder.setTitle(getCarContext().getString(R.string.driving_options_title));
    builder.setOnClickListener(
        ()
            -> getScreenManager().pushForResult(
                new DrivingOptionsScreen(getCarContext(), getOrganicMapsContext(), getSurfaceRenderer()),
                this::setResult));
    builder.setBrowsable(true);
    return builder.build();
  }

  @NonNull
  private Item createHelpItem()
  {
    final Row.Builder builder = new Row.Builder();
    builder.setTitle(getCarContext().getString(R.string.help));
    builder.setOnClickListener(
        () -> getScreenManager().push(new HelpScreen(getCarContext(), getOrganicMapsContext(), getSurfaceRenderer())));
    builder.setBrowsable(true);
    return builder.build();
  }
}
