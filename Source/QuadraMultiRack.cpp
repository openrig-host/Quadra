#include "QuadraMultiRack.h"

#include "QuadraFxChainPreset.h"

QuadraMultiRack::QuadraMultiRack() {
  for (int i = 0; i < quadra::kNumSlots; ++i) {
    slots[static_cast<size_t>(i)] =
        std::make_unique<RackSlot>("Quadra Slot " + juce::String(i + 1));

    // Enable all five chain-0 engines out of the box so assigning an engine
    // to a slot produces sound immediately; each engine's UI power button or
    // recalled DAW state can still bypass it.
    auto &slot = *slots[static_cast<size_t>(i)];
    slot.getSoundFont(0).enabled.store(true, std::memory_order_release);
    slot.getB3Organ(0).enabled.store(true, std::memory_order_release);
    slot.getEpPiano(0).enabled.store(true, std::memory_order_release);
    slot.getFmSynth(0).enabled.store(true, std::memory_order_release);
    slot.getSynth(0).enabled.store(true, std::memory_order_release);

    // The SoundFont engine defaults to Part A only (parts B-D are "aux"
    // parts the app switches on when a sound is loaded into them). Switch
    // every part on so any loaded sound plays; recalled project state still
    // restores per-part power from engine state.
    for (int p = 0; p < 4; ++p)
      slot.getSoundFont(0).layer(p).active.store(true,
                                                 std::memory_order_release);

    lastRenderedEngine[static_cast<size_t>(i)] = quadra::EngineType::Empty;
    wasAudible[static_cast<size_t>(i)] = false;
    sustainPedalDown[static_cast<size_t>(i)] = false;
    sustainChannel[static_cast<size_t>(i)] = 1;
    lastSustainEnabled[static_cast<size_t>(i)] = true;
    tailBlocks[static_cast<size_t>(i)] = 0;
    smoothedLevel[static_cast<size_t>(i)] = 0.0f;
    slotPeak[static_cast<size_t>(i)].store(0.0f, std::memory_order_relaxed);
  }

  // Init Multi default: Slot 1 = Sampler, Slots 2-4 = Empty.
  routing[0].engine.store(static_cast<int>(quadra::EngineType::SoundFont),
                          std::memory_order_release);

  // Phase 4: heap-allocated aux FX racks (~3.5 MB of pre-allocated module
  // DSP each) and the master bus chain.
  for (int a = 0; a < quadra::kNumAuxRacks; ++a)
    fxRacks[static_cast<size_t>(a)] = std::make_unique<quadra::QuadraFxRack>();
  masterBus = std::make_unique<quadra::QuadraMasterBus>();
}

void QuadraMultiRack::prepare(double sampleRate, int maxBlockSize) {
  currentSampleRate = sampleRate;
  preparedMaxBlock = juce::jmax(1, maxBlockSize);

  for (int i = 0; i < quadra::kNumSlots; ++i) {
    auto &slot = *slots[static_cast<size_t>(i)];
    slot.getSoundFont(0).prepare(sampleRate, preparedMaxBlock);
    slot.getB3Organ(0).prepare(sampleRate, preparedMaxBlock);
    slot.getEpPiano(0).prepare(sampleRate, preparedMaxBlock);
    slot.getFmSynth(0).prepare(sampleRate, preparedMaxBlock);
    slot.getSynth(0).prepare(sampleRate, preparedMaxBlock);

    const auto idx = static_cast<size_t>(i);
    lastRenderedEngine[idx] = quadra::EngineType::Empty;
    wasAudible[idx] = false;
    heldInputNotes[idx].reset();
    sustainPedalDown[idx] = false;
    sustainChannel[idx] = 1;
    lastSustainEnabled[idx] = true;
    tailBlocks[idx] = 0;
    smoothedLevel[idx] = routing[idx].level.load(std::memory_order_relaxed);
    slotPeak[idx].store(0.0f, std::memory_order_relaxed);
  }

  slotScratch.setSize(2, preparedMaxBlock);
  slotScratch.clear();
  for (auto &buf : auxBusScratch) {
    buf.setSize(2, preparedMaxBlock);
    buf.clear();
  }
  for (auto &rack : fxRacks)
    rack->prepare(sampleRate, preparedMaxBlock);
  masterBus->prepare(sampleRate);
  masterPeakL.store(0.0f, std::memory_order_relaxed);
  masterPeakR.store(0.0f, std::memory_order_relaxed);
  for (auto &mb : slotMidi) {
    mb.clear();
    mb.ensureSize(2048);
  }
  chunkMidi.clear();
  chunkMidi.ensureSize(2048);
}

