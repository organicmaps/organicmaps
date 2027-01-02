package app.organicmaps.settings;

import android.os.Bundle;
import android.text.TextUtils;
import android.view.LayoutInflater;
import android.view.Menu;
import android.view.MenuInflater;
import android.view.MenuItem;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ArrayAdapter;
import android.widget.AutoCompleteTextView;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.Toast;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.core.graphics.Insets;
import androidx.core.view.MenuProvider;
import androidx.core.view.ViewCompat;
import androidx.core.view.WindowInsetsCompat;
import androidx.lifecycle.Lifecycle;
import app.organicmaps.R;
import app.organicmaps.base.BaseMwmFragment;
import app.organicmaps.sdk.bookmarks.data.BookmarkCategory;
import app.organicmaps.sdk.bookmarks.data.BookmarkManager;
import com.google.android.material.checkbox.MaterialCheckBox;
import com.google.android.material.textfield.TextInputLayout;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;

public class StorageProfileEditFragment extends BaseMwmFragment
{
  public static final String ARG_PROFILE_ID = "profile_id";
  public static final String ARG_READ_ONLY = "read_only";

  private EditText mNameInput;
  private MaterialCheckBox mAllFoldersCheckbox;
  private View mFoldersContainer;
  private LinearLayout mFoldersListLayout;
  private EditText mAutoSyncIntervalInput;
  private AutoCompleteTextView mTypeDropdown;
  private View mSftpContainer;
  private TextInputLayout mHostLayout;
  private EditText mHostInput;
  private EditText mPortInput;
  private EditText mUsernameInput;
  private EditText mPasswordInput;
  private EditText mPathInput;

  private final Map<String, MaterialCheckBox> mFolderCheckboxes = new LinkedHashMap<>();

  private StorageProfile.Type mSelectedType = StorageProfile.Type.SFTP;
  private boolean mSyncAllFolders = true;
  private Set<String> mSelectedFolderIds = new HashSet<>();
  private boolean mIsReadOnly = false;
  @Nullable
  private StorageProfile mEditingProfile;
  private com.google.android.material.button.MaterialButton mTestConnectionBtn;

