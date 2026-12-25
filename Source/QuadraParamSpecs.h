#pragma once

#include <JuceHeader.h>

#include <array>
#include <vector>

// Host-automation parameter table and instrument registry for Fanfare Quadra.
//
// The multi-workstation parameter set (schema v2) exposes stable, English,
// never-localized parameter IDs so DAW automation lanes never break on a
// language switch:
//   Global ....... masterGain, selectedSlot
//   Per slot ..... slot{s}_engine / _level / _pan / _mute / _solo / _midiCh
//                  / _transpose          (s = 1..4)
//   Tempo sync ... delaySync (host BPM drives any active Sampler slot's delay)
//
// Per-slot key range (keyLow/keyHigh) and sustain enable are edited through
// the slot routing popover and persisted in the v2 state JSON; they are
// deliberately not host automatable.
namespace quadra {

// Legacy single-instrument vocabulary, still used by the original tab-bar
// editor, the guided walkthrough and the brand mark. Maps 1:1 onto
// EngineType (see QuadraSlotConfig.h) minus the Empty state.
enum class Instrument : int {
  SoundFont = 0,
  B3Organ = 1,
  EpPiano = 2,
  FmSynth = 3,
  VaSynth = 4,
  Count = 5
};

inline constexpr int kNumInstruments = static_cast<int>(Instrument::Count);

struct InstrumentInfo {
  Instrument id;
  const char *shortName;
  const char *displayName;
};

inline constexpr std::array<InstrumentInfo, kNumInstruments> kInstruments = {{
    {Instrument::SoundFont, "Tapedeck", "Tapedeck SF2/SFZ"},
    {Instrument::B3Organ, "B3 Organ", "B3 Tonewheel Organ"},
    {Instrument::EpPiano, "Electric Piano", "Electric Piano"},
    {Instrument::FmSynth, "Poloshirt FM", "Poloshirt 6-Op FM"},
    {Instrument::VaSynth, "Hairspray VA", "Hairspray Virtual Analog"},
}};

inline Instrument clampInstrument(int index) noexcept {
  return static_cast<Instrument>(
      juce::jlimit(0, kNumInstruments - 1, index));
}

inline juce::StringArray instrumentChoiceNames() {
  juce::StringArray names;
  for (const auto &info : kInstruments)
    names.add(info.shortName);
  return names;
}

enum class Kind { Float, Bool, Choice };

struct ParamSpec {
  juce::String id;
  juce::String name;
  Kind kind;
  float min = 0.0f;
  float max = 1.0f;
  float def = 0.0f;
  float interval = 0.0f; // > 0 snaps float params (e.g. transpose semitones)
  juce::StringArray choices; // only used by Kind::Choice
};

namespace detail {

inline juce::StringArray slotEngineChoices() {
  return {"Empty", "Tapedeck", "B3 Organ", "Electric Piano", "Poloshirt FM",
          "Hairspray VA"};
}

inline juce::StringArray midiChannelChoices() {
  juce::StringArray names;
  names.add("Omni");
  for (int ch = 1; ch <= 16; ++ch)
    names.add("Ch " + juce::String(ch));
  return names;
}

inline juce::StringArray selectedSlotChoices() {
  juce::StringArray names;
  for (int s = 1; s <= 4; ++s)
    names.add("Slot " + juce::String(s));
  return names;
}

inline juce::StringArray outputBusChoices() {
  return {"Out A", "Out B", "Out C", "Out D"};
}

inline std::vector<ParamSpec> buildParamSpecs() {
  std::vector<ParamSpec> specs;

  specs.push_back({"masterGain", "Master Volume", Kind::Float, 0.0f, 1.0f,
                   0.80f, 0.0f, {}});
  specs.push_back({"selectedSlot", "Selected Slot", Kind::Choice, 0.0f, 3.0f,
                   0.0f, 0.0f, selectedSlotChoices()});

  for (int s = 1; s <= 4; ++s) {
    const juce::String n = juce::String(s);
    const juce::String prefix = "slot" + n + "_";
    const juce::String label = "Slot " + n + " ";

    // Init Multi: Slot 1 starts on the Sampler, Slots 2-4 start Empty.
    const float engineDefault = (s == 1) ? 1.0f : 0.0f;
    specs.push_back({prefix + "engine", label + "Engine", Kind::Choice, 0.0f,
                     5.0f, engineDefault, 0.0f, slotEngineChoices()});
    specs.push_back(
        {prefix + "level", label + "Level", Kind::Float, 0.0f, 1.0f, 0.80f});
    specs.push_back(
        {prefix + "pan", label + "Pan", Kind::Float, -1.0f, 1.0f, 0.0f});
    specs.push_back(
        {prefix + "mute", label + "Mute", Kind::Bool, 0.0f, 1.0f, 0.0f});
    specs.push_back(
        {prefix + "solo", label + "Solo", Kind::Bool, 0.0f, 1.0f, 0.0f});
    specs.push_back({prefix + "midiCh", label + "MIDI Channel", Kind::Choice,
                     0.0f, 16.0f, 0.0f, 0.0f, midiChannelChoices()});
    specs.push_back({prefix + "transpose", label + "Transpose", Kind::Float,
                     -24.0f, 24.0f, 0.0f, 1.0f, {}});
    // Phase 4: multi-out routing + aux sends.
    specs.push_back({prefix + "outBus", label + "Output Bus", Kind::Choice,
                     0.0f, 3.0f, 0.0f, 0.0f, outputBusChoices()});
    for (int a = 1; a <= 3; ++a) {
      specs.push_back({prefix + "aux" + juce::String(a),
                       label + "Aux " + juce::String(a) + " Send", Kind::Float,
                       0.0f, 1.0f, 0.0f});
    }
  }

  // Phase 4: aux rack returns.
  for (int a = 1; a <= 3; ++a) {
    const juce::String n = juce::String(a);
    specs.push_back({"aux" + n + "_return", "Aux " + n + " Return",
                     Kind::Float, 0.0f, 1.0f, 0.85f});
    specs.push_back(
        {"aux" + n + "_bypass", "Aux " + n + " Bypass", Kind::Bool, 0.0f, 1.0f, 0.0f});
  }

  // Phase 4: master bus 3-band EQ.
  specs.push_back(
      {"masterEqLow", "Master EQ Low (dB)", Kind::Float, -12.0f, 12.0f, 0.0f});
  specs.push_back(
      {"masterEqMid", "Master EQ Mid (dB)", Kind::Float, -12.0f, 12.0f, 0.0f});
  specs.push_back(
      {"masterEqHigh", "Master EQ High (dB)", Kind::Float, -12.0f, 12.0f, 0.0f});

  specs.push_back(
      {"delaySync", "Delay Tempo Sync", Kind::Bool, 0.0f, 1.0f, 0.0f});

  return specs;
}

} // namespace detail

inline const std::vector<ParamSpec> &paramSpecs() {
  static const std::vector<ParamSpec> specs = detail::buildParamSpecs();
  return specs;
}

} // namespace quadra
