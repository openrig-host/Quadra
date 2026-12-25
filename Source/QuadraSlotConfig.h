#pragma once

#include <JuceHeader.h>

#include <atomic>

#include "QuadraParamSpecs.h"

// Quadra multi-workstation slot model.
//
// Quadra owns kNumSlots universal instrument slots. Each slot independently
// hosts one live Fanfare engine (or stays Empty) and carries its own lock-free
// routing state (mute/solo/level/pan/MIDI channel/key split/transpose/sustain).
// All routing fields are std::atomic so the message thread (UI, host
// automation) can retune a slot while the audio thread renders it.
namespace quadra {

inline constexpr int kNumSlots = 4;

enum class EngineType : int {
  Empty = 0,
  SoundFont = 1, // Live SoundFontProcessor (SF2/SFZ)
  B3Organ = 2,   // Live B3OrganProcessor
  EpPiano = 3,   // Live EpPianoProcessor (Rhodes / Wurlitzer)
  FmSynth = 4,   // Live FmSynthProcessor (Poloshirt FM)
  VaSynth = 5,   // Live FanfareSynthProcessor (Hairspray VA)
  Count = 6
};

inline constexpr int kNumEngineTypes = static_cast<int>(EngineType::Count);

struct SlotRouting {
  std::atomic<int> engine{static_cast<int>(EngineType::Empty)};
  std::atomic<bool> mute{false};
  std::atomic<bool> solo{false};
  std::atomic<float> level{0.80f}; // 0.0 .. 1.0
  std::atomic<float> pan{0.0f};    // -1.0 .. +1.0 (constant-power)
  std::atomic<int> midiChannel{0}; // 0 = Omni, 1..16 = channel filter
  std::atomic<int> keyLow{0};      // 0..127 MIDI note
  std::atomic<int> keyHigh{127};   // 0..127 MIDI note
  std::atomic<int> transpose{0};   // -24..+24 semitones
  std::atomic<bool> sustainEnabled{true};
  std::atomic<bool> modWheelEnabled{true};
  std::atomic<bool> ccEnabled{true};
  std::atomic<int> outputBus{0};   // 0..3 = Out A..Out D (falls back to Out A)
  std::atomic<float> auxSend[3]{0.0f, 0.0f, 0.0f}; // post-fader aux sends 0..1
};

// --- Modular Aux FX module types (Phase 4) ----------------------------------
// DSP implementations live in QuadraFxRack.h; Eq3Band / JunoChorus /
// PingPongDelay / LushReverb reuse the live Fanfare DSP headers read-only.
enum class FxModuleType : int {
  Empty = 0,
  Eq3Band = 1,
  JunoChorus = 2,
  PingPongDelay = 3,
  LushReverb = 4,
  BusComp = 5,
  TubeDrive = 6,
  Count = 7
};

inline constexpr int kNumFxModuleTypes = static_cast<int>(FxModuleType::Count);
inline constexpr int kNumAuxRacks = 3;
inline constexpr int kFxModulesPerRack = 4;

inline FxModuleType clampFxModuleType(int index) noexcept {
  return static_cast<FxModuleType>(
      juce::jlimit(0, kNumFxModuleTypes - 1, index));
}

inline const char *fxModuleTypeToString(FxModuleType type) noexcept {
  switch (type) {
  case FxModuleType::Empty: return "Empty";
  case FxModuleType::Eq3Band: return "Eq3Band";
  case FxModuleType::JunoChorus: return "JunoChorus";
  case FxModuleType::PingPongDelay: return "PingPongDelay";
  case FxModuleType::LushReverb: return "LushReverb";
  case FxModuleType::BusComp: return "BusComp";
  case FxModuleType::TubeDrive: return "TubeDrive";
  case FxModuleType::Count: break;
  }
  return "Empty";
}

inline FxModuleType fxModuleTypeFromString(const juce::String &name) noexcept {
  for (int i = 0; i < kNumFxModuleTypes; ++i) {
    const auto type = static_cast<FxModuleType>(i);
    if (name == fxModuleTypeToString(type))
      return type;
  }
  return FxModuleType::Empty;
}

inline const char *fxModuleTypeDisplayName(FxModuleType type) noexcept {
  switch (type) {
  case FxModuleType::Empty: return "Empty";
  case FxModuleType::Eq3Band: return "3-Band EQ";
  case FxModuleType::JunoChorus: return "Juno Chorus";
  case FxModuleType::PingPongDelay: return "Ping-Pong Delay";
  case FxModuleType::LushReverb: return "Lush Reverb";
  case FxModuleType::BusComp: return "Bus Comp";
  case FxModuleType::TubeDrive: return "Tube Drive";
  case FxModuleType::Count: break;
  }
  return "Empty";
}

inline EngineType clampEngineType(int index) noexcept {
  return static_cast<EngineType>(juce::jlimit(0, kNumEngineTypes - 1, index));
}

// --- Legacy single-instrument <-> slot engine mapping -----------------------
// The original Quadra UI (tab bar, walkthrough, brand mark) speaks in
// quadra::Instrument; the multi workstation speaks in EngineType. These
// helpers keep the two vocabularies in sync while the UI migrates.
inline EngineType instrumentToEngineType(Instrument instrument) noexcept {
  switch (instrument) {
  case Instrument::SoundFont:
    return EngineType::SoundFont;
  case Instrument::B3Organ:
    return EngineType::B3Organ;
  case Instrument::EpPiano:
    return EngineType::EpPiano;
  case Instrument::FmSynth:
    return EngineType::FmSynth;
  case Instrument::VaSynth:
    return EngineType::VaSynth;
  case Instrument::Count:
    break;
  }
  return EngineType::Empty;
}

inline Instrument engineTypeToInstrument(EngineType engine) noexcept {
  switch (engine) {
  case EngineType::SoundFont:
    return Instrument::SoundFont;
  case EngineType::B3Organ:
    return Instrument::B3Organ;
  case EngineType::EpPiano:
    return Instrument::EpPiano;
  case EngineType::FmSynth:
    return Instrument::FmSynth;
  case EngineType::VaSynth:
    return Instrument::VaSynth;
  case EngineType::Empty:
  case EngineType::Count:
    break;
  }
  // Empty slots have no Instrument equivalent; legacy callers fall back to
  // the Sampler faceplate.
  return Instrument::SoundFont;
}

// Stable, English, non-localized engine keys for state JSON and host
// automation choice lists. Never translate these: DAW projects and
// automation lanes depend on them.
inline const char *engineTypeToString(EngineType engine) noexcept {
  switch (engine) {
  case EngineType::Empty:
    return "Empty";
  case EngineType::SoundFont:
    return "SoundFont";
  case EngineType::B3Organ:
    return "B3Organ";
  case EngineType::EpPiano:
    return "EpPiano";
  case EngineType::FmSynth:
    return "FmSynth";
  case EngineType::VaSynth:
    return "VaSynth";
  case EngineType::Count:
    break;
  }
  return "Empty";
}

inline EngineType engineTypeFromString(const juce::String &name) noexcept {
  for (int i = 0; i < kNumEngineTypes; ++i) {
    const auto engine = static_cast<EngineType>(i);
    if (name == engineTypeToString(engine))
      return engine;
  }
  return EngineType::Empty;
}

// Human-readable engine names for UI combo boxes (translated at the call
// site via TR_ID where required).
inline const char *engineTypeDisplayName(EngineType engine) noexcept {
  switch (engine) {
  case EngineType::Empty:
    return "Empty";
  case EngineType::SoundFont:
    return "Tapedeck";
  case EngineType::B3Organ:
    return "B3 Organ";
  case EngineType::EpPiano:
    return "Electric Piano";
  case EngineType::FmSynth:
    return "Poloshirt FM";
  case EngineType::VaSynth:
    return "Hairspray VA";
  case EngineType::Count:
    break;
  }
  return "Empty";
}

} // namespace quadra
