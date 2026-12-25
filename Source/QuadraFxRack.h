#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <cmath>

#include "QuadraSlotConfig.h"
#include "Synth/dsp/SynthEq3Band.h"
#include "Synth/dsp/JunoChorus.h"
#include "Synth/dsp/PingPongDelay.h"
#include "LushReverb.h"

namespace quadra {

// ---------------------------------------------------------------------------
// QuadraBusComp - clean stereo-linked glue compressor (BusComp FX module).
// Header-only; all state lives in the instance (pre-allocated by the rack).
//   p0 = amount   0..1   (0 = bypassed; maps to threshold -48..-6 dBFS)
//   p1 = ratio    0..1   (maps to 1.5:1 .. 8:1)
//   p2 = makeup   0..12 dB
// ---------------------------------------------------------------------------
class QuadraBusComp {
public:
  void prepare(double newSampleRate) noexcept {
    sampleRate = newSampleRate > 1000.0 ? newSampleRate : 44100.0;
    reset();
  }

  void reset() noexcept {
    envelope = 0.0f;
    smoothedGain = 1.0f;
  }

  void process(float* left, float* right, int numSamples,
               float amount, float ratioNorm, float makeupDb) noexcept {
    if (amount <= 0.001f || numSamples <= 0)
      return;

    // Higher amount lowers the threshold (-6 dBFS -> -42 dBFS) for deeper compression.
    const float thresholdDb = -6.0f - 36.0f * juce::jlimit(0.0f, 1.0f, amount);
    const float thresholdLin = juce::Decibels::decibelsToGain(thresholdDb, -100.0f);
    const float ratio = 1.5f + 6.5f * juce::jlimit(0.0f, 1.0f, ratioNorm);
    const float makeupLin = juce::Decibels::decibelsToGain(juce::jlimit(0.0f, 12.0f, makeupDb));
    const float attackCoeff = std::exp(-1.0f / (0.010f * static_cast<float>(sampleRate)));
    const float releaseCoeff = std::exp(-1.0f / (0.150f * static_cast<float>(sampleRate)));

    for (int s = 0; s < numSamples; ++s) {
      const float peak = juce::jmax(std::fabs(left[s]), std::fabs(right[s]));
      const float coeff = (peak > envelope) ? attackCoeff : releaseCoeff;
      envelope = coeff * envelope + (1.0f - coeff) * peak;

      float targetGain = 1.0f;
      if (envelope > thresholdLin && envelope > 1.0e-9f) {
        const float overDb = juce::Decibels::gainToDecibels(envelope, -100.0f) - thresholdDb;
        if (overDb > 0.0f)
          targetGain = juce::Decibels::decibelsToGain(-overDb * (1.0f - 1.0f / ratio), -100.0f);
      }

      // Smooth gain changes: fast down (attack), slow up (release).
      const float gCoeff = (targetGain < smoothedGain) ? 0.35f : 0.002f;
      smoothedGain += (targetGain - smoothedGain) * gCoeff;

      const float g = smoothedGain * makeupLin;
      left[s] *= g;
      right[s] *= g;
    }
  }

private:
  double sampleRate = 44100.0;
  float envelope = 0.0f;
  float smoothedGain = 1.0f;
};

// ---------------------------------------------------------------------------
// QuadraTubeDrive - warm 2x-oversampled soft-knee triode/tape saturation.
// Header-only.
//   p0 = drive 0..1, p1 = tone 0..1 (post lowpass 2 kHz..18 kHz), p2 = mix 0..1
// ---------------------------------------------------------------------------
class QuadraTubeDrive {
public:
  void prepare(double newSampleRate) noexcept {
    sampleRate = newSampleRate > 1000.0 ? newSampleRate : 44100.0;
    reset();
  }

  void reset() noexcept {
    lpL = 0.0f;
    lpR = 0.0f;
    prevL = 0.0f;
    prevR = 0.0f;
  }