void QuadraMultiRack::reset() {
  for (int i = 0; i < quadra::kNumSlots; ++i) {
    const auto idx = static_cast<size_t>(i);
    auto &slot = *slots[idx];
    slot.getSoundFont(0).reset();
    slot.getB3Organ(0).reset();
    slot.getEpPiano(0).reset();
    slot.getFmSynth(0).reset();
    slot.getSynth(0).reset();

    lastRenderedEngine[idx] = getEngine(i);
    wasAudible[idx] = false;
    heldInputNotes[idx].reset();
    sustainPedalDown[idx] = false;
    sustainChannel[idx] = 1;
    lastSustainEnabled[idx] = true;
    tailBlocks[idx] = 0;
    smoothedLevel[idx] = 0.0f;
    slotPeak[idx].store(0.0f, std::memory_order_relaxed);
    slotMidi[idx].clear();
  }
  chunkMidi.clear();

  for (auto &rack : fxRacks)
    rack->reset();
  masterBus->reset();
  for (auto &buf : auxBusScratch)
    buf.clear();
  masterPeakL.store(0.0f, std::memory_order_relaxed);
  masterPeakR.store(0.0f, std::memory_order_relaxed);
}

void QuadraMultiRack::applyDefaultAuxChains() {
  for (int a = 0; a < quadra::kNumAuxRacks; ++a) {
    const int factoryIndex =
        quadra::preset::QuadraFxChainPreset::getDefaultFactoryIndexForRack(a);
    const auto infos = quadra::preset::QuadraFxChainPreset::listFactoryPresets();
    if (factoryIndex >= 0 && factoryIndex < infos.size())
      quadra::preset::QuadraFxChainPreset::applyPreset(
          *fxRacks[static_cast<size_t>(a)], infos[factoryIndex]);
  }
}

// ---------------------------------------------------------------------------
// Engine dispatch helpers
// ---------------------------------------------------------------------------
void QuadraMultiRack::resetEngine(int slot, quadra::EngineType engine) {
  if (engine == quadra::EngineType::Empty ||
      engine == quadra::EngineType::Count)
    return;
  auto &s = *slots[static_cast<size_t>(slot)];
  switch (engine) {
  case quadra::EngineType::SoundFont:
    s.getSoundFont(0).reset();
    break;
  case quadra::EngineType::B3Organ:
    s.getB3Organ(0).reset();
    break;
  case quadra::EngineType::EpPiano:
    s.getEpPiano(0).reset();
    break;
  case quadra::EngineType::FmSynth:
    s.getFmSynth(0).reset();
    break;
  case quadra::EngineType::VaSynth:
    s.getSynth(0).reset();
    break;
  case quadra::EngineType::Empty:
  case quadra::EngineType::Count:
    break;
  }
}

bool QuadraMultiRack::isEngineEnabled(int slot,
                                      quadra::EngineType engine) const noexcept {
  const auto &s = *slots[static_cast<size_t>(slot)];
  switch (engine) {
  case quadra::EngineType::SoundFont:
    return s.getSoundFont(0).enabled.load(std::memory_order_relaxed);
  case quadra::EngineType::B3Organ:
    return s.getB3Organ(0).enabled.load(std::memory_order_relaxed);
  case quadra::EngineType::EpPiano:
    return s.getEpPiano(0).enabled.load(std::memory_order_relaxed);
  case quadra::EngineType::FmSynth:
    return s.getFmSynth(0).enabled.load(std::memory_order_relaxed);
  case quadra::EngineType::VaSynth:
    return s.getSynth(0).enabled.load(std::memory_order_relaxed);
  case quadra::EngineType::Empty:
  case quadra::EngineType::Count:
    return false;
  }
  return false;
}

