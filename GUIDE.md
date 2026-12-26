# MegaDelay MD-1 — User Guide

Quick reference for controls, routing, and shortcuts in **MegaDelay MD-1** (`VST3`, `AU`, `CLAP`, `Standalone`) — covering all Zone A, B, and C engines, 121 categorized Pedal Rigs, crash-isolated per-tap / odd-bus / even-bus / feedback-loop / master-wet `VST3` / `AU` / `CLAP` hosting, antialiased ADAA1 + optional `HQ 2x` oversampling, native CLAP modulation / remote controls / preset discovery, drag-and-drop loading, lock-aware randomization, the Stompbox faceplate, and the Copicat tape-loop deck.

## Top Bar
- **Mega Delay MD-1 Badge**: Click to switch between the tap editor and the live **Signal Schematic** / **Circular Tape-Loop** routing view.
- **Time / Feedback / Mix**: Base delay time (`1–9000 ms`), repeat level (`0–120%`), and dry/wet balance (`0–100%`). When host BPM sync is on (`Voice -> Time`), base delay follows your DAW tempo and falls back to `Time` if the host reports no BPM.
- **Parallel / Serial**: Feed every active tap directly from the input (`Parallel`) or chain each tap into the next (`Serial`). You can also mix Parallel and Serial per tap on each strip.
- **Kill Dry & Trails**: `Kill Dry` mutes the dry path for aux/send buses. `Trails` lets repeats decay naturally when bypassed. Host bypass still passes dry audio through even with `Kill Dry` on.
- **FB Tap (`Last` / `All`)**: `Last` feeds back only the final active tap; `All` recirculates every active tap together (level-normalized by active tap count).
- **`-` / `Taps` / `+`**: Set active playheads from `2` to `16`.
- **Voice**: Opens the global voicing and performance drawer. Its indicator stays lit whenever any `Voice` or callout setting is active.
- **Row / Column Button** (next to `Voice`): Switches between horizontal rack strips and vertical console columns. In the routing view, it toggles between **Schematic** and **Tape Loop**.
- **Preset**: Open the searchable **Preset & Rig Browser** (`Cmd+K` / `Ctrl+K`) to search, filter by category, star favorites, **Mutate** (subtle variation), **Random** (bounded full randomization), and audition all 121 built-in **Pedal Rigs**, 10 factory presets, and `.mdpreset` user presets (also indexed natively in CLAP hosts via `clap.preset-discovery-factory/2` and `clap.preset-load/2`); toggle **Rig View (Stompbox)**; open **Edit Rig Macros...**; adjust **View** (`UI Zoom 75%–150%` and `Dark Studio` / `Braun Light` theme); toggle **Lock Time / Mix / Taps** (respected by Mutate and Randomize as well as preset/rig swaps); or save, load, import, export, and delete presets.
- **File Drag & Drop**: Drag a `.vst3`, `.component` (macOS), or `.clap` bundle directly onto any tap strip or timeline handle to load it into that tap, onto the `Voice` drawer to load it into the **Master Wet** insert, or onto the Stompbox faceplate to load it into **Tap 01**. Drag a `.mdpreset` file anywhere onto the window to load it. MegaDelay rejects self-hosting attempts.
- **Undo / Redo (`<` / `>`)**: Step backward (`Cmd+Z` / `Ctrl+Z`) and forward (`Cmd+Shift+Z` / `Ctrl+Y`) through parameter edits, tap edits, randomizations, and preset/rig loads without unloading hosted plugins.
- **A/B Compare (`A` / `B` & `A>B` / `B>A`)**: Instant full-state comparison between two parameter/rig slots while keeping hosted tap and global plugins loaded. Right-click `A` / `B` to MIDI-learn a footswitch (`A/B Channel Switch`).
- **MIDI**: Open the **MIDI CC & Expression Map** to learn MIDI CCs, bind expression pedal (`CC 11`), or assign momentary and footswitch targets (`WARP`, `Rubber`, `Brake`, `A/B Channel Switch`, `Tap Tempo`). Right-click `Time`, `Feedback`, `Mix`, `A/B`, or any Stompbox knob, `TAP`, or `WARP` switch for quick MIDI Learn.
- **Plugins**: Scan `VST3` / `AudioUnit` / `CLAP` folders (including `CLAP_PATH`) in an isolated **`MegaDelayScanner`** helper process (crashing or hung third-party plugins are caught and skipped without taking down your DAW), and toggle which plugins appear in `Load` menus.
- **CLAP Modulation, Indication & Remote Controls**: In CLAP hosts (Bitwig Studio, REAPER), 149 expressive global and per-tap continuous parameters accept non-destructive `CLAP_EVENT_PARAM_MOD` modulation (shown live as colored modulation arcs/bars alongside automation/mapping pips via `clap.param-indication`), and 4 controller pages are exposed via `clap.remote-controls` (Page 1 updates dynamically to match the active Pedal Rig). Hosted `.clap` plugins with modulatable parameters also receive non-destructive `CLAP_EVENT_PARAM_MOD` when driven by MegaDelay's `MACRO` slider.
- **LIM & Panic**: `LIM` lights when the `-0.3 dBFS` brickwall limiter catches hot feedback. `Panic` clears all delay buffers immediately.