  void process(float* left, float* right, int numSamples,
               float drive, float tone, float mix) noexcept {
    mix = juce::jlimit(0.0f, 1.0f, mix);
    drive = juce::jlimit(0.0f, 1.0f, drive);
    if (numSamples <= 0 || (mix <= 0.001f && drive <= 0.001f))
      return;

    // Normalised soft clipper: y = tanh(k x) / tanh(k) keeps small signals ~unity.
    const float k = 1.0f + 15.0f * drive * drive;
    const float norm = 1.0f / std::tanh(k);
    const float cutoffHz = 2000.0f + 16000.0f * juce::jlimit(0.0f, 1.0f, tone);
    const float lpCoeff = std::exp(-2.0f * juce::MathConstants<float>::pi * cutoffHz /
                                   static_cast<float>(sampleRate));
    const float dryGain = 1.0f - mix;

    for (int s = 0; s < numSamples; ++s) {
      const float inL = left[s];
      const float inR = right[s];
      // 2x oversample via linear midpoint, saturate both sub-samples, decimate.
      const float midL = 0.5f * (inL + prevL);
      const float midR = 0.5f * (inR + prevR);
      prevL = inL;
      prevR = inR;
      float wetL = 0.5f * (sat(inL, k, norm) + sat(midL, k, norm));
      float wetR = 0.5f * (sat(inR, k, norm) + sat(midR, k, norm));
      // Tone: one-pole lowpass on the saturated signal.
      lpL = lpCoeff * lpL + (1.0f - lpCoeff) * wetL;
      lpR = lpCoeff * lpR + (1.0f - lpCoeff) * wetR;
      left[s] = dryGain * inL + mix * lpL;
      right[s] = dryGain * inR + mix * lpR;
    }
  }

private:
  static float sat(float x, float k, float norm) noexcept {
    return std::tanh(k * x) * norm;
  }

  double sampleRate = 44100.0;
  float lpL = 0.0f, lpR = 0.0f;
  float prevL = 0.0f, prevR = 0.0f;
};

// ---------------------------------------------------------------------------
// FxModuleSlot - one serial module position inside an Aux FX rack.
// All DSP objects are members (pre-allocated); processBlock never allocates.
// Parameter meaning depends on the active module type:
//   Eq3Band:      p0 = low dB, p1 = mid dB, p2 = high dB        (-12..+12)
//   JunoChorus:   p0 = mix 0..1, p1 = rate 0..1, p2 = depth 0..1
//   PingPongDelay:p0 = mix 0..1, p1 = time ms 40..1000,
//                 p2 = feedback 0..0.85, p3 = tempo sync 0/1
//   LushReverb:   p0 = mix 0..1, p1 = size 0..1, p2 = damping 0..1
//   BusComp:      p0 = amount 0..1, p1 = ratio 0..1, p2 = makeup 0..12 dB
//   TubeDrive:    p0 = drive 0..1, p1 = tone 0..1, p2 = mix 0..1
// ---------------------------------------------------------------------------
struct FxModuleSlot {
  std::atomic<int> type{static_cast<int>(FxModuleType::Empty)};
  std::atomic<bool> bypass{false};
  std::atomic<float> p0{0.0f};
  std::atomic<float> p1{0.0f};
  std::atomic<float> p2{0.0f};
  std::atomic<float> p3{0.0f};