void QuadraMultiRack::processEngineChunk(int slot, quadra::EngineType engine,
                                         juce::AudioBuffer<float> &view,
                                         juce::MidiBuffer &midi) {
  auto &s = *slots[static_cast<size_t>(slot)];
  switch (engine) {
  case quadra::EngineType::SoundFont:
    s.getSoundFont(0).processBlock(view, midi);
    break;
  case quadra::EngineType::B3Organ:
    s.getB3Organ(0).processBlock(view, midi);
    break;
  case quadra::EngineType::EpPiano:
    s.getEpPiano(0).processBlock(view, midi);
    break;
  case quadra::EngineType::FmSynth:
    s.getFmSynth(0).processBlock(view, midi);
    break;
  case quadra::EngineType::VaSynth:
    s.getSynth(0).processBlock(view, midi);
    break;
  case quadra::EngineType::Empty:
  case quadra::EngineType::Count:
    break;
  }
}

juce::var QuadraMultiRack::getEngineState(int index) const {
  const auto engine = getEngine(index);
  const auto &s = *slots[wrapIndex(index)];
  switch (engine) {
  case quadra::EngineType::SoundFont:
    return s.getSoundFont(0).getState();
  case quadra::EngineType::B3Organ:
    return s.getB3Organ(0).getState();
  case quadra::EngineType::EpPiano:
    return s.getEpPiano(0).getState();
  case quadra::EngineType::FmSynth:
    return s.getFmSynth(0).getState();
  case quadra::EngineType::VaSynth:
    return s.getSynth(0).getState();
  case quadra::EngineType::Empty:
  case quadra::EngineType::Count:
    break;
  }
  return {};
}

void QuadraMultiRack::applyEngineState(int index, quadra::EngineType engine,
                                       const juce::var &state) {
  if (!state.isObject() || engine == quadra::EngineType::Empty ||
      engine == quadra::EngineType::Count)
    return;
  auto &s = *slots[wrapIndex(index)];
  switch (engine) {
  case quadra::EngineType::SoundFont:
    s.getSoundFont(0).applyState(state);
    break;
  case quadra::EngineType::B3Organ:
    s.getB3Organ(0).applyState(state);
    break;
  case quadra::EngineType::EpPiano:
    s.getEpPiano(0).applyState(state);
    break;
  case quadra::EngineType::FmSynth:
    s.getFmSynth(0).applyState(state);
    break;
  case quadra::EngineType::VaSynth:
    s.getSynth(0).applyState(state);
    break;
  case quadra::EngineType::Empty:
  case quadra::EngineType::Count:
    break;
  }
}

// ---------------------------------------------------------------------------
// MIDI routing
// ---------------------------------------------------------------------------
void QuadraMultiRack::clearHeldNotes(int slot) noexcept {
  const auto idx = static_cast<size_t>(slot);
  heldInputNotes[idx].reset();
  sustainPedalDown[idx] = false;
  lastSustainEnabled[idx] =
      routing[idx].sustainEnabled.load(std::memory_order_relaxed);
}

void QuadraMultiRack::flushHeldNotes(int slot, juce::MidiBuffer &out) {
  // Emit note-off for every held input note (at its recorded transposed
  // pitch and channel) plus a sustain release, so the engine can never keep
  // a stuck voice when the slot becomes inaudible mid-note.
  const auto idx = static_cast<size_t>(slot);
  for (int note = 0; note < 128; ++note) {
    if (heldInputNotes[idx].test(static_cast<size_t>(note))) {
      out.addEvent(juce::MidiMessage::noteOff(
                       heldChannelMap[idx][static_cast<size_t>(note)],
                       transposedNoteMap[idx][static_cast<size_t>(note)]),
                   0);
      heldInputNotes[idx].reset(static_cast<size_t>(note));
    }
  }
  if (sustainPedalDown[idx]) {
    out.addEvent(juce::MidiMessage::controllerEvent(sustainChannel[idx], 64, 0),
                 0);
    sustainPedalDown[idx] = false;
  }
}

