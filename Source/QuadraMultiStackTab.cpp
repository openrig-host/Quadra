#include "QuadraMultiStackTab.h"

#include "BoutiqueLookAndFeel.h"
#include "QuadraPluginProcessor.h"
#include "QuadraSlotRoutingPopover.h"
#include "QuadraUiStyle.h"

namespace quadra::ui {

namespace {
using namespace quadra::ui::style;

constexpr int kAccentRailW = 4;

bool isBlackKey(int note) {
  switch (note % 12) {
  case 1:
  case 3:
  case 6:
  case 8:
  case 10:
    return true;
  default:
    return false;
  }
}

juce::String engineLabel(quadra::EngineType type) {
  const int idx = juce::jlimit(0, 5, static_cast<int>(type));
  return TR_ID(kEngineComboEntries[idx].id, kEngineComboEntries[idx].en);
}
} // namespace

QuadraMultiStackTab::QuadraMultiStackTab(QuadraPluginProcessor &p) : proc(p) {
  for (int s = 0; s < quadra::kNumSlots; ++s) {
    auto &lane = lanes[static_cast<size_t>(s)];

    lane.learnLow.setButtonText(TR_ID("quadra:stack.learnLow", "Learn Low"));
    lane.learnLow.setClickingTogglesState(true);
    lane.learnLow.setColour(juce::TextButton::buttonOnColourId,
                            juce::Colour(kAccent));
    lane.learnLow.onClick = [this, s] {
      auto &l = lanes[static_cast<size_t>(s)];
      l.learnLowArmed = l.learnLow.getToggleState();
      if (l.learnLowArmed) {
        l.learnHighArmed = false;
        l.learnHigh.setToggleState(false, juce::dontSendNotification);
      }
    };
    addAndMakeVisible(lane.learnLow);

    lane.learnHigh.setButtonText(
        TR_ID("quadra:stack.learnHigh", "Learn High"));
    lane.learnHigh.setClickingTogglesState(true);
    lane.learnHigh.setColour(juce::TextButton::buttonOnColourId,
                             juce::Colour(kAccent));
    lane.learnHigh.onClick = [this, s] {
      auto &l = lanes[static_cast<size_t>(s)];
      l.learnHighArmed = l.learnHigh.getToggleState();
      if (l.learnHighArmed) {
        l.learnLowArmed = false;
        l.learnLow.setToggleState(false, juce::dontSendNotification);
      }
    };
    addAndMakeVisible(lane.learnHigh);

    style::configureLinear(lane.transpose, -24.0, 24.0, 1.0);
    lane.transpose.setDoubleClickReturnValue(true, 0.0);
    lane.transpose.onValueChange = [this, s] {
      proc.setSlotParamValue(
          s, "transpose",
          static_cast<float>(lanes[static_cast<size_t>(s)].transpose.getValue()));
      repaint();
    };
    addAndMakeVisible(lane.transpose);

    lane.sustain.setButtonText(TR_ID("quadra:stack.sustain", "Sust"));
    lane.sustain.setTooltip(TR_ID("quadra:stack.sustainTip", "Allow Sustain Pedal (CC 64)"));
    lane.sustain.onClick = [this, s] {
      proc.setSlotSustainEnabled(
          s, lanes[static_cast<size_t>(s)].sustain.getToggleState());
    };
    addAndMakeVisible(lane.sustain);

    lane.modWheel.setButtonText(TR_ID("quadra:stack.modWheel", "Mod"));
    lane.modWheel.setTooltip(TR_ID("quadra:stack.modWheelTip", "Allow Mod Wheel (CC 1)"));
    lane.modWheel.onClick = [this, s] {
      proc.setSlotModWheelEnabled(
          s, lanes[static_cast<size_t>(s)].modWheel.getToggleState());
    };
    addAndMakeVisible(lane.modWheel);

    lane.ccFilter.setButtonText(TR_ID("quadra:stack.ccFilter", "CC"));
    lane.ccFilter.setTooltip(TR_ID("quadra:stack.ccFilterTip", "Allow other MIDI CCs (drawbars, knobs)"));
    lane.ccFilter.onClick = [this, s] {
      proc.setSlotCcEnabled(
          s, lanes[static_cast<size_t>(s)].ccFilter.getToggleState());
    };
    addAndMakeVisible(lane.ccFilter);
  }
  startTimerHz(30);
}

QuadraMultiStackTab::~QuadraMultiStackTab() { stopTimer(); }

juce::Rectangle<int> QuadraMultiStackTab::rulerBounds() const {
  return getLocalBounds()
      .removeFromTop(kRulerHeight)
      .withTrimmedLeft(kControlStripW + kTrackGap);
}

juce::Rectangle<int> QuadraMultiStackTab::laneBounds(int slot) const {
  auto area = getLocalBounds().withTrimmedTop(kRulerHeight + 8);
  const int laneH =
      juce::jmax(76, (area.getHeight() - kLaneGap * (quadra::kNumSlots - 1)) /
                         quadra::kNumSlots);
  for (int s = 0; s < slot; ++s)
    area.removeFromTop(laneH + kLaneGap);
  return area.removeFromTop(laneH);
}

juce::Rectangle<int> QuadraMultiStackTab::zoneTrackBounds(int slot) const {
  return laneBounds(slot).withTrimmedLeft(kControlStripW + kTrackGap);
}

int QuadraMultiStackTab::noteAtX(int x) const {
  const auto ruler = rulerBounds();
  if (ruler.getWidth() <= 0)
    return 0;
  const float frac =
      juce::jlimit(0.0f, 1.0f, static_cast<float>(x - ruler.getX()) /
                                   static_cast<float>(ruler.getWidth()));
  return juce::jlimit(0, 127, static_cast<int>(frac * 127.0f + 0.5f));
}

int QuadraMultiStackTab::xAtNote(int note) const {
  const auto ruler = rulerBounds();
  return ruler.getX() +
         static_cast<int>(juce::jlimit(0, 128, note) /
                          128.0 * ruler.getWidth());
}

void QuadraMultiStackTab::paint(juce::Graphics &g) {
  g.fillAll(juce::Colour(kBackdrop));

  // Header label above the left control column.
  auto hdrArea =
      getLocalBounds().removeFromTop(kRulerHeight).removeFromLeft(kControlStripW);
  g.setColour(juce::Colour(kMutedText));
  g.setFont(BoutiqueLookAndFeel::condensedFont(11.0f));
  g.drawText(TR_ID("quadra:stack.header", "KEY ZONES & TRANSPOSE"),
             hdrArea.reduced(8, 0), juce::Justification::centredLeft);

  // --- Piano keyboard ruler (aligned 1:1 with the right zone tracks) --------
  const auto ruler = rulerBounds();
  for (int note = 0; note < 128; ++note) {
    const int x0 = xAtNote(note);
    const int x1 = xAtNote(note + 1);
    const bool black = isBlackKey(note);
    g.setColour(juce::Colour(black ? 0xff222730 : 0xffd6d2c8));
    g.fillRect(x0, ruler.getY(), juce::jmax(1, x1 - x0),
               black ? (ruler.getHeight() * 62) / 100 : ruler.getHeight());
    if (black) {
      g.setColour(juce::Colour(0xffcfc9be));
      g.fillRect(x0, ruler.getY() + (ruler.getHeight() * 62) / 100,
                 juce::jmax(1, x1 - x0),
                 ruler.getHeight() - (ruler.getHeight() * 62) / 100);
    }
  }
  g.setFont(BoutiqueLookAndFeel::monoFont(9.0f, true));
  for (int note = 0; note < 128; note += 12) {
    const int x = xAtNote(note);
    g.setColour(juce::Colour(0xff4a5160));
    g.drawVerticalLine(x, static_cast<float>(ruler.getY()),
                       static_cast<float>(ruler.getBottom()));
    g.setColour(juce::Colour(0xff1a1f28));
    g.drawText(QuadraSlotRoutingPopover::noteName(note), x + 2,
               ruler.getBottom() - 13, 30, 12, juce::Justification::left);
  }
  g.setColour(juce::Colour(kBorder));
  g.drawRect(ruler);

  // --- 4 Slot Lanes: Left Control Card + Right Visual Key-Zone Track --------
  for (int s = 0; s < quadra::kNumSlots; ++s) {
    const auto lane = laneBounds(s);
    const auto ctrlCard = lane.withWidth(kControlStripW);
    const auto track = zoneTrackBounds(s);

    const auto &r = proc.getSlotRouting(s);
    const int lo = r.keyLow.load();
    const int hi = r.keyHigh.load();
    const int tr = r.transpose.load();
    const auto engine = proc.getSlotEngine(s);
    const bool filled = engine != quadra::EngineType::Empty;
    const juce::Colour slotCol(kSlotColours[static_cast<size_t>(s)]);

    // 1. Left control strip card.
    g.setColour(juce::Colour(kCard));
    g.fillRoundedRectangle(ctrlCard.toFloat(), 6.0f);
    g.setColour(juce::Colour(kBorder));
    g.drawRoundedRectangle(ctrlCard.toFloat().reduced(0.5f), 6.0f, 1.0f);

    g.setColour(filled ? slotCol : juce::Colour(kRailDim));
    g.fillRoundedRectangle(ctrlCard.getX() + 1.0f, ctrlCard.getY() + 6.0f,
                           static_cast<float>(kAccentRailW),
                           ctrlCard.getHeight() - 12.0f, 2.0f);

    // Top metadata row inside control card: [1] EngineName    C-2..G8
    auto headerRow =
        ctrlCard.reduced(12, 8).withTrimmedLeft(kAccentRailW).removeFromTop(20);
    auto badge = headerRow.removeFromLeft(20);
    g.setColour(filled ? slotCol.withAlpha(0.18f) : juce::Colour(kBarBg));
    g.fillRoundedRectangle(badge.toFloat(), 4.0f);
    g.setColour(filled ? slotCol : juce::Colour(kMutedText));
    g.setFont(BoutiqueLookAndFeel::uiFont(12.0f, true));
    g.drawText(juce::String(s + 1), badge, juce::Justification::centred);
    headerRow.removeFromLeft(6);

    auto rangeArea = headerRow.removeFromRight(84);
    g.setColour(juce::Colour(kText));
    g.setFont(BoutiqueLookAndFeel::uiFont(12.5f, true));
    g.drawText(engineLabel(engine), headerRow,
               juce::Justification::centredLeft, true);

    g.setColour(filled ? slotCol : juce::Colour(kMutedText));
    g.setFont(BoutiqueLookAndFeel::monoFont(10.5f, true));
    g.drawText(QuadraSlotRoutingPopover::noteName(lo) + ".." +
                   QuadraSlotRoutingPopover::noteName(hi),
               rangeArea, juce::Justification::centredRight);

    // Transpose label + readout on the bottom row.
    auto trRow = ctrlCard.reduced(12, 8)
                     .withTrimmedLeft(kAccentRailW)
                     .removeFromBottom(22);
    g.setColour(juce::Colour(kMutedText));
    g.setFont(BoutiqueLookAndFeel::condensedFont(10.0f));
    g.drawText(TR_ID("quadra:stack.transpose", "TRANSPOSE"),
               trRow.removeFromLeft(64), juce::Justification::centredLeft);
    const juce::String trStr =
        (tr > 0 ? "+" : "") + juce::String(tr) + " st";
    g.setColour(juce::Colour(tr != 0 ? kAccent : kText));
    g.setFont(BoutiqueLookAndFeel::monoFont(10.5f, false));
    g.drawText(trStr, trRow.removeFromRight(42),
               juce::Justification::centredRight);

    // 2. Right visual key-zone track (zero overlapping controls!).
    g.setColour(juce::Colour(kCard));
    g.fillRoundedRectangle(track.toFloat(), 6.0f);
    g.setColour(juce::Colour(kBorder));
    g.drawRoundedRectangle(track.toFloat().reduced(0.5f), 6.0f, 1.0f);

    // Subtle vertical octave guide lines matching the ruler above.
    g.setColour(juce::Colour(kBorder).withAlpha(0.55f));
    for (int note = 12; note < 128; note += 12) {
      const int x = xAtNote(note);
      g.drawVerticalLine(x, static_cast<float>(track.getY() + 2),
                         static_cast<float>(track.getBottom() - 2));
    }

    // Colored key-zone bar.
    const int x0 = xAtNote(lo);
    const int x1 = xAtNote(hi + 1);
    auto zone = juce::Rectangle<int>(x0, track.getY() + 6,
                                     juce::jmax(8, x1 - x0),
                                     track.getHeight() - 12);
    g.setColour(slotCol.withAlpha(filled ? 0.34f : 0.12f));
    g.fillRoundedRectangle(zone.toFloat(), 5.0f);
    g.setColour(slotCol.withAlpha(filled ? 0.92f : 0.35f));
    g.drawRoundedRectangle(zone.toFloat(), 5.0f, 1.5f);

    // Tactile edge drag handles.
    g.setColour(slotCol);
    g.fillRoundedRectangle(static_cast<float>(zone.getX()),
                           static_cast<float>(zone.getY() + 4), 4.0f,
                           static_cast<float>(zone.getHeight() - 8), 2.0f);
    g.fillRoundedRectangle(static_cast<float>(zone.getRight() - 4),
                           static_cast<float>(zone.getY() + 4), 4.0f,
                           static_cast<float>(zone.getHeight() - 8), 2.0f);

    // Clean zone label inside the bar when wide enough.
    if (zone.getWidth() >= 96) {
      g.setColour(juce::Colour(kText).withAlpha(filled ? 0.95f : 0.55f));
      g.setFont(BoutiqueLookAndFeel::monoFont(11.0f, true));
      g.drawText(QuadraSlotRoutingPopover::noteName(lo) + "  -  " +
                     QuadraSlotRoutingPopover::noteName(hi),
                 zone.reduced(10, 0), juce::Justification::centredLeft, false);
    }
  }
}

void QuadraMultiStackTab::resized() {
  for (int s = 0; s < quadra::kNumSlots; ++s) {
    auto ctrlCard = laneBounds(s).withWidth(kControlStripW);
    auto inner = ctrlCard.reduced(12, 8).withTrimmedLeft(kAccentRailW);
    inner.removeFromTop(24); // slot badge + engine + range header

    auto &l = lanes[static_cast<size_t>(s)];

    // Bottom row: [TRANSPOSE label] [slider] [+0 st]
    auto trRow = inner.removeFromBottom(22);
    trRow.removeFromLeft(66);
    trRow.removeFromRight(46);
    l.transpose.setBounds(trRow);

    // Middle rows: [Learn Low] [Learn High] + [Sust] [Mod] [CC]
    auto midArea = inner;
    auto btnRow = midArea.removeFromTop(24);
    l.learnLow.setBounds(btnRow.removeFromLeft(82));
    btnRow.removeFromLeft(6);
    l.learnHigh.setBounds(btnRow.removeFromLeft(82));
    midArea.removeFromTop(4);
    auto filterRow = midArea.removeFromTop(22);
    l.sustain.setBounds(filterRow.removeFromLeft(74));
    filterRow.removeFromLeft(4);
    l.modWheel.setBounds(filterRow.removeFromLeft(74));
    filterRow.removeFromLeft(4);
    l.ccFilter.setBounds(filterRow.removeFromLeft(74));
  }
}

void QuadraMultiStackTab::mouseDown(const juce::MouseEvent &e) {
  dragSlot = -1;
  dragEdge = -1;
  for (int s = 0; s < quadra::kNumSlots; ++s) {
    const auto track = zoneTrackBounds(s);
    if (!track.contains(e.getPosition()))
      continue;
    const auto &r = proc.getSlotRouting(s);
    const int xLo = xAtNote(r.keyLow.load());
    const int xHi = xAtNote(r.keyHigh.load() + 1);
    const int x = e.getPosition().x;
    if (std::abs(x - xLo) <= 8) {
      dragSlot = s;
      dragEdge = 0;
    } else if (std::abs(x - xHi) <= 8) {
      dragSlot = s;
      dragEdge = 1;
    } else if (x > xLo && x < xHi) {
      dragSlot = s;
      dragEdge = (x - xLo < xHi - x) ? 0 : 1;
    }
    if (dragSlot >= 0)
      break;
  }
}

void QuadraMultiStackTab::mouseDrag(const juce::MouseEvent &e) {
  if (dragSlot < 0)
    return;
  const int note = noteAtX(e.getPosition().x);
  auto &r = proc.getSlotRouting(dragSlot);
  const int lo = r.keyLow.load();
  const int hi = r.keyHigh.load();
  if (dragEdge == 0)
    proc.setSlotKeyRange(dragSlot, juce::jmin(note, hi), hi);
  else
    proc.setSlotKeyRange(dragSlot, lo, juce::jmax(note, lo));
  repaint();
}

void QuadraMultiStackTab::mouseUp(const juce::MouseEvent &) {
  dragSlot = -1;
  dragEdge = -1;
}

void QuadraMultiStackTab::refreshControls() {
  for (int s = 0; s < quadra::kNumSlots; ++s) {
    auto &l = lanes[static_cast<size_t>(s)];
    const auto &r = proc.getSlotRouting(s);
    if (!l.transpose.isMouseButtonDown())
      l.transpose.setValue(r.transpose.load(), juce::dontSendNotification);
    l.sustain.setToggleState(r.sustainEnabled.load(),
                             juce::dontSendNotification);
    l.modWheel.setToggleState(r.modWheelEnabled.load(),
                              juce::dontSendNotification);
    l.ccFilter.setToggleState(r.ccEnabled.load(),
                              juce::dontSendNotification);
  }
}

void QuadraMultiStackTab::refreshLabels() {
  for (auto &l : lanes) {
    l.learnLow.setButtonText(TR_ID("quadra:stack.learnLow", "Learn Low"));
    l.learnHigh.setButtonText(TR_ID("quadra:stack.learnHigh", "Learn High"));
    l.sustain.setButtonText(TR_ID("quadra:stack.sustain", "Sust"));
    l.modWheel.setButtonText(TR_ID("quadra:stack.modWheel", "Mod"));
    l.ccFilter.setButtonText(TR_ID("quadra:stack.ccFilter", "CC"));
  }
  repaint();
}

void QuadraMultiStackTab::timerCallback() {
  // MIDI learn: capture the next played note for armed lanes.
  for (int s = 0; s < quadra::kNumSlots; ++s) {
    auto &l = lanes[static_cast<size_t>(s)];
    if (!l.learnLowArmed && !l.learnHighArmed)
      continue;
    const int note = proc.getAndClearLastInputNote();
    if (note < 0)
      continue;
    const auto &r = proc.getSlotRouting(s);
    if (l.learnLowArmed) {
      proc.setSlotKeyRange(s, juce::jmin(note, r.keyHigh.load()),
                           r.keyHigh.load());
      l.learnLowArmed = false;
      l.learnLow.setToggleState(false, juce::dontSendNotification);
    } else {
      proc.setSlotKeyRange(s, r.keyLow.load(), juce::jmax(note, r.keyLow.load()));
      l.learnHighArmed = false;
      l.learnHigh.setToggleState(false, juce::dontSendNotification);
    }
  }
  refreshControls();
  repaint();
}

} // namespace quadra::ui
