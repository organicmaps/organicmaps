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
    builder.addItem(createSharedPrefsToggle(R.string.big_font, Config.isLargeFontsSize(), checked -> {
      Config.setLargeFontsSize(checked);
      invalidate();
    }));
    builder.addItem(createSharedPrefsToggle(R.string.transliteration_title, Config.isTransliteration(), checked -> {
      Config.setTransliteration(checked);
      invalidate();
    }));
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

    final Toggle.OnCheckedChangeListener listener = checked ->
    {
      Framework.nativeSet3dMode(_3d.enabled, checked);
      invalidate();
    };
    return createToggle(R.string.pref_map_3d_buildings_title, _3d.buildings, listener);
  }

  @NonNull
  private Row createSharedPrefsToggle(@StringRes int titleRes, boolean checked,
                                      @NonNull Toggle.OnCheckedChangeListener listener)
  {
    return createToggle(titleRes, checked, listener);
  }

  @NonNull
  private Row createToggle(@StringRes int titleRes, boolean checked, @NonNull Toggle.OnCheckedChangeListener listener)
  {
    final Row.Builder toggle = new Row.Builder();
    toggle.setTitle(getCarContext().getString(titleRes));
    toggle.setToggle(new Toggle.Builder(listener).setChecked(checked).build());
    return toggle.build();
  }
}
