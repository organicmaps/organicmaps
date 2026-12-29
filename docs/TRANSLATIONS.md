# DirtRoam translations

## How to contribute translations

1. Edit the relevant source in [`data/strings/`](../data/strings/). Most shared app messages live in [`strings.txt`](../data/strings/strings.txt).
2. For the supported iOS branding overrides, edit [`dirtroam_ios.txt`](../data/strings/dirtroam_ios.txt). Keep upstream names on links to upstream services.
3. Check the keys and placeholders with `tools/unix/strings_validate_keys.sh` and `tools/unix/strings_validate_format.sh`.
4. Commit source changes with the title `[strings] {description of changes}`. If you regenerate the resources, review the diff and commit those files separately as `[strings] Regenerated`.
5. Open a pull request in [SeaWar741/DirtRoam](https://github.com/SeaWar741/DirtRoam).

Follow the [Developer Certificate of Origin](CONTRIBUTING.md#legal-requirements) instructions for signed-off commits (`git commit -s`).

### Regenerate iOS resources

From the repository root, initialize the [Twine submodule](INSTALL.md#getting-sources) and run the iOS generator.

```bash
python3 tools/unix/generate_dirtroam_ios_strings.py
```

The generator applies the supported overrides and writes `Localizable.strings` tables under `iphone/Maps/LocalizedStrings/`.
To regenerate all platform resources, run `tools/unix/generate_localizations.sh`. It includes the iOS step.
If regeneration is deferred, a maintainer should regenerate and review the affected outputs before merging.

## Translation entry order

In each `[key]` definition in `data/strings/`, put metadata first: `comment`, optional `ref`, and `tags` (when present). English (`en`, including plural forms) comes next. List all other languages after English, sorted alphabetically by language code. Keep each language's plural forms together in the order `zero`, `one`, `two`, `few`, `many`, `other`, omitting unused forms.

For example, `az` follows `ar` and precedes `be`; it must not appear before metadata or English:

```text
[download_maps]
comment = Button for opening map downloads
tags = android-app,apple-maps,qt
en = Download Maps
ar = تنزيل الخرائط
az = Xəritələri yüklə
be = Спампаваць мапы
```

When importing translations from Android XML or other generated resources, preserve this source order and the source placeholder syntax (`%@` for string arguments). Review the diff for unrelated changes before regenerating platform resources.

## String keys and tags

Name keys after the message's meaning and UI context, for example `app_exit` or `placepage_coordinates`. Reuse an existing key when the message and context match. Avoid device categories such as `desktop_` or `mobile_` in new keys.

Tags identify consumers of a message. The `qt` tag applies to the Qt UI on any operating system or device. Each export filters by its consumer tags. When another consumer needs a message, add its tag to the existing entry. Qt catalogs include English fallbacks and are compiled into the application as resources.

Qt also needs the `qt` tag on messages requested by the shared core. Feature-type catalogs are generated from `types_strings.txt` during the Qt build and embedded alongside the UI catalogs; they are not checked in separately.

## Requirements

Python 3.12+ is required to run the `tools/unix/generate_localizations.sh` script.

Android's `supportedLocalizations` property in [gradle.properties](../android/gradle.properties) controls packaged languages and the per-app language picker. After changing it, run the script to regenerate `android/app/src/main/res/xml/locales_config.xml`.

## Components

- App translations [strings.txt](../data/strings/strings.txt)
- Map types [types_strings.txt](../data/strings/types_strings.txt)
- TTS voice directions [sound.txt](../data/strings/sound.txt)
- Country names [countries-strings](../data/countries-strings/)
- Search synonyms [categories.txt](../data/categories.txt) and [categories_cuisines.txt](../data/categories_cuisines.txt)
- Upstream website translations are maintained in a [separate repository](https://github.com/organicmaps/website/blob/master/README.md#translations)
- App Store metadata (iOS): [metadata/en-US](../iphone/metadata/en-US)
- Google Play/FDroid/AppGallery metadata (Android): [play/listings/en-US](../android/app/src/fdroid/play/listings/)

## Translation tooling

DirtRoam uses Twine-compatible files. The [upstream Weblate discussion](https://github.com/organicmaps/organicmaps/issues/11569)
records the original project’s concerns about review quality, tool compatibility and cost.
