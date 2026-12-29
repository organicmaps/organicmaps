#!/usr/bin/env python3
"""Generate only the iOS Localizable.strings tables using the repository's Twine."""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / "tools/python/twine/python_twine"))

from twine.cli import CLI
from twine.runner import Runner
from twine.twine_file import TwineFile

# These refer to the app itself. Leave support, donation, social, and download links
# for Organic Maps intact, even when their label includes the original name.
APP_KEYS = (
    "share_my_position",
    "share_place_subject",
    "share_place_subject_default",
    "version",
    "editor_category_unsuitable_text",
    "editor_sharing_title",
    "editor_detailed_description",
    "location_services_disabled_on_device_additional_message",
    "car_used_on_the_phone_screen",
    "car_used_on_the_car_screen",
    "bugreport_alert_message",
    "download_map_carplay",
)


def generate(output):
    options = CLI.parse([
        "generate-all-localization-files", str(ROOT / "data/strings/strings.txt"),
        str(output), "-f", "apple", "--include", "all", "--tags", "apple-maps",
    ])
    catalog = TwineFile()
    catalog.read(options.pop("twine_file"))
    definitions = catalog.definitions_by_key
    for key in APP_KEYS:
        translations = definitions[key].translations
        for lang, message in translations.items():
            translations[lang] = message.replace("Organic Maps", "DirtRoam")

    # A shared file comes from DirtRoam, but the existing download link is for
    # Organic Maps. Use the localized file description and label the link separately.
    body = definitions["share_bookmarks_email_body"].translations
    subject = definitions["share_bookmarks_email_subject"].translations
    for lang, message in body.items():
        summary = subject.get(lang, subject["en"]).replace("Organic Maps", "DirtRoam")
        link = re.search(r"https?://[^\s\\]+", message)
        url = link.group() if link else "https://omaps.app/get?kmz"
        body[lang] = rf"{summary}\n\nOrganic Maps: {url}"

    overrides = TwineFile()
    overrides.read(ROOT / "data/strings/dirtroam_ios.txt")
    for key, definition in overrides.definitions_by_key.items():
        if key not in (*APP_KEYS, "share_bookmarks_email_body"):
            raise ValueError(f"Unexpected DirtRoam iOS override: {key}")
        definitions[key].translations.update(definition.translations)

    Runner(options, catalog).run()


if __name__ == "__main__":
    generate(ROOT / "iphone/Maps/LocalizedStrings")
