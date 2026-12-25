#include "QuadraMultiPreset.h"

#include <map>
#include <memory>

#include "FanfareConstants.h"
#include "QuadraPluginProcessor.h"
#include "QuadraSlotConfig.h"

namespace quadra::preset {

namespace {

juce::var makeSlot(quadra::EngineType engine, float level = 0.80f,
                   float pan = 0.0f, bool mute = false, bool solo = false,
                   int midiChannel = 0, int keyLow = 0, int keyHigh = 127,
                   int transpose = 0, bool sustainEnabled = true,
                   bool modWheelEnabled = true, bool ccEnabled = true,
                   const juce::var &engineState = juce::var()) {
  auto *s = new juce::DynamicObject();
  s->setProperty("engine", quadra::engineTypeToString(engine));
  s->setProperty("level", static_cast<double>(level));
  s->setProperty("pan", static_cast<double>(pan));
  s->setProperty("mute", mute);
  s->setProperty("solo", solo);
  s->setProperty("midiChannel", midiChannel);
  s->setProperty("keyLow", keyLow);
  s->setProperty("keyHigh", keyHigh);
  s->setProperty("transpose", transpose);
  s->setProperty("sustainEnabled", sustainEnabled);
  s->setProperty("modWheelEnabled", modWheelEnabled);
  s->setProperty("ccEnabled", ccEnabled);
  if (engineState.isObject())
    s->setProperty("engineState", engineState);
  return juce::var(s);
}

// Captures the full engine state of a flagship B3 factory preset so factory
// multis can embed it as the slot's engineState. The temporary processor is
// heap-allocated (B3OrganProcessor is ~1 MB, never stack-allocated) and the
// result is cached per preset name; factory presets are only built on the
// message thread. "enabled" is forced on so the slot's engine stays powered
// (a fresh processor defaults to powered-off).
juce::var captureB3FactoryPreset(const juce::String &presetName) {
  static std::map<juce::String, juce::var> cache;
  if (const auto it = cache.find(presetName); it != cache.end())
    return it->second;
  auto b3 = std::make_unique<B3OrganProcessor>();
  b3->loadPresetByName(presetName);
  juce::var state = b3->getState();
  if (auto *obj = state.getDynamicObject())
    obj->setProperty("enabled", true);
  cache[presetName] = state;
  return state;
}

// B3 organ slot preloaded with one of the flagship factory presets
// ("Crowded Home", "Basic Ballad", "Tastefully Heavy").
juce::var makeB3Slot(const juce::String &factoryPreset, float level = 0.80f,
                     int midiChannel = 0, int keyLow = 0, int keyHigh = 127,
                     bool sustainEnabled = true, bool modWheelEnabled = true,
                     bool ccEnabled = true) {
  return makeSlot(quadra::EngineType::B3Organ, level, 0.0f, false, false,
                  midiChannel, keyLow, keyHigh, 0, sustainEnabled,
                  modWheelEnabled, ccEnabled,
                  captureB3FactoryPreset(factoryPreset));
}

juce::var makeMulti(const juce::String &name,
                    std::initializer_list<juce::var> slotVars,
                    int selectedSlot = 0, double masterGain = 0.80) {
  auto *m = new juce::DynamicObject();
  m->setProperty("schemaVersion", 2);
  m->setProperty("multiName", name);
  m->setProperty("selectedSlot", selectedSlot);
  m->setProperty("masterGain", masterGain);

  juce::Array<juce::var> slots;
  for (const auto &s : slotVars)
    slots.add(s);
  while (slots.size() < quadra::kNumSlots)
    slots.add(makeSlot(quadra::EngineType::Empty));
  m->setProperty("slots", juce::var(slots));
  return juce::var(m);
}

const juce::StringArray &factoryNames() {
  static const juce::StringArray names = {
      "Init - Tapedeck",
      "Init - B3 Organ",
      "Init - Electric Piano",
      "Init - Poloshirt FM",
      "Init - Hairspray VA",
      "Gospel Split - B3 + EP",
      "80s Ballad Layer - EP + FM + VA Pad",
      "4-Channel DAW Multi",
  };
  return names;
}

juce::String sanitizeFileName(const juce::String &name) {
  juce::String result = name;
  for (const auto ch : juce::String("\\/:*?\"<>|"))
    result = result.replaceCharacter(ch, '-');
  return result.trim().isEmpty() ? juce::String("Multi") : result.trim();
}

} // namespace

juce::File &QuadraMultiPreset::userDirectoryOverride() {
  static juce::File overrideDir;
  return overrideDir;
}

juce::File QuadraMultiPreset::getUserPresetDirectory() {
  if (userDirectoryOverride().exists())
    return userDirectoryOverride();
  return FanfareConstants::getAppDirectory().getChildFile("quadra_multis");
}

void QuadraMultiPreset::setUserDirectoryOverride(const juce::File &dir) {
  userDirectoryOverride() = dir;
}

juce::Array<MultiPresetInfo> QuadraMultiPreset::listFactoryPresets() {
  juce::Array<MultiPresetInfo> result;
  for (const auto &name : factoryNames())
    result.add({name, true, {}});
  return result;
}

juce::Array<MultiPresetInfo> QuadraMultiPreset::listUserPresets() {
  juce::Array<MultiPresetInfo> result;
  const auto dir = getUserPresetDirectory();
  if (!dir.isDirectory())
    return result;

  juce::Array<juce::File> files;
  dir.findChildFiles(files, juce::File::findFiles, false,
                     juce::String("*.") + kFileExtension);
  std::sort(files.begin(), files.end(),
            [](const juce::File &a, const juce::File &b) {
              return a.getFileName() < b.getFileName();
            });
  for (const auto &f : files) {
    // Compound extension: strip the full ".quadra.json" suffix.
    juce::String name = f.getFileName();
    const juce::String suffix = "." + juce::String(kFileExtension);
    if (name.endsWithIgnoreCase(suffix))
      name = name.dropLastCharacters(suffix.length());
    result.add({name, false, f});
  }
  return result;
}

juce::Array<MultiPresetInfo> QuadraMultiPreset::listAllPresets() {
  auto result = listFactoryPresets();
  result.addArray(listUserPresets());
  return result;
}

juce::var QuadraMultiPreset::getFactoryPresetState(int factoryIndex) {
  using quadra::EngineType;
  switch (factoryIndex) {
  case 0:
    return makeMulti(factoryNames()[0], {makeSlot(EngineType::SoundFont)});
  case 1:
    // Flagship B3 factory preset loaded out of the box.
    return makeMulti(factoryNames()[1],
                     {makeB3Slot("Crowded Home")});
  case 2:
    return makeMulti(factoryNames()[2], {makeSlot(EngineType::EpPiano)});
  case 3:
    return makeMulti(factoryNames()[3], {makeSlot(EngineType::FmSynth)});
  case 4:
    return makeMulti(factoryNames()[4], {makeSlot(EngineType::VaSynth)});
  case 5:
    // Gospel Split: B3 organ on C-2..B3 (0..59), E-piano on C4..G8 (60..127).
    // Per-slot MIDI filters: the organ keeps the mod wheel (Leslie fast/slow)
    // and drawbar CCs but ignores the sustain pedal; the piano keeps the
    // sustain pedal and ignores mod wheel / other CCs.
    return makeMulti(factoryNames()[5],
                     {makeB3Slot("Tastefully Heavy", 0.80f, 0, 0, 59,
                                 false, true, true),
                      makeSlot(EngineType::EpPiano, 0.80f, 0.0f, false, false,
                               0, 60, 127, 0, true, false, false)});
  case 6:
    // 80s Ballad Layer: EP + Poloshirt FM + Hairspray VA pad. The piano lead
    // keeps the sustain pedal only; the synths keep pedal + mod wheel for
    // expression and block stray CCs so one knob never tweaks the layer.
    return makeMulti(factoryNames()[6],
                     {makeSlot(EngineType::EpPiano, 0.80f, 0.0f, false, false,
                               0, 0, 127, 0, true, false, false),
                      makeSlot(EngineType::FmSynth, 0.65f, 0.0f, false, false,
                               0, 0, 127, 0, true, true, false),
                      makeSlot(EngineType::VaSynth, 0.55f, 0.0f, false, false,
                               0, 0, 127, 0, true, true, false)});
  case 7:
    // 4-Channel DAW Multi: one engine per MIDI channel (multi-timbral, so
    // the per-slot MIDI filters stay at their pass-through defaults).
    return makeMulti(factoryNames()[7],
                     {makeSlot(EngineType::SoundFont, 0.80f, 0.0f, false,
                               false, 1),
                      makeB3Slot("Basic Ballad", 0.80f, 2),
                      makeSlot(EngineType::EpPiano, 0.80f, 0.0f, false, false,
                               3),
                      makeSlot(EngineType::VaSynth, 0.80f, 0.0f, false, false,
                               4)});
  default:
    return {};
  }
}

bool QuadraMultiPreset::applyPreset(QuadraPluginProcessor &proc,
                                    const MultiPresetInfo &info) {
  juce::var state;
  if (info.isFactory) {
    const int index = factoryNames().indexOf(info.name);
    if (index < 0)
      return false;
    state = getFactoryPresetState(index);
  } else {
    if (!info.file.existsAsFile())
      return false;
    state = juce::JSON::parse(info.file.loadFileAsString());
  }
  return proc.applyMultiPresetState(state);
}

juce::File QuadraMultiPreset::saveCurrentAs(QuadraPluginProcessor &proc,
                                            const juce::String &name) {
  const auto dir = getUserPresetDirectory();
  if (!dir.exists() && !dir.createDirectory().wasOk())
    return {};

  juce::var state = proc.captureMultiState();
  if (auto *obj = state.getDynamicObject())
    obj->setProperty("multiName", name);

  const auto file =
      dir.getChildFile(sanitizeFileName(name) + "." + kFileExtension);
  if (!file.replaceWithText(juce::JSON::toString(state)))
    return {};
  proc.setMultiName(name);
  return file;
}

} // namespace quadra::preset
