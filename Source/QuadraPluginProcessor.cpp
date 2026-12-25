#include "QuadraPluginProcessor.h"

#include "MidiLearnBus.h"
#include "QuadraFxChainPreset.h"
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
          pid, spec.name, spec.choices, juce::roundToInt(spec.def)));
    } else if (spec.interval > 0.0f) {
      layout.add(std::make_unique<juce::AudioParameterFloat>(
          pid, spec.name,
          juce::NormalisableRange<float>(spec.min, spec.max, spec.interval),
          spec.def));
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
    : juce::AudioProcessor(
          BusesProperties()
              .withOutput("Out A (Main)", juce::AudioChannelSet::stereo(),
                          true)
              .withOutput("Out B", juce::AudioChannelSet::stereo(), false)
              .withOutput("Out C", juce::AudioChannelSet::stereo(), false)
              .withOutput("Out D", juce::AudioChannelSet::stereo(), false)),
      rack(std::make_unique<QuadraMultiRack>()),
      apvts(*this, nullptr, "PARAMS", buildLayout()) {
  static_assert(
      sizeof(QuadraPluginProcessor) < 4096,
      "QuadraPluginProcessor must stay small; keep the rack heap-allocated.");
  rack->applyDefaultAuxChains();
  bindParameters();
  invalidateParameterCache();
  syncParameters(); // push APVTS defaults into the slot routing atomics
  captureParameterCache();
}

QuadraPluginProcessor::~QuadraPluginProcessor() = default;

// ---------------------------------------------------------------------------
// Slot selection / engine assignment (message thread)
// ---------------------------------------------------------------------------
bool QuadraPluginProcessor::setParamValue(const juce::String &id,
                                          float realValue) {
  if (auto *p = apvts.getParameter(id)) {
    const auto range = p->getNormalisableRange();
    p->setValueNotifyingHost(range.convertTo0to1(
        juce::jlimit(range.start, range.end, realValue)));
    return true;
  }
  return false;
}

void QuadraPluginProcessor::setSlotEngine(int index,
                                          quadra::EngineType engine) {
  if (index < 0 || index >= quadra::kNumSlots)
    return;
  const auto clamped = quadra::clampEngineType(static_cast<int>(engine));
  rack->getRouting(index).engine.store(static_cast<int>(clamped),
                                       std::memory_order_release);
  setParamValue("slot" + juce::String(index + 1) + "_engine",
                static_cast<float>(static_cast<int>(clamped)));
  sendChangeMessage();
}

void QuadraPluginProcessor::setSelectedSlot(int index) {
  const int clamped = juce::jlimit(0, quadra::kNumSlots - 1, index);
  selectedSlot.store(clamped, std::memory_order_release);
  setParamValue("selectedSlot", static_cast<float>(clamped));
  sendChangeMessage();
}

void QuadraPluginProcessor::setMultiName(const juce::String &name) {
  multiName = name;
  sendChangeMessage();
}

bool QuadraPluginProcessor::setSlotParamValue(int slot,
                                              const juce::String &field,
                                              float value) {
  if (slot < 0 || slot >= quadra::kNumSlots)
    return false;
  return setParamValue("slot" + juce::String(slot + 1) + "_" + field, value);
}

void QuadraPluginProcessor::setSlotKeyRange(int slot, int low, int high) {
  if (slot < 0 || slot >= quadra::kNumSlots)
    return;
  auto &r = rack->getRouting(slot);
  r.keyLow.store(juce::jlimit(0, 127, juce::jmin(low, high)),
                 std::memory_order_release);
  r.keyHigh.store(juce::jlimit(0, 127, juce::jmax(low, high)),
                  std::memory_order_release);
}

void QuadraPluginProcessor::setSlotSustainEnabled(int slot, bool enabled) {
  if (slot < 0 || slot >= quadra::kNumSlots)
    return;
  rack->getRouting(slot).sustainEnabled.store(enabled,
                                               std::memory_order_release);
}

void QuadraPluginProcessor::setSlotModWheelEnabled(int slot, bool enabled) {
  if (slot < 0 || slot >= quadra::kNumSlots)
    return;
  rack->getRouting(slot).modWheelEnabled.store(enabled,
                                                std::memory_order_release);
}

void QuadraPluginProcessor::setSlotCcEnabled(int slot, bool enabled) {
  if (slot < 0 || slot >= quadra::kNumSlots)
    return;
  rack->getRouting(slot).ccEnabled.store(enabled, std::memory_order_release);
}

void QuadraPluginProcessor::setActiveInstrument(quadra::Instrument instrument) {
  setSlotEngine(0, quadra::instrumentToEngineType(
                       quadra::clampInstrument(static_cast<int>(instrument))));
}

void QuadraPluginProcessor::applyInitMultiDefaults(bool resetMaster) {
  // Spec "Init Multi": Slot 1 = Sampler (Omni, full range), Slots 2-4 Empty.
  for (int i = 0; i < quadra::kNumSlots; ++i) {
    auto &r = rack->getRouting(i);
    const juce::String p = "slot" + juce::String(i + 1) + "_";
    setParamValue(p + "engine", i == 0 ? 1.0f : 0.0f);
    setParamValue(p + "level", 0.80f);
    setParamValue(p + "pan", 0.0f);
    setParamValue(p + "mute", 0.0f);
    setParamValue(p + "solo", 0.0f);
    setParamValue(p + "midiCh", 0.0f);
    setParamValue(p + "transpose", 0.0f);
    // Phase 4 defaults: Out A, zero aux sends.
    setParamValue(p + "outBus", 0.0f);
    for (int a = 1; a <= quadra::kNumAuxRacks; ++a)
      setParamValue(p + "aux" + juce::String(a), 0.0f);
    r.keyLow.store(0, std::memory_order_release);
    r.keyHigh.store(127, std::memory_order_release);
    r.sustainEnabled.store(true, std::memory_order_release);
    r.modWheelEnabled.store(true, std::memory_order_release);
    r.ccEnabled.store(true, std::memory_order_release);
  }
  setParamValue("selectedSlot", 0.0f);
  selectedSlot.store(0, std::memory_order_release);
  if (resetMaster) {
    setParamValue("masterGain", 0.80f);
    masterGain.store(0.80f, std::memory_order_release);
    for (int a = 1; a <= quadra::kNumAuxRacks; ++a) {
      setParamValue("aux" + juce::String(a) + "_bypass", 0.0f);
      setParamValue("aux" + juce::String(a) + "_return", 0.85f);
      rack->getFxRack(a - 1).outputBus.store(0, std::memory_order_release);
    }
    rack->applyDefaultAuxChains();
    setParamValue("masterEqLow", 0.0f);
    setParamValue("masterEqMid", 0.0f);
    setParamValue("masterEqHigh", 0.0f);
    // Reset the live 10-band master graphic EQ to flat (0.0 dB, Q 1.414,
    // enabled), matching the faceplate Flat button.
    {
      auto &strip = rack->getMasterBus().getMasterStrip();
      for (int b = 0; b < 10; ++b) {
        strip.eqBands[b].store(0.0f, std::memory_order_release);
        strip.eqBandQs[b].store(1.414f, std::memory_order_release);
      }
      strip.eqEnabled.store(true, std::memory_order_release);
    }
    multiName = "Init: Tapedeck";
  }
  sendChangeMessage();
}

// ---------------------------------------------------------------------------
// Parameter plumbing
// ---------------------------------------------------------------------------
void QuadraPluginProcessor::bindParameters() {
  auto bind = [this](const juce::String &id, std::function<void(float)> apply,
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
      "masterGain",
      [this](float v) { masterGain.store(v, std::memory_order_relaxed); },
      [this]() { return masterGain.load(std::memory_order_relaxed); });

  bind(
      "selectedSlot",
      [this](float v) {
        const int idx =
            juce::jlimit(0, quadra::kNumSlots - 1, juce::roundToInt(v));
        const int prev = selectedSlot.exchange(idx, std::memory_order_acq_rel);
        if (prev != idx)
          sendChangeMessage();
      },
      [this]() {
        return static_cast<float>(selectedSlot.load(std::memory_order_acquire));
      });

  for (int i = 0; i < quadra::kNumSlots; ++i) {
    const juce::String p = "slot" + juce::String(i + 1) + "_";

    bind(
        p + "engine",
        [this, i](float v) {
          const int e = juce::jlimit(0, quadra::kNumEngineTypes - 1,
                                     juce::roundToInt(v));
          auto &r = rack->getRouting(i);
          const int prev =
              r.engine.exchange(e, std::memory_order_acq_rel);
          if (prev != e)
            sendChangeMessage();
        },
        [this, i]() {
          return static_cast<float>(rack->getRouting(i).engine.load(
              std::memory_order_acquire));
        });
    bind(
        p + "level",
        [this, i](float v) {
          rack->getRouting(i).level.store(v, std::memory_order_relaxed);
        },
        [this, i]() {
          return rack->getRouting(i).level.load(std::memory_order_relaxed);
        });
    bind(
        p + "pan",
        [this, i](float v) {
          rack->getRouting(i).pan.store(v, std::memory_order_relaxed);
        },
        [this, i]() {
          return rack->getRouting(i).pan.load(std::memory_order_relaxed);
        });
    bind(
        p + "mute",
        [this, i](float v) {
          rack->getRouting(i).mute.store(v >= 0.5f, std::memory_order_relaxed);
        },
        [this, i]() {
          return rack->getRouting(i).mute.load(std::memory_order_relaxed)
                     ? 1.0f
                     : 0.0f;
        });
    bind(
        p + "solo",
        [this, i](float v) {
          rack->getRouting(i).solo.store(v >= 0.5f, std::memory_order_relaxed);
        },
        [this, i]() {
          return rack->getRouting(i).solo.load(std::memory_order_relaxed)
                     ? 1.0f
                     : 0.0f;
        });
    bind(
        p + "midiCh",
        [this, i](float v) {
          rack->getRouting(i).midiChannel.store(
              juce::jlimit(0, 16, juce::roundToInt(v)),
              std::memory_order_relaxed);
        },
        [this, i]() {
          return static_cast<float>(rack->getRouting(i).midiChannel.load(
              std::memory_order_relaxed));
        });
    bind(
        p + "transpose",
        [this, i](float v) {
          rack->getRouting(i).transpose.store(
              juce::jlimit(-24, 24, juce::roundToInt(v)),
              std::memory_order_relaxed);
        },
        [this, i]() {
          return static_cast<float>(rack->getRouting(i).transpose.load(
              std::memory_order_relaxed));
        });
    // Phase 4: multi-out bus selection + aux sends.
    bind(
        p + "outBus",
        [this, i](float v) {
          rack->getRouting(i).outputBus.store(
              juce::jlimit(0, 3, juce::roundToInt(v)),
              std::memory_order_relaxed);
        },
        [this, i]() {
          return static_cast<float>(rack->getRouting(i).outputBus.load(
              std::memory_order_relaxed));
        });
    for (int a = 0; a < quadra::kNumAuxRacks; ++a) {
      bind(
          p + "aux" + juce::String(a + 1),
          [this, i, a](float v) {
            rack->getRouting(i).auxSend[a].store(
                juce::jlimit(0.0f, 1.0f, v), std::memory_order_relaxed);
          },
          [this, i, a]() {
            return rack->getRouting(i).auxSend[a].load(
                std::memory_order_relaxed);
          });
    }
  }

  // Phase 4: aux rack returns + bypass.
  for (int a = 0; a < quadra::kNumAuxRacks; ++a) {
    const juce::String p = "aux" + juce::String(a + 1) + "_";
    bind(
        p + "return",
        [this, a](float v) {
          rack->getFxRack(a).returnLevel.store(juce::jlimit(0.0f, 1.0f, v),
                                               std::memory_order_relaxed);
        },
        [this, a]() {
          return rack->getFxRack(a).returnLevel.load(
              std::memory_order_relaxed);
        });
    bind(
        p + "bypass",
        [this, a](float v) {
          rack->getFxRack(a).bypass.store(v >= 0.5f,
                                          std::memory_order_relaxed);
        },
        [this, a]() {
          return rack->getFxRack(a).bypass.load(std::memory_order_relaxed)
                     ? 1.0f
                     : 0.0f;
        });
  }

  // Phase 4: master bus 3-band EQ.
  bind(
      "masterEqLow",
      [this](float v) {
        rack->getMasterBus().eqLowDb.store(juce::jlimit(-12.0f, 12.0f, v),
                                           std::memory_order_relaxed);
      },
      [this]() {
        return rack->getMasterBus().eqLowDb.load(std::memory_order_relaxed);
      });
  bind(
      "masterEqMid",
      [this](float v) {
        rack->getMasterBus().eqMidDb.store(juce::jlimit(-12.0f, 12.0f, v),
                                           std::memory_order_relaxed);
      },
      [this]() {
        return rack->getMasterBus().eqMidDb.load(std::memory_order_relaxed);
      });
  bind(
      "masterEqHigh",
      [this](float v) {
        rack->getMasterBus().eqHighDb.store(juce::jlimit(-12.0f, 12.0f, v),
                                            std::memory_order_relaxed);
      },
      [this]() {
        return rack->getMasterBus().eqHighDb.load(std::memory_order_relaxed);
      });

  bind("delaySync", [](float) {
    // Plugin-only parameter: read through the raw value in updateTempoSync().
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
  // Only forward values that actually moved: the apply callbacks have side
  // effects (change broadcasts) and must not run every block.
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
  // Mirror any tweaks made directly on the routing atomics (slot bar,
  // routing popover) back into APVTS when the host parameter has not moved.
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

// ---------------------------------------------------------------------------
// Audio
// ---------------------------------------------------------------------------
void QuadraPluginProcessor::prepareToPlay(double sampleRate,
                                          int samplesPerBlock) {
  currentSampleRate = sampleRate;
  preparedMaxBlock = juce::jmax(1, samplesPerBlock);
  rack->prepare(sampleRate, preparedMaxBlock);
  syncParameters();
}

void QuadraPluginProcessor::releaseResources() {}

void QuadraPluginProcessor::reset() {
  // Host "clear" must silence voices AND FX tails across every slot,
  // every aux rack and the master bus.
  rack->reset();
}

bool QuadraPluginProcessor::isBusesLayoutSupported(
    const BusesLayout &layouts) const {
  // Synth: no input buses (any input bus must be disabled).
  for (const auto &set : layouts.inputBuses)
    if (!set.isDisabled())
      return false;
  // Out A (Main) must be stereo.
  if (layouts.outputBuses.size() == 0 ||
      layouts.outputBuses[0] != juce::AudioChannelSet::stereo())
    return false;
  // Out B..D may each independently be disabled or stereo.
  for (int b = 1; b < layouts.outputBuses.size() && b < 4; ++b) {
    const auto &set = layouts.outputBuses[b];
    if (!set.isDisabled() && set != juce::AudioChannelSet::stereo())
      return false;
  }
  return true;
}

float QuadraPluginProcessor::computeSyncedDelaySec() const {
  // Host quarter-note length in seconds for tempo-synced delay modules;
  // <= 0 when no host BPM is available.
  const auto *playHead = getPlayHead();
  if (playHead == nullptr)
    return -1.0f;
  const auto pos = playHead->getPosition();
  if (!pos)
    return -1.0f;
  const auto bpm = pos->getBpm();
  if (!bpm || *bpm <= 20.0)
    return -1.0f;
  return juce::jlimit(0.04f, 1.0f, static_cast<float>(60.0 / *bpm));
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

  // Quarter-note delay sync applied to every active Sampler slot. The
  // engine's delay time is absolute milliseconds (40..800), so the host BPM
  // is converted here.
  const float ms =
      juce::jlimit(40.0f, 800.0f, static_cast<float>(60000.0 / *bpm));
  for (int i = 0; i < quadra::kNumSlots; ++i) {
    if (rack->getEngine(i) == quadra::EngineType::SoundFont)
      rack->getSoundFontEngine(i).delayTimeMs.store(ms,
                                                    std::memory_order_relaxed);
  }
}

void QuadraPluginProcessor::processBlock(juce::AudioBuffer<float> &buffer,
                                         juce::MidiBuffer &midiMessages) {
  juce::ScopedNoDenormals noDenormals;

  const int totalSamples = buffer.getNumSamples();
  buffer.clear(); // all instruments are generators; always start from silence

  if (totalSamples <= 0)
    return;

  syncParameters();
  updateTempoSync();

  // Capture raw input note-ons for key-zone MIDI learn and forward every
  // incoming MIDI CC to Fanfare::MidiLearnBus so right-click MIDI Learn on
  // B3 drawbars and synth controls works in both Standalone and VST3 hosts.
  for (auto it = midiMessages.begin(); it != midiMessages.end(); ++it) {
    const auto msg = (*it).getMessage();
    if (msg.isNoteOn()) {
      lastInputNote.store(msg.getNoteNumber(), std::memory_order_release);
    } else if (msg.isController()) {
      Fanfare::MidiLearnBus::getInstance().handleMidiCC(
          msg.getControllerNumber(), msg.getControllerValue(),
          msg.getChannel());
    }
  }

  // Build per-bus views. Disabled or non-stereo buses come back empty from
  // getBusBuffer, which the rack treats as "fall back to Out A".
  QuadraBusView buses[4];
  for (int b = 0; b < 4; ++b) {
    auto busBuf = getBusBuffer(buffer, false, b);
    auto &view = buses[b];
    view.numSamples = totalSamples;
    const int busCh = busBuf.getNumChannels();
    if (busCh >= 2) {
      view.enabled = true;
      view.numChannels = busCh;
      const int copyCh = juce::jmin(busCh, 8);
      for (int c = 0; c < copyCh; ++c)
        view.channels[c] = busBuf.getWritePointer(c);
    }
  }

  rack->processBlock(buses, midiMessages, computeSyncedDelaySec(),
                     masterGain.load(std::memory_order_relaxed));
}

// ---------------------------------------------------------------------------
// DAW state: versioned v2 multi JSON inside the XML wrapper, with v1
// single-instrument migration into Slot 1.
// ---------------------------------------------------------------------------
void QuadraPluginProcessor::getStateInformation(juce::MemoryBlock &destData) {
  juce::ValueTree root("FanfareQuadraState");
  root.setProperty("multi", juce::JSON::toString(captureMultiState()), nullptr);
  root.appendChild(apvts.copyState(), nullptr);
  if (auto xml = root.createXml())
    copyXmlToBinary(*xml, destData);
}

juce::var QuadraPluginProcessor::captureMultiState() {
  syncParameters();
  pullEngineChangesToParameters();

  auto *multi = new juce::DynamicObject();
  multi->setProperty("schemaVersion", 2);
  multi->setProperty("selectedSlot", getSelectedSlot());
  multi->setProperty("masterGain",
                     static_cast<double>(masterGain.load(
                         std::memory_order_relaxed)));
  multi->setProperty("multiName", multiName);

  juce::Array<juce::var> slotVars;
  for (int i = 0; i < quadra::kNumSlots; ++i) {
    const auto &r = rack->getRouting(i);
    const auto engine = rack->getEngine(i);
    auto *s = new juce::DynamicObject();
    s->setProperty("engine", quadra::engineTypeToString(engine));
    s->setProperty("level",
                   static_cast<double>(r.level.load(std::memory_order_relaxed)));
    s->setProperty("pan",
                   static_cast<double>(r.pan.load(std::memory_order_relaxed)));
    s->setProperty("mute", r.mute.load(std::memory_order_relaxed));
    s->setProperty("solo", r.solo.load(std::memory_order_relaxed));
    s->setProperty("midiChannel", r.midiChannel.load(std::memory_order_relaxed));
    s->setProperty("keyLow", r.keyLow.load(std::memory_order_relaxed));
    s->setProperty("keyHigh", r.keyHigh.load(std::memory_order_relaxed));
    s->setProperty("transpose", r.transpose.load(std::memory_order_relaxed));
    s->setProperty("sustainEnabled",
                   r.sustainEnabled.load(std::memory_order_relaxed));
    s->setProperty("modWheelEnabled",
                   r.modWheelEnabled.load(std::memory_order_relaxed));
    s->setProperty("ccEnabled",
                   r.ccEnabled.load(std::memory_order_relaxed));
    // Phase 4: multi-out bus + post-fader aux sends.
    s->setProperty("outputBus", r.outputBus.load(std::memory_order_relaxed));
    juce::Array<juce::var> auxSends;
    for (int a = 0; a < quadra::kNumAuxRacks; ++a)
      auxSends.add(static_cast<double>(
          r.auxSend[a].load(std::memory_order_relaxed)));
    s->setProperty("auxSends", juce::var(auxSends));
    if (engine != quadra::EngineType::Empty) {
      const auto engineState = rack->getEngineState(i);
      if (engineState.isObject())
        s->setProperty("engineState", engineState);
    }
    slotVars.add(juce::var(s));
  }
  multi->setProperty("slots", juce::var(slotVars));

  // Phase 4: aux FX racks (chain modules + rack routing) and master EQ.
  // Additive: older v2 states without these keys restore to factory
  // default chains, zero sends, Out A and flat EQ.
  juce::Array<juce::var> rackVars;
  for (int a = 0; a < quadra::kNumAuxRacks; ++a) {
    const auto &fx = rack->getFxRack(a);
    juce::var chain = quadra::preset::QuadraFxChainPreset::captureRackState(
        fx, fx.chainName);
    if (auto *obj = chain.getDynamicObject()) {
      obj->setProperty("bypass", fx.bypass.load(std::memory_order_relaxed));
      obj->setProperty("returnLevel",
                       static_cast<double>(fx.returnLevel.load(
                           std::memory_order_relaxed)));
      obj->setProperty("outputBus",
                       fx.outputBus.load(std::memory_order_relaxed));
    }
    rackVars.add(chain);
  }
  multi->setProperty("auxRacks", juce::var(rackVars));

  auto *eq = new juce::DynamicObject();
  eq->setProperty("low", static_cast<double>(rack->getMasterBus().eqLowDb.load(
                             std::memory_order_relaxed)));
  eq->setProperty("mid", static_cast<double>(rack->getMasterBus().eqMidDb.load(
                             std::memory_order_relaxed)));
  eq->setProperty("high", static_cast<double>(rack->getMasterBus().eqHighDb.load(
                              std::memory_order_relaxed)));
  multi->setProperty("masterEq", juce::var(eq));

  // Live 10-band master graphic EQ (additive; older v2 states without this
  // key restore to a flat, enabled EQ). Gains clamp to -12..+12 dB, Qs to
  // 0.4..8.0, matching the faceplate control ranges.
  {
    auto &strip = rack->getMasterBus().getMasterStrip();
    auto *eq10 = new juce::DynamicObject();
    eq10->setProperty("enabled",
                      strip.eqEnabled.load(std::memory_order_relaxed));
    juce::Array<juce::var> bands;
    juce::Array<juce::var> qs;
    for (int b = 0; b < 10; ++b) {
      bands.add(static_cast<double>(juce::jlimit(
          -12.0f, 12.0f, strip.eqBands[b].load(std::memory_order_relaxed))));
      qs.add(static_cast<double>(juce::jlimit(
          0.4f, 8.0f, strip.eqBandQs[b].load(std::memory_order_relaxed))));
    }
    eq10->setProperty("bands", juce::var(bands));
    eq10->setProperty("qs", juce::var(qs));
    multi->setProperty("masterEq10", juce::var(eq10));
  }
  return juce::var(multi);
}

bool QuadraPluginProcessor::applyMultiPresetState(const juce::var &multi) {
  if (!multi.isObject() ||
      static_cast<int>(multi.getProperty("schemaVersion", 0)) != 2)
    return false;
  restoreV2State(multi);
  invalidateParameterCache();
  syncParameters();
  sendChangeMessage();
  return true;
}

void QuadraPluginProcessor::setStateInformation(const void *data,
                                                int sizeInBytes) {
  auto xml = getXmlFromBinary(data, sizeInBytes);
  if (xml == nullptr || !xml->hasTagName("FanfareQuadraState"))
    return;

  const auto tree = juce::ValueTree::fromXml(*xml);

  // Host automation values first (present params are restored from the
  // tree; params missing from an older tree keep their current values).
  if (const auto child = tree.getChildWithName(apvts.state.getType());
      child.isValid())
    apvts.replaceState(child);

  const juce::String multiJson = tree.getProperty("multi").toString();
  juce::var multi;
  if (multiJson.isNotEmpty())
    multi = juce::JSON::parse(multiJson);

  if (multi.isObject() &&
      static_cast<int>(multi.getProperty("schemaVersion", 0)) == 2)
    restoreV2State(multi);
  else
    migrateV1State(tree);

  invalidateParameterCache();
  syncParameters();
  sendChangeMessage();
}

void QuadraPluginProcessor::restoreV2State(const juce::var &multi) {
  multiName = multi.getProperty("multiName", multiName).toString();

  const int restoredSlot = juce::jlimit(
      0, quadra::kNumSlots - 1,
      static_cast<int>(multi.getProperty("selectedSlot", 0)));
  selectedSlot.store(restoredSlot, std::memory_order_release);
  setParamValue("selectedSlot", static_cast<float>(restoredSlot));

  const float restoredMaster = juce::jlimit(
      0.0f, 1.0f,
      static_cast<float>(static_cast<double>(
          multi.getProperty("masterGain", 0.80))));
  masterGain.store(restoredMaster, std::memory_order_release);
  setParamValue("masterGain", restoredMaster);

  const auto slotsVar = multi.getProperty("slots", juce::var());
  if (const auto *arr = slotsVar.getArray()) {
    const int count = juce::jmin(quadra::kNumSlots, arr->size());
    for (int i = 0; i < count; ++i) {
      const auto &sv = (*arr)[static_cast<size_t>(i)];
      if (!sv.isObject())
        continue;

      auto &r = rack->getRouting(i);
      const auto engine = quadra::engineTypeFromString(
          sv.getProperty("engine", "Empty").toString());
      const juce::String p = "slot" + juce::String(i + 1) + "_";

      // Param-backed routing goes through APVTS so the host sees it.
      setParamValue(p + "engine",
                    static_cast<float>(static_cast<int>(engine)));
      setParamValue(p + "level",
                    static_cast<float>(static_cast<double>(
                        sv.getProperty("level", 0.80))));
      setParamValue(p + "pan",
                    static_cast<float>(static_cast<double>(
                        sv.getProperty("pan", 0.0))));
      setParamValue(p + "mute",
                    static_cast<bool>(sv.getProperty("mute", false)) ? 1.0f
                                                                     : 0.0f);
      setParamValue(p + "solo",
                    static_cast<bool>(sv.getProperty("solo", false)) ? 1.0f
                                                                     : 0.0f);
      setParamValue(p + "midiCh",
                    static_cast<float>(static_cast<int>(
                        sv.getProperty("midiChannel", 0))));
      setParamValue(p + "transpose",
                    static_cast<float>(static_cast<int>(
                        sv.getProperty("transpose", 0))));

      // Non-automatable routing lives only in the state JSON.
      r.keyLow.store(juce::jlimit(0, 127, static_cast<int>(
                                             sv.getProperty("keyLow", 0))),
                     std::memory_order_release);
      r.keyHigh.store(juce::jlimit(0, 127, static_cast<int>(
                                              sv.getProperty("keyHigh", 127))),
                      std::memory_order_release);
      r.sustainEnabled.store(
          static_cast<bool>(sv.getProperty("sustainEnabled", true)),
          std::memory_order_release);
      r.modWheelEnabled.store(
          static_cast<bool>(sv.getProperty("modWheelEnabled", true)),
          std::memory_order_release);
      r.ccEnabled.store(
          static_cast<bool>(sv.getProperty("ccEnabled", true)),
          std::memory_order_release);

      // Phase 4: multi-out bus + aux sends (missing -> Out A, zero sends).
      const int restoredBus = juce::jlimit(
          0, 3, static_cast<int>(sv.getProperty("outputBus", 0)));
      setParamValue(p + "outBus", static_cast<float>(restoredBus));
      const auto sendsVar = sv.getProperty("auxSends", juce::var());
      const auto *sendsArr = sendsVar.getArray();
      for (int a = 0; a < quadra::kNumAuxRacks; ++a) {
        float sendValue = 0.0f;
        if (sendsArr != nullptr && a < sendsArr->size())
          sendValue = juce::jlimit(
              0.0f, 1.0f,
              static_cast<float>(static_cast<double>((*sendsArr)[a])));
        setParamValue(p + "aux" + juce::String(a + 1), sendValue);
      }

      if (engine != quadra::EngineType::Empty &&
          sv.hasProperty("engineState"))
        rack->applyEngineState(i, engine,
                               sv.getProperty("engineState", juce::var()));
    }
  }

  // Phase 4: aux FX racks + master EQ. Missing keys restore the clean
  // defaults (factory chains, return 0.85, Out A, flat EQ).
  const auto racksVar = multi.getProperty("auxRacks", juce::var());
  const auto *racksArr = racksVar.getArray();
  if (racksArr != nullptr) {
    for (int a = 0; a < quadra::kNumAuxRacks && a < racksArr->size(); ++a) {
      const auto &rv = (*racksArr)[static_cast<size_t>(a)];
      if (!rv.isObject())
        continue;
      auto &fx = rack->getFxRack(a);
      const juce::String n = juce::String(a + 1);

      setParamValue("aux" + n + "_bypass",
                    static_cast<bool>(rv.getProperty("bypass", false)) ? 1.0f
                                                                       : 0.0f);
      setParamValue("aux" + n + "_return",
                    static_cast<float>(static_cast<double>(
                        rv.getProperty("returnLevel", 0.85))));
      fx.outputBus.store(juce::jlimit(0, 3, static_cast<int>(
                                               rv.getProperty("outputBus", 0))),
                         std::memory_order_release);

      juce::String chainName;
      quadra::preset::QuadraFxChainPreset::applyRackState(fx, rv, &chainName);
      fx.chainName = rv.getProperty("chainName", chainName).toString();
      if (fx.chainName.isEmpty())
        fx.chainName = chainName;
    }
  } else {
    // Older v2 state without aux racks: factory default chains.
    rack->applyDefaultAuxChains();
    for (int a = 0; a < quadra::kNumAuxRacks; ++a) {
      const juce::String n = juce::String(a + 1);
      setParamValue("aux" + n + "_bypass", 0.0f);
      setParamValue("aux" + n + "_return", 0.85f);
      rack->getFxRack(a).outputBus.store(0, std::memory_order_release);
    }
  }

  const auto eqVar = multi.getProperty("masterEq", juce::var());
  setParamValue("masterEqLow",
                static_cast<float>(static_cast<double>(
                    eqVar.getProperty("low", 0.0))));
  setParamValue("masterEqMid",
                static_cast<float>(static_cast<double>(
                    eqVar.getProperty("mid", 0.0))));
  setParamValue("masterEqHigh",
                static_cast<float>(static_cast<double>(
                    eqVar.getProperty("high", 0.0))));

  // Live 10-band master graphic EQ. Missing key (older v2 presets/DAW
  // sessions and factory multis) resets to flat: 0.0 dB, Q 1.414, enabled.
  {
    auto &strip = rack->getMasterBus().getMasterStrip();
    const auto eq10Var = multi.getProperty("masterEq10", juce::var());
    const auto *bandsArr =
        eq10Var.getProperty("bands", juce::var()).getArray();
    const auto *qsArr = eq10Var.getProperty("qs", juce::var()).getArray();
    for (int b = 0; b < 10; ++b) {
      float bandDb = 0.0f;
      float bandQ = 1.414f;
      if (bandsArr != nullptr && b < bandsArr->size())
        bandDb = juce::jlimit(
            -12.0f, 12.0f,
            static_cast<float>(static_cast<double>((*bandsArr)[b])));
      if (qsArr != nullptr && b < qsArr->size())
        bandQ = juce::jlimit(
            0.4f, 8.0f,
            static_cast<float>(static_cast<double>((*qsArr)[b])));
      strip.eqBands[b].store(bandDb, std::memory_order_release);
      strip.eqBandQs[b].store(bandQ, std::memory_order_release);
    }
    strip.eqEnabled.store(
        eq10Var.isObject()
            ? static_cast<bool>(eq10Var.getProperty("enabled", true))
            : true,
        std::memory_order_release);
  }
}

void QuadraPluginProcessor::migrateV1State(const juce::ValueTree &tree) {
  // v1 single-instrument format: activeInstrument plus top-level engine JSON
  // blobs ("engine"/"sf2", "b3", "ep", "fm", "va"). Map the active
  // instrument and its state into Slot 1; Slots 2-4 stay Empty.
  // masterGain is deliberately left alone: the v1 APVTS child (already
  // restored above) carries the user's saved value under the same param ID.
  applyInitMultiDefaults(false);

  const auto instrument = quadra::clampInstrument(
      static_cast<int>(tree.getProperty("activeInstrument", 0)));
  const auto engine = quadra::instrumentToEngineType(instrument);

  const char *stateKey = "engine";
  switch (instrument) {
  case quadra::Instrument::SoundFont:
    stateKey = "engine";
    break;
  case quadra::Instrument::B3Organ:
    stateKey = "b3";
    break;
  case quadra::Instrument::EpPiano:
    stateKey = "ep";
    break;
  case quadra::Instrument::FmSynth:
    stateKey = "fm";
    break;
  case quadra::Instrument::VaSynth:
    stateKey = "va";
    break;
  case quadra::Instrument::Count:
    break;
  }

  juce::String json = tree.getProperty(stateKey).toString();
  if (json.isEmpty() && instrument == quadra::Instrument::SoundFont)
    json = tree.getProperty("sf2").toString(); // alternate v1 key spelling

  juce::var engineState;
  if (json.isNotEmpty())
    engineState = juce::JSON::parse(json);

  setSlotEngine(0, engine);
  if (engineState.isObject())
    rack->applyEngineState(0, engine, engineState);
}

// ---------------------------------------------------------------------------
juce::AudioProcessorEditor *QuadraPluginProcessor::createEditor() {
  return new QuadraPluginEditor(*this);
}

juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() {
  return new QuadraPluginProcessor();
}
