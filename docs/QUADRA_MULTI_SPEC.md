# Quadra Suite â€” 4-Slot Multi Workstation Specification (Option A)

**Target Repository:** `Y:\Antigravity\fanfare-instruments`
**Live Upstream Sources (READ-ONLY):** `Y:\Antigravity\fanfare\Source` (`FANFARE_SOURCE_DIR`)
**Build Output:** `Quadra.vst3`, `Quadra.exe` (Standalone), `Quadra.component` (macOS AU)

---

## 1. Goal & Product Vision

Transform **Quadra (by Fanfare)** from a single-instrument 5-tab radio switcher into a true **4-Slot Multi-Instrument Workstation** (Omnisphere / Roland Fantom style) that lives up to its name:

- **4 universal instrument slots (`SLOT 1` â€“ `SLOT 4`)** running inside one plugin instance.
- Each slot can independently load **any** of the 5 live Fanfare engines â€” **Sampler (SF2/SFZ)**, **B3 Organ**, **Electric Piano**, **Poloshirt FM**, or **Hairspray VA** â€” or be **Empty**.
- Slots can run **simultaneously** as **splits**, **layers**, or **multi-timbral DAW channels** (e.g., Ch 1 = B3 Organ, Ch 2 = Electric Piano, Ch 3 = SF2 Strings, Ch 4 = Hairspray Pad â€” or all on Omni with key-range splits).
- Selecting a slot mounts that slot's **real live boutique Fanfare faceplate** in the main canvas.
- Entire 4-slot performances save and recall as **Quadra Multis** (`.quadra.json`) as well as inside DAW project state.

---

## 2. Hard Invariants (Do Not Violate)

1. **`FANFARE_SOURCE_DIR` (`../fanfare/Source`) is strictly READ-ONLY.** Do not copy, fork, or edit files inside `Y:\Antigravity\fanfare\Source`. All changes live inside `Y:\Antigravity\fanfare-instruments`.
2. **Never kill a running `Fanfare.exe`.**
3. **Zero emojis** in UI text, C++, CMake, or logs.
4. **No monolithic files.** Split new functionality into clean, focused modules (`QuadraSlotConfig.h`, `QuadraMultiRack.h/.cpp`, `QuadraMultiPreset.h/.cpp`, `QuadraSlotBar.h/.cpp`, `QuadraSlotRoutingPopover.h/.cpp`, `QuadraEmptySlotView.h/.cpp`).
5. **Heap-allocate `RackSlot` instances.** Each `RackSlot` is ~1.09 MB; never place `RackSlot` or `QuadraPluginProcessor` by value on the stack.
6. **Zero heap allocations or locks on the audio thread (`processBlock`).** All scratch audio buffers, per-slot `juce::MidiBuffer`s, and note-tracking bitsets must be pre-allocated in `prepareToPlay()`.
7. **Preserve i18n from day one.** Wrap all new user-visible strings in `TR_ID("quadra:...", "English")` / `TR(...)` via `InstrumentI18n.h` (`Fanfare::I18n`).
8. **Backwards compatibility.** Existing DAW projects saved with v1 state (`activeInstrument` + single slot) must load cleanly into Slot 1 (Slots 2â€“4 Empty).
9. **Tests must pass.** Both `Quadra_render_test` and `Quadra_vst3_load_test` must pass 100% in Release via `ctest -C Release --output-on-failure`.

---

## 3. Data Model & Engine Architecture

### 3.1 Engine & Slot Types (`Source/QuadraSlotConfig.h`)

