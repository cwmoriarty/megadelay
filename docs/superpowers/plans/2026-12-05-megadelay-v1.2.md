# MegaDelay v1.2 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Complete Bucket A for MegaDelay v1.2 by adding manual Tap Tempo, per-tap Parallel/Serial (`P/S`) routing, a lock-free Safety Limiter Meter, an interactive `MultitapTimeline`, and backward-compatible `MegaDelayState v2` persistence.

**Architecture:** `Layer4Safety` and `MegaDelayProcessor` expose lock-free meter atomics, deterministic message-thread Tap Tempo calculation, per-tap `tap{i}serial` (`0..1`) APVTS parameters, and `version="2"` XML serialization with `v1` migration. A dedicated `MultitapTimeline` component renders tap stems, cascade links, and mouse drag gestures above the `TapStrip` viewport inside a resizable `1240x720` editor, verified by a headless `MegaDelayTests` C++ binary.

**Tech Stack:** C++20, JUCE (`~/JUCE`), CMake 3.22+, macOS (`Standalone`, `VST3`, `AU`).

**Spec:** `docs/superpowers/specs/2026-12-05-megadelay-v1.2-design.md`

## Global Constraints

- Zero allocations, locks, or I/O in `processBlock`.
- Dark neutral graphite surfaces (`#141517` window, `#1c1e21` cards, `#25282c` controls) with `cwmoriarty` dark-mode accent `#74c69d` (`#0c1f17` ink on accent) and `Google Sans` typography.
- 4px spacing grid, quiet chrome, sentence-case copy, no gradients/glows.
- Project version `1.2.0` across `Standalone`, `VST3`, and `AU` targets.

## Review Focus

1. Single Tap Tempo click or pause `> 2500 ms` between clicks must reset tap history without changing `timeMs` or `manualBpm`.
2. `NaN`/`Inf` or `+24 dBFS` hot input into `Layer4Safety` must report finite `consumeOutputPeakLinear() <= brickwallCeiling` and finite `consumeGainReductionDb() >= 0.0f`.
3. Loading a `version="1"` state with `parallelSerial = true` (and no `tap{i}serial` attributes) must migrate Taps 2–16 `tap{i}serial` to `1.0f` while Tap 1 still reads dry/clock (`0.0f`).
4. Loading a `version="2"` state containing unknown future child tags (`<Layer1Future/>`, `<ModMatrix/>`) must restore all known parameters and `<EngineMeta>` without error.
5. Constructing `MegaDelayEditor`, toggling `Rows`/`Cols`, changing active taps (`2` and `16`), and resizing (`1080x560` to `1920x1200`) must keep all visible child bounds positive and crash-free.

---

### Task 1: Test Target, Per-Tap Serial Routing, Tap Tempo, Safety Meter Atomics, and State v2

**Files:**
- Modify: `CMakeLists.txt`
- Modify: `DelayEngine.h`
- Modify: `DelayEngine.cpp`
- Modify: `PluginProcessor.h`
- Modify: `PluginProcessor.cpp`
- Create: `Tests.cpp`

**Interfaces:**
- Produces:
  - `float Layer4Safety::consumeOutputPeakLinear() noexcept`
  - `float Layer4Safety::consumeGainReductionDb() noexcept`
  - `float MegaDelayProcessor::consumeOutputPeakLinear() noexcept`
  - `float MegaDelayProcessor::consumeGainReductionDb() noexcept`
  - `void MegaDelayProcessor::registerTapTempoClick (double timestampMs)` and `void MegaDelayProcessor::registerTapTempoClick()`
  - `void MegaDelayProcessor::setAllTapsSerialBlend (float blend)`
  - `bool MegaDelayProcessor::areAllActiveTapsSerial() const noexcept`
  - `float MegaDelayProcessor::getTapSerialBlend (int tapIndex) const noexcept`
  - `void MegaDelayProcessor::setTapSerialBlendParam (int tapIndex, float blend)`
  - `bool MegaDelayProcessor::getStackVerticalPref() const noexcept`
  - `void MegaDelayProcessor::setStackVerticalPref (bool vertical) noexcept`
  - APVTS parameter `tap{0..15}serial` (`0.0f..1.0f`, default `0.0f`)

- [ ] **Step 1: Add `MegaDelayTests` console target and bump version to `1.2.0` in `CMakeLists.txt`, plus write failing `Tests.cpp`**

