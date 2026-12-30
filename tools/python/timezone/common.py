import json
import zoneinfo
from pathlib import Path

OM_ROOT = Path(__file__).parent.parent.parent.parent
COUNTRIES_META_FILE_PATH = OM_ROOT / "data" / "countries_meta.txt"
TIMEZONE_INFO_FILE_PATH = OM_ROOT / "data" / "generator" / "timezone" / "timezone_info.json"


def read_regions() -> dict:
    return json.loads(COUNTRIES_META_FILE_PATH.read_text(encoding="utf-8"))


def region_timezones(regions: dict) -> set[str]:
    return {region["timezone"] for region in regions.values() if region.get("timezone")}


def get_local_tzdb_version(timezones: set[str]) -> str:
    for path in map(Path, zoneinfo.TZPATH):
        if not any((path / zone).is_file() for zone in timezones):
            continue
        if (path / "+VERSION").is_file():  # macOS
            version = (path / "+VERSION").read_text().strip()
            if version:
                return version
        if (path / "tzdata.zi").is_file():  # Linux
            with (path / "tzdata.zi").open() as f:
                header = f.readline().strip()
                if header.startswith("# version "):
                    return header.removeprefix("# version ")
        raise ValueError(f"Cannot determine the timezone database version in {path}")

    # zoneinfo falls back to the PyPI tzdata package.
    try:
        from tzdata import IANA_VERSION
    except ImportError as error:
        raise ValueError("No system timezone database found, install the tzdata package") from error
    return IANA_VERSION
