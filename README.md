# Quadra (by Fanfare)

Fanfare's instrument suite as free, zero-DRM, DAW-ready plugins (**VST3**,
**AU** on macOS, and **Standalone**), with the real boutique Fanfare UIs,
shared Sound Library onboarding, and built-in multi-language i18n from day one.

## Included instruments (5-in-1 plugin)

All five Fanfare instruments are built into the single **Quadra** plugin
(`Quadra.vst3` / `Quadra.exe`) with a top switcher bar and full DAW state
persistence:

| Tab | Engine | Live boutique UI | Status |
|---|---|---|---|
| **Quadra SF2** | 4-part SF2/SFZ workstation (`SoundFontProcessor`) | `SoundFontComponent` | Built & passing |
| **B3 Organ** | Tonewheel organ + Leslie 122 (`B3OrganProcessor`) | `B3OrganComponent` | Built & passing |
| **Electric Piano** | Rhodes / Wurlitzer physical models (`EpPianoProcessor`) | `EpPianoComponent` | Built & passing |
| **Poloshirt FM** | 6-op FM synth (`FmSynthProcessor`) | `FmSynthComponent` | Built & passing |
| **Hairspray VA** | Virtual analog synth (`FanfareSynthProcessor`) | `FanfareSynthComponent` | Built & passing |

## Hard rules this project follows

1. **The Fanfare trunk is read-only.** Every DSP and UI file is compiled live
   from the trunk checkout via the `FANFARE_SOURCE_DIR` CMake variable. Nothing
   is copied, forked, or modified. Default: `../fanfare/Source` relative to this
   project (i.e. `Y:\Antigravity\fanfare\Source`); override with
   `-DFANFARE_SOURCE_DIR=<fanfare-checkout>/Source`.
2. Never kill a running `Fanfare.exe`.
3. Zero emojis in UI, C++, CMake, or logs.
4. The UI is the **real** boutique Quadra UI
   (`Source/Synth/SoundFont/ui/SoundFontComponent.h` + `Quadra*.h`), not a
   generic knob grid.

## What is compiled from the live trunk

- **Engine:** `Synth/SoundFont/SoundFontEngine.cpp` plus the header-only
  `SoundFontProcessor.h` / `SoundFontLayer.h` / `SoundFontFxChain.h` /
  `SoundFontPresetCatalog.h` / `SfzEngine.h` / `tsf.h` closure, and its
  out-of-tree dependencies (`LushReverb.h`, `Synth/B3/B3Leslie122.h`,
  `Synth/dsp/*`, sfizz).
- **UI:** `Synth/SoundFont/ui/SoundFontComponent.h` (4,181-line header-only
  boutique component) + `Quadra*.h`, `NowPlayingCard.cpp`,
  `NowPlayingThumbResolver.cpp`, `SoundCartVisuals.h`.
- **RackSlot:** the UI constructor takes a `RackSlot&`, so the plugin compiles
  the live `RackSlot.h` closure (~100 headers) and owns one real `RackSlot`,
  driving chain slot 0's `SoundFontProcessor` exactly like the app does. The
  other rack engines (B3, EP, FM, sampler, MP3, pedalboard/NAM) are dormant
  members. This is why the plugin also links `nam_core` and `shine_mp3`, and
  compiles the FM engine units the app compiles for the dormant FM members
  (`Synth/Fm/FmSupport.cpp` + the eight `Synth/Fm/msfa/*.cc` files, exactly as
  listed in the trunk root `CMakeLists.txt`).
- **Sound Library:** `SoundLibraryCatalog/Downloader/Store/Browser/Artwork/
  Sha256/RolandDiskExtractor.cpp` — the same catalog, downloader (SHA-256
  verify, HTTP resume, cancel), and **shared storage** as the app:
  `%APPDATA%\Fanfare\sound_library` (Windows) /
  `~/Library/Application Support/Fanfare/sound_library` (macOS), plus the shared
  `%APPDATA%\Fanfare\ui_settings.json`. Users who also install Fanfare Live
  never download the ~2 GB library twice, and onboarding state is shared.
- **Look and feel:** `BoutiqueLookAndFeel.cpp`, `AssetLoader.cpp`,
  `ThemeManager.h`, `ButtonRoles.h`, `I18n.h`, `FanfareConstants.h`,
  `AppSettings.h` — all compiled live.

## Shims (the complete list)

Only one shim file exists, and it is the same pattern the trunk's own
`plugin/` project uses:

| File | Purpose |
|---|---|
| `Source/JuceHeader.h` | Stand-in for the Projucer-generated `JuceHeader.h`. The live headers `#include <JuceHeader.h>` (angle brackets), so this directory wins on the include path and the trunk sources compile unmodified. |

No other shims were needed:

- `Source/BinaryData.h` in the trunk is self-contained (inline SVG data), so
  `AssetLoader.cpp` links as-is.
