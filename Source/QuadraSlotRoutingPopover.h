#pragma once

#include <JuceHeader.h>

#include "QuadraSlotConfig.h"

class QuadraPluginProcessor;

namespace quadra::ui {

// Routing editor for one slot, shown inside a juce::CallOutBox when the
// slot card's routing pill is clicked. Edits MIDI channel filter, key range
// (with MIDI learn), transpose, pan and the sustain pedal gate.
//
// Param-backed fields (channel, transpose, pan) go through APVTS so host
// automation sees them; key range and sustain write the routing atomics
// directly. All user-visible strings are wrapped in TR_ID for i18n.
class QuadraSlotRoutingPopover : public juce::Component,
                                 private juce::Timer {
public:
  QuadraSlotRoutingPopover(QuadraPluginProcessor &proc, int slot);
  ~QuadraSlotRoutingPopover() override;

  void paint(juce::Graphics &g) override;
  void resized() override;

  static juce::String noteName(int note);

private:
  void timerCallback() override;
  void refreshFromProcessor();
  void setLearnTarget(bool low);
  void applyLearnedNote(int note);

  QuadraPluginProcessor &proc;
  const int slot;

  juce::Label titleLabel;
  juce::Label channelLabel;
  juce::ComboBox channelBox;
  juce::Label keyRangeLabel;
  juce::Label lowLabel;
  juce::ComboBox lowBox;
  juce::TextButton learnLowButton;
  juce::Label highLabel;
  juce::ComboBox highBox;
  juce::TextButton learnHighButton;
  juce::Label transposeLabel;
  juce::Slider transposeSlider;
  juce::Label panLabel;
  juce::Slider panSlider;
  juce::ToggleButton sustainToggle;

  bool learnLowArmed = false;
  bool learnHighArmed = false;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(QuadraSlotRoutingPopover)
};

} // namespace quadra::ui
