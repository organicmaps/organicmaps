package app.organicmaps.editor;

import android.content.Context;
import android.os.Bundle;
import android.text.InputType;
import android.text.TextUtils;
import android.text.method.LinkMovementMethod;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ImageView;
import android.widget.TextView;
import androidx.annotation.CallSuper;
import androidx.annotation.DrawableRes;
import androidx.annotation.IdRes;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.StringRes;
import androidx.annotation.VisibleForTesting;
import androidx.appcompat.widget.SwitchCompat;
import androidx.recyclerview.widget.LinearLayoutManager;
import androidx.recyclerview.widget.RecyclerView;
import app.organicmaps.R;
import app.organicmaps.base.BaseMwmFragment;
import app.organicmaps.dialog.EditTextDialogFragment;
import app.organicmaps.editor.data.TimeFormatUtils;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.bookmarks.data.Metadata;
import app.organicmaps.sdk.editor.Editor;
import app.organicmaps.sdk.editor.OpeningHours;
import app.organicmaps.sdk.editor.data.LocalizedName;
import app.organicmaps.sdk.editor.data.LocalizedStreet;
import app.organicmaps.sdk.editor.data.Timetable;
import app.organicmaps.sdk.util.StringUtils;
import app.organicmaps.sdk.util.Utils;
import app.organicmaps.util.Graphics;
import app.organicmaps.util.InputUtils;
import app.organicmaps.util.UiUtils;
import com.google.android.material.dialog.MaterialAlertDialogBuilder;
import com.google.android.material.textfield.TextInputEditText;
import com.google.android.material.textfield.TextInputLayout;
import java.util.EnumMap;
import java.util.HashMap;
import java.util.Map;

public class EditorFragment extends BaseMwmFragment implements View.OnClickListener
{
  final static String LAST_INDEX_OF_NAMES_ARRAY = "LastIndexOfNamesArray";
  private final static String STATE_HOUSE_NUMBER = "HouseNumber";
  private final static String STATE_DESCRIPTION = "Description";
  private final static String STATE_ADDITIONAL_NAMES_SHOWN = "AdditionalNamesShown";
  private final static int INPUT_TYPE_URI =
      InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE | InputType.TYPE_TEXT_VARIATION_URI;

  private TextView mCategory;
  private View mCardName;
  private View mCardAddress;
  private View mCardDetails;
  private View mCardSocialMedia;
  private View mCardBuilding;

  private RecyclerView mNamesView;

  private final RecyclerView.AdapterDataObserver mNamesObserver = new RecyclerView.AdapterDataObserver() {
    @Override
    public void onChanged()
    {
      refreshNamesCaption();
    }

    @Override
    public void onItemRangeChanged(int positionStart, int itemCount)
    {
      refreshNamesCaption();
    }

    @Override
    public void onItemRangeInserted(int positionStart, int itemCount)
    {
      refreshNamesCaption();
    }

    @Override
    public void onItemRangeRemoved(int positionStart, int itemCount)
    {
      refreshNamesCaption();
    }

    @Override
    public void onItemRangeMoved(int fromPosition, int toPosition, int itemCount)
    {
      refreshNamesCaption();
    }
  };

  private MultilanguageAdapter mNamesAdapter;
  private TextView mNamesCaption;
  private TextView mAddLanguage;
  private TextView mMoreLanguages;

  private TextView mStreet;
  private TextInputEditText mHouseNumber;

  // Define Metadata entries, that have more tricky logic, separately.
  private PhoneListAdapter mPhonesAdapter;
  private RecyclerView mPhonesRecycler;

  private TextView mCuisine;
  private SwitchCompat mWifi;
  private TextView mSelfService;
  private SwitchCompat mOutdoorSeating;

  private final Map<Metadata.MetadataType, TextInputEditText> mMetadata = new EnumMap<>(Metadata.MetadataType.class);

  private TextInputLayout mInputHouseNumber;