## Timeline, Tape Loop & Shortcuts
- **Drag Taps (Timeline)**: Drag any tap flag left or right for continuous millisecond placement, or up and down for level (compensated for `TAPER` and accent curves). Hold `Shift` while dragging to snap to musical subdivisions.
- **Tape Loop View (Copicat Deck)**: Displays a wide endless-tape transport with dual aluminum reels, a live scrolling magnetic tape-signal flux ribbon along the playback span, a calibrated non-linear bottom sliding rail, unobstructed serial jumper arcs, and curved output patch cables fanned into `(+) -> OUTPUT`:
  - **Drag any head** left or right along the rail to change its delay time without grab-offset jumps (`Shift-drag` snaps to subdivisions and lights the live callout badge).
  - **Click any card-docked `MS` tab** (above each tap card) to type an exact millisecond value; **`Shift-click`** to quantize to the nearest subdivision.
  - **Drag any card** up or down to adjust its level, or single-click the card to rename the tap.

## Pedal Rigs & Stompbox Faceplate (`Preset -> Pedal Rigs`)
One hundred twenty-one built-in circuit profiles (grouped under `Analog & BBD`, `Tape & Drum`, `Digital & Studio Rack`, `Ambient, Pitch & Multi-Tap`, `Modulation & Chaos`, and `Experimental & Lab`) voice MegaDelay MD-1 after every platform in `README.md` plus key Eurorack delay rigs while keeping any hosted VST3/AU/CLAP plugins on your taps intact. Featured dual-channel and oil-can starter rigs include:
1. **Dual MN3005 BBD** *(Walrus Meraki-inspired)* — Dual stereo analog BBD (`DMM` preamp, `BBD` DAC, compander, 120° stereo `Morph` mod). Macros: `Swirl`, `Phase`, `Tone`, `Drive`.
2. **Cross-BBD Chaos** *(Flower Dahlia-inspired)* — Cross-routed dual stereo BBD (`CrissX`, 180° `CrossLFO`, cross-feedback, self-FM). Macros: `Cross`, `Mod`, `Chaos`, `Tone`.
3. **Dual Series Halo** *(Keeley Halo-inspired)* — Dual series `2xN` Memory Man cascade (`Past` era, `SLURM`, `DENS` diffusion, stereo spread). Macros: `Halo`, `Mod`, `Tone`, `Drive`.
4. **Dark Oil Can** *(OBNE Black Fountain-inspired)* — Dark `OilCan` DAC and flywheel vibrato/tremolo with wah sweep filter and tube drive. Macros: `Fluid`, `Wah`, `Grit`, `Tone`.
5. **Multi-Tap Hazarai** *(EHX Hazarai-inspired)* — 6-tap golden-ratio `18-Bit` `Dim-W` delay with detune and progressive reverse. Macros: `Decay`, `Mod`, `Reverse`, `Filter`.
6. **116 Additional Platform & Eurorack Rigs** — Covers every `README.md` hardware/software platform (including Boss `DM-2/DM-2W/DM-101/DD-2..DD-500/DSD-2..3/RE-202`, MXR Carbon Copy, Ibanez `AD-9/AD-999/DE7`, Way Huge Aqua-Puss, Moog `MF-104M`, Chase Bliss `Tonal Recall RKM` & `Reverse Mode C`, Suhr Discovery, Diamond Memory Lane, Roland `RE-201`, Strymon `Deco/Brig/TimeLine`, Eventide `TimeFactor/Rose`, Meris `LVX/Hedra`, Red Panda `Particle 2`, EQD `Avalanche Run/Dispatch Master/Disaster Transport Sr.`, Walrus `ARP-87/Mako D1/Lore`, Keeley `Eccos/Caverns V2`, Joyo / Wave-X `D-SEED`, Binson Echorec, Watkins Copicat, Roland Dimension D, Cooper Time Cube, Abbey Road ADT, Eltro, Publison, Satin, BD-80S, Habit/MOOD, Loupé, SL-20, Stretch Weaver, Microcosm, Count to 5, Thyme+, Echo Dream 2, Cosmos, SST-282, Supermassive, and Taps & Portals) plus Eurorack Karplus Comb, Raw 512-Stage BBD, Spring Tank, Data Bender, and Morphagene rigs.

