#pragma once

#include <JuceHeader.h>

#include <array>
#include <vector>

// Host-automation parameter table and instrument registry for Fanfare Quadra.
//
// SoundFont parameters map onto the live SoundFontProcessor's public
// std::atomic members (see Source/Synth/SoundFont/SoundFontProcessor.h in the
// Fanfare trunk). Ranges mirror the engine's own clamping:
//   gain / layer level / mixes .. 0..1 (normalized)
//   layer pan .................. -1..+1
//   modFxRate/modFxDepth ....... 0..1 normalized (rate maps to 0.8..10 Hz)
//   delayTimeMs ................ 40..800 ms absolute
//   EQ gains ................... -12..+12 dB
namespace quadra {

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
    {Instrument::SoundFont, "Quadra SF2", "Quadra SF2/SFZ"},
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
  const char *id;
  const char *name;
  Kind kind;
  float min;
  float max;
  float def;
};

inline const std::vector<ParamSpec> &paramSpecs() {
  static const std::vector<ParamSpec> specs = {
      {"instrument", "Instrument", Kind::Choice, 0.0f,
       static_cast<float>(kNumInstruments - 1), 0.0f},

      {"masterGain", "Master Volume", Kind::Float, 0.0f, 1.0f, 0.5f},

      {"part1Level", "Part 1 Level", Kind::Float, 0.0f, 1.0f, 0.5f},
      {"part1Pan", "Part 1 Pan", Kind::Float, -1.0f, 1.0f, 0.0f},
      {"part1Mute", "Part 1 Mute", Kind::Bool, 0.0f, 1.0f, 0.0f},
      {"part2Level", "Part 2 Level", Kind::Float, 0.0f, 1.0f, 0.5f},
      {"part2Pan", "Part 2 Pan", Kind::Float, -1.0f, 1.0f, 0.0f},
      {"part2Mute", "Part 2 Mute", Kind::Bool, 0.0f, 1.0f, 0.0f},
      {"part3Level", "Part 3 Level", Kind::Float, 0.0f, 1.0f, 0.5f},
      {"part3Pan", "Part 3 Pan", Kind::Float, -1.0f, 1.0f, 0.0f},
      {"part3Mute", "Part 3 Mute", Kind::Bool, 0.0f, 1.0f, 0.0f},
      {"part4Level", "Part 4 Level", Kind::Float, 0.0f, 1.0f, 0.5f},
      {"part4Pan", "Part 4 Pan", Kind::Float, -1.0f, 1.0f, 0.0f},
      {"part4Mute", "Part 4 Mute", Kind::Bool, 0.0f, 1.0f, 0.0f},

      {"modFxDepth", "Mod FX Depth", Kind::Float, 0.0f, 1.0f, 0.65f},
      {"modFxRate", "Mod FX Rate", Kind::Float, 0.0f, 1.0f, 0.45f},
      {"reverbMix", "Reverb Mix", Kind::Float, 0.0f, 1.0f, 0.0f},
      {"delayMix", "Delay Mix", Kind::Float, 0.0f, 1.0f, 0.0f},
      {"delayTimeMs", "Delay Time (ms)", Kind::Float, 40.0f, 800.0f, 320.0f},
      {"delaySync", "Delay Tempo Sync", Kind::Bool, 0.0f, 1.0f, 0.0f},

      {"eqLow", "EQ Low (dB)", Kind::Float, -12.0f, 12.0f, 0.0f},
      {"eqMid", "EQ Mid (dB)", Kind::Float, -12.0f, 12.0f, 0.0f},
      {"eqHigh", "EQ High (dB)", Kind::Float, -12.0f, 12.0f, 0.0f},
  };
  return specs;
}

} // namespace quadra