  @Override
  public View onCreateView(@NonNull LayoutInflater inflater, ViewGroup container, Bundle savedInstanceState)
  {
    View root = inflater.inflate(R.layout.fragment_storage_profile_edit, container, false);

    View scrollContainer = root.findViewById(R.id.scroll_container);
    if (scrollContainer != null)
    {
      final int baseStartPadding = scrollContainer.getPaddingStart();
      final int baseTopPadding = scrollContainer.getPaddingTop();
      final int baseEndPadding = scrollContainer.getPaddingEnd();
      final int baseBottomPadding = scrollContainer.getPaddingBottom();
      ViewCompat.setOnApplyWindowInsetsListener(scrollContainer, (v, windowInsets) -> {
        Insets insets = windowInsets.getInsets(WindowInsetsCompat.Type.ime() | WindowInsetsCompat.Type.systemBars());
        v.setPaddingRelative(baseStartPadding + insets.left, baseTopPadding + insets.top, baseEndPadding + insets.right,
                             baseBottomPadding + insets.bottom);
        return windowInsets;
      });
    }

    mNameInput = root.findViewById(R.id.edit_profile_name);
    mAllFoldersCheckbox = root.findViewById(R.id.checkbox_all_folders);
    mFoldersContainer = root.findViewById(R.id.folders_list_container);
    mFoldersListLayout = root.findViewById(R.id.folders_checkboxes_list);
    mAutoSyncIntervalInput = root.findViewById(R.id.edit_auto_sync_interval);
    mTypeDropdown = root.findViewById(R.id.dropdown_storage_type);
    mSftpContainer = root.findViewById(R.id.sftp_fields_container);
    mHostLayout = root.findViewById(R.id.layout_sftp_host);
    mHostInput = root.findViewById(R.id.edit_sftp_host);
    mPortInput = root.findViewById(R.id.edit_sftp_port);
    mUsernameInput = root.findViewById(R.id.edit_sftp_username);
    mPasswordInput = root.findViewById(R.id.edit_sftp_password);
    mPathInput = root.findViewById(R.id.edit_sftp_path);

    Bundle args = getArguments();
    String profileId = args != null ? args.getString(ARG_PROFILE_ID) : null;
    mIsReadOnly = args != null && args.getBoolean(ARG_READ_ONLY, false);
    mEditingProfile = StorageProfilesManager.getInstance().findById(profileId);

    if (mEditingProfile != null)
    {
      mNameInput.setText(mEditingProfile.name);
      mSelectedType = mEditingProfile.type;
      mSyncAllFolders = mEditingProfile.syncAllFolders;
      mSelectedFolderIds = new HashSet<>(mEditingProfile.folderIds);
      mAutoSyncIntervalInput.setText(String.valueOf(mEditingProfile.autoSyncIntervalMinutes));
      mHostInput.setText(mEditingProfile.host);
      mPortInput.setText(String.valueOf(mEditingProfile.port));
      mUsernameInput.setText(mEditingProfile.username);
      mPasswordInput.setText(mEditingProfile.password);
      mPathInput.setText(mEditingProfile.remotePath);
    }
    else
    {
      mSyncAllFolders = true;
      mAutoSyncIntervalInput.setText(String.valueOf(StorageProfile.DEFAULT_AUTO_SYNC_INTERVAL_MINUTES));
      mPortInput.setText("22");
      mPathInput.setText("/");
    }

    setupTypeDropdown();
    setupFoldersSelection();
    updateFieldsForSelectedType(false);

    mTestConnectionBtn = root.findViewById(R.id.btn_test_connection);
    mTestConnectionBtn.setOnClickListener(v -> testCurrentConnection());

    if (mIsReadOnly)
    {
      TextInputLayout typeLayout = root.findViewById(R.id.layout_storage_type);
      typeLayout.setEnabled(false);
      typeLayout.setEndIconMode(TextInputLayout.END_ICON_NONE);

      mNameInput.setEnabled(false);
      mAllFoldersCheckbox.setEnabled(false);
      for (MaterialCheckBox cb : mFolderCheckboxes.values())
        cb.setEnabled(false);

      mAutoSyncIntervalInput.setEnabled(false);
      mTypeDropdown.setEnabled(false);
      mTypeDropdown.setAdapter(null);
      mHostInput.setEnabled(false);
      mPortInput.setEnabled(false);
      mUsernameInput.setEnabled(false);
      mPasswordInput.setEnabled(false);
      mPathInput.setEnabled(false);

      TextInputLayout passwordLayout = root.findViewById(R.id.layout_sftp_password);
      passwordLayout.setEnabled(false);
      passwordLayout.setEndIconMode(TextInputLayout.END_ICON_NONE);
    }

    return root;
  }

  private void setupTypeDropdown()
  {
    StorageProfile.Type[] types = StorageProfile.Type.values();
    List<String> typeNames = new ArrayList<>(types.length);
    for (StorageProfile.Type type : types)
      typeNames.add(getString(type.titleRes));

    ArrayAdapter<String> adapter =
        new ArrayAdapter<>(requireContext(), android.R.layout.simple_dropdown_item_1line, typeNames);
    mTypeDropdown.setAdapter(adapter);
    mTypeDropdown.setText(getString(mSelectedType.titleRes), false);

    if (!mIsReadOnly)
    {
      mTypeDropdown.setOnItemClickListener((parent, view, position, id) -> {
        mSelectedType = types[position];
        updateFieldsForSelectedType(true);
      });
    }
  }