  private View mEmptyOpeningHours;
  private TextView mOpeningHours;
  private View mEditOpeningHours;
  private TextInputEditText mDescription;
  private final Map<Metadata.MetadataType, View> mDetailsBlocks = new HashMap<>();
  private final Map<Metadata.MetadataType, View> mSocialMediaBlocks = new HashMap<>();
  private TextView mReset;

  private EditorHostFragment mParent;

  @Override
  public void onCreate(@Nullable Bundle savedInstanceState)
  {
    super.onCreate(savedInstanceState);
    final EditTextDialogFragment dialog =
        (EditTextDialogFragment) getChildFragmentManager().findFragmentByTag(EditTextDialogFragment.TAG);
    if (dialog != null)
      initPlaceDoesntExistDialog(dialog);
  }

  @Nullable
  @Override
  public View onCreateView(LayoutInflater inflater, @Nullable ViewGroup container, @Nullable Bundle savedInstanceState)
  {
    return inflater.inflate(R.layout.fragment_editor, container, false);
  }

  @CallSuper
  @Override
  public void onViewCreated(@NonNull View view, @Nullable Bundle savedInstanceState)
  {
    mParent = (EditorHostFragment) getParentFragment();

    initViews(view);

    mCategory.setText(Utils.getLocalizedFeatureType(requireContext(), Editor.nativeGetCategory()));
    final LocalizedStreet street = Editor.nativeGetStreet();
    mStreet.setText(street.defaultName);

    mHouseNumber.setText(Editor.nativeGetHouseNumber());
    mHouseNumber.addTextChangedListener(new StringUtils.SimpleTextWatcher() {
      @Override
      public void onTextChanged(CharSequence s, int start, int before, int count)
      {
        final boolean isValid = isHouseNumberUnchangedOrValid(s.toString());
        UiUtils.setInputError(mInputHouseNumber, isValid ? 0 : R.string.error_enter_correct_house_number);
      }
    });

    setupPhoneRecyclerView(view.getContext());

    mCuisine.setText(Editor.nativeGetFormattedCuisine());
    String selfServiceMetadata = Editor.nativeGetMetadata(Metadata.MetadataType.FMD_SELF_SERVICE.toInt());
    mSelfService.setText(Utils.getTagValueLocalized(view.getContext(), "self_service", selfServiceMetadata));
    mWifi.setChecked(Editor.nativeHasWifi());
    // TODO Reimplement this to avoid https://github.com/organicmaps/organicmaps/issues/9049
    // mOutdoorSeating.setChecked(Editor.nativeGetSwitchInput(Metadata.MetadataType.FMD_OUTDOOR_SEATING.toInt(),"yes"));
    refreshOpeningTime();
    refreshEditableFields();
    refreshResetButton();
  }

  private void setupPhoneRecyclerView(@NonNull Context context)
  {
    mPhonesAdapter = new PhoneListAdapter(Editor.nativeGetPhone());
    mPhonesAdapter.setHasStableIds(false);
    LinearLayoutManager manager = new LinearLayoutManager(context);
    mPhonesRecycler.setLayoutManager(manager);
    mPhonesRecycler.setAdapter(mPhonesAdapter);
  }

  @Override
  public void onSaveInstanceState(@NonNull Bundle outState)
  {
    super.onSaveInstanceState(outState);
    outState.putString(STATE_HOUSE_NUMBER, mHouseNumber.getText().toString());
    outState.putString(STATE_DESCRIPTION, mDescription.getText().toString());
    for (var e : mMetadata.entrySet())
      outState.putString(e.getKey().name(), e.getValue().getText().toString());
    outState.putBoolean(STATE_ADDITIONAL_NAMES_SHOWN, mNamesAdapter.areAdditionalLanguagesShown());
  }

  @Override
  public void onViewStateRestored(@Nullable Bundle savedInstanceState)
  {
    // All inputs share R.id.input, so the restored view state must be overwritten.
    super.onViewStateRestored(savedInstanceState);
    if (savedInstanceState == null)
      return;

    mHouseNumber.setText(savedInstanceState.getString(STATE_HOUSE_NUMBER));
    mDescription.setText(savedInstanceState.getString(STATE_DESCRIPTION));
    for (var e : mMetadata.entrySet())
      e.getValue().setText(savedInstanceState.getString(e.getKey().name()));
    // Don't collapse the names expanded for a newly added language.
    if (savedInstanceState.getBoolean(STATE_ADDITIONAL_NAMES_SHOWN))
      showAdditionalNames(true);
  }