  FanfareSynth::Dsp::SynthEq3Band eq;
  FanfareSynth::Dsp::JunoChorus chorus;
  FanfareSynth::Dsp::PingPongDelay delay;
  FanfareDSP::LushReverb reverb;
  QuadraBusComp comp;
  QuadraTubeDrive drive;
  FanfareSynth::Dsp::OnePoleSmoother chorusMixSmoother;
  FanfareSynth::Dsp::OnePoleSmoother delayMixSmoother;
};

// Sensible per-type default parameter values, applied when a module type is
// assigned from the UI or a preset load (message thread only).
inline std::array<float, 4> fxModuleDefaultParams(FxModuleType type) {
  switch (type) {
    case FxModuleType::Eq3Band:       return {0.0f, 0.0f, 0.0f, 0.0f};
    case FxModuleType::JunoChorus:    return {0.35f, 0.30f, 0.50f, 0.0f};
    case FxModuleType::PingPongDelay: return {0.30f, 375.0f, 0.32f, 1.0f};
    case FxModuleType::LushReverb:    return {0.35f, 0.62f, 0.40f, 0.0f};
    case FxModuleType::BusComp:       return {0.40f, 0.30f, 0.0f, 0.0f};
    case FxModuleType::TubeDrive:     return {0.30f, 0.60f, 0.50f, 0.0f};
    default:                          return {0.0f, 0.0f, 0.0f, 0.0f};
  }
}

// ---------------------------------------------------------------------------
// QuadraFxRack - ONE modular aux FX rack: 4 serial module slots plus
// rack-level bypass / return level / output bus routing.
// Heap-allocate: each rack owns ~3.5 MB of pre-allocated DSP buffers.
// ---------------------------------------------------------------------------
class QuadraFxRack {
public:
  QuadraFxRack() = default;

  void prepare(double sampleRateHz, int maxBlockSize) {
    sampleRate = sampleRateHz;
    tailBlocksMax = juce::jmax(1, static_cast<int>(3.0 * sampleRateHz /
                                                   juce::jmax(1, maxBlockSize)));
    for (auto& m : modules) {
      m.eq.prepare(sampleRateHz);
      m.chorus.prepare(sampleRateHz);
      m.delay.prepare(sampleRateHz, 0.375f);
      m.reverb.prepare(sampleRateHz);
      m.comp.prepare(sampleRateHz);
      m.drive.prepare(sampleRateHz);
      m.chorusMixSmoother.prepare(sampleRateHz, 0.05, 0.0f);
      m.delayMixSmoother.prepare(sampleRateHz, 0.05, 0.0f);
    }
    reset();
  }

  void reset() {
    for (auto& m : modules) {
      m.eq.reset();
      m.chorus.reset();
      m.delay.reset();
      m.reverb.reset();
      m.comp.reset();
      m.drive.reset();
      m.chorusMixSmoother.reset(0.0f);
      m.delayMixSmoother.reset(0.0f);
    }
    tailBlocks = 0;
    wasActive = false;
  }

  // Message-thread helper: assign a module type and load its default params.
  void setModuleType(int moduleIndex, FxModuleType newType) {
    if (moduleIndex < 0 || moduleIndex >= kFxModulesPerRack)
      return;
    auto& m = modules[static_cast<size_t>(moduleIndex)];
    m.type.store(static_cast<int>(newType), std::memory_order_release);
    const auto defaults = fxModuleDefaultParams(newType);
    m.p0.store(defaults[0], std::memory_order_release);
    m.p1.store(defaults[1], std::memory_order_release);
    m.p2.store(defaults[2], std::memory_order_release);
    m.p3.store(defaults[3], std::memory_order_release);
  }

  // Called once per audio block by the multi rack. Returns true when the rack
  // must be processed this block (sends open or tail still ringing). When the
  // rack goes idle after being active, all module state is reset once so no
  // stale tail can burst on the next activation.
  bool updateActiveState(bool anySlotSendsToThisRack) {
    if (anySlotSendsToThisRack) {
      tailBlocks = tailBlocksMax;
      wasActive = true;
      return true;
    }
    if (tailBlocks > 0) {
      --tailBlocks;
      wasActive = true;
      return true;
    }
    if (wasActive) {
      reset();
      wasActive = false;
    }
    return false;
  }

  // Refreshes the tail counter when wet input is actually present.
  void notifyInputPeak(float peak) {
    if (peak > 1.0e-5f)
      tailBlocks = tailBlocksMax;
  }

  bool isActive() const noexcept { return tailBlocks > 0 || wasActive; }