  private void setupFoldersSelection()
  {
    mAllFoldersCheckbox.setChecked(mSyncAllFolders);
    mFoldersContainer.setVisibility(mSyncAllFolders ? View.GONE : View.VISIBLE);

    mFoldersListLayout.removeAllViews();
    mFolderCheckboxes.clear();

    if (mIsReadOnly)
    {
      if (mSyncAllFolders)
      {
        mAllFoldersCheckbox.setVisibility(View.VISIBLE);
      }
      else
      {
        mAllFoldersCheckbox.setVisibility(View.GONE);
      }
    }

    android.content.res.ColorStateList baseTint =
        androidx.core.widget.CompoundButtonCompat.getButtonTintList(mAllFoldersCheckbox);

    for (BookmarkCategory category : BookmarkManager.INSTANCE.getCategories())
    {
      String catSyncId = BookmarkManager.INSTANCE.getCategorySyncId(category.getId());
      if (catSyncId.isEmpty())
        continue;

      boolean isSelected = mSelectedFolderIds.contains(catSyncId);

      if (mIsReadOnly)
      {
        if (!isSelected)
          continue;

        android.widget.TextView folderItem = new android.widget.TextView(requireContext());
        folderItem.setText("• " + category.getName());
        folderItem.setTextAppearance(android.R.style.TextAppearance_Widget_EditText);
        folderItem.setTextColor(mAllFoldersCheckbox.getTextColors());
        int padVertical = (int) (4 * getResources().getDisplayMetrics().density);
        folderItem.setPadding(0, padVertical, 0, padVertical);

        mFoldersListLayout.addView(folderItem);
      }
      else
      {
        MaterialCheckBox checkBox = new MaterialCheckBox(requireContext());
        checkBox.setUseMaterialThemeColors(false);
        checkBox.setText(category.getName());
        checkBox.setTextColor(mAllFoldersCheckbox.getTextColors());
        androidx.core.widget.CompoundButtonCompat.setButtonTintList(checkBox, baseTint);
        checkBox.setChecked(isSelected);

        checkBox.setOnCheckedChangeListener((buttonView, isChecked) -> {
          if (isChecked)
            mSelectedFolderIds.add(catSyncId);
          else
            mSelectedFolderIds.remove(catSyncId);
        });

        mFolderCheckboxes.put(catSyncId, checkBox);
        mFoldersListLayout.addView(checkBox);
      }
    }

    if (!mIsReadOnly)
    {
      mAllFoldersCheckbox.setOnCheckedChangeListener((buttonView, isChecked) -> {
        mSyncAllFolders = isChecked;
        mFoldersContainer.setVisibility(isChecked ? View.GONE : View.VISIBLE);
      });
    }
  }

  private void updateFieldsForSelectedType(boolean adjustDefaultPort)
  {
    boolean isSupported = (mSelectedType == StorageProfile.Type.SFTP || mSelectedType == StorageProfile.Type.WEBDAV);
    mSftpContainer.setVisibility(isSupported ? View.VISIBLE : View.GONE);

    if (mSelectedType == StorageProfile.Type.WEBDAV)
    {
      mHostLayout.setHint(getString(R.string.storage_server_url));
      if (adjustDefaultPort)
      {
        String currentPort = mPortInput.getText().toString().trim();
        if (TextUtils.isEmpty(currentPort) || "22".equals(currentPort))
          mPortInput.setText("443");
      }
    }
    else
    {
      mHostLayout.setHint(getString(R.string.storage_host));
      if (adjustDefaultPort)
      {
        String currentPort = mPortInput.getText().toString().trim();
        if (TextUtils.isEmpty(currentPort) || "443".equals(currentPort) || "80".equals(currentPort))
          mPortInput.setText("22");
      }
    }
  }

  private int getDefaultPortForSelectedType()
  {
    return mSelectedType == StorageProfile.Type.WEBDAV ? 443 : 22;
  }

  private void testCurrentConnection()
  {
    String host = mHostInput.getText().toString().trim();
    if (TextUtils.isEmpty(host))
    {
      mHostInput.setError(getString(R.string.storage_error_host_required));
      return;
    }

    StorageProfile tempProfile = new StorageProfile(mNameInput.getText().toString().trim(), mSelectedType, true);
    tempProfile.host = host;
    tempProfile.port = parsePort();
    tempProfile.username = mUsernameInput.getText().toString().trim();
    tempProfile.password = mPasswordInput.getText().toString();
    String path = mPathInput.getText().toString().trim();
    tempProfile.remotePath = TextUtils.isEmpty(path) ? "/" : path;

    mTestConnectionBtn.setEnabled(false);
    mTestConnectionBtn.setText(R.string.storage_testing_connection);

    StorageProfilesManager.getInstance().testConnection(tempProfile, (success, isReadOnly, errorMessage) -> {
      if (!isAdded())
        return;

      mTestConnectionBtn.setEnabled(true);
      mTestConnectionBtn.setText(R.string.storage_test_connection);

      showTestConnectionResultDialog(success, isReadOnly, errorMessage);
    });
  }

