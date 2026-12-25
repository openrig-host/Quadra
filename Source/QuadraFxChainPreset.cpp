#include "QuadraFxChainPreset.h"

#include "FanfareConstants.h"
#include "QuadraFxRack.h"
#include "QuadraSlotConfig.h"

namespace quadra::preset {

namespace {

const juce::StringArray &factoryNames() {
  static const juce::StringArray names = {
      "Init - Empty",
      "80s Juno Chorus",
      "Tempo Ping-Pong Echo",
      "Studio Hall Reverb",
      "Warm Tape & Room",
      "Lush Shimmer Stack",
  };
  return names;
}

juce::var makeModule(quadra::FxModuleType type, bool bypass = false,
                     float p0 = 0.0f, float p1 = 0.0f, float p2 = 0.0f,
                     float p3 = 0.0f) {
  auto *m = new juce::DynamicObject();
  m->setProperty("type", quadra::fxModuleTypeToString(type));
  m->setProperty("bypass", bypass);
  m->setProperty("p0", static_cast<double>(p0));
  m->setProperty("p1", static_cast<double>(p1));
  m->setProperty("p2", static_cast<double>(p2));
  m->setProperty("p3", static_cast<double>(p3));
  return juce::var(m);
}

juce::var makeModuleWithDefaults(quadra::FxModuleType type) {
  const auto d = quadra::fxModuleDefaultParams(type);
  return makeModule(type, false, d[0], d[1], d[2], d[3]);
}

juce::var makeChain(const juce::String &name,
                    std::initializer_list<juce::var> moduleVars) {
  auto *c = new juce::DynamicObject();
  c->setProperty("schemaVersion", 1);
  c->setProperty("name", name);

  juce::Array<juce::var> modules;
  for (const auto &m : moduleVars)
    modules.add(m);
  while (modules.size() < quadra::kFxModulesPerRack)
    modules.add(makeModule(quadra::FxModuleType::Empty));
  c->setProperty("modules", juce::var(modules));
  return juce::var(c);
}

juce::var getFactoryChainState(int factoryIndex) {
  using quadra::FxModuleType;
  switch (factoryIndex) {
    case 0:
      return makeChain(factoryNames()[0], {});
    case 1:
      // 80s Juno Chorus: JunoChorus -> Eq3Band (default Aux 1).
      return makeChain(factoryNames()[1],
                       {makeModuleWithDefaults(FxModuleType::JunoChorus),
                        makeModuleWithDefaults(FxModuleType::Eq3Band)});
    case 2:
      // Tempo Ping-Pong Echo: synced PingPongDelay -> Eq3Band (default Aux 2).
      return makeChain(factoryNames()[2],
                       {makeModule(FxModuleType::PingPongDelay, false,
                                   0.30f, 375.0f, 0.32f, 1.0f),
                        makeModuleWithDefaults(FxModuleType::Eq3Band)});
    case 3:
      // Studio Hall Reverb: LushReverb -> Eq3Band (default Aux 3).
      return makeChain(factoryNames()[3],
                       {makeModuleWithDefaults(FxModuleType::LushReverb),
                        makeModuleWithDefaults(FxModuleType::Eq3Band)});
    case 4:
      // Warm Tape & Room: TubeDrive -> LushReverb -> BusComp.
      return makeChain(factoryNames()[4],
                       {makeModuleWithDefaults(FxModuleType::TubeDrive),
                        makeModule(FxModuleType::LushReverb, false,
                                   0.28f, 0.55f, 0.45f, 0.0f),
                        makeModuleWithDefaults(FxModuleType::BusComp)});
    case 5:
      // Lush Shimmer Stack: Chorus -> Delay -> Reverb -> EQ.
      return makeChain(factoryNames()[5],
                       {makeModuleWithDefaults(FxModuleType::JunoChorus),
                        makeModule(FxModuleType::PingPongDelay, false,
                                   0.22f, 480.0f, 0.28f, 1.0f),
                        makeModule(FxModuleType::LushReverb, false,
                                   0.40f, 0.70f, 0.35f, 0.0f),
                        makeModuleWithDefaults(FxModuleType::Eq3Band)});
    default:
      return {};
  }
}

juce::String sanitizeFileName(const juce::String &name) {
  juce::String result = name;
  for (const auto ch : juce::String("\\/:*?\"<>|"))
    result = result.replaceCharacter(ch, '-');
  return result.trim().isEmpty() ? juce::String("Chain") : result.trim();
}

} // namespace

juce::File &QuadraFxChainPreset::userDirectoryOverride() {
  static juce::File overrideDir;
  return overrideDir;
}

juce::File QuadraFxChainPreset::getUserPresetDirectory() {
  if (userDirectoryOverride().exists())
    return userDirectoryOverride();
  return FanfareConstants::getAppDirectory().getChildFile("quadra_fx_chains");
}

void QuadraFxChainPreset::setUserDirectoryOverride(const juce::File &dir) {
  userDirectoryOverride() = dir;
}

juce::Array<FxChainPresetInfo> QuadraFxChainPreset::listFactoryPresets() {
  juce::Array<FxChainPresetInfo> result;
  for (const auto &name : factoryNames())
    result.add({name, true, {}});
  return result;
}

juce::Array<FxChainPresetInfo> QuadraFxChainPreset::listUserPresets() {
  juce::Array<FxChainPresetInfo> result;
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
    juce::String name = f.getFileName();
    const juce::String suffix = "." + juce::String(kFileExtension);
    if (name.endsWithIgnoreCase(suffix))
      name = name.dropLastCharacters(suffix.length());
    result.add({name, false, f});
  }
  return result;
}

