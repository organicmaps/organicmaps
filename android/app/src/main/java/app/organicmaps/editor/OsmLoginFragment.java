package app.organicmaps.editor;

import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.core.view.ViewCompat;
import androidx.lifecycle.MutableLiveData;
import androidx.lifecycle.ViewModel;
import androidx.lifecycle.ViewModelProvider;
import app.organicmaps.BuildConfig;
import app.organicmaps.R;
import app.organicmaps.base.BaseMwmToolbarFragment;
import app.organicmaps.sdk.editor.OsmOAuth;
import app.organicmaps.sdk.util.Constants;
import app.organicmaps.sdk.util.concurrency.ThreadPool;
import app.organicmaps.util.InputUtils;
import app.organicmaps.util.UiUtils;
import app.organicmaps.util.Utils;
import app.organicmaps.util.WindowInsetUtils.ScrollableContentInsetsListener;
import com.google.android.material.textfield.TextInputEditText;

public class OsmLoginFragment extends BaseMwmToolbarFragment
{
  private ProgressBar mProgress;
  private Button mLoginButton;
  private Button mLostPasswordButton;
  private TextInputEditText mLoginInput;
  private TextInputEditText mPasswordInput;
  private TextView mErrorTv;

  // Keep the request and its result across recreation. A browser code can only be exchanged once.
  public static final class LoginViewModel extends ViewModel
  {
    // Uninitialized until sign-in starts, null while waiting, then an AUTH_* result.
    private final MutableLiveData<Integer> mResult = new MutableLiveData<>();

    void exchangeCode(@NonNull String code, boolean restored)
    {
      if (mResult.isInitialized())
        return;
      // The token may have been stored before the process died. A fresh callback can switch accounts.
      if (restored && OsmOAuth.isAuthorized())
      {
        mResult.setValue(OsmOAuth.AUTH_SUCCESS);
        return;
      }

      mResult.setValue(null);
      ThreadPool.getWorker().execute(() -> {
        final String token = OsmOAuth.nativeAuthWithOAuth2Code(code);
        if (token == null)
          mResult.postValue(OsmOAuth.AUTH_FAILURE);
        else
          saveAuthorization(token);
      });
    }

    void login(@NonNull String username, @NonNull String password)
    {
      mResult.setValue(null);
      ThreadPool.getWorker().execute(() -> {
        final String[] token = new String[1];
        final int result = OsmOAuth.nativeAuthWithPassword(username, password, token);
        if (result == OsmOAuth.AUTH_SUCCESS)
          saveAuthorization(token[0]);
        else
          mResult.postValue(result);
      });
    }

    private void saveAuthorization(@NonNull String token)
    {
      OsmOAuth.setAuthorization(token, OsmOAuth.nativeGetOsmProfile(token));
      mResult.postValue(OsmOAuth.AUTH_SUCCESS);
    }
  }

  @Nullable
  @Override
  public View onCreateView(LayoutInflater inflater, @Nullable ViewGroup container, @Nullable Bundle savedInstanceState)
  {
    return inflater.inflate(R.layout.fragment_osm_login, container, false);
  }

  @Override
  public void onViewCreated(@NonNull View view, @Nullable Bundle savedInstanceState)
  {
    super.onViewCreated(view, savedInstanceState);
    getToolbarController().setTitle(R.string.login);
    mLoginInput = view.findViewById(R.id.osm_username);
    mPasswordInput = view.findViewById(R.id.osm_password);
    mErrorTv = view.findViewById(R.id.tv_error);
    mLoginButton = view.findViewById(R.id.login);
    mLostPasswordButton = view.findViewById(R.id.lost_password);
    Button registerButton = view.findViewById(R.id.register);
    registerButton.setOnClickListener((v) -> Utils.openUrl(requireActivity(), Constants.Url.OSM_REGISTER));
    mProgress = view.findViewById(R.id.osm_login_progress);

    final LoginViewModel model = new ViewModelProvider(this).get(LoginViewModel.class);
    if (BuildConfig.FLAVOR.equals("google") && Utils.isBrowserAvailable(requireContext()))
    {
      // Hide login and password inputs and Forgot password button
      UiUtils.hide(view.findViewById(R.id.osm_username_container), view.findViewById(R.id.osm_password_container),
                   mLostPasswordButton);

      mLoginButton.setOnClickListener((v) -> loginWithBrowser());
    }
    else
    {
      mLoginButton.setOnClickListener(v -> {
        InputUtils.hideKeyboard(mLoginInput);
        model.login(mLoginInput.getText().toString().trim(), mPasswordInput.getText().toString());
      });
      mLostPasswordButton.setOnClickListener(
          (v) -> Utils.openUrl(requireActivity(), Constants.Url.OSM_RECOVER_PASSWORD));
    }

    ScrollView scrollView = view.findViewById(R.id.scrollView);
    ViewCompat.setOnApplyWindowInsetsListener(scrollView, new ScrollableContentInsetsListener(scrollView));

    model.mResult.observe(getViewLifecycleOwner(), this::onLoginResult);
    final Bundle args = getArguments();
    final String code = args == null ? null : args.getString(OsmLoginActivity.EXTRA_OAUTH2CODE);
    if (code != null && !code.isEmpty())
      model.exchangeCode(code, savedInstanceState != null);
  }

  private void loginWithBrowser()
  {
    Utils.openUri(requireContext(), Uri.parse(OsmOAuth.nativeGetOAuth2Url()), R.string.browser_not_available);
  }

  private void onLoginResult(@Nullable Integer result)
  {
    if (result != null && result == OsmOAuth.AUTH_SUCCESS)
    {
      if (requireActivity().getIntent().getBooleanExtra(ProfileActivity.EXTRA_REDIRECT_TO_PROFILE, false))
        startActivity(new Intent(requireContext(), ProfileActivity.class));
      requireActivity().finish();
      return;
    }

    final boolean pending = result == null;
    mPasswordInput.setEnabled(!pending);
    mLoginInput.setEnabled(!pending);
    mLoginButton.setEnabled(!pending);
    mLostPasswordButton.setEnabled(!pending);
    UiUtils.showIf(pending, mProgress);
    mLoginButton.setText(pending ? "" : getString(R.string.login_osm));
    UiUtils.showIf(!pending, mErrorTv);
    if (!pending)
      mErrorTv.setText(switch (result) {
        case OsmOAuth.AUTH_INVALID_CREDENTIALS -> R.string.invalid_username_or_password;
        case OsmOAuth.AUTH_NETWORK_ERROR -> R.string.common_check_internet_connection_dialog;
        default -> R.string.osm_login_failed;
      });
  }
}
