#pragma once

#include <JuceHeader.h>

#include <cmath>

#include "QuadraParamSpecs.h"

namespace quadra::ui {

// Crisp, resolution-independent vector rendering of the Quadra app icon
// (dark charcoal-slate squircle, cool-gray hairline rim, 4-quadrant "Q" with
// amber-orange calligraphic tail) whose center glyph morphs to match the
// currently active sub-instrument inside the 5-in-1 plugin.
class QuadraBrandMark : public juce::Component {
public:
  QuadraBrandMark() { setInterceptsMouseClicks(false, false); }

  void setInstrument(quadra::Instrument inst) {
    if (instrument != inst) {
      instrument = inst;
      repaint();
    }
  }

  quadra::Instrument getInstrument() const noexcept { return instrument; }

  void paint(juce::Graphics &g) override {
    const auto bounds = getLocalBounds().toFloat();
    const float size = juce::jmin(bounds.getWidth(), bounds.getHeight());
    if (size < 8.0f)
      return;

    const auto sq =
        juce::Rectangle<float>(size, size).withCentre(bounds.getCentre());
    const float u = size / 100.0f; // normalized 100x100 design grid

    // 1. Dark charcoal-slate squircle container + cool-gray hairline rim
    const float corner = 22.0f * u;
    const auto box = sq.reduced(1.5f * u);
    g.setColour(juce::Colour(kSquircleBg));
    g.fillRoundedRectangle(box, corner);
    g.setColour(juce::Colour(kSquircleRim));
    g.drawRoundedRectangle(box, corner, juce::jmax(1.0f, 2.2f * u));

    // 2. Four-quadrant "Q" ring (3 off-white quadrants + amber bottom-right)
    const float cx = sq.getCentreX();
    const float cy = sq.getCentreY() - 1.5f * u;
    const float ringRadius = 29.0f * u;
    const float strokeW = 10.5f * u;
    const float gapRad = 0.11f;

    constexpr float kHalfPi = juce::MathConstants<float>::halfPi;
    constexpr float kPi = juce::MathConstants<float>::pi;
    constexpr float kTwoPi = juce::MathConstants<float>::twoPi;

    auto drawQuadrant = [&](float startAngle, float endAngle,
                            juce::uint32 colour) {
      juce::Path arc;
      arc.addCentredArc(cx, cy, ringRadius, ringRadius, 0.0f, startAngle,
                        endAngle, true);
      g.setColour(juce::Colour(colour));
      g.strokePath(arc, juce::PathStrokeType(strokeW,
                                             juce::PathStrokeType::mitered,
                                             juce::PathStrokeType::butt));
    };

    // JUCE addCentredArc uses 0 = 12 o'clock, clockwise:
    // TR (0..pi/2), BR (pi/2..pi), BL (pi..3pi/2), TL (3pi/2..2pi).
    drawQuadrant(gapRad, kHalfPi - gapRad, kMarkWhite);             // TR
    drawQuadrant(kPi + gapRad, 1.5f * kPi - gapRad, kMarkWhite);    // BL
    drawQuadrant(1.5f * kPi + gapRad, kTwoPi - gapRad, kMarkWhite); // TL
    drawQuadrant(kHalfPi + gapRad, kPi - gapRad, kFanfareAmber);    // BR

    // 3. Calligraphic amber-orange Q tail sweeping from bottom-right quadrant
    juce::Path tail;
    const float tx0 = cx + 14.0f * u;
    const float ty0 = cy + 23.0f * u;
    tail.startNewSubPath(tx0, ty0);
    tail.cubicTo(cx + 22.0f * u, cy + 31.0f * u, cx + 29.0f * u,
                 cy + 36.0f * u, cx + 35.0f * u, cy + 31.0f * u);
    g.setColour(juce::Colour(kFanfareAmber));
    g.strokePath(tail, juce::PathStrokeType(7.2f * u,
                                            juce::PathStrokeType::curved,
                                            juce::PathStrokeType::rounded));
    // Ball terminal echoing Fanfare's orange 'f'
    g.fillEllipse(cx + 32.0f * u, cy + 26.5f * u, 7.0f * u, 7.0f * u);

    // 4. Center glyph morphing per active sub-instrument
    const auto inner =
        juce::Rectangle<float>(30.0f * u, 28.0f * u).withCentre({cx, cy});
    paintCenterGlyph(g, inner, u);
  }

private:
  static constexpr juce::uint32 kSquircleBg = 0xff1f2227;
  static constexpr juce::uint32 kSquircleRim = 0xff3a3f49;
  static constexpr juce::uint32 kMarkWhite = 0xfff0f2f5;
  static constexpr juce::uint32 kFanfareAmber = 0xfff59e2d;