- **Lock Time / Mix / Taps**: Turn on from the `Preset` menu or the faceplate `Lock` switch to keep your delay time, sync mode, mix, `Kill Dry`, and tap count while swapping rigs or presets.
- **Automatable Rig Macros (`rigMacro0`–`rigMacro3`)**: Each rig maps 4 host-automatable macro parameters to multi-parameter curves (including active-tap wildcards). Automation runs headless even with the editor closed.
- **Rig View (Stompbox) & Custom Rig Macro Editor**: Open via `Preset -> Rig View (Stompbox)` for a compact 7-knob faceplate (`Time`, `Feedback`, `Mix`, plus 4 named rig macros), `<` / `>` rig arrows, `Browse`, `Edit`, `Par` / `Ping` / `Ser` routing switches, `Lock`, live VFD readout, and `TAP` / `WARP` footswitches. Click **`Edit`** (or `Preset -> Edit Rig Macros...`) to rename the rig and subtitle, remap all 4 macro knobs with custom `Min%`/`Max%` ranges (including inverted ranges), apply live, or export as a `.mdpreset` file. Click **`Dive In`** to return to the full 16-tap rack editor.
- **UI Zoom & Theme (`Preset -> View`)**: Scale the plugin window cleanly (`75%`, `100%`, `125%`, `150%`, composed with host DPI scaling) or switch between **Dark Studio** and **Braun Light** aluminum themes. Both preferences persist across sessions.
- **Custom `.mdpreset` Rigs**: Saving a preset while a rig is active embeds its `<RigProfile>` XML block (name, subtitle, and 4 macro target lists) for round-trip recall and sharing.
- **Type Exact Milliseconds (Strips)**: Double-click any tap's `MS` readout to enter an exact value (e.g. `375` or `142.5`). Picking a subdivision restores ratio timing.
- **Rename a Tap**: Single-click a tap's name (on its strip, timeline flag, or routing node) to give it a custom label.
- **Quick Plugin Load / Clear / Open**:
  - Click the numbered tap badge (`01`–`16`) to load a plugin (or clear a loaded one).
  - Double-click an empty tap strip or timeline flag to open the filterable `Load` menu, or double-click a loaded tap to open its plugin GUI.
- **Local Tap Tempo Selection**: Clicking any tap strip selects it as the target when `Voice -> Time` tap mode is set to `Tap`.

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
      - **`DEGREE`**: Diatonic scale degree (`-7` to `+7`), quantized to the global `SCALE` and `ROOT` in `Voice -> Harm`.
      - **`DETUNE`**: Stereo micro-pitch detune (`±50 ct`), active on both forward and reverse playheads (`RevPitch`).
      - **`CLK RATE`**: Per-tap playhead clock multiplier/divider (`/4` to `4x`).
      - **`Transient Rev`**: Triggers reverse playback automatically on note onsets.
      - **Per-Tap Modulator (`TARGET`, `WAVE`, `RATE`, `DEPTH`)**: Assignable per-tap LFO/envelope (`Sine`, `Tri`, `Env`, `S&H`, `0.05–12 Hz`) targeting `LPF`, `Pan`, `Gain`, `Pitch`, or `Disp`.
    - **Drag-to-Reorder & Right-Click Tap Strip**: Drag any tap strip up/down (Row mode) or left/right (Column mode) to reorder taps live, or right-click to **Copy**, **Paste**, **Move Earlier/Later**, open **Tap Voice & Mod**, or **Reset Tap** (undo-tracked, preserving hosted plugins and custom names).
    - **`MIX`, `DISP` & `ATK`**: Per-tap hosted plugin wet/dry blend (`MIX 0–100%`), all-pass transient smear (`DISP`), and slow-gear attack swell (`ATK`).
- **Always-Visible Controls**: Rotary `LPF`, `HPF`, `RES` (resonance), and `PAN` dials, plus per-tap `DB` level fader.

