#pragma once

#include <JuceHeader.h>

#include <functional>
#include <memory>
#include <vector>

// 3-step first-run onboarding modal overlay for Quadra:
//   Step 1: Choose UI Language (live switch across all 22 Fanfare catalogs)
//   Step 2: Audio & MIDI Settings (live JUCE AudioDeviceSelectorComponent in
//           Standalone; clear host-managed status in VST3/AU)
//   Step 3: Free Commercial-Safe Sound Library download & folder picker
class QuadraOnboardingOverlay : public juce::Component,
                                private juce::ChangeListener,
                                private juce::Timer {
public:
  enum class Step : int { Language = 0, AudioMidi = 1, Sounds = 2, Count = 3 };

  struct Callbacks {
    std::function<void(bool startTour)> onComplete;
  };

  explicit QuadraOnboardingOverlay(Callbacks callbacks);
  ~QuadraOnboardingOverlay() override;

  void setStep(Step step);
  Step getStep() const noexcept { return currentStep; }

  void paint(juce::Graphics &g) override;
  void resized() override;

  static bool shouldShowOnStartup();
  static void markCompleted();

private:
  void changeListenerCallback(juce::ChangeBroadcaster *source) override;
  void timerCallback() override;

  void buildLanguageGrid();
  void buildAudioMidiPane();
  void refreshLocalizedText();
  void refreshSoundLibraryStatus();
  void chooseLibraryFolder();
  void enqueueStarterPacks();
  void finish(bool startTour);
  juce::Rectangle<int> cardBounds() const;

  Callbacks callbacks;
  Step currentStep = Step::Language;

  juce::Label titleLabel;
  juce::Label subtitleLabel;
  juce::Label stepIndicatorLabel;

  // Step 1: Language selector
  juce::Viewport languageViewport;
  juce::Component languageGrid;
  std::vector<std::unique_ptr<juce::TextButton>> languageButtons;

  // Step 2: Audio & MIDI
  std::unique_ptr<juce::AudioDeviceSelectorComponent> deviceSelector;
  juce::Label dawManagedLabel;

  // Step 3: Sound Library download
  juce::Label soundsHeadlineLabel;
  juce::Label soundsBodyLabel;
  juce::Label folderPathLabel;
  juce::Label downloadStatusLabel;
  juce::TextButton chooseFolderButton;
  juce::TextButton downloadPacksButton;

  // Navigation footer
  juce::TextButton skipButton;
  juce::TextButton backButton;
  juce::TextButton nextButton;
  juce::TextButton startTourButton;

  std::shared_ptr<juce::FileChooser> activeChooser;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(QuadraOnboardingOverlay)
};
