#!/usr/bin/env bash
# Signs, notarizes, staples, and packages MegaDelay MD-1 macOS bundles (VST3, AU, Standalone).
#
# Local usage (reads ~/Documents/dev/AppleKeys/apple-signing.env by default):
#   ./scripts/sign-macos-release.sh <artefacts_dir> <output_zip>
#
# Example:
#   ./scripts/sign-macos-release.sh build/MegaDelay_artefacts/Release dist/MegaDelay-<version>-macos_arm64.zip
set -euo pipefail

if [[ $# -lt 2 ]]; then
  echo "Usage: $0 <artefacts_dir> <output_zip>" >&2
  exit 1
fi

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
ARTEFACTS_DIR="$1"
OUTPUT_ZIP="$2"
ENTITLEMENTS_APP="${REPO_ROOT}/entitlements/megadelay.entitlements"
ENTITLEMENTS_PLUGIN="${REPO_ROOT}/entitlements/megadelay-plugin.entitlements"

for ent in "${ENTITLEMENTS_APP}" "${ENTITLEMENTS_PLUGIN}"; do
  if [[ ! -f "${ent}" ]]; then
    echo "Error: entitlements file not found at ${ent}" >&2
    exit 1
  fi
done

for subdir in VST3 AU Standalone; do
  if [[ ! -d "${ARTEFACTS_DIR}/${subdir}" ]]; then
    echo "Error: missing ${ARTEFACTS_DIR}/${subdir}" >&2
    exit 1
  fi
done

APPLE_KEYS_DIR="${APPLE_KEYS_DIR:-$HOME/Documents/dev/AppleKeys}"
if [[ -z "${APP_IDENTITY:-}" && -f "${APPLE_KEYS_DIR}/apple-signing.env" ]]; then
  # shellcheck source=/dev/null
  source "${APPLE_KEYS_DIR}/apple-signing.env"
fi

TMP_DIR="$(mktemp -d)"
KC="${TMP_DIR}/megadelay-signing.keychain-db"
KPW="$(openssl rand -hex 16)"
ORIG_KCS=$(security list-keychains -d user | tr -d '"')

cleanup() {
  # shellcheck disable=SC2086
  security list-keychains -d user -s ${ORIG_KCS} >/dev/null 2>&1 || true
  security delete-keychain "${KC}" >/dev/null 2>&1 || true
  rm -rf "${TMP_DIR}"
}
trap cleanup EXIT

if [[ -n "${DEVID_PRIVATE_KEY:-}" && -f "${DEVID_PRIVATE_KEY}" ]]; then
  for f in "${DEVID_PRIVATE_KEY}" "${DEVID_CERT}" "${DEVID_INTERMEDIATE}"; do
    [[ -f "$f" ]] || { echo "Error: missing signing file: $f" >&2; exit 1; }
  done
  security create-keychain -p "${KPW}" "${KC}"
  security set-keychain-settings -lut 3600 "${KC}"
  security unlock-keychain -p "${KPW}" "${KC}"
  security import "${DEVID_INTERMEDIATE}" -k "${KC}" -T /usr/bin/codesign >/dev/null
  security import "${DEVID_CERT}" -k "${KC}" -T /usr/bin/codesign >/dev/null
  security import "${DEVID_PRIVATE_KEY}" -k "${KC}" -T /usr/bin/codesign >/dev/null
  security set-key-partition-list -S apple-tool:,apple:,codesign: -s -k "${KPW}" "${KC}" >/dev/null
  # shellcheck disable=SC2086
  security list-keychains -d user -s "${KC}" ${ORIG_KCS}
elif [[ -n "${DEVELOPER_ID_CERT_BASE64:-}" && -n "${DEVELOPER_ID_CERT_PASSWORD:-}" ]]; then
  P12_PATH="${TMP_DIR}/devid.p12"
  printf '%s' "${DEVELOPER_ID_CERT_BASE64}" | base64 --decode > "${P12_PATH}"
  chmod 600 "${P12_PATH}"
  security create-keychain -p "${KPW}" "${KC}"
  security set-keychain-settings -lut 3600 "${KC}"
  security unlock-keychain -p "${KPW}" "${KC}"
  security import "${P12_PATH}" -k "${KC}" -P "${DEVELOPER_ID_CERT_PASSWORD}" -T /usr/bin/codesign -T /usr/bin/security -f pkcs12 >/dev/null
  security set-key-partition-list -S apple-tool:,apple:,codesign: -s -k "${KPW}" "${KC}" >/dev/null
  # shellcheck disable=SC2086
  security list-keychains -d user -s "${KC}" ${ORIG_KCS}
  if [[ -z "${APP_IDENTITY:-}" ]]; then
    APP_IDENTITY="$(security find-identity -v -p codesigning "${KC}" | sed -n 's/.*"\(Developer ID Application:[^"]*\)".*/\1/p' | head -n 1)"
  fi
fi

if [[ -z "${APP_IDENTITY:-}" ]]; then
  APP_IDENTITY="$(security find-identity -v -p codesigning | sed -n 's/.*"\(Developer ID Application:[^"]*\)".*/\1/p' | head -n 1)"
fi

if [[ -z "${APP_IDENTITY:-}" ]]; then
  echo "Error: No 'Developer ID Application' identity found." >&2
  exit 1
fi

echo "==> Signing with identity: ${APP_IDENTITY}"

STAGE_DIR="${TMP_DIR}/stage_mac"
mkdir -p "${STAGE_DIR}"
cp -R "${ARTEFACTS_DIR}/VST3" "${STAGE_DIR}/"
cp -R "${ARTEFACTS_DIR}/AU" "${STAGE_DIR}/"
cp -R "${ARTEFACTS_DIR}/Standalone" "${STAGE_DIR}/"
HAS_CLAP=0
if [[ -d "${ARTEFACTS_DIR}/CLAP/MegaDelay MD-1.clap" ]]; then
  cp -R "${ARTEFACTS_DIR}/CLAP" "${STAGE_DIR}/"
  HAS_CLAP=1
fi

xattr -cr "${STAGE_DIR}"
find "${STAGE_DIR}" -name '._*' -delete

VST3_BUNDLE="${STAGE_DIR}/VST3/MegaDelay MD-1.vst3"
AU_BUNDLE="${STAGE_DIR}/AU/MegaDelay MD-1.component"
APP_BUNDLE="${STAGE_DIR}/Standalone/MegaDelay MD-1.app"
CLAP_BUNDLE="${STAGE_DIR}/CLAP/MegaDelay MD-1.clap"

BUNDLES=("${VST3_BUNDLE}" "${AU_BUNDLE}" "${APP_BUNDLE}")
if [[ "${HAS_CLAP}" -eq 1 ]]; then
  BUNDLES+=("${CLAP_BUNDLE}")
fi

for bundle in "${BUNDLES[@]}"; do
  if [[ "${bundle}" == "${APP_BUNDLE}" ]]; then
    BUNDLE_ENTITLEMENTS="${ENTITLEMENTS_APP}"
  else
    BUNDLE_ENTITLEMENTS="${ENTITLEMENTS_PLUGIN}"
  fi
  echo "==> Signing $(basename "${bundle}")..."
  # Sign any nested helper Mach-O binaries inside Contents/MacOS or Contents/Resources first
  while IFS= read -r -d '' macho; do
    codesign --force --timestamp --options runtime \
      --entitlements "${BUNDLE_ENTITLEMENTS}" \
      --sign "${APP_IDENTITY}" \
      "${macho}"
  done < <(find "${bundle}/Contents" -type f -perm +111 -print0 2>/dev/null)

  codesign --force --timestamp --options runtime \
    --entitlements "${BUNDLE_ENTITLEMENTS}" \
    --sign "${APP_IDENTITY}" \
    "${bundle}"

  codesign --verify --deep --strict --verbose=2 "${bundle}"
done

NOTARY_ZIP="${TMP_DIR}/MegaDelay-notary-submit.zip"
/usr/bin/ditto --norsrc -c -k "${STAGE_DIR}" "${NOTARY_ZIP}"

NOTARY_KEY_ID="${APP_STORE_CONNECT_KEY_ID:-${APPLE_NOTARY_KEY_ID:-}}"
NOTARY_ISSUER_ID="${APP_STORE_CONNECT_ISSUER_ID:-${APPLE_NOTARY_ISSUER_ID:-}}"
NOTARY_KEY_PATH="${APP_STORE_CONNECT_KEY_PATH:-}"

if [[ -z "${NOTARY_KEY_PATH}" && -n "${APPLE_NOTARY_KEY_BASE64:-}" ]]; then
  NOTARY_KEY_PATH="${TMP_DIR}/AuthKey.p8"
  printf '%s' "${APPLE_NOTARY_KEY_BASE64}" | base64 --decode > "${NOTARY_KEY_PATH}"
  chmod 600 "${NOTARY_KEY_PATH}"
fi

if [[ -n "${NOTARY_PROFILE:-}" ]]; then
  echo "==> Submitting to Apple Notary Service (profile: ${NOTARY_PROFILE})..."
  xcrun notarytool submit "${NOTARY_ZIP}" --keychain-profile "${NOTARY_PROFILE}" --wait
elif [[ -n "${NOTARY_KEY_PATH}" && -f "${NOTARY_KEY_PATH}" && -n "${NOTARY_KEY_ID}" && -n "${NOTARY_ISSUER_ID}" ]]; then
  echo "==> Submitting to Apple Notary Service (API key: ${NOTARY_KEY_ID})..."
  xcrun notarytool submit "${NOTARY_ZIP}" \
    --key "${NOTARY_KEY_PATH}" \
    --key-id "${NOTARY_KEY_ID}" \
    --issuer "${NOTARY_ISSUER_ID}" \
    --wait
else
  echo "Error: Missing notarization credentials (set APP_STORE_CONNECT_KEY_PATH/KEY_ID/ISSUER_ID or NOTARY_PROFILE)." >&2
  exit 1
fi

for bundle in "${BUNDLES[@]}"; do
  echo "==> Stapling & validating $(basename "${bundle}")..."
  if [[ "${bundle}" == *.clap ]]; then
    if xcrun stapler staple "${bundle}" 2>/dev/null; then
      xcrun stapler validate "${bundle}"
    else
      echo "    (stapler skipped on .clap bundle; notarization ticket is registered online with Apple)"
    fi
  else
    xcrun stapler staple "${bundle}"
    xcrun stapler validate "${bundle}"
  fi
done

echo "==> Assessing Gatekeeper on Standalone app..."
spctl --assess --type execute --verbose "${APP_BUNDLE}"

mkdir -p "$(dirname "${OUTPUT_ZIP}")"
rm -f "${OUTPUT_ZIP}"
/usr/bin/ditto --norsrc -c -k "${STAGE_DIR}" "${OUTPUT_ZIP}"

echo "==> Signed & notarized archive ready: ${OUTPUT_ZIP}"
