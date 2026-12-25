#include "QuadraSlotBar.h"

#include "BoutiqueLookAndFeel.h"
#include "QuadraMultiPreset.h"
#include "QuadraPluginProcessor.h"
#include "QuadraSlotRoutingPopover.h"
#include "QuadraUiStyle.h"

namespace quadra::ui {

namespace {
using namespace quadra::ui::style;
} // namespace

// ---------------------------------------------------------------------------
// View tab bar: [ 1 ] [ 2 ] [ 3 ] [ 4 ] | [ MULTI ]
// ---------------------------------------------------------------------------
class QuadraSlotBar::ViewTabBar : public juce::Component {
public:
  explicit ViewTabBar(QuadraSlotBar &barIn) : bar(barIn) {
    setInterceptsMouseClicks(true, false);
  }

  static constexpr int kNumTabs = quadra::kNumSlots + 1; // 4 slots + MULTI

  juce::Rectangle<int> tabBounds(int view) const {
    const int w = getWidth() / kNumTabs;
    const int x = juce::jlimit(0, kNumTabs - 1, view) * w;
    const int right = (view >= kNumTabs - 1) ? getWidth() : x + w;
    return {x, 0, right - x, getHeight()};
  }

  void paint(juce::Graphics &g) override {
    for (int v = 0; v < kNumTabs; ++v) {
      auto bounds = tabBounds(v);
      const bool isActive = (v == bar.getActiveView());
      const bool isMulti = (v == QuadraSlotBar::kMultiViewIndex);

      if (isActive) {
        g.setColour(juce::Colour(kCardSelected));
        g.fillRoundedRectangle(bounds.toFloat().reduced(1.0f), 4.0f);
        g.setColour(juce::Colour(kAccent));
        g.fillRect(bounds.removeFromBottom(2).reduced(4, 0));
      }

      auto content = tabBounds(v).reduced(4, 2);
      // Status dot for slot tabs: lit when the slot hosts an engine,
      // brightening with audio activity.
      if (!isMulti) {
        auto dotArea = content.removeFromTop(8);
        auto dot = dotArea.withSizeKeepingCentre(6, 6);
        const juce::uint32 dotColour =
            !slotFilled[v] ? kDotIdle
            : (slotPeak[v] < 0.001f ? kDotActive
                                    : (slotPeak[v] < 0.9f ? kDotActive
                                                          : kAccent));
        g.setColour(juce::Colour(slotFilled[v] ? dotColour : kDotIdle));
        g.fillEllipse(dot.toFloat());
      }

      g.setColour(juce::Colour(isActive ? kText : kMutedText));
      g.setFont(juce::FontOptions(isMulti ? 10.0f : 13.0f,
                                  isActive ? juce::Font::bold
                                           : juce::Font::plain));
      const juce::String label =
          isMulti ? TR_ID("quadra:view.multi", "MULTI")
                  : juce::String(v + 1);
      g.drawText(label, content, juce::Justification::centred);
    }

    // Separator before the MULTI tab.
    const int sepX = tabBounds(QuadraSlotBar::kMultiViewIndex).getX();
    g.setColour(juce::Colour(kBorder));
    g.drawVerticalLine(sepX, 6.0f, static_cast<float>(getHeight() - 6));
  }

  void mouseDown(const juce::MouseEvent &e) override {
    for (int v = 0; v < kNumTabs; ++v)
      if (tabBounds(v).contains(e.getPosition())) {
        if (bar.onViewSelected)
          bar.onViewSelected(v);
        return;
      }
  }

  void setSlotState(int slot, bool filled, float peak) {
    if (slot < 0 || slot >= quadra::kNumSlots)
      return;
    slotFilled[static_cast<size_t>(slot)] = filled;
    slotPeak[static_cast<size_t>(slot)] = peak;
    repaint();
  }

private:
  QuadraSlotBar &bar;
  std::array<bool, quadra::kNumSlots> slotFilled{};
  std::array<float, quadra::kNumSlots> slotPeak{};

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ViewTabBar)
};

