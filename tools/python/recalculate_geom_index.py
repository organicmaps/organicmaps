#!/usr/bin/env python3
"""Rebuild writable map indexes, then relaunch Designer on success.

recalculate_geom_index.py <resources> <writable> <generator> <latest_version> [<app> <args>...]
"""

import os
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory


def find_all_mwms(root, resources, latest_version):
    # Match FindAllLocalMapsAndCleanup. A version directory may link to another map store.
    worlds = [resources / name for name in ("World.mwm", "WorldCoasts.mwm")]
    maps = {}
    for directory in root.iterdir():
        name = directory.name
        if not (
            len(name) <= 6
            and name.isascii()
            and name.isdigit()
            and int(name) <= latest_version
            and directory.is_dir()
        ):
            continue
        for path in directory.iterdir():
            if path.name in ("WorldCoasts.mwm", "WorldCoasts_migrate.mwm"):
                continue
            if path.name.endswith(".mwm") and path.is_file():
                if any(world.exists() and path.samefile(world) for world in worlds):
                    raise OSError(f"{path} points to a bundled map")
                # Deduplicate linked directories. Replacing a file link detaches just that entry.
                maps.setdefault(directory.resolve() / path.name, path)
    return sorted(maps.values())


def process_mwm(generator, mwm, resources, root):
    print(f"Processing {mwm}", flush=True)
    # The generator rewrites the map's section directory in place. Keep the original readable
    # until the complete replacement is ready on the same filesystem.
    with TemporaryDirectory(dir=mwm.parent) as tmp:
        staged = Path(tmp) / mwm.name
        shutil.copyfile(mwm, staged)
        output = staged.relative_to(root).with_suffix("")
        # The generator uses --output as the temporary index prefix too.
        (Path(tmp) / output).parent.mkdir(parents=True)
        subprocess.run(
            [
                generator,
                f"--data_path={root}",
                f"--user_resource_path={resources}",
                f"--output={output}",
                "--generate_index=true",
                "--designer=true",
                f"--intermediate_data_path={tmp}{os.sep}",
            ],
            env=dict(
                os.environ, MWM_RESOURCES_DIR=str(resources), MWM_WRITABLE_DIR=str(root)
            ),
            check=True,
        )
        staged.replace(mwm)


def main(argv=None):
    args = sys.argv[1:] if argv is None else argv
    if len(args) < 4:
        print(__doc__, file=sys.stderr)
        return 1
    resources_dir, writable_dir, generator, latest, *relaunch = args
    try:
        resources, root = Path(resources_dir).resolve(), Path(writable_dir).resolve()
        # One extra map at a time bounds temporary disk usage and stops on the first failure.
        for mwm in find_all_mwms(root, resources, int(latest)):
            process_mwm(generator, mwm, resources, root)
        if relaunch:
            # The caller closes our pipes on exit. Preserve the app's original settings environment.
            devnull = subprocess.DEVNULL
            subprocess.Popen(relaunch, stdin=devnull, stdout=devnull, stderr=devnull)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print(error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