Update `project(MegaDelay VERSION 1.2.0 LANGUAGES C CXX)` in `CMakeLists.txt` and append:
```cmake
juce_add_console_app(MegaDelayTests PRODUCT_NAME "MegaDelayTests")
target_sources(MegaDelayTests PRIVATE Tests.cpp)
target_include_directories(MegaDelayTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(MegaDelayTests PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_STANDALONE_APPLICATION=0
)
target_link_libraries(MegaDelayTests PRIVATE MegaDelay)
```

Create `Tests.cpp` using `juce::ScopedJuceInitialiser_GUI` asserting:
1. `tap1serial` exists in `proc.getAPVTS()`, `setTapSerialBlendParam(1, 1.0f)` sets `getTapSerialBlend(1) == 1.0f` while `getTapSerialBlend(0)` stays `0.0f` in routing, and running `processBlock` does not overwrite `tap1serial` with global `parallelSerial`.
2. `registerTapTempoClick(1000.0)` leaves `timeMs` at `500.0f`; `registerTapTempoClick(1350.0)` sets `timeMs` near `350.0f`; a follow-up `registerTapTempoClick(5000.0)` (`> 2500 ms` gap) leaves `timeMs` at `350.0f`; in `Sync` mode (`sync = true` without host playhead), clicks at `10000.0` and `10500.0` set `getCurrentBpm()` near `120.0`.
3. Feeding a `+24 dBFS` (`15.85f`) stereo buffer and a `NaN` sample into `processBlock` yields `consumeOutputPeakLinear() <= 0.97f`, `consumeOutputPeakLinear() > 0.5f`, and finite `consumeGainReductionDb() > 6.0f`.
4. Round-tripping `getStateInformation` / `setStateInformation` preserves `version="2"`, `manualBpm`, `stackVerticalPref == false`, and ignores injected `<Layer1Future foo="1"/>` and `<ModMatrix/>` XML children.
5. Crafting a `version="1"` XML with `parallelSerial = 1.0` and no `tap{i}serial` attributes migrates `getTapSerialBlend(1..7)` to `1.0f` on `setStateInformation`.

- [ ] **Step 2: Run build on `MegaDelayTests` to verify compilation fails on missing interfaces**

Run: `cmake -B build -S . && cmake --build build --target MegaDelayTests -j8`
Expected: FAIL with missing `MegaDelayProcessor` / `Layer4Safety` methods.

- [ ] **Step 3: Implement `Layer4Safety` meter atomics and `MegaDelayProcessor` v1.2 DSP/state methods**

In `DelayEngine.h` / `DelayEngine.cpp`:
- In `Layer4Safety::processMasterOutput`, compute block max pre-limiter abs sample (`prePeak`, taken after `mixedL`/`mixedR` DC-block, before `tanh`/limiter) and max post-brickwall abs sample (`postPeak`). Update max-hold atomics `outputPeakLinear` (`max(prev, postPeak)`) and `gainReductionDb` (`prePeak > postPeak && postPeak > 1e-6f ? juce::Decibels::gainToDecibels(prePeak / postPeak) : 0.0f`, max-held).
- Implement `consumeOutputPeakLinear()` and `consumeGainReductionDb()` via `exchange(0.0f, std::memory_order_acq_rel)`.

In `PluginProcessor.h` / `PluginProcessor.cpp`:
- Add `tap{i}serial` (`AudioParameterFloat`, `0.0f..1.0f`, `0.01f`, `0.0f`) and `RawTapParams::serial`.
- In `processChunk`, replace `routing.setGlobalSerialMode(serialMode)` with per-tap `routing.setTapSerialBlend(i, i == 0 ? 0.0f : rp.serial->load(std::memory_order_relaxed))`.
- Track `hasHostBpm` and `manualBpm { 120.0 }`; when playhead has no BPM, store `manualBpm` into `currentBpm`.
- Implement `registerTapTempoClick(double timestampMs)` with a 5-element ring/vector of timestamps (`<= 2500.0 ms` max delta, averaging up to 4 intervals).
- Implement `setAllTapsSerialBlend`, `areAllActiveTapsSerial` (true if Taps `1..activeTaps-1` all have `serial >= 0.5f`), `getTapSerialBlend`, `setTapSerialBlendParam`, and `stackVerticalPref` getter/setter.
- Update `getStateInformation` to write `version="2"` plus `<EngineMeta manualBpm="..." stackVertical="..."/>`. Update `setStateInformation` to read `<EngineMeta>` and migrate `version == 1` `parallelSerial` when `tap1serial` is absent in the saved `<Params>` XML.

- [ ] **Step 4: Build and run `MegaDelayTests` to verify all Task 1 tests pass**

Run: `cmake --build build --target MegaDelayTests -j8 && ./build/MegaDelayTests_artefacts/MegaDelayTests`
Expected: PASS (exit code 0, all Task 1 assertions green).

