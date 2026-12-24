#include "QuadraWalkthroughOverlay.h"

#include "I18n.h"

namespace {

constexpr juce::uint32 kMaskColour = 0xb8090c11;
constexpr juce::uint32 kCardBgColour = 0xff161b23;
constexpr juce::uint32 kCardBorderColour = 0xff323d4f;
constexpr juce::uint32 kAccentColour = 0xffd99b38;
constexpr juce::uint32 kPrimaryTextColour = 0xfff0ece4;
constexpr juce::uint32 kMutedTextColour = 0xffa7b3c4;
constexpr juce::uint32 kBtnBgColour = 0xff202734;
constexpr juce::uint32 kPrimaryBtnTextColour = 0xff14171c;

void styleSecondary(juce::TextButton &btn) {
  btn.setColour(juce::TextButton::buttonColourId, juce::Colour(kBtnBgColour));
  btn.setColour(juce::TextButton::textColourOffId,
                juce::Colour(kPrimaryTextColour));
}

void stylePrimary(juce::TextButton &btn) {
  btn.setColour(juce::TextButton::buttonColourId, juce::Colour(kAccentColour));
  btn.setColour(juce::TextButton::textColourOffId,
                juce::Colour(kPrimaryBtnTextColour));
}

} // namespace

QuadraWalkthroughOverlay::QuadraWalkthroughOverlay(Callbacks cbs)
    : callbacks(std::move(cbs)) {
  setInterceptsMouseClicks(true, true);
  setWantsKeyboardFocus(true);

  populateStops();

  badgeLabel.setColour(juce::Label::textColourId, juce::Colour(kAccentColour));
  badgeLabel.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::bold)));
  addAndMakeVisible(badgeLabel);

  titleLabel.setColour(juce::Label::textColourId,
                       juce::Colour(kPrimaryTextColour));
  titleLabel.setFont(juce::Font(juce::FontOptions(17.5f, juce::Font::bold)));
  addAndMakeVisible(titleLabel);

  bodyLabel.setColour(juce::Label::textColourId,
                      juce::Colour(kMutedTextColour));
  bodyLabel.setFont(juce::Font(juce::FontOptions(13.5f)));
  bodyLabel.setJustificationType(juce::Justification::topLeft);
  addAndMakeVisible(bodyLabel);

  styleSecondary(skipButton);
  skipButton.onClick = [this] {
    if (callbacks.onDismiss)
      callbacks.onDismiss();
  };
  addAndMakeVisible(skipButton);

  styleSecondary(backButton);
  backButton.onClick = [this] {
    if (currentStop > 0)
      goToStop(currentStop - 1);
  };
  addAndMakeVisible(backButton);

  stylePrimary(nextButton);
  nextButton.onClick = [this] {
    if (currentStop + 1 < static_cast<int>(stops.size())) {
      goToStop(currentStop + 1);
    } else if (callbacks.onDismiss) {
      callbacks.onDismiss();
    }
  };
  addAndMakeVisible(nextButton);

  goToStop(0);
}

