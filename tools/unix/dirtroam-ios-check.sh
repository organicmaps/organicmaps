#!/usr/bin/env bash
# Read-only preflight. Only print counts for identities and devices.
# Run from any directory. Pass --devices to also query Xcode's device services.
set -u -o pipefail
cd "$(dirname "$0")/../.." || exit 1
export GIT_OPTIONAL_LOCKS=0 GIT_NO_LAZY_FETCH=1
case "${1:-}" in
  ''|--devices) ;;
  *) echo "Uso: $0 [--devices]" >&2; exit 2 ;;
esac

blocked=0
block() { echo "FALTA  $1"; blocked=1; }
workspace=xcode/omim.xcworkspace
project=iphone/Maps/Maps.xcodeproj
scheme=OMaps
if [[ -s "$project/xcshareddata/xcschemes/DirtRoam.xcscheme" ]]; then scheme=DirtRoam; fi
[[ -s "$workspace/contents.xcworkspacedata" && -s "$project/xcshareddata/xcschemes/$scheme.xcscheme" ]] ||
  block "Revisa $workspace y el esquema $scheme."
if version=$(xcodebuild -version 2>/dev/null) && xcrun --sdk iphonesimulator --show-sdk-path >/dev/null 2>&1; then
  echo "OK     ${version%%$'\n'*} con SDK del simulador."
else
  block "Selecciona Xcode completo y revisa el SDK de iOS Simulator."
fi
if xcrun metal --version >/dev/null 2>&1; then
  echo "OK     Metal disponible."
else
  block "Revisa la herramienta Metal. Si falta, ejecuta xcodebuild -downloadComponent MetalToolchain"
fi

# Gitlinks must match the pinned commits, including nested dependencies.
if [[ -e .git ]] && modules=$(git submodule status --recursive 2>/dev/null) && [[ -n "$modules" ]]; then
  missing=$(printf '%s\n' "$modules" | awk '/^-/{n++} END{print n+0}')
  changed=$(printf '%s\n' "$modules" | awk '/^[+U]/{n++} END{print n+0}')
  echo "Git    $missing submódulos sin iniciar, $changed con otra revisión o conflicto."
  if (( changed > 0 )); then
    block "Revisa git submodule status --recursive y conserva tus cambios antes de actualizar."
  elif (( missing > 0 )); then
    block "Con red, ejecuta git submodule update --init --recursive --depth=1 --jobs=4"
  fi
else
  block "No se pudo verificar el clon con sus submódulos. Usa el repositorio Git completo."
fi
if ! python3 -B -c 'import sys; sys.exit(sys.version_info < (3, 11))' >/dev/null 2>&1; then
  echo "AVISO  Se recomienda Python 3.11 o posterior para las herramientas del proyecto."
fi
if [[ ! -s tools/python/twine/python_twine/twine_cli.py ]]; then
  echo "AVISO  Falta Twine. Para traducciones, ejecuta git submodule update --init --depth=1 -- tools/python/twine"
else
  echo "Textos  Valida con tools/unix/strings_validate_keys.sh y tools/unix/strings_validate_format.sh"
fi

# A signing identity alone does not establish that CarPlay has been provisioned.
if count=$(security find-identity -v -p codesigning 2>/dev/null | awk '/^[[:space:]]*[0-9]+\)/{n++} END{print n+0}'); then
  echo "Firma  $count identidades de firma válidas visibles en esta sesión. El simulador no requiere firma."
else
  echo "AVISO  No se pudo consultar el número de identidades de firma."
fi
if grep -Eq 'DEVELOPMENT_TEAM = 9Z6432XD7L|PRODUCT_BUNDLE_IDENTIFIER = app\.organicmaps' "$project/project.pbxproj" ||
   grep -Eq 'iCloud\.app\.organicmaps|applinks:omaps\.app' iphone/Maps/OMaps-*.entitlements; then
  echo "AVISO  Release conserva los ajustes de Organic Maps. Usa Debug y elige tu equipo en Xcode."
fi
if grep -q 'com.apple.developer.carplay-maps' iphone/Maps/DirtRoam-CarPlay.entitlements; then
  echo "Equipo  Para CarPlay físico confirma el permiso de navegación de Apple y el perfil del App ID de DirtRoam."
fi
if [[ ${1:-} == --devices ]]; then
  if ! xcrun xcdevice list --timeout 5 2>/dev/null | python3 -B -c '
import json, sys
devices = [d for d in json.load(sys.stdin) if d.get("available") and "iphone" in d.get("platform", "")]
physical = sum(not d["simulator"] for d in devices)
print(f"iOS    {physical} dispositivos y {len(devices) - physical} simuladores visibles en esta sesión.")
' 2>/dev/null; then
    echo "AVISO  No se pudo consultar la disponibilidad de dispositivos en Xcode."
  fi
fi
if (( blocked == 0 )); then
  echo "Abrir  open $workspace   (esquema $scheme, destino iPhone Simulator)"
fi
exit "$blocked"