- [ ] **Step 5: Commit Task 1**

```bash
git add CMakeLists.txt DelayEngine.h DelayEngine.cpp PluginProcessor.h PluginProcessor.cpp Tests.cpp
git commit -m "Add v1.2 DSP hooks, per-tap serial routing, tap tempo, limiter metering, and state v2"
```

---

### Task 2: Interactive `MultitapTimeline` Component

**Files:**
- Create: `MultitapTimeline.h`
- Create: `MultitapTimeline.cpp`
- Modify: `CMakeLists.txt`
- Modify: `Tests.cpp`

**Interfaces:**
- Consumes: `MegaDelayProcessor` methods from Task 1 (`getActiveTapCount`, `getTapEffectiveDelayMs`, `getTapSerialBlend`, `getAPVTS`, `getTap`, `getSlot`, `getCurrentBpm`).
- Produces:
  ```cpp
  class MultitapTimeline : public juce::Component
  {
  public:
      explicit MultitapTimeline (MegaDelayProcessor& processor);
      std::function<void (int tapIndex)> onOpenTapGui;
      void refresh();
      float getAxisMaxMs() const noexcept;
      juce::Point<float> getTapHandlePosition (int tapIndex) const noexcept;
      void paint (juce::Graphics& g) override;
      void mouseDown (const juce::MouseEvent& e) override;
      void mouseDrag (const juce::MouseEvent& e) override;
      void mouseUp (const juce::MouseEvent& e) override;
      void mouseDoubleClick (const juce::MouseEvent& e) override;
  };
  ```

- [ ] **Step 1: Add `MultitapTimeline.cpp` to `CMakeLists.txt` and write failing timeline tests in `Tests.cpp`**

Add `MultitapTimeline.cpp` to `target_sources(MegaDelay PRIVATE ...)` in `CMakeLists.txt`.
Append tests in `Tests.cpp` verifying:
1. With `8` active taps and `setBounds(0, 0, 1200, 104)`, `getAxisMaxMs() >= 500.0f` and `getTapHandlePosition(0..7)` all lie strictly inside `getLocalBounds().toFloat()`.
2. Increasing `tap0gain` from `0.2f` to `1.8f` moves `getTapHandlePosition(0).y` higher (smaller `y`).

- [ ] **Step 2: Build `MegaDelayTests` to verify failure**

Run: `cmake -B build -S . && cmake --build build --target MegaDelayTests -j8`
Expected: FAIL (`MultitapTimeline.h` / `MultitapTimeline.cpp` not found).

- [ ] **Step 3: Implement `MultitapTimeline` in `MultitapTimeline.h` and `MultitapTimeline.cpp`**

- Surface `#1c1e21`, 6px corner radius, hairline border `0x18ffffff`, inner plot padding `(28 left, 24 right, 16 top, 22 bottom)`.
- `getAxisMaxMs()` returns `juce::jmax(500.0f, maxActiveTapDelayMs * 1.15f)`.
- Draw 4–6 clean `ms` gridlines (`Google Sans` 10.5pt muted `#686e75`), horizontal cascade connector lines (`#74c69d` at 45% alpha) from `Tap i-1` to `Tap i` when `proc.getTapSerialBlend(i) >= 0.5f`, vertical stems (`#74c69d` when audible, `#686e75` when muted/unsoloed/sleeping), horizontal pan tick (`±8px`), `18x18` numbered handle circle (`1..N`), and a small top dot if `proc.getSlot(i).hasInstance()`.
- Hit-test within `12px` radius of `getTapHandlePosition(i)`:
  - Vertical drag maps plot `y` inversely to `tap{i}gain` (`0.0f..2.0f`).
  - Horizontal drag maps plot `x` to target delay `ms`: when `sync` is on, selects the `kSubdivTable` index whose `60000/bpm * mult` is closest to target `ms` and updates `tap{i}subdiv`; when `sync` is off, scales `timeMs = targetMs / subdivMult` (`1..4000 ms`).
  - `mouseDoubleClick` on a handle calls `onOpenTapGui(hitTap)` if set.

- [ ] **Step 4: Build and run `MegaDelayTests`**

Run: `cmake --build build --target MegaDelayTests -j8 && ./build/MegaDelayTests_artefacts/MegaDelayTests`
Expected: PASS.

- [ ] **Step 5: Commit Task 2**

```bash
git add CMakeLists.txt MultitapTimeline.h MultitapTimeline.cpp Tests.cpp
git commit -m "Add interactive MultitapTimeline component"
```

---

### Task 3: v1.2 Editor Integration (Top Bar Controls, Safety Meter, Per-Tap `P/S`, Resizable `1240x720`)

