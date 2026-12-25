#include "QuadraMultiMixerTab.h"

#include "BoutiqueLookAndFeel.h"
#include "QuadraPluginProcessor.h"
#include "QuadraUiStyle.h"

namespace quadra::ui {

namespace {
using namespace quadra::ui::style;

constexpr int kAccentRailW = 4;
constexpr int kComboH = 26;
constexpr int kMeterW = 18;
constexpr int kKnobColW = 62;
constexpr int kHeaderH = 22;

const char *kOutIds[4] = {"quadra:mixer.outA", "quadra:mixer.outB",
                          "quadra:mixer.outC", "quadra:mixer.outD"};
const char *kOutEn[4] = {"Out A", "Out B", "Out C", "Out D"};
const char *kAuxIds[quadra::kNumAuxRacks] = {
    "quadra:mixer.aux1", "quadra:mixer.aux2", "quadra:mixer.aux3"};
const char *kAuxEn[quadra::kNumAuxRacks] = {"AUX 1", "AUX 2", "AUX 3"};

juce::String formatNoteShort(int midiNote) {
  return juce::MidiMessage::getMidiNoteName(
      juce::jlimit(0, 127, midiNote), true, true, 3);
}

juce::String formatPanShort(float pan) {
  const int pct = static_cast<int>(std::round(pan * 100.0f));
  if (std::abs(pct) <= 1)
    return "C";
  return (pct < 0 ? "L" : "R") + juce::String(std::abs(pct));
}
} // namespace

// ---------------------------------------------------------------------------
// One studio console mixer row
// ---------------------------------------------------------------------------
class QuadraMultiMixerTab::MixerRow : public juce::Component {
public:
  MixerRow(QuadraPluginProcessor &procIn, int slotIn,
           std::function<void(int)> onEditSlotIn)
      : proc(procIn), slot(slotIn), onEditSlot(std::move(onEditSlotIn)) {
    channelBox.addItem(TR_ID("quadra:routing.all", "Omni"), 1);
    for (int ch = 1; ch <= 16; ++ch)
      channelBox.addItem("Ch " + juce::String(ch), ch + 1);
    channelBox.onChange = [this] {
      proc.setSlotParamValue(slot, "midiCh",
                             static_cast<float>(channelBox.getSelectedId() - 1));
    };
    addAndMakeVisible(channelBox);

    for (int b = 0; b < 4; ++b)
      outBox.addItem(TR_ID(kOutIds[b], kOutEn[b]), b + 1);
    outBox.onChange = [this] {
      proc.setSlotParamValue(slot, "outBus",
                             static_cast<float>(outBox.getSelectedId() - 1));
    };
    addAndMakeVisible(outBox);

    muteButton.setButtonText(TR_ID("quadra:mixer.mute", "M"));
    muteButton.setClickingTogglesState(true);
    muteButton.setColour(juce::TextButton::buttonOnColourId,
                         juce::Colour(kAccent));
    muteButton.onClick = [this] {
      proc.setSlotParamValue(slot, "mute",
                             muteButton.getToggleState() ? 1.0f : 0.0f);
    };
    addAndMakeVisible(muteButton);

    soloButton.setButtonText(TR_ID("quadra:mixer.solo", "S"));
    soloButton.setClickingTogglesState(true);
    soloButton.setColour(juce::TextButton::buttonOnColourId,
                         juce::Colour(kDotActive));
    soloButton.onClick = [this] {
      proc.setSlotParamValue(slot, "solo",
                             soloButton.getToggleState() ? 1.0f : 0.0f);
    };
    addAndMakeVisible(soloButton);

    style::fillEngineCombo(engineBox);
    engineBox.onChange = [this] {
      proc.setSlotEngine(slot,
                         quadra::clampEngineType(engineBox.getSelectedId() - 1));
    };
    addAndMakeVisible(engineBox);

    editButton.setButtonText(TR_ID("quadra:mixer.edit", "Edit"));
    editButton.onClick = [this] {
      if (onEditSlot)
        onEditSlot(slot);
    };
    addAndMakeVisible(editButton);

    style::configureLinear(levelSlider, 0.0, 1.0);
    levelSlider.setDoubleClickReturnValue(true, 0.8);
    levelSlider.onValueChange = [this] {
      proc.setSlotParamValue(slot, "level",
                             static_cast<float>(levelSlider.getValue()));
      repaint();
    };
    addAndMakeVisible(levelSlider);

    style::configureRotary(panKnob, -1.0, 1.0);
    panKnob.setDoubleClickReturnValue(true, 0.0);
    panKnob.onValueChange = [this] {
      proc.setSlotParamValue(slot, "pan",
                             static_cast<float>(panKnob.getValue()));
      repaint();
    };
    addAndMakeVisible(panKnob);

    for (int a = 0; a < quadra::kNumAuxRacks; ++a) {
      auto &knob = auxKnobs[static_cast<size_t>(a)];
      style::configureRotary(knob, 0.0, 1.0);
      knob.setDoubleClickReturnValue(true, 0.0);
      knob.onValueChange = [this, a] {
        proc.setSlotParamValue(
            slot, "aux" + juce::String(a + 1),
            static_cast<float>(auxKnobs[static_cast<size_t>(a)].getValue()));
        repaint();
      };
      addAndMakeVisible(knob);
    }

    refreshFromProcessor();
  }

