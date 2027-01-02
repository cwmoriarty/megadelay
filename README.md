<p align="center">
  <img src="./megadelay-dark.svg#gh-dark-mode-only" width="700" style="border:5px solid white">
  <img src="./megadelay-light.svg#gh-light-mode-only" width="700" style="border:5px solid black">
</p>

# MegaDelay MD-1

<img src="https://img.shields.io/github/v/release/cwmoriarty/megadelay">

Multi-tap delay (`2–16` taps, `1–9000 ms`) with per-tap, odd/even tap bus, feedback-loop, and master-wet `VST3`, `AudioUnit`, and `CLAP` plugin hosting, plus 64 curated era rigs (`16 Ancient`, `16 Vintage 80s`, `16 Modern`, `16 Avant-Garde`) across three views (`Faceplate`, `Taps & Tape`, and `Tone & Mod`).

See [GUIDE.md](./GUIDE.md) for controls, routing, and shortcuts.

### Architectures Covered
- **Ancient (16 rigs)**: Acoustic waveguides, magnetic drum echoes, endless tape loops, tube/FET preamps, oil-can modulation, spring tanks, negative-delay ADT, and rotary pitch heads.
- **Vintage 80s (16 rigs)**: Companded and raw bucket-brigade analog lines, through-zero modulation, 12-bit / 10-bit / 1-bit ADM digital rack delays, micro-pitch clusters, and lo-bit samplers.
- **Modern (16 rigs)**: Dual-channel stereo BBD, cascading series echoes, multi-tap reverse/pitch matrices, videotape & burned-oxide wear, CMOS clock-chaos delays, and multi-tap FX hosting.
- **Avant-Garde (16 rigs)**: 3-minute rolling history scanning, reel splice microsound, granular weave, 4-voice MPE Karplus 1V/Oct comb synthesis, tap-to-tap feedback portals, 16-step slicers, Hilbert frequency shifting, barberpole phasing, and triple-octave shimmer.

### Installation

- **macOS (Apple Silicon & Intel Universal, macOS 12+)**:
  Run `MegaDelay-<version>-macos_universal.pkg` (signed and Apple-notarized). Installs `VST3`, `AU`, `CLAP`, and `Standalone`.
- **Windows (x64, Windows 10/11)**:
  Run `MegaDelay-<version>-windows_x64-setup.exe`. Installs `VST3`, `CLAP`, `Standalone`, and the shared `MegaDelayScanner` helper.
- **Linux (x64, glibc 2.35+ / Ubuntu 22.04+, Debian 12+, Fedora, Arch)**:
  Extract `MegaDelay-<version>-linux_x64.tar.gz` and run `./install-linux.sh` (or `sudo ./install-linux.sh --system`).

### Uninstall & Troubleshooting

- **macOS**: Remove `MegaDelay MD-1.vst3` (`/Library/Audio/Plug-Ins/VST3`), `MegaDelay MD-1.component` (`/Library/Audio/Plug-Ins/Components`), `MegaDelay MD-1.clap` (`/Library/Audio/Plug-Ins/CLAP`), and `/Applications/MegaDelay MD-1.app`. To refresh Logic Pro / GarageBand's AU cache, run `killall -9 AudioComponentRegistrar`.
- **Windows**: Use Windows *Installed Apps / Add or Remove Programs* -> *MegaDelay MD-1*.
- **Linux**: Run `./uninstall-linux.sh` (or `sudo ./uninstall-linux.sh --system`).
- **Safe-Load & Diagnostics**: Hold `Shift` while opening a DAW session to skip loading third-party hosted plugins while preserving their exact saved state (`MISSING`). Use **Plugins -> Reset Blacklist** to rescan skipped plugins, or **Preset -> About -> Copy Diagnostics** when reporting an issue.
- **User Data Paths**:
  - macOS: `~/Library/Application Support/MegaDelay/`
  - Windows: `%APPDATA%\MegaDelay\`
  - Linux: `~/.config/MegaDelay/`

### License & Notices

Source code is licensed under [GPL-3.0-or-later](./LICENSE); compiled binaries linked against open-source JUCE 9 are distributed under [AGPL-3.0-or-later](./LICENSE). See [THIRD_PARTY_NOTICES.md](./THIRD_PARTY_NOTICES.md) for JUCE 9, CLAP, `clap-juce-extensions`, VST 3 SDK, and trademark notices.

> [!NOTE]
> 75% clunker engineered, 25% @cwmoriarty.

> [!CAUTION]
> TO PREVENT ELECTRIC SHOCK, DO NOT REMOVE COVER. <BR>
> NO USER-SERVICEABLE PARTS INSIDE.<BR>
> REFER SERVICING TO QUALIFIED<BR>
> SERVICE PERSONNEL.
