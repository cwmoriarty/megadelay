# MegaDelay MD-1 — User Guide

Quick reference for controls, routing, and shortcuts in **MegaDelay MD-1** (`VST3`, `AU`, `Standalone`).

## Top Bar
- **Mega Delay MD-1 Badge**: Click to switch between the tap editor and the live **Signal Schematic** / **Circular Tape-Loop** routing view.
- **Time / Feedback / Mix**: Base delay time (`1–9000 ms`), repeat level (`0–120%`), and dry/wet balance (`0–100%`).
- **Parallel / Serial**: Feed every active tap directly from the input (`Parallel`) or chain each tap into the next (`Serial`). You can also mix Parallel and Serial per tap on each strip.
- **Kill Dry & Trails**: `Kill Dry` mutes the dry path for aux/send buses. `Trails` lets repeats decay naturally when bypassed.
- **FB Tap (`Last` / `All`)**: `Last` feeds back only the final active tap; `All` recirculates every active tap together.
- **`-` / `Taps` / `+`**: Set active playheads from `2` to `16`.
- **Voice**: Opens the global voicing and performance drawer. Its indicator stays lit whenever any `Voice` setting is active.
- **Row / Column Button** (next to `Voice`): Switches between horizontal rack strips and vertical console columns. When viewing the routing diagram, it toggles between **Schematic** and **Circular Tape Loop**.
- **Preset**: Load the 10 built-in presets, or save, load, import, export, and manage `.mdpreset` files on disk.
- **Plugins**: Scan `VST3` / `AudioUnit` folders and enable or disable individual plugins from appearing in tap `Load` menus.
- **LIM & Panic**: `LIM` lights when the `-0.3 dBFS` safety limiter catches hot feedback. `Panic` clears all delay buffers immediately.

## Timeline & Shortcuts
- **Drag Taps**: Drag any tap flag left or right on the timeline for continuous millisecond placement. Hold `Shift` while dragging to snap to musical subdivisions.
- **Type Exact Milliseconds**: Double-click any tap's `MS` readout to type an exact delay time (e.g. `375` or `142.5`). Choosing a subdivision from the dropdown returns that tap to ratio timing.
- **Rename a Tap**: Single-click a tap's name (on its strip, timeline flag, or routing node) to give it a custom label.
- **Quick Plugin Load / Clear / Open**:
  - Click the numbered tap badge (`01`–`16`) to load a plugin (or clear a loaded one).
  - Double-click an empty tap strip or timeline flag to open the filterable `Load` menu, or double-click a loaded tap to open its plugin GUI.

## Per-Tap Strips (`DLY` / `FX` / `VOX`)
- **Delay View (default)**:
  - **Input Route Icon**: Toggle an individual tap (`02`–`16`) between direct input (`Parallel`) and previous-tap feed (`Serial`).
  - **Subdivision & `MS`**: Musical ratio selector plus live effective delay readout.
  - **`Ø` / `M` / `S`**: Phase invert, mute, and solo per tap.
- **FX View** (click `FX` — switches to `DLY` while open):
  - **`Load` / `Clear`**: Pick a `VST3` or `AU` plugin with type-to-filter search; shows live per-tap CPU `%` and RAM `MB`.
  - **Moon Icon / `BYP` / `GUI`**: Auto-sleep hosted plugin on silence, bypass the hosted plugin, or open/close its editor window.
  - **`VOX`**: Expands per-tap voicing controls:
    - **`REV` & `PITCH`**: Reverse playhead grain and semitone pitch shift (`-12`, `-7`, `-5`, `0`, `+5`, `+7`, `+12`).
    - **`FLT`**: Switch per-tap filters between `12DB` HP/LP and resonant `24LP`, `24BP`, or `24HP` ladders.
    - **`BAND` & `CH`**: Per-tap crossover band (`Auto`, `Full`, `Low`, `High`) and stereo channel (`Auto`, `L/R`, `Mid`, `Side`, `Ping`).
    - **`MAC`**: Pick which hosted plugin parameter this tap sweeps with the global `MACRO` slider, plus `Min %` and `Max %` (set `Min > Max` to invert).
    - **`DISP` & `ATK`**: All-pass transient smear and slow-gear attack swell per tap.
- **Always-Visible Controls**: Rotary `LPF`, `HPF`, `RES` (resonance), and `PAN` dials, plus per-tap `DB` level fader.

## `Voice` Drawer
- **`GRID` & `Shape`**: Choose `Subdiv`, `Golden`, `Bounce`, or `Euclid` tap spacing. Click `Shape` for `SWING`, `FEEL` (rush/drag), `SPREAD`, `SKEW` (non-linear curve), and `RAND` jitter.
- **`TAPER` & `DRAG`**: Tilt tap levels across early/late taps (`TAPER`) or cluster taps into smeared bursts (`DRAG`).
- **`PRE`, `DRIVE`, `SWELL`**: Input preamp saturation (`Clean`, `EP-3`, `DMM`, `Tube`, `Tape`), drive amount, and input auto-swell.
- **`DAC` & `CLK`**: Repeat path character (`Clean`, `Tape`, `BBD`, `12-Bit`, `16-Bit`, `ADM`) and delay clock multiplier (`1X`, `2X`, `4X`, `8X` — higher multipliers lower the repeat sample rate for a darker, grittier tone; they do not extend max delay time).
- **`DUCK`, `FB Comp`, `Freeze`, `Loop`, `Dly Off`**:
  - `DUCK` lowers wet repeats while input plays; `FB Comp` tames runaway feedback.
  - `Freeze` locks the buffer; `Loop` sets freeze behavior (`Lock`, `Overdub`, `Replace`) plus `1/2 Spd` and `Reverse` playback.
  - `Dly Off` sets zero base delay so MegaDelay works as a multi-slot parallel/serial FX rack.
- **`HOLD` (`Rubber`, `Brake`, `Warp`)**: Momentary performance switches — hold mouse button for octave-up time glide (`Rubber`), tape motor stop (`Brake`), or runaway feedback swell (`Warp`).
- **`MACRO` & `Map`**: One-slider control over mapped hosted plugin parameters across all taps (`Map` edits all taps in one table).
- **`XOVR` & `XHZ`**: `24 dB/oct` Linkwitz-Riley frequency split (`Split` sends the first half of the taps to the low band and the second half to the high band, or `Odd/Ev` alternates low and high bands: taps 1, 3, 5… low, taps 2, 4, 6… high).
- **`STEREO` & `WIDTH`**: Global stereo matrix (`Normal`, `PingPong`, `CrissX`, `Mid/Side`, `Haas`, `Dim-W`) and `0–200%` stereo width.
- **`ERA` & `DENS`**: Global converter voicing (`Present`, `Past`, `Future`) and cross-coupled EchoVerb diffusion (`DENS 0–100%`) that turns discrete taps into dense reverb washes.
- **`MORPH` (`Set A` / `Set B`)**: Click `Set A` on one sound, dial a second sound and click `Set B`, then sweep `MORPH` (`0–100%`) to blend smoothly between both states.