```cpp
namespace quadra {

inline constexpr int kNumSlots = 4;

enum class EngineType : int {
  Empty     = 0,
  SoundFont = 1, // Live SoundFontProcessor (SF2/SFZ)
  B3Organ   = 2, // Live B3OrganProcessor
  EpPiano   = 3, // Live EpPianoProcessor (Rhodes / Wurlitzer)
  FmSynth   = 4, // Live FmSynthProcessor (Poloshirt FM)
  VaSynth   = 5, // Live FanfareSynthProcessor (Hairspray VA)
  Count     = 6
};

struct SlotRouting {
  std::atomic<int>   engine{static_cast<int>(EngineType::Empty)};
  std::atomic<bool>  mute{false};
  std::atomic<bool>  solo{false};
  std::atomic<float> level{0.80f};       // 0.0 .. 1.0
  std::atomic<float> pan{0.0f};          // -1.0 .. +1.0 (constant-power)
  std::atomic<int>   midiChannel{0};     // 0 = Omni, 1..16 = channel filter
  std::atomic<int>   keyLow{0};          // 0..127 MIDI note
  std::atomic<int>   keyHigh{127};       // 0..127 MIDI note
  std::atomic<int>   transpose{0};       // -24..+24 semitones
  std::atomic<bool>  sustainEnabled{true};
};

} // namespace quadra
```

Default initial state (Init Multi):
- **Slot 1:** `EngineType::SoundFont`, `midiChannel = 0` (Omni), `keyLow = 0`, `keyHigh = 127`, `level = 0.80f`, `mute = false`.
- **Slots 2â€“4:** `EngineType::Empty`, `midiChannel = 0`, `keyLow = 0`, `keyHigh = 127`, `level = 0.80f`.

### 3.2 Multi-Slot Audio Engine (`QuadraPluginProcessor`)

- Own `std::array<std::unique_ptr<RackSlot>, kNumSlots> slots;` (heap-allocated in constructor; ~4.36 MB total).
- In `prepareToPlay(sampleRate, maxBlockSize)`:
  - Prepare all 5 engines inside each of the 4 `RackSlot`s (or prepare lazily on engine assignment if startup time > 250 ms â€” measure in `Quadra_render_test`!).
  - Pre-allocate:
    - `juce::AudioBuffer<float> slotScratch` (2 channels Ã— `preparedMaxBlock`)
    - `std::array<juce::MidiBuffer, kNumSlots> slotMidi` (with `.ensureSize(2048)`)
    - `juce::MidiBuffer chunkMidi`
- In `processBlock(buffer, midi)`:
  1. Clear `buffer` (generator plugin).
  2. Sync changed APVTS parameters into `SlotRouting` atomics and active SoundFont/engine atomics.
  3. Compute `bool anySolo = false` across all 4 slots (ignoring `Empty` slots).
  4. Process in chunks `<= preparedMaxBlock` (existing chunking invariant).
  5. For each slot `i` in `0..3`:
     - Read `EngineType eng` (`acquire`). If `eng == Empty`, skip (0 CPU).
     - Detect engine transition (`eng != lastRenderedEngine[i]`): call `resetSlotEngine(i, lastRenderedEngine[i])` + clear `heldNotes[i]`, update `lastRenderedEngine[i] = eng`.
     - Determine `bool audible = !mute && (!anySolo || solo)`.
     - **MIDI routing & stuck-note protection (`routeMidiForSlot(i, chunkMidi, slotMidi[i], audible)`):**
       - Filter by `midiChannel` (`0` = accept all channels, `1..16` = match `msg.getChannel()`).
       - For `noteOn`: check `note >= keyLow && note <= keyHigh` and `audible`. Apply `transpose` (clamped `0..127`). Record `heldInputNotes[i][inNote] = true` and `transposedNoteMap[i][inNote] = outNote`.
       - For `noteOff`: **always** check `heldInputNotes[i][inNote]` â€” even if `keyLow`/`keyHigh`, `transpose`, `midiChannel`, or `mute` changed while the key was held! Emit `noteOff` for `transposedNoteMap[i][inNote]` and clear the bit. (Zero stuck notes ever.)
       - For `CC64` (sustain): pass through only if `sustainEnabled` is true (if disabled while pedal is down, emit `CC64 = 0` once).
       - For pitch bend, mod wheel (`CC1`), expression (`CC11`), other CCs: pass through matching channel.
     - If `!audible` and no release tail active, skip rendering audio.
     - Clear `slotScratch`, render the active engine of `slots[i]` into `slotScratch` with `slotMidi[i]`.
     - Compute per-slot peak meter (`slotPeak[i]` atomic float for UI LED/meter).
     - Mix `slotScratch` into `buffer` with smoothed `level` and constant-power `pan` (`cos(theta)` / `sin(theta)`).
  6. Apply smoothed `masterGain` and a zero-latency soft safety ceiling (`tanh` knee above `0.95`, NaN/Inf scrubbed to `0.0f`).

