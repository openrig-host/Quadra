#include "QuadraSlotRoutingPopover.h"

#include "I18n.h"
#include "QuadraPluginProcessor.h"

namespace quadra::ui {

namespace {
constexpr int kPopoverWidth = 300;
constexpr int kPopoverHeight = 268;
constexpr juce::uint32 kPanelBg = 0xff1a1f28;
constexpr juce::uint32 kPanelBorder = 0xff252b36;
constexpr juce::uint32 kTextColour = 0xfff2e8d5;
constexpr juce::uint32 kMutedTextColour = 0xff9aa6b8;
constexpr juce::uint32 kAccentColour = 0xffd99b38;
} // namespace

juce::String QuadraSlotRoutingPopover::noteName(int note) {
  static const char *kPitchNames[12] = {"C",  "C#", "D",  "D#", "E",  "F",
                                        "F#", "G",  "G#", "A",  "A#", "B"};
  note = juce::jlimit(0, 127, note);
  return juce::String(kPitchNames[note % 12]) + juce::String(note / 12 - 2);
}

QuadraSlotRoutingPopover::QuadraSlotRoutingPopover(QuadraPluginProcessor &p,
                                                   int slotIndex)
    : proc(p), slot(juce::jlimit(0, quadra::kNumSlots - 1, slotIndex)) {
  setSize(kPopoverWidth, kPopoverHeight);

  titleLabel.setText(TR_ID("quadra:routing.title", "Slot Routing") + " " +
                         juce::String(slot + 1),
                     juce::dontSendNotification);
  titleLabel.setColour(juce::Label::textColourId, juce::Colour(kTextColour));
  titleLabel.setFont(juce::FontOptions(15.0f, juce::Font::bold));
  addAndMakeVisible(titleLabel);

  channelLabel.setText(TR_ID("quadra:routing.channel", "MIDI Channel"),
                       juce::dontSendNotification);
  channelLabel.setColour(juce::Label::textColourId,
                         juce::Colour(kMutedTextColour));
  addAndMakeVisible(channelLabel);

  channelBox.addItem(TR_ID("quadra:routing.omni", "Omni"), 1);
  for (int ch = 1; ch <= 16; ++ch)
    channelBox.addItem(juce::String(ch), ch + 1);
  channelBox.onChange = [this] {
    proc.setSlotParamValue(slot, "midiCh",
                           static_cast<float>(channelBox.getSelectedId() - 1));
  };
  addAndMakeVisible(channelBox);

  keyRangeLabel.setText(TR_ID("quadra:routing.keyrange", "Key Range"),
                        juce::dontSendNotification);
  keyRangeLabel.setColour(juce::Label::textColourId,
                          juce::Colour(kMutedTextColour));
  addAndMakeVisible(keyRangeLabel);

  lowLabel.setText(TR_ID("quadra:routing.low", "Low"),
                   juce::dontSendNotification);
  lowLabel.setColour(juce::Label::textColourId, juce::Colour(kMutedTextColour));
  addAndMakeVisible(lowLabel);

  highLabel.setText(TR_ID("quadra:routing.high", "High"),
                    juce::dontSendNotification);
  highLabel.setColour(juce::Label::textColourId,
                      juce::Colour(kMutedTextColour));
  addAndMakeVisible(highLabel);

  for (int note = 0; note < 128; ++note) {
    lowBox.addItem(noteName(note), note + 1);
    highBox.addItem(noteName(note), note + 1);
  }
  lowBox.onChange = [this] {
    proc.setSlotKeyRange(slot, lowBox.getSelectedId() - 1,
                         proc.getSlotRouting(slot).keyHigh.load());
  };
  highBox.onChange = [this] {
    proc.setSlotKeyRange(slot, proc.getSlotRouting(slot).keyLow.load(),
                         highBox.getSelectedId() - 1);
  };
  addAndMakeVisible(lowBox);
  addAndMakeVisible(highBox);

  learnLowButton.setButtonText(TR_ID("quadra:routing.learnLow", "Learn Low"));
  learnLowButton.onClick = [this] { setLearnTarget(true); };
  addAndMakeVisible(learnLowButton);

  learnHighButton.setButtonText(
      TR_ID("quadra:routing.learnHigh", "Learn High"));
  learnHighButton.onClick = [this] { setLearnTarget(false); };
  addAndMakeVisible(learnHighButton);

  transposeLabel.setText(TR_ID("quadra:routing.transpose", "Transpose"),
                         juce::dontSendNotification);
  transposeLabel.setColour(juce::Label::textColourId,
                           juce::Colour(kMutedTextColour));
  addAndMakeVisible(transposeLabel);

  transposeSlider.setSliderStyle(juce::Slider::LinearHorizontal);
  transposeSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, 18);
  transposeSlider.setRange(-24.0, 24.0, 1.0);
  transposeSlider.setTextValueSuffix(" st");
  transposeSlider.onValueChange = [this] {
    proc.setSlotParamValue(slot, "transpose",
                           static_cast<float>(transposeSlider.getValue()));
  };
  addAndMakeVisible(transposeSlider);

