package app.organicmaps.maplayer;

import static org.junit.Assert.assertEquals;

import app.organicmaps.R;
import org.junit.Test;

public class LayersButtonTest
{
  @Test
  public void defaultIconWhenNoModeLayerIsActive()
  {
    assertEquals(R.drawable.ic_layers, LayersButton.resolveIconRes(false, false));
  }

  @Test
  public void subwayIconWhenSubwayIsEnabled()
  {
    assertEquals(R.drawable.ic_layers_subway_active, LayersButton.resolveIconRes(true, false));
  }

  @Test
  public void isolinesIconWhenIsolinesOrOutdoorIsEnabled()
  {
    assertEquals(R.drawable.ic_layers_isolines_active, LayersButton.resolveIconRes(false, true));
  }

  @Test
  public void subwayTakesPrecedenceOverIsolines()
  {
    assertEquals(R.drawable.ic_layers_subway_active, LayersButton.resolveIconRes(true, true));
  }
}
