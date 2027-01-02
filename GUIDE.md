# MegaDelay MD-1 — User Guide

Quick reference for controls, routing, and shortcuts in **MegaDelay MD-1** (`VST3`, `AU`, `CLAP`, `Standalone`) — covering all 3 views (`Faceplate`, `Taps & Tape`, `Tone & Mod`), 64 curated era Pedal Rigs (`16 Ancient`, `16 Vintage 80s`, `16 Modern`, `16 Avant-Garde`), crash-isolated per-tap / odd-bus / even-bus / feedback-loop / master-wet `VST3` / `AU` / `CLAP` hosting with missing-plugin state preservation, lock-free lazy memory allocation, antialiased ADAA1 + delay-aligned `HQ 2x` oversampling, native CLAP modulation / remote controls / preset discovery, drag-and-drop loading, and lock-aware randomization.

## Top Bar & 3-View Navigation Rail
- **Mega Delay MD-1 Badge**: Click to jump straight to the **Tape Loop** / **Schematic** routing view.
- **Time / Feedback / Mix**: Base delay time (`1–9000 ms`), repeat level (`0–120%`), and dry/wet balance (`0–100%`). When host BPM sync is on (`Tone & Mod -> Core -> Dynamics & Timing`), base delay follows your DAW tempo and falls back to `Time` if the host reports no BPM.
- **Parallel / Serial**: Feed every active tap directly from the input (`Parallel`) or chain each tap into the next (`Serial`). You can also mix Parallel and Serial per tap on each strip.
- **Kill Dry & Trails**: `Kill Dry` mutes the dry path for aux/send buses. `Trails` lets repeats decay naturally when bypassed. Host bypass still passes dry audio through even with `Kill Dry` on.
- **FB Tap (`Last` / `All`)**: `Last` feeds back only the final active tap; `All` recirculates every active tap together (level-normalized by active tap count).
- **`-` / `Taps` / `+`**: Set active playheads from `2` to `16`.
- **Row / Column Button** (next to `Taps`): Switches between horizontal rack strips and vertical console columns. In the routing view, it toggles between **Tape Loop** and **Schematic**.
- **3-View Navigation Rail** (directly beneath the Top Bar):
  - **Left**: `Faceplate` (7-knob Stompbox rig view), `Taps & Tape` (tap strips, timeline, tape loop, schematic; LED lights when any plugin is hosted), and `Tone & Mod` (4-tab hardware rack; LED lights whenever any global tone, wear, modulation, pitch, or memory stage is active).
  - **Right (Context Sub-Controls)**:
    - In **`Faceplate`**: `Ancient`, `Vintage 80s`, `Modern`, `Avant-Garde` — click to jump to or step through that era's 16 curated rigs.
    - In **`Taps & Tape`**: `Strips`, `Tape Loop`, `Schematic`, and `Inserts` (opens **Global Inserts** for `Feedback Loop`, `Odd Taps`, `Even Taps`, and `Master Wet`).
    - In **`Tone & Mod`**: `Core`, `Tape & Space`, `Mod & Pitch`, `Memory & Lab` — each tab carries a live green active-stage LED.