void QuadraWalkthroughOverlay::populateStops() {
  stops = {
      {"plugin:tour_bar_title",
       "5-in-1 Instrument Switcher",
       "plugin:tour_bar_body",
       "Switch between all five Fanfare instruments right here — or automate "
       "the Instrument parameter from your DAW. Switching cleanly silences the "
       "previous engine so notes never hang.",
       TargetRegion::TopBar,
       true,
       quadra::Instrument::SoundFont},

      {"plugin:tour_sf2_title",
       "Quadra SF2/SFZ Workstation",
       "plugin:tour_sf2_body",
       "Layer or split up to four SF2/SFZ parts with per-part EQ, insert FX, "
       "shared Leslie/Tremolo, lush reverb, and drag-and-drop sound loading. "
       "Use the built-in Library Drawer to browse or download the free starter "
       "packs.",
       TargetRegion::ActiveFaceplate,
       true,
       quadra::Instrument::SoundFont},

      {"plugin:tour_b3_title",
       "B3 Tonewheel Organ & Leslie 122",
       "plugin:tour_b3_body",
       "Full 9-drawbar tonewheel organ with key click, harmonic percussion, "
       "scanner vibrato/chorus, tube overdrive, and a dual-rotor Leslie 122 "
       "speaker emulation.",
       TargetRegion::ActiveFaceplate,
       true,
       quadra::Instrument::B3Organ},

      {"plugin:tour_ep_title",
       "Electric Piano (Rhodes & Wurlitzer)",
       "plugin:tour_ep_body",
       "Physical-modeled tine and reed electric pianos with bark, bell, "
       "stereo tremolo, phaser, and vintage amp saturation — ready to play "
       "with zero sample download.",
       TargetRegion::ActiveFaceplate,
       true,
       quadra::Instrument::EpPiano},

      {"plugin:tour_fm_title",
       "Poloshirt 6-Op FM Synth",
       "plugin:tour_fm_body",
       "Classic 6-operator FM synthesis with 32 algorithms, DX7 SysEx patch "
       "compatibility, and built-in chorus, delay, and reverb.",
       TargetRegion::ActiveFaceplate,
       true,
       quadra::Instrument::FmSynth},

      {"plugin:tour_va_title",
       "Hairspray Virtual Analog Synth",
       "plugin:tour_va_body",
       "Dual-oscillator analog-modeled polysynth with ladder/SVF filtering, "
       "modulation matrix, arpeggiator, and stereo effects.",
       TargetRegion::ActiveFaceplate,
       true,
       quadra::Instrument::VaSynth},

      {"plugin:tour_footer_title",
       "Setup, Tour & 22 Languages",
       "plugin:tour_footer_body",
       "Re-open Setup (Audio/MIDI & Sound Library), replay this guided tour, "
       "or switch between 22 interface languages live from the footer anytime.",
       TargetRegion::FooterBar,
       true,
       quadra::Instrument::SoundFont},
  };
}

void QuadraWalkthroughOverlay::goToStop(int index) {
  if (stops.empty())
    return;
  currentStop = juce::jlimit(0, static_cast<int>(stops.size()) - 1, index);
  const auto &stop = stops[static_cast<size_t>(currentStop)];
  if (stop.switchInstrument && callbacks.onSelectInstrument)
    callbacks.onSelectInstrument(stop.instrument);
  refreshStopUI();
  resized();
  repaint();
}

void QuadraWalkthroughOverlay::refreshStopUI() {
  const auto &stop = stops[static_cast<size_t>(currentStop)];
  badgeLabel.setText(
      TR_ID("plugin:tour_badge", "GUIDED TOUR") + "   " +
          juce::String(currentStop + 1) + " / " +
          juce::String(static_cast<int>(stops.size())),
      juce::dontSendNotification);
  titleLabel.setText(TR_ID(stop.titleId, stop.titleFallback),
                     juce::dontSendNotification);
  bodyLabel.setText(TR_ID(stop.bodyId, stop.bodyFallback),
                    juce::dontSendNotification);

  skipButton.setButtonText(TR_ID("plugin:tour_skip", "Close Tour"));
  backButton.setButtonText(TR_ID("plugin:tour_back", "Back"));
  backButton.setEnabled(currentStop > 0);

  const bool isLast = (currentStop + 1 == static_cast<int>(stops.size()));
  nextButton.setButtonText(isLast ? TR_ID("plugin:tour_done", "Done")
                                  : TR_ID("plugin:tour_next", "Next"));
}

juce::Rectangle<int> QuadraWalkthroughOverlay::currentHighlightBounds() const {
  if (stops.empty() || !callbacks.getRegionBounds)
    return {};
  const auto &stop = stops[static_cast<size_t>(currentStop)];
  auto r = callbacks.getRegionBounds(stop.region);
  if (stop.region == TargetRegion::ActiveFaceplate)
    r = r.reduced(12, 12);
  return r;
}