### 3.3 Host Automation Parameters (`Source/QuadraParamSpecs.h`)

Expose stable, English host-automation parameter IDs (never localize parameter IDs/names so DAW automation lanes never break on language switch):

- Global:
  - `masterGain` ("Master Volume", `0..1`, default `0.80`)
  - `selectedSlot` ("Selected Slot", Choice `Slot 1..Slot 4`, default `0`)
- Per-slot (`s` = `1..4`):
  - `slot{s}_engine` ("Slot {s} Engine", Choice: `Empty, Sampler, B3 Organ, Electric Piano, Poloshirt FM, Hairspray VA`)
  - `slot{s}_level` ("Slot {s} Level", Float `0..1`, default `0.80`)
  - `slot{s}_pan` ("Slot {s} Pan", Float `-1..+1`, default `0.0`)
  - `slot{s}_mute` ("Slot {s} Mute", Bool, default `false`)
  - `slot{s}_solo` ("Slot {s} Solo", Bool, default `false`)
  - `slot{s}_midiCh` ("Slot {s} MIDI Channel", Choice `Omni, Ch 1..Ch 16`, default `0`)
  - `slot{s}_transpose` ("Slot {s} Transpose", Int/Float `-24..+24`, default `0`)
- Tempo sync:
  - `delaySync` ("Delay Tempo Sync", Bool, default `false`) â€” applies host BPM to any active SoundFont slot's delay time (`60000 / BPM`, clamped `40..800 ms`).

---

## 4. State Persistence & Multi Preset System (`Source/QuadraMultiPreset.h/.cpp`)

### 4.1 DAW State (`getStateInformation` / `setStateInformation`)

Store a versioned JSON payload inside the XML state wrapper:

```json
{
  "schemaVersion": 2,
  "selectedSlot": 0,
  "masterGain": 0.80,
  "multiName": "Init: Quadra SF2",
  "slots": [
    {
      "engine": "SoundFont",
      "level": 0.80,
      "pan": 0.0,
      "mute": false,
      "solo": false,
      "midiChannel": 0,
      "keyLow": 0,
      "keyHigh": 127,
      "transpose": 0,
      "sustainEnabled": true,
      "engineState": { /* live processor getState() JSON */ }
    }
    // ... slots 2..4
  ]
}
```

**v1 Migration Rule:** If `schemaVersion` is missing or `1` (the previous single-slot format with `activeInstrument` and top-level `sf2`/`b3`/`ep`/`fm`/`va` keys), automatically map `activeInstrument` and its state into **Slot 1**, leave **Slots 2â€“4** as `Empty`, and set `selectedSlot = 0`.

### 4.2 Multi Presets (`.quadra.json`)

- **User directory:** `<FanfareConstants::getAppDirectory()>/quadra_multis/` (shared across VST3, AU, and Standalone).
- **Bundled Factory Multis** (compiled in code or JSON data, always available even before any Sound Library pack is downloaded):
  1. `Init â€” Sampler` (Slot 1: Sampler)
  2. `Init â€” B3 Organ` (Slot 1: B3 Organ)
  3. `Init â€” Electric Piano` (Slot 1: Electric Piano)
  4. `Init â€” Poloshirt FM` (Slot 1: Poloshirt FM)
  5. `Init â€” Hairspray VA` (Slot 1: Hairspray VA)
  6. `Gospel Split â€” B3 + EP` (Slot 1: B3 Organ `C-2..B3`, Slot 2: Electric Piano `C4..G8`)
  7. `80s Ballad Layer â€” EP + FM + VA Pad` (Slot 1: EP, Slot 2: Poloshirt FM, Slot 3: Hairspray VA)
  8. `4-Channel DAW Multi` (Slot 1: Sampler Ch 1, Slot 2: B3 Ch 2, Slot 3: EP Ch 3, Slot 4: VA Ch 4)

---

## 5. UI Architecture

### 5.1 Top Multi Bar (`Source/QuadraSlotBar.h/.cpp`, height ~62 px)