- **Preset**: Open the searchable **Preset & Rig Browser** (`Cmd+K` / `Ctrl+K`) to search, filter by era, star favorites, **Mutate** (subtle variation), **Random** (bounded full randomization), and audition all 64 curated **Pedal Rigs**, 10 factory presets, and `.mdpreset` user presets (also indexed natively in CLAP hosts via `clap.preset-discovery-factory/2` and `clap.preset-load/2`); reset cleanly with **Init (Default)**; toggle **Rig View (Stompbox)**; open **Edit Rig Macros...**; adjust **View** (`UI Zoom 75%–150%` and `Dark Studio` / `Light Aluminum` theme); toggle **Lock Time / Mix / Taps** (respected by Mutate and Randomize as well as preset/rig swaps); view **About & Licenses...**; or save, load, import, export, and delete presets.
- **File Drag & Drop**: Drag a `.vst3`, `.component` (macOS), or `.clap` bundle directly onto any tap strip, timeline handle, routing tap card, or routing `ODD:` / `EVEN:` bus pill to load it into that slot, onto the `Tone & Mod` rack to load it into the **Master Wet** insert, or onto the Stompbox faceplate to load it into **Tap 01**. Drag a `.mdpreset` file anywhere onto the window to load it. MegaDelay rejects self-hosting attempts.
- **Undo / Redo (`<` / `>`)**: Step backward (`Cmd+Z` / `Ctrl+Z`) and forward (`Cmd+Shift+Z` / `Ctrl+Y`) through parameter edits, tap edits, randomizations, and preset/rig loads without unloading hosted plugins.
- **A/B Compare (`A` / `B` & `A>B` / `B>A`)**: Instant full-state comparison between two parameter/rig slots while keeping hosted tap and global plugins loaded. Right-click `A` / `B` to MIDI-learn a footswitch (`A/B Channel Switch`).
- **MIDI**: Open the **MIDI CC & Expression Map** to learn MIDI CCs, bind expression pedal (`CC 11`), or assign momentary and footswitch targets (`WARP`, `Rubber`, `Brake`, `A/B Channel Switch`, `Tap Tempo`). Right-click `Time`, `Feedback`, `Mix`, `A/B`, or any Stompbox knob, `TAP`, or `WARP` switch for quick MIDI Learn.
- **Plugins**: Scan `VST3` / `AudioUnit` / `CLAP` folders (including `CLAP_PATH`) in an isolated **`MegaDelayScanner`** helper process (crashing or hung third-party plugins are caught and skipped without taking down your DAW), and toggle which plugins appear in `Load` menus. On first run with no scanned plugins, the tap quick-loader offers a direct **Scan Plugins Now...** button. If a saved DAW project references a hosted plugin that is not installed on the current machine, MegaDelay displays an amber `! <PluginName>` / `MISSING` indicator and preserves the plugin's exact state chunk across save/load cycles until you replace or clear the slot. **Safe-Load Crash Guard**: if a third-party plugin crashes while opening a saved DAW project, reopening the project automatically skips that plugin into preserved `MISSING` mode so your project stays recoverable; you can also hold `Shift` while opening a project to skip loading all hosted plugins without losing their saved state. Supports `Mono`, `Mono -> Stereo`, and `Stereo` bus layouts plus optional external stereo/mono sidechain.
- **CLAP Modulation, Indication & Remote Controls**: In CLAP hosts (Bitwig Studio, REAPER), 150 expressive global and per-tap continuous parameters (including `OUT DB` master trim) accept non-destructive `CLAP_EVENT_PARAM_MOD` modulation (shown live as colored modulation arcs/bars alongside automation/mapping pips via `clap.param-indication`), and 4 controller pages are exposed via `clap.remote-controls` (Page 1 updates dynamically to match the active Pedal Rig). Hosted `.clap` plugins with modulatable parameters also receive non-destructive `CLAP_EVENT_PARAM_MOD` when driven by MegaDelay's `MACRO` slider.
- **LIM, Panic & Stereo `IN` / `OUT` VFD Meter**: `LIM` lights when the `-0.3 dBFS` brickwall limiter catches hot feedback. `Panic` clears all delay buffers immediately. The recessed 4-bar VFD meter beside `Panic` shows real-time stereo `IN` and `OUT` levels with peak hold and red clip indicators.

