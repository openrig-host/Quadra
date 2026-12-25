#pragma once

#include <JuceHeader.h>

#include <vector>

#include "QuadraSlotConfig.h"

class QuadraPluginProcessor;

namespace quadra {

// One playable entry in the unified cross-engine SOUNDS browser.
// The catalog is built and queried on the message thread only; nothing in
// this struct is ever touched from processBlock.
struct QuadraSoundEntry {
  juce::String name;
  // Normalized into the browser's fixed category list (see
  // QuadraSoundCatalog::categories()): Multis, Piano & Keys, Organs,
  // Electric Piano, Synths & Pads, Strings & Orch, Brass & Winds, Bass,
  // Leads & FX.
  juce::String category;
  // Factory, User, DX7, DX100, TX81Z, Doo-B, HotelBar, Hairspray, or the
  // Tapedeck bank name.
  juce::String provenance;
  bool isMulti = false;
  bool isUser = false;
  EngineType engine = EngineType::Empty; // Empty for Multis (isMulti)
  // Index into the engine's own catalog/source array at build time
  // (B3/EP/FM preset catalog, VA factory preset array, Tapedeck patch
  // store, factory multi list). -1 when not applicable. loadEntry()
  // re-validates by name so stale indices never load the wrong sound.
  int enginePresetIndex = -1;
  juce::File userFile; // user preset/patch file where applicable
};

// Unified cross-engine sound catalog for the SOUNDS browser.
// Aggregates playable entries from all 5 live Fanfare engines plus Quadra
// Multis into one flat list, and loads an entry into any target slot.
// Every function here is message-thread only: catalog scanning, preset
// file parsing and engine preset loading never run on the audio thread.
class QuadraSoundCatalog {
public:
  // Fixed normalized category list shown in the filter rail.
  static const juce::StringArray &categories();

  // Builds the flat entry list: Multis + Tapedeck patches + B3 + EP + FM
  // + VA presets. Refreshes the live engines' preset catalogs first so
  // freshly added user presets appear. Message thread only.
  static std::vector<QuadraSoundEntry> buildCatalog(QuadraPluginProcessor &proc);

  // Loads an entry into targetSlot: Multis apply through QuadraMultiPreset;
  // engine entries switch the slot's engine, ensure it is enabled, load the
  // preset on that slot's live engine instance and broadcast a change
  // message so the UI refreshes immediately. Returns false when the entry
  // cannot be resolved (e.g. a Tapedeck patch whose SF2 is not downloaded).
  // Message thread only.
  static bool loadEntry(QuadraPluginProcessor &proc, int targetSlot,
                        const QuadraSoundEntry &entry);
};

} // namespace quadra