Layout from left to right on `#111419` studio-slate background with `#252b36` bottom border:

1. **Brand Mark (`44Ã—44 px`):** Existing `QuadraBrandMark` â€” morphs its center glyph to match the currently selected slot's `EngineType` (4-bar meter for Sampler/Empty, drawbars for B3, keybed for EP, FM wave for DX, sawtooth for VA).
2. **4 Equal-Width Slot Cards (`SLOT 1` â€“ `SLOT 4`):**
   - **Selected state:** Warm amber (`#d99b38`) 2 px bottom indicator + slightly lifted slate surface (`#242c38`).
   - **Top row of each card:**
     - Slot number badge (`1`, `2`, `3`, `4`) + live green/amber activity dot driven by `slotPeak[i]`
     - Engine selector `ComboBox` (`Empty`, `Sampler`, `B3 Organ`, `E-Piano`, `Poloshirt FM`, `Hairspray VA`)
     - Compact `M` (Mute) and `S` (Solo) toggle pills
   - **Bottom row of each card:**
     - Horizontal mini `Level` slider
     - Clickable **Routing Pill** (e.g., `ALL | C-2..G8` or `CH2 | C3..G8 +12`) â€” clicking opens `QuadraSlotRoutingPopover` (`CallOutBox`) with:
       - MIDI Channel selector (`Omni`, `1`â€“`16`)
       - Key Range `Low` / `High` note selectors + **Learn Low / Learn High** (captures next played MIDI note!)
       - Transpose (`-24..+24 st`)
       - Pan slider (`L..C..R`)
       - Sustain Pedal enable toggle
3. **Multi Preset Controls (right side, ~220 px):**
   - `<` | `Multi Preset ComboBox` | `>` | `Save` | `Init`
   - Clean compact Master Volume mini-fader + Master stereo peak meter.

### 5.2 Main Faceplate Area (`QuadraPluginEditor`)

- If the selected slot's engine is **`Empty`**: mount `QuadraEmptySlotView` â€” a clean dark-slate studio launcher with 5 tactile engine cards (**Sampler SF2/SFZ**, **B3 Organ**, **Electric Piano**, **Poloshirt FM**, **Hairspray VA**), each with a 1-line description and a click-to-load action. No blank dead space.
- If the selected slot has an active engine: mount its real live boutique UI (`SoundFontComponent`, `B3OrganComponent`, `EpPianoComponent`, `FmSynthComponent`, `FanfareSynthComponent`) bound to `proc.getSlot(selectedSlot)` (chain index `0`).
- **Live i18n rebuild:** When `Fanfare::I18n` broadcasts a language change, rebuild the mounted faceplate and refresh all `QuadraSlotBar` and `PluginFooterBar` labels.

### 5.3 Bottom Footer Bar

Keep `quadra::i18n::PluginFooterBar` (`Quadra by Fanfare`, `Setup`, `Tour`, `Audio`, and the 24-language switcher).

---

## 6. Phased Delivery Plan & Acceptance Criteria

### Phase 1 â€” Multi-Slot Audio Engine, MIDI Routing & v2 State
- Implement `QuadraSlotConfig.h`, update `QuadraParamSpecs.h`, and refactor `QuadraPluginProcessor.h/.cpp` to own 4 heap-allocated `RackSlot`s with lock-free per-slot MIDI channel/key-split/transpose routing, stuck-note prevention, solo/mute, constant-power pan, and v2 state (with v1 backwards-compatible migration).
- **Acceptance test (`Quadra_render_test`):**
  - Load `B3Organ` in Slot 1 (`midiChannel = 1`) and `EpPiano` in Slot 2 (`midiChannel = 2`), render simultaneous notes on Ch 1 and Ch 2, assert both produce non-zero finite audio and channel isolation holds.
  - Verify key-split isolation (`Slot 1: 0..59`, `Slot 2: 60..127`) and zero stuck notes when changing transpose/key range while a note is held.
  - Verify v2 state round-trip (all 4 slots + routing + engine state) AND v1 state migration into Slot 1.

