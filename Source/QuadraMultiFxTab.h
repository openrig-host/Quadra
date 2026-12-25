#pragma once

#include <JuceHeader.h>

#include <array>
#include <memory>

#include "QuadraSlotConfig.h"

class QuadraPluginProcessor;

namespace quadra::ui {

// FX sub-tab of the MULTI workspace. Selector pills choose AUX 1 / AUX 2 /
// AUX 3 / MASTER:
//   Aux view   - chain preset bar (`<` [chain v] `>` Save Chain Init),
//                return level, bypass, output bus, and 4 side-by-side FX
//                module cards (type dropdown, bypass, up to 4 rotary
//                controls whose labels/ranges follow the module type).
//   Master view - 3-band master EQ, master volume and the
//                MasterOutputLimiter gain-reduction meter.
class QuadraMultiFxTab : public juce::Component,
                         private juce::Timer {
public:
  explicit QuadraMultiFxTab(QuadraPluginProcessor &proc);
  ~QuadraMultiFxTab() override;

  void paint(juce::Graphics &g) override;
  void resized() override;

  // 0..2 = AUX 1..3, 3 = MASTER.
  void setTargetIndex(int index);
  int getTargetIndex() const noexcept { return targetIndex; }

  void refreshLabels(); // live i18n language change

  static constexpr int kNumTargets = quadra::kNumAuxRacks + 1;
  static constexpr int kMasterTarget = quadra::kNumAuxRacks;

private:
  class ModuleCard;
  class AuxRackPanel;
  class MasterPanel;

  void timerCallback() override;
  void rebuildContent();

  QuadraPluginProcessor &proc;
  juce::TextButton targetButtons[kNumTargets];
  std::unique_ptr<juce::Component> content;
  int targetIndex = -1;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(QuadraMultiFxTab)
};

} // namespace quadra::ui
