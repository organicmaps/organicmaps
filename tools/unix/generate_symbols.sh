#!/usr/bin/env bash
set -euo pipefail

if ! command -v optipng >/dev/null; then
  echo "Install optipng to optimize the generated atlases." >&2
  exit 1
fi

OMIM_PATH="${OMIM_PATH:-$(cd "$(dirname "$0")/../.." && pwd)}"
DATA_PATH="${DATA_PATH:-$OMIM_PATH/data}"
if [[ -z "${SKIN_GENERATOR:-}" ]]; then
  BUILD_DIR="$OMIM_PATH/build"
  cmake -S "$OMIM_PATH" -B "$BUILD_DIR" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
  cmake --build "$BUILD_DIR" --target skin_generator_tool
  SKIN_GENERATOR="$BUILD_DIR/skin_generator_tool"
fi

"$SKIN_GENERATOR" --stylesDir "$DATA_PATH/styles/default" --outputDir "$DATA_PATH/symbols"
optipng -zc9 -zm8 -zs0 -f0 "$DATA_PATH"/symbols/*/{light,dark}/symbols.png
