#pragma once

#include <JuceHeader.h>

#include <array>

#include "QuadraSlotConfig.h"

class QuadraPluginProcessor;

namespace quadra::ui {

// Launcher mounted in the main canvas when the selected slot is Empty.
// Presents the five live Fanfare engines as tactile cards; clicking a card
// assigns that engine to the slot. No blank dead space.
class QuadraEmptySlotView : public juce::Component {
public:
  QuadraEmptySlotView(QuadraPluginProcessor &proc, int slot);

  void paint(juce::Graphics &g) override;
  void resized() override;
  void mouseMove(const juce::MouseEvent &e) override;
  void mouseExit(const juce::MouseEvent &e) override;
  void mouseUp(const juce::MouseEvent &e) override;

private:
  juce::Rectangle<int> cardBounds(int index) const;
  int cardAt(juce::Point<int> pos) const;

  QuadraPluginProcessor &proc;
  const int slot;
  int hoveredCard = -1;

  struct EngineCard {
    quadra::EngineType engine;
    const char *titleId;
    const char *titleEn;
    const char *descId;
    const char *descEn;
  };
  static const std::array<EngineCard, 5> kCards;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(QuadraEmptySlotView)
};

} // namespace quadra::ui
