# Bundled ICU

Organic Maps builds the ICU sources needed for bidirectional text, transliteration
and locale-aware collation. Keep the CMake and Xcode source lists in sync when
adding functionality. CMake targets `ICU::uc` and `ICU::i18n` supply
`UCONFIG_USE_LOCAL` and the include paths for the bundled build.

`icu_filter.json` keeps locale defaults, including Chinese pinyin and stroke
order. It omits the text rules already compiled into the data and the optional
search, searchjl, unihan and zhuyin collations. `implicithan` uses code point
order for Han characters in locales without their own Han ordering.

ICU's collation builder needs `keyTypeData`, which references `timezoneTypes`.
These tables also map BCP 47 locale extensions such as `de-u-co-phonebk`.
Use `platform::StringCollator` for locale-aware sorting after ICU data
initialization. The filtered archive omits the alias metadata that
`Locale::createCanonical()` needs for some tags.

## Rebuild the data

After updating the ICU submodule or changing the filter, run these commands
from the repository root with a fresh build directory.

```bash
mkdir build-icu-data
cd build-icu-data
ICU_DATA_FILTER_FILE=../3party/icu/icu_filter.json ../3party/icu/icu/icu4c/source/configure \
  --disable-shared --enable-static --disable-renaming --disable-extras \
  --disable-icuio --disable-tests --disable-samples --with-data-packaging=archive
make -j 4
cp data/out/icudt*l.dat ../data/
cd ..
```

When the major version changes, remove the old archive from `data/`, replace
the symlink in `android/sdk/src/main/assets/` and update the resource in
`iphone/Maps/Maps.xcodeproj`. CMake derives the macOS and Windows archive
name from ICU's `U_ICU_VERSION_SHORT`. Android uses `U_ICUDATA_NAME` and
caches the archive by the APK entry's CRC so filter changes within the
same major version reach existing installs.
