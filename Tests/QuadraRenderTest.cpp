// Headless multi-slot render test for Fanfare Quadra (Phase 1 acceptance).
//
// Drives the real AudioProcessor offline and verifies:
//   - Init Multi default state (Slot 1 Sampler, Slots 2-4 Empty)
//   - finite output and oversized-block chunking
//   - simultaneous multi-engine rendering with MIDI channel isolation
//   - key-split isolation between slots
//   - zero stuck notes when transpose / key range / mute / sustain change
//     while a note is held
//   - solo/mute logic and constant-power pan
//   - host automation reaching the slot routing atomics
//   - tempo sync driving every active Sampler slot's delay time
//   - v2 state round-trip (all 4 slots + routing + engine state)
//   - v1 single-instrument state migration into Slot 1
//   - editor instantiation, painting all engines, live i18n switch

#include <JuceHeader.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>

#include "I18n.h"
#include "InstrumentI18n.h"
#include "QuadraFxChainPreset.h"
#include "QuadraFxRack.h"
#include "QuadraMultiFxTab.h"
#include "QuadraMultiPreset.h"
#include "QuadraMultiSoundsTab.h"
#include "QuadraMultiView.h"
#include "QuadraParamSpecs.h"
#include "QuadraPluginEditor.h"
#include "QuadraPluginProcessor.h"
#include "QuadraSlotConfig.h"
#include "QuadraSoundCatalog.h"

namespace {

constexpr double kSampleRate = 48000.0;
constexpr int kBlockSize = 256;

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

void setParam(QuadraPluginProcessor &proc, const juce::String &id,
              float realValue) {
  if (auto *p = proc.getApvts().getParameter(id)) {
    const auto range = p->getNormalisableRange();
    p->setValueNotifyingHost(range.convertTo0to1(
        juce::jlimit(range.start, range.end, realValue)));
  }
}

struct RenderResult {
  float peakL = 0.0f;
  float peakR = 0.0f;
  int nonFinite = 0;

  float peak() const { return std::max(peakL, peakR); }
};

RenderResult renderBlocks(
    QuadraPluginProcessor &proc, int numBlocks,
    const std::function<void(int, juce::MidiBuffer &)> &perBlock = {}) {
  juce::AudioBuffer<float> buffer(2, kBlockSize);
  juce::MidiBuffer midi;
  RenderResult result;
  for (int block = 0; block < numBlocks; ++block) {
    buffer.clear();
    midi.clear();
    if (perBlock)
      perBlock(block, midi);
    proc.processBlock(buffer, midi);
    for (int i = 0; i < kBlockSize; ++i) {
      const float l = buffer.getReadPointer(0)[i];
      const float r = buffer.getReadPointer(1)[i];
      if (!std::isfinite(l) || !std::isfinite(r))
        ++result.nonFinite;
      result.peakL = std::max(result.peakL, std::abs(l));
      result.peakR = std::max(result.peakR, std::abs(r));
    }
  }
  return result;
}

// Peak over the final tailBlocks of numBlocks silent blocks (decay check).
float renderDecayTail(QuadraPluginProcessor &proc, int numBlocks,
                      int tailBlocks) {
  juce::AudioBuffer<float> buffer(2, kBlockSize);
  juce::MidiBuffer midi;
  float tailPeak = 0.0f;
  for (int block = 0; block < numBlocks; ++block) {
    buffer.clear();
    midi.clear();
    proc.processBlock(buffer, midi);
    if (block >= numBlocks - tailBlocks) {
      for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < kBlockSize; ++i)
          tailPeak =
              std::max(tailPeak, std::abs(buffer.getReadPointer(ch)[i]));
    }
  }
  return tailPeak;
}

// Sync pending host-automation changes into the routing atomics, then kill
// all voices and let the reset tails die so each phase measures cleanly.
void flushAll(QuadraPluginProcessor &proc) {
  renderBlocks(proc, 1); // syncParameters() runs at the top of processBlock
  proc.reset();
  renderBlocks(proc, 4);
}

void noteOn(juce::MidiBuffer &midi, int channel, int note) {
  midi.addEvent(juce::MidiMessage::noteOn(channel, note, 0.85f), 0);
}

