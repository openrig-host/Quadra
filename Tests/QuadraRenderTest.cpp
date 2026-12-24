// Headless smoke test for Fanfare Quadra.
//
// Drives the real AudioProcessor offline with MIDI (note on/off + sustain)
// and asserts that output stays finite, that host automation reaches the
// live engine atomics, that host tempo sync drives the delay, and that DAW
// state round-trips through getStateInformation/setStateInformation.
//
// No SoundFont is loaded by this test, so silence is the expected output;
// the assertion is "no NaN/Inf and no crash", which is the class of breakage
// a UI-only check would miss. Run it after touching the live Fanfare headers.

#include <JuceHeader.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

#include "I18n.h"
#include "InstrumentI18n.h"
#include "QuadraParamSpecs.h"
#include "QuadraPluginEditor.h"
#include "QuadraPluginProcessor.h"

namespace {

class FakePlayHead : public juce::AudioPlayHead {
public:
  explicit FakePlayHead(double bpmIn) : bpm(bpmIn) {}

  juce::Optional<juce::AudioPlayHead::PositionInfo> getPosition() const override {
    juce::AudioPlayHead::PositionInfo info;
    info.setBpm(juce::makeOptional(bpm));
    return juce::makeOptional(info);
  }

private:
  double bpm;
};

void setParam(QuadraPluginProcessor &proc, const char *id, float realValue) {
  if (auto *p = proc.getApvts().getParameter(id)) {
    const auto range = p->getNormalisableRange();
    p->setValueNotifyingHost(
        range.convertTo0to1(juce::jlimit(range.start, range.end, realValue)));
  }
}

} // namespace