## Timeline, Tape Loop & Shortcuts
- **Drag Taps & Curve Brush (Timeline)**: Drag any tap flag left or right for continuous millisecond placement, or up and down for level (compensated for `TAPER` and accent curves). Hold `Shift` while dragging to snap to musical subdivisions. Hold `Alt` / `Option` and drag across the timeline to sweep-paint tap levels across all active taps in one smooth curve. Each panned tap shows a stereo balance micro-bar beneath its badge, with a live phosphor input-flux trace along the timeline floor.
- **Tape Loop & Schematic Routing Views**:
  - **Tape Loop View**: Displays a wide endless-tape transport with dual aluminum reels, a live scrolling magnetic tape-signal flux ribbon along the playback span, a calibrated non-linear bottom sliding rail, unobstructed serial jumper arcs, and curved output patch cables fanned into `(+) -> OUTPUT`:
    - **Drag any head** left or right along the rail to change its delay time without grab-offset jumps (`Shift-drag` snaps to subdivisions and lights the live callout badge).
    - **Click any card-docked `MS` tab** (above each tap card) to type an exact millisecond value; **`Shift-click`** to quantize to the nearest subdivision.
    - **Drag any card** up or down to adjust its level, or single-click the card to rename the tap.
  - **Clickable `ODD:` / `EVEN:` Bus Pills**: In both Schematic and Tape Loop views, active (or missing) `ODD:` and `EVEN:` bus inserts appear as clickable pills — click to open the hosted plugin GUI (or open `Global Inserts` when missing/empty), or drag a plugin bundle directly onto either pill.

## Pedal Rigs & Stompbox Faceplate (`Faceplate` / `Preset -> Pedal Rigs`)
Sixty-four curated circuit profiles grouped chronologically into four eras (`16 Ancient`, `16 Vintage 80s`, `16 Modern`, `16 Avant-Garde`) voice MegaDelay MD-1 across hardware, studio rack, and modular delay architectures while keeping any hosted VST3/AU/CLAP plugins intact:
1. **Ancient (16 rigs)** — Acoustic waveguides, oil-can delays, tube/tape/magnetic drum units, spring tanks, and early studio tape physics (`3-Head Endless Tape`, `4-Head Magnetic Drum`, `Dark Oil Can`, `Acoustic Tube Delay`, `Negative Reel ADT`, `7.5 IPS Studio Tape`, `Spring Tank Echo`, `Rotary Drum Pitch`, `Vintage Analog Chorus`, `Tube 24dB Ladder`, and more).
2. **Vintage 80s (16 rigs)** — Bucket-brigade analog pedals and early 1-bit/10-bit/12-bit rack digital units (`Compact 300ms Analog`, `Warm Modulated BBD`, `Raw 512-Stage BBD`, `Through-Zero BBD`, `12-Bit Studio Rack`, `Ducked Stereo Rack`, `1-Bit ADM Rack`, `Micro-Pitch Cluster`, `Zero-Cross Pitch`, `8-Sec Lo-Bit Sampler`, and more).
3. **Modern (16 rigs)** — Dual-channel stereo BBD, cascading halo, reverse multi-tap, videotape/burned-oxide, and multi-tap hosting rigs (`Dual MN3005 BBD`, `Cross-BBD Chaos`, `Dual Series Halo`, `Multi-Tap Reverse`, `Dark Carbon BBD`, `Octave Glide Analog`, `PT2399 Master Fuzz`, `Videotape Lo-Fi`, `Dual-Engine 2xN`, `Multi-Tap FX Host`, `Dual Channel Digital`, `16-Tap Early Room`, and more).
4. **Avant-Garde (16 rigs)** — Rolling memory, microsound reel slicing, Karplus 1V/Oct comb, tap portals, granular weave, chaotic attractors, and spectral shifting (`3-Min Rolling Memory`, `Reel Gene Splice`, `Granular Mosaic Cloud`, `Karplus 1V/Oct Comb`, `Tuned Tap Portals`, `Cross-Tap Grain Weave`, `16-Step Stereo Slicer`, `Quantized Tap Scanner`, `Robot Seq & 2x Blur`, `CD-Skip & A-Law RAM`, `Lorenz Chaos BBD`, `Hilbert Linear Shift`, `Barberpole Dimension`, `Triple Octave Choir`, and more).

- **Backward-Compatible Project Recall**: DAW sessions saved with earlier versions automatically re-link built-in rigs by name; retired rigs preserve their exact saved `<RigProfile>` as custom rigs.