  void paint(juce::Graphics &g) override {
    const auto bounds = getLocalBounds().toFloat();
    const bool filled =
        proc.getSlotEngine(slot) != quadra::EngineType::Empty;
    const auto slotCol = juce::Colour(kSlotColours[static_cast<size_t>(slot)]);

    // Card surface + hairline border.
    g.setColour(juce::Colour(kCard));
    g.fillRoundedRectangle(bounds, 6.0f);
    g.setColour(juce::Colour(kBorder));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 6.0f, 1.0f);

    // Left slot accent rail.
    g.setColour(filled ? slotCol : juce::Colour(kRailDim));
    g.fillRoundedRectangle(bounds.getX() + 1.0f, bounds.getY() + 6.0f,
                           static_cast<float>(kAccentRailW),
                           bounds.getHeight() - 12.0f, 2.0f);

    // Slot badge + live activity LED.
    g.setColour(filled ? slotCol.withAlpha(0.16f)
                       : juce::Colour(kBarBg));
    g.fillRoundedRectangle(badgeBounds.toFloat(), 5.0f);
    g.setColour(filled ? slotCol : juce::Colour(kBorder));
    g.drawRoundedRectangle(badgeBounds.toFloat(), 5.0f, 1.2f);
    g.setColour(filled ? slotCol : juce::Colour(kMutedText));
    g.setFont(BoutiqueLookAndFeel::uiFont(14.0f, true));
    g.drawText(juce::String(slot + 1), badgeBounds,
               juce::Justification::centred);

    const float dotColAlpha = filled ? 1.0f : 0.35f;
    const juce::uint32 dotCol =
        !filled ? kDotIdle : (peak > 0.002f ? kAccent : kDotActive);
    g.setColour(juce::Colour(dotCol).withAlpha(dotColAlpha));
    g.fillEllipse(ledBounds.toFloat());

    // Micro-labels above CH / OUT.
    g.setColour(juce::Colour(kMutedText));
    g.setFont(BoutiqueLookAndFeel::condensedFont(10.0f));
    g.drawText(TR_ID("quadra:mixer.ch", "CH"), channelLabelBounds,
               juce::Justification::centredLeft);
    g.drawText(TR_ID("quadra:mixer.out", "OUT"), outLabelBounds,
               juce::Justification::centredLeft);

    // Inline key range + transpose summary under the engine combo.
    if (!zoneSummaryBounds.isEmpty()) {
      const auto &r = proc.getSlotRouting(slot);
      const int lo = r.keyLow.load(std::memory_order_relaxed);
      const int hi = r.keyHigh.load(std::memory_order_relaxed);
      const int tr = r.transpose.load(std::memory_order_relaxed);
      juce::String summary = formatNoteShort(lo) + " - " + formatNoteShort(hi);
      if (tr != 0)
        summary += "   " + (tr > 0 ? juce::String("+") : juce::String()) +
                   juce::String(tr) + " st";
      g.setColour(juce::Colour(kMutedText).withAlpha(filled ? 0.85f : 0.45f));
      g.setFont(BoutiqueLookAndFeel::monoFont(10.0f, false));
      g.drawText(summary, zoneSummaryBounds, juce::Justification::centredLeft);
    }

    // Fader dB readout.
    if (!dbReadoutBounds.isEmpty()) {
      const float lvl = static_cast<float>(levelSlider.getValue());
      g.setColour(juce::Colour(kText));
      g.setFont(BoutiqueLookAndFeel::monoFont(10.5f, false));
      g.drawText(gainToDbString(lvl), dbReadoutBounds,
                 juce::Justification::centredRight);
    }

    // Calibrated stereo segmented dB meter.
    if (!meterBounds.isEmpty()) {
      const float norm = peakToMeterNorm(peak);
      BoutiqueLookAndFeel::drawStereoSegmentedMeter(
          g, meterBounds.toFloat(), norm, norm, 10,
          juce::Colour(kMeterGreen), juce::Colour(kMeterAmber),
          juce::Colour(kMeterRed));
    }