int main() {
  juce::ScopedJuceInitialiser_GUI juceInit;

  int failures = 0;
  auto check = [&failures](bool ok, const char *what) {
    std::printf("  [%s] %s\n", ok ? "pass" : "FAIL", what);
    if (!ok)
      ++failures;
  };

  constexpr double sampleRate = 48000.0;
  constexpr int blockSize = 256;

  const auto t0 = juce::Time::getMillisecondCounter();
  check(sizeof(QuadraPluginProcessor) < 4096,
        "processor footprint stays small (RackSlot heap-allocated internally)");
  auto proc = std::make_unique<QuadraPluginProcessor>();
  std::printf("processor (live RackSlot) constructed in %lld ms\n",
              static_cast<long long>(juce::Time::getMillisecondCounter() - t0));

  proc->setRateAndBufferSizeDetails(sampleRate, blockSize);
  proc->prepareToPlay(sampleRate, blockSize);

  std::printf("Fanfare Quadra render test @ %.0f Hz / %d samples\n", sampleRate,
              blockSize);

  // --- MIDI render: note on + sustain, then note off + sustain release ---
  {
    juce::AudioBuffer<float> buffer(2, blockSize);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.85f), 0);
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);

    int nonFinite = 0;
    float peak = 0.0f;
    for (int block = 0; block < 60; ++block) {
      buffer.clear();
      proc->processBlock(buffer, midi);
      midi.clear();
      if (block == 30) {
        midi.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 0);
      }
      for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        for (int i = 0; i < blockSize; ++i) {
          const float v = buffer.getReadPointer(ch)[i];
          if (!std::isfinite(v))
            ++nonFinite;
          peak = std::max(peak, std::abs(v));
        }
    }
    std::printf("  rendered peak %.6f (no SoundFont loaded: silence expected)\n",
                peak);
    check(nonFinite == 0, "output finite (0 NaN/Inf) with note + sustain");
    check(peak < 100.0f, "output stays in a sane range");
  }

  // --- Oversized block must not reallocate or crash (chunking path) ---
  {
    juce::AudioBuffer<float> big(2, 16384);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 64, 0.8f), 100);
    int nonFinite = 0;
    for (int block = 0; block < 4; ++block) {
      big.clear();
      proc->processBlock(big, midi);
      midi.clear();
      for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < 16384; ++i)
          if (!std::isfinite(big.getReadPointer(ch)[i]))
            ++nonFinite;
    }
    check(nonFinite == 0, "16k-sample block renders finite (chunked path)");
  }

  // --- Host automation reaches the live engine atomics ---
  {
    setParam(*proc, "part1Level", 0.33f);
    setParam(*proc, "part2Mute", 1.0f);
    setParam(*proc, "reverbMix", 0.25f);

    juce::AudioBuffer<float> buffer(2, blockSize);
    juce::MidiBuffer midi;
    proc->processBlock(buffer, midi);

    const float lvl = proc->getEngine().layer(0).level.load();
    const bool active2 = proc->getEngine().layer(1).active.load();
    const float rev = proc->getEngine().reverbMix.load();
    std::printf("  part1 level %.3f, part2 active %d, reverbMix %.3f\n", lvl,
                (int) active2, rev);
    check(std::abs(lvl - 0.33f) < 0.01f,
          "part1Level automation reaches engine layer A");
    check(!active2, "part2Mute automation mutes engine layer B");
    check(std::abs(rev - 0.25f) < 0.01f,
          "reverbMix automation reaches the engine FX chain");
  }

  // --- Host tempo sync drives the delay time ---
  {
    FakePlayHead playHead(120.0);
    proc->setPlayHead(&playHead);
    setParam(*proc, "delaySync", 1.0f);

    juce::AudioBuffer<float> buffer(2, blockSize);
    juce::MidiBuffer midi;
    proc->processBlock(buffer, midi);

    const float ms = proc->getEngine().delayTimeMs.load();
    std::printf("  tempo sync @ 120 BPM -> delay %.1f ms\n", ms);
    check(std::abs(ms - 500.0f) < 1.0f,
          "host BPM drives delay (quarter note @ 120 BPM = 500 ms)");

    proc->setPlayHead(nullptr);
    setParam(*proc, "delaySync", 0.0f);
  }

  // --- DAW state round-trip (host automation + direct UI faceplate tweaks) ---
  {
    setParam(*proc, "masterGain", 0.123f);
    setParam(*proc, "delaySync", 1.0f);
    juce::AudioBuffer<float> buffer(2, blockSize);
    juce::MidiBuffer midi;
    proc->processBlock(buffer, midi); // push host params into the engine

    // Simulate a user dragging Reverb Mix directly on the boutique faceplate
    // (writes to the engine atomic without going through APVTS).
    proc->getEngine().reverbMix.store(0.77f, std::memory_order_relaxed);

    juce::MemoryBlock state;
    proc->getStateInformation(state);
    check(state.getSize() > 64, "state block is non-trivial");

    setParam(*proc, "masterGain", 0.9f);
    setParam(*proc, "delaySync", 0.0f);
    proc->getEngine().reverbMix.store(0.1f, std::memory_order_relaxed);
    proc->processBlock(buffer, midi);

    proc->setStateInformation(state.getData(), (int) state.getSize());
    proc->processBlock(buffer, midi); // must not clobber restored engine values

    const float restored =
        proc->getApvts().getRawParameterValue("masterGain")->load();
    const float engineGain = proc->getEngine().gain.load();
    const float restoredRevParam =
        proc->getApvts().getRawParameterValue("reverbMix")->load();
    const float restoredRevEngine = proc->getEngine().reverbMix.load();
    const float restoredDelaySync =
        proc->getApvts().getRawParameterValue("delaySync")->load();
    std::printf("  round-trip masterGain param %.4f engine %.4f, ui reverbMix "
                "param %.4f engine %.4f, delaySync %.1f\n",
                restored, engineGain, restoredRevParam, restoredRevEngine,
                restoredDelaySync);
    check(std::abs(restored - 0.123f) < 0.002f,
          "state round-trip restores the host parameter");
    check(std::abs(engineGain - 0.123f) < 0.01f,
          "state round-trip restores the engine gain");
    check(std::abs(restoredRevEngine - 0.77f) < 0.01f &&
              std::abs(restoredRevParam - 0.77f) < 0.01f,
          "state round-trip preserves UI faceplate tweaks without clobbering");
    check(restoredDelaySync > 0.5f,
          "state round-trip preserves plugin-only delaySync parameter");

    setParam(*proc, "delaySync", 0.0f);
  }

  // --- All four synthesis engines render finite, audible audio ---
  {
    const std::array<quadra::Instrument, 4> synths = {
        quadra::Instrument::B3Organ,
        quadra::Instrument::EpPiano,
        quadra::Instrument::FmSynth,
        quadra::Instrument::VaSynth,
    };

    for (const auto inst : synths) {
      proc->setActiveInstrument(inst);
      juce::AudioBuffer<float> buffer(2, blockSize);
      juce::MidiBuffer midi;
      midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.85f), 0);

      int nonFinite = 0;
      float peak = 0.0f;
      for (int block = 0; block < 20; ++block) {
        buffer.clear();
        proc->processBlock(buffer, midi);
        midi.clear();
        if (block == 10)
          midi.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
        for (int ch = 0; ch < 2; ++ch)
          for (int i = 0; i < blockSize; ++i) {
            const float v = buffer.getReadPointer(ch)[i];
            if (!std::isfinite(v))
              ++nonFinite;
            peak = std::max(peak, std::abs(v));
          }
      }
      const auto *name =
          quadra::kInstruments[static_cast<size_t>(inst)].shortName;
      std::printf("  %s rendered peak %.6f\n", name, peak);
      check(nonFinite == 0 && peak > 1.0e-4f && peak < 100.0f,
            (juce::String(name) + " renders finite, audible audio").toRawUTF8());
    }

    // Verify activeInstrument round-trips through DAW state.
    proc->setActiveInstrument(quadra::Instrument::B3Organ);
    juce::MemoryBlock instState;
    proc->getStateInformation(instState);
    proc->setActiveInstrument(quadra::Instrument::SoundFont);
    proc->setStateInformation(instState.getData(), (int) instState.getSize());
    check(proc->getActiveInstrument() == quadra::Instrument::B3Organ,
          "state round-trip restores active instrument selection");

    proc->setActiveInstrument(quadra::Instrument::SoundFont);
  }

  // --- Editor instantiates, paints all 5 instruments, and switches i18n live ---
  {
    const auto savedLang = Fanfare::I18n::getInstance().getLanguage();
    quadra::i18n::ensureInitialised();

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc->createEditorIfNeeded());
    check(editor != nullptr, "editor instantiates (multi-instrument host)");
    if (editor != nullptr) {
      editor->setSize(1280, 860);
      juce::Image canvas(juce::Image::ARGB, editor->getWidth(),
                         editor->getHeight(), true);
      juce::Graphics g(canvas);
      editor->paintEntireComponent(g, true);
      check(editor->getWidth() == 1280 && editor->getHeight() == 860,
            "editor lays out at its design size");

      // Switch through all 4 additional boutique instrument UIs and paint each.
      auto *quadraEditor = dynamic_cast<QuadraPluginEditor *>(editor.get());
      bool allMounted = (quadraEditor != nullptr);
      for (int i = 1; i < quadra::kNumInstruments; ++i) {
        const auto inst = static_cast<quadra::Instrument>(i);
        proc->setActiveInstrument(inst);
        if (quadraEditor != nullptr) {
          quadraEditor->syncActiveInstrument();
          allMounted =
              allMounted && (quadraEditor->getMountedInstrument() == inst);
        }
        juce::Image instCanvas(juce::Image::ARGB, editor->getWidth(),
                               editor->getHeight(), true);
        juce::Graphics gInst(instCanvas);
        editor->paintEntireComponent(gInst, true);
      }
      check(allMounted,
            "editor switches and paints all 5 boutique instrument UIs");
      proc->setActiveInstrument(quadra::Instrument::SoundFont);
      if (quadraEditor != nullptr)
        quadraEditor->syncActiveInstrument();

      // Verify 3-step onboarding overlay (Language -> Audio/MIDI -> Sounds).
      if (quadraEditor != nullptr) {
        quadraEditor->showOnboarding();
        auto *ob = quadraEditor->getOnboardingOverlay();
        bool obOk = (ob != nullptr);
        if (ob != nullptr) {
          for (int s = 0; s < 3; ++s) {
            ob->setStep(static_cast<QuadraOnboardingOverlay::Step>(s));
            juce::Image obCanvas(juce::Image::ARGB, editor->getWidth(),
                                 editor->getHeight(), true);
            juce::Graphics gOb(obCanvas);
            editor->paintEntireComponent(gOb, true);
          }
        }
        quadraEditor->dismissOnboarding();
        check(obOk && quadraEditor->getOnboardingOverlay() == nullptr,
              "3-step onboarding overlay paints cleanly and dismisses");

        // Verify 7-stop guided walkthrough overlay switches instruments & paints.
        quadraEditor->showWalkthrough();
        auto *wt = quadraEditor->getWalkthroughOverlay();
        bool wtOk = (wt != nullptr && wt->getStopCount() == 7);
        if (wt != nullptr) {
          for (int s = 0; s < wt->getStopCount(); ++s) {
            wt->goToStop(s);
            juce::Image wtCanvas(juce::Image::ARGB, editor->getWidth(),
                                 editor->getHeight(), true);
            juce::Graphics gWt(wtCanvas);
            editor->paintEntireComponent(gWt, true);
          }
        }
        quadraEditor->dismissWalkthrough();
        check(wtOk && quadraEditor->getWalkthroughOverlay() == nullptr,
              "7-stop guided walkthrough paints all stops and dismisses");
      }

      // Verify bundled i18n catalog seeding, translation lookup, CJK mode,
      // and live editor rebuild without mutating persisted user settings.
      const bool esOk = Fanfare::I18n::getInstance().setLanguage("es", false);
      check(esOk && Fanfare::I18n::getInstance().getLoadedIdCount() > 100,
            "bundled Spanish i18n catalog loads");
      const auto esLoadBtn = TR_ID("button:18f7daa3", "Load .SF2 / .SFZ...");
      check(esLoadBtn.isNotEmpty() && esLoadBtn != "Load .SF2 / .SFZ...",
            "Quadra UI string translates in Spanish");

      const bool jaOk = Fanfare::I18n::getInstance().setLanguage("ja", false);
      check(jaOk && Fanfare::I18n::getInstance().isCjkActive(),
            "bundled Japanese i18n catalog loads with CJK mode active");

      juce::Image jaCanvas(juce::Image::ARGB, editor->getWidth(),
                           editor->getHeight(), true);
      juce::Graphics gJa(jaCanvas);
      editor->paintEntireComponent(gJa, true);
      check(true, "editor paints cleanly after live language switch");

      Fanfare::I18n::getInstance().setLanguage(
          savedLang.isNotEmpty() ? savedLang : juce::String("en"), false);
    }
  }

  std::printf("%s (%d failure%s)\n", failures == 0 ? "PASSED" : "FAILED",
              failures, failures == 1 ? "" : "s");
  return failures == 0 ? 0 : 1;
}
