#!/usr/bin/env bash
# Uninstalls MegaDelay MD-1 on Linux (pass --system for system-wide uninstall).
set -euo pipefail

if [[ "${1:-}" == "--system" ]]; then
  rm -rf "/usr/lib/vst3/MegaDelay MD-1.vst3" \
         "/usr/lib/clap/MegaDelay MD-1.clap" \
         "/usr/local/bin/MegaDelay MD-1" \
         "/usr/local/libexec/megadelay" \
         "/usr/local/share/applications/megadelay-md1.desktop" \
         "/usr/local/share/licenses/megadelay"
else
  rm -rf "${HOME}/.vst3/MegaDelay MD-1.vst3" \
         "${HOME}/.clap/MegaDelay MD-1.clap" \
         "${HOME}/.local/bin/MegaDelay MD-1" \
         "${HOME}/.local/libexec/megadelay" \
         "${HOME}/.local/share/applications/megadelay-md1.desktop" \
         "${HOME}/.local/share/licenses/megadelay"
fi

echo "Removed MegaDelay MD-1 binaries and desktop entry."
echo "User presets and settings remain in ~/.config/MegaDelay if present."