  boolean setEdits()
  {
    if (!validateFields())
      return false;

    Editor.nativeSetHouseNumber(mHouseNumber.getText().toString());
    Editor.nativeSetHasWifi(mWifi.isChecked());
    Editor.nativeSetNames(mParent.getNamesAsArray());
    Editor.nativeSetPhone(mPhonesAdapter.getPhoneList());

    // TODO Reimplement this to avoid https://github.com/organicmaps/organicmaps/issues/9049
    // Editor.nativeSetSwitchInput(Metadata.MetadataType.FMD_OUTDOOR_SEATING.toInt(), mOutdoorSeating.isChecked(),
    // "yes", "no");

    for (var e : mMetadata.entrySet())
    {
      final int id = e.getKey().toInt();
      final String value = e.getValue().getText().toString();
      if (!value.equals(Editor.nativeGetMetadata(id)))
        Editor.nativeSetMetadata(id, value);
    }

    return true;
  }

  @NonNull
  protected String getDescription()
  {
    return mDescription.getText().toString().trim();
  }

  private boolean validateFields()
  {
    if (!isHouseNumberUnchangedOrValid(mHouseNumber.getText().toString()))
    {
      mHouseNumber.requestFocus();
      InputUtils.showKeyboard(mHouseNumber);
      return false;
    }

    // Validate phones
    int invalidPhoneIdx = mPhonesAdapter.findInvalidPhone();
    if (invalidPhoneIdx != -1)
    {
      mPhonesRecycler.scrollToPosition(invalidPhoneIdx);
      mPhonesRecycler.post(() -> {
        final var holder = mPhonesRecycler.findViewHolderForAdapterPosition(invalidPhoneIdx);
        if (holder == null)
          return;
        final View input = holder.itemView.findViewById(R.id.input);
        input.requestFocus();
        InputUtils.showKeyboard(input);
      });
      return false;
    }

    for (var e : mMetadata.entrySet())
    {
      final TextInputEditText edit = e.getValue();
      if (!isUnchangedOrValid(e.getKey().toInt(), edit.getText().toString()))
      {
        edit.requestFocus();
        InputUtils.showKeyboard(edit);
        return false;
      }
    }

    return validateNames();
  }

  private static boolean isUnchangedOrValid(int id, @NonNull String value)
  {
    return value.equals(Editor.nativeGetMetadata(id)) || Editor.nativeIsMetadataValid(id, value);
  }

  private static boolean isHouseNumberUnchangedOrValid(@NonNull String houseNumber)
  {
    return houseNumber.equals(Editor.nativeGetHouseNumber()) || Editor.nativeIsHouseValid(houseNumber);
  }

  @VisibleForTesting
  interface NameValidator {
    boolean isNameValid(String name);
  }

  @VisibleForTesting
  static boolean validateNames(@NonNull MultilanguageAdapter adapter, @NonNull RecyclerView namesView,
                               @NonNull NameValidator validator)
  {
    for (int pos = 0; pos < adapter.getItemCount(); pos++)
    {
      LocalizedName localizedName = adapter.getNameAtPos(pos);
      if (validator.isNameValid(localizedName.name))
        continue;

      namesView.scrollToPosition(pos);
      // The row may not be attached until scrollToPosition() takes effect on the next layout.
      final int invalidPos = pos;
      if (!focusNameInput(namesView, invalidPos))
        UiUtils.waitLayout(namesView, () -> focusNameInput(namesView, invalidPos));

      return false;
    }

    return true;
  }

  private static boolean focusNameInput(@NonNull RecyclerView namesView, int pos)
  {
    final MultilanguageAdapter.Holder holder =
        (MultilanguageAdapter.Holder) namesView.findViewHolderForAdapterPosition(pos);
    if (holder == null)
      return false;

    holder.input.requestFocus();
    InputUtils.showKeyboard(holder.input);
    return true;
  }

