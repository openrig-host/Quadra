#include "QuadraMultiView.h"

#include "QuadraMultiFxTab.h"
#include "QuadraMultiMixerTab.h"
#include "QuadraMultiSoundsTab.h"
#include "QuadraMultiStackTab.h"
#include "QuadraPluginProcessor.h"
#include "QuadraUiStyle.h"

namespace quadra::ui {

namespace {
using namespace quadra::ui::style;

const char *kTabIds[QuadraMultiView::kNumTabs] = {
    "quadra:multi.sounds", "quadra:multitab.mixer", "quadra:multitab.fx",
    "quadra:multitab.stack"};
const char *kTabEn[QuadraMultiView::kNumTabs] = {"SOUNDS", "MIXER", "FX",
                                                 "STACK"};
} // namespace

QuadraMultiView::QuadraMultiView(QuadraPluginProcessor &p,
                                 std::function<void(int)> onEditSlotIn)
    : proc(p), onEditSlot(std::move(onEditSlotIn)) {
  for (int t = 0; t < kNumTabs; ++t) {
    auto &button = tabButtons[t];
    button.setButtonText(TR_ID(kTabIds[t], kTabEn[t]));
    button.setClickingTogglesState(true);
    button.setRadioGroupId(7301);
    button.setColour(juce::TextButton::buttonOnColourId,
                     juce::Colour(kAccent));
    button.setColour(juce::TextButton::buttonColourId,
                     juce::Colour(kCard));
    button.setColour(juce::TextButton::textColourOffId,
                     juce::Colour(kMutedText));
    button.setColour(juce::TextButton::textColourOnId,
                     juce::Colour(kText));
    button.onClick = [this, t] { setActiveTabIndex(t); };
    addAndMakeVisible(button);
  }
  setActiveTabIndex(kSoundsTab);
}

QuadraMultiView::~QuadraMultiView() = default;

void QuadraMultiView::paint(juce::Graphics &g) {
  g.fillAll(juce::Colour(kBackdrop));
  g.setColour(juce::Colour(kBorder));
  g.drawHorizontalLine(kHeaderHeight - 1, 0.0f,
                       static_cast<float>(getWidth()));
}

void QuadraMultiView::resized() {
  auto area = getLocalBounds();
  auto header = area.removeFromTop(kHeaderHeight).reduced(8, 4);
  const int tabW = juce::jmin(110, header.getWidth() / kNumTabs);
  for (int t = 0; t < kNumTabs; ++t) {
    tabButtons[t].setBounds(header.removeFromLeft(tabW).reduced(2, 0));
    header.removeFromLeft(2);
  }
  if (activeTab != nullptr)
    activeTab->setBounds(area.reduced(8, 6));
}

void QuadraMultiView::setActiveTabIndex(int index) {
  const int clamped = juce::jlimit(0, kNumTabs - 1, index);
  if (clamped == activeTabIndex)
    return;
  activeTabIndex = clamped;
  for (int t = 0; t < kNumTabs; ++t)
    tabButtons[t].setToggleState(t == clamped,
                                 juce::dontSendNotification);
  rebuildActiveTab();
}

void QuadraMultiView::rebuildActiveTab() {
  if (activeTab != nullptr) {
    removeChildComponent(activeTab.get());
    activeTab.reset();
  }

  switch (activeTabIndex) {
  case kSoundsTab:
    activeTab = std::make_unique<QuadraMultiSoundsTab>(proc, onEditSlot);
    break;
  case kMixerTab:
    activeTab = std::make_unique<QuadraMultiMixerTab>(proc, onEditSlot);
    break;
  case kFxTab:
    activeTab = std::make_unique<QuadraMultiFxTab>(proc);
    break;
  case kStackTab:
    activeTab = std::make_unique<QuadraMultiStackTab>(proc);
    break;
  default:
    break;
  }

  if (activeTab != nullptr)
    addAndMakeVisible(*activeTab);
  resized();
}

void QuadraMultiView::refreshLabels() {
  for (int t = 0; t < kNumTabs; ++t)
    tabButtons[t].setButtonText(TR_ID(kTabIds[t], kTabEn[t]));
  rebuildActiveTab(); // tab components re-wrap their strings in TR_ID
  repaint();
}

} // namespace quadra::ui
