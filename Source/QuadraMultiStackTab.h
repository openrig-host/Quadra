#pragma once

#include <JuceHeader.h>

#include <array>

#include "QuadraSlotConfig.h"

class QuadraPluginProcessor;

namespace quadra::ui {

// STACK sub-tab of the MULTI workspace: a visual keyboard ruler (C-2..G8)
// across the top with 4 horizontal colored key-zone bars (slots 1..4)
// showing each slot's keyLow..keyHigh range. Zone edges are draggable;
// each lane also has Learn Low / Learn High (captures the next played
// MIDI note), a transpose slider (-24..+24 st) and a sustain toggle.
class QuadraMultiStackTab : public juce::Component,
                            private juce::Timer {
public:
  explicit QuadraMultiStackTab(QuadraPluginProcessor &proc);
  ~QuadraMultiStackTab() override;

  void paint(juce::Graphics &g) override;
  void resized() override;
  void mouseDown(const juce::MouseEvent &e) override;
  void mouseDrag(const juce::MouseEvent &e) override;
  void mouseUp(const juce::MouseEvent &e) override;

  void refreshLabels(); // live i18n language change

private:
  void timerCallback() override;
  juce::Rectangle<int> laneBounds(int slot) const;
  juce::Rectangle<int> zoneTrackBounds(int slot) const;
  juce::Rectangle<int> rulerBounds() const;
  int noteAtX(int x) const;
  int xAtNote(int note) const;
  void refreshControls();

  QuadraPluginProcessor &proc;

  struct Lane {
    juce::TextButton learnLow;
    juce::TextButton learnHigh;
    juce::Slider transpose;
    juce::ToggleButton sustain;
    juce::ToggleButton modWheel;
    juce::ToggleButton ccFilter;
    bool learnLowArmed = false;
    bool learnHighArmed = false;
  };
  std::array<Lane, quadra::kNumSlots> lanes;

  // Drag state: slot index and which edge (0 = low, 1 = high), -1 idle.
  int dragSlot = -1;
  int dragEdge = -1;

  static constexpr int kControlStripW = 310;
  static constexpr int kTrackGap = 8;
  static constexpr int kRulerHeight = 38;
  static constexpr int kLaneGap = 8;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(QuadraMultiStackTab)
};

} // namespace quadra::ui
