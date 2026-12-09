#!/usr/bin/env bash
# Builds a macOS .pkg installer for MegaDelay MD-1 (VST3, AU, Standalone).
#
# Usage:
#   ./scripts/build-macos-pkg.sh <artefacts_or_zip> <version> <output_pkg>
#
# Examples:
#   ./scripts/build-macos-pkg.sh dist/MegaDelay-1.7.0-macos_arm64.zip 1.7.0 dist/MegaDelay-1.7.0-macos_arm64.pkg
#   ./scripts/build-macos-pkg.sh build/MegaDelay_artefacts/Release 1.7.0 dist/MegaDelay-1.7.0-macos_arm64.pkg
#
# If INSTALLER_IDENTITY (a "Developer ID Installer" cert) is set in the environment
# or in ~/Documents/dev/AppleKeys/apple-signing.env, the .pkg is signed, notarized,
# and stapled automatically. Otherwise an unsigned .pkg is produced.
set -euo pipefail

if [[ $# -lt 3 ]]; then
  echo "Usage: $0 <artefacts_dir_or_signed_zip> <version> <output_pkg>" >&2
  exit 1
fi

INPUT_SRC="$1"
VERSION="$2"
OUTPUT_PKG="$3"

APPLE_KEYS_DIR="${APPLE_KEYS_DIR:-$HOME/Documents/dev/AppleKeys}"
if [[ -f "${APPLE_KEYS_DIR}/apple-signing.env" ]]; then
  # shellcheck source=/dev/null
  source "${APPLE_KEYS_DIR}/apple-signing.env"
fi

TMP_DIR="$(mktemp -d)"
cleanup() {
  rm -rf "${TMP_DIR}"
}
trap cleanup EXIT

SRC_ROOT="${TMP_DIR}/src"
mkdir -p "${SRC_ROOT}"

if [[ -f "${INPUT_SRC}" && "${INPUT_SRC}" == *.zip ]]; then
  /usr/bin/ditto -x -k "${INPUT_SRC}" "${SRC_ROOT}"
elif [[ -d "${INPUT_SRC}" ]]; then
  cp -R "${INPUT_SRC}/VST3" "${SRC_ROOT}/"
  cp -R "${INPUT_SRC}/AU" "${SRC_ROOT}/"
  cp -R "${INPUT_SRC}/Standalone" "${SRC_ROOT}/"
else
  echo "Error: input must be an artefacts directory or a .zip archive: ${INPUT_SRC}" >&2
  exit 1
fi

VST3_SRC="${SRC_ROOT}/VST3/MegaDelay MD-1.vst3"
AU_SRC="${SRC_ROOT}/AU/MegaDelay MD-1.component"
APP_SRC="${SRC_ROOT}/Standalone/MegaDelay MD-1.app"

for b in "${VST3_SRC}" "${AU_SRC}" "${APP_SRC}"; do
  if [[ ! -d "${b}" ]]; then
    echo "Error: missing bundle ${b}" >&2
    exit 1
  fi
done

COMP_DIR="${TMP_DIR}/components"
mkdir -p "${COMP_DIR}"

echo "==> Building component packages for MegaDelay MD-1 ${VERSION}..."
pkgbuild --component "${VST3_SRC}" \
  --identifier "com.cwmoriarty.MegaDelay.vst3" \
  --version "${VERSION}" \
  --install-location "/Library/Audio/Plug-Ins/VST3" \
  "${COMP_DIR}/MegaDelay-VST3.pkg"

pkgbuild --component "${AU_SRC}" \
  --identifier "com.cwmoriarty.MegaDelay.au" \
  --version "${VERSION}" \
  --install-location "/Library/Audio/Plug-Ins/Components" \
  "${COMP_DIR}/MegaDelay-AU.pkg"

pkgbuild --component "${APP_SRC}" \
  --identifier "com.cwmoriarty.MegaDelay.standalone" \
  --version "${VERSION}" \
  --install-location "/Applications" \
  "${COMP_DIR}/MegaDelay-Standalone.pkg"

DIST_XML="${TMP_DIR}/distribution.xml"
cat > "${DIST_XML}" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
  <title>MegaDelay MD-1 ${VERSION}</title>
  <organization>com.cwmoriarty</organization>
  <domains enable_localSystem="true" />
  <options customize="allow" require-scripts="false" hostArchitectures="arm64" />
  <choices-outline>
    <line choice="choice_vst3" />
    <line choice="choice_au" />
    <line choice="choice_standalone" />
  </choices-outline>
  <choice id="choice_vst3" title="VST3 Plugin" description="Installs MegaDelay MD-1.vst3 into /Library/Audio/Plug-Ins/VST3.">
    <pkg-ref id="com.cwmoriarty.MegaDelay.vst3" />
  </choice>
  <choice id="choice_au" title="AudioUnit (AU) Plugin" description="Installs MegaDelay MD-1.component into /Library/Audio/Plug-Ins/Components.">
    <pkg-ref id="com.cwmoriarty.MegaDelay.au" />
  </choice>
  <choice id="choice_standalone" title="Standalone App" description="Installs MegaDelay MD-1.app into /Applications.">
    <pkg-ref id="com.cwmoriarty.MegaDelay.standalone" />
  </choice>
  <pkg-ref id="com.cwmoriarty.MegaDelay.vst3" version="${VERSION}">MegaDelay-VST3.pkg</pkg-ref>
  <pkg-ref id="com.cwmoriarty.MegaDelay.au" version="${VERSION}">MegaDelay-AU.pkg</pkg-ref>
  <pkg-ref id="com.cwmoriarty.MegaDelay.standalone" version="${VERSION}">MegaDelay-Standalone.pkg</pkg-ref>
</installer-gui-script>
EOF

mkdir -p "$(dirname "${OUTPUT_PKG}")"
UNSIGNED_PKG="${TMP_DIR}/MegaDelay-${VERSION}-unsigned.pkg"

productbuild \
  --distribution "${DIST_XML}" \
  --package-path "${COMP_DIR}" \
  "${UNSIGNED_PKG}"

if [[ -z "${INSTALLER_IDENTITY:-}" ]]; then
  INSTALLER_IDENTITY="$(security find-identity -v -p basic 2>/dev/null | sed -n 's/.*"\(Developer ID Installer:[^"]*\)".*/\1/p' | head -n 1 || true)"
fi

if [[ -n "${INSTALLER_IDENTITY:-}" ]]; then
  echo "==> Signing installer with: ${INSTALLER_IDENTITY}"
  productsign --sign "${INSTALLER_IDENTITY}" --timestamp "${UNSIGNED_PKG}" "${OUTPUT_PKG}"
  pkgutil --check-signature "${OUTPUT_PKG}"

  NOTARY_KEY_ID="${APP_STORE_CONNECT_KEY_ID:-${APPLE_NOTARY_KEY_ID:-}}"
  NOTARY_ISSUER_ID="${APP_STORE_CONNECT_ISSUER_ID:-${APPLE_NOTARY_ISSUER_ID:-}}"
  NOTARY_KEY_PATH="${APP_STORE_CONNECT_KEY_PATH:-}"
  if [[ -n "${NOTARY_KEY_PATH}" && -f "${NOTARY_KEY_PATH}" && -n "${NOTARY_KEY_ID}" && -n "${NOTARY_ISSUER_ID}" ]]; then
    echo "==> Notarizing and stapling .pkg..."
    xcrun notarytool submit "${OUTPUT_PKG}" \
      --key "${NOTARY_KEY_PATH}" \
      --key-id "${NOTARY_KEY_ID}" \
      --issuer "${NOTARY_ISSUER_ID}" \
      --wait
    xcrun stapler staple "${OUTPUT_PKG}"
    xcrun stapler validate "${OUTPUT_PKG}"
  fi
else
  cp "${UNSIGNED_PKG}" "${OUTPUT_PKG}"
  echo "==> Built unsigned macOS installer (set INSTALLER_IDENTITY to sign): ${OUTPUT_PKG}"
fi
