#include "QuadraPluginEditor.h"

#include "I18n.h"
#include "StandaloneAudioBridge.h"

// Live boutique Fanfare instrument UIs compiled straight from trunk (read-only).
#include "FanfareSynthComponent.h"
#include "Synth/B3/ui/B3OrganComponent.h"
#include "Synth/EP/ui/EpPianoComponent.h"
#include "Synth/Fm/ui/FmSynthComponent.h"
#include "Synth/SoundFont/ui/SoundFontComponent.h"

namespace {
constexpr int kTopBarHeightPx = 38;
constexpr int kFooterHeightPx = 30;
constexpr int kTabGapPx = 6;
constexpr int kTabRadioGroupId = 4101;

constexpr juce::uint32 kEditorBackdropColour = 0xff14171c;
constexpr juce::uint32 kTopBarBgColour = 0xff111419;
constexpr juce::uint32 kTopBarBorderColour = 0xff252b36;
constexpr juce::uint32 kTabOffBgColour = 0xff1a1f28;
constexpr juce::uint32 kTabOnBgColour = 0xff283140;
constexpr juce::uint32 kTabOffTextColour = 0xff9aa6b8;
constexpr juce::uint32 kTabOnTextColour = 0xfff2e8d5;
constexpr juce::uint32 kTabAccentColour = 0xffd99b38;
} // namespace

QuadraPluginEditor::QuadraPluginEditor(QuadraPluginProcessor &p)
    : juce::AudioProcessorEditor(p), proc(p), footerBar("Quadra") {
  // Seed bundled i18n catalogs and initialise Fanfare::I18n on the message
  // thread before constructing any live boutique component.
  quadra::i18n::ensureInitialised();

  for (int i = 0; i < quadra::kNumInstruments; ++i) {
    const auto &info = quadra::kInstruments[static_cast<size_t>(i)];
    auto &btn = instrumentTabs[static_cast<size_t>(i)];
    btn.setButtonText(info.shortName);
    btn.setTooltip(info.displayName);
    btn.setClickingTogglesState(true);
    btn.setRadioGroupId(kTabRadioGroupId);
    btn.setColour(juce::TextButton::buttonColourId,
                  juce::Colour(kTabOffBgColour));
    btn.setColour(juce::TextButton::buttonOnColourId,
                  juce::Colour(kTabOnBgColour));
    btn.setColour(juce::TextButton::textColourOffId,
                  juce::Colour(kTabOffTextColour));
    btn.setColour(juce::TextButton::textColourOnId,
                  juce::Colour(kTabOnTextColour));
    btn.onClick = [this, inst = info.id] {
      if (proc.getActiveInstrument() != inst) {
        proc.setActiveInstrument(inst);
        rebuildActiveView();
        updateTabSelection();
        resized();
        repaint();
      }
    };
    addAndMakeVisible(btn);
  }

  rebuildActiveView();
  updateTabSelection();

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
  proc.removeChangeListener(this);
  Fanfare::I18n::getInstance().removeChangeListener(this);
}

void QuadraPluginEditor::paint(juce::Graphics &g) {
  g.fillAll(juce::Colour(kEditorBackdropColour));

  auto topBar = getLocalBounds().removeFromTop(kTopBarHeightPx);
  g.setColour(juce::Colour(kTopBarBgColour));
  g.fillRect(topBar);
  g.setColour(juce::Colour(kTopBarBorderColour));
  g.drawHorizontalLine(topBar.getBottom() - 1, 0.0f,
                       static_cast<float>(getWidth()));

  const auto activeIdx = static_cast<size_t>(mountedInstrument);
  if (activeIdx < instrumentTabs.size()) {
    const auto bounds = instrumentTabs[activeIdx].getBounds();
    if (!bounds.isEmpty()) {
      g.setColour(juce::Colour(kTabAccentColour));
      g.fillRect(bounds.getX() + 4, topBar.getBottom() - 3,
                 juce::jmax(0, bounds.getWidth() - 8), 2);
    }
  }
}