### Phase 2 â€” 4-Slot Multi Top Bar, Routing Popover & Empty Slot Launcher
- Implement `QuadraSlotBar.h/.cpp`, `QuadraSlotRoutingPopover.h/.cpp`, and `QuadraEmptySlotView.h/.cpp`.
- Wire into `QuadraPluginEditor.h/.cpp`, syncing `QuadraBrandMark` to the selected slot's engine.
- **Acceptance test:** Editor instantiates, switches across all 4 slots (including `Empty` and all 5 engines), opens routing popover, paints cleanly at `1280Ã—860` and `980Ã—640`, and survives live i18n language switch (`en -> es -> ja -> en`).

### Phase 3 â€” Multi Presets & End-to-End VST3 Verification
- Implement `QuadraMultiPreset.h/.cpp` with bundled Factory Multis and user Save/Load in `quadra_multis/`.
- Update `Quadra_vst3_load_test` to verify all new host parameters, multi-slot audio rendering through `Quadra.vst3`, editor open/paint, and state round-trip.
- Build and verify:
  ```bat
  set CMAKE="C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
  %CMAKE% --build C:\temp\fanfare-instruments-build --config Release --parallel
  cd C:\temp\fanfare-instruments-build && ctest -C Release --output-on-failure
  ```
- **Done when:** `Quadra.vst3` and `Quadra.exe` build with zero errors, **100% of CTests pass**, and loading a 2-engine split (e.g., *Gospel Split: B3 + EP*) plays both engines simultaneously in a DAW or Standalone with zero stuck notes or glitches.

---

### Phase 4 â€” Omnisphere-Style Multi Workspace, 3 Modular Aux FX Racks, Multi-Out & i18n Overlay

Upgrade Quadra's UI and routing into a full **Omnisphere-style Multi workstation**:
- **Slim top bar** (`[ 1 ] [ 2 ] [ 3 ] [ 4 ] | [ MULTI ]`, Multi Preset selector, Master Volume + stereo meter) so active instrument faceplates get maximum vertical space.
- **Dedicated `[ MULTI ]` workspace** with 3 sub-tabs: **`MIXER`** | **`FX`** | **`STACK`**.
- **Multi-Output DAW routing (`Out A` â€“ `Out D`)** per slot (with graceful fallback to `Out A` in Standalone / stereo-only hosts).
- **3 Modular Aux FX Racks (`AUX 1`, `AUX 2`, `AUX 3`)**, each chaining up to **4 user-selectable FX modules** with **savable FX chain presets** (`.quadra-fx.json`), plus a Master Bus `SynthEq3Band` + `MasterOutputLimiter`.
- **23-language i18n overlay** (`Resources/quadra_i18n.json`) for all `quadra:*` and `plugin:*` strings.

---

#### 4.1 Multi-Output Support (`Out A` â€“ `Out D`)

- Configure `QuadraPluginProcessor`'s `BusesProperties` with 4 stereo output buses:
  - Bus 0: `"Out A (Main)"` â€” stereo, **enabled by default** (`true`)
  - Bus 1: `"Out B"` â€” stereo, **disabled by default** (`false`)
  - Bus 2: `"Out C"` â€” stereo, **disabled by default** (`false`)
  - Bus 3: `"Out D"` â€” stereo, **disabled by default** (`false`)
- Implement `isBusesLayoutSupported(const BusesLayout& layouts) const`:
  - Bus 0 (Main) must be `juce::AudioChannelSet::stereo()`.
  - Buses 1â€“3 may each independently be `disabled()` or `stereo()`.