- **Lock Time / Mix / Taps**: Turn on from the `Preset` menu or the faceplate `Lock` switch to keep your delay time, sync mode, mix, `Kill Dry`, and tap count while swapping rigs or presets.
- **Automatable Rig Macros (`rigMacro0`–`rigMacro3`)**: Each rig maps 4 host-automatable macro parameters to multi-parameter curves (including active-tap wildcards). Automation runs headless even with the editor closed.
- **Rig View (Stompbox) & Custom Rig Macro Editor**: Open via `Preset -> Rig View (Stompbox)` for a compact 7-knob faceplate (`Time`, `Feedback`, `Mix`, plus 4 named rig macros), `<` / `>` rig arrows, `Browse`, `Edit`, 1-click favorite star (`★`), `Par` / `Ping` / `Ser` routing switches, `Lock`, live VFD readout with real-time phosphor signal scope, tempo-synced `TAP` LED, and `TAP` / `WARP` footswitches. Click **`Edit`** (or `Preset -> Edit Rig Macros...`) to rename the rig and subtitle, remap all 4 macro knobs with custom `Min%`/`Max%` ranges (including inverted ranges), apply live, or export as a `.mdpreset` file. Click **`Dive In`** to return to the full 16-tap rack editor.
- **UI Zoom & Theme (`Preset -> View`)**: Scale the plugin window cleanly (`75%`, `100%`, `125%`, `150%`, composed with host DPI scaling) or switch between **Dark Studio** and **Light Aluminum** themes. Both preferences persist across sessions.
- **Custom `.mdpreset` Rigs**: Saving a preset while a rig is active embeds its `<RigProfile>` XML block (name, subtitle, and 4 macro target lists) for round-trip recall and sharing.
- **Type Exact Milliseconds (Strips)**: Double-click any tap's `MS` readout to enter an exact value (e.g. `375` or `142.5`). Picking a subdivision restores ratio timing.
- **Rename a Tap**: Single-click a tap's name (on its strip, timeline flag, or routing node) to give it a custom label.
- **Quick Plugin Load / Clear / Open**:
  - Click the numbered tap badge (`01`–`16`) to load a plugin (or clear a loaded one).
  - Double-click an empty tap strip or timeline flag to open the filterable `Load` menu, or double-click a loaded tap to open its plugin GUI.
- **Local Tap Tempo Selection**: Clicking any tap strip selects it as the target when `Tone & Mod -> Core -> Dynamics & Timing` `Tap Mode` is set to `Tap`.

## Per-Tap Strips (`DLY` / `FX` / `VOX` / `MOD`)
- **Delay View (default)**:
  - **Input Route Icon**: Toggle an individual tap (`02`–`16`) between direct input (`Parallel`) and previous-tap feed (`Serial`).
  - **Subdivision & `MS`**: Musical ratio selector plus live effective delay readout.
  - **`Ø` / `M` / `S`**: Phase invert, mute, and solo per tap.
- **FX View** (click `FX` — switches to `DLY` while open):
  - **`Load` / `Clear`**: Pick a `VST3`, `AU`, or `CLAP` plugin with type-to-filter search; displays live per-tap CPU `%` and RAM `MB`.
  - **Moon Icon / `BYP` / `GUI`**: Auto-sleep hosted plugin on silence (`-80 dB`), bypass the hosted plugin, or open/close its editor window.
  - **`VOX`**: Expands per-tap voicing controls:
    - **`REV` & `PITCH`**: Reverse playhead grain and chromatic pitch shift (`-12`, `-7`, `-5`, `0`, `+5`, `+7`, `+12`).
    - **`FLT`**: Switch per-tap filters between `12DB` HP/LP and resonant `24LP`, `24BP`, or `24HP` ladders.
    - **`BAND` & `CH`**: Per-tap crossover band (`Auto`, `Full`, `Low`, `High`) and stereo channel (`Auto`, `L/R`, `Mid`, `Side`, `Ping`).
    - **`MAC`**: Pick which hosted plugin parameter this tap sweeps with the global `MACRO` slider, plus `Min %` and `Max %` (set `Min > Max` to invert).
    - **`MOD`**: Opens per-tap filter response curve, harmony, playhead, and assignable modulation controls:
      - **Live Filter Curve Preview**: Real-time `20 Hz–20 kHz` SVF response display synced to the tap's `LPF`, `HPF`, `RES`, and `FLT` mode.
      - **`DEGREE`**: Diatonic scale degree (`-7` to `+7`), quantized to the global `Scale` and `Root` in `Tone & Mod -> Mod & Pitch -> Pitch & Comb`.
      - **`DETUNE`**: Stereo micro-pitch detune (`±50 ct`), active on both forward and reverse playheads (`RevPitch`).
      - **`CLK RATE`**: Per-tap playhead clock multiplier/divider (`/4` to `4x`).
      - **`Transient Rev`**: Triggers reverse playback automatically on note onsets.
      - **Per-Tap Modulator (`TARGET`, `WAVE`, `RATE`, `DEPTH`)**: Assignable per-tap LFO/envelope (`Sine`, `Tri`, `Env`, `S&H`, `0.05–12 Hz`) targeting `LPF`, `Pan`, `Gain`, `Pitch`, or `Disp`.
    - **Drag-to-Reorder & Right-Click Tap Strip**: Drag any tap strip up/down (Row mode) or left/right (Column mode) to reorder taps live, or right-click to **Copy**, **Paste**, **Move Earlier/Later**, open **Tap Voice & Mod**, or **Reset Tap** (undo-tracked, preserving hosted plugins and custom names).
    - **`MIX`, `DISP` & `ATK`**: Per-tap hosted plugin wet/dry blend (`MIX 0–100%`), all-pass transient smear (`DISP`), and slow-gear attack swell (`ATK`).
