#pragma once

#include <JuceHeader.h>

#include <array>
#include <memory>

#include "InstrumentI18n.h"
#include "QuadraOnboardingOverlay.h"
#include "QuadraPluginProcessor.h"
#include "QuadraWalkthroughOverlay.h"

// Hosts all five live boutique Fanfare instrument UIs inside one plugin
// window, with a compact top instrument switcher bar, bottom footer bar,
// first-run onboarding wizard, and interactive guided walkthrough.
class QuadraPluginEditor : public juce::AudioProcessorEditor,
                           private juce::ChangeListener {
public:
  explicit QuadraPluginEditor(QuadraPluginProcessor &);
  ~QuadraPluginEditor() override;

  void paint(juce::Graphics &) override;
  void resized() override;

  quadra::Instrument getMountedInstrument() const noexcept {
    return mountedInstrument;
  }
  void syncActiveInstrument();

  void showOnboarding();
  void dismissOnboarding();
  void showWalkthrough();
  void dismissWalkthrough();

  QuadraOnboardingOverlay *getOnboardingOverlay() noexcept {
    return onboardingOverlay.get();
  }
  QuadraWalkthroughOverlay *getWalkthroughOverlay() noexcept {
    return walkthroughOverlay.get();
  }

private:
  void changeListenerCallback(juce::ChangeBroadcaster *source) override;
  void rebuildActiveView();
  void updateTabSelection();
  juce::Rectangle<int> regionBounds(QuadraWalkthroughOverlay::TargetRegion) const;

  QuadraPluginProcessor &proc;
  quadra::Instrument mountedInstrument = quadra::Instrument::SoundFont;

  std::array<juce::TextButton, quadra::kNumInstruments> instrumentTabs;
  std::unique_ptr<juce::Component> activeView;
  quadra::i18n::PluginFooterBar footerBar;

  std::unique_ptr<QuadraOnboardingOverlay> onboardingOverlay;
  std::unique_ptr<QuadraWalkthroughOverlay> walkthroughOverlay;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(QuadraPluginEditor)
};