  private boolean validateNames()
  {
    return validateNames(mNamesAdapter, mNamesView, Editor::nativeIsNameValid);
  }

  private void refreshEditableFields()
  {
    UiUtils.showIf(Editor.nativeIsNameEditable(), mCardName);
    UiUtils.showIf(Editor.nativeIsAddressEditable(), mCardAddress);
    UiUtils.showIf(Editor.nativeIsBuilding() && !Editor.nativeIsPointType(), mCardBuilding);

    final int[] editableDetails = Editor.nativeGetEditableProperties();

    setCardVisibility(mCardDetails, mDetailsBlocks, editableDetails);
    setCardVisibility(mCardSocialMedia, mSocialMediaBlocks, editableDetails);
  }

  private void setCardVisibility(View card, Map<Metadata.MetadataType, View> blocks, int[] editableDetails)
  {
    for (var e : blocks.entrySet())
      UiUtils.hide(e.getValue());

    boolean anyBlockElement = false;
    for (int type : editableDetails)
    {
      final View blockElement = blocks.get(Metadata.MetadataType.fromInt(type));
      if (blockElement == null)
        continue;

      anyBlockElement = true;
      UiUtils.show(blockElement);
    }
    UiUtils.showIf(anyBlockElement, card);
  }

  private void refreshOpeningTime()
  {
    final String openingHours = Editor.nativeGetOpeningHours();
    if (TextUtils.isEmpty(openingHours) || !OpeningHours.nativeIsTimetableStringValid(openingHours))
    {
      UiUtils.show(mEmptyOpeningHours);
      UiUtils.hide(mOpeningHours, mEditOpeningHours);
    }
    else
    {
      final Timetable[] timetables = OpeningHours.nativeTimetablesFromString(openingHours);
      String content = timetables == null ? openingHours
                                          : TimeFormatUtils.formatTimetables(getResources(), openingHours, timetables);
      UiUtils.hide(mEmptyOpeningHours);
      UiUtils.setTextAndShow(mOpeningHours, content);
      UiUtils.show(mEditOpeningHours);
    }
  }

  private void initNamesView(final View view)
  {
    mNamesCaption = view.findViewById(R.id.show_additional_names);
    mNamesCaption.setOnClickListener(this);

    mAddLanguage = view.findViewById(R.id.add_langs);
    mAddLanguage.setOnClickListener(this);

    mMoreLanguages = view.findViewById(R.id.more_names);
    mMoreLanguages.setOnClickListener(this);

    mNamesView = view.findViewById(R.id.recycler);
    mNamesView.setNestedScrollingEnabled(false);
    mNamesView.setLayoutManager(new LinearLayoutManager(requireActivity()));
    mNamesAdapter = new MultilanguageAdapter(mParent);
    mNamesView.setAdapter(mNamesAdapter);
    mNamesAdapter.registerAdapterDataObserver(mNamesObserver);

    final Bundle args = getArguments();
    if (args == null || !args.containsKey(LAST_INDEX_OF_NAMES_ARRAY))
    {
      showAdditionalNames(false);
      return;
    }
    final int position = args.getInt(LAST_INDEX_OF_NAMES_ARRAY);
    args.remove(LAST_INDEX_OF_NAMES_ARRAY);
    showAdditionalNames(true);
    UiUtils.waitLayout(mNamesView, () -> {
      LinearLayoutManager lm = (LinearLayoutManager) mNamesView.getLayoutManager();

      View nameItem = lm.findViewByPosition(position);

      int cvNameTop = mCardName.getTop();
      int nameItemTop = nameItem.getTop();

      view.scrollTo(0, cvNameTop + nameItemTop);

      // TODO(mgsergio): Uncomment if focus and keyboard are required.
      // TODO(mgsergio): Keyboard doesn't want to hide. Only pressing back button works.
      // View nameItemInput = nameItem.findViewById(R.id.input);
      // nameItemInput.requestFocus();
      // InputUtils.showKeyboard(nameItemInput);
    });
  }

