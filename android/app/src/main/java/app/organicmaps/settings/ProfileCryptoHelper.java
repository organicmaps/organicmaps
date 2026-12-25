package app.organicmaps.settings;

import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.text.TextUtils;
import android.util.Base64;
import androidx.annotation.NonNull;
import app.organicmaps.sdk.util.log.Logger;
import java.nio.charset.StandardCharsets;
import java.security.KeyStore;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

final class ProfileCryptoHelper
{
  private static final String TAG = ProfileCryptoHelper.class.getSimpleName();
  private static final String KEY_ALIAS = "organicmaps_storage_profiles_aes_key";
  private static final String ANDROID_KEYSTORE = "AndroidKeyStore";
  private static final String TRANSFORMATION = "AES/GCM/NoPadding";
  private static final int GCM_IV_LENGTH = 12;
  private static final int GCM_TAG_LENGTH = 128;

  private ProfileCryptoHelper() {}

  @NonNull
  private static SecretKey getOrCreateKey() throws Exception
  {
    KeyStore keyStore = KeyStore.getInstance(ANDROID_KEYSTORE);
    keyStore.load(null);

    if (keyStore.containsAlias(KEY_ALIAS))
    {
      KeyStore.SecretKeyEntry entry = (KeyStore.SecretKeyEntry) keyStore.getEntry(KEY_ALIAS, null);
      if (entry != null)
        return entry.getSecretKey();
    }

    KeyGenerator keyGenerator = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, ANDROID_KEYSTORE);
    KeyGenParameterSpec spec =
        new KeyGenParameterSpec.Builder(KEY_ALIAS, KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
            .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
            .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
            .setKeySize(256)
            .build();
    keyGenerator.init(spec);
    return keyGenerator.generateKey();
  }

  @NonNull
  static String encrypt(@NonNull String plainText)
  {
    if (TextUtils.isEmpty(plainText))
      return "";
    try
    {
      Cipher cipher = Cipher.getInstance(TRANSFORMATION);
      cipher.init(Cipher.ENCRYPT_MODE, getOrCreateKey());
      byte[] iv = cipher.getIV();
      byte[] encrypted = cipher.doFinal(plainText.getBytes(StandardCharsets.UTF_8));

      byte[] combined = new byte[iv.length + encrypted.length];
      System.arraycopy(iv, 0, combined, 0, iv.length);
      System.arraycopy(encrypted, 0, combined, iv.length, encrypted.length);
      return Base64.encodeToString(combined, Base64.NO_WRAP);
    }
    catch (Exception e)
    {
      Logger.e(TAG, "Failed to encrypt", e);
      return "";
    }
  }

  @NonNull
  static String decrypt(@NonNull String cipherTextBase64)
  {
    if (TextUtils.isEmpty(cipherTextBase64))
      return "";
    try
    {
      byte[] combined = Base64.decode(cipherTextBase64, Base64.NO_WRAP);
      if (combined.length <= GCM_IV_LENGTH)
        return "";

      byte[] iv = new byte[GCM_IV_LENGTH];
      byte[] encrypted = new byte[combined.length - GCM_IV_LENGTH];
      System.arraycopy(combined, 0, iv, 0, GCM_IV_LENGTH);
      System.arraycopy(combined, GCM_IV_LENGTH, encrypted, 0, encrypted.length);

      Cipher cipher = Cipher.getInstance(TRANSFORMATION);
      GCMParameterSpec spec = new GCMParameterSpec(GCM_TAG_LENGTH, iv);
      cipher.init(Cipher.DECRYPT_MODE, getOrCreateKey(), spec);
      byte[] decrypted = cipher.doFinal(encrypted);
      return new String(decrypted, StandardCharsets.UTF_8);
    }
    catch (Exception e)
    {
      Logger.e(TAG, "Failed to decrypt", e);
      return "";
    }
  }
}