// ---------------------------------------------------------------------------
// Slot bar
// ---------------------------------------------------------------------------
QuadraSlotBar::QuadraSlotBar(QuadraPluginProcessor &p) : proc(p) {
  addAndMakeVisible(brandMark);

  tabBar = std::make_unique<ViewTabBar>(*this);
  addAndMakeVisible(*tabBar);

  // --- Multi preset cluster -------------------------------------------------
  prevPresetButton.setButtonText(TR_ID("quadra:preset.prev", "<"));
  prevPresetButton.onClick = [this] {
    const auto presets = quadra::preset::QuadraMultiPreset::listAllPresets();
    if (presets.isEmpty())
      return;
    const int next = currentPresetListIndex <= 0
                         ? presets.size() - 1
                         : currentPresetListIndex - 1;
    applyPresetAt(next);
  };
  addAndMakeVisible(prevPresetButton);

  presetBox.onChange = [this] {
    if (!updatingPresetBox && presetBox.getSelectedId() > 0)
      applyPresetAt(presetBox.getSelectedId() - 1);
  };
  addAndMakeVisible(presetBox);

  nextPresetButton.setButtonText(TR_ID("quadra:preset.next", ">"));
  nextPresetButton.onClick = [this] {
    const auto presets = quadra::preset::QuadraMultiPreset::listAllPresets();
    if (presets.isEmpty())
      return;
    const int next = (currentPresetListIndex + 1) % presets.size();
    applyPresetAt(next);
  };
  addAndMakeVisible(nextPresetButton);

  savePresetButton.setButtonText(TR_ID("quadra:preset.save", "Save"));
  savePresetButton.onClick = [this] {
    auto *aw = new juce::AlertWindow(
        TR_ID("quadra:preset.saveTitle", "Save Multi Preset"),
        TR_ID("quadra:preset.saveMsg", "Name this multi preset:"),
        juce::AlertWindow::NoIcon);
    aw->addTextEditor("name", proc.getMultiName(),
                      TR_ID("quadra:preset.name", "Name"));
    aw->addButton(TR_ID("quadra:preset.save", "Save"), 1,
                  juce::KeyPress(juce::KeyPress::returnKey));
    aw->addButton(TR_ID("quadra:preset.cancel", "Cancel"), 0,
                  juce::KeyPress(juce::KeyPress::escapeKey));
    aw->enterModalState(
        true, juce::ModalCallbackFunction::create([this, aw](int result) {
          if (result == 1) {
            const auto name = aw->getTextEditorContents("name").trim();
            if (name.isNotEmpty() &&
                quadra::preset::QuadraMultiPreset::saveCurrentAs(proc, name)
                    .existsAsFile()) {
              refreshPresetList();
              selectPresetByName(name);
            }
          }
          delete aw;
        }));
  };
  addAndMakeVisible(savePresetButton);

  initPresetButton.setButtonText(TR_ID("quadra:preset.init", "Init"));
  initPresetButton.onClick = [this] { applyPresetAt(0); };
  addAndMakeVisible(initPresetButton);

  masterLabel.setText(TR_ID("quadra:master", "Master"),
                      juce::dontSendNotification);
  masterLabel.setColour(juce::Label::textColourId,
                        juce::Colour(kMutedText));
  masterLabel.setJustificationType(juce::Justification::centred);
  masterLabel.setFont(juce::FontOptions(10.0f));
  addAndMakeVisible(masterLabel);

  style::configureLinear(masterSlider, 0.0, 1.0);
  masterSlider.onValueChange = [this] {
    proc.setParamValue("masterGain",
                       static_cast<float>(masterSlider.getValue()));
  };
  addAndMakeVisible(masterSlider);

  refreshPresetList();
  refreshFromProcessor();
  startTimerHz(30);
}

QuadraSlotBar::~QuadraSlotBar() { stopTimer(); }