juce::Rectangle<int> QuadraWalkthroughOverlay::calloutBoundsFor(
    juce::Rectangle<int> highlight) const {
  constexpr int cardW = 460;
  constexpr int cardH = 196;
  constexpr int margin = 16;

  const auto bounds = getLocalBounds();
  int x = highlight.isEmpty() ? bounds.getCentreX() - cardW / 2
                              : highlight.getCentreX() - cardW / 2;
  x = juce::jlimit(margin, juce::jmax(margin, bounds.getWidth() - cardW - margin),
                   x);

  const auto &stop = stops[static_cast<size_t>(currentStop)];
  int y = bounds.getCentreY() - cardH / 2;
  if (stop.region == TargetRegion::TopBar) {
    y = highlight.getBottom() + margin;
  } else if (stop.region == TargetRegion::FooterBar) {
    y = highlight.getY() - cardH - margin;
  } else {
    // ActiveFaceplate: anchor neatly near the bottom-right so the faceplate
    // stays clearly visible while reading the callout.
    x = juce::jmax(margin, bounds.getWidth() - cardW - 28);
    y = juce::jmax(margin, highlight.getBottom() - cardH - 20);
  }

  y = juce::jlimit(margin,
                   juce::jmax(margin, bounds.getHeight() - cardH - margin), y);
  return {x, y, cardW, cardH};
}

void QuadraWalkthroughOverlay::paint(juce::Graphics &g) {
  const auto highlight = currentHighlightBounds();

  juce::Path mask;
  mask.setUsingNonZeroWinding(false);
  mask.addRectangle(getLocalBounds().toFloat());
  if (!highlight.isEmpty())
    mask.addRoundedRectangle(highlight.toFloat(), 6.0f);

  g.setColour(juce::Colour(kMaskColour));
  g.fillPath(mask);

  if (!highlight.isEmpty()) {
    g.setColour(juce::Colour(kAccentColour));
    g.drawRoundedRectangle(highlight.toFloat(), 6.0f, 2.5f);
  }

  const auto card = calloutBoundsFor(highlight).toFloat();
  g.setColour(juce::Colour(kCardBgColour));
  g.fillRoundedRectangle(card, 8.0f);
  g.setColour(juce::Colour(kCardBorderColour));
  g.drawRoundedRectangle(card, 8.0f, 1.5f);
  g.setColour(juce::Colour(kAccentColour));
  g.fillRect(card.getX() + 1.0f, card.getY() + 1.0f, card.getWidth() - 2.0f,
             3.0f);
}

void QuadraWalkthroughOverlay::resized() {
  const auto highlight = currentHighlightBounds();
  auto card = calloutBoundsFor(highlight).reduced(18, 16);

  badgeLabel.setBounds(card.removeFromTop(18));
  card.removeFromTop(4);
  titleLabel.setBounds(card.removeFromTop(24));
  card.removeFromTop(6);

  auto footer = card.removeFromBottom(32);
  card.removeFromBottom(8);
  bodyLabel.setBounds(card);

  skipButton.setBounds(footer.removeFromLeft(105));
  nextButton.setBounds(footer.removeFromRight(96));
  footer.removeFromRight(8);
  backButton.setBounds(footer.removeFromRight(84));
}

bool QuadraWalkthroughOverlay::keyPressed(const juce::KeyPress &key) {
  if (key == juce::KeyPress::escapeKey) {
    if (callbacks.onDismiss)
      callbacks.onDismiss();
    return true;
  }
  if (key == juce::KeyPress::rightKey || key == juce::KeyPress::returnKey) {
    if (currentStop + 1 < static_cast<int>(stops.size()))
      goToStop(currentStop + 1);
    else if (callbacks.onDismiss)
      callbacks.onDismiss();
    return true;
  }
  if (key == juce::KeyPress::leftKey && currentStop > 0) {
    goToStop(currentStop - 1);
    return true;
  }
  return false;
}