- Add `std::atomic<int> outputBus{0};` (`0..3` = `Out A..Out D`) and `std::atomic<float> auxSend[3]{0.0f, 0.0f, 0.0f};` (`0..1` per slot) to `quadra::SlotRouting` (`Source/QuadraSlotConfig.h`).
- In `processBlock()`:
  - Clear all enabled output buses before summing.
  - For each audible slot `i`:
    - Sum `slotScratch` (with level + constant-power pan) into the slot's selected `outputBus` if that bus is enabled by the host (`getBus(false, busIdx)->isEnabled()` and `busBuf.getNumChannels() >= 2`); otherwise **fall back to `Out A (Main)`** so Standalone and stereo hosts never lose audio.
    - Simultaneously accumulate post-fader `slotScratch * auxSend[a]` into pre-allocated `auxBusScratch[a]` (`a = 0..2`, zero audio-thread allocations).
  - Process each of the 3 Aux FX Racks on `auxBusScratch[a]` and sum its stereo return (scaled by `returnLevel`) into its configured `outputBus` (default `Out A`, falling back to `Out A` if disabled).
  - Run Master `SynthEq3Band` + `masterGain` + `Fanfare::MasterOutputLimiter` (`-0.3 dBFS`, pre-limiter NaN/Inf scrub) on `Out A (Main)`, and apply `MasterOutputLimiter` (separate lightweight instances per enabled aux bus `Out Bâ€“D`) so no output bus can ever clip or emit NaN/Inf.

---

#### 4.2 Three Modular Aux FX Racks (`Source/QuadraFxRack.h/.cpp` & `Source/QuadraFxChainPreset.h/.cpp`)

Each of the 3 Aux Racks (`AUX 1`, `AUX 2`, `AUX 3`) owns **4 serial module slots (`M1` â€“ `M4`)** plus rack-level `bypass`, `returnLevel` (`0..1`, default `0.85`), `outputBus` (`0..3`, default `0` = `Out A`), and `chainName`.

**Available FX Module Types (`quadra::FxModuleType`)** â€” reusing live Fanfare DSP from `FANFARE_SOURCE_DIR` (read-only):
1. `Empty` (bypassed, 0 CPU)
2. `Eq3Band` â€” `FanfareSynth::Dsp::SynthEq3Band` (`Synth/dsp/SynthEq3Band.h`): `Low` (`-12..+12 dB`), `Mid` (`-12..+12 dB`), `High` (`-12..+12 dB`)
3. `JunoChorus` â€” `FanfareSynth::Dsp::JunoChorus` (`Synth/dsp/JunoChorus.h`): `Depth/Mix` (`0..1`), `Rate` (`0..1`)
4. `PingPongDelay` â€” `FanfareSynth::Dsp::PingPongDelay` (`Synth/dsp/PingPongDelay.h`): `Mix` (`0..1`), `TimeMs` (`40..1000`), `Feedback` (`0..0.85`), `Sync` (`bool`, locks to host `AudioPlayHead` BPM)
5. `LushReverb` â€” `FanfareDSP::LushReverb` (`LushReverb.h`): `Mix` (`0..1`), `Size` (`0..1`), `Damping` (`0..1`)
6. `BusComp` â€” clean stereo optical/VCA glue compressor (header-only in `QuadraFxRack.h`): `Amount/Threshold` (`0..1`), `Ratio` (`1.5..8.0`), `Makeup` (`0..12 dB`)
7. `TubeDrive` â€” warm oversampled soft-knee triode/tape saturation (header-only in `QuadraFxRack.h`): `Drive` (`0..1`), `Tone` (`0..1`), `Mix` (`0..1`)

**Real-time invariants:**
- Pre-allocate all module DSP instances (or fixed-capacity per-slot pools) inside `prepare(sampleRate, maxBlockSize)` â€” **zero heap allocations and zero mutex locks in `processBlock()`**.
- Each module has its own `bypass` atomic and up to 4 normalized/typed atomic parameters (`p0..p3`).
- Skip processing an entire Aux Rack when `!anySlotSendsTo(a)` and its tail counter has drained (0 idle CPU).
- `reset()` clears all delay/reverb/chorus/comp buffers immediately across all 3 racks.

**Savable FX Chain Presets (`.quadra-fx.json`):**
- User directory: `<FanfareConstants::getAppDirectory()>/quadra_fx_chains/`
- JSON schema: `{ "schemaVersion": 1, "name": "...", "modules": [ { "type": "...", "bypass": false, "p0": ..., "p1": ..., "p2": ..., "p3": ... }, ... ] }` (4 entries).
- **Bundled Factory FX Chains** (always available):
  1. `Init â€” Empty`
  2. `80s Juno Chorus` (`JunoChorus â†’ Eq3Band`) â€” default for **Aux 1**
  3. `Tempo Ping-Pong Echo` (`PingPongDelay [Sync] â†’ Eq3Band`) â€” default for **Aux 2**
  4. `Studio Hall Reverb` (`LushReverb â†’ Eq3Band`) â€” default for **Aux 3**
  5. `Warm Tape & Room` (`TubeDrive â†’ LushReverb â†’ BusComp`)
  6. `Lush Shimmer Stack` (`JunoChorus â†’ PingPongDelay â†’ LushReverb â†’ Eq3Band`)