  // Processes left/right in place through the 4 serial modules.
  // syncedDelaySec > 0 forces tempo-synced delay time (host quarter note).
  void process(float* left, float* right, int numSamples, float syncedDelaySec) {
    if (bypass.load(std::memory_order_relaxed) || numSamples <= 0)
      return;

    for (auto& m : modules) {
      const FxModuleType type = clampFxModuleType(m.type.load(std::memory_order_acquire));
      if (type == FxModuleType::Empty || m.bypass.load(std::memory_order_relaxed))
        continue;

      switch (type) {
        case FxModuleType::Eq3Band:
          m.eq.process(left, right, numSamples, true,
                       m.p0.load(std::memory_order_relaxed),
                       m.p1.load(std::memory_order_relaxed),
                       1000.0f,
                       m.p2.load(std::memory_order_relaxed));
          break;

        case FxModuleType::JunoChorus: {
          const float mix = juce::jlimit(0.0f, 1.0f, m.p0.load(std::memory_order_relaxed));
          m.chorusMixSmoother.setTarget(mix);
          const float rateHz = 0.2f + 5.8f * juce::jlimit(0.0f, 1.0f, m.p1.load(std::memory_order_relaxed));
          m.chorus.process(left, right, numSamples,
                           FanfareSynth::Dsp::JunoChorus::Mode::Custom,
                           rateHz,
                           juce::jlimit(0.0f, 1.0f, m.p2.load(std::memory_order_relaxed)),
                           m.chorusMixSmoother);
          break;
        }

        case FxModuleType::PingPongDelay: {
          const float mix = juce::jlimit(0.0f, 1.0f, m.p0.load(std::memory_order_relaxed));
          m.delayMixSmoother.setTarget(mix);
          const bool sync = m.p3.load(std::memory_order_relaxed) > 0.5f;
          float timeSec = juce::jlimit(40.0f, 1000.0f, m.p1.load(std::memory_order_relaxed)) * 0.001f;
          if (sync && syncedDelaySec > 0.0f)
            timeSec = juce::jlimit(0.04f, 1.0f, syncedDelaySec);
          m.delay.process(left, right, numSamples, timeSec,
                          juce::jlimit(0.0f, 0.85f, m.p2.load(std::memory_order_relaxed)),
                          0.5f,
                          m.delayMixSmoother);
          break;
        }

        case FxModuleType::LushReverb: {
          const float mix = juce::jlimit(0.0f, 1.0f, m.p0.load(std::memory_order_relaxed));
          m.reverb.processStereo(left, right, numSamples,
                                 FanfareDSP::LushReverb::Character::Hall,
                                 juce::jlimit(0.0f, 1.0f, m.p1.load(std::memory_order_relaxed)),
                                 juce::jlimit(0.0f, 1.0f, m.p2.load(std::memory_order_relaxed)),
                                 mix,
                                 1.0f - mix);
          break;
        }

        case FxModuleType::BusComp:
          m.comp.process(left, right, numSamples,
                         m.p0.load(std::memory_order_relaxed),
                         m.p1.load(std::memory_order_relaxed),
                         m.p2.load(std::memory_order_relaxed));
          break;

        case FxModuleType::TubeDrive:
          m.drive.process(left, right, numSamples,
                          m.p0.load(std::memory_order_relaxed),
                          m.p1.load(std::memory_order_relaxed),
                          m.p2.load(std::memory_order_relaxed));
          break;

        default:
          break;
      }
    }
  }

  std::atomic<bool> bypass{false};
  std::atomic<float> returnLevel{0.85f};
  std::atomic<int> outputBus{0};
  juce::String chainName; // message thread only

  FxModuleSlot& module(int index) { return modules[static_cast<size_t>(index)]; }
  const FxModuleSlot& module(int index) const { return modules[static_cast<size_t>(index)]; }

private:
  std::array<FxModuleSlot, kFxModulesPerRack> modules;
  double sampleRate = 44100.0;
  int tailBlocks = 0;
  int tailBlocksMax = 1;
  bool wasActive = false;
};

} // namespace quadra
