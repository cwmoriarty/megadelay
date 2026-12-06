# MegaDelay v1.2 Design Specification

## 1. Intent and Why
Complete all remaining **Bucket A (Core Basics & VST-Host Foundation)** features from the Master Specification and establish a clean, versioned state and engine foundation so `MegaDelay v1.2` can be tested end-to-end as a complete core instrument before cherry-picking Bucket B and Bucket C modules.

## 2. Goals, Non-Goals, and Anti-Goals
- **Goals**
  - Add manual **Tap Tempo** in the top bar.
  - Add per-tap **Parallel / Serial (`P` / `S`)** source routing on Taps 2–16 backed by a continuous `0.0..1.0` `serialBlend` parameter (ready for Bucket B hybrid blend).
  - Add an interactive **MultitapTimeline** above the tap strips as the primary visual focal point of the main window.
  - Add a lock-free **Safety Limiter Meter** (output peak + gain reduction) in the top bar.
  - Upgrade state serialization to `MegaDelayState` `version="2"` (preserving backward compatibility with `v1`) with per-layer extension nodes.
  - Apply Unslop spacing and visual hierarchy rules (4px grid, quiet neutral chrome, `#74c69d` accent reserved for active state and timeline stems, sentence-case labels).
- **Non-Goals**
  - Implementing Bucket B or Bucket C DSP modules (vintage DACs, pitch shifters, 3-minute rolling memory, chaos LFOs, snapshots) in `v1.2`.
- **Anti-Goals**
  - Audio-thread memory allocations, locks, or UI-to-DSP race conditions.
  - Exposing inert placeholder parameters in DAW automation lists before their DSP exists.
  - Visual clutter (glows, gradients, competing bright colors across every control).

## 3. Constraints
- **Real-Time Audio Rules**: Zero allocations, locks, or I/O in `processBlock`. All meter readouts and tap-tempo updates cross threads via `std::atomic` or APVTS parameter updates on the message thread.
- **Brand & Palette**: Dark neutral graphite surfaces (`#141517` window, `#1c1e21` cards, `#25282c` controls) with `cwmoriarty` dark-mode accent `#74c69d` (`#0c1f17` ink on accent) and `Google Sans` typography.
- **Plugin Formats**: macOS `Standalone`, `VST3`, and `AU` built via CMake against `~/JUCE` (`C++20`).

## 4. Approaches Considered
1. **Lean Bucket A + Versioned Extension Hooks (Selected)**: Ship only active `v1.2` parameters and keep the 10-second stereo circular buffer (~7 MB), while structuring `MegaDelayState` XML `version="2"` into per-layer child elements (`Global`, `Layer1`, `Layer2`, `HostedPlugins`, `Layer4`) so cherry-picked B/C modules append cleanly without breaking `v1.2` presets.
2. **Pre-Allocated B/C Skeleton + 180s Buffer Upfront (Rejected)**: Pre-allocates ~69–138 MB per instance and exposes unused DAW parameters during `v1.2` testing.

## 5. Architecture & Component Design

### 5.1 DSP & Parameter Changes (`DelayEngine.*`, `PluginProcessor.*`)
- **Per-Tap Serial Blend (`Layer2Routing` + APVTS)**:
  - Add `tap{i}serial` (`AudioParameterFloat`, `0.0f..1.0f`, default `0.0f`) for `i = 0..15` (`Tap 1` always reads from the clock buffer since it has no predecessor; Taps 2–16 blend `(1 - sb) * clock + sb * prevTap`).
  - Remove the per-block global override in `processChunk` that stomped per-tap `serialBlend`. Instead, convert the top-bar `Parallel / Serial` button into a global mode/macro: clicking `All P` / `All S` sets all taps' `tap{i}serial` to `0.0` or `1.0` (and keep reading legacy `parallelSerial` on `v1` preset load to initialize `tap{i}serial`).
- **Manual Tap Tempo (`MegaDelayProcessor`)**:
  - Message-thread `registerTapTempoClick()` records timestamps (`juce::Time::getMillisecondCounterHiRes()`), resets history if the gap exceeds `2500 ms`, averages the last up to 4 intervals, and:
    - When `Sync` is **Off**: sets `timeMs` (`1..4000 ms`) via `setValueNotifyingHost`.
    - When `Sync` is **On**: updates an atomic fallback BPM (`manualBpm`, `20..300 BPM`) used whenever the host `AudioPlayHead` does not supply transport BPM (e.g. Standalone).
- **Safety Limiter Meter (`Layer4Safety`)**:
  - Track block output peak (`outPeakDb` / linear `0..1`) and limiter gain reduction (`gainReductionDb`, computed by comparing pre-limiter peak after `tanh`/DC-block to post-brickwall peak) in lock-free `std::atomic<float>` fields with ballistic decay read by the 30 Hz UI timer.
- **Versioned State (`MegaDelayState v2`)**:
  - Save `<MegaDelayState version="2">` containing `<Params .../>`, `<HostedPlugins>...</HostedPlugins>`, and `<EngineMeta manualBpm="..." stackVertical="..."/>`.
  - On `setStateInformation`, accept both `version="1"` (migrating `parallelSerial` bool onto `tap{i}serial` if `tap0serial` wasn't present) and `version="2"`, ignoring unknown future child tags.

### 5.2 UI Layout (`PluginEditor.*`, `1240 x 720`, Resizable)
- **Window**: Default `1240 x 720`, resizable (`min 1080 x 560`, `max 1920 x 1200`).
- **Top Bar (`80px` height, 4px grid)**:
  - Brand + Build timestamp / Sync BPM readout (`MegaDelay` + `YYYYMMDD-HH:MM` or `Sync 120.0 BPM`)
  - `Time` slider + `Tap` tempo button + `Sync` toggle
  - `All P` / `All S` quick-routing button
  - `Feedback` slider + `Mix` slider + `Kill Dry` + `Trails`
  - `-` `8 Taps` `+` counter + `Rows` / `Cols` toggle
  - **Safety Meter** widget (compact dual bar: green/neutral output level + amber/red gain-reduction drop from top) + `Scan` + `Panic`
- **MultitapTimeline (`104px` height)**:
  - Placed directly below the top bar above the tap viewport.
  - Auto-scales horizontal time axis to `1.15x` the longest active tap delay (minimum `500 ms`), with subtle time gridlines (`ms` labels, plus beat markers when `Sync` is active).
  - Draws each active tap (`1..N`) as a vertical stem (`#74c69d` when audible, muted `#686e75` when muted/sleeping) with stem height = `Gain (0..2.0)`, horizontal tick = `Pan`, badge number `1..N`, hosted-plugin dot if a VST/AU is loaded, and subtle horizontal connector line from `Tap N-1` to `Tap N` when `tap{N}serial > 0.5`.
  - Mouse drag on a tap handle adjusts `Gain` vertically and `Subdiv` (when `Sync` is on) or `Time (ms)` (when `Sync` is off) horizontally; double-click opens that tap's hosted plugin GUI if loaded.
- **Streamlined Tap Strips (Rows & Cols)**:
  - Taps 2–16 include a compact `P` / `S` toggle button (`Tap 1` shows a quiet fixed `In` label or disabled `P` pill so column alignment stays identical across all rows).

## 6. Left to Builder
- Exact ballistic decay constants (~150 ms release) on the UI meter display.
- Hit-box radius (`10px`) for grabbing tap handles on `MultitapTimeline`.