void QuadraPluginEditor::resized() {
  auto area = getLocalBounds();
  auto topBar = area.removeFromTop(kTopBarHeightPx).reduced(10, 5);
  const int totalGap = kTabGapPx * (quadra::kNumInstruments - 1);
  const int tabWidth =
      juce::jmax(100, (topBar.getWidth() - totalGap) / quadra::kNumInstruments);
  for (int i = 0; i < quadra::kNumInstruments; ++i) {
    auto &btn = instrumentTabs[static_cast<size_t>(i)];
    const int w = (i == quadra::kNumInstruments - 1) ? topBar.getWidth()
                                                     : tabWidth;
    btn.setBounds(topBar.removeFromLeft(w));
    if (i < quadra::kNumInstruments - 1)
      topBar.removeFromLeft(kTabGapPx);
  }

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
  auto area = getLocalBounds();
  auto topBar = area.removeFromTop(kTopBarHeightPx);
  auto footer = area.removeFromBottom(kFooterHeightPx);
  switch (region) {
  case QuadraWalkthroughOverlay::TargetRegion::TopBar:
    return topBar;
  case QuadraWalkthroughOverlay::TargetRegion::FooterBar:
    return footer;
  case QuadraWalkthroughOverlay::TargetRegion::ActiveFaceplate:
    return area;
  }
  return area;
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
      if (proc.getActiveInstrument() != inst) {
        proc.setActiveInstrument(inst);
        syncActiveInstrument();
      }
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

void QuadraPluginEditor::syncActiveInstrument() {
  if (proc.getActiveInstrument() != mountedInstrument) {
    rebuildActiveView();
    updateTabSelection();
    resized();
    repaint();
  }
}

void QuadraPluginEditor::changeListenerCallback(
    juce::ChangeBroadcaster *source) {
  if (source == &Fanfare::I18n::getInstance()) {
    rebuildActiveView();
    resized();
    repaint();
  } else if (source == &proc) {
    syncActiveInstrument();
  }
}

void QuadraPluginEditor::updateTabSelection() {
  const auto active = proc.getActiveInstrument();
  for (int i = 0; i < quadra::kNumInstruments; ++i) {
    const bool isSelected = (static_cast<quadra::Instrument>(i) == active);
    instrumentTabs[static_cast<size_t>(i)].setToggleState(
        isSelected, juce::dontSendNotification);
  }
}

void QuadraPluginEditor::rebuildActiveView() {
  if (activeView != nullptr)
    removeChildComponent(activeView.get());

  mountedInstrument = proc.getActiveInstrument();

  // Chain slot 0. Each component's close callback is a no-op inside a plugin
  // host; the DAW owns the window lifetime.
  switch (mountedInstrument) {
  case quadra::Instrument::SoundFont:
    activeView =
        std::make_unique<SoundFontComponent>(proc.getSlot(), [] {}, 0);
    break;
  case quadra::Instrument::B3Organ:
    activeView =
        std::make_unique<B3OrganComponent>(proc.getSlot(), [] {}, 0);
    break;
  case quadra::Instrument::EpPiano:
    activeView =
        std::make_unique<EpPianoComponent>(proc.getSlot(), [] {}, 0);
    break;
  case quadra::Instrument::FmSynth:
    activeView =
        std::make_unique<FmSynthComponent>(proc.getSlot(), [] {}, 0);
    break;
  case quadra::Instrument::VaSynth:
    activeView =
        std::make_unique<FanfareSynthComponent>(proc.getSlot(), [] {}, 0);
    break;
  case quadra::Instrument::Count:
    break;
  }

  if (activeView != nullptr)
    addAndMakeVisible(*activeView);

  if (onboardingOverlay != nullptr)
    onboardingOverlay->toFront(false);
  if (walkthroughOverlay != nullptr)
    walkthroughOverlay->toFront(false);
}
