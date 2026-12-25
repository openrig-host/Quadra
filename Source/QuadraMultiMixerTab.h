#pragma once

#include <JuceHeader.h>

#include <array>
#include <functional>
#include <memory>

#include "QuadraSlotConfig.h"

class QuadraPluginProcessor;

namespace quadra::ui {

// MIXER sub-tab of the MULTI workspace: 4 spacious horizontal slot rows
// modelled on Omnisphere's Multi Mixer. Each row: slot badge + activity
// LED, CH. (Omni/1..16) and OUT (Out A..D) dropdowns, M/S toggles, engine
// selector + quick Edit button (jumps to the slot faceplate), long level
// fader, PAN rotary and AUX 1/2/3 rotary sends (tooltips show each aux
// rack's active chain name).
class QuadraMultiMixerTab : public juce::Component,
                            private juce::Timer {
public:
  QuadraMultiMixerTab(QuadraPluginProcessor &proc,
                      std::function<void(int)> onEditSlot);
  ~QuadraMultiMixerTab() override;

  void paint(juce::Graphics &g) override;
  void resized() override;

private:
  class MixerRow;
  void timerCallback() override;

  QuadraPluginProcessor &proc;
  std::array<std::unique_ptr<MixerRow>, quadra::kNumSlots> rows;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(QuadraMultiMixerTab)
};

} // namespace quadra::ui
