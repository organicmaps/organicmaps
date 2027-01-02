package app.organicmaps.editor;

import androidx.annotation.NonNull;
import app.organicmaps.base.BaseMwmRecyclerFragment;
import app.organicmaps.sdk.bookmarks.data.Metadata;
import app.organicmaps.sdk.editor.Editor;

public class SelfServiceFragment extends BaseMwmRecyclerFragment<SelfServiceAdapter>
{
  @NonNull
  @Override
  protected SelfServiceAdapter createAdapter()
  {
    return new SelfServiceAdapter(this, Editor.nativeGetMetadata(Metadata.MetadataType.FMD_SELF_SERVICE.toInt()));
  }

  protected void saveSelection(String selection)
  {
    if (getParentFragment() instanceof EditorHostFragment host)
      host.setSelfService(selection);
  }
}