## `Voice` Drawer
- **`GRID` & `Shape`**: Choose `Subdiv`, `Golden`, `Bounce`, `Euclid`, `QuadSw`, `Prime` (asynchronous coprime drift), or `SST282` (16-tap early-reflection cluster) tap spacing. Click **`Shape`** for:
  - `SWING`, `FEEL` (rush/drag), `SPREAD`, `SKEW` (non-linear curve), and `RAND` jitter.
  - **Accent Curves** (`Flat`, `Downbt`, `Backbt`, `RampUp`, `RampDn`, `Pulse3`, `Syncop`) and depth (`AMT`).
  - **P/S Patterns & Mod**: One-click cascade presets (`Par`, `Ser`, `2xN`, `4x4`, `Pyr`, `Rnd`), `LFO` / `Env` parallel-serial modulation (`MOD HZ`, `MOD %`), and **`LOOP`** topology (`Repeats` compounds hosted FX inside feedback; `Direct` feeds back the clean pre-VST signal).
- **`TAPER` & `DRAG`**: Tilt tap levels across early/late taps (`TAPER`) or cluster taps into smeared bursts (`DRAG`).
- **`PRE`, `DRIVE`, `SWELL`**: Input preamp saturation (`Clean`, `EP-3`, `DMM`, `Tube`, `Tape`), level-compensated drive, and input auto-swell.
- **`DAC` & `CLK`**:
  - **`DAC`**: Repeat path voicing (`Clean`, `Tape`, `BBD`, `12-Bit`, `10-Bit`, `ADM`, `18-Bit` crossover grit, `8-Bit` crush, `PT2399` CMOS echo, `OilCan` resonant bandpass).
  - **`CLK`**: Delay clock multiplier (`1X`, `2X`, `4X`, `8X` — higher multipliers lower repeat sample rate for a darker, grittier tone; they do not extend max delay time).
- **`DUCK`, `SC`, `FB Comp`, `Freeze`, `Loop`, `Dly Off`**:
  - `DUCK` lowers wet repeats while input plays and shows a live gain-reduction meter bar underneath its slider (amber for internal key, green when external `SC` is active). **`SC`** switches the key source for `DUCK`, feedback `Gate`, and `Robot` envelopes from main input (`Int`) to the stereo **Sidechain** input bus (`Ext`). `FB Comp` tames runaway feedback.
  - `Freeze` locks the buffer; **`Loop`** sets freeze behavior (`Lock`, `Overdub`, `Replace`, or note-triggered `S&H` with `THRESH`), `1/2 Spd`, `Reverse`, and **`Post-FX`** placement (pre- vs. post-tap routing).
  - `Dly Off` sets zero base delay so MegaDelay runs as a multi-slot parallel/serial FX rack.
- **`HOLD` (`Rubber`, `Brake`, `Warp`)**: Momentary performance switches — hold for octave-up time glide (`Rubber`), tape motor stop (`Brake`), or runaway feedback swell (`Warp`).
- **`MACRO`, `Map`, `Ins` & `Lab`**: One-slider control over mapped hosted plugin parameters across all taps and global inserts (`Map` edits all taps plus `Feedback`, `Odd Taps`, `Even Taps`, and `Master` slots in one table; automation runs even when the editor window is closed). **`Ins`** opens the **Global Inserts** popover to load `VST3`, `AU`, or `CLAP` plugins on four global buses: **Feedback Loop** (compounding on every repeat), **Odd Taps** (`T1, T3, T5...`, Verbos Multi-Delay style), **Even Taps** (`T2, T4, T6...`), and **Master Wet** (summed wet output), with sample-accurate PDC alignment across Odd/Even/Master/Dry, wet/dry `MIX`, `BYP`, auto-sleep on silence, floating `GUI`, and macro routing. **`Lab`** opens the 5-tab Zone C Labs panel (`Phys`, `Mem`, `Micro`, `Seq`, `Comb`).
- **`XOVR` & `XHZ`**: `24 dB/oct` Linkwitz-Riley frequency split (`Split` sends the first half of active taps low and the second half high; `Odd/Ev` alternates taps 1, 3, 5… low and 2, 4, 6… high).
- **`STEREO` & `WIDTH`**: Global stereo matrix (`Normal`, `PingPong`, `CrissX`, `Mid/Side`, `Haas`, `Dim-W`) and bipolar stereo width (`-100%` inverted cross-pan to `200%` wide).
- **`ERA` & `DENS`**: Converter voicing (`Present`, `Past`, `Future`) and cross-coupled EchoVerb diffusion (`DENS 0–100%`).
- **`MORPH` (`Set A` / `Set B`)**: Capture two snapshots and blend smoothly across `0–100%` (automatable while the editor is closed).