  private void showTestConnectionResultDialog(boolean success, boolean isReadOnly, @NonNull String errorMessage)
  {
    int titleRes = success ? R.string.storage_connection_success_title : R.string.storage_connection_failed_title;
    String message = success ? getString(isReadOnly ? R.string.storage_connection_success_ro
                                                    : R.string.storage_connection_success_rw)
                             : errorMessage;

    new com.google.android.material.dialog.MaterialAlertDialogBuilder(requireContext(), R.style.MwmTheme_AlertDialog)
        .setTitle(titleRes)
        .setMessage(message)
        .setPositiveButton(R.string.ok, null)
        .show();
  }

  @Override
  public void onViewCreated(@NonNull View view, @Nullable Bundle savedInstanceState)
  {
    super.onViewCreated(view, savedInstanceState);

    if (mIsReadOnly)
      return;

    requireActivity().addMenuProvider(new MenuProvider() {
      @Override
      public void onCreateMenu(@NonNull Menu menu, @NonNull MenuInflater menuInflater)
      {
        MenuItem saveItem = menu.add(Menu.NONE, R.id.action_save_profile, Menu.NONE, R.string.save);
        saveItem.setShowAsAction(MenuItem.SHOW_AS_ACTION_ALWAYS);
      }

      @Override
      public boolean onMenuItemSelected(@NonNull MenuItem menuItem)
      {
        if (menuItem.getItemId() == R.id.action_save_profile)
        {
          saveAndClose();
          return true;
        }
        return false;
      }
    }, getViewLifecycleOwner(), Lifecycle.State.RESUMED);
  }

  private int parsePort()
  {
    int defaultPort = getDefaultPortForSelectedType();
    try
    {
      int port = Integer.parseInt(mPortInput.getText().toString().trim());
      return (port > 0 && port <= 65535) ? port : defaultPort;
    }
    catch (NumberFormatException e)
    {
      return defaultPort;
    }
  }

  private void saveAndClose()
  {
    if (!mSyncAllFolders && mSelectedFolderIds.isEmpty())
    {
      Toast.makeText(requireContext(), R.string.storage_error_no_folders_selected, Toast.LENGTH_LONG).show();
      return;
    }

    String host = mHostInput.getText().toString().trim();
    if (TextUtils.isEmpty(host))
    {
      mHostInput.setError(getString(R.string.storage_error_host_required));
      mHostInput.requestFocus();
      return;
    }

    int autoSyncInterval;
    try
    {
      autoSyncInterval = Integer.parseInt(mAutoSyncIntervalInput.getText().toString().trim());
    }
    catch (NumberFormatException e)
    {
      autoSyncInterval = -1;
    }

    if (autoSyncInterval < StorageProfile.MIN_AUTO_SYNC_INTERVAL_MINUTES
        || autoSyncInterval > StorageProfile.MAX_AUTO_SYNC_INTERVAL_MINUTES)
    {
      mAutoSyncIntervalInput.setError(getString(R.string.storage_error_invalid_sync_interval));
      mAutoSyncIntervalInput.requestFocus();
      return;
    }

    String name = mNameInput.getText().toString().trim();
    if (TextUtils.isEmpty(name))
      name = "Server #" + (StorageProfilesManager.getInstance().getProfiles().size() + 1);

    StorageProfile profile =
        (mEditingProfile != null) ? mEditingProfile : new StorageProfile(name, mSelectedType, true);

    profile.name = name;
    profile.type = mSelectedType;
    profile.autoSyncIntervalMinutes = autoSyncInterval;
    profile.syncAllFolders = mSyncAllFolders;
    profile.folderIds.clear();
    if (!mSyncAllFolders)
      profile.folderIds.addAll(mSelectedFolderIds);

    profile.host = host;
    profile.port = parsePort();
    profile.username = mUsernameInput.getText().toString().trim();
    profile.password = mPasswordInput.getText().toString();
    String path = mPathInput.getText().toString().trim();
    profile.remotePath = TextUtils.isEmpty(path) ? "/" : path;

    StorageProfilesManager.getInstance().save(profile);
    requireActivity().getOnBackPressedDispatcher().onBackPressed();
  }
}