  private View initBlock(View view, Metadata.MetadataType type, @IdRes int idBlock, @DrawableRes int idIcon,
                         @StringRes int hint, @StringRes int error, int inputType)
  {
    return initBlock(view, type, idBlock, idIcon, getString(hint), error == 0 ? null : getString(error), inputType);
  }

  private View initBlock(View view, Metadata.MetadataType type, @IdRes int idBlock, @DrawableRes int idIcon,
                         @NonNull String hint, @Nullable String error, int inputType)
  {
    final View block = view.findViewById(idBlock);
    final TextInputEditText edit = findInputAndInitBlock(block, idIcon, hint);
    // setInputType() adds a digits key listener that would strip pasted separators such as ';'.
    if ((inputType & InputType.TYPE_MASK_CLASS) == InputType.TYPE_CLASS_NUMBER)
      edit.setRawInputType(inputType);
    else if (inputType != 0)
      edit.setInputType(inputType);

    final int id = type.toInt();
    edit.setText(Editor.nativeGetMetadata(id));
    if (error != null)
    {
      final TextInputLayout input = block.findViewById(R.id.custom_input);
      edit.addTextChangedListener(new StringUtils.SimpleTextWatcher() {
        @Override
        public void onTextChanged(CharSequence s, int start, int before, int count)
        {
          UiUtils.setInputError(input, isUnchangedOrValid(id, s.toString()) ? null : error);
        }
      });
    }
    mMetadata.put(type, edit);
    return block;
  }

