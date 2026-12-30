# Translations

## How to contribute translations

Adding and updating translations is easy!
1. Change the translation file you want, e.g. [strings.txt](../data/strings/strings.txt) ([raw text version](https://raw.githubusercontent.com/organicmaps/organicmaps/master/data/strings/strings.txt))
2. If you are a developer, continue below, otherwise send us the translated file for manual integration or create a pull request with your changes via the GitHub web interface.
3. Commit your string changes with the title `[strings] {description of changes}`
4. (Optional) run the `tools/unix/generate_localizations.sh` script
5. (Optional) Commit the updated files with the title `[strings] Regenerated`
6. Send a pull request!

CI validates the translations and reports out-of-date generated files as a warning.
If you skip regeneration, a maintainer should run the script and commit the generated files before merging.

Please make sure to add a [Developers Certificate of Origin](CONTRIBUTING.md#legal-requirements) to your commit descriptions (`git commit -s ...`).

## Saved areas and polygons

A [saved area](GLOSSARY.md#bookmarks-and-tracks) imported from KML, KMZ or GeoJSON can contain several polygons. For example, a GeoJSON `MultiPolygon` saved as one item counts as one area in the bookmark list.

For UI text, store descriptions and release notes, check [strings.txt](../data/strings/strings.txt) for the **Areas** section title (`areas_title`) and plural forms (`areas`). When describing a polygon’s outline or holes, use the local GIS term for **polygon**.

| Language | Areas section | Polygon |
| --- | --- | --- |
| German | Gebiete | Polygon |
| French | Zones | polygone |
| Polish | Obszary | poligon |
| Russian | Зоны | полигон |
| Ukrainian | Зони | полігон |

In Russian and Ukrainian, “область” can suggest an administrative region. Use “зона” for a saved area. Translate geographic areas, download regions and measurements of surface area according to context.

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
- Website translations: see [website/README.md](https://github.com/organicmaps/website/blob/master/README.md#translations)
- App Store metadata (iOS): [metadata/en-US](../iphone/metadata/en-US)
- Google Play/FDroid/AppGallery metadata (Android): [play/listings/en-US](../android/app/src/fdroid/play/listings/)

## Notes

Translations via Weblate are not supported anymore for several reasons:
- They were often of poor quality and required manual reviews and follow-up fixes
- They are not compatible with the currently used developer-friendly workflows in the app and on our website
- Weblate is quite expensive for a free, donation-based project with so many translations
- Other issues mentioned in https://github.com/organicmaps/organicmaps/issues/11569

The situation may change if someone implements a Weblate plugin that uses and generates Twine-compatible translation files used by Organic Maps, and supports the Markdown file structure used in Zola- and Hugo-like static site generators.