---

#### 4.3 Host Automation Parameters (`Source/QuadraParamSpecs.h`)

Add clean, stable English host parameters (additive to Phases 1â€“3):
- Per-slot (`s = 1..4`):
  - `slot{s}_outBus` ("Slot {s} Output Bus", Choice: `Out A, Out B, Out C, Out D`, default `0`)
  - `slot{s}_aux1` ("Slot {s} Aux 1 Send", Float `0..1`, default `0.0`)
  - `slot{s}_aux2` ("Slot {s} Aux 2 Send", Float `0..1`, default `0.0`)
  - `slot{s}_aux3` ("Slot {s} Aux 3 Send", Float `0..1`, default `0.0`)
- Aux Rack Returns (`a = 1..3`):
  - `aux{a}_return` ("Aux {a} Return", Float `0..1`, default `0.85`)
  - `aux{a}_bypass` ("Aux {a} Bypass", Bool, default `false`)
- Master Bus EQ:
  - `masterEqLow` / `masterEqMid` / `masterEqHigh` (`-12..+12 dB`, default `0.0`)

*(Individual FX module slot assignments and inner module parameters are persisted in v2 DAW state, `.quadra.json` Multi presets, and `.quadra-fx.json` FX chain presets.)*

---

#### 4.4 Omnisphere-Style UI Architecture

