#include "QuadraPluginProcessor.h"

#include "QuadraPluginEditor.h"

namespace {

juce::AudioProcessorValueTreeState::ParameterLayout buildLayout() {
  juce::AudioProcessorValueTreeState::ParameterLayout layout;
  for (const auto &spec : quadra::paramSpecs()) {
    const juce::ParameterID pid{spec.id, 1};
    if (spec.kind == quadra::Kind::Bool) {
      layout.add(std::make_unique<juce::AudioParameterBool>(pid, spec.name,
                                                            spec.def > 0.5f));
    } else if (spec.kind == quadra::Kind::Choice) {
      layout.add(std::make_unique<juce::AudioParameterChoice>(
          pid, spec.name, quadra::instrumentChoiceNames(),
          juce::roundToInt(spec.def)));
    } else {
      layout.add(std::make_unique<juce::AudioParameterFloat>(
          pid, spec.name, juce::NormalisableRange<float>(spec.min, spec.max),
          spec.def));
    }
  }
  return layout;
}

} // namespace

QuadraPluginProcessor::QuadraPluginProcessor()
    : juce::AudioProcessor(BusesProperties().withOutput(
          "Output", juce::AudioChannelSet::stereo(), true)),
      slot(std::make_unique<RackSlot>("Quadra")),
      apvts(*this, nullptr, "PARAMS", buildLayout()) {
  static_assert(
      sizeof(QuadraPluginProcessor) < 4096,
      "QuadraPluginProcessor must stay small; keep RackSlot heap-allocated.");
  // Enable all five chain slot 0 instruments out of the box so switching
  // tabs produces sound immediately; each engine's UI power button or
  // recalled DAW state can still bypass it.
  getEngine().enabled.store(true, std::memory_order_release);
  getB3Organ().enabled.store(true, std::memory_order_release);
  getEpPiano().enabled.store(true, std::memory_order_release);
  getFmSynth().enabled.store(true, std::memory_order_release);
  getVaSynth().enabled.store(true, std::memory_order_release);

  // The SoundFont engine defaults to Part A only (parts B-D are "aux" parts
  // the app switches on when a sound is loaded into them). All four part
  // strips are host-automatable in the plugin, so switch every part on;
  // recalled project state still restores per-part power from engine state.
  for (int p = 0; p < 4; ++p)
    getEngine().layer(p).active.store(true, std::memory_order_release);

  bindParameters();
  pushEngineStateToParameters(); // host parameters follow the engine's defaults
  captureParameterCache();
}

QuadraPluginProcessor::~QuadraPluginProcessor() = default;

void QuadraPluginProcessor::setActiveInstrument(quadra::Instrument instrument) {
  const auto clamped =
      quadra::clampInstrument(static_cast<int>(instrument));
  const int idx = static_cast<int>(clamped);
  const int prev = activeInstrument.exchange(idx, std::memory_order_acq_rel);

  if (auto *p = apvts.getParameter("instrument")) {
    const auto range = p->getNormalisableRange();
    p->setValueNotifyingHost(
        range.convertTo0to1(static_cast<float>(idx)));
  }

  if (prev != idx)
    sendChangeMessage();
}

