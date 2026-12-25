#pragma once

#include <JuceHeader.h>

#include "I18n.h"
#include "QuadraSlotConfig.h"

// Shared visual style + small UI helpers for the Quadra multi workstation
// (slim top bar, MULTI workspace tabs). Keep colours in one place so the
// Omnisphere-style slate/amber look stays consistent across all views.
namespace quadra::ui::style {

constexpr juce::uint32 kBarBg = 0xff111419;
constexpr juce::uint32 kBorder = 0xff252b36;
constexpr juce::uint32 kCard = 0xff1a1f28;
constexpr juce::uint32 kCardSelected = 0xff242c38;
constexpr juce::uint32 kAccent = 0xffd99b38;
constexpr juce::uint32 kText = 0xfff2e8d5;
constexpr juce::uint32 kMutedText = 0xff9aa6b8;
constexpr juce::uint32 kDotIdle = 0xff3a3f49;
constexpr juce::uint32 kDotActive = 0xff7bc47f;
constexpr juce::uint32 kBackdrop = 0xff14171c;
constexpr juce::uint32 kMeterHot = 0xffd99b38;
constexpr juce::uint32 kMeterGreen = 0xff5ac97c;
constexpr juce::uint32 kMeterAmber = 0xffe5a83b;
constexpr juce::uint32 kMeterRed = 0xffe05252;
constexpr juce::uint32 kCardHover = 0xff202631;
constexpr juce::uint32 kRailDim = 0xff2b3340;

constexpr float kMeterMinDb = -48.0f;
constexpr float kMeterMaxDb = 0.0f;

// Maps a linear peak amplitude [0..1+] to a calibrated [0..1] dB meter
// fraction (-48 dB .. 0 dB) so Quadra meters match Tapedeck / studio DAWs.
inline float peakToMeterNorm(float linearPeak) noexcept {
  if (linearPeak <= 0.0001f)
    return 0.0f;
  const float db = juce::Decibels::gainToDecibels(linearPeak, kMeterMinDb);
  return juce::jlimit(0.0f, 1.0f,
                      (db - kMeterMinDb) / (kMeterMaxDb - kMeterMinDb));
}

inline juce::String gainToDbString(float linearGain) {
  if (linearGain <= 0.0005f)
    return "-inf dB";
  const float db = juce::Decibels::gainToDecibels(linearGain, -60.0f);
  return (db >= 0.0f ? "+" : "") + juce::String(db, 1) + " dB";
}

// Per-slot zone colours for the STACK keyboard ruler (slot 1..4).
constexpr juce::uint32 kSlotColours[quadra::kNumSlots] = {
    0xffd99b38, 0xff7bc47f, 0xff6fb3e0, 0xffc78bd9};

// Engine combo entries, index-aligned with quadra::EngineType (item ID =
// engine index + 1). UI labels may differ from the stable English host
// parameter choice names; indices are what get persisted.
struct EngineComboEntry {
  const char *id;
  const char *en;
};
constexpr EngineComboEntry kEngineComboEntries[6] = {
    {"quadra:engine.empty", "Empty"},
    {"quadra:engine.sampler", "Tapedeck"},
    {"quadra:engine.b3", "B3 Organ"},
    {"quadra:engine.ep", "E-Piano"},
    {"quadra:engine.fm", "Poloshirt FM"},
    {"quadra:engine.va", "Hairspray VA"},
};

inline void fillEngineCombo(juce::ComboBox &box) {
  for (int e = 0; e < 6; ++e)
    box.addItem(TR_ID(kEngineComboEntries[e].id, kEngineComboEntries[e].en),
                e + 1);
}

inline void refillEngineCombo(juce::ComboBox &box) {
  const int selectedId = box.getSelectedId();
  box.clear(juce::dontSendNotification);
  fillEngineCombo(box);
  box.setSelectedId(selectedId, juce::dontSendNotification);
}

// Compact rotary knob without a text box (labels are painted by the parent).
inline void configureRotary(juce::Slider &slider, double minValue,
                            double maxValue, double interval = 0.001) {
  slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
  slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
  slider.setRange(minValue, maxValue, interval);
}

inline void configureLinear(juce::Slider &slider, double minValue,
                            double maxValue, double interval = 0.001) {
  slider.setSliderStyle(juce::Slider::LinearHorizontal);
  slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
  slider.setRange(minValue, maxValue, interval);
}

} // namespace quadra::ui::style
