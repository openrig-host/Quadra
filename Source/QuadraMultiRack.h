#pragma once

#include <JuceHeader.h>

#include <array>
#include <bitset>
#include <memory>

#include "QuadraSlotConfig.h"
#include "QuadraFxRack.h"
#include "QuadraMasterBus.h"
#include "RackSlot.h"

// QuadraMultiRack — the 4-slot multi-instrument audio engine.
//
// Owns kNumSlots heap-allocated RackSlots (each ~1.09 MB, never by value).
// Every slot renders the live Fanfare engine selected by its SlotRouting
// (chain index 0 of its RackSlot) through lock-free per-slot MIDI routing:
// channel filter, key split, transpose, sustain gate, solo/mute, with
// stuck-note prevention (held-note bitsets + transposed-note map) and
// constant-power pan mixing.
//
// Phase 4 additions:
// - Multi-out: each slot sums into its selected output bus (Out A..D) with
//   graceful fallback to Out A when the host disabled that bus.
// - 3 modular Aux FX racks (heap-allocated, ~3.5 MB each) fed by post-fader
//   per-slot aux sends; each rack returns into its own output bus.
// - Master bus on Out A: 3-band EQ -> smoothed master gain -> brickwall
//   limiter, plus a safety limiter on every enabled aux output bus.
//
// Real-time contract: processBlock() performs zero heap allocations and
// takes zero locks. All scratch buffers, per-slot MidiBuffers, aux scratch
// and note tracking state are pre-allocated in prepare().
//
// The rack is heap-allocated by QuadraPluginProcessor so the processor
// itself stays small.

// One output bus as seen by the rack for the current processBlock call.
// Filled by QuadraPluginProcessor from getBusBuffer(); disabled or
// non-stereo buses are marked enabled=false so slots fall back to Out A.
struct QuadraBusView {
  float *channels[8] = {};
  int numChannels = 0;
  int numSamples = 0;
  bool enabled = false;
};

class QuadraMultiRack {
public:
  QuadraMultiRack();
  ~QuadraMultiRack() = default;

  void prepare(double sampleRate, int maxBlockSize);
  void reset();

  // buses[0] is Out A (Main); buses[1..3] are Out B..D. syncedDelaySec > 0
  // forces tempo-synced delay time in sync'd delay modules (host quarter
  // note in seconds); pass <= 0 when no host BPM is available.
  // masterGainTarget is the smoothed-towards master gain for this block.
  void processBlock(QuadraBusView buses[4],
                    const juce::MidiBuffer &midiMessages,
                    float syncedDelaySec, float masterGainTarget);

  // --- Slot access (message thread + audio thread safe) ---------------------
  RackSlot &getSlot(int index) noexcept { return *slots[wrapIndex(index)]; }
  quadra::SlotRouting &getRouting(int index) noexcept {
    return routing[wrapIndex(index)];
  }
  const quadra::SlotRouting &getRouting(int index) const noexcept {
    return routing[wrapIndex(index)];
  }
  quadra::EngineType getEngine(int index) const noexcept {
    return quadra::clampEngineType(
        routing[wrapIndex(index)].engine.load(std::memory_order_acquire));
  }
  float getSlotPeak(int index) const noexcept {
    return slotPeak[wrapIndex(index)].load(std::memory_order_relaxed);
  }

  // --- Aux FX racks + master bus (Phase 4) ----------------------------------
  quadra::QuadraFxRack &getFxRack(int index) noexcept {
    return *fxRacks[wrapRackIndex(index)];
  }
  const quadra::QuadraFxRack &getFxRack(int index) const noexcept {
    return *fxRacks[wrapRackIndex(index)];
  }
  quadra::QuadraMasterBus &getMasterBus() noexcept { return *masterBus; }
  const quadra::QuadraMasterBus &getMasterBus() const noexcept {
    return *masterBus;
  }

  // Applies the factory default chain to each aux rack (Aux 1 = 80s Juno
  // Chorus, Aux 2 = Tempo Ping-Pong Echo, Aux 3 = Studio Hall Reverb).
  // Message thread only; called once from the processor constructor.
  void applyDefaultAuxChains();

  float getMasterPeakL() const noexcept {
    return masterPeakL.load(std::memory_order_relaxed);
  }
  float getMasterPeakR() const noexcept {
    return masterPeakR.load(std::memory_order_relaxed);
  }
  float getMasterGainReductionDb() const noexcept {
    return masterBus->getGainReductionDb();
  }