void QuadraMultiRack::routeMidiForSlot(int slot,
                                       const juce::MidiBuffer &chunkMidi,
                                       juce::MidiBuffer &out, bool audible) {
  const auto idx = static_cast<size_t>(slot);
  const auto &r = routing[idx];
  const int channelFilter = r.midiChannel.load(std::memory_order_relaxed);
  const int keyLo = r.keyLow.load(std::memory_order_relaxed);
  const int keyHi = r.keyHigh.load(std::memory_order_relaxed);
  const int transposeSemis = r.transpose.load(std::memory_order_relaxed);
  const bool sustainEnabled = r.sustainEnabled.load(std::memory_order_relaxed);
  const bool modWheelEnabled = r.modWheelEnabled.load(std::memory_order_relaxed);
  const bool ccEnabled = r.ccEnabled.load(std::memory_order_relaxed);

  for (auto it = chunkMidi.begin(); it != chunkMidi.end(); ++it) {
    const auto metadata = *it;
    const auto msg = metadata.getMessage();
    const int pos = metadata.samplePosition;

    if (msg.isNoteOn()) {
      const int inNote = msg.getNoteNumber();
      if (channelFilter != 0 && msg.getChannel() != channelFilter)
        continue;
      if (!audible)
        continue;
      if (inNote < keyLo || inNote > keyHi)
        continue;
      const int outNote = juce::jlimit(0, 127, inNote + transposeSemis);
      out.addEvent(juce::MidiMessage::noteOn(msg.getChannel(), outNote,
                                             msg.getVelocity()),
                   pos);
      heldInputNotes[idx].set(static_cast<size_t>(inNote));
      transposedNoteMap[idx][static_cast<size_t>(inNote)] =
          static_cast<juce::uint8>(outNote);
      heldChannelMap[idx][static_cast<size_t>(inNote)] =
          static_cast<juce::uint8>(msg.getChannel());
    } else if (msg.isNoteOff()) {
      // Stuck-note protection: a held note is always released at its
      // recorded transposed pitch, even if the key range, transpose, MIDI
      // channel filter or mute changed while the key was down.
      const int inNote = msg.getNoteNumber();
      if (heldInputNotes[idx].test(static_cast<size_t>(inNote))) {
        const int outNote =
            transposedNoteMap[idx][static_cast<size_t>(inNote)];
        heldInputNotes[idx].reset(static_cast<size_t>(inNote));
        out.addEvent(juce::MidiMessage::noteOff(msg.getChannel(), outNote),
                     pos);
      }
    } else if (msg.isController()) {
      if (channelFilter != 0 && msg.getChannel() != channelFilter)
        continue;
      const int cc = msg.getControllerNumber();
      if (cc == 64) {
        if (sustainEnabled) {
          out.addEvent(msg, pos);
          sustainPedalDown[idx] = msg.getControllerValue() >= 64;
          sustainChannel[idx] = static_cast<juce::uint8>(msg.getChannel());
        } else if (sustainPedalDown[idx]) {
          // Sustain was disabled while the pedal was down: release once.
          out.addEvent(
              juce::MidiMessage::controllerEvent(msg.getChannel(), 64, 0),
              pos);
          sustainPedalDown[idx] = false;
        }
      } else if (cc == 1) {
        if (modWheelEnabled)
          out.addEvent(msg, pos);
      } else {
        const auto eng =
            quadra::clampEngineType(r.engine.load(std::memory_order_relaxed));
        const bool explicitlyAssigned =
            (eng == quadra::EngineType::B3Organ) &&
            slots[idx]->getB3Organ(0).isCcExplicitlyAssigned(cc);
        if (ccEnabled || explicitlyAssigned)
          out.addEvent(msg, pos);
      }
    } else {
      // Pitch bend, aftertouch, program change, channel pressure, etc.
      if (channelFilter != 0 && msg.getChannel() != channelFilter)
        continue;
      out.addEvent(msg, pos);
    }
  }
}

