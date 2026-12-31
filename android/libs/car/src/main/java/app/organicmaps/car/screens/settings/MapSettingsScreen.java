package app.organicmaps.car.screens.settings;

import androidx.annotation.NonNull;
import androidx.annotation.StringRes;
import androidx.car.app.CarContext;
import androidx.car.app.model.Action;
import androidx.car.app.model.Header;
import androidx.car.app.model.Item;
import androidx.car.app.model.ItemList;
import androidx.car.app.model.ListTemplate;
import androidx.car.app.model.Row;
import androidx.car.app.model.Template;
import androidx.car.app.model.Toggle;
import androidx.car.app.navigation.model.MapWithContentTemplate;
import app.organicmaps.car.R;
import app.organicmaps.car.util.UiHelpers;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.car.renderer.Renderer;
import app.organicmaps.sdk.car.screens.BaseMapScreen;
import app.organicmaps.sdk.util.Config;

/** The map display preferences, the settings list has room only for the default number of rows. */
public class MapSettingsScreen extends BaseMapScreen
{
  private interface PrefsGetter
  {
    boolean get();
  }

  private interface PrefsSetter
  {
    void set(boolean newValue);
  }

  public MapSettingsScreen(@NonNull CarContext carContext, @NonNull OrganicMaps organicMapsContext,
                           @NonNull Renderer surfaceRenderer)
  {
    super(carContext, organicMapsContext, surfaceRenderer);
  }

  @NonNull
  @Override
  protected Template onGetTemplateImpl()
  {
    final MapWithContentTemplate.Builder builder = new MapWithContentTemplate.Builder();
    builder.setMapController(UiHelpers.createMapController(getCarContext(), getSurfaceRenderer(), getLocationHelper()));
    builder.setContentTemplate(createListTemplate());
    return builder.build();
  }

  @NonNull
  private ListTemplate createListTemplate()
  {
    final ItemList.Builder builder = new ItemList.Builder();
    builder.addItem(create3dBuildingsItem());
    builder.addItem(createSharedPrefsToggle(R.string.big_font, Config::isLargeFontsSize, Config::setLargeFontsSize));
    builder.addItem(
        createSharedPrefsToggle(R.string.transliteration_title, Config::isTransliteration, Config::setTransliteration));
    final Header header = new Header.Builder()
                              .setStartHeaderAction(Action.BACK)
                              .setTitle(getCarContext().getString(R.string.map))
                              .build();
    return new ListTemplate.Builder().setHeader(header).setSingleList(builder.build()).build();
  }

  @NonNull
  private Item create3dBuildingsItem()
  {
    final Framework.Params3dMode _3d = new Framework.Params3dMode();
    Framework.nativeGet3dMode(_3d);

    final Toggle.OnCheckedChangeListener listener = (unused) ->
    {
      Framework.nativeSet3dMode(_3d.enabled, !_3d.buildings);
      invalidate();
    };
    final Row.Builder toggle = new Row.Builder();
    toggle.setTitle(getCarContext().getString(R.string.pref_map_3d_buildings_title));
    toggle.setToggle(new Toggle.Builder(listener).setChecked(_3d.buildings).build());
    return toggle.build();
  }

  @NonNull
  private Row createSharedPrefsToggle(@StringRes int titleRes, @NonNull PrefsGetter getter, @NonNull PrefsSetter setter)
  {
    final boolean enabled = getter.get();
    final Toggle.OnCheckedChangeListener listener = (unused) ->
    {
      setter.set(!enabled);
      invalidate();
    };
    final Row.Builder toggle = new Row.Builder();
    toggle.setTitle(getCarContext().getString(titleRes));
    toggle.setToggle(new Toggle.Builder(listener).setChecked(enabled).build());
    return toggle.build();
  }
}