    // Labels + live readouts under PAN & AUX knobs.
    g.setFont(BoutiqueLookAndFeel::condensedFont(10.0f));
    g.setColour(juce::Colour(kMutedText));
    g.drawText(TR_ID("quadra:mixer.pan", "PAN") + " " +
                   formatPanShort(static_cast<float>(panKnob.getValue())),
               panLabelBounds, juce::Justification::centred);
    for (int a = 0; a < quadra::kNumAuxRacks; ++a) {
      const int pct = static_cast<int>(
          std::round(auxKnobs[static_cast<size_t>(a)].getValue() * 100.0));
      const juce::String lbl =
          pct > 0 ? (TR_ID(kAuxIds[a], kAuxEn[a]) + " " + juce::String(pct) + "%")
                  : TR_ID(kAuxIds[a], kAuxEn[a]);
      g.setColour(juce::Colour(pct > 0 ? kText : kMutedText));
      g.drawText(lbl, auxLabelBounds[static_cast<size_t>(a)],
                 juce::Justification::centred);
    }
  }

  void resized() override {
    auto area = getLocalBounds().reduced(12, 8);
    area.removeFromLeft(kAccentRailW + 4);

    // Slot badge + LED.
    auto idCol = area.removeFromLeft(40);
    badgeBounds = idCol.withSizeKeepingCentre(28, 28).translated(-4, 0);
    ledBounds = juce::Rectangle<int>(badgeBounds.getRight() + 4,
                                     badgeBounds.getCentreY() - 4, 8, 8);
    area.removeFromLeft(6);

    // CH + OUT combos.
    auto routingArea = area.removeFromLeft(162).withSizeKeepingCentre(162, 42);
    auto chCol = routingArea.removeFromLeft(78);
    channelLabelBounds = chCol.removeFromTop(14);
    channelBox.setBounds(chCol.withHeight(kComboH));
    routingArea.removeFromLeft(6);
    auto outCol = routingArea;
    outLabelBounds = outCol.removeFromTop(14);
    outBox.setBounds(outCol.withHeight(kComboH));
    area.removeFromLeft(10);

    // Mute + Solo hardware pills.
    auto msArea = area.removeFromLeft(62).withSizeKeepingCentre(62, kComboH);
    muteButton.setBounds(msArea.removeFromLeft(28));
    msArea.removeFromLeft(6);
    soloButton.setBounds(msArea.removeFromLeft(28));
    area.removeFromLeft(10);

    // Engine selector + Edit button + key-zone summary underneath.
    auto engineCol = area.removeFromLeft(214).withSizeKeepingCentre(214, 44);
    auto topEngineRow = engineCol.removeFromTop(kComboH);
    editButton.setBounds(topEngineRow.removeFromRight(48));
    topEngineRow.removeFromRight(4);
    engineBox.setBounds(topEngineRow);
    engineCol.removeFromTop(3);
    zoneSummaryBounds = engineCol;
    area.removeFromLeft(12);

    // Right side: PAN + AUX 1..3 machined knobs.
    auto knobsArea = area.removeFromRight(4 * kKnobColW);
    const int knobSize = juce::jmin(52, juce::jmax(36, knobsArea.getHeight() - 16));
    auto layoutKnob = [&](juce::Rectangle<int> col, juce::Slider &slider,
                          juce::Rectangle<int> &labelRect) {
      labelRect = col.removeFromBottom(14);
      slider.setBounds(col.withSizeKeepingCentre(knobSize, knobSize));
    };

    for (int a = quadra::kNumAuxRacks - 1; a >= 0; --a) {
      auto col = knobsArea.removeFromRight(kKnobColW);
      layoutKnob(col, auxKnobs[static_cast<size_t>(a)],
                 auxLabelBounds[static_cast<size_t>(a)]);
    }
    auto panCol = knobsArea.removeFromRight(kKnobColW);
    layoutKnob(panCol, panKnob, panLabelBounds);
    area.removeFromRight(12);

    // Stereo segmented meter right next to the fader.
    meterBounds = area.removeFromRight(kMeterW).reduced(0, 4);
    area.removeFromRight(10);

    // Level fader + numeric dB readout.
    auto faderBlock = area.withSizeKeepingCentre(area.getWidth(), 40);
    dbReadoutBounds = faderBlock.removeFromTop(14);
    levelSlider.setBounds(faderBlock.withHeight(24));
  }