// ---------------------------------------------------------------------------
// Parameter plumbing
// ---------------------------------------------------------------------------
void QuadraPluginProcessor::bindParameters() {
  auto bind = [this](const char *id, std::function<void(float)> apply,
                     std::function<float()> read = {}) {
    auto *param = apvts.getParameter(id);
    auto *raw = apvts.getRawParameterValue(id);
    jassert(param != nullptr && raw != nullptr);
    if (param == nullptr || raw == nullptr)
      return;
    auto b = std::make_unique<Binding>();
    b->param = param;
    b->raw = raw;
    b->apply = std::move(apply);
    b->read = std::move(read);
    bindings.push_back(std::move(b));
  };

  bind(
      "instrument",
      [this](float v) {
        const int idx = static_cast<int>(
            quadra::clampInstrument(juce::roundToInt(v)));
        const int prev =
            activeInstrument.exchange(idx, std::memory_order_acq_rel);
        if (prev != idx)
          sendChangeMessage();
      },
      [this]() {
        return static_cast<float>(
            activeInstrument.load(std::memory_order_acquire));
      });

  bind(
      "masterGain",
      [this](float v) { getEngine().gain.store(v, std::memory_order_relaxed); },
      [this]() { return getEngine().gain.load(std::memory_order_relaxed); });

  // Part A keeps its mix level and pan in dedicated engine atomics
  // (partALevel / partAPan): the engine's syncPartAFromAtomics() re-derives
  // layer(0).level/pan from them on every block, so host bindings must target
  // the source atomics. Parts B-D store level/pan/active directly in the
  // layer (the engine only scales partB.level by the A/B balance while
  // rendering and restores it afterwards).
  bind(
      "part1Level",
      [this](float v) {
        getEngine().partALevel.store(v, std::memory_order_relaxed);
      },
      [this]() {
        return getEngine().partALevel.load(std::memory_order_relaxed);
      });
  bind(
      "part1Pan",
      [this](float v) {
        getEngine().partAPan.store(v, std::memory_order_relaxed);
      },
      [this]() {
        return getEngine().partAPan.load(std::memory_order_relaxed);
      });
  bind(
      "part1Mute",
      [this](float v) {
        getEngine().layer(0).active.store(v < 0.5f, std::memory_order_relaxed);
      },
      [this]() {
        return getEngine().layer(0).active.load(std::memory_order_relaxed)
                   ? 0.0f
                   : 1.0f;
      });

  for (int i = 1; i < 4; ++i) {
    const juce::String n = juce::String(i + 1);
    bind(
        ("part" + n + "Level").toRawUTF8(),
        [this, i](float v) {
          getEngine().layer(i).level.store(v, std::memory_order_relaxed);
        },
        [this, i]() {
          return getEngine().layer(i).level.load(std::memory_order_relaxed);
        });
    bind(
        ("part" + n + "Pan").toRawUTF8(),
        [this, i](float v) {
          getEngine().layer(i).pan.store(v, std::memory_order_relaxed);
        },
        [this, i]() {
          return getEngine().layer(i).pan.load(std::memory_order_relaxed);
        });
    bind(
        ("part" + n + "Mute").toRawUTF8(),
        [this, i](float v) {
          getEngine().layer(i).active.store(v < 0.5f,
                                            std::memory_order_relaxed);
        },
        [this, i]() {
          return getEngine().layer(i).active.load(std::memory_order_relaxed)
                     ? 0.0f
                     : 1.0f;
        });
  }

  bind(
      "modFxDepth",
      [this](float v) {
        getEngine().modFxDepth.store(v, std::memory_order_relaxed);
      },
      [this]() {
        return getEngine().modFxDepth.load(std::memory_order_relaxed);
      });
  bind(
      "modFxRate",
      [this](float v) {
        getEngine().modFxRate.store(v, std::memory_order_relaxed);
      },
      [this]() {
        return getEngine().modFxRate.load(std::memory_order_relaxed);
      });
  bind(
      "reverbMix",
      [this](float v) {
        getEngine().reverbMix.store(v, std::memory_order_relaxed);
      },
      [this]() {
        return getEngine().reverbMix.load(std::memory_order_relaxed);
      });
  bind(
      "delayMix",
      [this](float v) {
        getEngine().delayMix.store(v, std::memory_order_relaxed);
      },
      [this]() {
        return getEngine().delayMix.load(std::memory_order_relaxed);
      });
  bind(
      "delayTimeMs",
      [this](float v) {
        getEngine().delayTimeMs.store(v, std::memory_order_relaxed);
      },
      [this]() {
        return getEngine().delayTimeMs.load(std::memory_order_relaxed);
      });
  bind("delaySync", [](float) {
    // Plugin-only parameter: read through the raw value in updateTempoSync().
  });
  bind(
      "eqLow",
      [this](float v) {
        getEngine().eqLowGainDb.store(v, std::memory_order_relaxed);
      },
      [this]() {
        return getEngine().eqLowGainDb.load(std::memory_order_relaxed);
      });
  bind(
      "eqMid",
      [this](float v) {
        getEngine().eqMidGainDb.store(v, std::memory_order_relaxed);
      },
      [this]() {
        return getEngine().eqMidGainDb.load(std::memory_order_relaxed);
      });
  bind(
      "eqHigh",
      [this](float v) {
        getEngine().eqHighGainDb.store(v, std::memory_order_relaxed);
      },
      [this]() {
        return getEngine().eqHighGainDb.load(std::memory_order_relaxed);
      });
}

