#pragma once

#include <JuceHeader.h>

namespace quadra {

class QuadraFxRack;

// Quadra FX chain presets (.quadra-fx.json).
//
// An FX chain preset captures one Aux rack's 4 serial module slots
// (type, bypass, p0..p3) plus the chain name:
//   { "schemaVersion": 1, "name": "...",
//     "modules": [ { "type": "...", "bypass": false,
//                    "p0": ..., "p1": ..., "p2": ..., "p3": ... }, x4 ] }
//
// Six factory chains are compiled in and always available; user chains live
// in <FanfareConstants::getAppDirectory()>/quadra_fx_chains/ shared across
// VST3, AU and Standalone.
namespace preset {

struct FxChainPresetInfo {
  juce::String name;
  bool isFactory = false;
  juce::File file; // empty for factory presets
};

class QuadraFxChainPreset {
public:
  static constexpr const char *kFileExtension = "quadra-fx.json";
  static constexpr int kNumFactoryPresets = 6;

  // Factory presets first (fixed order), then user presets (alphabetical).
  static juce::Array<FxChainPresetInfo> listAllPresets();
  static juce::Array<FxChainPresetInfo> listFactoryPresets();
  static juce::Array<FxChainPresetInfo> listUserPresets();

  static juce::File getUserPresetDirectory();
  // Test hook: redirect the user preset directory (e.g. to a temp dir).
  static void setUserDirectoryOverride(const juce::File &dir);

  // Factory chain index applied to each aux rack on a fresh init
  // (Aux 1 = 80s Juno Chorus, Aux 2 = Tempo Ping-Pong Echo,
  //  Aux 3 = Studio Hall Reverb).
  static int getDefaultFactoryIndexForRack(int rackIndex);

  // Rack <-> JSON capture/apply (message thread only).
  static juce::var captureRackState(const QuadraFxRack &rack,
                                    const juce::String &name);
  static bool applyRackState(QuadraFxRack &rack, const juce::var &state,
                             juce::String *outName = nullptr);

  // Applies a factory or user preset to the rack (message thread).
  static bool applyPreset(QuadraFxRack &rack, const FxChainPresetInfo &info);

  // Saves the rack's current chain as a user preset file.
  // Returns the written file (empty on failure).
  static juce::File saveCurrentAs(QuadraFxRack &rack, const juce::String &name);

private:
  static juce::File &userDirectoryOverride();
};

} // namespace preset
} // namespace quadra