juce::Array<FxChainPresetInfo> QuadraFxChainPreset::listAllPresets() {
  auto result = listFactoryPresets();
  result.addArray(listUserPresets());
  return result;
}

int QuadraFxChainPreset::getDefaultFactoryIndexForRack(int rackIndex) {
  // Aux 1 = 80s Juno Chorus, Aux 2 = Tempo Ping-Pong Echo,
  // Aux 3 = Studio Hall Reverb.
  if (rackIndex >= 0 && rackIndex < 3)
    return rackIndex + 1;
  return 0;
}

juce::var QuadraFxChainPreset::captureRackState(const QuadraFxRack &rack,
                                                 const juce::String &name) {
  auto *c = new juce::DynamicObject();
  c->setProperty("schemaVersion", 1);
  c->setProperty("name", name);

  juce::Array<juce::var> modules;
  for (int i = 0; i < quadra::kFxModulesPerRack; ++i) {
    const auto &m = rack.module(i);
    auto *obj = new juce::DynamicObject();
    obj->setProperty("type", quadra::fxModuleTypeToString(
                                 quadra::clampFxModuleType(
                                     m.type.load(std::memory_order_relaxed))));
    obj->setProperty("bypass", m.bypass.load(std::memory_order_relaxed));
    obj->setProperty("p0", static_cast<double>(m.p0.load(std::memory_order_relaxed)));
    obj->setProperty("p1", static_cast<double>(m.p1.load(std::memory_order_relaxed)));
    obj->setProperty("p2", static_cast<double>(m.p2.load(std::memory_order_relaxed)));
    obj->setProperty("p3", static_cast<double>(m.p3.load(std::memory_order_relaxed)));
    modules.add(juce::var(obj));
  }
  c->setProperty("modules", juce::var(modules));
  return juce::var(c);
}

bool QuadraFxChainPreset::applyRackState(QuadraFxRack &rack,
                                          const juce::var &state,
                                          juce::String *outName) {
  const auto *obj = state.getDynamicObject();
  if (obj == nullptr)
    return false;

  if (outName != nullptr)
    *outName = obj->getProperty("name").toString();

  const auto modulesVar = obj->getProperty("modules");
  const auto *modulesArray = modulesVar.getArray();
  if (modulesArray == nullptr)
    return false;

  for (int i = 0; i < quadra::kFxModulesPerRack; ++i) {
    auto &m = rack.module(i);
    if (i >= modulesArray->size()) {
      rack.setModuleType(i, quadra::FxModuleType::Empty);
      m.bypass.store(false, std::memory_order_release);
      continue;
    }
    const auto *mo = (*modulesArray)[i].getDynamicObject();
    if (mo == nullptr)
      continue;
    const auto type = quadra::fxModuleTypeFromString(
        mo->getProperty("type").toString());
    rack.setModuleType(i, type);
    m.bypass.store(static_cast<bool>(mo->getProperty("bypass")),
                   std::memory_order_release);
    // Only override params when the preset actually carries them, so a
    // type-only entry keeps the per-type defaults set by setModuleType.
    if (mo->hasProperty("p0"))
      m.p0.store(static_cast<float>(static_cast<double>(mo->getProperty("p0"))),
                 std::memory_order_release);
    if (mo->hasProperty("p1"))
      m.p1.store(static_cast<float>(static_cast<double>(mo->getProperty("p1"))),
                 std::memory_order_release);
    if (mo->hasProperty("p2"))
      m.p2.store(static_cast<float>(static_cast<double>(mo->getProperty("p2"))),
                 std::memory_order_release);
    if (mo->hasProperty("p3"))
      m.p3.store(static_cast<float>(static_cast<double>(mo->getProperty("p3"))),
                 std::memory_order_release);
  }

  rack.reset();
  return true;
}

bool QuadraFxChainPreset::applyPreset(QuadraFxRack &rack,
                                       const FxChainPresetInfo &info) {
  juce::var state;
  juce::String name = info.name;
  if (info.isFactory) {
    const int index = factoryNames().indexOf(info.name);
    if (index < 0)
      return false;
    state = getFactoryChainState(index);
  } else {
    if (!info.file.existsAsFile())
      return false;
    state = juce::JSON::parse(info.file.loadFileAsString());
  }
  if (applyRackState(rack, state, &name)) {
    rack.chainName = name;
    return true;
  }
  return false;
}

juce::File QuadraFxChainPreset::saveCurrentAs(QuadraFxRack &rack,
                                               const juce::String &name) {
  const auto dir = getUserPresetDirectory();
  if (!dir.exists() && !dir.createDirectory().wasOk())
    return {};

  const auto file =
      dir.getChildFile(sanitizeFileName(name) + "." + kFileExtension);
  if (!file.replaceWithText(
          juce::JSON::toString(captureRackState(rack, name))))
    return {};
  rack.chainName = name;
  return file;
}

} // namespace quadra::preset