void QuadraSlotBar::paint(juce::Graphics &g) {
  g.fillAll(juce::Colour(kBarBg));
  g.setColour(juce::Colour(kBorder));
  g.drawHorizontalLine(getHeight() - 1, 0.0f, static_cast<float>(getWidth()));

  // Calibrated stereo segmented dB meter (matches Tapedeck / Fanfare meters).
  if (!masterMeterBounds.isEmpty()) {
    BoutiqueLookAndFeel::drawStereoSegmentedMeter(
        g, masterMeterBounds.toFloat(), peakToMeterNorm(masterPeakL),
        peakToMeterNorm(masterPeakR), 12, juce::Colour(kMeterGreen),
        juce::Colour(kMeterAmber), juce::Colour(kMeterRed));
  }
}

void QuadraSlotBar::resized() {
  auto area = getLocalBounds().reduced(10, 6);

  brandMark.setBounds(area.removeFromLeft(36).withSizeKeepingCentre(36, 36));
  area.removeFromLeft(12);

  // Right: master label + fader + calibrated stereo segmented meter.
  auto masterArea = area.removeFromRight(188);
  masterLabel.setBounds(masterArea.removeFromLeft(44));
  masterMeterBounds = masterArea.removeFromRight(22).reduced(0, 1);
  masterArea.removeFromRight(6);
  masterSlider.setBounds(masterArea);
  area.removeFromRight(12);

  // Center-right: view tabs [ 1 ][ 2 ][ 3 ][ 4 ] | [ MULTI ].
  auto tabsArea = area.removeFromRight(juce::jmin(280, area.getWidth() / 3));
  tabBar->setBounds(tabsArea);
  area.removeFromRight(14);

  // Center-left: multi preset cluster with non-truncating button widths.
  constexpr int kNavButtonW = 28;
  constexpr int kSaveButtonW = 58;
  constexpr int kInitButtonW = 48;
  constexpr int kMaxPresetClusterW = 460;
  constexpr int kGap = 4;

  auto presetArea =
      area.removeFromLeft(juce::jmin(kMaxPresetClusterW, area.getWidth()));
  const int btnH = juce::jmin(28, presetArea.getHeight());
  presetArea = presetArea.withSizeKeepingCentre(presetArea.getWidth(), btnH);

  prevPresetButton.setBounds(presetArea.removeFromLeft(kNavButtonW));
  presetArea.removeFromLeft(kGap);
  initPresetButton.setBounds(presetArea.removeFromRight(kInitButtonW));
  presetArea.removeFromRight(kGap);
  savePresetButton.setBounds(presetArea.removeFromRight(kSaveButtonW));
  presetArea.removeFromRight(kGap);
  nextPresetButton.setBounds(presetArea.removeFromRight(kNavButtonW));
  presetArea.removeFromRight(kGap);
  presetBox.setBounds(presetArea);
}

void QuadraSlotBar::setActiveView(int view) {
  const int clamped = juce::jlimit(0, ViewTabBar::kNumTabs - 1, view);
  if (activeView != clamped) {
    activeView = clamped;
    repaint();
  }
  if (tabBar != nullptr)
    tabBar->repaint();
}

void QuadraSlotBar::selectSlot(int slot) {
  if (slot >= 0 && slot < quadra::kNumSlots) {
    if (proc.getSelectedSlot() != slot)
      proc.setSelectedSlot(slot);
    if (activeView != kMultiViewIndex)
      setActiveView(slot);
  }
  refreshFromProcessor();
}

void QuadraSlotBar::showRoutingPopover(int slot) {
  if (slot < 0 || slot >= quadra::kNumSlots)
    return;
  auto *parent = getParentComponent();
  if (parent == nullptr || tabBar == nullptr)
    return;

  auto content = std::make_unique<QuadraSlotRoutingPopover>(proc, slot);
  juce::Rectangle<int> area =
      tabBar->tabBounds(juce::jlimit(0, quadra::kNumSlots - 1, slot)) +
      tabBar->getPosition() + getPosition();
  area = area.withY(getPosition().y + getHeight() + 4).withSize(300, 268);
  area = area.constrainedWithin(parent->getLocalBounds());
  juce::CallOutBox::launchAsynchronously(std::move(content), area, parent);
}