void QuadraPluginProcessor::invalidateParameterCache() {
  for (auto &b : bindings)
    b->last.store(std::numeric_limits<float>::quiet_NaN(),
                  std::memory_order_relaxed);
}

void QuadraPluginProcessor::captureParameterCache() {
  for (auto &b : bindings)
    b->last.store(b->raw->load(std::memory_order_relaxed),
                  std::memory_order_relaxed);
}

void QuadraPluginProcessor::syncParameters() {
  // Only forward values that actually moved: the engine setters have side
  // effects and must not run every block.
  for (auto &b : bindings) {
    const float v = b->raw->load(std::memory_order_relaxed);
    const float prev = b->last.load(std::memory_order_relaxed);
    if (std::isnan(prev) || std::abs(v - prev) > 1.0e-6f) {
      b->last.store(v, std::memory_order_relaxed);
      b->apply(v);
    }
  }
}

void QuadraPluginProcessor::pullEngineChangesToParameters() {
  // Mirror any tweaks made directly on the boutique UI faceplate (or via
  // engine MIDI CC) back into APVTS when the host parameter has not moved.
  for (auto &b : bindings) {
    if (!b->read)
      continue;
    const float prev = b->last.load(std::memory_order_relaxed);
    const float rawVal = b->raw->load(std::memory_order_relaxed);
    if (std::isnan(prev) || std::abs(rawVal - prev) > 1.0e-5f)
      continue;
    const auto range = b->param->getNormalisableRange();
    const float eng = juce::jlimit(range.start, range.end, b->read());
    if (std::abs(eng - prev) > 1.0e-5f) {
      b->last.store(eng, std::memory_order_relaxed);
      b->param->setValueNotifyingHost(range.convertTo0to1(eng));
    }
  }
}

void QuadraPluginProcessor::pushEngineStateToParameters() {
  for (auto &b : bindings) {
    if (!b->read)
      continue;
    const auto range = b->param->getNormalisableRange();
    const float eng = juce::jlimit(range.start, range.end, b->read());
    b->param->setValueNotifyingHost(range.convertTo0to1(eng));
  }
}

// ---------------------------------------------------------------------------
// Audio
// ---------------------------------------------------------------------------
void QuadraPluginProcessor::prepareToPlay(double sampleRate,
                                          int samplesPerBlock) {
  currentSampleRate = sampleRate;
  // Match the host's actual block size so SoundFontProcessor's layerScratch
  // has exact length samplesPerBlock; oversized blocks are chunked in
  // processBlock without audio-thread reallocation.
  preparedMaxBlock = juce::jmax(1, samplesPerBlock);
  getEngine().prepare(sampleRate, preparedMaxBlock);
  getB3Organ().prepare(sampleRate, preparedMaxBlock);
  getEpPiano().prepare(sampleRate, preparedMaxBlock);
  getFmSynth().prepare(sampleRate, preparedMaxBlock);
  getVaSynth().prepare(sampleRate, preparedMaxBlock);
  syncParameters();
}

void QuadraPluginProcessor::releaseResources() {}

void QuadraPluginProcessor::resetInstrument(quadra::Instrument instrument) {
  switch (instrument) {
  case quadra::Instrument::SoundFont:
    getEngine().reset();
    break;
  case quadra::Instrument::B3Organ:
    getB3Organ().reset();
    break;
  case quadra::Instrument::EpPiano:
    getEpPiano().reset();
    break;
  case quadra::Instrument::FmSynth:
    getFmSynth().reset();
    break;
  case quadra::Instrument::VaSynth:
    getVaSynth().reset();
    break;
  case quadra::Instrument::Count:
    break;
  }
}