- `FanfareThumbsBinaryData.h` is **generated** by this project's
  `juce_add_binary_data(FanfareThumbs ...)` target from the trunk's own
  `Source/Resources/thumbs/**` images and `bundled_user_patches.json`.
- `FanfareI18nBinaryData.h` is **generated** by this project's
  `juce_add_binary_data(FanfareI18n ...)` target from the trunk's live
  `i18n/*.json` catalogs. `Source/InstrumentI18n.cpp` seeds them into the
  shared `%APPDATA%\Fanfare\i18n` directory on first editor open and
  initialises `Fanfare::I18n` (respecting the shared `uiLanguage` setting or
  OS locale), with a live language switcher in the reusable `PluginFooterBar`.
- `RackSlot` cannot be stubbed: `RackSlot.h` uses `#pragma once` and
  `SoundFontComponent.h` includes it via a quoted relative path
  (`../../../RackSlot.h`), which always resolves to the real file. Compiling
  the live closure is the faithful alternative, and it is what this project
  does.

## Layout

```
CMakeLists.txt                     project definition (modelled on trunk plugin/CMakeLists.txt)
Resources/Quadra_Icon.png          1024x1024 app icon (baked via ICON_BIG / ICON_SMALL)
Source/JuceHeader.h                the only shim
Source/InstrumentI18n.h/.cpp       shared i18n catalog seeding, init & PluginFooterBar switcher
Source/QuadraParamSpecs.h          host-automation parameter table (shared with tests)
Source/QuadraPluginProcessor.h/.cpp  AudioProcessor wrapping the live SoundFontProcessor
Source/QuadraPluginEditor.h/.cpp    hosts the real SoundFontComponent + PluginFooterBar
Tests/QuadraRenderTest.cpp          headless render/state/automation/tempo/i18n test
Tests/QuadraVst3LoadTest.cpp        loads the built Quadra.vst3 through JUCE's VST3 host
```

## Processor notes

- Owns one heap-allocated live `RackSlot` ("Quadra") via
  `std::unique_ptr<RackSlot>` and drives `slot->getSoundFont(0)`; `enabled` is
  set true at construction (a live slot, like the app's
  `setChainSlotSoundFont`). Keeping `RackSlot` (~1.09 MB) on the heap keeps
  `QuadraPluginProcessor` small (`static_assert(sizeof < 4096)`) so it can
  never overflow the default 1 MB Windows stack reserve.
- All four parts are switched on at construction. The engine defaults to
  Part A only (parts B-D are "aux" parts the app powers on when a sound is
  loaded into them); since all four part strips are host-automatable here,
  they all start active. Recalled project state still restores per-part power.
- **Part A automation targets dedicated engine atomics.** The engine keeps
  Part A's mix level/pan in `partALevel` / `partAPan` and re-derives
  `layer(0).level/pan` from them on every block (`syncPartAFromAtomics()`), so
  the `part1Level` / `part1Pan` bindings write those atomics, not the layer.
  Parts B-D store level/pan/active directly in the layer.
- `processBlock` clears the buffer (the engine is a generator), honors the
  engine `enabled` atomic (UI power button), forwards changed APVTS values into
  the engine's public atomics, applies host tempo sync, and feeds the engine in
  chunks no larger than the prepared block size so its render scratch never
  reallocates on the audio thread. MIDI events are re-timed per chunk.
- **Automation parameters** (23): Instrument selector, Master Volume, Part 1-4
  Level/Pan/Mute, Mod FX Depth/Rate, Reverb Mix, Delay Mix, Delay Time (ms),
  Delay Tempo Sync, EQ Low/Mid/High (dB). See `Source/QuadraParamSpecs.h`.
- **Tempo sync:** the engine has no BPM input (its delay is absolute
  milliseconds, 40-800). When `Delay Tempo Sync` is on and the host playhead
  provides a BPM, the plugin sets the delay to a quarter note
  (`60000 / BPM`, clamped to 40-800 ms).
- **DAW state:** `getStateInformation` flushes pending host parameter changes,
  mirrors any direct UI faceplate tweaks back into APVTS, and stores the
  engine's JSON state (`SoundFontProcessor::getState()` — all 4 parts, splits,
  pan, FX, loaded SF2/SFZ paths) plus the APVTS state in one XML blob;
  `setStateInformation` restores both without clobbering UI tweaks or
  plugin-only parameters (`delaySync`).

## Editor notes

- Hosts the real `SoundFontComponent` (chain slot 0). Its close button is a
  no-op inside a host; the DAW owns the window.
