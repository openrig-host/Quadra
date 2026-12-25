#pragma once

#include <JuceHeader.h>

class QuadraPluginProcessor;

// Quadra Multi presets (.quadra.json).
//
// A multi preset is a schema-v2 multi payload (the same JSON stored inside
// DAW state): 4 slot configs (engine, level, pan, mute, solo, MIDI channel,
// key range, transpose, sustain) plus optional per-slot engine state, the
// selected slot, master gain and the multi name.
//
// Eight factory multis are compiled in and always available; user presets
// live in <FanfareConstants::getAppDirectory()>/quadra_multis/ shared across
// VST3, AU and Standalone.
namespace quadra::preset {

struct MultiPresetInfo {
  juce::String name;
  bool isFactory = false;
  juce::File file; // empty for factory presets
};

class QuadraMultiPreset {
public:
  static constexpr const char *kFileExtension = "quadra.json";
  static constexpr int kNumFactoryPresets = 8;

  // Factory presets first (fixed order), then user presets (alphabetical).
  static juce::Array<MultiPresetInfo> listAllPresets();
  static juce::Array<MultiPresetInfo> listFactoryPresets();
  static juce::Array<MultiPresetInfo> listUserPresets();

  static juce::File getUserPresetDirectory();
  // Test hook: redirect the user preset directory (e.g. to a temp dir).
  static void setUserDirectoryOverride(const juce::File &dir);

  // Schema-v2 payload for a factory preset (index into listFactoryPresets).
  static juce::var getFactoryPresetState(int factoryIndex);

  // Applies a factory or user preset to the processor (message thread).
  static bool applyPreset(QuadraPluginProcessor &proc,
                          const MultiPresetInfo &info);

  // Saves the processor's current multi state as a user preset file.
  // Returns the written file (empty on failure).
  static juce::File saveCurrentAs(QuadraPluginProcessor &proc,
                                  const juce::String &name);

private:
  static juce::File &userDirectoryOverride();
};

} // namespace quadra::preset