### `Voice` Drawer Popovers (Right-Edge 3×2 Grid)
Each button lights its LED whenever any control inside is active.

- **`Time` (Tempo, Slew & Tapography)**:
  - **`Sync`**, **`Tap`**, and **`Global` / `Tap`** mode (DAW BPM sync or manual tap tempo for the global clock or selected tap).
  - **`Strum`**: Arms audio-strummed onset capture to map played rhythm hits onto active taps.
  - **`SLEW MD` & `SCALE`**: Switch between `Tape` (repitched varispeed glide) and `Fade` (click-free dual-readhead crossfade), or click **`/2`** / **`2x`** to halve or double global rhythmic density.
  - **`WARP MS` (`5–1000 ms`)**, **`RUBR MS` (`20–800 ms`)**, and **`MASH` (`0–100%`)** continuous expression macro.
  - **Tapographic Velocity Pad & `B1`–`B4`**: Click higher on the pad for louder/brighter hits and lower for softer hits. Click `B1`–`B4` to recall saved banks (`Shift-click` to overwrite). Banks save with DAW state and `.mdpreset` files.
- **`Tone` (EQ, Sweep & Stereo Matrix)**:
  - High-Q **Parametric EQ** (`20–18k Hz`, `Q = 0.27–34.6`, `±15 dB`) and one-knob **Tilt EQ** (`±12 dB`).
  - LFO **Sweep Filter** (`SWP HZ`, `SWP %`) and stereo **Autopan** (`PAN HZ`, `PAN %`).
  - **`R/L RAT`** (`25–175%`, with one-click **`61.8%`** golden ratio button) and symmetrical **`SPREAD`** (`±40 ms`).
  - **`X-FB`** (L/R cross-feedback), **`FB POL`** (bipolar `-100%..+100%` feedback polarity), independent **`L DIV` / `R DIV`** clock dividers, **`PHASE`** (`Normal`, `InvBoth`, `Dry+-Wet`), **`BASS MONO`** (`Off`–`300 Hz` wet/feedback side HPF), **`MID DUCK`** (midrange-focused dynamic ducking), **`HQ 2x`** (2× polyphase IIR oversampling for preamp, feedback, and master fuzz on top of always-on ADAA1), and tap polarity presets (`All+`, `Alt`, `++--`, `Inv`).
- **`Mod` (Clock Mod & Chaos Lab)**:
  - **`WAVE`**: `Off`, `Morph` (triangle-to-square), `RandWalk` (Brownian drift), `Chaos` (Lorenz attractor), `CrossLFO` (cross-modulating dual LFOs), and `OilCan` (viscous flywheel vibrato + amplitude throb).
  - **`OVER`**: `OverMod` depth multiplier (`1X`, `4X`, `8X`, `16X`, `32X`).
  - **`RATE`**, **`DEPTH`**, **`SHAPE`** (wave morph / cross-FM / viscosity), **`RAND`** (periodic-to-random blend), **`GLIDE`** (`1–400 ms` edge slew), **`VCO`** (`0.25x–1.25x` clock factor sweep), **`SELF FM`** (audio-rate feedback-to-clock FM), and **`PHASE`** (`0–180°` stereo L/R clock modulation phase offset).
- **`Wear` (Tape Wear & Lo-Fi Distress)**:
  - **`AGE`** (wear, head-bump & crinkle), **`HISS`** (filtered analog noise floor), and **`Comp`** (matched 2:1 / 1:2 compander).
  - **`WARP` / `THRESH` / `Runaway`**: Input-envelope tape-eating pitch warp with Calm vs. Runaway overshoot.
  - **`DEGRD`** (unfiltered pre-delay downsampling static), **`BITS`** (`4–24 bit` crush), **`VHS`** (simultaneous HP/LP bandwidth scrape), **`BURN`** (input-gated oxide crackle & dropouts), **`RVTRM`** (reverse-saw gain tremolo with edge clicks), **`SPLICE`** (once-per-revolution tape splice thump), and momentary **`FSR Drop`** (hold to starve the clock down to noisy silence).