  void paintCenterGlyph(juce::Graphics &g, juce::Rectangle<float> r,
                        float u) const {
    switch (instrument) {
    case quadra::Instrument::SoundFont: {
      // 4-bar studio level meter (3 off-white + 1 amber-orange)
      constexpr float heights[4] = {0.62f, 0.92f, 0.50f, 0.96f};
      const float barW = 4.6f * u;
      const float gap = 2.6f * u;
      const float totalW = 4.0f * barW + 3.0f * gap;
      float x = r.getCentreX() - totalW * 0.5f;
      const float bottom = r.getBottom() - 2.0f * u;
      const float maxH = r.getHeight() - 4.0f * u;
      for (int i = 0; i < 4; ++i) {
        const float h = maxH * heights[i];
        g.setColour(juce::Colour(i == 3 ? kFanfareAmber : kMarkWhite));
        g.fillRoundedRectangle(x, bottom - h, barW, h, barW * 0.5f);
        x += barW + gap;
      }
      break;
    }

    case quadra::Instrument::B3Organ: {
      // 5 hanging organ drawbars with bottom pull-tabs
      constexpr float pulls[5] = {0.88f, 0.60f, 0.94f, 0.45f, 0.72f};
      const float barW = 3.6f * u;
      const float gap = 2.1f * u;
      const float totalW = 5.0f * barW + 4.0f * gap;
      float x = r.getCentreX() - totalW * 0.5f;
      const float top = r.getY() + 2.0f * u;
      const float maxH = r.getHeight() - 4.0f * u;
      for (int i = 0; i < 5; ++i) {
        const float h = maxH * pulls[i];
        const bool accent = (i == 0 || i == 2);
        g.setColour(juce::Colour(accent ? kFanfareAmber : kMarkWhite));
        g.fillRoundedRectangle(x, top, barW, h, 1.2f * u);
        x += barW + gap;
      }
      break;
    }

    case quadra::Instrument::EpPiano: {
      // 4 white keys + 2 amber raised sharps (electric piano keybed)
      const float keyW = 5.6f * u;
      const float gap = 1.4f * u;
      const float totalW = 4.0f * keyW + 3.0f * gap;
      const float startX = r.getCentreX() - totalW * 0.5f;
      const float top = r.getY() + 3.0f * u;
      const float keyH = r.getHeight() - 6.0f * u;
      g.setColour(juce::Colour(kMarkWhite));
      for (int i = 0; i < 4; ++i) {
        g.fillRoundedRectangle(startX + i * (keyW + gap), top, keyW, keyH,
                               1.4f * u);
      }
      const float sharpW = 4.2f * u;
      const float sharpH = keyH * 0.58f;
      g.setColour(juce::Colour(kFanfareAmber));
      g.fillRoundedRectangle(startX + keyW + gap * 0.5f - sharpW * 0.5f, top,
                             sharpW, sharpH, 1.2f * u);
      g.fillRoundedRectangle(
          startX + 2.0f * (keyW + gap) + keyW + gap * 0.5f - sharpW * 0.5f, top,
          sharpW, sharpH, 1.2f * u);
      break;
    }

    case quadra::Instrument::FmSynth: {
      // Clean FM sine carrier wave (white first half, amber modulated peak)
      juce::Path wave;
      const float x0 = r.getX() + 1.0f * u;
      const float w = r.getWidth() - 2.0f * u;
      const float cy = r.getCentreY();
      const float amp = r.getHeight() * 0.36f;
      constexpr int kSteps = 24;
      for (int i = 0; i <= kSteps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(kSteps);
        const float px = x0 + t * w;
        const float py =
            cy - std::sin(t * juce::MathConstants<float>::twoPi +
                          0.55f * std::sin(t * 2.0f *
                                           juce::MathConstants<float>::twoPi)) *
                     amp;
        if (i == 0)
          wave.startNewSubPath(px, py);
        else
          wave.lineTo(px, py);
      }
      g.setColour(juce::Colour(kFanfareAmber));
      g.strokePath(wave, juce::PathStrokeType(3.6f * u,
                                              juce::PathStrokeType::curved,
                                              juce::PathStrokeType::rounded));
      break;
    }

    case quadra::Instrument::VaSynth: {
      // Crisp analog sawtooth waveform
      juce::Path saw;
      const float x0 = r.getX() + 2.0f * u;
      const float x1 = r.getRight() - 2.0f * u;
      const float xm = r.getCentreX();
      const float top = r.getY() + 4.5f * u;
      const float bot = r.getBottom() - 4.5f * u;
      saw.startNewSubPath(x0, bot);
      saw.lineTo(xm, top);
      saw.lineTo(xm, bot);
      saw.lineTo(x1, top);
      g.setColour(juce::Colour(kFanfareAmber));
      g.strokePath(saw, juce::PathStrokeType(3.6f * u,
                                             juce::PathStrokeType::mitered,
                                             juce::PathStrokeType::rounded));
      break;
    }

    case quadra::Instrument::Count:
      break;
    }
  }

  quadra::Instrument instrument = quadra::Instrument::SoundFont;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(QuadraBrandMark)
};

} // namespace quadra::ui