  private void initViews(View view)
  {
    final View categoryBlock = view.findViewById(R.id.category);
    // TODO show icon and fill it when core will implement that
    UiUtils.hide(categoryBlock.findViewById(R.id.icon));
    mCategory = categoryBlock.findViewById(R.id.name);
    mCardName = view.findViewById(R.id.cv__name);
    mCardAddress = view.findViewById(R.id.cv__address);
    mCardDetails = view.findViewById(R.id.cv__details);
    mCardSocialMedia = view.findViewById(R.id.cv__social_media);
    mCardBuilding = view.findViewById(R.id.cv__building);
    initNamesView(view);

    // Address
    view.findViewById(R.id.block_street).setOnClickListener(this);
    mStreet = view.findViewById(R.id.street);
    View blockHouseNumber = view.findViewById(R.id.block_building);
    mHouseNumber = findInputAndInitBlock(blockHouseNumber, R.drawable.ic_building, R.string.house_number);
    mInputHouseNumber = blockHouseNumber.findViewById(R.id.custom_input);

    initBlock(view, Metadata.MetadataType.FMD_POSTCODE, R.id.block_zipcode, R.drawable.ic_address,
              R.string.editor_zip_code, R.string.error_enter_correct_zip_code, 0);

    // Details
    final int maxBuildingLevels = Editor.nativeGetMaxEditableBuildingLevels();
    initBlock(view, Metadata.MetadataType.FMD_BUILDING_LEVELS, R.id.block_levels, R.drawable.ic_floor,
              getString(R.string.editor_storey_number, maxBuildingLevels),
              getString(R.string.error_enter_correct_storey_number, maxBuildingLevels), InputType.TYPE_CLASS_NUMBER);
    View blockPhone = view.findViewById(R.id.block_phone);
    mPhonesRecycler = blockPhone.findViewById(R.id.edit_phones_recycler);

    View websiteBlock = initBlock(view, Metadata.MetadataType.FMD_WEBSITE, R.id.block_website, R.drawable.ic_website,
                                  R.string.website, R.string.error_enter_correct_web, INPUT_TYPE_URI);
    View websiteMenuBlock =
        initBlock(view, Metadata.MetadataType.FMD_WEBSITE_MENU, R.id.block_website_menu, R.drawable.ic_website_menu,
                  R.string.website_menu, R.string.error_enter_correct_web, INPUT_TYPE_URI);
    View emailBlock = initBlock(
        view, Metadata.MetadataType.FMD_EMAIL, R.id.block_email, R.drawable.ic_email, R.string.email,
        R.string.error_enter_correct_email,
        InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE | InputType.TYPE_TEXT_VARIATION_EMAIL_ADDRESS);
    View levelBlock =
        initBlock(view, Metadata.MetadataType.FMD_LEVEL, R.id.block_level, R.drawable.ic_level_white,
                  R.string.editor_level, R.string.error_enter_correct_level,
                  InputType.TYPE_CLASS_NUMBER | InputType.TYPE_NUMBER_FLAG_SIGNED | InputType.TYPE_NUMBER_FLAG_DECIMAL);
    View facebookContactBlock =
        initBlock(view, Metadata.MetadataType.FMD_CONTACT_FACEBOOK, R.id.block_facebook, R.drawable.ic_facebook_white,
                  R.string.facebook, R.string.error_enter_correct_facebook_page, INPUT_TYPE_URI);
    View instagramContactBlock = initBlock(view, Metadata.MetadataType.FMD_CONTACT_INSTAGRAM, R.id.block_instagram,
                                           R.drawable.ic_instagram_white, R.string.instagram,
                                           R.string.error_enter_correct_instagram_page, INPUT_TYPE_URI);
    View twitterContactBlock =
        initBlock(view, Metadata.MetadataType.FMD_CONTACT_TWITTER, R.id.block_twitter, R.drawable.ic_twitterx_white,
                  R.string.twitter, R.string.error_enter_correct_twitter_page, INPUT_TYPE_URI);
    View vkContactBlock = initBlock(view, Metadata.MetadataType.FMD_CONTACT_VK, R.id.block_vk, R.drawable.ic_vk_white,
                                    R.string.vk, R.string.error_enter_correct_vk_page, INPUT_TYPE_URI);
    View lineContactBlock =
        initBlock(view, Metadata.MetadataType.FMD_CONTACT_LINE, R.id.block_line, R.drawable.ic_line_white,
                  R.string.line, R.string.error_enter_correct_line_page, INPUT_TYPE_URI);
    View operatorBlock = initBlock(view, Metadata.MetadataType.FMD_OPERATOR, R.id.block_operator,
                                   R.drawable.ic_operator, R.string.editor_operator, 0, 0);

    View blockCuisine = view.findViewById(R.id.block_cuisine);
    blockCuisine.setOnClickListener(this);
    mCuisine = view.findViewById(R.id.cuisine);

    View blockWifi = view.findViewById(R.id.block_wifi);
    mWifi = view.findViewById(R.id.sw__wifi);
    blockWifi.setOnClickListener(this);

    View blockSelfService = view.findViewById(R.id.block_self_service);
    blockSelfService.setOnClickListener(this);
    mSelfService = view.findViewById(R.id.self_service);

    View blockOutdoorSeating = view.findViewById(R.id.block_outdoor_seating);
    mOutdoorSeating = view.findViewById(R.id.sw__outdoor_seating);
    blockOutdoorSeating.setOnClickListener(this);
    View blockOpeningHours = view.findViewById(R.id.block_opening_hours);
    mEditOpeningHours = blockOpeningHours.findViewById(R.id.edit_opening_hours);
    mEditOpeningHours.setOnClickListener(this);
    mEmptyOpeningHours = blockOpeningHours.findViewById(R.id.empty_opening_hours);
    mEmptyOpeningHours.setOnClickListener(this);
    mOpeningHours = blockOpeningHours.findViewById(R.id.opening_hours);
    mOpeningHours.setOnClickListener(this);
    final View cardMore = view.findViewById(R.id.cv__more);
    mDescription = findInput(cardMore);
    TextView osmInfo = view.findViewById(R.id.osm_info);
    osmInfo.setMovementMethod(LinkMovementMethod.getInstance());
    mReset = view.findViewById(R.id.reset);
    mReset.setOnClickListener(this);

    mDetailsBlocks.put(Metadata.MetadataType.FMD_OPEN_HOURS, blockOpeningHours);
    mDetailsBlocks.put(Metadata.MetadataType.FMD_PHONE_NUMBER, blockPhone);
    mDetailsBlocks.put(Metadata.MetadataType.FMD_CUISINE, blockCuisine);
    mDetailsBlocks.put(Metadata.MetadataType.FMD_INTERNET, blockWifi);
    mDetailsBlocks.put(Metadata.MetadataType.FMD_SELF_SERVICE, blockSelfService);
    // TODO Reimplement this to avoid https://github.com/organicmaps/organicmaps/issues/9049
    UiUtils.hide(blockOutdoorSeating);
    // mDetailsBlocks.put(Metadata.MetadataType.FMD_OUTDOOR_SEATING, blockOutdoorSeating);
    mDetailsBlocks.put(Metadata.MetadataType.FMD_WEBSITE, websiteBlock);
    mDetailsBlocks.put(Metadata.MetadataType.FMD_WEBSITE_MENU, websiteMenuBlock);
    mDetailsBlocks.put(Metadata.MetadataType.FMD_EMAIL, emailBlock);
    mDetailsBlocks.put(Metadata.MetadataType.FMD_LEVEL, levelBlock);
    mDetailsBlocks.put(Metadata.MetadataType.FMD_OPERATOR, operatorBlock);

    mSocialMediaBlocks.put(Metadata.MetadataType.FMD_CONTACT_FACEBOOK, facebookContactBlock);
    mSocialMediaBlocks.put(Metadata.MetadataType.FMD_CONTACT_INSTAGRAM, instagramContactBlock);
    mSocialMediaBlocks.put(Metadata.MetadataType.FMD_CONTACT_TWITTER, twitterContactBlock);
    mSocialMediaBlocks.put(Metadata.MetadataType.FMD_CONTACT_VK, vkContactBlock);
    mSocialMediaBlocks.put(Metadata.MetadataType.FMD_CONTACT_LINE, lineContactBlock);
  }