bool QuadraPluginProcessor::isInstrumentEnabled(
    quadra::Instrument instrument) const noexcept {
  switch (instrument) {
  case quadra::Instrument::SoundFont:
    return slot->getSoundFont(0).enabled.load(std::memory_order_relaxed);
  case quadra::Instrument::B3Organ:
    return slot->getB3Organ(0).enabled.load(std::memory_order_relaxed);
  case quadra::Instrument::EpPiano:
    return slot->getEpPiano(0).enabled.load(std::memory_order_relaxed);
  case quadra::Instrument::FmSynth:
    return slot->getFmSynth(0).enabled.load(std::memory_order_relaxed);
  case quadra::Instrument::VaSynth:
    return slot->getSynth(0).enabled.load(std::memory_order_relaxed);
  case quadra::Instrument::Count:
    return false;
  }
  return false;
}

void QuadraPluginProcessor::processInstrumentChunk(
    quadra::Instrument instrument, juce::AudioBuffer<float> &view,
    juce::MidiBuffer &midi) {
  switch (instrument) {
  case quadra::Instrument::SoundFont:
    getEngine().processBlock(view, midi);
    break;
  case quadra::Instrument::B3Organ:
    getB3Organ().processBlock(view, midi);
    break;
  case quadra::Instrument::EpPiano:
    getEpPiano().processBlock(view, midi);
    break;
  case quadra::Instrument::FmSynth:
    getFmSynth().processBlock(view, midi);
    break;
  case quadra::Instrument::VaSynth:
    getVaSynth().processBlock(view, midi);
    break;
  case quadra::Instrument::Count:
    break;
  }
}

void QuadraPluginProcessor::reset() {
  // Host "clear" must silence voices AND FX tails across every engine.
  getEngine().reset();
  getB3Organ().reset();
  getEpPiano().reset();
  getFmSynth().reset();
  getVaSynth().reset();
}

void QuadraPluginProcessor::updateTempoSync() {
  const auto *syncRaw = apvts.getRawParameterValue("delaySync");
  if (syncRaw == nullptr || syncRaw->load(std::memory_order_relaxed) < 0.5f)
    return;

  auto *playHead = getPlayHead();
  if (playHead == nullptr)
    return;
  const auto pos = playHead->getPosition();
  if (!pos)
    return;
  const auto bpm = pos->getBpm();
  if (!bpm || *bpm <= 20.0)
    return;

  // Quarter-note delay sync. The engine's delay time is absolute
  // milliseconds (40..800), so the host BPM is converted here.
  const float ms =
      juce::jlimit(40.0f, 800.0f, static_cast<float>(60000.0 / *bpm));
  getEngine().delayTimeMs.store(ms, std::memory_order_relaxed);
}

void QuadraPluginProcessor::processBlock(juce::AudioBuffer<float> &buffer,
                                         juce::MidiBuffer &midiMessages) {
  juce::ScopedNoDenormals noDenormals;

  const int numCh = buffer.getNumChannels();
  const int totalSamples = buffer.getNumSamples();
  buffer.clear(); // all instruments are generators; always start from silence

  if (numCh < 2 || totalSamples <= 0)
    return;

  syncParameters();

  const auto active = getActiveInstrument();
  if (active != lastRenderedInstrument) {
    resetInstrument(lastRenderedInstrument);
    lastRenderedInstrument = active;
  }

  if (!isInstrumentEnabled(active))
    return; // UI power button / recalled state keeps this engine bypassed

  if (active == quadra::Instrument::SoundFont)
    updateTempoSync();

  // Feed the active engine in chunks no larger than the prepared block size so
  // its render scratch never reallocates on the audio thread. MIDI events are
  // re-timed into each chunk.
  int offset = 0;
  while (offset < totalSamples) {
    const int n = juce::jmin(preparedMaxBlock, totalSamples - offset);

    float *channelPtrs[8];
    const int nc = juce::jmin(numCh, 8);
    for (int c = 0; c < nc; ++c)
      channelPtrs[c] = buffer.getWritePointer(c) + offset;
    juce::AudioBuffer<float> view(channelPtrs, nc, n);

    chunkMidi.clear();
    for (auto it = midiMessages.begin(); it != midiMessages.end(); ++it) {
      const auto metadata = *it; // JUCE 8: iterator dereferences to MidiMessageMetadata
      const int pos = metadata.samplePosition;
      if (pos >= offset && pos < offset + n)
        chunkMidi.addEvent(metadata.getMessage(), pos - offset);
    }

    processInstrumentChunk(active, view, chunkMidi);
    offset += n;
  }
}

