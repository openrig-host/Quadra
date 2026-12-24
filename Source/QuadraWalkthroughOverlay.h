#pragma once

#include <JuceHeader.h>

#include <functional>
#include <vector>

#include "QuadraParamSpecs.h"

// Interactive spotlight guided walkthrough overlay for Quadra.
// Highlights live UI regions (top instrument bar, each of the 5 real boutique
// faceplates, and the bottom footer bar) with a dimmed mask cutout and a
// floating callout card.
class QuadraWalkthroughOverlay : public juce::Component {
public:
  enum class TargetRegion { TopBar, ActiveFaceplate, FooterBar };

  struct Callbacks {
    std::function<void(quadra::Instrument)> onSelectInstrument;
    std::function<juce::Rectangle<int>(TargetRegion)> getRegionBounds;
    std::function<void()> onDismiss;
  };

  explicit QuadraWalkthroughOverlay(Callbacks callbacks);
  ~QuadraWalkthroughOverlay() override = default;

  void goToStop(int index);
  int getCurrentStop() const noexcept { return currentStop; }
  int getStopCount() const noexcept { return static_cast<int>(stops.size()); }

  void paint(juce::Graphics &g) override;
  void resized() override;
  bool keyPressed(const juce::KeyPress &key) override;

private:
  struct Stop {
    const char *titleId;
    const char *titleFallback;
    const char *bodyId;
    const char *bodyFallback;
    TargetRegion region;
    bool switchInstrument = false;
    quadra::Instrument instrument = quadra::Instrument::SoundFont;
  };

  void populateStops();
  void refreshStopUI();
  juce::Rectangle<int> currentHighlightBounds() const;
  juce::Rectangle<int> calloutBoundsFor(juce::Rectangle<int> highlight) const;

  Callbacks callbacks;
  std::vector<Stop> stops;
  int currentStop = 0;

  juce::Label badgeLabel;
  juce::Label titleLabel;
  juce::Label bodyLabel;
  juce::TextButton skipButton;
  juce::TextButton backButton;
  juce::TextButton nextButton;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(QuadraWalkthroughOverlay)
};
