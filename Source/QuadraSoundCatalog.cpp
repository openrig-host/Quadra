#include "QuadraSoundCatalog.h"

#include "FanfareConstants.h"
#include "QuadraMultiPreset.h"
#include "QuadraMultiRack.h"
#include "QuadraPluginProcessor.h"
#include "SoundLibrary/SoundLibraryStore.h"
#include "SoundLibrary/SoundLibraryUserPatches.h"
#include "Synth/SoundFont/ui/QuadraUserPatchIO.h"
#include "Synth/SynthConstants.h"
#include "Synth/SynthPresets.h"

namespace quadra {

namespace {

// Normalizes any engine-native category/name pair into the browser's fixed
// category list. Keyword order matters: specific families win over generic
// ones (electric piano before piano, pads before strings, leads before
// synths).
juce::String normalizeCategory(EngineType engine, bool isMulti,
                               const juce::String &nativeCategory,
                               const juce::String &name) {
  if (isMulti)
    return "Multis";
  if (engine == EngineType::B3Organ)
    return "Organs";
  if (engine == EngineType::EpPiano)
    return "Electric Piano";

  const juce::String text = (nativeCategory + " " + name).toLowerCase();
  const auto has = [&text](const char *k) { return text.contains(k); };

  if (has("electric piano") || has("clav") || has("rhodes") ||
      has("wurl") || has("e.piano") || has("epiano"))
    return "Electric Piano";
  if (has("organ") || has("drawbar") || has("accordion") || has("harmonium"))
    return "Organs";
  if (has("bass"))
    return "Bass";
  if (has("lead") || has("solo") || has("sfx") || has("fx") ||
      has("atmosphere"))
    return "Leads & FX";
  if (has("brass") || has("wind") || has("horn") || has("sax") ||
      has("trumpet") || has("trombone") || has("flute"))
    return "Brass & Winds";
  if (has("pad") || has("synth"))
    return "Synths & Pads";
  if (has("piano") || has("key") || has("bell") || has("mallet"))
    return "Piano & Keys";
  if (has("string") || has("orch") || has("choir") || has("voice") ||
      has("guitar") || has("pluck") || has("harp"))
    return "Strings & Orch";
  if (has("drum") || has("perc"))
    return "Bass"; // rhythm section
  return "Synths & Pads";
}

// Collects the ids stored in the user patches file so bundled patches
// merged into the store can be told apart from real user patches.
juce::StringArray readUserPatchIds(const juce::File &userFile) {
  juce::StringArray ids;
  if (!userFile.existsAsFile())
    return ids;
  const auto parsed = juce::JSON::parse(userFile);
  juce::var entries = parsed;
  if (auto *obj = parsed.getDynamicObject())
    entries = obj->getProperty("patches");
  if (const auto *arr = entries.getArray()) {
    for (const auto &v : *arr) {
      if (const auto *o = v.getDynamicObject()) {
        const juce::String id = o->getProperty("id").toString();
        if (id.isNotEmpty())
          ids.add(id);
      }
    }
  }
  return ids;
}

} // namespace

const juce::StringArray &QuadraSoundCatalog::categories() {
  static const juce::StringArray cats = {
      "Multis",         "Piano & Keys",  "Organs",
      "Electric Piano", "Synths & Pads", "Strings & Orch",
      "Brass & Winds",  "Bass",          "Leads & FX",
  };
  return cats;
}

std::vector<QuadraSoundEntry>
QuadraSoundCatalog::buildCatalog(QuadraPluginProcessor &proc) {
  std::vector<QuadraSoundEntry> out;
  out.reserve(800);

  // 1. Quadra Multis (factory + user .quadra.json).
  {
    const auto factory = preset::QuadraMultiPreset::listFactoryPresets();
    for (int i = 0; i < factory.size(); ++i) {
      QuadraSoundEntry e;
      e.name = factory[i].name;
      e.category = "Multis";
      e.provenance = "Factory";
      e.isMulti = true;
      e.engine = EngineType::Empty;
      e.enginePresetIndex = i;
      out.push_back(std::move(e));
    }
    for (const auto &info : preset::QuadraMultiPreset::listUserPresets()) {
      QuadraSoundEntry e;
      e.name = info.name;
      e.category = "Multis";
      e.provenance = "User";
      e.isMulti = true;
      e.isUser = true;
      e.engine = EngineType::Empty;
      e.userFile = info.file;
      out.push_back(std::move(e));
    }
  }

  // 2. Tapedeck (SoundFont) patches: bundled + user, via the live patch
  // store (resolves portable library paths).
  {
    auto &store = Fanfare::UserSoundPatchStore::getInstance();
    store.refresh(Fanfare::SoundLibraryStore::getInstance().libraryRoot());
    const juce::StringArray userIds = readUserPatchIds(store.patchesFile());
    const auto patches = store.patches();
    for (int i = 0; i < (int)patches.size(); ++i) {
      const auto &p = patches[(size_t)i];
      QuadraSoundEntry e;
      e.name = p.name;
      e.category = normalizeCategory(EngineType::SoundFont, false,
                                     p.categoryToken, p.name);
      e.isUser = userIds.contains(p.id);
      e.provenance = e.isUser
                         ? juce::String("User")
                         : (p.bankName.isNotEmpty() ? p.bankName
                                                    : juce::String("Fanfare"));
      e.engine = EngineType::SoundFont;
      e.enginePresetIndex = i;
      if (e.isUser)
        e.userFile = store.patchesFile();
      out.push_back(std::move(e));
    }
  }

  // 3. B3 Organ: the live engine's preset catalog (factory + user).
  {
    auto &b3 = proc.getRack().getB3Engine(0);
    b3.refreshPresetCatalog();
    const auto &catalog = b3.getPresetCatalog();
    for (int i = 0; i < (int)catalog.size(); ++i) {
      const auto &p = catalog[(size_t)i];
      QuadraSoundEntry e;
      e.name = p.name;
      e.category = "Organs";
      e.provenance = p.isUser ? juce::String("User") : p.provenance;
      e.isUser = p.isUser;
      e.engine = EngineType::B3Organ;
      e.enginePresetIndex = i;
      e.userFile = p.file;
      out.push_back(std::move(e));
    }
  }

  // 4. Electric Piano: the live engine's preset catalog (factory + user).
  {
    auto &ep = proc.getRack().getEpEngine(0);
    ep.refreshPresetCatalog();
    const auto &catalog = ep.getPresetCatalog();
    for (int i = 0; i < (int)catalog.size(); ++i) {
      const auto &p = catalog[(size_t)i];
      QuadraSoundEntry e;
      e.name = p.name;
      e.category = "Electric Piano";
      e.provenance = p.isUser ? juce::String("User") : p.provenance;
      e.isUser = p.isUser;
      e.engine = EngineType::EpPiano;
      e.enginePresetIndex = i;
      e.userFile = p.file;
      out.push_back(std::move(e));
    }
  }

  // 5. Poloshirt FM: the live engine's preset catalog (558 factory voices
  // with DX7/DX100/TX81Z provenance + user + imported sysex banks).
  {
    auto &fm = proc.getRack().getFmEngine(0);
    fm.refreshPresetCatalog();
    const auto &catalog = fm.getPresetCatalog();
    for (int i = 0; i < (int)catalog.size(); ++i) {
      const auto &p = catalog[(size_t)i];
      QuadraSoundEntry e;
      e.name = p.name;
      e.category = normalizeCategory(EngineType::FmSynth, false, p.category,
                                     p.name);
      e.provenance = p.provenance.isNotEmpty() ? p.provenance
                                               : juce::String("Poloshirt");
      e.isUser = p.isUser;
      e.engine = EngineType::FmSynth;
      e.enginePresetIndex = i;
      e.userFile = p.userFile;
      out.push_back(std::move(e));
    }
  }

  // 6. Hairspray VA: factory preset bank + user preset directory.
  {
    const auto &presets = FanfareSynthProcessor::factoryPresets();
    for (int i = 0; i < presets.size(); ++i) {
      const auto &v = presets[i];
      if (!v.isObject())
        continue;
      QuadraSoundEntry e;
      e.name = v.getProperty("name", "").toString();
      if (e.name.isEmpty())
        continue;
      e.category = normalizeCategory(EngineType::VaSynth, false,
                                     v.getProperty("cat", "").toString(),
                                     e.name);
      e.provenance = "Hairspray";
      e.engine = EngineType::VaSynth;
      e.enginePresetIndex = i;
      out.push_back(std::move(e));
    }
    const auto dir = FanfareConstants::getAppDirectory().getChildFile(
        FanfareSynth::StateSchema::kUserPresetsSubdir);
    if (dir.isDirectory()) {
      for (const auto &f :
           dir.findChildFiles(juce::File::findFiles, false, "*.json")) {
        QuadraSoundEntry e;
        e.name = f.getFileNameWithoutExtension();
        e.category = normalizeCategory(EngineType::VaSynth, false, "",
                                       e.name);
        e.provenance = "User";
        e.isUser = true;
        e.engine = EngineType::VaSynth;
        e.userFile = f;
        out.push_back(std::move(e));
      }
    }
  }

  return out;
}

bool QuadraSoundCatalog::loadEntry(QuadraPluginProcessor &proc, int targetSlot,
                                   const QuadraSoundEntry &entry) {
  if (targetSlot < 0 || targetSlot >= kNumSlots)
    return false;

  // Multis replace the whole 4-slot performance.
  if (entry.isMulti) {
    preset::MultiPresetInfo info;
    info.name = entry.name;
    info.isFactory = !entry.isUser;
    info.file = entry.userFile;
    if (!info.isFactory && !info.file.existsAsFile())
      return false;
    return preset::QuadraMultiPreset::applyPreset(proc, info);
  }

  if (entry.engine == EngineType::Empty || entry.engine == EngineType::Count)
    return false;

  // Switch the target slot to the entry's engine, then load the preset on
  // that slot's live engine instance.
  proc.setSlotEngine(targetSlot, entry.engine);
  auto &rack = proc.getRack();
  bool ok = false;

  switch (entry.engine) {
  case EngineType::SoundFont: {
    auto &sf = rack.getSoundFontEngine(targetSlot);
    auto &store = Fanfare::UserSoundPatchStore::getInstance();
    store.refresh(Fanfare::SoundLibraryStore::getInstance().libraryRoot());
    const auto patches = store.patches();
    const Fanfare::UserSoundPatch *found = nullptr;
    if (entry.enginePresetIndex >= 0 &&
        entry.enginePresetIndex < (int)patches.size() &&
        patches[(size_t)entry.enginePresetIndex].name == entry.name)
      found = &patches[(size_t)entry.enginePresetIndex];
    if (found == nullptr)
      for (const auto &p : patches)
        if (p.name.equalsIgnoreCase(entry.name)) {
          found = &p;
          break;
        }
    if (found == nullptr)
      break;
    const juce::File sf2(found->sf2Path);
    if (!sf2.existsAsFile())
      break; // sound library pack not downloaded on this machine
    sf.enabled.store(true, std::memory_order_release);
    sf.applyState(Fanfare::QuadraUserPatchIO::buildProcessorState(*found, sf2));
    ok = true;
    break;
  }

  case EngineType::B3Organ: {
    auto &b3 = rack.getB3Engine(targetSlot);
    b3.enabled.store(true, std::memory_order_release);
    b3.refreshPresetCatalog();
    const auto &catalog = b3.getPresetCatalog();
    int match = -1;
    for (int i = 0; i < (int)catalog.size(); ++i)
      if (catalog[(size_t)i].name.equalsIgnoreCase(entry.name) &&
          catalog[(size_t)i].isUser == entry.isUser) {
        match = i;
        break;
      }
    if (match < 0)
      for (int i = 0; i < (int)catalog.size(); ++i)
        if (catalog[(size_t)i].name.equalsIgnoreCase(entry.name)) {
          match = i;
          break;
        }
    if (match >= 0) {
      b3.loadPresetAtIndex(match);
      ok = true;
    }
    break;
  }

  case EngineType::EpPiano: {
    auto &ep = rack.getEpEngine(targetSlot);
    ep.enabled.store(true, std::memory_order_release);
    ep.refreshPresetCatalog();
    const auto &catalog = ep.getPresetCatalog();
    int match = -1;
    for (int i = 0; i < (int)catalog.size(); ++i)
      if (catalog[(size_t)i].name.equalsIgnoreCase(entry.name) &&
          catalog[(size_t)i].isUser == entry.isUser) {
        match = i;
        break;
      }
    if (match < 0)
      for (int i = 0; i < (int)catalog.size(); ++i)
        if (catalog[(size_t)i].name.equalsIgnoreCase(entry.name)) {
          match = i;
          break;
        }
    if (match >= 0) {
      ep.loadPresetAtIndex(match);
      ok = true;
    }
    break;
  }

  case EngineType::FmSynth: {
    auto &fm = rack.getFmEngine(targetSlot);
    fm.enabled.store(true, std::memory_order_release);
    fm.refreshPresetCatalog();
    const auto &catalog = fm.getPresetCatalog();
    int match = -1;
    // Prefer an exact name + provenance match (DX7/DX100/TX81Z voices can
    // share names), then fall back to name only.
    for (int i = 0; i < (int)catalog.size(); ++i)
      if (catalog[(size_t)i].name.equalsIgnoreCase(entry.name) &&
          (entry.provenance.isEmpty() ||
           catalog[(size_t)i].provenance.equalsIgnoreCase(entry.provenance))) {
        match = i;
        break;
      }
    if (match < 0)
      for (int i = 0; i < (int)catalog.size(); ++i)
        if (catalog[(size_t)i].name.equalsIgnoreCase(entry.name)) {
          match = i;
          break;
        }
    if (match >= 0) {
      fm.loadPresetAtIndex(match);
      ok = true;
    }
    break;
  }

  case EngineType::VaSynth: {
    auto &va = rack.getVaEngine(targetSlot);
    va.enabled.store(true, std::memory_order_release);
    if (entry.isUser && entry.userFile.existsAsFile()) {
      const auto parsed = juce::JSON::parse(entry.userFile);
      if (parsed.isObject()) {
        va.applyState(parsed, true);
        va.setPresetMetadata(entry.name, false);
        ok = true;
      }
      break;
    }
    const auto &presets = FanfareSynthProcessor::factoryPresets();
    for (const auto &v : presets)
      if (v.isObject() &&
          v.getProperty("name", "").toString().equalsIgnoreCase(entry.name)) {
        va.applyPreset(v);
        ok = true;
        break;
      }
    break;
  }

  case EngineType::Empty:
  case EngineType::Count:
    break;
  }

  if (ok)
    proc.sendChangeMessage();
  return ok;
}

} // namespace quadra
