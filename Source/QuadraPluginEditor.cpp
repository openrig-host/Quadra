#include "QuadraPluginEditor.h"

#include "I18n.h"
#include "QuadraEmptySlotView.h"
#include "StandaloneAudioBridge.h"

// Live boutique Fanfare instrument UIs compiled straight from trunk (read-only).
#include "FanfareSynthComponent.h"
#include "Synth/B3/ui/B3OrganComponent.h"
#include "Synth/EP/ui/EpPianoComponent.h"
#include "Synth/Fm/ui/FmSynthComponent.h"
#include "Synth/SoundFont/ui/SoundFontComponent.h"

namespace {
constexpr int kFooterHeightPx = 30;
constexpr juce::uint32 kEditorBackdropColour = 0xff14171c;
} // namespace

QuadraPluginEditor::QuadraPluginEditor(QuadraPluginProcessor &p)
    : juce::AudioProcessorEditor(p),
      proc(p),
      slotBar(p),
      footerBar("Quadra") {
  // Seed bundled i18n catalogs and initialise Fanfare::I18n on the message
  // thread before constructing any live boutique component.
  quadra::i18n::ensureInitialised();
  setLookAndFeel(&boutiqueLaf);

  addAndMakeVisible(slotBar);
  slotBar.onViewSelected = [this](int view) {
    if (view == quadra::ui::QuadraSlotBar::kMultiViewIndex) {
      setMultiWorkspaceActive(true);
    } else {
      multiWorkspaceActive = false;
      proc.setSelectedSlot(view);
      slotBar.setActiveView(view);
      syncMountedView();
    }
  };
  // Open directly into the MULTI workstation: the [MULTI] tab stays
  // highlighted in the slot bar (refreshFromProcessor preserves it) and the
  // main canvas mounts QuadraMultiView on its SOUNDS tab.
  slotBar.setActiveView(quadra::ui::QuadraSlotBar::kMultiViewIndex);
  rebuildMountedView();

  footerBar.setOnOpenSetup([this] { showOnboarding(); });
  footerBar.setOnStartTour([this] { showWalkthrough(); });
  if (quadra::standalone::getDeviceManager() != nullptr) {
    footerBar.setOnOpenAudioSettings(
        [] { quadra::standalone::openAudioSettingsDialog(); });
  }
  addAndMakeVisible(footerBar);

  proc.addChangeListener(this);
  Fanfare::I18n::getInstance().addChangeListener(this);

  setResizable(true, true);
  setResizeLimits(980, 640, 1700, 1160);
  setSize(1280, 860);

  if (QuadraOnboardingOverlay::shouldShowOnStartup())
    showOnboarding();
}

QuadraPluginEditor::~QuadraPluginEditor() {
  setLookAndFeel(nullptr);
  proc.removeChangeListener(this);
  Fanfare::I18n::getInstance().removeChangeListener(this);
}

void QuadraPluginEditor::paint(juce::Graphics &g) {
  g.fillAll(juce::Colour(kEditorBackdropColour));
}

void QuadraPluginEditor::resized() {
  auto area = getLocalBounds();
  slotBar.setBounds(
      area.removeFromTop(quadra::ui::QuadraSlotBar::kBarHeight));
  auto footer = area.removeFromBottom(kFooterHeightPx);
  if (activeView != nullptr)
    activeView->setBounds(area);
  footerBar.setBounds(footer);

  if (onboardingOverlay != nullptr)
    onboardingOverlay->setBounds(getLocalBounds());
  if (walkthroughOverlay != nullptr)
    walkthroughOverlay->setBounds(getLocalBounds());
}

juce::Rectangle<int> QuadraPluginEditor::regionBounds(
    QuadraWalkthroughOverlay::TargetRegion region) const {
  switch (region) {
  case QuadraWalkthroughOverlay::TargetRegion::TopBar:
    return slotBar.getBounds();
  case QuadraWalkthroughOverlay::TargetRegion::FooterBar:
    return footerBar.getBounds();
  case QuadraWalkthroughOverlay::TargetRegion::ActiveFaceplate:
    return activeView != nullptr ? activeView->getBounds()
                                 : getLocalBounds();
  }
  return getLocalBounds();
}

void QuadraPluginEditor::showOnboarding() {
  dismissWalkthrough();
  if (onboardingOverlay == nullptr) {
    QuadraOnboardingOverlay::Callbacks cbs;
    cbs.onComplete = [this](bool startTour) {
      dismissOnboarding();
      if (startTour)
        showWalkthrough();
    };
    onboardingOverlay =
        std::make_unique<QuadraOnboardingOverlay>(std::move(cbs));
    addAndMakeVisible(*onboardingOverlay);
  }
  onboardingOverlay->setBounds(getLocalBounds());
  onboardingOverlay->toFront(true);
}

void QuadraPluginEditor::dismissOnboarding() {
  if (onboardingOverlay != nullptr) {
    removeChildComponent(onboardingOverlay.get());
    onboardingOverlay.reset();
    repaint();
  }
}

