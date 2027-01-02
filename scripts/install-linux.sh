#!/usr/bin/env bash
# Installs MegaDelay MD-1 (VST3, CLAP, Standalone, and MegaDelayScanner) on Linux.
# Usage:
#   ./install-linux.sh           # User-local install (~/.vst3, ~/.clap, ~/.local/bin, ~/.local/libexec/megadelay)
#   sudo ./install-linux.sh --system  # System-wide install (/usr/lib/vst3, /usr/lib/clap, /usr/local/bin, /usr/local/libexec/megadelay)
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SYSTEM_INSTALL=0
if [[ "${1:-}" == "--system" ]]; then
  SYSTEM_INSTALL=1
fi

if [[ "${SYSTEM_INSTALL}" -eq 1 ]]; then
  VST3_DIR="/usr/lib/vst3"
  CLAP_DIR="/usr/lib/clap"
  BIN_DIR="/usr/local/bin"
  LIBEXEC_DIR="/usr/local/libexec/megadelay"
  APP_DIR="/usr/local/share/applications"
  DOC_DIR="/usr/local/share/licenses/megadelay"
else
  VST3_DIR="${HOME}/.vst3"
  CLAP_DIR="${HOME}/.clap"
  BIN_DIR="${HOME}/.local/bin"
  LIBEXEC_DIR="${HOME}/.local/libexec/megadelay"
  APP_DIR="${HOME}/.local/share/applications"
  DOC_DIR="${HOME}/.local/share/licenses/megadelay"
fi

mkdir -p "${VST3_DIR}" "${CLAP_DIR}" "${BIN_DIR}" "${LIBEXEC_DIR}" "${APP_DIR}" "${DOC_DIR}"

if [[ -d "${SCRIPT_DIR}/VST3/MegaDelay MD-1.vst3" ]]; then
  rm -rf "${VST3_DIR}/MegaDelay MD-1.vst3"
  cp -R "${SCRIPT_DIR}/VST3/MegaDelay MD-1.vst3" "${VST3_DIR}/"
fi

if [[ -f "${SCRIPT_DIR}/CLAP/MegaDelay MD-1.clap" ]]; then
  cp "${SCRIPT_DIR}/CLAP/MegaDelay MD-1.clap" "${CLAP_DIR}/MegaDelay MD-1.clap"
fi

if [[ -f "${SCRIPT_DIR}/Standalone/MegaDelay MD-1" ]]; then
  install -m 755 "${SCRIPT_DIR}/Standalone/MegaDelay MD-1" "${BIN_DIR}/MegaDelay MD-1"
fi

SCANNER_SRC=""
for cand in "${SCRIPT_DIR}/Helper/MegaDelayScanner" "${SCRIPT_DIR}/Standalone/MegaDelayScanner" "${SCRIPT_DIR}/CLAP/MegaDelayScanner"; do
  if [[ -f "${cand}" ]]; then
    SCANNER_SRC="${cand}"
    break
  fi
done
if [[ -n "${SCANNER_SRC}" ]]; then
  install -m 755 "${SCANNER_SRC}" "${LIBEXEC_DIR}/MegaDelayScanner"
fi

for doc in LICENSE THIRD_PARTY_NOTICES.md; do
  if [[ -f "${SCRIPT_DIR}/${doc}" ]]; then
    cp "${SCRIPT_DIR}/${doc}" "${DOC_DIR}/${doc}"
  fi
done

cat > "${APP_DIR}/megadelay-md1.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=MegaDelay MD-1
Comment=Multi-tap delay with per-tap VST3 and CLAP plugin hosting
Exec="${BIN_DIR}/MegaDelay MD-1"
Categories=AudioVideo;Audio;Music;
Terminal=false
EOF

echo "Installed MegaDelay MD-1:"
echo "  VST3:    ${VST3_DIR}/MegaDelay MD-1.vst3"
echo "  CLAP:    ${CLAP_DIR}/MegaDelay MD-1.clap"
echo "  App:     ${BIN_DIR}/MegaDelay MD-1"
echo "  Scanner: ${LIBEXEC_DIR}/MegaDelayScanner"
