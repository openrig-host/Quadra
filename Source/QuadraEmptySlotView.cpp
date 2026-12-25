#include "QuadraEmptySlotView.h"

#include "I18n.h"
#include "QuadraPluginProcessor.h"

namespace quadra::ui {

namespace {
constexpr juce::uint32 kBackdropColour = 0xff14171c;
constexpr juce::uint32 kCardColour = 0xff1a1f28;
constexpr juce::uint32 kCardHoverColour = 0xff242c38;
constexpr juce::uint32 kCardBorderColour = 0xff252b36;
constexpr juce::uint32 kTitleColour = 0xfff2e8d5;
constexpr juce::uint32 kDescColour = 0xff9aa6b8;
constexpr juce::uint32 kAccentColour = 0xffd99b38;
} // namespace

const std::array<QuadraEmptySlotView::EngineCard, 5>
    QuadraEmptySlotView::kCards = {{
        {quadra::EngineType::SoundFont, "quadra:engine.sampler", "Tapedeck",
         "quadra:empty.sampler.desc", "Play SF2/SFZ sample libraries"},
        {quadra::EngineType::B3Organ, "quadra:engine.b3", "B3 Organ",
         "quadra:empty.b3.desc", "Tonewheel organ with Leslie 122"},
        {quadra::EngineType::EpPiano, "quadra:engine.ep", "Electric Piano",
         "quadra:empty.ep.desc", "Rhodes / Wurlitzer style E-piano"},
        {quadra::EngineType::FmSynth, "quadra:engine.fm", "Poloshirt FM",
         "quadra:empty.fm.desc", "6-operator FM synthesis"},
        {quadra::EngineType::VaSynth, "quadra:engine.va", "Hairspray VA",
         "quadra:empty.va.desc", "Virtual-analog polysynth"},
    }};

QuadraEmptySlotView::QuadraEmptySlotView(QuadraPluginProcessor &p, int slotIndex)
    : proc(p), slot(juce::jlimit(0, quadra::kNumSlots - 1, slotIndex)) {
  setInterceptsMouseClicks(true, true);
}

juce::Rectangle<int> QuadraEmptySlotView::cardBounds(int index) const {
  auto area = getLocalBounds().reduced(24, 20);
  // Header strip for the title, then a responsive grid: 5 across on wide
  // canvases, 3 + 2 on narrow ones.
  area.removeFromTop(44);
  const bool wide = area.getWidth() >= 760;
  const int cols = wide ? 5 : 3;
  const int rows = wide ? 1 : 2;
  const int gap = 14;
  const int cardW = (area.getWidth() - gap * (cols - 1)) / cols;
  const int cardH = (area.getHeight() - gap * (rows - 1)) / rows;
  const int col = index % cols;
  const int row = index / cols;
  return {area.getX() + col * (cardW + gap),
          area.getY() + row * (cardH + gap), cardW, cardH};
}

int QuadraEmptySlotView::cardAt(juce::Point<int> pos) const {
  for (int i = 0; i < (int)kCards.size(); ++i)
    if (cardBounds(i).contains(pos))
      return i;
  return -1;
}

void QuadraEmptySlotView::paint(juce::Graphics &g) {
  g.fillAll(juce::Colour(kBackdropColour));

  auto area = getLocalBounds().reduced(24, 20);
  auto header = area.removeFromTop(44);

  g.setColour(juce::Colour(kTitleColour));
  g.setFont(juce::FontOptions(20.0f, juce::Font::bold));
  g.drawText(TR_ID("quadra:empty.title", "Empty Slot") + " " +
                 juce::String(slot + 1),
             header.removeFromLeft(juce::jmin(320, header.getWidth())),
             juce::Justification::centredLeft);

  g.setColour(juce::Colour(kDescColour));
  g.setFont(juce::FontOptions(13.0f));
  g.drawText(TR_ID("quadra:empty.subtitle",
                   "Choose an engine to load into this slot"),
             header, juce::Justification::centredLeft);

  for (int i = 0; i < (int)kCards.size(); ++i) {
    const auto &card = kCards[static_cast<size_t>(i)];
    const auto bounds = cardBounds(i);
    const bool hovered = (i == hoveredCard);

    g.setColour(juce::Colour(hovered ? kCardHoverColour : kCardColour));
    g.fillRoundedRectangle(bounds.toFloat(), 8.0f);
    g.setColour(juce::Colour(hovered ? kAccentColour : kCardBorderColour));
    g.drawRoundedRectangle(bounds.toFloat().reduced(0.5f), 8.0f,
                           hovered ? 2.0f : 1.0f);

    auto textArea = bounds.reduced(14, 12);
    g.setColour(juce::Colour(kTitleColour));
    g.setFont(juce::FontOptions(16.0f, juce::Font::bold));
    g.drawText(TR_ID(card.titleId, card.titleEn),
               textArea.removeFromTop(24), juce::Justification::centredLeft);

    g.setColour(juce::Colour(kDescColour));
    g.setFont(juce::FontOptions(12.5f));
    g.drawFittedText(TR_ID(card.descId, card.descEn), textArea,
                     juce::Justification::topLeft, 3);

    // Click-to-load affordance
    g.setColour(juce::Colour(hovered ? kAccentColour : kCardBorderColour));
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    g.drawText(TR_ID("quadra:empty.load", "Click to load"),
               bounds.reduced(14, 10).removeFromBottom(20),
               juce::Justification::centredLeft);
  }
}

void QuadraEmptySlotView::resized() {}

void QuadraEmptySlotView::mouseMove(const juce::MouseEvent &e) {
  const int card = cardAt(e.position.roundToInt());
  if (card != hoveredCard) {
    hoveredCard = card;
    repaint();
  }
}

void QuadraEmptySlotView::mouseExit(const juce::MouseEvent &) {
  if (hoveredCard != -1) {
    hoveredCard = -1;
    repaint();
  }
}

void QuadraEmptySlotView::mouseUp(const juce::MouseEvent &e) {
  const int card = cardAt(e.position.roundToInt());
  if (card >= 0) {
    proc.setSlotEngine(slot, kCards[static_cast<size_t>(card)].engine);
    hoveredCard = -1;
  }
}

} // namespace quadra::ui
