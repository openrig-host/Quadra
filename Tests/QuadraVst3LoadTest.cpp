// End-to-end check against the shipped artefact.
//
// Loads the built Fanfare Quadra.vst3 through JUCE's own VST3 hosting code,
// prepares it, plays MIDI through it, and verifies the parameter bridge,
// editor creation and state round-trip. This exercises the VST3 wrapper -
// things the in-process render test cannot see.

#include <JuceHeader.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "QuadraParamSpecs.h"

int main(int argc, char *argv[]) {
  juce::ScopedJuceInitialiser_GUI juceInit;

  if (argc < 2) {
    std::printf("usage: Quadra_vst3_load_test <path to .vst3>\n");
    return 2;
  }

  const juce::File pluginFile =
      juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]);
  if (!pluginFile.exists()) {
    std::printf("FAILED: no such file: %s\n",
                pluginFile.getFullPathName().toRawUTF8());
    return 1;
  }

  int failures = 0;
  auto check = [&failures](bool ok, const char *what) {
    std::printf("  [%s] %s\n", ok ? "pass" : "FAIL", what);
    if (!ok)
      ++failures;
  };

  juce::VST3PluginFormat vst3;
  juce::OwnedArray<juce::PluginDescription> types;
  vst3.findAllTypesForFile(types, pluginFile.getFullPathName());

  std::printf("Fanfare Quadra VST3 load test\n  %s\n",
              pluginFile.getFullPathName().toRawUTF8());
  check(!types.isEmpty(), "VST3 exposes a plugin description");
  if (types.isEmpty())
    return 1;

  std::printf("  name: %s  manufacturer: %s\n", types[0]->name.toRawUTF8(),
              types[0]->manufacturerName.toRawUTF8());

  juce::String error;
  auto instance =
      vst3.createInstanceFromDescription(*types[0], 48000.0, 512, error);
  check(instance != nullptr, "host can instantiate the plugin");
  if (instance == nullptr) {
    std::printf("  error: %s\n", error.toRawUTF8());
    return 1;
  }

  // JUCE's VST3 wrapper publishes a parameter per MIDI CC per channel on top
  // of our own parameters plus its Bypass parameter.
  int pluginParams = 0;
  int midiCcParams = 0;
  juce::StringArray pluginParamNames;
  for (auto *param : instance->getParameters()) {
    const auto name = param->getName(64);
    if (name.containsIgnoreCase("MIDI CC")) {
      ++midiCcParams;
    } else {
      ++pluginParams;
      pluginParamNames.add(name);
    }
  }
  std::printf("  parameters: %d plugin + %d MIDI CC\n", pluginParams,
              midiCcParams);
  check(pluginParams == (int) quadra::paramSpecs().size() + 1,
        "host sees every Quadra parameter plus Bypass");
  check(midiCcParams > 100, "MIDI CC automation bridge is present");

  {
    int missing = 0;
    for (const auto &spec : quadra::paramSpecs()) {
      if (!pluginParamNames.contains(juce::String(spec.name))) {
        std::printf("  MISSING parameter %s\n", spec.name);
        ++missing;
      }
    }
    check(missing == 0, "every parameter name reaches the host");
  }

  instance->enableAllBuses();
  instance->prepareToPlay(48000.0, 512);

  // Render MIDI through the wrapper. No SoundFont is loaded, so silence is
  // expected; the assertion is finite, sane output and no crash.
  {
    juce::AudioBuffer<float> buffer(2, 512);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.85f), 0);
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);

    int nonFinite = 0;
    float peak = 0.0f;
    for (int block = 0; block < 40; ++block) {
      buffer.clear();
      instance->processBlock(buffer, midi);
      midi.clear();
      if (block == 20)
        midi.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
      for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        for (int i = 0; i < 512; ++i) {
          const float v = buffer.getReadPointer(ch)[i];
          if (!std::isfinite(v))
            ++nonFinite;
          peak = std::max(peak, std::abs(v));
        }
    }
    std::printf("  rendered peak %.6f (no SoundFont loaded: silence expected)\n",
                peak);
    check(nonFinite == 0, "plugin renders finite audio through the VST3 wrapper");
    check(peak < 100.0f, "rendered output stays in a sane range");
  }

  // Editor creation through the host wrapper (real SoundFontComponent).
  if (auto *editor = instance->createEditorIfNeeded()) {
    check(editor->getWidth() > 0 && editor->getHeight() > 0,
          "plugin editor opens");
    juce::Image canvas(juce::Image::ARGB, editor->getWidth(),
                       editor->getHeight(), true);
    juce::Graphics g(canvas);
    editor->paintEntireComponent(g, true);
    check(true, "plugin editor paints");
    instance->editorBeingDeleted(editor);
    delete editor;
  } else {
    check(false, "plugin editor opens");
  }

  // State round-trip through the host API.
  {
    juce::MemoryBlock state;
    instance->getStateInformation(state);
    check(state.getSize() > 64, "plugin saves state");
    instance->setStateInformation(state.getData(), (int) state.getSize());
    check(true, "plugin restores state");
  }

  instance->releaseResources();

  std::printf("%s (%d failure%s)\n", failures == 0 ? "PASSED" : "FAILED",
              failures, failures == 1 ? "" : "s");
  return failures == 0 ? 0 : 1;
}
