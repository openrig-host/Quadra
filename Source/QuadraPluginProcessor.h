#pragma once

#include <JuceHeader.h>

#include <atomic>
#include <functional>
#include <limits>
#include <memory>
#include <vector>

#include "QuadraMultiRack.h"
#include "QuadraParamSpecs.h"
#include "QuadraSlotConfig.h"
#include "RackSlot.h"

// Fanfare Quadra — 4-slot multi-instrument workstation.
//
// The plugin owns a heap-allocated QuadraMultiRack holding 4 universal
// instrument slots. Each slot independently runs any of the 5 live Fanfare
// engines (Sampler SF2/SFZ, B3 Organ, Electric Piano, Poloshirt FM,
// Hairspray VA) or stays Empty, with lock-free per-slot MIDI routing
// (channel filter, key split, transpose, sustain gate), solo/mute,
// constant-power pan and stuck-note prevention.
//
// All DSP and UI code comes from the live Fanfare headers via
// FANFARE_SOURCE_DIR; nothing is copied or forked.
//
// DAW state is a versioned JSON payload (schemaVersion 2) inside the XML
// state wrapper; v1 single-instrument projects migrate into Slot 1.
class QuadraPluginProcessor : public juce::AudioProcessor,
                              public juce::ChangeBroadcaster {
public:
  QuadraPluginProcessor();
  ~QuadraPluginProcessor() override;

  // --- AudioProcessor -------------------------------------------------------
  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override;
  void reset() override;
  void processBlock(juce::AudioBuffer<float> &, juce::MidiBuffer &) override;
  bool isBusesLayoutSupported(
      const BusesLayout &layouts) const override;

  juce::AudioProcessorEditor *createEditor() override;
  bool hasEditor() const override { return true; }

  const juce::String getName() const override { return "Quadra"; }
  bool acceptsMidi() const override { return true; }
  bool producesMidi() const override { return false; }
  bool isMidiEffect() const override { return false; }
  double getTailLengthSeconds() const override { return 8.0; }

  int getNumPrograms() override { return 1; }
  int getCurrentProgram() override { return 0; }
  void setCurrentProgram(int) override {}
  const juce::String getProgramName(int) override { return {}; }
  void changeProgramName(int, const juce::String &) override {}

  void getStateInformation(juce::MemoryBlock &destData) override;
  void setStateInformation(const void *data, int sizeInBytes) override;

  // --- Multi preset support (QuadraMultiPreset) -----------------------------
  // Captures the current 4-slot performance as a schema-v2 multi payload
  // (the same JSON stored in DAW state and .quadra.json preset files).
  juce::var captureMultiState();
  // Applies a schema-v2 multi payload (factory multi or preset file).
  bool applyMultiPresetState(const juce::var &multi);

  // --- Multi-slot access (editor, presets, tests) ---------------------------
  QuadraMultiRack &getRack() noexcept { return *rack; }
  RackSlot &getSlot(int index) noexcept { return rack->getSlot(index); }
  quadra::SlotRouting &getSlotRouting(int index) noexcept {
    return rack->getRouting(index);
  }
  quadra::EngineType getSlotEngine(int index) const noexcept {
    return rack->getEngine(index);
  }
  float getSlotPeak(int index) const noexcept { return rack->getSlotPeak(index); }
  int getHeldNoteCount(int index) const noexcept {
    return rack->getHeldNoteCount(index);
  }

  int getSelectedSlot() const noexcept {
    return selectedSlot.load(std::memory_order_acquire);
  }
  void setSelectedSlot(int index);
  void setSlotEngine(int index, quadra::EngineType engine);

  // UI routing setters. Param-backed fields go through APVTS so the host
  // sees them; key range and sustain live only in the routing atomics.
  bool setSlotParamValue(int slot, const juce::String &field, float value);
  void setSlotKeyRange(int slot, int low, int high);
  void setSlotSustainEnabled(int slot, bool enabled);
  void setSlotModWheelEnabled(int slot, bool enabled);
  void setSlotCcEnabled(int slot, bool enabled);

  // Master output meter (post limiter) and last raw input note-on, polled
  // by the slot bar / routing popover timers on the message thread.
  float getMasterPeakL() const noexcept { return rack->getMasterPeakL(); }
  float getMasterPeakR() const noexcept { return rack->getMasterPeakR(); }
  float getMasterGainReductionDb() const noexcept {
    return rack->getMasterGainReductionDb();
  }
  int getAndClearLastInputNote() noexcept {
    return lastInputNote.exchange(-1, std::memory_order_acq_rel);
  }

  juce::String getMultiName() const { return multiName; }
  void setMultiName(const juce::String &name);

  // Sets a host parameter by ID from a real (denormalised) value, notifying
  // the host. Used by the slot bar, routing popover and multi presets.
  bool setParamValue(const juce::String &id, float realValue);

  juce::AudioProcessorValueTreeState &getApvts() noexcept { return apvts; }

  // Resets every slot to the spec "Init Multi" defaults (Slot 1 Sampler,
  // Slots 2-4 Empty, Omni, full key range). Used by v1 migration and the
  // Init multi preset action.
  void applyInitMultiDefaults(bool resetMaster = true);

  // --- Legacy single-instrument API (drives Slot 1) -------------------------
  // Kept for the original tab-bar editor, walkthrough and brand mark while
  // the UI migrates to the slot bar; maps 1:1 onto Slot 1's engine.
  RackSlot &getSlot() noexcept { return rack->getSlot(0); }
  Fanfare::SoundFontProcessor &getEngine() noexcept {
    return rack->getSoundFontEngine(0);
  }
  B3OrganProcessor &getB3Organ() noexcept { return rack->getB3Engine(0); }
  EpPianoProcessor &getEpPiano() noexcept { return rack->getEpEngine(0); }
  FmSynthProcessor &getFmSynth() noexcept { return rack->getFmEngine(0); }
  FanfareSynthProcessor &getVaSynth() noexcept { return rack->getVaEngine(0); }
  quadra::Instrument getActiveInstrument() const noexcept {
    return quadra::engineTypeToInstrument(rack->getEngine(0));
  }
  void setActiveInstrument(quadra::Instrument instrument);

private:
  struct Binding {
    juce::RangedAudioParameter *param = nullptr;
    std::atomic<float> *raw = nullptr;
    std::function<void(float)> apply;
    std::function<float()> read;
    std::atomic<float> last{std::numeric_limits<float>::quiet_NaN()};
  };

  void bindParameters();
  void syncParameters();
  void pullEngineChangesToParameters();
  void invalidateParameterCache();
  void captureParameterCache();
  void updateTempoSync();
  float computeSyncedDelaySec() const;
  void restoreV2State(const juce::var &multi);
  void migrateV1State(const juce::ValueTree &tree);

  // Heap-allocated so QuadraPluginProcessor stays small (~few hundred bytes)
  // even though the rack embeds 4 full live engine suites (~4.4 MB) plus
  // the Phase 4 aux FX racks and master bus (~11 MB).
  std::unique_ptr<QuadraMultiRack> rack;

  juce::AudioProcessorValueTreeState apvts;
  std::vector<std::unique_ptr<Binding>> bindings;

  std::atomic<float> masterGain{0.80f};
  std::atomic<int> selectedSlot{0};
  std::atomic<int> lastInputNote{-1};
  juce::String multiName = "Init: Tapedeck"; // message-thread only

  double currentSampleRate = 44100.0;
  int preparedMaxBlock = 8192;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(QuadraPluginProcessor)
};