  // Live engine accessors (chain index 0 of each slot's RackSlot).
  Fanfare::SoundFontProcessor &getSoundFontEngine(int index) noexcept {
    return slots[wrapIndex(index)]->getSoundFont(0);
  }
  B3OrganProcessor &getB3Engine(int index) noexcept {
    return slots[wrapIndex(index)]->getB3Organ(0);
  }
  EpPianoProcessor &getEpEngine(int index) noexcept {
    return slots[wrapIndex(index)]->getEpPiano(0);
  }
  FmSynthProcessor &getFmEngine(int index) noexcept {
    return slots[wrapIndex(index)]->getFmSynth(0);
  }
  FanfareSynthProcessor &getVaEngine(int index) noexcept {
    return slots[wrapIndex(index)]->getSynth(0);
  }

  // State of the slot's currently assigned engine (message thread).
  juce::var getEngineState(int index) const;
  void applyEngineState(int index, quadra::EngineType engine,
                        const juce::var &state);

  // Test/diagnostic hook: number of input notes currently held open by the
  // router for a slot. Must read 0 after every note-off, even when routing
  // changed while the key was down.
  int getHeldNoteCount(int index) const noexcept {
    return static_cast<int>(heldInputNotes[wrapIndex(index)].count());
  }

private:
  static constexpr int wrapIndex(int index) noexcept {
    return index >= 0 && index < quadra::kNumSlots ? index : 0;
  }
  static constexpr int wrapRackIndex(int index) noexcept {
    return index >= 0 && index < quadra::kNumAuxRacks ? index : 0;
  }
  static bool busUsable(const QuadraBusView &view) noexcept {
    return view.enabled && view.numChannels >= 2 &&
           view.channels[0] != nullptr && view.channels[1] != nullptr;
  }

  void processSlotChunk(int slot, QuadraBusView buses[4], int offset, int n,
                        bool anySolo, float *auxL[3], float *auxR[3]);
  void routeMidiForSlot(int slot, const juce::MidiBuffer &chunkMidi,
                        juce::MidiBuffer &out, bool audible);
  void flushHeldNotes(int slot, juce::MidiBuffer &out);
  void clearHeldNotes(int slot) noexcept;
  void resetEngine(int slot, quadra::EngineType engine);
  bool isEngineEnabled(int slot, quadra::EngineType engine) const noexcept;
  void processEngineChunk(int slot, quadra::EngineType engine,
                          juce::AudioBuffer<float> &view,
                          juce::MidiBuffer &midi);

  // Heap-allocated: each RackSlot embeds the full live engine suite (~1.09 MB).
  std::array<std::unique_ptr<RackSlot>, quadra::kNumSlots> slots;

  // Heap-allocated: each aux rack pre-allocates ~3.5 MB of module DSP.
  std::array<std::unique_ptr<quadra::QuadraFxRack>, quadra::kNumAuxRacks>
      fxRacks;
  std::unique_ptr<quadra::QuadraMasterBus> masterBus;

  std::array<quadra::SlotRouting, quadra::kNumSlots> routing;
  std::array<std::atomic<float>, quadra::kNumSlots> slotPeak;
  std::atomic<float> masterPeakL{0.0f};
  std::atomic<float> masterPeakR{0.0f};

  // Audio-thread-only state (no atomics needed: touched only in processBlock
  // and prepare/reset, which never run concurrently with processBlock).
  std::array<quadra::EngineType, quadra::kNumSlots> lastRenderedEngine;
  std::array<bool, quadra::kNumSlots> wasAudible;
  std::array<std::bitset<128>, quadra::kNumSlots> heldInputNotes;
  std::array<std::array<juce::uint8, 128>, quadra::kNumSlots> transposedNoteMap;
  std::array<std::array<juce::uint8, 128>, quadra::kNumSlots> heldChannelMap;
  std::array<bool, quadra::kNumSlots> sustainPedalDown;
  std::array<juce::uint8, quadra::kNumSlots> sustainChannel;
  std::array<bool, quadra::kNumSlots> lastSustainEnabled;
  std::array<int, quadra::kNumSlots> tailBlocks;
  std::array<float, quadra::kNumSlots> smoothedLevel;

  // Pre-allocated audio-thread scratch (prepare()).
  juce::AudioBuffer<float> slotScratch;
  std::array<juce::AudioBuffer<float>, quadra::kNumAuxRacks> auxBusScratch;
  std::array<juce::MidiBuffer, quadra::kNumSlots> slotMidi;
  juce::MidiBuffer chunkMidi;

  double currentSampleRate = 44100.0;
  int preparedMaxBlock = 8192;

  // Blocks a muted/solo-excluded slot keeps rendering after its audible
  // transition so the engine consumes the flushed note-offs and its release
  // tail progresses before we drop to zero CPU.
  static constexpr int kReleaseTailBlocks = 8;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(QuadraMultiRack)
};