**Files:**
- Modify: `PluginEditor.h`
- Modify: `PluginEditor.cpp`
- Modify: `Tests.cpp`

**Interfaces:**
- Consumes: `MegaDelayProcessor` interfaces from Task 1 and `MultitapTimeline` from Task 2.
- Produces: Updated `MegaDelayEditor` (`1240x720` default, resizable `1080x560..1920x1200`) with `Tap` button, `All P`/`All S` routing button, `SafetyMeter`, `MultitapTimeline`, and per-tap `P`/`S` (`In` on Tap 1) button.

- [ ] **Step 1: Add editor integration & resize/bounds tests to `Tests.cpp`**

Append tests in `Tests.cpp` verifying:
1. Constructing `MegaDelayEditor` sets initial size `1240 x 720`.
2. Setting active taps to `2`, resizing editor to `1080 x 560`, toggling `stackVertical` (`false` then `true`), then setting active taps to `16` and resizing to `1920 x 1200` succeeds without crash and keeps `MultitapTimeline` bounds positive (`width > 1000`, `height == 104`).

- [ ] **Step 2: Run `MegaDelayTests` to confirm failure on `1240 x 720` / timeline checks**

Run: `cmake --build build --target MegaDelayTests -j8 && ./build/MegaDelayTests_artefacts/MegaDelayTests`
Expected: FAIL (`getWidth() == 1200`, expected `1240`).

- [ ] **Step 3: Update `PluginEditor.h` and `PluginEditor.cpp`**

- Add compact private `SafetyMeter : public juce::Component` inside `MegaDelayEditor` (`32 x 32` or `36 x 32` dual vertical bar: left bar = smoothed output level in `#74c69d`, right bar = smoothed limiter GR drop from top in `#d9a441`/`#c94a4a`, `0.82f` per-tick decay at 30 Hz).
- Top Bar (`80px` height on 4px grid):
  - `brandTitleLabel` + `bpmStatusLabel`
  - `timeSlider` + `tapTempoBtn ("Tap")` calling `proc.registerTapTempoClick()` + `syncBtn`
  - `serialModeBtn` (action button, not APVTS-attached to `parallelSerial`; displays `"All S"` when `proc.areAllActiveTapsSerial()` else `"All P"`, clicking toggles `proc.setAllTapsSerialBlend(allSerial ? 0.0f : 1.0f)`)
  - `feedbackSlider`, `mixSlider`, `killDryBtn`, `trailsBtn`
  - `-` `tapCountLabel` `+`, `layoutToggleBtn` (initialized from and writing `proc.getStackVerticalPref()` / `setStackVerticalPref()`)
  - `safetyMeter`, `scanBtn`, `panicBtn`
- Place `MultitapTimeline timeline { proc };` (`104px` height, `8px` gap above and below) between Top Bar and `tapViewport`, wiring `timeline.onOpenTapGui = [this] (int idx) { openHostWindow (idx); };`.
- In `TapStrip`:
  - Add `juce::TextButton sourceBtn` (`"In"` disabled on `index == 0`; `"P"`/`"S"` toggle on `index > 0` bound via `onClick` + `refreshDynamicState` to `proc.getTapSerialBlend(index) >= 0.5f` / `proc.setTapSerialBlendParam(index, ...)`).
  - Align `sourceBtn` (`32px` wide in row mode right after `sleepBtn`; compact pill in column mode next to `subdivBox`) on the 4px grid so all 8 rows fits cleanly in `720 - 24 - 80 - 8 - 104 - 8 = 496px` (`~58px` per row, `kMinRowH = 52`).
- Set `setResizable (true, true)`, `setResizeLimits (1080, 560, 1920, 1200)`, and `setSize (1240, 720)` after constructing all children.

- [ ] **Step 4: Build all targets (`MegaDelayTests`, `Standalone`, `VST3`, `AU`), run tests, and install `VST3`**

Run: `cmake --build build -j8 && ./build/MegaDelayTests_artefacts/MegaDelayTests && rm -rf ~/Library/Audio/Plug-Ins/VST3/MegaDelay.vst3 && cp -R build/MegaDelay_artefacts/VST3/MegaDelay.vst3 ~/Library/Audio/Plug-Ins/VST3/`
Expected: PASS (exit code 0 on all targets and unit tests).

- [ ] **Step 5: Commit Task 3**

```bash
git add PluginEditor.h PluginEditor.cpp Tests.cpp
git commit -m "Integrate v1.2 Top Bar controls, SafetyMeter, MultitapTimeline, and per-tap P/S UI"
```
