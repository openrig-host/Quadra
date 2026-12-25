#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>

#include "ChannelStripProcessor.h"
#include "MasterOutputLimiter.h"
#include "Synth/dsp/SynthEq3Band.h"

namespace quadra {

// ---------------------------------------------------------------------------
// QuadraMasterBus - master bus chain for Out A (Main):
//   3-band console EQ -> smoothed master gain -> brickwall limiter (-0.3 dBFS)
// plus one lightweight safety limiter per auxiliary output bus (Out B..D) so
// no output bus can ever clip or emit NaN/Inf.
//
// Replaces the processor's previous tanh soft ceiling. Header-only; the
// owning QuadraMultiRack is heap-allocated. Zero allocations in process.
// ---------------------------------------------------------------------------
class QuadraMasterBus {
public:
  void prepare(double sampleRateHz) {
    eq.prepare(sampleRateHz);
    masterStrip.prepare(sampleRateHz, 512);
    lastSampleRateHz = sampleRateHz;
    masterStrip.eqEnabled.store(true, std::memory_order_relaxed);
    masterStrip.gateEnabled.store(false, std::memory_order_relaxed);
    masterStrip.compEnabled.store(false, std::memory_order_relaxed);
    masterStrip.chorusEnabled.store(false, std::memory_order_relaxed);
    masterStrip.delayEnabled.store(false, std::memory_order_relaxed);
    masterStrip.reverbEnabled.store(false, std::memory_order_relaxed);
    Fanfare::MasterOutputLimiter::Config cfg; // ceiling -0.3 dBFS by default
    mainLimiter.prepare(sampleRateHz, cfg);
    for (auto& limiter : auxLimiters)
      limiter.prepare(sampleRateHz, cfg);
    smoothedGain = masterGainTarget;
  }

  void reset() {
    eq.reset();
    masterStrip.prepare(lastSampleRateHz, 512);
    mainLimiter.reset();
    for (auto& limiter : auxLimiters)
      limiter.reset();
    smoothedGain = masterGainTarget;
  }

  FanfareDSP::ChannelStripProcessor& getMasterStrip() noexcept {
    return masterStrip;
  }

  // Processes the main bus in place. targetGain is the (atomic) master gain
  // value for this block; gain is smoothed per sample to avoid zipper noise.
  Fanfare::MasterOutputLimiter::BlockPeaks processMain(float* left, float* right,
                                                       int numSamples, float targetGain) {
    masterGainTarget = targetGain;
    eq.process(left, right, numSamples, true,
               eqLowDb.load(std::memory_order_relaxed),
               eqMidDb.load(std::memory_order_relaxed),
               1000.0f,
               eqHighDb.load(std::memory_order_relaxed));

    // Live 10-band draggable Graphic EQ + real-time FFT RTA on the Master bus.
    if (numSamples > 0) {
      float* ptrs[2] = {left, right};
      juce::AudioBuffer<float> view(ptrs, 2, numSamples);
      masterStrip.processBlock(view);
    }

    if (numSamples > 0) {
      const float g0 = smoothedGain;
      const float dg = (targetGain - g0) / static_cast<float>(numSamples);
      for (int s = 0; s < numSamples; ++s) {
        const float g = g0 + dg * static_cast<float>(s);
        left[s] *= g;
        right[s] *= g;
      }
      smoothedGain = targetGain;
    }

    return mainLimiter.processStereo(left, right, numSamples);
  }

  // Safety limiter for an auxiliary output bus (busIndex 1..3 = Out B..D).
  Fanfare::MasterOutputLimiter::BlockPeaks processAuxBus(int busIndex,
                                                         float* left, float* right,
                                                         int numSamples) {
    const int idx = busIndex - 1;
    if (idx < 0 || idx >= static_cast<int>(auxLimiters.size()))
      return {};
    return auxLimiters[static_cast<size_t>(idx)].processStereo(left, right, numSamples);
  }

  float getGainReductionDb() const noexcept { return mainLimiter.getGainReductionDb(); }

  std::atomic<float> eqLowDb{0.0f};
  std::atomic<float> eqMidDb{0.0f};
  std::atomic<float> eqHighDb{0.0f};

private:
  FanfareSynth::Dsp::SynthEq3Band eq;
  FanfareDSP::ChannelStripProcessor masterStrip;
  Fanfare::MasterOutputLimiter mainLimiter;
  std::array<Fanfare::MasterOutputLimiter, 3> auxLimiters;
  float smoothedGain = 0.80f;
  float masterGainTarget = 0.80f;
  double lastSampleRateHz = 44100.0;
};

} // namespace quadra