1. **Slim Top Navigation Bar (`Source/QuadraSlotBar.h/.cpp`, height ~48 px):**
   - Left: Morphing `QuadraBrandMark` (morphs to selected slot's engine, or 4-bar Quadra mark when on `MULTI`).
   - Center-left: Multi Preset selector (`<` `[Multi Name v]` `>` `Save` `Init`).
   - Center: Clean numbered view selector tabs: **`[ 1 ] [ 2 ] [ 3 ] [ 4 ] | [ MULTI ]`**
     - Tabs `1`â€“`4` show a subtle status dot when non-empty (brightening on audio activity) and amber underline when selected.
     - Clicking `1`â€“`4` mounts that slot's live boutique faceplate (or `QuadraEmptySlotView` if Empty) across the full canvas.
     - Clicking **`MULTI`** mounts `QuadraMultiView`.
   - Right: Master Volume horizontal fader + live stereo peak meter.

2. **Dedicated Multi Workspace (`Source/QuadraMultiView.h/.cpp`)** with 3 sub-tabs (`MIXER` | `FX` | `STACK`):
   - **`MIXER` (`Source/QuadraMultiMixerTab.h/.cpp`):**
     - 4 spacious horizontal rows (Slots 1â€“4), modelled directly on Omnisphere's Multi Mixer:
       - Slot `#` + activity LED
       - Stacked **`CH.`** (`Omni / 1..16`) and **`OUT`** (`Out A..D`) dropdown pills
       - **`M`** (Mute) / **`S`** (Solo) toggles
       - **Engine selector + quick Edit button** (clicking Edit jumps straight to that slot's faceplate!)
       - Long horizontal **Level** fader
       - **PAN** rotary knob
       - **AUX 1**, **AUX 2**, **AUX 3** rotary send knobs (labeled with each Aux Rack's active chain name as tooltip)
   - **`FX` (`Source/QuadraMultiFxTab.h/.cpp`):**
     - Selector pills for **`AUX 1`**, **`AUX 2`**, **`AUX 3`**, and **`MASTER`**:
       - **Aux 1â€“3 view:** Chain preset bar (`<` `[Chain Name v]` `>` `Save Chain` `Init`), Return level, Bypass, Output Bus (`Out A..D`), and **4 side-by-side FX Module Cards (`SLOT 1` â€“ `SLOT 4`)** where each card has a Module Type dropdown (`Empty / 3-Band EQ / Juno Chorus / Ping-Pong Delay / Lush Reverb / Bus Comp / Tube Drive`), a Bypass toggle, and its 2â€“4 clean rotary controls.
       - **Master view:** 3-Band Master EQ (`Low / Mid / High`), Master Volume, and `MasterOutputLimiter` GR meter (`-0.3 dBFS`).
   - **`STACK` (`Source/QuadraMultiStackTab.h/.cpp`):**
     - Visual keyboard ruler across the top (`C-2..G8`) with 4 horizontal colored key-zone bars (Slots 1â€“4) showing each slot's `keyLow..keyHigh` range â€” draggable Low/High handles plus `Learn Low` / `Learn High`, `Transpose` (`-24..+24 st`), and `Sustain` toggle per slot.

---

#### 4.5 State & Preset Persistence (Additive, Backwards-Compatible)

- Extend v2 DAW state and `.quadra.json` Multi presets additively:
  - Per slot: add `"outputBus"` (default `0`) and `"auxSends": [0.0, 0.0, 0.0]`.
  - Top-level: add `"auxRacks": [ ...3 racks... ]` and `"masterEq": { "low": 0, "mid": 0, "high": 0 }`.
- Missing fields default cleanly (all sends `0.0`, `Out A`, default Aux 1â€“3 factory chains, flat Master EQ) so existing v1 and early v2 states load with zero breakage.

---

#### 4.6 Full 23-Language i18n Overlay (`Resources/quadra_i18n.json`)

Because `FANFARE_SOURCE_DIR` and `../fanfare/i18n/` are read-only, keep all Quadra-specific UI translations inside `fanfare-instruments`:
- Add `Resources/quadra_i18n.json` (embedded via `juce_add_binary_data`) covering **every** `quadra:*` and `plugin:*` `TR_ID` key across all **23 non-English locales** (`bn`, `de`, `el`, `es`, `fr`, `hi`, `hu`, `id`, `it`, `ja`, `ko`, `ms`, `nl`, `pa`, `pl`, `pt`, `ru`, `th`, `tl`, `tr`, `uk`, `vi`, `zh`) â€” zero empty values, zero em dashes, button-width-safe, zero emojis.
- In `Source/InstrumentI18n.cpp`, merge the active language's `quadra_i18n.json` `byId` entries with Fanfare's base catalog on init and language switch (without mutating `%APPDATA%\Fanfare\i18n\*.json`).

---

#### 4.7 Acceptance Criteria (`Quadra_render_test` & `Quadra_vst3_load_test`)

- **Multi-Out routing:** Enable `Out A` + `Out B` in a test layout, route Slot 1 (B3) to `Out A` and Slot 2 (EP) to `Out B`, render simultaneous notes, and assert Bus 0 has only B3 audio and Bus 1 has only EP audio; disable `Out B` and assert Slot 2 gracefully falls back to `Out A`.
- **Modular Aux FX Racks:** Configure Aux 1 with `JunoChorus â†’ PingPongDelay â†’ LushReverb`, send Slot 1 into Aux 1 (`aux1 = 0.6`), assert measurable wet reverb/delay tail after note-off, assert `aux1_bypass = true` silences the tail, assert `reset()` clears all tails immediately, and verify `.quadra-fx.json` chain save/load round-trip.
- **Limiter & stability:** Drive hot 4-slot summed audio + Aux returns into `MasterOutputLimiter` and assert `0 NaN/Inf` and peak `<= 1.0`.
- **UI & i18n:** Instantiate `QuadraPluginEditor`, switch across `[1..4]` and `[MULTI]` (`MIXER`, `FX`, `STACK`), paint cleanly at `1280Ã—860` and `980Ã—640`, and verify live `en â†’ es â†’ ja â†’ en` translation of both trunk and `quadra:*` strings.
- **VST3 host check:** `Quadra_vst3_load_test` loads `Quadra.vst3`, verifies all multi-slot + aux + multi-out parameters reach the host, renders multi-slot audio cleanly, opens/paints editor, and round-trips v2 state.