- **First-run onboarding (`QuadraOnboardingOverlay`):** 3-step setup wizard on
  first launch (and re-openable anytime via the footer **Setup** button):
  1. **Language:** live switcher across all 22 bundled Fanfare i18n catalogs.
  2. **Audio & MIDI:** embeds JUCE's live `AudioDeviceSelectorComponent` in
     Standalone (`Quadra.exe`) via `StandaloneAudioBridge`, or shows a clean
     host-managed notice inside a DAW (VST3/AU).
  3. **Free Sound Library:** lets you pick `soundLibraryRoot` and enqueue the
     two commercial-safe starter packs (Fanfare Core v1.0 ~922 MB and Fanfare
     Orchestra & Guitars v1.0 ~1.05 GB CC0) via the shared
     `SoundLibraryDownloadManager` (never downloaded twice if you also use
     Fanfare Live).
- **Guided walkthrough (`QuadraWalkthroughOverlay`):** 7-stop interactive
  spotlight tour (offered at the end of onboarding or anytime via the footer
  **Tour** button) that highlights the top instrument bar, steps through all
  five real boutique faceplates, and introduces the footer controls.
- Footer bar: Fanfare Live link (`https://openrig-host.github.io/fanfare/`),
  **Audio / MIDI** (Standalone), **Setup**, **Tour**, and the live 22-language
  switcher.
- Known polish item: the component has its own corner resizer (it was designed
  as a floating overlay); the editor is also resizable. Both work, but dragging
  the component's own corner can leave backdrop visible until the editor is
  resized.

## Build (Windows)

Prerequisites: JUCE 8.0.12 at `C:/JUCE`, Visual Studio 18 2026 (MSBuild
generator), git on PATH (FetchContent clones nam_core, shine, sfizz).

```bat
set CMAKE="C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"

%CMAKE% -S Y:\Antigravity\fanfare-instruments ^
        -B C:\temp\fanfare-instruments-build ^
        -G "Visual Studio 18 2026" ^
        -DJUCE_ROOT=C:/JUCE ^
        -DCMAKE_BUILD_TYPE=Release

%CMAKE% --build C:\temp\fanfare-instruments-build --config Release --parallel
```

Artifacts land in
`C:\temp\fanfare-instruments-build\FanfareQuadra_artefacts\Release\`:
`VST3\Quadra.vst3`, `Standalone\Quadra.exe`, plus the test
exes under `Quadra_render_test_artefacts\Release\` and
`Quadra_vst3_load_test_artefacts\Release\`.

macOS: same commands with `-DJUCE_ROOT=<path>`; the `AU` format is added
automatically on `APPLE`, and the sfizz Apple-Clang patches from the trunk root
CMakeLists are applied. SQLite comes from the system on macOS (`find_package
(SQLite3)`); Windows uses `winsqlite3` from the Windows SDK via the live
`LibraryDatabase.h`.

## Test

```bat
cd C:\temp\fanfare-instruments-build
ctest -C Release --output-on-failure
```

- `Quadra_render_test` — instantiates the processor, prepares at 48 kHz /
  256 samples, injects note on/off + sustain (CC64), verifies finite output
  (0 NaN/Inf), an oversized 16k block (chunking path), automation -> engine
  atomic binding, host tempo sync (120 BPM -> 500 ms delay), state round-trip,
  and editor instantiate/paint.
- `Quadra_vst3_load_test` — loads the built `Quadra.vst3` through
  JUCE's `VST3PluginFormat`, verifies the parameter bridge (22 params +
  Bypass + MIDI CC bridge), renders MIDI, opens/paints/closes the editor, and
  round-trips state.

No SoundFont is loaded by the tests, so silence is the expected render output;
the assertions are finiteness, sane range, and no crash. To hear audio, install
the Sound Library via the onboarding prompt or load your own .sf2/.sfz (drag and
drop onto the UI, or the library drawer).

Current status (Windows, Release): **both tests pass (2/2, 100%)**, and the
Standalone exe launches, shows its window, and shuts down cleanly.

## Build configuration notes

- `JUCE_STRICT_REFCOUNTEDPOINTER=1` and `DONT_SET_USING_JUCE_NAMESPACE=1` are
  required, matching the trunk root `CMakeLists.txt`. Without the former,
  `ReferenceCountedObjectPtr` keeps an implicit raw-pointer conversion and
  live headers (e.g. `SamplerProcessor.h`) fail with C2666 ambiguous
  `operator==` under MSVC.
- The FetchContent blocks (nam_core, shine, sfizz 1.2.3 with its Apple-Clang
  and MSVC-CRT patches) are reused verbatim from the trunk root
  `CMakeLists.txt` so the plugin builds the same engine stack as the app.

## Shared identity with Fanfare Live (deliberate)

The plugin reuses the trunk's path constants, so it shares with the app:
`%APPDATA%\Fanfare\` (settings, `ui_settings.json`, theme, i18n catalogs,
`sound_library` cache) and the downloader's `User-Agent: Fanfare/1.0`. This is
what makes the "never download the library twice" win work. If a separate
identity is ever wanted, it means overriding `FanfareConstants` paths — which
would mean editing the trunk, so it is out of scope for this project.
