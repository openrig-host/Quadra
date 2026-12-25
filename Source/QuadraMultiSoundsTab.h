#pragma once

#include <JuceHeader.h>

#include <functional>
#include <vector>

#include "QuadraSoundCatalog.h"
#include "QuadraSlotConfig.h"

class QuadraPluginProcessor;

namespace quadra::ui {

// SOUNDS sub-tab (tab 0) of the MULTI workspace: the unified cross-engine
// sound browser. Layout:
//   - Top target-slot strip (44 px): 4 clickable slot cards with colored
//     accent rails + a right-aligned Edit Slot button (double-clicking a
//     card also jumps to that slot's faceplate via onEditSlot).
//   - Left filter rail (186 px): engine pills (All, Multis, Tapedeck,
//     B3 Organ, E-Piano, Poloshirt FM, Hairspray VA) and category pills.
//   - Right panel: search field, live match count, User Only toggle,
//     Clear button and a scrollable sound list (34 px rows with engine
//     badge, name, category + provenance and a Load pill). Clicking a row
//     or pressing Enter loads the sound into the target slot.
//
// All catalog scanning and preset loading happens on the message thread.
class QuadraMultiSoundsTab : public juce::Component,
                             private juce::Timer {
public:
  QuadraMultiSoundsTab(QuadraPluginProcessor &proc,
                       std::function<void(int)> onEditSlot);
  ~QuadraMultiSoundsTab() override;

  void paint(juce::Graphics &g) override;
  void resized() override;
  void mouseDown(const juce::MouseEvent &e) override;
  void mouseDoubleClick(const juce::MouseEvent &e) override;

  void refreshLabels(); // live i18n language change

  // --- Test hooks ---------------------------------------------------------
  int getTargetSlot() const noexcept { return targetSlot; }
  void setTargetSlot(int slot);
  int getTotalCount() const noexcept { return (int)entries.size(); }
  int getFilteredCount() const noexcept { return (int)filtered.size(); }
  void setSearchText(const juce::String &text);
  // -1 = All, 0 = Multis, 1..5 = quadra::EngineType value.
  void setEngineFilter(int filter);
  // -1 = All, 0..8 = index into QuadraSoundCatalog::categories().
  void setCategoryFilter(int filter);
  void setUserOnly(bool shouldBeUserOnly);
  // Loads the currently selected row into the target slot (Enter key path).
  bool loadSelectedRow();
  // Direct row load used by the list model (single click / Load pill).
  bool loadRow(int row);

  static constexpr int kStripHeight = 44;
  static constexpr int kRailWidth = 186;
  static constexpr int kRowHeight = 34;

private:
  class SoundListModel;
  class SoundsListBox;

  void timerCallback() override;
  void reapplyFilters();
  juce::Rectangle<int> slotCardBounds(int slot) const;
  int slotCardAt(juce::Point<int> pos) const;

  QuadraPluginProcessor &proc;
  std::function<void(int)> onEditSlot;

  std::vector<QuadraSoundEntry> entries;
  juce::Array<int> filtered; // indices into entries

  int targetSlot = 0;
  int engineFilter = -1;   // -1 All, 0 Multis, 1..5 EngineType
  int categoryFilter = -1; // -1 All, 0..8 categories()
  bool userOnly = false;

  juce::TextButton editSlotButton;
  juce::TextButton enginePills[7];   // All, Multis, 5 engines
  juce::TextButton categoryPills[10]; // All + 9 categories
  juce::TextEditor searchBox;
  juce::Label countLabel;
  juce::ToggleButton userOnlyToggle;
  juce::TextButton clearButton;
  juce::Label emptyLabel;
  std::unique_ptr<SoundsListBox> listBox;
  std::unique_ptr<SoundListModel> listModel;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(QuadraMultiSoundsTab)
};

} // namespace quadra::ui
