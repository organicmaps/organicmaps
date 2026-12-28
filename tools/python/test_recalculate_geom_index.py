import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

if __package__:
    from . import recalculate_geom_index as recalculate
else:
    import recalculate_geom_index as recalculate


class RecalculateIndexTests(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.resources = self.root / "resources"
        self.resources.mkdir()
        self.world = self.resources / "World.mwm"
        self.world.write_bytes(b"bundled")
        self.version = self.root / "260901"
        self.version.mkdir()
        self.args = [
            str(self.resources),
            str(self.root),
            "generator",
            "260901",
            "app",
            "--designer=style",
        ]

    def staged_map(self, args):
        flags = dict(arg.split("=", 1) for arg in args[1:])
        self.assertEqual(flags["--data_path"], str(self.root))
        self.assertEqual(flags["--user_resource_path"], str(self.resources))
        self.assertEqual(flags["--designer"], "true")
        output = flags["--output"]
        self.assertTrue(
            (Path(flags["--intermediate_data_path"]) / output).parent.is_dir()
        )
        return self.root / (output + ".mwm")

    def test_only_eligible_maps_are_replaced_and_relaunch_keeps_profile(self):
        older = self.root / "260831"
        older.mkdir()
        selected = [
            self.version / "World.mwm",
            self.version / "New Zealand.mwm",
            older / "New Zealand.mwm",
        ]
        ignored = [
            self.root / "fixture.mwm",
            self.version / "WorldCoasts.mwm",
            self.version / "WorldCoasts_migrate.mwm",
            self.version / "nested/Country.mwm",
        ]
        ignored.extend(
            self.root / folder / "Country.mwm"
            for folder in ("styles", "1234567", "１２３", "-1", "260902")
        )
        for path in selected + ignored:
            path.parent.mkdir(exist_ok=True)
            path.write_bytes(b"original")
        staged = []

        def generate(args, *, check, env):
            self.assertTrue(check)
            self.assertEqual(env["MWM_WRITABLE_DIR"], str(self.root))
            self.assertEqual(env["MWM_RESOURCES_DIR"], str(self.resources))
            path = self.staged_map(args)
            self.assertEqual(path.read_bytes(), b"original")
            path.write_bytes(b"indexed")
            staged.append(path)

        with (
            patch.dict(os.environ, MWM_WRITABLE_DIR="profile"),
            patch.object(recalculate.subprocess, "run", side_effect=generate),
            patch.object(recalculate.subprocess, "Popen") as launch,
        ):
            self.assertEqual(recalculate.main(self.args), 0)
            launch.assert_called_once_with(
                self.args[4:],
                stdin=subprocess.DEVNULL,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )
            self.assertEqual(os.environ["MWM_WRITABLE_DIR"], "profile")
        self.assertEqual(len(staged), len(selected))
        self.assertFalse(any(path.exists() for path in staged))
        for path in selected:
            self.assertEqual(path.read_bytes(), b"indexed")
        for path in ignored:
            self.assertEqual(path.read_bytes(), b"original")
        self.assertEqual(self.world.read_bytes(), b"bundled")

    def test_linked_version_directories_share_one_replacement(self):
        source = self.version / "Country.mwm"
        source.write_bytes(b"original")
        try:
            (self.root / "260830").symlink_to(self.version, target_is_directory=True)
            alias = self.root / "data-link"
            alias.symlink_to(self.root, target_is_directory=True)
        except (OSError, NotImplementedError) as error:
            self.skipTest(str(error))
        self.args[1] = str(alias)
        with patch.object(recalculate.subprocess, "run") as run:
            self.assertEqual(recalculate.main(self.args[:4]), 0)
            run.assert_called_once()

    def test_alias_to_bundled_world_aborts_before_any_write(self):
        (self.version / "Country.mwm").touch()
        try:
            os.link(self.world, self.version / "World.mwm")
        except OSError as error:
            self.skipTest(str(error))
        with patch.object(recalculate.subprocess, "run") as run:
            self.assertEqual(recalculate.main(self.args[:4]), 1)
            run.assert_not_called()
        self.assertEqual(self.world.read_bytes(), b"bundled")

    def test_failed_write_preserves_map_for_retry(self):
        country = self.version / "Country.mwm"
        country.write_bytes(b"original")

        def fail(args, **kwargs):
            self.staged_map(args).write_bytes(b"partial")
            raise subprocess.CalledProcessError(2, "generator")

        with (
            patch.object(recalculate.subprocess, "run", side_effect=fail),
            patch.object(recalculate.subprocess, "Popen") as launch,
        ):
            self.assertEqual(recalculate.main(self.args), 1)
            launch.assert_not_called()
        self.assertEqual(list(self.version.iterdir()), [country])
        self.assertEqual(country.read_bytes(), b"original")


if __name__ == "__main__":
    unittest.main()
