import subprocess
import sys
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
from unittest.mock import patch

from common import get_local_tzdb_version
from timezone_info_generator import generate_timezone_data
from timezone_info_validator import validate_timezone_info


class TimezoneGeneratorTest(unittest.TestCase):
    # Use historical transitions so the tests also work with older system tzdb releases.
    def test_sydney_starts_and_ends_on_summer_time(self):
        zone = generate_timezone_data("Australia/Sydney", 2024, 2024)
        self.assertEqual(zone["base_offset"], 104)
        self.assertEqual(zone["dst_delta"], 60)
        self.assertEqual(zone["transitions"], [
            {"day_delta": 0, "minute_of_day": 0},
            {"day_delta": 96, "minute_of_day": 960},
            {"day_delta": 182, "minute_of_day": 960},
            {"day_delta": 88, "minute_of_day": 0},
        ])

    def test_havana_only_falls_back(self):
        zone = generate_timezone_data("America/Havana", 2006, 2006)
        self.assertEqual(zone["base_offset"], 44)
        self.assertEqual(zone["dst_delta"], 60)
        self.assertEqual(zone["transitions"], [
            {"day_delta": 0, "minute_of_day": 0},
            {"day_delta": 301, "minute_of_day": 300},
        ])

    def test_newfoundland_half_hour_transitions(self):
        zone = generate_timezone_data("America/St_Johns", 2024, 2024)
        self.assertEqual([t["minute_of_day"] for t in zone["transitions"]], [330, 270])

    def test_format_limits(self):
        # Both have 14 clock changes, but Sydney needs two more boundary records.
        self.assertEqual(len(generate_timezone_data("Europe/Berlin", 2016, 2022)["transitions"]), 14)
        with self.assertRaisesRegex(ValueError, "Australia/Sydney"):
            generate_timezone_data("Australia/Sydney", 2016, 2022)
        with self.assertRaisesRegex(ValueError, "America/Havana"):
            generate_timezone_data("America/Havana", 2004, 2006)
        with self.assertRaisesRegex(ValueError, "Asia/Colombo"):
            generate_timezone_data("Asia/Colombo", 1995, 1997)
        with self.assertRaisesRegex(ValueError, "Pacific/Fakaofo"):
            generate_timezone_data("Pacific/Fakaofo", 2011, 2011)
        with self.assertRaisesRegex(ValueError, "Africa/Monrovia"):
            generate_timezone_data("Africa/Monrovia", 1971, 1971)

    def test_invalid_ranges_leave_output_untouched(self):
        script = Path(__file__).with_name("timezone_info_generator.py")
        with TemporaryDirectory() as directory:
            output = Path(directory) / "timezone_info.json"
            output.write_text("original")
            for start, years in [(2025, 1), (2090, 1), (2027, 0), (2027, -1), (2027, 10000), (2027, 2**40)]:
                with self.subTest(start=start, years=years):
                    result = subprocess.run(
                        [sys.executable, script, "--start-year", str(start), "--years", str(years),
                         "--output", output], capture_output=True)
                    self.assertEqual(result.returncode, 2, result.stderr)
                    self.assertEqual(output.read_text(), "original")

    def test_validator_rejects_null_version(self):
        with patch("builtins.print"):
            self.assertFalse(validate_timezone_info({"tzdb_version": None, "timezones": {}}, {}))

    def test_validator_uses_map_prefixes(self):
        data = {"tzdb_version": "2026f", "timezones": {"Asia/Shanghai": {}}}
        region = {"timezone": "Asia/Shanghai"}
        with patch("builtins.print"):
            self.assertFalse(validate_timezone_info(data, {"People's Republic of China": region}))
            self.assertTrue(validate_timezone_info(data, {"China": region}))

    @patch.dict(sys.modules, tzdata=SimpleNamespace(IANA_VERSION="2026f"))
    def test_tzdb_version_source(self):
        with TemporaryDirectory() as path, patch("zoneinfo.TZPATH", (path,)):
            self.assertEqual(get_local_tzdb_version({"UTC"}), "2026f")
            (Path(path) / "UTC").touch()
            with self.assertRaisesRegex(ValueError, "version"):
                get_local_tzdb_version({"UTC"})
