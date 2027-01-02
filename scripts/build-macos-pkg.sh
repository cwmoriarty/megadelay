#!/usr/bin/env bash
# Builds a macOS .pkg installer for MegaDelay MD-1 (VST3, AU, CLAP, Standalone).
#
# Usage:
#   ./scripts/build-macos-pkg.sh <artefacts_or_zip> <version> <output_pkg>
#
# Examples:
#   ./scripts/build-macos-pkg.sh dist/MegaDelay-2.0.1-macos_universal.zip 2.0.1 dist/MegaDelay-2.0.1-macos_universal.pkg
#   ./scripts/build-macos-pkg.sh build/MegaDelay_artefacts/Release 2.0.1 dist/MegaDelay-2.0.1-macos_universal.pkg
#
# Signing & Notarization:
#   Reads ~/Documents/dev/AppleKeys/apple-signing.env (or APPLE_KEYS_DIR) by default.
#   If developerID_installer.cer + developerID_installer.key (or DEVID_INSTALLER_CERT /
#   DEVID_INSTALLER_KEY, or an existing INSTALLER_IDENTITY in keychain) are available,
#   imports into a temporary keychain, signs with productsign, notarizes via notarytool,
#   and staples automatically. Otherwise produces an unsigned .pkg.
set -euo pipefail