void QuadraPluginEditor::showWalkthrough() {
  dismissOnboarding();
  if (walkthroughOverlay == nullptr) {
    QuadraWalkthroughOverlay::Callbacks cbs;
    cbs.onSelectInstrument = [this](quadra::Instrument inst) {
      // The walkthrough drives the currently selected slot's engine so the
      // mounted faceplate follows along.
      proc.setSlotEngine(proc.getSelectedSlot(),
                         quadra::instrumentToEngineType(inst));
      syncMountedView();
    };
    cbs.getRegionBounds = [this](QuadraWalkthroughOverlay::TargetRegion r) {
      return regionBounds(r);
    };
    cbs.onDismiss = [this] { dismissWalkthrough(); };
    walkthroughOverlay =
        std::make_unique<QuadraWalkthroughOverlay>(std::move(cbs));
    addAndMakeVisible(*walkthroughOverlay);
  }
  walkthroughOverlay->setBounds(getLocalBounds());
  walkthroughOverlay->toFront(true);
}

void QuadraPluginEditor::dismissWalkthrough() {
  if (walkthroughOverlay != nullptr) {
    removeChildComponent(walkthroughOverlay.get());
    walkthroughOverlay.reset();
    repaint();
  }
}

void QuadraPluginEditor::setMultiWorkspaceActive(bool shouldBeActive) {
  if (multiWorkspaceActive == shouldBeActive) {
    slotBar.setActiveView(shouldBeActive
                              ? quadra::ui::QuadraSlotBar::kMultiViewIndex
                              : proc.getSelectedSlot());
    return;
  }
  multiWorkspaceActive = shouldBeActive;
  slotBar.setActiveView(shouldBeActive
                            ? quadra::ui::QuadraSlotBar::kMultiViewIndex
                            : proc.getSelectedSlot());
  syncMountedView();
}

void QuadraPluginEditor::syncMountedView() {
  if (multiWorkspaceActive) {
    if (getMultiView() == nullptr)
      rebuildMountedView();
    else
      slotBar.refreshFromProcessor();
    return;
  }

  // Leaving the MULTI workspace always remounts the slot faceplate, even
  // when the slot state matches the stale pre-MULTI mounted values.
  if (getMultiView() != nullptr) {
    rebuildMountedView();
    return;
  }

  const int sel = proc.getSelectedSlot();
  const auto engine = proc.getSlotEngine(sel);
  if (sel != mountedSlot || engine != mountedEngine)
    rebuildMountedView();
  else
    slotBar.refreshFromProcessor();
}

void QuadraPluginEditor::changeListenerCallback(
    juce::ChangeBroadcaster *source) {
  if (source == &Fanfare::I18n::getInstance()) {
    refreshForLanguageChange();
  } else if (source == &proc) {
    syncMountedView();
  }
}

void QuadraPluginEditor::refreshForLanguageChange() {
  slotBar.refreshLabels();
  rebuildMountedView();
  resized();
  repaint();
}

void QuadraPluginEditor::rebuildMountedView() {
  if (activeView != nullptr) {
    removeChildComponent(activeView.get());
    activeView.reset();
  }

  if (multiWorkspaceActive) {
    activeView = std::make_unique<quadra::ui::QuadraMultiView>(
        proc, [this](int slot) {
          // MIXER "Edit" button: jump straight to that slot's faceplate.
          setMultiWorkspaceActive(false);
          proc.setSelectedSlot(slot);
          syncMountedView();
        });
    addAndMakeVisible(*activeView);
    slotBar.refreshFromProcessor();
    resized();
    return;
  }

  mountedSlot = proc.getSelectedSlot();
  mountedEngine = proc.getSlotEngine(mountedSlot);

  if (mountedEngine == quadra::EngineType::Empty) {
    activeView =
        std::make_unique<quadra::ui::QuadraEmptySlotView>(proc, mountedSlot);
  } else {
    // Chain slot 0 of the selected slot's RackSlot. Each component's close
    // callback is a no-op inside a plugin host; the DAW owns window lifetime.
    auto &slot = proc.getSlot(mountedSlot);
    switch (mountedEngine) {
    case quadra::EngineType::SoundFont:
      activeView = std::make_unique<SoundFontComponent>(slot, [] {}, 0);
      break;
    case quadra::EngineType::B3Organ:
      activeView = std::make_unique<B3OrganComponent>(slot, [] {}, 0);
      break;
    case quadra::EngineType::EpPiano:
      activeView = std::make_unique<EpPianoComponent>(slot, [] {}, 0);
      break;
    case quadra::EngineType::FmSynth:
      activeView = std::make_unique<FmSynthComponent>(slot, [] {}, 0);
      break;
    case quadra::EngineType::VaSynth:
      activeView = std::make_unique<FanfareSynthComponent>(slot, [] {}, 0);
      break;
    case quadra::EngineType::Empty:
    case quadra::EngineType::Count:
      break;
    }
  }

  if (activeView != nullptr)
    addAndMakeVisible(*activeView);

  slotBar.refreshFromProcessor();
  resized();

  if (onboardingOverlay != nullptr)
    onboardingOverlay->toFront(false);
  if (walkthroughOverlay != nullptr)
    walkthroughOverlay->toFront(false);
}