- **`Harm` (Harmony, Shimmer, Diffusion & Meta-Scan)**:
  - **`SCALE` & `ROOT`**: Global key/scale for per-tap `MOD -> DEGREE` diatonic harmony.
  - **`-1 OCT` / `+1 OCT` / `+2 OCT`**: Simultaneous anti-shimmer and multi-octave shimmer wet blend.
  - **`DIF SZ` / `DIF HZ` / `DIF %`**: Tunable EchoVerb diffusion size and modulation.
  - **`SLURM`** (multi-tap chorus smear) and **`REC PAN`** (recursive feedback panning).
  - **`ENV` Follower**: Routes per-tap envelopes to `Filter`, `Pan`, `FbSend`, or hosted VST `Macro`.
  - **`META` (`M1`–`M4`, `Init`, `SCAN`)**: Capture 4 full voicing snapshots (saved with state) and sweep continuously across them with `SCAN`.
- **`Shift` (Frequency Shifter, Ghost & Flange)**:
  - **`SHIFT` (`-2000..+2000 Hz`)**, **`MODE`** (`Once` shifts the wet output once; `Spiral` shifts inside the feedback loop for rising/falling spirals), and **`MIX`**.
  - **`GHOST` & `DETUNE`**: Opposite-sign L/R linear Hz detune paired with EchoVerb diffusion.
  - **`EFFECT`**: `Off`, `Barber` (endless upward/downward barberpole phaser), `DynFlng` (envelope-triggered flanger), `TZFlng` (through-zero flanger), and `VrtBBD` (cross-coupled vertical matrix BBD resonance), controlled by signed **`RATE` (`-5..+5 Hz`)**, **`DEPTH`**, and bipolar **`FB` (`-90%..+90%`)**.
  - **`MAGIC`**: Micro-pitch oscillating shimmer halo.
- **`Lab` (Zone C Labs — 5 Hardware Tabs)**:
  - **`Phys`**: Playhead pitch mode (`Grain`, `Eltro` 4-head rotary drum, `Xing` zero-crossing splicer, `Smooth` phase-aligned WSOLA, `PSOLA` period-locked overlap), `Cooper` acoustic waveguide (`14/16/30ms`, `Dual`), Abbey Road negative-delay `ADT` (with 25 ms lookahead PDC) & EMI RS127 `STEED` EQ, and `Satin` tape physics (`30..1.875 IPS`, azimuth, crosstalk, Dolby A exciter).
  - **`Mem`**: 3-minute rolling memory scanner (`Mem Scan`, `Pos`, `Wander`, `Mix`), 300ms live loop-edit splice audition with `1 ms` start/end trim, `1V/Oct` MIDI pitch tracking, and click-free `Quant`/`Rand`/`RevJmp` buffer jumps.
  - **`Micro`**: `15–150 ms` granular micro-loop stutter, `Dropper`, `Trimmer`, cross-tap `Stretch Weave`, 16-step `Slicer`, sequential `Tap Scanner`, clocked `CD Skip`, `CMOS` bend, reel `Splices`/`Gene`/`Slide`/`Spar`, `8-Bit`/`A-Law` RAM scrub/bend, `2x` half-speed `Blur`, progressive `Overdub Wear`, `Motor Inertia`, `Dual-PT2399` chaos, and `Chroma` wavefolder.
  - **`Seq`**: Clocked 8-snapshot preset sequencer (`S1`–`S8` click recall / `Shift-click` capture, `Fill 8`, `Fwd`/`Pend`/`Rand`, glide), 2 assignable per-knob `Robot` modulators (`LFO`/`Env`/`RevEnv`/`Ramp`), `Net Warp`, `Echorec Swell Bus`, `Broken Tap` aging, and post-sum `Master Fuzz`.
  - **`Comb`**: Calibrated `1V/Oct` Karplus-Strong & 16-tap modal comb (`Note`, `Decay`, `Color`, `Glimmer`, `Modal`) with **4-voice polyphonic & MPE MIDI playability** (simultaneous chords drive parallel strings plus per-channel pitch bend, CC 74 timbre, and pressure; active chords also distribute across the 5-mode per-tap pitch bank), selectable raw BBD stage counts (`128`–`4096`) with AA bypass & clock bleed, `Pre`/`Post` spring tank & tube sub-oscillator ensemble, 5-mode note-tuned per-tap pitch bank (`WideBPF`, `NarrowBPF`, `Comb`, `FreqShft`, `ToneGen`), 3× arbitrary/nested `Tap -> Tap` feedback portals, feedback noise gate, independent return-path delay (`>= 20 ms`) & feel, and separate continuous `Dropouts` & `Dust`.
