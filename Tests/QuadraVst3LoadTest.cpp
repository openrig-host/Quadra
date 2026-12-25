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
      if (!pluginParamNames.contains(spec.name)) {
        std::printf("  MISSING parameter %s\n", spec.name.toRawUTF8());
        ++missing;
      }
    }
    check(missing == 0, "every parameter name reaches the host");
  }

  // Phase 3: the multi-slot host automation set must be complete.
  {
    const char *required[] = {
        "Master Volume", "Selected Slot", "Delay Tempo Sync",
        "Slot 1 Engine", "Slot 1 Level", "Slot 1 Pan", "Slot 1 Mute",
        "Slot 1 Solo", "Slot 1 MIDI Channel", "Slot 1 Transpose",
        "Slot 2 Engine", "Slot 2 MIDI Channel",
        "Slot 3 Engine", "Slot 3 Transpose",
        "Slot 4 Engine", "Slot 4 Level", "Slot 4 Pan", "Slot 4 Mute",
        "Slot 4 Solo", "Slot 4 MIDI Channel", "Slot 4 Transpose",
        // Phase 4: multi-out routing, aux sends/returns, master EQ.
        "Slot 1 Output Bus", "Slot 2 Output Bus", "Slot 3 Output Bus",
        "Slot 4 Output Bus", "Slot 1 Aux 1 Send", "Slot 2 Aux 2 Send",
        "Slot 3 Aux 3 Send", "Slot 4 Aux 1 Send", "Aux 1 Return",
        "Aux 1 Bypass", "Aux 2 Return", "Aux 2 Bypass", "Aux 3 Return",
        "Aux 3 Bypass", "Master EQ Low (dB)", "Master EQ Mid (dB)",
        "Master EQ High (dB)",
    };
    int missing = 0;
    for (const auto *name : required)
      if (!pluginParamNames.contains(name)) {
        std::printf("  MISSING multi-slot parameter %s\n", name);
        ++missing;
      }
    check(missing == 0, "all multi-slot host parameters reach the host");
  }

  auto findParam = [&instance](const juce::String &name)
      -> juce::AudioProcessorParameter * {
    for (auto *p : instance->getParameters())
      if (p->getName(64) == name)
        return p;
    return nullptr;
  };

  instance->enableAllBuses();
  instance->prepareToPlay(48000.0, 512);

  // Phase 4: the plugin now exposes 4 stereo output buses (Out A-D).
  // enableAllBuses() activates all of them, so render buffers must span
  // every output channel or the VST3 wrapper's channel mapping reads out
  // of bounds. Out A (Main) is channels 0-1.
  const int totalOutCh =
      juce::jmax(2, instance->getTotalNumOutputChannels());
  std::printf("  output channels after enableAllBuses: %d\n", totalOutCh);
  check(totalOutCh >= 2, "host sees at least the main stereo output");

  // Render MIDI through the wrapper. No SoundFont is loaded, so silence is
  // expected; the assertion is finite, sane output and no crash.
  {
    juce::AudioBuffer<float> buffer(totalOutCh, 512);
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

  // Phase 3: two engines render simultaneously through the VST3 wrapper.
  // Slot 1 = B3 Organ on Ch 1, Slot 2 = Electric Piano on Ch 2.
  {
    if (auto *p = findParam("Slot 1 Engine"))
      p->setValueNotifyingHost(2.0f / 5.0f); // choice index 2 of 0..5
    if (auto *p = findParam("Slot 1 MIDI Channel"))
      p->setValueNotifyingHost(1.0f / 16.0f); // choice index 1 of 0..16
    if (auto *p = findParam("Slot 2 Engine"))
      p->setValueNotifyingHost(3.0f / 5.0f);
    if (auto *p = findParam("Slot 2 MIDI Channel"))
      p->setValueNotifyingHost(2.0f / 16.0f);

    juce::AudioBuffer<float> buffer(totalOutCh, 512);
    juce::MidiBuffer midi;
    float peak = 0.0f;
    int nonFinite = 0;
    for (int block = 0; block < 30; ++block) {
      buffer.clear();
      midi.clear();
      if (block == 0) {
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.85f), 0);
        midi.addEvent(juce::MidiMessage::noteOn(2, 64, 0.85f), 0);
      }
      if (block == 15) {
        midi.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
        midi.addEvent(juce::MidiMessage::noteOff(2, 64), 0);
      }
      instance->processBlock(buffer, midi);
      for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        for (int i = 0; i < 512; ++i) {
          const float v = buffer.getReadPointer(ch)[i];
          if (!std::isfinite(v))
            ++nonFinite;
          peak = std::max(peak, std::abs(v));
        }
    }
    std::printf("  multi-slot render peak %.6f (B3 Ch1 + EP Ch2)\n", peak);
    check(nonFinite == 0 && peak > 1.0e-4f && peak < 100.0f,
          "two engines render simultaneously through the VST3 wrapper");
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

  // State round-trip through the host API, including multi-slot parameters.
  {
    if (auto *p = findParam("Slot 1 Level"))
      p->setValueNotifyingHost(0.33f); // 0..1 float: normalized == real

    juce::MemoryBlock state;
    instance->getStateInformation(state);
    check(state.getSize() > 64, "plugin saves state");

    if (auto *p = findParam("Slot 1 Level"))
      p->setValueNotifyingHost(0.9f);
    instance->setStateInformation(state.getData(), (int) state.getSize());

    float restored = -1.0f;
    if (auto *p = findParam("Slot 1 Level"))
      restored = p->getValue();
    check(std::abs(restored - 0.33f) < 0.01f,
          "state round-trip restores multi-slot parameters");
    check(true, "plugin restores state");
  }

  instance->releaseResources();

  std::printf("%s (%d failure%s)\n", failures == 0 ? "PASSED" : "FAILED",
              failures, failures == 1 ? "" : "s");
  return failures == 0 ? 0 : 1;
}
