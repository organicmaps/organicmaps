# Offline Timezone Database

[timezone_info.json](timezone_info.json) contains the IANA time zones referenced by
[countries_meta.txt](../../countries_meta.txt). The app uses the binary record stored in a map
to convert UTC to local time offline.

## Map coverage

The generator starts with the [border file name](../../borders) without `.poly` and removes
underscore-delimited suffixes to look up parent metadata. The most specific time zone wins.
Search falls back to the device clock when a map has no time zone.

A map stores at most one time zone. Search uses it even where the map crosses a time zone boundary.
For example, the Western Australia map uses Perth time for Eucla, Christmas Island and the Cocos
(Keeling) Islands. The Samoa map uses Apia time for Pago Pago, which is a day behind.

Other mixed maps include France’s Southern Islands, the US Minor Outlying Islands, northern Michigan,
northern Idaho, the Florida Panhandle, western Texas, northwestern Ontario, Nunavut and southern
Newfoundland. Changing a default affects every place in the map.

## Regeneration

Run the [generator](../../../tools/python/timezone/timezone_info_generator.py) from the repository root.
It reads the system [IANA database](https://www.iana.org/time-zones). To use a specific installed
Python `tzdata` package instead, set `PYTHONTZPATH=""`.

```sh
python3 tools/python/timezone/timezone_info_generator.py --start-year 2027 --years 2
python3 tools/python/timezone/timezone_info_validator.py
```

The start year must be in 2026–2089. Coverage defaults to two years. Reduce it if a zone needs more
than two offsets, an offset change over 255 minutes, more than 14 transitions including boundary
records, or a gap longer than 511 days.

## JSON Structure

This example covers 2026. Berlin changes offset on March 29 and October 25 at 01:00 UTC.

```json
{
  "tzdb_version": "2025b",
  "tzdb_format_version": 0,
  "tzdb_generation_year_offset": 0,
  "timezones": {
    "Europe/Berlin": {
      "base_offset": 68,
      "dst_delta": 60,
      "transitions": [
        {
          "day_delta": 87,
          "minute_of_day": 60
        },
        {
          "day_delta": 210,
          "minute_of_day": 60
        }
      ]
    },
    "Europe/Moscow": {
      "base_offset": 76,
      "dst_delta": 0,
      "transitions": []
    }
  }
}
```

| Field | Meaning |
| --- | --- |
| `tzdb_version` | IANA release used for generation |
| `tzdb_format_version` | Binary format version, currently 0 |
| `tzdb_generation_year_offset` | First year minus 2026, from 0 to 63 |
| `timezones` | Records keyed by IANA zone name |
| `base_offset` | Lowest UTC offset in the selected range, in 15-minute units shifted by 64 |
| `dst_delta` | Difference in minutes between the higher and lower UTC offsets, or zero for a fixed offset |
| `transitions` | Offset changes in chronological order |
| `day_delta` | UTC calendar days since the previous transition, or since January 1 for the first record |
| `minute_of_day` | Minutes since midnight UTC, from 0 to 1439 |

Even-indexed transitions add `dst_delta` to the decoded base offset. Odd-indexed transitions restore
the base offset. If the range begins at the higher offset, a synthetic transition at midnight UTC on
January 1 records that state. If the count is then odd, a closing transition restores the base offset
at midnight UTC on January 1 after the last supported year.

Outside the supported years, each zone uses its encoded base offset, even if summer time is active.
For example, with 2027–2028 data, `Australia/Sydney` conversions are one hour behind in December 2026
and again from January 1, 2029 at 00:00 UTC until summer time ends.

## Binary format

Each [serialized record](../../../libs/timezone/serdes.cpp) starts with a 28-bit header.

| Field                  | Bits |
|------------------------|------|
| format_version         | 3    |
| generation_year_offset | 6    |
| base_offset            | 7    |
| dst_delta              | 8    |
| transition_count       | 4    |

Each transition adds 20 bits. The nine-bit day delta can represent 0–511 days.

| Field         | Bits |
|---------------|------|
| day_delta     | 9    |
| minute_of_day | 11   |

The four-bit transition count must be even. The serializer packs all fields together and rounds up
to whole bytes only at the end. A record occupies **4–39 bytes**.

| Example | Transitions | Bits | Bytes |
| --- | ---: | ---: | ---: |
| Moscow, fixed offset | 0 | 28 | 4 |
| Berlin, four years | 8 | 188 | 24 |
| Sydney, four years including both boundary records | 10 | 228 | 29 |
| Maximum | 14 | 308 | 39 |

### Base offset encoding

| UTC offset | Encode from minutes | Decode to minutes |
| --- | --- | --- |
| UTC+02:00 | 120 / 15 + 64 = 72 | (72 − 64) × 15 = 120 |
| UTC−05:30 | −330 / 15 + 64 = 42 | (42 − 64) × 15 = −330 |