- **Always-Visible Controls**: Rotary `LPF`, `HPF`, `RES` (resonance), and `PAN` dials, plus per-tap `DB` level fader.

## `Tone & Mod` Rack (4 Consolidated Hardware Tabs)
Replaces nested popups with four flat rack pages. Every module card and tab header displays a live green active-stage LED whenever any parameter inside it is non-default. Unused heavy DSP ring buffers (freeze looper, 3-minute rolling memory, waveguide, ADT, micro-loop, Karplus comb, spring tank, portals, and PDC alignment buffers) stay at `0 bytes` until enabled via lock-free off-thread allocation.

- **`Core` (2×2 Rack)**:
  - **`Grid & Shape`**: Tap spacing (`Subdiv`, `Golden`, `Bounce`, `Euclid`, `QuadTap`, `Prime`, `Cluster16`), `Taper`, `Drag`, `Spread`, `Skew`, `Random`, `Swing`, `Feel`, `Accent` curve and depth.
  - **`Preamp & DAC`**: Input preamp (`Clean`, `FET`, `Analog`, `Tube`, `Tape`), `Drive`, `Swell`, `DAC` voicing (`Clean`, `Tape`, `BBD`, `12-Bit`, `10-Bit`, `ADM`, `18-Bit`, `8-Bit`, `CMOS`, `OilCan`), `Clock` multiplier (`1X`–`8X`), `Era` voicing, consolidated **BBD Stages** (`128`–`4096`), `Clock Bleed`, `Master Fuzz`, `BBD AA` bypass, `Compand`, and `HQ 2x` oversampling.
  - **`Dynamics & Timing`**: `Ducking` (with live GR bar), `Sidechain` external key, `Mid Focus`, `FB Comp`, `Freeze`, `Delay Off`, `Tempo Sync`, momentary `Rubber` / `Brake` / `Warp` hold switches, `Tap Mode`, `Time Mode` (`Tape` / `Fade`), `Delay Slew`, `Glide Slew`, and `Time 1/2x` / `Time 2x`.
  - **`Output, Stereo & Macros`**: `Output Trim` (`-24..+12 dB`), `Bass Mono`, `Stereo` matrix (`Normal`, `PingPong`, `CrissX`, `Mid/Side`, `Haas`, `Wide-D`), `Width`, `R/L Ratio`, `Haas Spread`, `Crossover` (`Split` / `Odd/Ev`) & `Split Freq`, global `VST Macro`, `Morph A/B` (`Set A` / `Set B`), `Map Macro...`, and `Global Inserts...` (`Feedback Loop`, `Odd Taps`, `Even Taps`, `Master Wet`).
