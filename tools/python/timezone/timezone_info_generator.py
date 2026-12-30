#!/usr/bin/env python3

import argparse
import json
from datetime import datetime, timedelta, timezone
from zoneinfo import ZoneInfo

from common import TIMEZONE_INFO_FILE_PATH, get_local_tzdb_version, read_regions, region_timezones

INITIAL_YEAR = 2026


def generate_timezone_data(tz_name: str, start_year: int, end_year: int) -> dict:
    tz = ZoneInfo(tz_name)
    transitions = []

    start = datetime(start_year, 1, 1, tzinfo=timezone.utc)
    end = datetime(end_year + 1, 1, 1, tzinfo=timezone.utc)
    initial_offset = start.astimezone(tz).utcoffset()
    last_offset = initial_offset
    offsets = {initial_offset}

    step = timedelta(minutes=30)  # Some zones, e.g. America/St_Johns, switch at half past the hour in UTC.
    dt = start + step
    while dt < end:
        offset = dt.astimezone(tz).utcoffset()
        if offset != last_offset:
            transitions.append(dt)
            offsets.add(offset)
            last_offset = offset
        dt += step

    if len(offsets) > 2:
        raise ValueError(f"{tz_name}: more than two UTC offsets")
    base_offset = min(offsets)
    base_units, base_remainder = divmod(base_offset, timedelta(minutes=15))
    dst_minutes, dst_remainder = divmod(max(offsets) - base_offset, timedelta(minutes=1))
    if base_remainder or not -64 <= base_units < 64:
        raise ValueError(f"{tz_name}: cannot encode base offset {base_offset}")
    if dst_remainder or dst_minutes >= 256:
        raise ValueError(f"{tz_name}: cannot encode offset change {max(offsets) - base_offset}")

    # Even-indexed transitions select the higher offset. Serialization requires complete pairs.
    if initial_offset != base_offset:
        transitions.insert(0, start)
    if len(transitions) % 2:
        transitions.append(end)

    if len(transitions) >= 16:
        raise ValueError(f"{tz_name}: {len(transitions)} transitions do not fit in 4 bits")

    prev_day = start.toordinal()
    final_transitions = []
    for t in transitions:
        utc_day = t.toordinal()
        day_delta = utc_day - prev_day
        if day_delta >= 512:
            raise ValueError(f"{tz_name}: day_delta {day_delta} does not fit in 9 bits")
        final_transitions.append({
            "day_delta": day_delta,
            "minute_of_day": t.hour * 60 + t.minute,
        })
        prev_day = utc_day

    return {
        "base_offset": base_units + 64,
        "dst_delta": dst_minutes,
        "transitions": final_transitions
    }


def generate_timezones_data(timezones: set[str], start_year: int, years: int) -> dict:
    result = {}
    for tz_name in sorted(timezones):
        print(f"Generating timezone data for {tz_name}")
        result[tz_name] = generate_timezone_data(tz_name, start_year, start_year + years - 1)
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(prog="timezone_info_generator")
    parser.add_argument("--output", type=str, default=TIMEZONE_INFO_FILE_PATH)
    parser.add_argument("--start-year", type=int, required=True, help="Year to start generation from.")
    parser.add_argument("--years", type=int, default=2, help="Number of years to generate.")

    args = parser.parse_args()

    year_offset = args.start_year - INITIAL_YEAR
    if not 0 <= year_offset < 64:
        parser.error(f"--start-year must be between {INITIAL_YEAR} and {INITIAL_YEAR + 63}")
    if args.years < 1:
        parser.error("--years must be positive")

    try:
        timezones = region_timezones(read_regions())
        timezone_info = {
            "tzdb_version": get_local_tzdb_version(timezones),
            "tzdb_format_version": 0,
            "tzdb_generation_year_offset": year_offset,
            "timezones": generate_timezones_data(timezones, args.start_year, args.years)
        }
    except (ValueError, OverflowError) as error:
        parser.error(str(error))

    with open(args.output, "w") as f:
        f.write(json.dumps(timezone_info, indent=2) + "\n")
