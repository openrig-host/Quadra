#pragma once

#include <JuceHeader.h>

#include <array>
#include <functional>
#include <memory>

#include "QuadraBrandMark.h"
#include "QuadraSlotConfig.h"

class QuadraPluginProcessor;

namespace quadra::ui {

// Slim top navigation bar (~48 px, Phase 4): morphing brand mark on the
// left, the multi preset cluster (`<` [name v] `>` Save Init) center-left,
// the view selector tabs `[ 1 ] [ 2 ] [ 3 ] [ 4 ] | [ MULTI ]` in the
// center (status dot per non-empty slot, amber underline on the active
// view) and the master volume fader + stereo peak meter on the right.
//
// Clicking a tab reports through onViewSelected (0..3 = slot faceplate,
// kMultiViewIndex = the MULTI workspace). All controls write through the
// processor and re-sync from the atomics on a 30 Hz timer. All
// user-visible strings are wrapped in TR_ID for live i18n rebuilds.
class QuadraSlotBar : public juce::Component,
                      private juce::Timer {
public:
  explicit QuadraSlotBar(QuadraPluginProcessor &proc);
  ~QuadraSlotBar() override;

  void paint(juce::Graphics &g) override;
  void resized() override;

  void selectSlot(int slot);
  void showRoutingPopover(int slot);

  void refreshLabels();        // live i18n language change
  void refreshFromProcessor(); // sync every control from the atomics
  void refreshPresetList();    // rebuild the multi preset combo

  // View tab state (0..3 = slot faceplates, kMultiViewIndex = MULTI).
  static constexpr int kMultiViewIndex = 4;
  void setActiveView(int view);
  int getActiveView() const noexcept { return activeView; }

  // Called when the user clicks a view tab (message thread).
  std::function<void(int)> onViewSelected;

  static constexpr int kBarHeight = 48;

private:
  class ViewTabBar;

  void timerCallback() override;
  void applyPresetAt(int listIndex);
  void selectPresetByName(const juce::String &name);

  QuadraPluginProcessor &proc;
  QuadraBrandMark brandMark;
  std::unique_ptr<ViewTabBar> tabBar;

  juce::TextButton prevPresetButton;
  juce::ComboBox presetBox;
  juce::TextButton nextPresetButton;
  juce::TextButton savePresetButton;
  juce::TextButton initPresetButton;
  int currentPresetListIndex = -1;
  bool updatingPresetBox = false;

  juce::Label masterLabel;
  juce::Slider masterSlider;
  juce::Rectangle<int> masterMeterBounds;
  float masterPeakL = 0.0f;
  float masterPeakR = 0.0f;
  int activeView = 0;
  int selectedSlot = -1;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(QuadraSlotBar)
};

} // namespace quadra::ui