// ---------------------------------------------------------------------------
// Audio
// ---------------------------------------------------------------------------
void QuadraMultiRack::processSlotChunk(int slot, QuadraBusView buses[4],
                                       int offset, int n, bool anySolo,
                                       float *auxL[3], float *auxR[3]) {
  const auto idx = static_cast<size_t>(slot);
  auto &r = routing[idx];
  const auto engine =
      quadra::clampEngineType(r.engine.load(std::memory_order_acquire));

  if (engine == quadra::EngineType::Empty) {
    if (lastRenderedEngine[idx] != quadra::EngineType::Empty) {
      resetEngine(slot, lastRenderedEngine[idx]);
      clearHeldNotes(slot);
      lastRenderedEngine[idx] = quadra::EngineType::Empty;
    }
    wasAudible[idx] = false;
    tailBlocks[idx] = 0;
    smoothedLevel[idx] = 0.0f;
    slotPeak[idx].store(0.0f, std::memory_order_relaxed);
    slotMidi[idx].clear();
    return;
  }

  if (engine != lastRenderedEngine[idx]) {
    resetEngine(slot, lastRenderedEngine[idx]);
    clearHeldNotes(slot);
    lastRenderedEngine[idx] = engine;
  }

  const bool audible =
      isEngineEnabled(slot, engine) && !r.mute.load(std::memory_order_relaxed) &&
      (!anySolo || r.solo.load(std::memory_order_relaxed));

  slotMidi[idx].clear();
  if (!audible && wasAudible[idx]) {
    // Audible -> inaudible transition: flush every held note so the engine
    // never keeps a stuck voice, then keep rendering briefly so it consumes
    // the note-offs and its release tail progresses.
    flushHeldNotes(slot, slotMidi[idx]);
    tailBlocks[idx] = kReleaseTailBlocks;
  }
  wasAudible[idx] = audible;

  routeMidiForSlot(slot, chunkMidi, slotMidi[idx], audible);

  // Sustain gate transition: if sustain was disabled while the pedal is
  // down, emit a single CC64=0 so the engine releases the pedal even when
  // no further CC64 messages arrive.
  const bool sustainEnabledNow =
      r.sustainEnabled.load(std::memory_order_relaxed);
  if (lastSustainEnabled[idx] && !sustainEnabledNow && sustainPedalDown[idx]) {
    slotMidi[idx].addEvent(
        juce::MidiMessage::controllerEvent(sustainChannel[idx], 64, 0), 0);
    sustainPedalDown[idx] = false;
  }
  lastSustainEnabled[idx] = sustainEnabledNow;

  const bool hasHeldNotes = heldInputNotes[idx].any();
  if (!audible && !hasHeldNotes && tailBlocks[idx] <= 0) {
    // Muted / solo-excluded / powered-off with no release tail: zero CPU.
    slotPeak[idx].store(0.0f, std::memory_order_relaxed);
    smoothedLevel[idx] = 0.0f;
    return;
  }
  if (tailBlocks[idx] > 0)
    --tailBlocks[idx];

  // Render the slot's engine into the pre-allocated scratch buffer.
  float *scratchPtrs[2] = {slotScratch.getWritePointer(0),
                           slotScratch.getWritePointer(1)};
  juce::AudioBuffer<float> scratchView(scratchPtrs, 2, n);
  scratchView.clear();
  processEngineChunk(slot, engine, scratchView, slotMidi[idx]);

  float peak = 0.0f;
  if (audible) {
    peak = juce::jmax(scratchView.getMagnitude(0, 0, n),
                      scratchView.getMagnitude(1, 0, n));
  }
  slotPeak[idx].store(peak, std::memory_order_relaxed);

  // Constant-power pan compensated to unity (0 dB) at center so slot meters
  // and the Master meter agree 1:1 instead of dropping -3 dB at center pan.
  const float targetLevel =
      audible ? r.level.load(std::memory_order_relaxed) : 0.0f;
  const float pan =
      juce::jlimit(-1.0f, 1.0f, r.pan.load(std::memory_order_relaxed));
  const float theta =
      (pan + 1.0f) * 0.25f * juce::MathConstants<float>::pi;
  constexpr float kSqrt2 = 1.4142135623730950488f;
  const float gainL = juce::jmin(1.0f, std::cos(theta) * kSqrt2);
  const float gainR = juce::jmin(1.0f, std::sin(theta) * kSqrt2);

  const float g0 = smoothedLevel[idx];
  const float dg = (targetLevel - g0) / static_cast<float>(n);
  const float *inL = scratchView.getReadPointer(0);
  const float *inR = scratchView.getReadPointer(1);

  // Multi-out routing: sum into the slot's selected output bus, falling
  // back to Out A (Main) when the host disabled that bus or it is not
  // stereo, so Standalone and stereo-only hosts never lose audio.
  int busIndex = r.outputBus.load(std::memory_order_relaxed);
  if (busIndex < 0 || busIndex >= 4)
    busIndex = 0;
  if (!busUsable(buses[busIndex]))
    busIndex = 0;
  float *outL = nullptr;
  float *outR = nullptr;
  if (busUsable(buses[busIndex])) {
    outL = buses[busIndex].channels[0] + offset;
    outR = buses[busIndex].channels[1] + offset;
  }

  // Post-fader (level-smoothed, pre-pan) aux sends into the 3 aux racks.
  float send[3] = {0.0f, 0.0f, 0.0f};
  bool anySend = false;
  for (int a = 0; a < quadra::kNumAuxRacks; ++a) {
    send[a] = juce::jlimit(
        0.0f, 1.0f, r.auxSend[a].load(std::memory_order_relaxed));
    if (send[a] > 0.0001f)
      anySend = true;
  }

  if (outL == nullptr && !anySend) {
    smoothedLevel[idx] = targetLevel;
    return;
  }

  for (int s = 0; s < n; ++s) {
    const float g = g0 + dg * static_cast<float>(s);
    if (outL != nullptr) {
      outL[s] += inL[s] * g * gainL;
      outR[s] += inR[s] * g * gainR;
    }
    if (anySend) {
      for (int a = 0; a < quadra::kNumAuxRacks; ++a) {
        if (send[a] > 0.0001f) {
          auxL[a][s] += inL[s] * g * send[a];
          auxR[a][s] += inR[s] * g * send[a];
        }
      }
    }
  }
  smoothedLevel[idx] = targetLevel;
}

