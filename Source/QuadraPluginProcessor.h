#pragma once

#include <JuceHeader.h>

#include <atomic>
#include <functional>
#include <limits>
#include <memory>
#include <vector>

#include "QuadraParamSpecs.h"
#include "RackSlot.h"

// Fanfare Quadra
//
// A multi-instrument host wrapper around the live Fanfare instrument suite.
// The plugin owns one real RackSlot (the same class the app uses) and drives
// its chain slot 0 engines:
//   - Quadra SF2/SFZ (4-part SoundFontProcessor + shared FX/EQ)
//   - B3 Tonewheel Organ + Leslie 122 (B3OrganProcessor)
//   - Electric Piano (EpPianoProcessor: Rhodes / Wurlitzer)
//   - Poloshirt FM (FmSynthProcessor: 6-op FM)
//   - Hairspray VA (FanfareSynthProcessor: virtual analog)
//
// All DSP and UI code comes from the live Fanfare headers via
// FANFARE_SOURCE_DIR; nothing is copied or forked.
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

  // --- Used by the editor & tests -------------------------------------------
  RackSlot &getSlot() noexcept { return *slot; }
  Fanfare::SoundFontProcessor &getEngine() noexcept {
    return slot->getSoundFont(0);
  }
  B3OrganProcessor &getB3Organ() noexcept { return slot->getB3Organ(0); }
  EpPianoProcessor &getEpPiano() noexcept { return slot->getEpPiano(0); }
  FmSynthProcessor &getFmSynth() noexcept { return slot->getFmSynth(0); }
  FanfareSynthProcessor &getVaSynth() noexcept { return slot->getSynth(0); }
  juce::AudioProcessorValueTreeState &getApvts() noexcept { return apvts; }

  quadra::Instrument getActiveInstrument() const noexcept {
    return quadra::clampInstrument(
        activeInstrument.load(std::memory_order_acquire));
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
  void pushEngineStateToParameters();
  void updateTempoSync();
  void resetInstrument(quadra::Instrument instrument);
  bool isInstrumentEnabled(quadra::Instrument instrument) const noexcept;
  void processInstrumentChunk(quadra::Instrument instrument,
                              juce::AudioBuffer<float> &view,
                              juce::MidiBuffer &midi);

  // Heap-allocated so QuadraPluginProcessor stays small (~few hundred bytes)
  // even though RackSlot embeds the full live engine suite (~1.09 MB).
  std::unique_ptr<RackSlot> slot;

  juce::AudioProcessorValueTreeState apvts;
  std::vector<std::unique_ptr<Binding>> bindings;

  std::atomic<int> activeInstrument{
      static_cast<int>(quadra::Instrument::SoundFont)};
  quadra::Instrument lastRenderedInstrument = quadra::Instrument::SoundFont;

  double currentSampleRate = 44100.0;
  int preparedMaxBlock = 8192;
  juce::MidiBuffer chunkMidi; // audio-thread scratch for block chunking

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(QuadraPluginProcessor)
};