  void refreshFromProcessor() {
    const auto &r = proc.getSlotRouting(slot);
    if (!channelBox.isPopupActive())
      channelBox.setSelectedId(r.midiChannel.load() + 1,
                               juce::dontSendNotification);
    if (!outBox.isPopupActive())
      outBox.setSelectedId(r.outputBus.load() + 1,
                           juce::dontSendNotification);
    muteButton.setToggleState(r.mute.load(), juce::dontSendNotification);
    soloButton.setToggleState(r.solo.load(), juce::dontSendNotification);
    if (!engineBox.isPopupActive())
      engineBox.setSelectedId(r.engine.load() + 1,
                              juce::dontSendNotification);
    if (!levelSlider.isMouseButtonDown())
      levelSlider.setValue(r.level.load(), juce::dontSendNotification);
    if (!panKnob.isMouseButtonDown())
      panKnob.setValue(r.pan.load(), juce::dontSendNotification);
    for (int a = 0; a < quadra::kNumAuxRacks; ++a) {
      auto &knob = auxKnobs[static_cast<size_t>(a)];
      if (!knob.isMouseButtonDown())
        knob.setValue(r.auxSend[a].load(), juce::dontSendNotification);
      knob.setTooltip(TR_ID(kAuxIds[a], kAuxEn[a]) + ": " +
                      proc.getRack().getFxRack(a).chainName);
    }
  }

  void setPeak(float newPeak) {
    peak = juce::jmax(newPeak, peak * 0.88f);
    if (peak < 0.0005f)
      peak = 0.0f;
    repaint();
  }

private:
  QuadraPluginProcessor &proc;
  const int slot;
  std::function<void(int)> onEditSlot;
  float peak = 0.0f;

  juce::ComboBox channelBox;
  juce::ComboBox outBox;
  juce::TextButton muteButton;
  juce::TextButton soloButton;
  juce::ComboBox engineBox;
  juce::TextButton editButton;
  juce::Slider levelSlider;
  juce::Slider panKnob;
  std::array<juce::Slider, quadra::kNumAuxRacks> auxKnobs;

  juce::Rectangle<int> badgeBounds;
  juce::Rectangle<int> ledBounds;
  juce::Rectangle<int> channelLabelBounds;
  juce::Rectangle<int> outLabelBounds;
  juce::Rectangle<int> zoneSummaryBounds;
  juce::Rectangle<int> dbReadoutBounds;
  juce::Rectangle<int> meterBounds;
  juce::Rectangle<int> panLabelBounds;
  std::array<juce::Rectangle<int>, quadra::kNumAuxRacks> auxLabelBounds;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MixerRow)
};

// ---------------------------------------------------------------------------
// Mixer tab
// ---------------------------------------------------------------------------
QuadraMultiMixerTab::QuadraMultiMixerTab(
    QuadraPluginProcessor &p, std::function<void(int)> onEditSlot)
    : proc(p) {
  for (int i = 0; i < quadra::kNumSlots; ++i) {
    rows[static_cast<size_t>(i)] =
        std::make_unique<MixerRow>(proc, i, onEditSlot);
    addAndMakeVisible(*rows[static_cast<size_t>(i)]);
  }
  startTimerHz(30);
}

QuadraMultiMixerTab::~QuadraMultiMixerTab() { stopTimer(); }

void QuadraMultiMixerTab::paint(juce::Graphics &g) {
  g.fillAll(juce::Colour(kBackdrop));

  auto hdr = getLocalBounds().removeFromTop(kHeaderH).reduced(12, 0);
  g.setColour(juce::Colour(kMutedText).withAlpha(0.75f));
  g.setFont(BoutiqueLookAndFeel::condensedFont(10.5f));
  g.drawText(TR_ID("quadra:mixer.colSlot", "SLOT"), hdr.removeFromLeft(50),
             juce::Justification::centredLeft);
  g.drawText(TR_ID("quadra:mixer.colRouting", "MIDI / OUTPUT"),
             hdr.removeFromLeft(234), juce::Justification::centredLeft);
  g.drawText(TR_ID("quadra:mixer.colEngine", "INSTRUMENT / KEY ZONE"),
             hdr.removeFromLeft(226), juce::Justification::centredLeft);
  g.drawText(TR_ID("quadra:mixer.colSends", "PAN & AUX SENDS"),
             hdr.removeFromRight(4 * kKnobColW), juce::Justification::centred);
  hdr.removeFromRight(12);
  g.drawText(TR_ID("quadra:mixer.colLevel", "LEVEL & METER"), hdr,
             juce::Justification::centredLeft);
}

void QuadraMultiMixerTab::resized() {
  auto area = getLocalBounds();
  area.removeFromTop(kHeaderH + 4);
  constexpr int kGap = 8;
  const int rowH =
      juce::jmax(80, (area.getHeight() - kGap * (quadra::kNumSlots - 1)) /
                         quadra::kNumSlots);
  for (int i = 0; i < quadra::kNumSlots; ++i) {
    rows[static_cast<size_t>(i)]->setBounds(area.removeFromTop(rowH));
    area.removeFromTop(kGap);
  }
}

void QuadraMultiMixerTab::timerCallback() {
  for (int i = 0; i < quadra::kNumSlots; ++i) {
    auto &row = rows[static_cast<size_t>(i)];
    row->setPeak(proc.getSlotPeak(i));
    row->refreshFromProcessor();
  }
}

} // namespace quadra::ui