void QuadraSlotBar::refreshLabels() {
  masterLabel.setText(TR_ID("quadra:master", "Master"),
                      juce::dontSendNotification);
  prevPresetButton.setButtonText(TR_ID("quadra:preset.prev", "<"));
  nextPresetButton.setButtonText(TR_ID("quadra:preset.next", ">"));
  savePresetButton.setButtonText(TR_ID("quadra:preset.save", "Save"));
  initPresetButton.setButtonText(TR_ID("quadra:preset.init", "Init"));
  repaint();
}

void QuadraSlotBar::refreshPresetList() {
  const auto presets = quadra::preset::QuadraMultiPreset::listAllPresets();
  updatingPresetBox = true;
  presetBox.clear(juce::dontSendNotification);
  int id = 1;
  for (const auto &p : presets)
    presetBox.addItem(p.name + (p.isFactory ? juce::String() : " *"), id++);
  updatingPresetBox = false;
  if (currentPresetListIndex >= 0 &&
      currentPresetListIndex < presets.size())
    presetBox.setSelectedId(currentPresetListIndex + 1,
                            juce::dontSendNotification);
}

void QuadraSlotBar::applyPresetAt(int listIndex) {
  const auto presets = quadra::preset::QuadraMultiPreset::listAllPresets();
  if (listIndex < 0 || listIndex >= presets.size())
    return;
  if (quadra::preset::QuadraMultiPreset::applyPreset(
          proc, presets.getUnchecked(listIndex))) {
    currentPresetListIndex = listIndex;
    updatingPresetBox = true;
    presetBox.setSelectedId(listIndex + 1, juce::dontSendNotification);
    updatingPresetBox = false;
    refreshFromProcessor();
  }
}

void QuadraSlotBar::selectPresetByName(const juce::String &name) {
  const auto presets = quadra::preset::QuadraMultiPreset::listAllPresets();
  for (int i = 0; i < presets.size(); ++i) {
    if (presets.getUnchecked(i).name == name) {
      currentPresetListIndex = i;
      updatingPresetBox = true;
      presetBox.setSelectedId(i + 1, juce::dontSendNotification);
      updatingPresetBox = false;
      return;
    }
  }
}

void QuadraSlotBar::refreshFromProcessor() {
  const int sel = proc.getSelectedSlot();
  selectedSlot = sel;
  if (activeView != kMultiViewIndex)
    setActiveView(sel);

  brandMark.setInstrument(quadra::engineTypeToInstrument(
      proc.getSlotEngine(sel)));

  if (!masterSlider.isMouseButtonDown()) {
    const float master =
        proc.getApvts().getRawParameterValue("masterGain")->load();
    masterSlider.setValue(master, juce::dontSendNotification);
  }
  repaint();
}

void QuadraSlotBar::timerCallback() {
  for (int i = 0; i < quadra::kNumSlots; ++i) {
    const float peak = proc.getSlotPeak(i);
    if (tabBar != nullptr)
      tabBar->setSlotState(
          i, proc.getSlotEngine(i) != quadra::EngineType::Empty, peak);
  }

  masterPeakL = juce::jmax(proc.getMasterPeakL(), masterPeakL * 0.88f);
  masterPeakR = juce::jmax(proc.getMasterPeakR(), masterPeakR * 0.88f);
  if (masterPeakL < 0.0005f)
    masterPeakL = 0.0f;
  if (masterPeakR < 0.0005f)
    masterPeakR = 0.0f;

  // Self-sync: host automation and state recalls land in the atomics without
  // necessarily bouncing a change message through the editor.
  if (proc.getSelectedSlot() != selectedSlot)
    refreshFromProcessor();
  else if (!masterSlider.isMouseButtonDown()) {
    const float master =
        proc.getApvts().getRawParameterValue("masterGain")->load();
    masterSlider.setValue(master, juce::dontSendNotification);
  }
  repaint();
}

} // namespace quadra::ui