- **`Tape & Space` (3-Column Rack)**:
  - **`Tape Wear`**: `Tape Age`, `Drive Noise`, `Dropouts`, `Oxide Dust`, `Overdub Wear`, `Motor Inertia`, `VHS Scrape`, `Burned Oxide`, `Rev Tremolo`, `Splice Click`, `Clock Degrade`, `Bit Crush`, and `Broken Tap`.
  - **`Studio Tape & ADT`**: `Deck Speed` (`30`–`1.875 IPS`), `Azimuth`, `Crosstalk`, `A-Type Air` exciter, `Reel ADT` lookahead double-tracker (`ADT Offset`, `ADT Rate`, `ADT Depth`, `Chamber EQ`), `Pipe Mode` / `Pipe Mix` acoustic waveguide, and `FX Loop` topology (`Repeats` / `Direct`).
  - **`Tone & Space`**: `Tilt EQ`, `FB EQ Freq / Q / Gain`, `FB Polarity`, `Cross FB`, EchoVerb `Density` & `Diff Size / Rate / Depth`, `Spring Tank` (`Pre` / `Post`) & `Spring Mix`, `Tube Ens`, `Slurm Smear`, `Ghost Wash`, `Magic`, and `Wet Phase`.
- **`Mod & Pitch` (3-Column Rack)**:
  - **`Clock Mod`**: `Wave` (`Morph`, `RandWalk`, `Chaos`, `CrossLFO`, `OilCan`), `Shape`, `Rate`, `Depth`, `Stereo Phase` (`0–180°`), `Rand Ratio`, `Glide`, `OverMod` (`1X`–`32X`), `VCO Factor`, `Self-FM`, and independent `Left Div` / `Right Div` clock dividers.
  - **`Sweep & Motion`**: `Sweep Rate / Depth`, `AutoPan Rate / Depth`, `Rec Pan`, `Env Target / Depth`, `Tape Warp` / `Warp Thresh` / `Runaway`, `Spectral` modulation (`Barber`, `DynFlng`, `TZFlng`, `VrtBBD`), and `P/S Morph` LFO.
  - **`Pitch & Comb`**: `Pitch Mode` (`Grain`, `Rotary`, `Xing`, `Smooth` WSOLA, `PSOLA`), `Scale` & `Root`, `Sub -1 Oct`, `Shimmer +1` / `+2`, Hilbert `Freq Shift` (`Once` / `Spiral`), `Ghost Detune`, 4-voice polyphonic & MPE **Karplus 1V/Oct Comb** (`Comb On`, `Note`, `Decay`, `Color`, `Glimmer`, `Modal Bank`), 5-mode `Tap Res` pitch bank, `Drum Swell`, `Net Warp`, and `Mash`.
- **`Memory & Lab` (3-Column Rack)**:
  - **`Looper & Memory`**: `Loop Mode` (`Lock`, `Overdub`, `Replace`, `S&H`), `Post-FX`, `1/2 Speed`, `Reverse`, `S&H Thresh`, `300ms Aud` splice audition, `Start/End Trim`, `MIDI 1V/Oct` pitch tracking, **3-Min Rolling Memory** (`Scan On`, `Scan Pos`, `Wander`, `Memory Mix`), and click-free `Buf Jump` (`Quant` / `Rand` / `RevJmp`).
  - **`Micro-Loop & Reel`**: `Micro Size / Mix`, `Dropper`, `Trimmer`, `Weave`, 16-step `Slicer`, `Tap Scan`, `CD Skip`, `CMOS Bend`, reel `Splices / Gene Size / Gene Slide / Scatter`, 8-bit A-Law `RAM Mode / Scrub / Bend`, `2x Blur`, `PT Chaos`, and `Chroma`.
  - **`Portals, Gate & Seq`**: 3× arbitrary/nested `Tap -> Tap` feedback portals (`P1`–`P3`), **Feedback Gate & Return** (`Gate Thresh`, `Hold`, `Rel`, `Return Ms`, `Return Feel`), 8-snapshot **Step Sequencer** (`Seq Mode / Rate / Glide`), `Meta Scan`, and 2 assignable `Robot` modulators.
