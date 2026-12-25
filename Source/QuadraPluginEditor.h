#pragma once

#include <JuceHeader.h>

#include <memory>

#include "BoutiqueLookAndFeel.h"
#include "InstrumentI18n.h"
#include "QuadraMultiView.h"
#include "QuadraOnboardingOverlay.h"
#include "QuadraPluginProcessor.h"
#include "QuadraSlotBar.h"
#include "QuadraSlotConfig.h"
#include "QuadraWalkthroughOverlay.h"

// Hosts the 4-slot multi workstation UI: the slot bar on top, the selected
// slot's live boutique Fanfare faceplate (or the empty-slot launcher) in the
// main canvas, and the shared footer bar with the language switcher at the
// bottom. First-run onboarding wizard and guided walkthrough included.
class QuadraPluginEditor : public juce::AudioProcessorEditor,
                           private juce::ChangeListener {
public:
  explicit QuadraPluginEditor(QuadraPluginProcessor &);
  ~QuadraPluginEditor() override;

  void paint(juce::Graphics &) override;
  void resized() override;

  int getMountedSlot() const noexcept { return mountedSlot; }
  quadra::EngineType getMountedEngine() const noexcept { return mountedEngine; }
  void syncMountedView();

  // MULTI workspace (Phase 4): when active, the main canvas mounts
  // QuadraMultiView (SOUNDS / MIXER / FX / STACK) instead of a slot
  // faceplate. Active by default so opening Quadra lands directly in the
  // 4-slot MULTI workstation; clicking a slot tab [1..4] leaves it.
  void setMultiWorkspaceActive(bool shouldBeActive);
  bool isMultiWorkspaceActive() const noexcept { return multiWorkspaceActive; }
  quadra::ui::QuadraMultiView *getMultiView() const noexcept {
    return dynamic_cast<quadra::ui::QuadraMultiView *>(activeView.get());
  }

  // Rebuilds all translated UI after a live language switch. Invoked by the
  // i18n change listener; public so headless tests can drive it directly.
  void refreshForLanguageChange();

  quadra::ui::QuadraSlotBar &getSlotBar() noexcept { return slotBar; }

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
  void rebuildMountedView();
  juce::Rectangle<int>
      regionBounds(QuadraWalkthroughOverlay::TargetRegion) const;

  QuadraPluginProcessor &proc;
  BoutiqueLookAndFeel boutiqueLaf;
  int mountedSlot = -1;
  quadra::EngineType mountedEngine = quadra::EngineType::Count;
  bool multiWorkspaceActive = true;

  quadra::ui::QuadraSlotBar slotBar;
  std::unique_ptr<juce::Component> activeView;
  quadra::i18n::PluginFooterBar footerBar;

  std::unique_ptr<QuadraOnboardingOverlay> onboardingOverlay;
  std::unique_ptr<QuadraWalkthroughOverlay> walkthroughOverlay;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(QuadraPluginEditor)
};