void QuadraMultiRack::processBlock(QuadraBusView buses[4],
                                   const juce::MidiBuffer &midiMessages,
                                   float syncedDelaySec,
                                   float masterGainTarget) {
  const int totalSamples = buses[0].numSamples;
  if (totalSamples <= 0)
    return;

  // Solo logic ignores Empty slots.
  bool anySolo = false;
  for (int i = 0; i < quadra::kNumSlots; ++i) {
    const auto idx = static_cast<size_t>(i);
    if (routing[idx].engine.load(std::memory_order_acquire) !=
            static_cast<int>(quadra::EngineType::Empty) &&
        routing[idx].solo.load(std::memory_order_relaxed)) {
      anySolo = true;
      break;
    }
  }

  // Aux rack activation, once per block: a rack processes when any slot
  // sends to it or its tail is still ringing; going idle resets it once.
  for (int a = 0; a < quadra::kNumAuxRacks; ++a) {
    bool sendsActive = false;
    for (int i = 0; i < quadra::kNumSlots; ++i) {
      if (routing[static_cast<size_t>(i)]
              .auxSend[a]
              .load(std::memory_order_relaxed) > 0.001f) {
        sendsActive = true;
        break;
      }
    }
    fxRacks[static_cast<size_t>(a)]->updateActiveState(sendsActive);
  }

  float blockPeakL = 0.0f;
  float blockPeakR = 0.0f;

  // Feed each slot in chunks no larger than the prepared block size so
  // engine render scratch never reallocates on the audio thread. MIDI events
  // are re-timed into each chunk.
  int offset = 0;
  while (offset < totalSamples) {
    const int n = juce::jmin(preparedMaxBlock, totalSamples - offset);

    chunkMidi.clear();
    for (auto it = midiMessages.begin(); it != midiMessages.end(); ++it) {
      const auto metadata = *it;
      const int pos = metadata.samplePosition;
      if (pos >= offset && pos < offset + n)
        chunkMidi.addEvent(metadata.getMessage(), pos - offset);
    }

    // Per-chunk aux scratch (first n samples of each pre-allocated buffer).
    float *auxL[3] = {nullptr, nullptr, nullptr};
    float *auxR[3] = {nullptr, nullptr, nullptr};
    for (int a = 0; a < quadra::kNumAuxRacks; ++a) {
      auto &buf = auxBusScratch[static_cast<size_t>(a)];
      auxL[a] = buf.getWritePointer(0);
      auxR[a] = buf.getWritePointer(1);
      std::fill(auxL[a], auxL[a] + n, 0.0f);
      std::fill(auxR[a], auxR[a] + n, 0.0f);
    }

    for (int i = 0; i < quadra::kNumSlots; ++i)
      processSlotChunk(i, buses, offset, n, anySolo, auxL, auxR);

    // Aux FX racks: process the send sum, then return it (x returnLevel)
    // into the rack's configured output bus (fallback Out A).
    for (int a = 0; a < quadra::kNumAuxRacks; ++a) {
      auto &rack = *fxRacks[static_cast<size_t>(a)];
      // A bypassed rack contributes nothing: no processing, no return sum.
      if (!rack.isActive() || rack.bypass.load(std::memory_order_relaxed))
        continue;

      float inPeak = 0.0f;
      for (int s = 0; s < n; ++s)
        inPeak = juce::jmax(inPeak, std::fabs(auxL[a][s]),
                            std::fabs(auxR[a][s]));
      rack.notifyInputPeak(inPeak);

      rack.process(auxL[a], auxR[a], n, syncedDelaySec);

      int busIndex = rack.outputBus.load(std::memory_order_relaxed);
      if (busIndex < 0 || busIndex >= 4)
        busIndex = 0;
      if (!busUsable(buses[busIndex]))
        busIndex = 0;
      if (busUsable(buses[busIndex])) {
        const float ret =
            juce::jlimit(0.0f, 1.0f,
                         rack.returnLevel.load(std::memory_order_relaxed));
        float *bL = buses[busIndex].channels[0] + offset;
        float *bR = buses[busIndex].channels[1] + offset;
        for (int s = 0; s < n; ++s) {
          bL[s] += auxL[a][s] * ret;
          bR[s] += auxR[a][s] * ret;
        }
      }
    }

    // Master bus on Out A (EQ -> smoothed master gain -> brickwall limiter)
    // plus a safety limiter on every enabled aux output bus.
    if (busUsable(buses[0])) {
      const auto peaks = masterBus->processMain(
          buses[0].channels[0] + offset, buses[0].channels[1] + offset, n,
          masterGainTarget);
      blockPeakL = juce::jmax(blockPeakL, peaks.peakL);
      blockPeakR = juce::jmax(blockPeakR, peaks.peakR);
    }
    for (int b = 1; b < 4; ++b) {
      if (busUsable(buses[b]))
        masterBus->processAuxBus(b, buses[b].channels[0] + offset,
                                 buses[b].channels[1] + offset, n);
    }

    offset += n;
  }

  masterPeakL.store(blockPeakL, std::memory_order_relaxed);
  masterPeakR.store(blockPeakR, std::memory_order_relaxed);
}