  private static TextInputEditText findInput(View blockWithInput)
  {
    return blockWithInput.findViewById(R.id.input);
  }

  private TextInputEditText findInputAndInitBlock(View blockWithInput, @DrawableRes int icon, @StringRes int hint)
  {
    return findInputAndInitBlock(blockWithInput, icon, getString(hint));
  }

  private static TextInputEditText findInputAndInitBlock(View blockWithInput, @DrawableRes int icon, String hint)
  {
    ((ImageView) blockWithInput.findViewById(R.id.icon)).setImageResource(icon);
    final TextInputLayout input = blockWithInput.findViewById(R.id.custom_input);
    input.setHint(hint);
    return input.findViewById(R.id.input);
  }

  @Override
  public void onClick(View v)
  {
    final int id = v.getId();
    if (id == R.id.edit_opening_hours || id == R.id.empty_opening_hours || id == R.id.opening_hours)
      mParent.editTimetable();
    else if (id == R.id.block_wifi)
      mWifi.toggle();
    else if (id == R.id.block_self_service)
      mParent.editSelfService();
    else if (id == R.id.block_street)
      mParent.editStreet();
    else if (id == R.id.block_cuisine)
      mParent.editCuisine();
    else if (id == R.id.more_names || id == R.id.show_additional_names)
    {
      if (!mNamesAdapter.areAdditionalLanguagesShown() || validateNames())
        showAdditionalNames(!mNamesAdapter.areAdditionalLanguagesShown());
    }
    else if (id == R.id.add_langs)
      mParent.addLanguage();
    else if (id == R.id.reset)
      reset();
    else if (id == R.id.block_outdoor_seating)
      mOutdoorSeating.toggle();
  }

  private void showAdditionalNames(boolean show)
  {
    mNamesAdapter.showAdditionalLanguages(show);

    refreshNamesCaption();
  }

  private void refreshNamesCaption()
  {
    if (mNamesAdapter.getNamesCount() <= mNamesAdapter.getMandatoryNamesCount())
      setNamesArrow(0 /* arrowResourceId */); // bind arrow with empty resource (do not draw arrow)
    else if (mNamesAdapter.areAdditionalLanguagesShown())
      setNamesArrow(R.drawable.ic_expand_less);
    else
      setNamesArrow(R.drawable.ic_expand_more);

    boolean showAddLanguage = mNamesAdapter.getNamesCount() <= mNamesAdapter.getMandatoryNamesCount()
                           || mNamesAdapter.areAdditionalLanguagesShown();

    UiUtils.showIf(showAddLanguage, mAddLanguage);
    UiUtils.showIf(!showAddLanguage, mMoreLanguages);
  }