  panLabel.setText(TR_ID("quadra:routing.pan", "Pan"),
                   juce::dontSendNotification);
  panLabel.setColour(juce::Label::textColourId, juce::Colour(kMutedTextColour));
  addAndMakeVisible(panLabel);

  panSlider.setSliderStyle(juce::Slider::LinearHorizontal);
  panSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, 18);
  panSlider.setRange(-1.0, 1.0, 0.01);
  panSlider.onValueChange = [this] {
    proc.setSlotParamValue(slot, "pan",
                           static_cast<float>(panSlider.getValue()));
  };
  addAndMakeVisible(panSlider);

  sustainToggle.setButtonText(
      TR_ID("quadra:routing.sustain", "Sustain Pedal Enabled"));
  sustainToggle.onClick = [this] {
    proc.setSlotSustainEnabled(slot, sustainToggle.getToggleState());
  };
  addAndMakeVisible(sustainToggle);

  refreshFromProcessor();
  startTimerHz(20);
}

QuadraSlotRoutingPopover::~QuadraSlotRoutingPopover() { stopTimer(); }

void QuadraSlotRoutingPopover::paint(juce::Graphics &g) {
  g.fillAll(juce::Colour(kPanelBg));
  g.setColour(juce::Colour(kPanelBorder));
  g.drawRect(getLocalBounds(), 1);
}

void QuadraSlotRoutingPopover::resized() {
  auto area = getLocalBounds().reduced(12, 10);
  const int rowH = 24;
  const int gap = 6;

  titleLabel.setBounds(area.removeFromTop(rowH));
  area.removeFromTop(gap);

  auto channelRow = area.removeFromTop(rowH);
  channelLabel.setBounds(channelRow.removeFromLeft(100));
  channelBox.setBounds(channelRow);
  area.removeFromTop(gap);

  keyRangeLabel.setBounds(area.removeFromTop(rowH));
  area.removeFromTop(2);

  auto lowRow = area.removeFromTop(rowH);
  lowLabel.setBounds(lowRow.removeFromLeft(34));
  learnLowButton.setBounds(lowRow.removeFromRight(78));
  lowRow.removeFromRight(gap);
  lowBox.setBounds(lowRow);
  area.removeFromTop(gap);

  auto highRow = area.removeFromTop(rowH);
  highLabel.setBounds(highRow.removeFromLeft(34));
  learnHighButton.setBounds(highRow.removeFromRight(78));
  highRow.removeFromRight(gap);
  highBox.setBounds(highRow);
  area.removeFromTop(gap);

  auto transposeRow = area.removeFromTop(rowH);
  transposeLabel.setBounds(transposeRow.removeFromLeft(100));
  transposeSlider.setBounds(transposeRow);
  area.removeFromTop(gap);

  auto panRow = area.removeFromTop(rowH);
  panLabel.setBounds(panRow.removeFromLeft(100));
  panSlider.setBounds(panRow);
  area.removeFromTop(gap);

  sustainToggle.setBounds(area.removeFromTop(rowH));
}

void QuadraSlotRoutingPopover::refreshFromProcessor() {
  const auto &r = proc.getSlotRouting(slot);

  channelBox.setSelectedId(r.midiChannel.load() + 1,
                           juce::dontSendNotification);
  lowBox.setSelectedId(r.keyLow.load() + 1, juce::dontSendNotification);
  highBox.setSelectedId(r.keyHigh.load() + 1, juce::dontSendNotification);

  if (!transposeSlider.isMouseButtonDown())
    transposeSlider.setValue(r.transpose.load(), juce::dontSendNotification);
  if (!panSlider.isMouseButtonDown())
    panSlider.setValue(r.pan.load(), juce::dontSendNotification);

  sustainToggle.setToggleState(r.sustainEnabled.load(),
                               juce::dontSendNotification);
}

void QuadraSlotRoutingPopover::setLearnTarget(bool low) {
  learnLowArmed = low;
  learnHighArmed = !low;
  learnLowButton.setButtonText(
      learnLowArmed ? TR_ID("quadra:routing.listening", "Listening...")
                    : TR_ID("quadra:routing.learnLow", "Learn Low"));
  learnHighButton.setButtonText(
      learnHighArmed ? TR_ID("quadra:routing.listening", "Listening...")
                     : TR_ID("quadra:routing.learnHigh", "Learn High"));
}

void QuadraSlotRoutingPopover::applyLearnedNote(int note) {
  const auto &r = proc.getSlotRouting(slot);
  if (learnLowArmed)
    proc.setSlotKeyRange(slot, note, juce::jmax(note, r.keyHigh.load()));
  else if (learnHighArmed)
    proc.setSlotKeyRange(slot, juce::jmin(note, r.keyLow.load()), note);

  learnLowArmed = false;
  learnHighArmed = false;
  learnLowButton.setButtonText(
      TR_ID("quadra:routing.learnLow", "Learn Low"));
  learnHighButton.setButtonText(
      TR_ID("quadra:routing.learnHigh", "Learn High"));
  refreshFromProcessor();
}

void QuadraSlotRoutingPopover::timerCallback() {
  if (const int note = proc.getAndClearLastInputNote();
      note >= 0 && (learnLowArmed || learnHighArmed))
    applyLearnedNote(note);

  refreshFromProcessor();
}

} // namespace quadra::ui
