"""Run python3 iphone/Maps/Resources/MapStyles/generate.py [--check] after a map style update."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
DATA = ROOT / "data"

# MapCSS roles, light and dark. The inherited selectors retain all zoom, access, dash and opacity rules.
PALETTE = {
    "background": ("F5F5F3", "202329"),
    "green0": ("E2E8CA", "252B31"),
    "green1": ("D9E4BE", "272F34"),
    "green1b": ("D2E0B7", "293236"),
    "green2": ("CBDFB3", "2B3438"),
    "green3": ("BFD8A9", "2C373A"),
    "green4": ("B4D1A1", "2D3A3E"),
    "green5": ("A6C897", "303E41"),  # landuse=forest
    "forest": ("9BC18F", "334346"),
    "green6": ("739C70", "415253"),
    "track": ("424C50", "E3E6EC"),
    "path": ("525E65", "C9D0DB"),
    "path_expert": ("664836", "E5C09B"),
    "footway": ("697475", "B9C3CD"),
    "trunk0": ("858A87", "929AA7"),
    "trunk1": ("8B908D", "8D97A3"),
    "primary0": ("90948E", "88929F"),
    "primary1": ("959994", "838E9B"),
    "primary2": ("999D99", "7E8997"),
    "secondary0": ("9FA49F", "798390"),
    "secondary1": ("A5AAA5", "747E8B"),
    "tertiary": ("AEB2AE", "6D7784"),
    "residential": ("B9BDB8", "656F7D"),
    "trunk_tunnel": ("A5ABA7", "6D7784"),
    "primary_tunnel": ("ADB2AE", "656F7D"),
    "secondary_tunnel": ("B9BDB8", "606877"),
    "isoline1000": ("94714E", "CEC1A0"),
    "isoline500": ("987856", "C7BB9B"),
    "isoline100": ("A18361", "BDB397"),
    "isoline50": ("AA8D6A", "AEA88E"),
    "isoline10": ("B09879", "A59F87"),
    "label_isoline1000": ("674E36", "DFD3B8"),
    "label_isoline500": ("674E36", "DFD3B8"),
    "label_isoline100": ("70563D", "D6CBAE"),
    "label_isoline50": ("775E44", "CDC4A9"),
    "label_isoline10": ("775E44", "CDC4A9"),
}


def generate(stage: Path, check: bool) -> None:
    # Kothic rewrites priority files and color tables, so keep every input in a private staging tree.
    shutil.copytree(DATA / "styles", stage / "styles")
    for name in ("mapcss-mapping.csv", "mapcss-dynamic.txt"):
        shutil.copyfile(DATA / name, stage / name)
    for index, variant in enumerate(("light", "dark")):
        colors = stage / "styles" / "outdoors" / variant / "colors.mapcss"
        with colors.open("a", encoding="utf-8") as output:
            for role, pair in PALETTE.items():
                output.write(f"\n@{role}: #{pair[index]};")
            output.write("\n")

    env = dict(os.environ, OMIM_PATH=str(ROOT), DATA_PATH=str(stage))
    subprocess.run([ROOT / "tools/unix/generate_drules.sh"], env=env, check=True)
    for name in ("drules_default.bin", "drules_vehicle.bin", "types.txt", "classificator.txt", "patterns.txt"):
        if (stage / name).read_bytes() != (DATA / name).read_bytes():
            raise SystemExit(f"Unexpected difference in {name}. Check the shared style sources and Kothic version.")
    for name in ("drules_outdoors.bin", "colors.txt"):
        if check:
            if (stage / name).read_bytes() != (HERE / name).read_bytes():
                raise SystemExit(f"Regenerate the iOS map resources. {name} is out of date.")
        else:
            shutil.copyfile(stage / name, HERE / name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Check the bundled resources without writing them")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as temporary:
        generate(Path(temporary), args.check)
