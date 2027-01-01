#!/usr/bin/env python3

import json

from common import OM_ROOT, TIMEZONE_INFO_FILE_PATH, read_regions, region_timezones


def map_region_ids() -> set[str]:
    ids = set()
    for border in (OM_ROOT / "data/borders").glob("*.poly"):
        region = border.stem
        # ReadRegionData inherits metadata through underscore-delimited map prefixes.
        while region:
            ids.add(region)
            region = region.rpartition("_")[0]
    return ids


def validate_timezone_info(data: dict, regions: dict) -> bool:
    unknown_regions = regions.keys() - map_region_ids()
    meta_timezones = region_timezones(regions)
    version = data.get("tzdb_version")
    timezones = data["timezones"].keys()

    only_in_meta = meta_timezones - timezones
    only_in_info = timezones - meta_timezones

    is_ok = True

    if not isinstance(version, str) or not version.strip():
        print("Missing or invalid tzdb_version")
        is_ok = False

    if unknown_regions:
        print(f"Unknown regions in countries_meta.txt: {sorted(unknown_regions)}")
        is_ok = False

    if only_in_meta:
        print(f"Missing timezones: {only_in_meta}")
        is_ok = False

    if only_in_info:
        print(f"Unused timezones: {only_in_info}")
        is_ok = False

    if only_in_meta or only_in_info:
        print("Please regenerate timezone_info.json.")

    return is_ok


if __name__ == "__main__":
    data = json.loads(TIMEZONE_INFO_FILE_PATH.read_text(encoding="utf-8"))
    if not validate_timezone_info(data, read_regions()):
        raise SystemExit(1)