  // Bind arrow in the top right corner of names caption with needed resource.
  private void setNamesArrow(@DrawableRes int arrowResourceId)
  {
    if (arrowResourceId == 0)
    {
      mNamesCaption.setCompoundDrawablesRelativeWithIntrinsicBounds(null, null, null, null);
      return;
    }

    mNamesCaption.setCompoundDrawablesRelativeWithIntrinsicBounds(
        null, null, Graphics.tint(requireActivity(), arrowResourceId, R.attr.iconTint), null);
  }

  private void refreshResetButton()
  {
    if (mParent.addingNewObject())
    {
      UiUtils.hide(mReset);
      return;
    }

    if (Editor.nativeIsMapObjectUploaded())
    {
      mReset.setText(R.string.editor_place_doesnt_exist);
      return;
    }

    switch (Editor.nativeGetMapObjectStatus())
    {
    case Editor.CREATED -> mReset.setText(R.string.editor_remove_place_button);
    case Editor.MODIFIED -> mReset.setText(R.string.editor_reset_edits_button);
    case Editor.UNTOUCHED -> mReset.setText(R.string.editor_place_doesnt_exist);
    case Editor.DELETED -> throw new IllegalStateException("Can't delete already deleted feature.");
    case Editor.OBSOLETE -> throw new IllegalStateException("Obsolete objects cannot be reverted.");
    }
  }

  private void reset()
  {
    if (Editor.nativeIsMapObjectUploaded())
    {
      placeDoesntExist();
      return;
    }

    switch (Editor.nativeGetMapObjectStatus())
    {
    case Editor.CREATED -> rollback(Editor.CREATED);
    case Editor.MODIFIED -> rollback(Editor.MODIFIED);
    case Editor.UNTOUCHED -> placeDoesntExist();
    case Editor.DELETED -> throw new IllegalStateException("Can't delete already deleted feature.");
    case Editor.OBSOLETE -> throw new IllegalStateException("Obsolete objects cannot be reverted.");
    }
  }

  private void rollback(@Editor.FeatureStatus int status)
  {
    @StringRes
    final int title;
    @StringRes
    final int message;
    if (status == Editor.CREATED)
    {
      title = R.string.editor_remove_place_button;
      message = R.string.editor_remove_place_message;
    }
    else
    {
      title = R.string.editor_reset_edits_button;
      message = R.string.editor_reset_edits_message;
    }

    new MaterialAlertDialogBuilder(requireActivity(), R.style.MwmTheme_AlertDialog)
        .setTitle(message)
        .setPositiveButton(title,
                           (dialog, which) -> {
                             Editor.nativeRollbackMapObject();
                             Framework.nativePokeSearchInViewport();
                             mParent.onBackPressed();
                           })
        .setNegativeButton(R.string.cancel, null)
        .show();
  }

  private void placeDoesntExist()
  {
    initPlaceDoesntExistDialog(EditTextDialogFragment.show(
        getString(R.string.editor_place_doesnt_exist), "", getString(R.string.editor_comment_hint),
        getString(R.string.editor_report_problem_send_button), getString(R.string.cancel), this));
  }

  private void initPlaceDoesntExistDialog(@NonNull EditTextDialogFragment dialog)
  {
    dialog.setValidator(getDeleteCommentValidator());
    dialog.setTextSaveListener(this::commitPlaceDoesntExists);
  }

  private void commitPlaceDoesntExists(@NonNull String text)
  {
    Editor.nativePlaceDoesNotExist(text);
    mParent.onBackPressed();
  }

  @NonNull
  private EditTextDialogFragment.Validator getDeleteCommentValidator()
  {
    return (activity, text) ->
    {
      if (TextUtils.isEmpty(text))
        return activity.getString(R.string.delete_place_empty_comment_error);
      else
        return null;
    };
  }
}