if [[ $# -lt 3 ]]; then
  echo "Usage: $0 <artefacts_dir_or_signed_zip> <version> <output_pkg>" >&2
  exit 1
fi

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
INPUT_SRC="$1"
VERSION="$2"
OUTPUT_PKG="$3"

APPLE_KEYS_DIR="${APPLE_KEYS_DIR:-$HOME/Documents/dev/AppleKeys}"
if [[ -f "${APPLE_KEYS_DIR}/apple-signing.env" ]]; then
  # shellcheck source=/dev/null
  source "${APPLE_KEYS_DIR}/apple-signing.env"
fi

TMP_DIR="$(mktemp -d)"
KC="${TMP_DIR}/megadelay-pkg-signing.keychain-db"
KPW="$(openssl rand -hex 16)"
ORIG_KCS=()
while IFS= read -r kc_line; do
  kc_path="$(printf '%s' "${kc_line}" | sed 's/^[[:space:]]*"//; s/"[[:space:]]*$//')"
  [[ -n "${kc_path}" ]] && ORIG_KCS+=("${kc_path}")
done < <(security list-keychains -d user)
CREATED_KC=0

cleanup() {
  if [[ "${CREATED_KC}" -eq 1 ]]; then
    if [[ ${#ORIG_KCS[@]} -gt 0 ]]; then
      security list-keychains -d user -s "${ORIG_KCS[@]}" >/dev/null 2>&1 || true
    fi
    security delete-keychain "${KC}" >/dev/null 2>&1 || true
  fi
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
  if [[ -d "${INPUT_SRC}/CLAP/MegaDelay MD-1.clap" ]]; then
    cp -R "${INPUT_SRC}/CLAP" "${SRC_ROOT}/"
  fi
else
  echo "Error: input must be an artefacts directory or a .zip archive: ${INPUT_SRC}" >&2
  exit 1
fi

VST3_SRC="${SRC_ROOT}/VST3/MegaDelay MD-1.vst3"
AU_SRC="${SRC_ROOT}/AU/MegaDelay MD-1.component"
APP_SRC="${SRC_ROOT}/Standalone/MegaDelay MD-1.app"
CLAP_SRC="${SRC_ROOT}/CLAP/MegaDelay MD-1.clap"
HAS_CLAP=0
if [[ -d "${CLAP_SRC}" ]]; then
  HAS_CLAP=1
fi

for b in "${VST3_SRC}" "${AU_SRC}" "${APP_SRC}"; do
  if [[ ! -d "${b}" ]]; then
    echo "Error: missing bundle ${b}" >&2
    exit 1
  fi
done

# Detect supported architectures directly from the Standalone binary (arm64 vs arm64,x86_64)
APP_BIN="${APP_SRC}/Contents/MacOS/MegaDelay MD-1"
HOST_ARCHS="arm64"
if [[ -f "${APP_BIN}" ]]; then
  ARCH_LIST="$(lipo -archs "${APP_BIN}" 2>/dev/null || echo "arm64")"
  if [[ "${ARCH_LIST}" == *"arm64"* && "${ARCH_LIST}" == *"x86_64"* ]]; then
    HOST_ARCHS="arm64,x86_64"
  elif [[ "${ARCH_LIST}" == *"x86_64"* ]]; then
    HOST_ARCHS="x86_64"
  fi
fi

COMP_DIR="${TMP_DIR}/components"
mkdir -p "${COMP_DIR}"

build_nonreloc_pkg() {
  local bundle_src="$1"
  local identifier="$2"
  local install_loc="$3"
  local out_pkg="$4"
  local scripts_dir="${5:-}"
  local stage_root="${TMP_DIR}/pkgroot_${identifier}"
  local comp_plist="${TMP_DIR}/comp_${identifier}.plist"
  mkdir -p "${stage_root}"
  cp -R "${bundle_src}" "${stage_root}/"
  pkgbuild --analyze --root "${stage_root}" "${comp_plist}" >/dev/null
  /usr/libexec/PlistBuddy -c "Set :0:BundleIsRelocatable false" "${comp_plist}" >/dev/null 2>&1 || true
  if [[ -n "${scripts_dir}" && -d "${scripts_dir}" ]]; then
    pkgbuild --root "${stage_root}" \
      --component-plist "${comp_plist}" \
      --scripts "${scripts_dir}" \
      --identifier "${identifier}" \
      --version "${VERSION}" \
      --install-location "${install_loc}" \
      "${out_pkg}"
  else
    pkgbuild --root "${stage_root}" \
      --component-plist "${comp_plist}" \
      --identifier "${identifier}" \
      --version "${VERSION}" \
      --install-location "${install_loc}" \
      "${out_pkg}"
  fi
}

# Flush macOS AudioComponentRegistrar after AU upgrades so Logic/GarageBand see new parameters immediately
AU_SCRIPTS_DIR="${TMP_DIR}/au_scripts"
mkdir -p "${AU_SCRIPTS_DIR}"
cat > "${AU_SCRIPTS_DIR}/postinstall" <<'POSTEOF'
#!/bin/sh
killall -9 AudioComponentRegistrar >/dev/null 2>&1 || true
exit 0
POSTEOF
chmod +x "${AU_SCRIPTS_DIR}/postinstall"

echo "==> Building component packages for MegaDelay MD-1 ${VERSION} (${HOST_ARCHS}, CLAP=${HAS_CLAP})..."
build_nonreloc_pkg "${VST3_SRC}" "com.cwmoriarty.MegaDelay.vst3" "/Library/Audio/Plug-Ins/VST3" "${COMP_DIR}/MegaDelay-VST3.pkg"
build_nonreloc_pkg "${AU_SRC}" "com.cwmoriarty.MegaDelay.au" "/Library/Audio/Plug-Ins/Components" "${COMP_DIR}/MegaDelay-AU.pkg" "${AU_SCRIPTS_DIR}"

if [[ "${HAS_CLAP}" -eq 1 ]]; then
  build_nonreloc_pkg "${CLAP_SRC}" "com.cwmoriarty.MegaDelay.clap" "/Library/Audio/Plug-Ins/CLAP" "${COMP_DIR}/MegaDelay-CLAP.pkg"
fi

build_nonreloc_pkg "${APP_SRC}" "com.cwmoriarty.MegaDelay.standalone" "/Applications" "${COMP_DIR}/MegaDelay-Standalone.pkg"

# Always install LICENSE & THIRD_PARTY_NOTICES.md to disk for AGPLv3/MIT compliance
DOCS_STAGE="${TMP_DIR}/pkgroot_docs"
mkdir -p "${DOCS_STAGE}"
if [[ -f "${REPO_ROOT}/LICENSE" ]]; then cp "${REPO_ROOT}/LICENSE" "${DOCS_STAGE}/"; fi
if [[ -f "${REPO_ROOT}/THIRD_PARTY_NOTICES.md" ]]; then cp "${REPO_ROOT}/THIRD_PARTY_NOTICES.md" "${DOCS_STAGE}/"; fi
pkgbuild --root "${DOCS_STAGE}" \
  --identifier "com.cwmoriarty.MegaDelay.docs" \
  --version "${VERSION}" \
  --install-location "/Library/Application Support/CWMFX/MegaDelay" \
  "${COMP_DIR}/MegaDelay-Docs.pkg"

CLAP_LINE=""
CLAP_CHOICE=""
CLAP_PKGREF=""
if [[ "${HAS_CLAP}" -eq 1 ]]; then
  CLAP_LINE='    <line choice="choice_clap" />'
  CLAP_CHOICE='  <choice id="choice_clap" title="CLAP Plugin" description="Installs MegaDelay MD-1.clap into /Library/Audio/Plug-Ins/CLAP."><pkg-ref id="com.cwmoriarty.MegaDelay.clap" /></choice>'
  CLAP_PKGREF="  <pkg-ref id=\"com.cwmoriarty.MegaDelay.clap\" version=\"${VERSION}\">MegaDelay-CLAP.pkg</pkg-ref>"
fi

RES_DIR="${TMP_DIR}/resources"
mkdir -p "${RES_DIR}"
LICENSE_XML=""
README_XML=""
if [[ -f "${REPO_ROOT}/LICENSE" ]]; then
  cp "${REPO_ROOT}/LICENSE" "${RES_DIR}/LICENSE.txt"
  LICENSE_XML='  <license file="LICENSE.txt" />'
fi
if [[ -f "${REPO_ROOT}/THIRD_PARTY_NOTICES.md" ]]; then
  cp "${REPO_ROOT}/THIRD_PARTY_NOTICES.md" "${RES_DIR}/THIRD_PARTY_NOTICES.txt"
  README_XML='  <readme file="THIRD_PARTY_NOTICES.txt" />'
fi

DIST_XML="${TMP_DIR}/distribution.xml"
cat > "${DIST_XML}" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
  <title>MegaDelay MD-1 ${VERSION}</title>
  <organization>com.cwmoriarty</organization>
  <domains enable_localSystem="true" />
  <options customize="allow" require-scripts="false" hostArchitectures="${HOST_ARCHS}" />
${README_XML}
${LICENSE_XML}
  <choices-outline>
    <line choice="choice_vst3" />
    <line choice="choice_au" />
${CLAP_LINE}
    <line choice="choice_standalone" />
    <line choice="choice_docs" />
  </choices-outline>
  <choice id="choice_vst3" title="VST3 Plugin" description="Installs MegaDelay MD-1.vst3 into /Library/Audio/Plug-Ins/VST3.">
    <pkg-ref id="com.cwmoriarty.MegaDelay.vst3" />
  </choice>
  <choice id="choice_au" title="AudioUnit (AU) Plugin" description="Installs MegaDelay MD-1.component into /Library/Audio/Plug-Ins/Components.">
    <pkg-ref id="com.cwmoriarty.MegaDelay.au" />
  </choice>
${CLAP_CHOICE}
  <choice id="choice_standalone" title="Standalone App" description="Installs MegaDelay MD-1.app into /Applications.">
    <pkg-ref id="com.cwmoriarty.MegaDelay.standalone" />
  </choice>
  <choice id="choice_docs" title="Licenses &amp; Notices" visible="false" enabled="false" selected="true">
    <pkg-ref id="com.cwmoriarty.MegaDelay.docs" />
  </choice>
  <pkg-ref id="com.cwmoriarty.MegaDelay.vst3" version="${VERSION}">MegaDelay-VST3.pkg</pkg-ref>
  <pkg-ref id="com.cwmoriarty.MegaDelay.au" version="${VERSION}">MegaDelay-AU.pkg</pkg-ref>
${CLAP_PKGREF}
  <pkg-ref id="com.cwmoriarty.MegaDelay.standalone" version="${VERSION}">MegaDelay-Standalone.pkg</pkg-ref>
  <pkg-ref id="com.cwmoriarty.MegaDelay.docs" version="${VERSION}">MegaDelay-Docs.pkg</pkg-ref>
</installer-gui-script>
EOF

mkdir -p "$(dirname "${OUTPUT_PKG}")"
UNSIGNED_PKG="${TMP_DIR}/MegaDelay-${VERSION}-unsigned.pkg"

productbuild \
  --distribution "${DIST_XML}" \
  --resources "${RES_DIR}" \
  --package-path "${COMP_DIR}" \
  "${UNSIGNED_PKG}"

# Import Developer ID Installer cert + key into a temporary keychain when present locally
INST_CERT="${DEVID_INSTALLER_CERT:-${APPLE_KEYS_DIR}/developerID_installer.cer}"
INST_KEY="${DEVID_INSTALLER_KEY:-${APPLE_KEYS_DIR}/developerID_installer.key}"
INST_INTERMEDIATE="${DEVID_INTERMEDIATE:-${APPLE_KEYS_DIR}/DeveloperIDG2CA.cer}"

PRODUCTSIGN_KC_ARGS=()
if [[ -f "${INST_CERT}" && -f "${INST_KEY}" && -f "${INST_INTERMEDIATE}" ]]; then
  security create-keychain -p "${KPW}" "${KC}"
  CREATED_KC=1
  security set-keychain-settings -lut 3600 "${KC}"
  security unlock-keychain -p "${KPW}" "${KC}"
  security import "${INST_INTERMEDIATE}" -k "${KC}" -T /usr/bin/productsign >/dev/null
  security import "${INST_CERT}" -k "${KC}" -T /usr/bin/productsign >/dev/null
  security import "${INST_KEY}" -k "${KC}" -T /usr/bin/productsign >/dev/null
  security set-key-partition-list -S apple-tool:,apple:,productsign: -s -k "${KPW}" "${KC}" >/dev/null
  if [[ ${#ORIG_KCS[@]} -gt 0 ]]; then
    security list-keychains -d user -s "${KC}" "${ORIG_KCS[@]}"
  else
    security list-keychains -d user -s "${KC}"
  fi
  PRODUCTSIGN_KC_ARGS=(--keychain "${KC}")
  if [[ -z "${INSTALLER_IDENTITY:-}" ]]; then
    INSTALLER_IDENTITY="$(security find-identity -v -p basic "${KC}" 2>/dev/null | sed -n 's/.*"\(Developer ID Installer:[^"]*\)".*/\1/p' | head -n 1 || true)"
  fi
fi

if [[ -z "${INSTALLER_IDENTITY:-}" ]]; then
  INSTALLER_IDENTITY="$(security find-identity -v -p basic 2>/dev/null | sed -n 's/.*"\(Developer ID Installer:[^"]*\)".*/\1/p' | head -n 1 || true)"
fi

if [[ -n "${INSTALLER_IDENTITY:-}" ]]; then
  echo "==> Signing installer with: ${INSTALLER_IDENTITY}"
  rm -f "${OUTPUT_PKG}"
  productsign ${PRODUCTSIGN_KC_ARGS[@]+"${PRODUCTSIGN_KC_ARGS[@]}"} --sign "${INSTALLER_IDENTITY}" --timestamp "${UNSIGNED_PKG}" "${OUTPUT_PKG}"
  pkgutil --check-signature "${OUTPUT_PKG}"

  NOTARY_KEY_ID="${APP_STORE_CONNECT_KEY_ID:-${APPLE_NOTARY_KEY_ID:-}}"
  NOTARY_ISSUER_ID="${APP_STORE_CONNECT_ISSUER_ID:-${APPLE_NOTARY_ISSUER_ID:-}}"
  NOTARY_KEY_PATH="${APP_STORE_CONNECT_KEY_PATH:-}"
  if [[ -z "${NOTARY_KEY_PATH}" && -n "${APPLE_NOTARY_KEY_BASE64:-}" ]]; then
    NOTARY_KEY_PATH="${TMP_DIR}/AuthKey.p8"
    printf '%s' "${APPLE_NOTARY_KEY_BASE64}" | base64 --decode > "${NOTARY_KEY_PATH}"
    chmod 600 "${NOTARY_KEY_PATH}"
  fi

  NOTARIZED=0
  if [[ -n "${NOTARY_PROFILE:-}" ]]; then
    echo "==> Notarizing and stapling .pkg (profile: ${NOTARY_PROFILE})..."
    xcrun notarytool submit "${OUTPUT_PKG}" --keychain-profile "${NOTARY_PROFILE}" --wait
    xcrun stapler staple "${OUTPUT_PKG}"
    xcrun stapler validate "${OUTPUT_PKG}"
    NOTARIZED=1
  elif [[ -n "${NOTARY_KEY_PATH}" && -f "${NOTARY_KEY_PATH}" && -n "${NOTARY_KEY_ID}" && -n "${NOTARY_ISSUER_ID}" ]]; then
    echo "==> Notarizing and stapling .pkg..."
    xcrun notarytool submit "${OUTPUT_PKG}" \
      --key "${NOTARY_KEY_PATH}" \
      --key-id "${NOTARY_KEY_ID}" \
      --issuer "${NOTARY_ISSUER_ID}" \
      --wait
    xcrun stapler staple "${OUTPUT_PKG}"
    xcrun stapler validate "${OUTPUT_PKG}"
    NOTARIZED=1
  fi
  if [[ "${NOTARIZED}" -eq 1 ]]; then
    echo "==> Signed & notarized macOS installer ready: ${OUTPUT_PKG}"
  else
    echo "==> Signed (not notarized) macOS installer ready: ${OUTPUT_PKG}"
  fi
else
  cp "${UNSIGNED_PKG}" "${OUTPUT_PKG}"
  echo "==> Built unsigned macOS installer (set INSTALLER_IDENTITY or provide developerID_installer.cer/.key to sign): ${OUTPUT_PKG}"
fi