void noteOff(juce::MidiBuffer &midi, int channel, int note) {
  midi.addEvent(juce::MidiMessage::noteOff(channel, note), 0);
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

  const auto t0 = juce::Time::getMillisecondCounter();
  check(sizeof(QuadraPluginProcessor) < 4096,
        "processor footprint stays small (rack heap-allocated internally)");
  auto proc = std::make_unique<QuadraPluginProcessor>();
  std::printf("processor (4 live RackSlots) constructed in %lld ms\n",
              static_cast<long long>(juce::Time::getMillisecondCounter() - t0));

  const auto t1 = juce::Time::getMillisecondCounter();
  proc->setRateAndBufferSizeDetails(kSampleRate, kBlockSize);
  proc->prepareToPlay(kSampleRate, kBlockSize);
  const long long prepareMs =
      static_cast<long long>(juce::Time::getMillisecondCounter() - t1);
  std::printf("prepareToPlay (20 live engines) took %lld ms\n", prepareMs);
  check(prepareMs < 250, "prepareToPlay stays under the 250 ms budget");

  std::printf("Fanfare Quadra multi-slot render test @ %.0f Hz / %d samples\n",
              kSampleRate, kBlockSize);

  // --- Init Multi default state --------------------------------------------
  {
    check(proc->getSlotEngine(0) == quadra::EngineType::SoundFont,
          "init: Slot 1 starts on the Sampler");
    check(proc->getSlotEngine(1) == quadra::EngineType::Empty &&
              proc->getSlotEngine(2) == quadra::EngineType::Empty &&
              proc->getSlotEngine(3) == quadra::EngineType::Empty,
          "init: Slots 2-4 start Empty");
    check(proc->getSelectedSlot() == 0, "init: Slot 1 is selected");
    const auto &r0 = proc->getSlotRouting(0);
    check(std::abs(r0.level.load() - 0.80f) < 1.0e-4f &&
              r0.midiChannel.load() == 0 && r0.keyLow.load() == 0 &&
              r0.keyHigh.load() == 127 && r0.transpose.load() == 0 &&
              r0.sustainEnabled.load(),
          "init: Slot 1 routing defaults (0.80, Omni, full range)");
    const float masterDefault =
        proc->getApvts().getRawParameterValue("masterGain")->load();
    check(std::abs(masterDefault - 0.80f) < 1.0e-4f,
          "init: masterGain defaults to 0.80");
  }

  // --- Finite render with note + sustain (no SoundFont loaded: silence) -----
  {
    const auto result = renderBlocks(*proc, 60, [](int block, juce::MidiBuffer &m) {
      if (block == 0) {
        noteOn(m, 1, 60);
        m.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);
      }
      if (block == 30) {
        noteOff(m, 1, 60);
        m.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 0);
      }
    });
    std::printf("  rendered peak %.6f (no SoundFont loaded: silence expected)\n",
                result.peak());
    check(result.nonFinite == 0, "output finite (0 NaN/Inf) with note + sustain");
    check(result.peak() < 100.0f, "output stays in a sane range");
  }

  // --- Oversized block must not reallocate or crash (chunking path) ---------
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

  // --- Simultaneous engines + MIDI channel isolation -------------------------
  {
    setParam(*proc, "slot1_engine", 2.0f); // B3 Organ
    setParam(*proc, "slot1_midiCh", 1.0f); // Ch 1
    setParam(*proc, "slot2_engine", 3.0f); // Electric Piano
    setParam(*proc, "slot2_midiCh", 2.0f); // Ch 2
    flushAll(*proc);

    const auto ch1 = renderBlocks(*proc, 20, [](int block, juce::MidiBuffer &m) {
      if (block == 0)
        noteOn(m, 1, 60);
      if (block == 10)
        noteOff(m, 1, 60);
    });
    check(ch1.peak() > 1.0e-4f && ch1.nonFinite == 0,
          "Ch 1 note sounds through Slot 1 (B3 Organ)");
    check(proc->getSlotPeak(0) > 1.0e-4f && proc->getSlotPeak(1) < 1.0e-3f,
          "Ch 1 note reaches only Slot 1 (channel isolation)");

    flushAll(*proc);
    const auto ch2 = renderBlocks(*proc, 20, [](int block, juce::MidiBuffer &m) {
      if (block == 0)
        noteOn(m, 2, 64);
      if (block == 10)
        noteOff(m, 2, 64);
    });
    check(ch2.peak() > 1.0e-4f && ch2.nonFinite == 0,
          "Ch 2 note sounds through Slot 2 (Electric Piano)");
    check(proc->getSlotPeak(1) > 1.0e-4f && proc->getSlotPeak(0) < 1.0e-3f,
          "Ch 2 note reaches only Slot 2 (channel isolation)");

    flushAll(*proc);
    // A rejected note must leave the output at the engines' idle noise floor
    // (~1e-5 for the EP's residual LFO/filter settle; the B3 is exactly 0).
    // Sounding notes peak around 0.05, so 1e-3 separates the two by >30x.
    const auto ch3 = renderBlocks(*proc, 10, [](int block, juce::MidiBuffer &m) {
      if (block == 0)
        noteOn(m, 3, 67);
    });
    std::printf("  ch3 rejection peak %.8f (idle floor, no leaked note)\n",
                ch3.peak());
    check(ch3.peak() < 1.0e-3f,
          "Ch 3 note is rejected by both channel filters (no leaked note)");

    flushAll(*proc);
    const auto both = renderBlocks(*proc, 20, [](int block, juce::MidiBuffer &m) {
      if (block == 0) {
        noteOn(m, 1, 60);
        noteOn(m, 2, 64);
      }
      if (block == 10) {
        noteOff(m, 1, 60);
        noteOff(m, 2, 64);
      }
    });
    check(both.peak() > 1.0e-4f && both.nonFinite == 0 &&
              proc->getSlotPeak(0) > 1.0e-4f && proc->getSlotPeak(1) > 1.0e-4f,
          "simultaneous Ch 1 + Ch 2 notes render both engines at once");

    setParam(*proc, "slot1_engine", 1.0f); // back to Sampler
    setParam(*proc, "slot1_midiCh", 0.0f);
    setParam(*proc, "slot2_engine", 0.0f); // Empty
    setParam(*proc, "slot2_midiCh", 0.0f);
    flushAll(*proc);
  }

  // --- Key-split isolation ---------------------------------------------------
  {
    setParam(*proc, "slot1_engine", 2.0f); // B3 Organ, Omni
    proc->getSlotRouting(0).keyLow.store(0);
    proc->getSlotRouting(0).keyHigh.store(59);
    flushAll(*proc);

    const auto low = renderBlocks(*proc, 15, [](int block, juce::MidiBuffer &m) {
      if (block == 0)
        noteOn(m, 1, 40);
      if (block == 8)
        noteOff(m, 1, 40);
    });
    check(low.peak() > 1.0e-4f, "key split: note 40 sounds in Slot 1 (0..59)");

    flushAll(*proc);
    const auto high = renderBlocks(*proc, 10, [](int block, juce::MidiBuffer &m) {
      if (block == 0)
        noteOn(m, 1, 80);
    });
    check(high.peak() < 1.0e-3f, "key split: note 80 is rejected by Slot 1");

    setParam(*proc, "slot1_engine", 0.0f); // Empty
    setParam(*proc, "slot2_engine", 3.0f); // Electric Piano, Omni
    proc->getSlotRouting(1).keyLow.store(60);
    proc->getSlotRouting(1).keyHigh.store(127);
    flushAll(*proc);

    const auto low2 = renderBlocks(*proc, 10, [](int block, juce::MidiBuffer &m) {
      if (block == 0)
        noteOn(m, 1, 40);
    });
    check(low2.peak() < 1.0e-3f, "key split: note 40 is rejected by Slot 2");

    flushAll(*proc);
    const auto high2 = renderBlocks(*proc, 15, [](int block, juce::MidiBuffer &m) {
      if (block == 0)
        noteOn(m, 1, 80);
      if (block == 8)
        noteOff(m, 1, 80);
    });
    check(high2.peak() > 1.0e-4f, "key split: note 80 sounds in Slot 2 (60..127)");

    proc->getSlotRouting(0).keyLow.store(0);
    proc->getSlotRouting(0).keyHigh.store(127);
    proc->getSlotRouting(1).keyLow.store(0);
    proc->getSlotRouting(1).keyHigh.store(127);
    setParam(*proc, "slot1_engine", 1.0f);
    setParam(*proc, "slot2_engine", 0.0f);
    flushAll(*proc);
  }

  // --- Stuck-note prevention --------------------------------------------------
  {
    setParam(*proc, "slot1_engine", 2.0f); // B3 Organ sustains while held
    flushAll(*proc);

    // (a) Transpose changed while the key is held: the note-off must still
    // release the ORIGINAL transposed pitch.
    const auto hold = renderBlocks(*proc, 10, [](int block, juce::MidiBuffer &m) {
      if (block == 0)
        noteOn(m, 1, 60);
    });
    check(hold.peak() > 1.0e-4f, "stuck-note: organ sounds while key held");
    setParam(*proc, "slot1_transpose", 12.0f);
    renderBlocks(*proc, 1); // sync transpose into the routing atomic
    renderBlocks(*proc, 1, [](int, juce::MidiBuffer &m) { noteOff(m, 1, 60); });
    check(proc->getHeldNoteCount(0) == 0,
          "stuck-note: held-note tracking clears after transpose change");
    const float tailA = renderDecayTail(*proc, 400, 20);
    std::printf("  transpose-change tail peak %.6f (hold %.6f)\n", tailA,
                hold.peak());
    check(tailA < hold.peak() * 0.25f,
          "stuck-note: no drone after transpose change + note-off");
    setParam(*proc, "slot1_transpose", 0.0f);

    // (b) Key range changed while the key is held.
    flushAll(*proc);
    const auto holdB = renderBlocks(*proc, 10, [](int block, juce::MidiBuffer &m) {
      if (block == 0)
        noteOn(m, 1, 60);
    });
    proc->getSlotRouting(0).keyLow.store(70); // note 60 now out of range
    renderBlocks(*proc, 1, [](int, juce::MidiBuffer &m) { noteOff(m, 1, 60); });
    check(proc->getHeldNoteCount(0) == 0,
          "stuck-note: held-note tracking clears after key-range change");
    const float tailB = renderDecayTail(*proc, 400, 20);
    std::printf("  key-range-change tail peak %.6f (hold %.6f)\n", tailB,
                holdB.peak());
    check(tailB < holdB.peak() * 0.25f,
          "stuck-note: no drone after key-range change + note-off");
    proc->getSlotRouting(0).keyLow.store(0);

    // (c) Muted while the key is held, then unmuted: the flush must have
    // released the voice inside the engine.
    flushAll(*proc);
    const auto holdC = renderBlocks(*proc, 10, [](int block, juce::MidiBuffer &m) {
      if (block == 0)
        noteOn(m, 1, 60);
    });
    setParam(*proc, "slot1_mute", 1.0f);
    renderBlocks(*proc, 2); // audible -> inaudible transition flushes notes
    renderBlocks(*proc, 1, [](int, juce::MidiBuffer &m) { noteOff(m, 1, 60); });
    check(proc->getHeldNoteCount(0) == 0,
          "stuck-note: held-note tracking clears when muted mid-note");
    setParam(*proc, "slot1_mute", 0.0f);
    renderBlocks(*proc, 1); // sync unmute
    const float tailC = renderDecayTail(*proc, 400, 20);
    std::printf("  mute-while-held tail peak %.6f (hold %.6f)\n", tailC,
                holdC.peak());
    check(tailC < holdC.peak() * 0.25f,
          "stuck-note: no drone after mute/unmute cycle");

    // (d) Sustain disabled while the pedal is down: one CC64=0 release.
    flushAll(*proc);
    const auto holdD = renderBlocks(*proc, 10, [](int block, juce::MidiBuffer &m) {
      if (block == 0) {
        noteOn(m, 1, 60);
        m.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);
      }
      if (block == 5)
        noteOff(m, 1, 60); // pedal still down
    });
    proc->getSlotRouting(0).sustainEnabled.store(false);
    const float tailD = renderDecayTail(*proc, 400, 20);
    std::printf("  sustain-disable tail peak %.6f (hold %.6f)\n", tailD,
                holdD.peak());
    check(tailD < holdD.peak() * 0.25f,
          "stuck-note: disabling sustain releases the held pedal");
    proc->getSlotRouting(0).sustainEnabled.store(true);

    setParam(*proc, "slot1_engine", 1.0f);
    flushAll(*proc);
  }

  // --- Solo / mute logic ------------------------------------------------------
  {
    setParam(*proc, "slot1_engine", 2.0f); // B3, Omni
    setParam(*proc, "slot2_engine", 3.0f); // EP, Omni
    setParam(*proc, "slot2_solo", 1.0f);
    flushAll(*proc);
    const auto solo = renderBlocks(*proc, 15, [](int block, juce::MidiBuffer &m) {
      if (block == 0)
        noteOn(m, 1, 60);
      if (block == 8)
        noteOff(m, 1, 60);
    });
    check(solo.peak() > 1.0e-4f && proc->getSlotPeak(0) < 1.0e-6f &&
              proc->getSlotPeak(1) > 1.0e-4f,
          "solo: only the soloed slot renders audio");

    setParam(*proc, "slot2_solo", 0.0f);
    setParam(*proc, "slot1_mute", 1.0f);
    flushAll(*proc);
    const auto mute = renderBlocks(*proc, 15, [](int block, juce::MidiBuffer &m) {
      if (block == 0)
        noteOn(m, 1, 60);
      if (block == 8)
        noteOff(m, 1, 60);
    });
    check(mute.peak() > 1.0e-4f && proc->getSlotPeak(0) < 1.0e-6f &&
              proc->getSlotPeak(1) > 1.0e-4f,
          "mute: muted slot is silent, other slot still sounds");

    setParam(*proc, "slot1_mute", 0.0f);
    setParam(*proc, "slot1_engine", 1.0f);
    setParam(*proc, "slot2_engine", 0.0f);
    flushAll(*proc);
  }

  // --- Constant-power pan ------------------------------------------------------
  {
    setParam(*proc, "slot1_engine", 2.0f); // B3
    setParam(*proc, "slot1_pan", -1.0f);   // hard left
    flushAll(*proc);
    const auto left = renderBlocks(*proc, 15, [](int block, juce::MidiBuffer &m) {
      if (block == 0)
        noteOn(m, 1, 60);
      if (block == 8)
        noteOff(m, 1, 60);
    });
    check(left.peakL > 1.0e-4f && left.peakR < 1.0e-6f,
          "pan hard left: only the left channel carries audio");

    setParam(*proc, "slot1_pan", 1.0f); // hard right
    flushAll(*proc);
    const auto right = renderBlocks(*proc, 15, [](int block, juce::MidiBuffer &m) {
      if (block == 0)
        noteOn(m, 1, 60);
      if (block == 8)
        noteOff(m, 1, 60);
    });
    check(right.peakR > 1.0e-4f && right.peakL < 1.0e-6f,
          "pan hard right: only the right channel carries audio");

    setParam(*proc, "slot1_pan", 0.0f);
    setParam(*proc, "slot1_engine", 1.0f);
    flushAll(*proc);
  }

  // --- Host automation reaches the slot routing atomics ------------------------
  {
    setParam(*proc, "slot1_level", 0.33f);
    setParam(*proc, "slot3_midiCh", 5.0f);
    setParam(*proc, "slot4_transpose", -12.0f);
    setParam(*proc, "masterGain", 0.5f);
    setParam(*proc, "selectedSlot", 2.0f);
    renderBlocks(*proc, 1);

    check(std::abs(proc->getSlotRouting(0).level.load() - 0.33f) < 1.0e-4f,
          "automation: slot1_level reaches the routing atomic");
    check(proc->getSlotRouting(2).midiChannel.load() == 5,
          "automation: slot3_midiCh reaches the routing atomic");
    check(proc->getSlotRouting(3).transpose.load() == -12,
          "automation: slot4_transpose reaches the routing atomic");
    check(proc->getSelectedSlot() == 2,
          "automation: selectedSlot reaches the processor");
    renderBlocks(*proc, 1);
    check(std::abs(proc->getApvts().getRawParameterValue("masterGain")->load() -
                   0.5f) < 1.0e-4f,
          "automation: masterGain host parameter updates");

    proc->applyInitMultiDefaults();
    flushAll(*proc);
  }

  // --- Tempo sync drives every active Sampler slot's delay ---------------------
  {
    FakePlayHead playHead(120.0);
    proc->setPlayHead(&playHead);
    setParam(*proc, "slot2_engine", 1.0f); // second Sampler slot
    setParam(*proc, "delaySync", 1.0f);
    renderBlocks(*proc, 1);

    const float ms1 = proc->getRack().getSoundFontEngine(0).delayTimeMs.load();
    const float ms2 = proc->getRack().getSoundFontEngine(1).delayTimeMs.load();
    std::printf("  tempo sync @ 120 BPM -> slot delays %.1f / %.1f ms\n", ms1,
                ms2);
    check(std::abs(ms1 - 500.0f) < 1.0f && std::abs(ms2 - 500.0f) < 1.0f,
          "host BPM drives every active Sampler slot (500 ms @ 120 BPM)");

    proc->setPlayHead(nullptr);
    setParam(*proc, "delaySync", 0.0f);
    setParam(*proc, "slot2_engine", 0.0f);
    flushAll(*proc);
  }

  // --- v2 state round-trip ------------------------------------------------------
  {
    proc->applyInitMultiDefaults();
    setParam(*proc, "slot1_engine", 2.0f); // B3
    setParam(*proc, "slot1_midiCh", 1.0f);
    setParam(*proc, "slot1_level", 0.5f);
    proc->getSlotRouting(0).keyLow.store(36);
    proc->getSlotRouting(0).keyHigh.store(84);
    setParam(*proc, "slot2_engine", 3.0f); // EP
    setParam(*proc, "slot2_midiCh", 2.0f);
    setParam(*proc, "slot2_transpose", 7.0f);
    proc->getSlotRouting(1).sustainEnabled.store(false);
    setParam(*proc, "slot3_engine", 1.0f); // Sampler
    setParam(*proc, "slot3_pan", -0.5f);
    setParam(*proc, "slot3_mute", 1.0f);
    setParam(*proc, "slot4_engine", 5.0f); // Hairspray VA
    setParam(*proc, "slot4_level", 0.66f);
    setParam(*proc, "selectedSlot", 2.0f);
    setParam(*proc, "masterGain", 0.66f);
    proc->setMultiName("Test Multi");
    // Simulate a faceplate tweak written straight to the engine atomic.
    proc->getRack().getSoundFontEngine(2).reverbMix.store(
        0.42f, std::memory_order_relaxed);
    renderBlocks(*proc, 1); // sync everything into the atomics

    juce::MemoryBlock state;
    proc->getStateInformation(state);
    check(state.getSize() > 64, "v2 state block is non-trivial");

    // Scramble everything.
    proc->applyInitMultiDefaults();
    proc->getRack().getSoundFontEngine(2).reverbMix.store(
        0.1f, std::memory_order_relaxed);
    renderBlocks(*proc, 1);

    proc->setStateInformation(state.getData(), (int)state.getSize());
    renderBlocks(*proc, 1); // sync restored params into the atomics

    check(proc->getSlotEngine(0) == quadra::EngineType::B3Organ &&
              proc->getSlotEngine(1) == quadra::EngineType::EpPiano &&
              proc->getSlotEngine(2) == quadra::EngineType::SoundFont &&
              proc->getSlotEngine(3) == quadra::EngineType::VaSynth,
          "v2 round-trip: all 4 slot engines restore");
    const auto &r0 = proc->getSlotRouting(0);
    const auto &r1 = proc->getSlotRouting(1);
    const auto &r2 = proc->getSlotRouting(2);
    const auto &r3 = proc->getSlotRouting(3);
    check(r0.midiChannel.load() == 1 &&
              std::abs(r0.level.load() - 0.5f) < 1.0e-3f &&
              r0.keyLow.load() == 36 && r0.keyHigh.load() == 84,
          "v2 round-trip: Slot 1 routing restores (ch, level, key range)");
    check(r1.midiChannel.load() == 2 && r1.transpose.load() == 7 &&
              !r1.sustainEnabled.load(),
          "v2 round-trip: Slot 2 routing restores (ch, transpose, sustain)");
    check(std::abs(r2.pan.load() + 0.5f) < 1.0e-3f && r2.mute.load(),
          "v2 round-trip: Slot 3 routing restores (pan, mute)");
    check(std::abs(r3.level.load() - 0.66f) < 1.0e-3f,
          "v2 round-trip: Slot 4 routing restores (level)");
    check(proc->getSelectedSlot() == 2, "v2 round-trip: selectedSlot restores");
    check(proc->getMultiName() == "Test Multi",
          "v2 round-trip: multi name restores");
    check(std::abs(proc->getApvts().getRawParameterValue("masterGain")->load() -
                   0.66f) < 1.0e-3f,
          "v2 round-trip: masterGain restores");
    check(std::abs(proc->getRack().getSoundFontEngine(2).reverbMix.load() -
                   0.42f) < 1.0e-3f,
          "v2 round-trip: per-slot engine state restores (reverbMix)");
    check(std::abs(proc->getApvts().getRawParameterValue("slot1_engine")->load() -
                   2.0f) < 1.0e-4f,
          "v2 round-trip: host automation params restore");

    proc->applyInitMultiDefaults();
    flushAll(*proc);
  }

  // --- v1 state migration into Slot 1 ------------------------------------------
  {
    // Case A: v1 project whose active instrument was the Sampler.
    proc->getEngine().reverbMix.store(0.33f, std::memory_order_relaxed);
    juce::ValueTree v1a("FanfareQuadraState");
    v1a.setProperty("activeInstrument", 0, nullptr); // SoundFont
    v1a.setProperty("engine",
                    juce::JSON::toString(proc->getEngine().getState()), nullptr);
    juce::MemoryBlock stateA;
    if (auto xml = v1a.createXml())
      juce::AudioProcessor::copyXmlToBinary(*xml, stateA);

    proc->setSlotEngine(0, quadra::EngineType::Empty);
    proc->getEngine().reverbMix.store(0.99f, std::memory_order_relaxed);
    renderBlocks(*proc, 1);

    proc->setStateInformation(stateA.getData(), (int)stateA.getSize());
    renderBlocks(*proc, 1);

    check(proc->getSlotEngine(0) == quadra::EngineType::SoundFont,
          "v1 migration: activeInstrument maps into Slot 1");
    check(proc->getSlotEngine(1) == quadra::EngineType::Empty &&
              proc->getSlotEngine(2) == quadra::EngineType::Empty &&
              proc->getSlotEngine(3) == quadra::EngineType::Empty,
          "v1 migration: Slots 2-4 stay Empty");
    check(proc->getSelectedSlot() == 0, "v1 migration: selectedSlot resets to 0");
    check(std::abs(proc->getEngine().reverbMix.load() - 0.33f) < 1.0e-3f,
          "v1 migration: Slot 1 engine state restores from the v1 blob");
    const auto &r0 = proc->getSlotRouting(0);
    check(r0.midiChannel.load() == 0 && r0.keyLow.load() == 0 &&
              r0.keyHigh.load() == 127,
          "v1 migration: Slot 1 routing resets to Omni/full range");

    // Case B: v1 project whose active instrument was the B3 Organ.
    juce::ValueTree v1b("FanfareQuadraState");
    v1b.setProperty("activeInstrument", 1, nullptr); // B3Organ
    v1b.setProperty("b3",
                    juce::JSON::toString(proc->getB3Organ().getState()), nullptr);
    juce::MemoryBlock stateB;
    if (auto xml = v1b.createXml())
      juce::AudioProcessor::copyXmlToBinary(*xml, stateB);

    proc->setSlotEngine(0, quadra::EngineType::VaSynth);
    renderBlocks(*proc, 1);

    proc->setStateInformation(stateB.getData(), (int)stateB.getSize());
    renderBlocks(*proc, 1);

    check(proc->getSlotEngine(0) == quadra::EngineType::B3Organ,
          "v1 migration: B3 project maps into Slot 1");
    check(proc->getSlotEngine(1) == quadra::EngineType::Empty &&
              proc->getSlotEngine(2) == quadra::EngineType::Empty &&
              proc->getSlotEngine(3) == quadra::EngineType::Empty,
          "v1 migration: Slots 2-4 stay Empty (B3 case)");

    proc->applyInitMultiDefaults();
    flushAll(*proc);
  }

  // --- Multi presets: factory multis + user save/load ------------------------
  {
    namespace qp = quadra::preset;
    const auto factory = qp::QuadraMultiPreset::listFactoryPresets();
    check(factory.size() == 8, "8 bundled factory multis are available");

    // Gospel Split: B3 (0..59) + EP (60..127).
    check(qp::QuadraMultiPreset::applyPreset(*proc, factory[5]),
          "Gospel Split factory multi applies");
    renderBlocks(*proc, 1);
    const auto &g0 = proc->getSlotRouting(0);
    const auto &g1 = proc->getSlotRouting(1);
    check(proc->getSlotEngine(0) == quadra::EngineType::B3Organ &&
              proc->getSlotEngine(1) == quadra::EngineType::EpPiano &&
              g0.keyLow.load() == 0 && g0.keyHigh.load() == 59 &&
              g1.keyLow.load() == 60 && g1.keyHigh.load() == 127,
          "Gospel Split: B3 + EP key split restored");
    check(proc->getMultiName() == "Gospel Split - B3 + EP",
          "Gospel Split: multi name restored");

    // Audio: low note sounds only the B3 slot, high note only the EP slot.
    flushAll(*proc);
    const auto lowNote = renderBlocks(*proc, 15, [](int block, juce::MidiBuffer &m) {
      if (block == 0)
        noteOn(m, 1, 40);
      if (block == 8)
        noteOff(m, 1, 40);
    });
    check(lowNote.peak() > 1.0e-4f && proc->getSlotPeak(0) > 1.0e-4f &&
              proc->getSlotPeak(1) < 1.0e-3f,
          "Gospel Split: low note sounds only the B3 slot");
    flushAll(*proc);
    const auto highNote = renderBlocks(*proc, 15, [](int block, juce::MidiBuffer &m) {
      if (block == 0)
        noteOn(m, 1, 80);
      if (block == 8)
        noteOff(m, 1, 80);
    });
    check(highNote.peak() > 1.0e-4f && proc->getSlotPeak(1) > 1.0e-4f &&
              proc->getSlotPeak(0) < 1.0e-3f,
          "Gospel Split: high note sounds only the EP slot");

    // 4-Channel DAW Multi: one engine per MIDI channel.
    check(qp::QuadraMultiPreset::applyPreset(*proc, factory[7]),
          "4-Channel DAW Multi applies");
    renderBlocks(*proc, 1);
    check(proc->getSlotEngine(0) == quadra::EngineType::SoundFont &&
              proc->getSlotEngine(1) == quadra::EngineType::B3Organ &&
              proc->getSlotEngine(2) == quadra::EngineType::EpPiano &&
              proc->getSlotEngine(3) == quadra::EngineType::VaSynth &&
              proc->getSlotRouting(0).midiChannel.load() == 1 &&
              proc->getSlotRouting(1).midiChannel.load() == 2 &&
              proc->getSlotRouting(2).midiChannel.load() == 3 &&
              proc->getSlotRouting(3).midiChannel.load() == 4,
          "4-Channel DAW Multi: engine + channel per slot");

    // User preset save/load round-trip in an isolated directory.
    const auto tempDir =
        juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("QuadraPresetTest");
    tempDir.deleteRecursively();
    tempDir.createDirectory();
    qp::QuadraMultiPreset::setUserDirectoryOverride(tempDir);

    proc->applyInitMultiDefaults();
    setParam(*proc, "slot3_engine", 4.0f); // Poloshirt FM
    setParam(*proc, "slot3_transpose", -5.0f);
    renderBlocks(*proc, 1);
    const auto savedFile =
        qp::QuadraMultiPreset::saveCurrentAs(*proc, "Test Multi");
    check(savedFile.existsAsFile(), "user multi preset saves to disk");

    proc->applyInitMultiDefaults();
    renderBlocks(*proc, 1);

    const auto userPresets = qp::QuadraMultiPreset::listUserPresets();
    check(userPresets.size() == 1 && userPresets[0].name == "Test Multi",
          "user multi preset is listed");
    const bool applied =
        userPresets.size() == 1 &&
        qp::QuadraMultiPreset::applyPreset(*proc, userPresets[0]);
    renderBlocks(*proc, 1);
    check(applied && proc->getSlotEngine(2) == quadra::EngineType::FmSynth &&
              proc->getSlotRouting(2).transpose.load() == -5 &&
              proc->getMultiName() == "Test Multi",
          "user multi preset round-trips (engine, transpose, name)");

    tempDir.deleteRecursively();
    qp::QuadraMultiPreset::setUserDirectoryOverride(juce::File());
    proc->applyInitMultiDefaults();
    flushAll(*proc);
  }

  // --- Phase 4: multi-out bus routing + graceful fallback --------------------
  {
    namespace qp = quadra::preset;
    proc->applyInitMultiDefaults();
    flushAll(*proc);

    // Enable Out A + Out B (stereo); Out C/D stay disabled.
    juce::AudioProcessor::BusesLayout layout;
    layout.outputBuses.add(juce::AudioChannelSet::stereo());  // Out A
    layout.outputBuses.add(juce::AudioChannelSet::stereo()); // Out B
    layout.outputBuses.add(juce::AudioChannelSet::disabled());
    layout.outputBuses.add(juce::AudioChannelSet::disabled());
    check(proc->setBusesLayout(layout), "multi-out: host enables Out A + Out B");

    proc->setSlotEngine(0, quadra::EngineType::B3Organ);
    proc->setSlotEngine(1, quadra::EngineType::EpPiano);
    setParam(*proc, "slot1_midiCh", 1.0f);
    setParam(*proc, "slot2_midiCh", 2.0f);
    setParam(*proc, "slot1_outBus", 0.0f); // Out A
    setParam(*proc, "slot2_outBus", 1.0f); // Out B

    // 4-channel buffer: bus 0 = ch 0-1, bus 1 = ch 2-3. Every processBlock
    // while Out B is enabled MUST use a 4-channel buffer.
    auto render4 = [&proc](int numBlocks, int noteChannel, int note,
                           float &peakBus0, float &peakBus1) {
      juce::AudioBuffer<float> buffer(4, kBlockSize);
      juce::MidiBuffer midi;
      peakBus0 = peakBus1 = 0.0f;
      for (int block = 0; block < numBlocks; ++block) {
        buffer.clear();
        midi.clear();
        if (block == 0 && noteChannel > 0)
          noteOn(midi, noteChannel, note);
        if (block == numBlocks / 2 && noteChannel > 0)
          noteOff(midi, noteChannel, note);
        proc->processBlock(buffer, midi);
        for (int i = 0; i < kBlockSize; ++i) {
          peakBus0 = std::max(peakBus0, std::abs(buffer.getReadPointer(0)[i]));
          peakBus0 = std::max(peakBus0, std::abs(buffer.getReadPointer(1)[i]));
          peakBus1 = std::max(peakBus1, std::abs(buffer.getReadPointer(2)[i]));
          peakBus1 = std::max(peakBus1, std::abs(buffer.getReadPointer(3)[i]));
        }
      }
    };

    float bus0 = 0.0f, bus1 = 0.0f;
    render4(1, 0, 0, bus0, bus1); // silent sync block (params -> atomics)
    proc->reset();
    render4(4, 0, 0, bus0, bus1); // settle
    render4(20, 1, 60, bus0, bus1); // B3 note on Ch 1 -> Out A only
    std::printf("  multi-out ch1 note: bus0 %.6f bus1 %.6f\n", bus0, bus1);
    check(bus0 > 1.0e-4f && bus1 < 1.0e-3f,
          "multi-out: Slot 1 (B3) renders on Out A only");
    proc->reset(); // kill the B3 release tail before measuring isolation
    render4(4, 0, 0, bus0, bus1);
    render4(20, 2, 64, bus0, bus1); // EP note on Ch 2 -> Out B only
    std::printf("  multi-out ch2 note: bus0 %.6f bus1 %.6f\n", bus0, bus1);
    check(bus1 > 1.0e-4f && bus0 < 1.0e-3f,
          "multi-out: Slot 2 (EP) renders on Out B only");

    // Disable Out B: Slot 2 (still routed to Out B) must fall back to Out A.
    juce::AudioProcessor::BusesLayout mainOnly;
    mainOnly.outputBuses.add(juce::AudioChannelSet::stereo());
    mainOnly.outputBuses.add(juce::AudioChannelSet::disabled());
    mainOnly.outputBuses.add(juce::AudioChannelSet::disabled());
    mainOnly.outputBuses.add(juce::AudioChannelSet::disabled());
    check(proc->setBusesLayout(mainOnly), "multi-out: host disables Out B");
    const auto fallback = renderBlocks(*proc, 20, [](int block, juce::MidiBuffer &m) {
      if (block == 0)
        noteOn(m, 2, 64);
      if (block == 10)
        noteOff(m, 2, 64);
    });
    check(fallback.nonFinite == 0 && fallback.peak() > 1.0e-4f,
          "multi-out: disabled Out B falls back to Out A (no lost audio)");

    proc->applyInitMultiDefaults();
    flushAll(*proc);
  }

  // --- Phase 4: modular aux FX racks (wet tail, bypass, reset, idle) ---------
  {
    proc->applyInitMultiDefaults();
    flushAll(*proc);

    auto &rack0 = proc->getRack().getFxRack(0);
    rack0.setModuleType(0, quadra::FxModuleType::JunoChorus);
    rack0.setModuleType(1, quadra::FxModuleType::PingPongDelay);
    rack0.setModuleType(2, quadra::FxModuleType::LushReverb);
    rack0.module(1).p0.store(0.5f);   // delay mix
    rack0.module(1).p1.store(200.0f); // 200 ms
    rack0.module(1).p2.store(0.5f);   // feedback
    rack0.module(1).p3.store(0.0f);   // tempo sync off
    rack0.module(2).p0.store(0.7f);   // reverb mix
    rack0.module(2).p1.store(0.8f);   // size
    rack0.module(2).p2.store(0.3f);   // damping

    proc->setSlotEngine(0, quadra::EngineType::B3Organ);
    setParam(*proc, "slot1_aux1", 0.6f);
    renderBlocks(*proc, 1); // sync send into the routing atomic

    // Play a short note, kill the dry path one block after note-off (level 0
    // also zeroes the post-fader send), then measure the pure wet return.
    auto renderWetWindow = [&proc](int windowStart, int windowEnd) {
      juce::AudioBuffer<float> buffer(2, kBlockSize);
      juce::MidiBuffer midi;
      float tailPeak = 0.0f;
      for (int block = 0; block < windowEnd; ++block) {
        buffer.clear();
        midi.clear();
        if (block == 0)
          noteOn(midi, 1, 60);
        if (block == 4)
          noteOff(midi, 1, 60);
        if (block == 5)
          setParam(*proc, "slot1_level", 0.0f);
        proc->processBlock(buffer, midi);
        if (block >= windowStart)
          for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < kBlockSize; ++i)
              tailPeak = std::max(tailPeak,
                                  std::abs(buffer.getReadPointer(ch)[i]));
      }
      return tailPeak;
    };

    const float wetTail = renderWetWindow(20, 60);
    std::printf("  aux wet tail peak %.6f\n", wetTail);
    check(wetTail > 1.0e-3f,
          "aux rack: wet reverb/delay tail rings after note-off");

    // Bypass silences the rack return entirely.
    setParam(*proc, "aux1_bypass", 1.0f);
    setParam(*proc, "slot1_level", 0.80f);
    renderBlocks(*proc, 1);
    proc->reset();
    renderBlocks(*proc, 2);
    const float bypassTail = renderWetWindow(20, 60);
    std::printf("  aux bypassed tail peak %.6f\n", bypassTail);
    check(bypassTail < 1.0e-4f,
          "aux rack: aux1_bypass silences the wet tail");

    // reset() kills all tails immediately (host transport stop).
    setParam(*proc, "aux1_bypass", 0.0f);
    renderBlocks(*proc, 1);
    {
      juce::AudioBuffer<float> buffer(2, kBlockSize);
      juce::MidiBuffer midi;
      noteOn(midi, 1, 60);
      for (int block = 0; block < 8; ++block) {
        buffer.clear();
        if (block == 4) {
          midi.clear();
          noteOff(midi, 1, 60);
        }
        proc->processBlock(buffer, midi);
      }
      proc->reset();
      buffer.clear();
      midi.clear();
      proc->processBlock(buffer, midi);
      float peak = 0.0f;
      for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < kBlockSize; ++i)
          peak = std::max(peak, std::abs(buffer.getReadPointer(ch)[i]));
      check(peak < 1.0e-4f,
            "aux rack: reset() clears all FX tails immediately");
    }

    // Idle CPU: close the send, let the tail counter drain (> 3 s), rack
    // must drop to inactive.
    setParam(*proc, "slot1_level", 0.80f);
    setParam(*proc, "slot1_aux1", 0.6f);
    renderBlocks(*proc, 1);
    renderBlocks(*proc, 8, [](int block, juce::MidiBuffer &m) {
      if (block == 0)
        noteOn(m, 1, 60);
      if (block == 4)
        noteOff(m, 1, 60);
    });
    setParam(*proc, "slot1_aux1", 0.0f);
    renderBlocks(*proc, 1); // sync: sends now closed, tail ringing
    renderBlocks(*proc, 600);
    check(!proc->getRack().getFxRack(0).isActive(),
          "aux rack: idle rack drops to zero CPU after tail drains");

    proc->applyInitMultiDefaults();
    flushAll(*proc);
  }

  // --- Phase 4: master limiter safety ----------------------------------------
  {
    proc->applyInitMultiDefaults();
    flushAll(*proc);
    const quadra::EngineType engines[4] = {
        quadra::EngineType::B3Organ, quadra::EngineType::EpPiano,
        quadra::EngineType::FmSynth, quadra::EngineType::VaSynth};
    for (int s = 0; s < 4; ++s) {
      proc->setSlotEngine(s, engines[s]);
      setParam(*proc, "slot" + juce::String(s + 1) + "_level", 1.0f);
      setParam(*proc, "slot" + juce::String(s + 1) + "_aux1", 1.0f);
    }
    setParam(*proc, "masterGain", 1.0f);
    setParam(*proc, "aux1_return", 1.0f);
    renderBlocks(*proc, 1);

    const auto hot = renderBlocks(*proc, 40, [](int block, juce::MidiBuffer &m) {
      if (block == 0)
        for (int n = 0; n < 8; ++n)
          noteOn(m, 1, 36 + n * 7);
    });
    std::printf("  hot 4-slot + aux sum peak %.6f\n", hot.peak());
    check(hot.nonFinite == 0,
          "limiter: hot 4-slot sum stays finite (0 NaN/Inf)");
    check(hot.peak() <= 1.0f,
          "limiter: output brickwall-clamped (peak <= 1.0)");

    proc->applyInitMultiDefaults();
    flushAll(*proc);
  }

  // --- Phase 4: .quadra-fx.json chain presets --------------------------------
  {
    namespace qp = quadra::preset;
    const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                             .getChildFile("QuadraFxChainTest");
    tempDir.deleteRecursively();
    tempDir.createDirectory();
    qp::QuadraFxChainPreset::setUserDirectoryOverride(tempDir);

    auto &rack0 = proc->getRack().getFxRack(0);
    rack0.setModuleType(0, quadra::FxModuleType::TubeDrive);
    rack0.module(0).p0.store(0.77f);
    rack0.setModuleType(1, quadra::FxModuleType::LushReverb);
    rack0.module(1).p0.store(0.44f);
    rack0.setModuleType(2, quadra::FxModuleType::BusComp);

    const auto savedFile =
        qp::QuadraFxChainPreset::saveCurrentAs(rack0, "Test Chain");
    check(savedFile.existsAsFile(), "fx chain preset saves to disk");

    for (int i = 0; i < quadra::kFxModulesPerRack; ++i)
      rack0.setModuleType(i, quadra::FxModuleType::Empty);

    const auto userChains = qp::QuadraFxChainPreset::listUserPresets();
    check(userChains.size() == 1 && userChains[0].name == "Test Chain",
          "user fx chain preset is listed");
    const bool applied = userChains.size() == 1 &&
                         qp::QuadraFxChainPreset::applyPreset(rack0,
                                                               userChains[0]);
    check(applied &&
              quadra::clampFxModuleType(rack0.module(0).type.load()) ==
                  quadra::FxModuleType::TubeDrive &&
              std::abs(rack0.module(0).p0.load() - 0.77f) < 1.0e-4f &&
              quadra::clampFxModuleType(rack0.module(1).type.load()) ==
                  quadra::FxModuleType::LushReverb &&
              std::abs(rack0.module(1).p0.load() - 0.44f) < 1.0e-4f &&
              quadra::clampFxModuleType(rack0.module(2).type.load()) ==
                  quadra::FxModuleType::BusComp &&
              rack0.chainName == "Test Chain",
          "fx chain preset round-trips (types, params, name)");
    check(qp::QuadraFxChainPreset::listFactoryPresets().size() ==
              qp::QuadraFxChainPreset::kNumFactoryPresets,
          "six factory fx chains are bundled");

    tempDir.deleteRecursively();
    qp::QuadraFxChainPreset::setUserDirectoryOverride(juce::File());
    proc->getRack().applyDefaultAuxChains();
  }

  // --- Phase 4: additive v2 state (multi-out, aux racks, master EQ) ----------
  {
    namespace qp = quadra::preset;
    proc->applyInitMultiDefaults();
    flushAll(*proc);

    setParam(*proc, "slot1_outBus", 2.0f); // Out C
    setParam(*proc, "slot1_aux1", 0.5f);
    setParam(*proc, "slot2_aux3", 0.25f);
    setParam(*proc, "aux1_return", 0.7f);
    setParam(*proc, "aux2_bypass", 1.0f);
    setParam(*proc, "masterEqLow", 3.0f);
    setParam(*proc, "masterEqHigh", -2.5f);
    auto &rack0 = proc->getRack().getFxRack(0);
    rack0.setModuleType(0, quadra::FxModuleType::JunoChorus);
    rack0.module(0).p0.store(0.66f);
    rack0.outputBus.store(1, std::memory_order_release);
    rack0.chainName = "State Chain";
    renderBlocks(*proc, 1); // sync everything

    juce::MemoryBlock state;
    proc->getStateInformation(state);
    check(state.getSize() > 64, "phase 4 state block is non-trivial");

    proc->applyInitMultiDefaults(); // scramble (resets racks + EQ too)
    renderBlocks(*proc, 1);
    proc->setStateInformation(state.getData(), (int)state.getSize());
    renderBlocks(*proc, 1);

    check(proc->getSlotRouting(0).outputBus.load() == 2 &&
              std::abs(proc->getSlotRouting(0).auxSend[0].load() - 0.5f) <
                  1.0e-3f &&
              std::abs(proc->getSlotRouting(1).auxSend[2].load() - 0.25f) <
                  1.0e-3f,
          "phase 4 state: per-slot outBus + aux sends round-trip");
    check(std::abs(proc->getRack().getFxRack(0).returnLevel.load() - 0.7f) <
                  1.0e-3f &&
              proc->getRack().getFxRack(1).bypass.load(),
          "phase 4 state: aux return + bypass round-trip");
    check(std::abs(proc->getRack().getMasterBus().eqLowDb.load() - 3.0f) <
                  1.0e-3f &&
              std::abs(proc->getRack().getMasterBus().eqHighDb.load() + 2.5f) <
                  1.0e-3f,
          "phase 4 state: master EQ round-trips");
    check(quadra::clampFxModuleType(
              proc->getRack().getFxRack(0).module(0).type.load()) ==
              quadra::FxModuleType::JunoChorus &&
          std::abs(proc->getRack().getFxRack(0).module(0).p0.load() - 0.66f) <
              1.0e-3f &&
          proc->getRack().getFxRack(0).outputBus.load() == 1 &&
          proc->getRack().getFxRack(0).chainName == "State Chain",
          "phase 4 state: aux rack module chain round-trips");

    // Early-v2 / factory multi payloads without phase-4 keys must default
    // cleanly: Out A, zero sends, factory default chains, flat EQ.
    const auto factory = qp::QuadraMultiPreset::listFactoryPresets();
    check(factory.size() > 1 &&
              qp::QuadraMultiPreset::applyPreset(*proc, factory[1]),
          "phase 4 state: factory multi applies");
    renderBlocks(*proc, 1);
    bool sendsZero = true;
    for (int i = 0; i < quadra::kNumSlots; ++i)
      for (int a = 0; a < quadra::kNumAuxRacks; ++a)
        sendsZero = sendsZero &&
                    std::abs(proc->getSlotRouting(i).auxSend[a].load()) <
                        1.0e-4f;
    check(proc->getSlotRouting(0).outputBus.load() == 0 && sendsZero &&
              std::abs(proc->getRack().getMasterBus().eqLowDb.load()) <
                  1.0e-4f &&
              quadra::clampFxModuleType(
                  proc->getRack().getFxRack(0).module(0).type.load()) ==
                  quadra::FxModuleType::JunoChorus,
          "phase 4 state: missing keys default cleanly (Out A, dry, factory chains, flat EQ)");

    proc->applyInitMultiDefaults();
    flushAll(*proc);
  }

  // --- Master 10-band graphic EQ state (v2, additive) ------------------------
  {
    proc->applyInitMultiDefaults();
    flushAll(*proc);

    auto &strip = proc->getRack().getMasterBus().getMasterStrip();
    const float bands[10] = {-12.0f, -8.5f, -3.0f, 0.0f,  2.5f,
                             4.0f,   6.5f,  9.0f,  11.0f, 12.0f};
    const float qs[10] = {0.4f, 0.7f, 1.0f, 1.414f, 2.0f,
                          2.8f, 4.0f, 5.5f, 7.0f,  8.0f};
    for (int b = 0; b < 10; ++b) {
      strip.eqBands[b].store(bands[b], std::memory_order_relaxed);
      strip.eqBandQs[b].store(qs[b], std::memory_order_relaxed);
    }
    strip.eqEnabled.store(false, std::memory_order_relaxed);

    juce::MemoryBlock state;
    proc->getStateInformation(state);
    check(state.getSize() > 64, "master EQ10: state block is non-trivial");

    // Scramble via Init (resetMaster resets the 10-band EQ to flat).
    proc->applyInitMultiDefaults();
    renderBlocks(*proc, 1);
    bool scrambled = strip.eqEnabled.load();
    for (int b = 0; b < 10; ++b)
      scrambled = scrambled && std::abs(strip.eqBands[b].load()) < 1.0e-4f &&
                  std::abs(strip.eqBandQs[b].load() - 1.414f) < 1.0e-4f;
    check(scrambled,
          "master EQ10: Init resets the graphic EQ to flat/enabled");

    proc->setStateInformation(state.getData(), (int)state.getSize());
    renderBlocks(*proc, 1);

    bool bandsOk = true;
    bool qsOk = true;
    for (int b = 0; b < 10; ++b) {
      bandsOk = bandsOk &&
                std::abs(strip.eqBands[b].load() - bands[b]) < 1.0e-3f;
      qsOk = qsOk && std::abs(strip.eqBandQs[b].load() - qs[b]) < 1.0e-3f;
    }
    check(bandsOk,
          "master EQ10: 10 band gains round-trip through get/setStateInformation");
    check(qsOk,
          "master EQ10: 10 band Q values round-trip through get/setStateInformation");
    check(!strip.eqEnabled.load(),
          "master EQ10: enabled flag round-trips through DAW state");

    // Capture keeps the legacy 3-band masterEq key alongside masterEq10.
    const juce::var captured = proc->captureMultiState();
    check(captured.getProperty("masterEq", juce::var()).isObject() &&
              captured.getProperty("masterEq10", juce::var()).isObject(),
          "master EQ10: capture keeps legacy masterEq and adds masterEq10");

    // Older v2 payloads without masterEq10 reset to flat defaults.
    juce::var legacy = proc->captureMultiState();
    if (auto *obj = legacy.getDynamicObject())
      obj->removeProperty("masterEq10");
    for (int b = 0; b < 10; ++b) {
      strip.eqBands[b].store(5.0f, std::memory_order_relaxed);
      strip.eqBandQs[b].store(3.0f, std::memory_order_relaxed);
    }
    strip.eqEnabled.store(false, std::memory_order_relaxed);
    check(proc->applyMultiPresetState(legacy),
          "master EQ10: legacy v2 payload without the key applies");
    bool flatOk = strip.eqEnabled.load();
    for (int b = 0; b < 10; ++b)
      flatOk = flatOk && std::abs(strip.eqBands[b].load()) < 1.0e-4f &&
               std::abs(strip.eqBandQs[b].load() - 1.414f) < 1.0e-4f;
    check(flatOk,
          "master EQ10: missing key resets to flat (0 dB, Q 1.414, enabled)");

    proc->applyInitMultiDefaults();
    flushAll(*proc);
  }

  // --- SOUNDS browser: unified catalog, filtering, loading, UI --------------
  {
    quadra::i18n::ensureInitialised();

    // Catalog populates across Multis + all 5 live engines.
    const auto catalog = quadra::QuadraSoundCatalog::buildCatalog(*proc);
    int multis = 0, tape = 0, b3 = 0, ep = 0, fm = 0, va = 0;
    bool hasCrowdedHome = false;
    for (const auto &e : catalog) {
      if (e.isMulti) {
        ++multis;
        continue;
      }
      switch (e.engine) {
      case quadra::EngineType::SoundFont:
        ++tape;
        break;
      case quadra::EngineType::B3Organ:
        ++b3;
        if (e.name == "Crowded Home")
          hasCrowdedHome = true;
        break;
      case quadra::EngineType::EpPiano:
        ++ep;
        break;
      case quadra::EngineType::FmSynth:
        ++fm;
        break;
      case quadra::EngineType::VaSynth:
        ++va;
        break;
      default:
        break;
      }
    }
    std::printf(
        "  sounds catalog: %d total (multis %d, tapedeck %d, b3 %d, ep %d, "
        "fm %d, va %d)\n",
        (int)catalog.size(), multis, tape, b3, ep, fm, va);
    check(multis >= 8, "sounds catalog: factory multis present");
    check(tape > 0, "sounds catalog: Tapedeck patches present");
    check(b3 > 0 && hasCrowdedHome,
          "sounds catalog: B3 presets present incl Crowded Home");
    check(ep > 0, "sounds catalog: E-Piano presets present");
    check(fm >= 558, "sounds catalog: Poloshirt FM presets present (558+)");
    check(va >= 97, "sounds catalog: Hairspray VA presets present (97+)");

    // Filtering through the tab's own filter logic.
    quadra::ui::QuadraMultiSoundsTab tab(*proc, [](int) {});
    check(tab.getTotalCount() == (int)catalog.size(),
          "sounds tab: loads the full catalog");
    tab.setSize(1280, 860);
    const int all = tab.getFilteredCount();
    check(all == (int)catalog.size(), "sounds tab: no filter shows everything");

    tab.setSearchText("Crowded Home");
    check(tab.getFilteredCount() >= 1 && tab.getFilteredCount() < all,
          "sounds tab: search narrows results");
    tab.setSearchText("");
    check(tab.getFilteredCount() == all, "sounds tab: clearing search restores");

    tab.setCategoryFilter(2); // "Organs"
    const int organs = tab.getFilteredCount();
    check(organs > 0 && organs < all,
          "sounds tab: category filter narrows results");
    tab.setCategoryFilter(-1);

    tab.setEngineFilter(2); // B3 Organ
    check(tab.getFilteredCount() == b3,
          "sounds tab: engine filter matches the B3 catalog count");
    tab.setEngineFilter(-1);

    tab.setUserOnly(true);
    int userCount = 0;
    for (const auto &e : catalog)
      if (e.isUser)
        ++userCount;
    check(tab.getFilteredCount() == userCount,
          "sounds tab: User Only filter matches user entry count");
    tab.setUserOnly(false);

    tab.setSearchText("zzz-no-such-sound-zzz");
    check(tab.getFilteredCount() == 0, "sounds tab: empty state on no matches");
    tab.setSearchText("");

    // loadEntry: B3 preset into slot 1, EP preset into slot 2, each switching
    // the slot's engine automatically and rendering non-silent audio.
    proc->applyInitMultiDefaults();
    flushAll(*proc);
    const quadra::QuadraSoundEntry *b3Entry = nullptr;
    const quadra::QuadraSoundEntry *epEntry = nullptr;
    const quadra::QuadraSoundEntry *gospelEntry = nullptr;
    for (const auto &e : catalog) {
      if (b3Entry == nullptr && !e.isMulti && !e.isUser &&
          e.engine == quadra::EngineType::B3Organ &&
          e.name == "Crowded Home")
        b3Entry = &e;
      if (epEntry == nullptr && !e.isMulti && !e.isUser &&
          e.engine == quadra::EngineType::EpPiano)
        epEntry = &e;
      if (gospelEntry == nullptr && e.isMulti &&
          e.name == "Gospel Split - B3 + EP")
        gospelEntry = &e;
    }
    check(b3Entry != nullptr && epEntry != nullptr && gospelEntry != nullptr,
          "sounds catalog: loadable B3, EP and multi entries found");
    if (b3Entry != nullptr && epEntry != nullptr) {
      check(quadra::QuadraSoundCatalog::loadEntry(*proc, 0, *b3Entry),
            "sounds load: B3 preset loads into slot 1");
      check(proc->getSlotEngine(0) == quadra::EngineType::B3Organ &&
                proc->getRack().getB3Engine(0).getCurrentPresetName() ==
                    "Crowded Home",
            "sounds load: slot 1 switched to B3 with Crowded Home applied");
      check(quadra::QuadraSoundCatalog::loadEntry(*proc, 1, *epEntry),
            "sounds load: EP preset loads into slot 2");
      check(proc->getSlotEngine(1) == quadra::EngineType::EpPiano &&
                proc->getRack().getEpEngine(1).getCurrentPresetName() ==
                    epEntry->name,
            "sounds load: slot 2 switched to EP with the preset applied");

      renderBlocks(*proc, 1); // sync engine switches into the routing atomics
      const auto audio = renderBlocks(*proc, 20, [](int block, juce::MidiBuffer &m) {
        if (block == 0) {
          noteOn(m, 1, 60);
          noteOn(m, 1, 64);
        }
        if (block == 10) {
          noteOff(m, 1, 60);
          noteOff(m, 1, 64);
        }
      });
      check(audio.peak() > 1.0e-4f && audio.nonFinite == 0,
            "sounds load: loaded engines render non-silent finite audio");
      check(proc->getSlotPeak(0) > 1.0e-4f && proc->getSlotPeak(1) > 1.0e-4f,
            "sounds load: both target slots sound simultaneously");
    }

    // Multi entries apply through QuadraMultiPreset.
    if (gospelEntry != nullptr) {
      check(quadra::QuadraSoundCatalog::loadEntry(*proc, 0, *gospelEntry),
            "sounds load: multi entry applies");
      check(proc->getMultiName() == "Gospel Split - B3 + EP" &&
                proc->getSlotEngine(0) == quadra::EngineType::B3Organ &&
                proc->getSlotEngine(1) == quadra::EngineType::EpPiano,
            "sounds load: multi restores name and slot engines");
    }

    // UI: instantiates, resizes and paints at both design sizes, and
    // survives a live language switch.
    auto paintTab = [&tab]() {
      juce::Image canvas(juce::Image::ARGB, tab.getWidth(), tab.getHeight(),
                         true);
      juce::Graphics g(canvas);
      tab.paintEntireComponent(g, true);
    };
    tab.setSize(1280, 860);
    paintTab();
    tab.setSize(980, 640);
    paintTab();
    check(tab.getWidth() == 980 && tab.getHeight() == 640,
          "sounds tab: paints cleanly at 980x640");
    tab.setSize(1280, 860);
    paintTab();

    tab.setTargetSlot(2);
    check(tab.getTargetSlot() == 2, "sounds tab: target slot selects");
    tab.setTargetSlot(0);

    const bool esOk = Fanfare::I18n::getInstance().setLanguage("es", false);
    quadra::i18n::applyQuadraLanguageOverlay();
    tab.refreshLabels();
    paintTab();
    check(esOk && TR_ID("quadra:sounds.load", "Load") != "Load" &&
              TR_ID("quadra:multi.sounds", "SOUNDS") != "SOUNDS",
          "sounds tab: strings translate in Spanish");
    Fanfare::I18n::getInstance().setLanguage("en", false);
    quadra::i18n::applyQuadraLanguageOverlay();
    tab.refreshLabels();
    paintTab();
    check(TR_ID("quadra:sounds.load", "Load") == "Load",
          "sounds tab: survives live language switch back to English");

    proc->applyInitMultiDefaults();
    flushAll(*proc);
  }

  // --- Editor: slot bar, 4-slot switching, popover, sizes, live i18n --------
  {
    const auto savedLang = Fanfare::I18n::getInstance().getLanguage();
    quadra::i18n::ensureInitialised();

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc->createEditorIfNeeded());
    check(editor != nullptr, "editor instantiates (4-slot multi workstation)");
    if (editor != nullptr) {
      auto *quadraEditor = dynamic_cast<QuadraPluginEditor *>(editor.get());
      check(quadraEditor != nullptr, "editor is the Quadra multi-slot editor");

      auto paintEditor = [&editor]() {
        juce::Image canvas(juce::Image::ARGB, editor->getWidth(),
                           editor->getHeight(), true);
        juce::Graphics g(canvas);
        editor->paintEntireComponent(g, true);
      };

      editor->setSize(1280, 860);
      paintEditor();
      check(editor->getWidth() == 1280 && editor->getHeight() == 860,
            "editor lays out at its design size");

      if (quadraEditor != nullptr) {
        // Opens directly into the MULTI workstation on its SOUNDS tab, with
        // the [MULTI] tab highlighted in the slot bar.
        check(quadraEditor->isMultiWorkspaceActive() &&
                  quadraEditor->getMultiView() != nullptr &&
                  quadraEditor->getMultiView()->getActiveTabIndex() ==
                      quadra::ui::QuadraMultiView::kSoundsTab &&
                  quadraEditor->getSlotBar().getActiveView() ==
                      quadra::ui::QuadraSlotBar::kMultiViewIndex,
              "editor opens directly into the MULTI workspace (SOUNDS tab)");
        paintEditor();

        // Explicitly selecting a slot still mounts its boutique faceplate.
        quadraEditor->setMultiWorkspaceActive(false);
        proc->setSelectedSlot(0);
        quadraEditor->syncMountedView();

        // Phase 2 acceptance: switch across all 4 slots and paint each.
        bool slotsOk = true;
        for (int s = 0; s < quadra::kNumSlots; ++s) {
          proc->setSelectedSlot(s);
          quadraEditor->syncMountedView();
          slotsOk = slotsOk && (quadraEditor->getMountedSlot() == s);
          paintEditor();
        }
        check(slotsOk, "editor switches across all 4 slots");

        // Mount the Empty launcher + all 5 live engine faceplates on Slot 1.
        const quadra::EngineType engines[6] = {
            quadra::EngineType::Empty,   quadra::EngineType::SoundFont,
            quadra::EngineType::B3Organ, quadra::EngineType::EpPiano,
            quadra::EngineType::FmSynth, quadra::EngineType::VaSynth};
        bool enginesOk = true;
        for (const auto eng : engines) {
          proc->setSelectedSlot(0);
          proc->setSlotEngine(0, eng);
          quadraEditor->syncMountedView();
          enginesOk = enginesOk && (quadraEditor->getMountedEngine() == eng);
          paintEditor();
        }
        check(enginesOk,
              "editor mounts the Empty launcher and all 5 engine faceplates");

        // Compact design size.
        editor->setSize(980, 640);
        paintEditor();
        check(editor->getWidth() == 980 && editor->getHeight() == 640,
              "editor paints cleanly at 980x640");
        editor->setSize(1280, 860);
        paintEditor();

        // Phase 4B: MULTI workspace (SOUNDS / MIXER / FX / STACK) mounts,
        // switches tabs and targets, and paints at both design sizes.
        quadraEditor->setMultiWorkspaceActive(true);
        auto *multiView = quadraEditor->getMultiView();
        check(multiView != nullptr, "MULTI workspace mounts");
        if (multiView != nullptr) {
          paintEditor();
          // A freshly mounted MULTI workspace defaults to the SOUNDS tab.
          check(multiView->getActiveTabIndex() ==
                    quadra::ui::QuadraMultiView::kSoundsTab,
                "MULTI workspace defaults to the SOUNDS tab");
          bool tabsOk = true;
          for (int t = 0; t < quadra::ui::QuadraMultiView::kNumTabs; ++t) {
            multiView->setActiveTabIndex(t);
            tabsOk = tabsOk && (multiView->getActiveTabIndex() == t);
            paintEditor();
          }
          check(tabsOk, "MULTI workspace switches SOUNDS/MIXER/FX/STACK tabs");

          // FX tab: cycle AUX 1..3 + MASTER targets.
          multiView->setActiveTabIndex(quadra::ui::QuadraMultiView::kFxTab);
          auto *fxTab = dynamic_cast<quadra::ui::QuadraMultiFxTab *>(
              multiView->getActiveTabComponent());
          bool fxOk = fxTab != nullptr;
          if (fxTab != nullptr) {
            for (int target = 0; target < 4; ++target) {
              fxTab->setTargetIndex(target);
              fxOk = fxOk && (fxTab->getTargetIndex() == target);
              paintEditor();
            }
          }
          check(fxOk, "FX tab cycles AUX 1/2/3 + MASTER targets");

          editor->setSize(980, 640);
          for (int t = 0; t < quadra::ui::QuadraMultiView::kNumTabs; ++t) {
            multiView->setActiveTabIndex(t);
            paintEditor();
          }
          check(editor->getWidth() == 980 && editor->getHeight() == 640,
                "MULTI workspace paints cleanly at 980x640");
          editor->setSize(1280, 860);
          multiView->setActiveTabIndex(quadra::ui::QuadraMultiView::kMixerTab);
          paintEditor();

          // Back to a slot faceplate.
          quadraEditor->setMultiWorkspaceActive(false);
          proc->setSelectedSlot(0);
          quadraEditor->syncMountedView();
          paintEditor();
          check(quadraEditor->getMultiView() == nullptr &&
                    quadraEditor->getMountedSlot() == 0,
                "MULTI workspace unmounts back to the slot faceplate");
        }

        // Verify 3-step onboarding overlay (Language -> Audio/MIDI -> Sounds).
        quadraEditor->showOnboarding();
        auto *ob = quadraEditor->getOnboardingOverlay();
        bool obOk = (ob != nullptr);
        if (ob != nullptr) {
          for (int s = 0; s < 3; ++s) {
            ob->setStep(static_cast<QuadraOnboardingOverlay::Step>(s));
            paintEditor();
          }
        }
        quadraEditor->dismissOnboarding();
        check(obOk && quadraEditor->getOnboardingOverlay() == nullptr,
              "3-step onboarding overlay paints cleanly and dismisses");

        // Verify 7-stop guided walkthrough overlay switches engines & paints.
        quadraEditor->showWalkthrough();
        auto *wt = quadraEditor->getWalkthroughOverlay();
        bool wtOk = (wt != nullptr && wt->getStopCount() == 7);
        if (wt != nullptr) {
          for (int s = 0; s < wt->getStopCount(); ++s) {
            wt->goToStop(s);
            quadraEditor->syncMountedView();
            paintEditor();
          }
        }
        quadraEditor->dismissWalkthrough();
        check(wtOk && quadraEditor->getWalkthroughOverlay() == nullptr,
              "7-stop guided walkthrough paints all stops and dismisses");

        // Live i18n switch en -> es -> ja -> en, driving the same rebuild
        // path the i18n change listener invokes.
        const bool esOk = Fanfare::I18n::getInstance().setLanguage("es", false);
        quadra::i18n::applyQuadraLanguageOverlay();
        quadraEditor->refreshForLanguageChange();
        check(esOk && Fanfare::I18n::getInstance().getLoadedIdCount() > 100,
              "bundled Spanish i18n catalog loads");
        const auto esLoadBtn = TR_ID("button:18f7daa3", "Load .SF2 / .SFZ...");
        check(esLoadBtn.isNotEmpty() && esLoadBtn != "Load .SF2 / .SFZ...",
              "Quadra UI string translates in Spanish");
        const auto esRoutingTitle =
            TR_ID("quadra:routing.title", "Slot Routing");
        check(esRoutingTitle.isNotEmpty() && esRoutingTitle != "Slot Routing",
              "Quadra overlay quadra:* string translates in Spanish");
        const auto esFooterSetup = TR_ID("plugin:footer_setup", "Setup");
        check(esFooterSetup.isNotEmpty() && esFooterSetup != "Setup",
              "Quadra overlay plugin:* string translates in Spanish");
        paintEditor();

        const bool jaOk = Fanfare::I18n::getInstance().setLanguage("ja", false);
        quadra::i18n::applyQuadraLanguageOverlay();
        quadraEditor->refreshForLanguageChange();
        check(jaOk && Fanfare::I18n::getInstance().isCjkActive(),
              "bundled Japanese i18n catalog loads with CJK mode active");
        const auto jaViewMulti = TR_ID("quadra:view.multi", "MULTI");
        check(jaViewMulti.isNotEmpty() && jaViewMulti != "MULTI",
              "Quadra overlay string translates in Japanese");
        const auto jaRoutingTitle =
            TR_ID("quadra:routing.title", "Slot Routing");
        check(jaRoutingTitle.isNotEmpty() &&
                  jaRoutingTitle != "Slot Routing" &&
                  jaRoutingTitle != esRoutingTitle,
              "Quadra overlay string translates distinctly in Japanese");
        paintEditor();

        Fanfare::I18n::getInstance().setLanguage("en", false);
        quadraEditor->refreshForLanguageChange();
        paintEditor();
        check(true, "editor survives live i18n switch en -> es -> ja -> en");

        Fanfare::I18n::getInstance().setLanguage(
            savedLang.isNotEmpty() ? savedLang : juce::String("en"), false);
        quadra::i18n::applyQuadraLanguageOverlay();
        quadraEditor->refreshForLanguageChange();

        // Routing popover opens as a CallOutBox child of the editor and
        // paints. Checked last: the modal callback is cleaned up at shutdown.
        quadraEditor->getSlotBar().showRoutingPopover(0);
        paintEditor();
        bool popoverSeen = false;
        for (int i = 0; i < editor->getNumChildComponents(); ++i)
          if (dynamic_cast<juce::CallOutBox *>(editor->getChildComponent(i)) !=
              nullptr)
            popoverSeen = true;
        check(popoverSeen, "routing popover opens and paints");

        proc->applyInitMultiDefaults();
      }
    }
  }

  std::printf("%s (%d failure%s)\n", failures == 0 ? "PASSED" : "FAILED",
              failures, failures == 1 ? "" : "s");
  return failures == 0 ? 0 : 1;
}
