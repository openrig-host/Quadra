#pragma once

#include <JuceHeader.h>

#include <functional>
#include <memory>

#include "QuadraSlotConfig.h"

class QuadraPluginProcessor;

namespace quadra::ui {

// Dedicated MULTI workspace mounted in the main canvas when the [ MULTI ]
// tab is active. Hosts three sub-tabs:
//   MIXER - 4 spacious slot rows (CH/OUT pills, M/S, engine + Edit, level,
//           pan, aux 1-3 sends)
//   FX    - AUX 1/2/3 modular 4-module FX rack builder + MASTER bus view
//   STACK - visual keyboard split/layer ruler with draggable key zones
//
// onEditSlot jumps straight to a slot's live faceplate (MIXER Edit button).
class QuadraMultiView : public juce::Component {
public:
  QuadraMultiView(QuadraPluginProcessor &proc,
                  std::function<void(int)> onEditSlot);
  ~QuadraMultiView() override;

  void paint(juce::Graphics &g) override;
  void resized() override;

  enum TabIndex { kMixerTab = 0, kFxTab = 1, kStackTab = 2, kNumTabs = 3 };

  void setActiveTabIndex(int index);
  int getActiveTabIndex() const noexcept { return activeTabIndex; }
  juce::Component *getActiveTabComponent() const noexcept {
    return activeTab.get();
  }

  void refreshLabels(); // live i18n language change

  static constexpr int kHeaderHeight = 30;

private:
  void rebuildActiveTab();

  QuadraPluginProcessor &proc;
  std::function<void(int)> onEditSlot;

  juce::TextButton tabButtons[kNumTabs];
  std::unique_ptr<juce::Component> activeTab;
  int activeTabIndex = -1;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(QuadraMultiView)
};

} // namespace quadra::ui