// ---------------------------------------------------------------------------
// DAW state: active instrument + all 5 engine JSON blobs + APVTS parameters.
// ---------------------------------------------------------------------------
void QuadraPluginProcessor::getStateInformation(juce::MemoryBlock &destData) {
  syncParameters();
  pullEngineChangesToParameters();

  juce::ValueTree root("FanfareQuadraState");
  root.setProperty("activeInstrument",
                   static_cast<int>(getActiveInstrument()), nullptr);
  root.setProperty("engine", juce::JSON::toString(getEngine().getState()),
                   nullptr);
  root.setProperty("b3", juce::JSON::toString(getB3Organ().getState()),
                   nullptr);
  root.setProperty("ep", juce::JSON::toString(getEpPiano().getState()),
                   nullptr);
  root.setProperty("fm", juce::JSON::toString(getFmSynth().getState()),
                   nullptr);
  root.setProperty("va", juce::JSON::toString(getVaSynth().getState()),
                   nullptr);
  root.appendChild(apvts.copyState(), nullptr);
  if (auto xml = root.createXml())
    copyXmlToBinary(*xml, destData);
}

void QuadraPluginProcessor::setStateInformation(const void *data,
                                                int sizeInBytes) {
  auto xml = getXmlFromBinary(data, sizeInBytes);
  if (xml == nullptr || !xml->hasTagName("FanfareQuadraState"))
    return;

  const auto tree = juce::ValueTree::fromXml(*xml);

  if (const auto child = tree.getChildWithName(apvts.state.getType());
      child.isValid())
    apvts.replaceState(child);

  auto restoreJson = [&tree](const char *key, auto &&applyFn) -> bool {
    const auto json = tree.getProperty(key).toString();
    if (json.isEmpty())
      return false;
    const auto parsed = juce::JSON::parse(json);
    if (!parsed.isObject())
      return false;
    applyFn(parsed);
    return true;
  };

  const bool restoredSf = restoreJson("engine", [this](const juce::var &v) {
    getEngine().applyState(v);
  });
  restoreJson("b3", [this](const juce::var &v) { getB3Organ().applyState(v); });
  restoreJson("ep", [this](const juce::var &v) { getEpPiano().applyState(v); });
  restoreJson("fm", [this](const juce::var &v) { getFmSynth().applyState(v); });
  restoreJson("va", [this](const juce::var &v) { getVaSynth().applyState(v); });

  if (tree.hasProperty("activeInstrument")) {
    const int idx = static_cast<int>(quadra::clampInstrument(
        static_cast<int>(tree.getProperty("activeInstrument"))));
    activeInstrument.store(idx, std::memory_order_release);
  } else if (const auto *rawInst = apvts.getRawParameterValue("instrument")) {
    const int idx = static_cast<int>(quadra::clampInstrument(
        juce::roundToInt(rawInst->load(std::memory_order_relaxed))));
    activeInstrument.store(idx, std::memory_order_release);
  }

  if (restoredSf) {
    pushEngineStateToParameters();
    captureParameterCache();
  } else {
    invalidateParameterCache();
    syncParameters();
  }

  sendChangeMessage();
}

// ---------------------------------------------------------------------------
juce::AudioProcessorEditor *QuadraPluginProcessor::createEditor() {
  return new QuadraPluginEditor(*this);
}

juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() {
  return new QuadraPluginProcessor();
}
