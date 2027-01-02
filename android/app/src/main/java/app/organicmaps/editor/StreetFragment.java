package app.organicmaps.editor;

import android.text.TextUtils;
import androidx.annotation.NonNull;
import app.organicmaps.R;
import app.organicmaps.base.BaseMwmRecyclerFragment;
import app.organicmaps.dialog.EditTextDialogFragment;
import app.organicmaps.sdk.editor.Editor;
import app.organicmaps.sdk.editor.data.LocalizedStreet;

public class StreetFragment extends BaseMwmRecyclerFragment<StreetAdapter>
{
  @NonNull
  @Override
  protected StreetAdapter createAdapter()
  {
    return new StreetAdapter(this, Editor.nativeGetNearbyStreets(), Editor.nativeGetStreet());
  }

  protected void saveStreet(LocalizedStreet street)
  {
    if (getParentFragment() instanceof EditorHostFragment host)
      host.setStreet(street);
  }

  public EditTextDialogFragment.OnTextSaveListener getSaveStreetListener()
  {
    return text -> saveStreet(new LocalizedStreet(text, ""));
  }

  @NonNull
  public static EditTextDialogFragment.Validator getStreetValidator()
  {
    return (activity, text) ->
    {
      if (TextUtils.isEmpty(text))
        return activity.getString(R.string.empty_street_name_error);
      else
        return null;
    };
  }
}
