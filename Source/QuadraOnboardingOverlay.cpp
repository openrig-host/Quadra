#include "QuadraOnboardingOverlay.h"

#include "AppSettings.h"
#include "FanfareConstants.h"
#include "I18n.h"
#include "SoundLibrary/SoundLibraryCatalog.h"
#include "SoundLibrary/SoundLibraryDownloader.h"
#include "SoundLibrary/SoundLibraryStore.h"
#include "StandaloneAudioBridge.h"

namespace quadra::standalone {
namespace {
DeviceManagerGetter gDeviceManagerGetter = nullptr;
AudioSettingsOpener gAudioSettingsOpener = nullptr;
} // namespace

void registerBridge(DeviceManagerGetter getter, AudioSettingsOpener opener) {
  gDeviceManagerGetter = getter;
  gAudioSettingsOpener = opener;
}

juce::AudioDeviceManager *getDeviceManager() {
  return gDeviceManagerGetter != nullptr ? gDeviceManagerGetter() : nullptr;
}

bool openAudioSettingsDialog() {
  if (gAudioSettingsOpener == nullptr)
    return false;
  gAudioSettingsOpener();
  return true;
}
} // namespace quadra::standalone

namespace {

constexpr const char *kOnboardingDoneKey = "quadraOnboardingDone";
constexpr const char *kCorePackId = "bank-fanfare-core-v1";
constexpr const char *kOrchPackId = "bank-fanfare-orchestra-guitars-v1";

constexpr juce::uint32 kScrimColour = 0xc80a0d12;
constexpr juce::uint32 kCardBgColour = 0xff161b23;
constexpr juce::uint32 kCardBorderColour = 0xff2d3646;
constexpr juce::uint32 kPanelBgColour = 0xff11151c;
constexpr juce::uint32 kAccentColour = 0xffd99b38;
constexpr juce::uint32 kPrimaryTextColour = 0xfff0ece4;
constexpr juce::uint32 kMutedTextColour = 0xff9aa6b8;
constexpr juce::uint32 kBtnBgColour = 0xff202734;
constexpr juce::uint32 kBtnActiveBgColour = 0xff2c384b;
constexpr juce::uint32 kPrimaryBtnTextColour = 0xff14171c;

void styleSecondaryButton(juce::TextButton &btn) {
  btn.setColour(juce::TextButton::buttonColourId, juce::Colour(kBtnBgColour));
  btn.setColour(juce::TextButton::buttonOnColourId,
                juce::Colour(kBtnActiveBgColour));
  btn.setColour(juce::TextButton::textColourOffId,
                juce::Colour(kPrimaryTextColour));
  btn.setColour(juce::TextButton::textColourOnId,
                juce::Colour(kPrimaryTextColour));
}

void stylePrimaryButton(juce::TextButton &btn) {
  btn.setColour(juce::TextButton::buttonColourId, juce::Colour(kAccentColour));
  btn.setColour(juce::TextButton::buttonOnColourId,
                juce::Colour(kAccentColour).brighter(0.1f));
  btn.setColour(juce::TextButton::textColourOffId,
                juce::Colour(kPrimaryBtnTextColour));
  btn.setColour(juce::TextButton::textColourOnId,
                juce::Colour(kPrimaryBtnTextColour));
}

} // namespace

bool QuadraOnboardingOverlay::shouldShowOnStartup() {
  return !Fanfare::AppSettings::getInstance().getBool(kOnboardingDoneKey,
                                                      false);
}

void QuadraOnboardingOverlay::markCompleted() {
  Fanfare::AppSettings::getInstance().setBool(kOnboardingDoneKey, true);
}

QuadraOnboardingOverlay::QuadraOnboardingOverlay(Callbacks cbs)
    : callbacks(std::move(cbs)) {
  setInterceptsMouseClicks(true, true);

  titleLabel.setColour(juce::Label::textColourId,
                       juce::Colour(kPrimaryTextColour));
  titleLabel.setFont(juce::Font(juce::FontOptions(22.0f, juce::Font::bold)));
  addAndMakeVisible(titleLabel);

  subtitleLabel.setColour(juce::Label::textColourId,
                          juce::Colour(kMutedTextColour));
  subtitleLabel.setFont(juce::Font(juce::FontOptions(13.5f)));
  addAndMakeVisible(subtitleLabel);

  stepIndicatorLabel.setColour(juce::Label::textColourId,
                               juce::Colour(kAccentColour));
  stepIndicatorLabel.setFont(
      juce::Font(juce::FontOptions(12.5f, juce::Font::bold)));
  stepIndicatorLabel.setJustificationType(juce::Justification::centredRight);
  addAndMakeVisible(stepIndicatorLabel);

  // Step 1: Language grid
  languageViewport.setViewedComponent(&languageGrid, false);
  languageViewport.setScrollBarsShown(true, false);
  addChildComponent(languageViewport);
  buildLanguageGrid();

  // Step 2: Audio & MIDI
  buildAudioMidiPane();

  // Step 3: Sound Library
  soundsHeadlineLabel.setColour(juce::Label::textColourId,
                                juce::Colour(kPrimaryTextColour));
  soundsHeadlineLabel.setFont(
      juce::Font(juce::FontOptions(16.0f, juce::Font::bold)));
  addChildComponent(soundsHeadlineLabel);

  soundsBodyLabel.setColour(juce::Label::textColourId,
                            juce::Colour(kMutedTextColour));
  soundsBodyLabel.setFont(juce::Font(juce::FontOptions(13.5f)));
  soundsBodyLabel.setJustificationType(juce::Justification::topLeft);
  addChildComponent(soundsBodyLabel);

  folderPathLabel.setColour(juce::Label::textColourId,
                            juce::Colour(kPrimaryTextColour));
  folderPathLabel.setColour(juce::Label::backgroundColourId,
                            juce::Colour(kPanelBgColour));
  folderPathLabel.setFont(juce::Font(juce::FontOptions(12.5f)));
  addChildComponent(folderPathLabel);

  downloadStatusLabel.setColour(juce::Label::textColourId,
                                juce::Colour(kAccentColour));
  downloadStatusLabel.setFont(
      juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
  addChildComponent(downloadStatusLabel);

  styleSecondaryButton(chooseFolderButton);
  chooseFolderButton.onClick = [this] { chooseLibraryFolder(); };
  addChildComponent(chooseFolderButton);

  stylePrimaryButton(downloadPacksButton);
  downloadPacksButton.onClick = [this] { enqueueStarterPacks(); };
  addChildComponent(downloadPacksButton);

  // Footer navigation
  styleSecondaryButton(skipButton);
  skipButton.onClick = [this] { finish(false); };
  addAndMakeVisible(skipButton);

  styleSecondaryButton(backButton);
  backButton.onClick = [this] {
    const int prev = juce::jmax(0, static_cast<int>(currentStep) - 1);
    setStep(static_cast<Step>(prev));
  };
  addAndMakeVisible(backButton);

  stylePrimaryButton(nextButton);
  nextButton.onClick = [this] {
    if (currentStep == Step::Sounds) {
      finish(false);
    } else {
      setStep(static_cast<Step>(static_cast<int>(currentStep) + 1));
    }
  };
  addAndMakeVisible(nextButton);

  stylePrimaryButton(startTourButton);
  startTourButton.onClick = [this] { finish(true); };
  addChildComponent(startTourButton);

  Fanfare::I18n::getInstance().addChangeListener(this);
  refreshLocalizedText();
  setStep(Step::Language);
  startTimerHz(4);
}

QuadraOnboardingOverlay::~QuadraOnboardingOverlay() {
  stopTimer();
  Fanfare::I18n::getInstance().removeChangeListener(this);
}

void QuadraOnboardingOverlay::buildLanguageGrid() {
  languageButtons.clear();
  languageGrid.removeAllChildren();

  const auto currentCode = Fanfare::I18n::getInstance().getLanguage();
  const auto &langs = Fanfare::I18n::supportedLanguages();
  constexpr int kLangGroupId = 4201;

  for (const auto &lang : langs) {
    auto btn = std::make_unique<juce::TextButton>();
    const juce::String code(lang.code);
    btn->setButtonText(code.toUpperCase() + "   " +
                       juce::String::fromUTF8(lang.nativeName));
    btn->setClickingTogglesState(true);
    btn->setRadioGroupId(kLangGroupId);
    btn->setToggleState(code == currentCode, juce::dontSendNotification);
    styleSecondaryButton(*btn);
    btn->onClick = [code] {
      Fanfare::I18n::getInstance().setLanguage(code, true);
    };
    languageGrid.addAndMakeVisible(*btn);
    languageButtons.push_back(std::move(btn));
  }
}

void QuadraOnboardingOverlay::buildAudioMidiPane() {
  if (auto *dm = quadra::standalone::getDeviceManager()) {
    deviceSelector = std::make_unique<juce::AudioDeviceSelectorComponent>(
        *dm, 0, 0, 2, 2, true, false, true, false);
    addChildComponent(*deviceSelector);
  } else {
    dawManagedLabel.setColour(juce::Label::textColourId,
                              juce::Colour(kMutedTextColour));
    dawManagedLabel.setColour(juce::Label::backgroundColourId,
                              juce::Colour(kPanelBgColour));
    dawManagedLabel.setJustificationType(juce::Justification::centred);
    dawManagedLabel.setFont(juce::Font(juce::FontOptions(14.0f)));
    addChildComponent(dawManagedLabel);
  }
}

void QuadraOnboardingOverlay::setStep(Step step) {
  currentStep = step;

  const bool isLang = (step == Step::Language);
  const bool isAudio = (step == Step::AudioMidi);
  const bool isSounds = (step == Step::Sounds);

  languageViewport.setVisible(isLang);
  if (deviceSelector != nullptr)
    deviceSelector->setVisible(isAudio);
  dawManagedLabel.setVisible(isAudio && deviceSelector == nullptr);

  soundsHeadlineLabel.setVisible(isSounds);
  soundsBodyLabel.setVisible(isSounds);
  folderPathLabel.setVisible(isSounds);
  downloadStatusLabel.setVisible(isSounds);
  chooseFolderButton.setVisible(isSounds);
  downloadPacksButton.setVisible(isSounds);

  backButton.setEnabled(!isLang);
  startTourButton.setVisible(isSounds);

  refreshLocalizedText();
  refreshSoundLibraryStatus();
  resized();
  repaint();
}

void QuadraOnboardingOverlay::refreshLocalizedText() {
  const int stepNum = static_cast<int>(currentStep) + 1;
  stepIndicatorLabel.setText(
      TR_ID("plugin:onboard_step", "Step ") + juce::String(stepNum) + " / 3",
      juce::dontSendNotification);

  switch (currentStep) {
  case Step::Language:
    titleLabel.setText(
        TR_ID("plugin:onboard_lang_title", "Welcome to Quadra"),
        juce::dontSendNotification);
    subtitleLabel.setText(
        TR_ID("plugin:onboard_lang_sub",
              "Choose your display language. You can switch anytime from the footer."),
        juce::dontSendNotification);
    break;
  case Step::AudioMidi:
    titleLabel.setText(
        TR_ID("plugin:onboard_audio_title", "Audio & MIDI Setup"),
        juce::dontSendNotification);
    subtitleLabel.setText(
        TR_ID("plugin:onboard_audio_sub",
              "Select your audio output device, buffer size, and MIDI keyboard."),
        juce::dontSendNotification);
    break;
  case Step::Sounds:
    titleLabel.setText(
        TR_ID("plugin:onboard_sounds_title", "Free Sound Library"),
        juce::dontSendNotification);
    subtitleLabel.setText(
        TR_ID("plugin:onboard_sounds_sub",
              "Grab the commercial-safe starter packs or bring your own .SF2 / .SFZ files."),
        juce::dontSendNotification);
    break;
  case Step::Count:
    break;
  }

  dawManagedLabel.setText(
      TR_ID("plugin:onboard_daw_managed",
            "Running as a plugin inside your DAW.\n\n"
            "Audio output routing, sample rate, buffer size, and MIDI inputs\n"
            "are managed directly by your host track."),
      juce::dontSendNotification);

  soundsHeadlineLabel.setText(
      TR_ID("plugin:onboard_packs_head",
            "Recommended: Quadra 2-Pack Starter Library (~2 GB, Free & Commercial-Safe)"),
      juce::dontSendNotification);
  soundsBodyLabel.setText(
      TR_ID("plugin:onboard_packs_body",
            "1. Fanfare Core v1.0 (~922 MB) - Chateau Grand, 6-layer Salamander C5, "
            "stage keys, organs, GM banks & drums.\n"
            "2. Fanfare Orchestra & Guitars v1.0 (~1.05 GB, CC0) - VSCO 2 CE orchestral "
            "sections, ensembles & Amped Strat guitars.\n\n"
            "Storage is shared with Fanfare Live so you never download twice. "
            "B3 Organ, Electric Piano, Poloshirt FM, and Hairspray VA work immediately "
            "without any download."),
      juce::dontSendNotification);

  chooseFolderButton.setButtonText(
      TR_ID("plugin:onboard_choose_folder", "Choose Folder..."));
  downloadPacksButton.setButtonText(
      TR_ID("plugin:onboard_download_packs", "Download Both Packs (~2 GB)"));
  skipButton.setButtonText(TR_ID("plugin:onboard_skip", "Skip Setup"));
  backButton.setButtonText(TR_ID("plugin:onboard_back", "Back"));

  if (currentStep == Step::Sounds) {
    styleSecondaryButton(nextButton);
    nextButton.setButtonText(TR_ID("plugin:onboard_finish", "Finish & Play"));
    startTourButton.setButtonText(
        TR_ID("plugin:onboard_start_tour", "Start Guided Tour"));
  } else {
    stylePrimaryButton(nextButton);
    nextButton.setButtonText(TR_ID("plugin:onboard_next", "Next"));
  }

  // Update active toggle in language grid
  const auto activeCode = Fanfare::I18n::getInstance().getLanguage();
  const auto &langs = Fanfare::I18n::supportedLanguages();
  for (size_t i = 0; i < languageButtons.size() && i < langs.size(); ++i) {
    languageButtons[i]->setToggleState(activeCode == langs[i].code,
                                       juce::dontSendNotification);
  }
}

void QuadraOnboardingOverlay::refreshSoundLibraryStatus() {
  const auto &store = Fanfare::SoundLibraryStore::getInstance();
  auto root = Fanfare::AppSettings::getInstance()
                  .getString("soundLibraryRoot", "")
                  .trim();
  if (root.isEmpty())
    root = store.libraryRoot().getFullPathName();
  folderPathLabel.setText("  " + TR_ID("plugin:onboard_folder", "Folder: ") +
                              root,
                          juce::dontSendNotification);

  const int installed = store.installedCount();
  auto &dl = Fanfare::SoundLibraryDownloadManager::getInstance();
  const auto s1 = dl.snapshot(kCorePackId);
  const auto s2 = dl.snapshot(kOrchPackId);
  const bool activeDl = s1.isActive() || s2.isActive();

  if (activeDl) {
    const float pct = 0.5f * (s1.fraction + s2.fraction) * 100.0f;
    downloadStatusLabel.setText(
        TR_ID("plugin:onboard_downloading",
              "Downloading starter packs in the background... ") +
            juce::String(juce::roundToInt(pct)) + "%",
        juce::dontSendNotification);
    downloadPacksButton.setEnabled(false);
  } else if (installed > 0) {
    downloadStatusLabel.setText(
        juce::String(installed) + " " +
            TR_ID("plugin:onboard_installed",
                  "sound pack(s) already installed and ready."),
        juce::dontSendNotification);
    downloadPacksButton.setEnabled(true);
  } else {
    downloadStatusLabel.setText(
        TR_ID("plugin:onboard_ready_dl",
              "Optional: downloads run in the background while you play."),
        juce::dontSendNotification);
    downloadPacksButton.setEnabled(true);
  }
}

void QuadraOnboardingOverlay::chooseLibraryFolder() {
  auto initial = Fanfare::SoundLibraryStore::getInstance().libraryRoot();
  if (!initial.isDirectory())
    initial =
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);

  activeChooser = std::make_shared<juce::FileChooser>(
      "Choose Folder for Quadra Sound Library", initial);
  juce::Component::SafePointer<QuadraOnboardingOverlay> safe(this);
  activeChooser->launchAsync(
      juce::FileBrowserComponent::openMode |
          juce::FileBrowserComponent::canSelectDirectories,
      [safe](const juce::FileChooser &fc) {
        if (safe == nullptr)
          return;
        const auto dir = fc.getResult();
        if (dir.isDirectory()) {
          Fanfare::AppSettings::getInstance().setString("soundLibraryRoot",
                                                        dir.getFullPathName());
          safe->refreshSoundLibraryStatus();
        }
      });
}

void QuadraOnboardingOverlay::enqueueStarterPacks() {
  auto root = Fanfare::AppSettings::getInstance()
                  .getString("soundLibraryRoot", "")
                  .trim();
  if (root.isEmpty()) {
    const auto fallback =
        Fanfare::SoundLibraryStore::getInstance().libraryRoot();
    fallback.createDirectory();
    Fanfare::AppSettings::getInstance().setString("soundLibraryRoot",
                                                  fallback.getFullPathName());
  }

  auto &catalog = Fanfare::SoundLibraryCatalog::getInstance();
  catalog.load();
  auto &dl = Fanfare::SoundLibraryDownloadManager::getInstance();
  if (const auto *core = catalog.findById(kCorePackId))
    dl.enqueue(*core);
  if (const auto *orch = catalog.findById(kOrchPackId))
    dl.enqueue(*orch);
  refreshSoundLibraryStatus();
}

void QuadraOnboardingOverlay::finish(bool startTour) {
  markCompleted();
  if (callbacks.onComplete)
    callbacks.onComplete(startTour);
}

void QuadraOnboardingOverlay::changeListenerCallback(
    juce::ChangeBroadcaster *source) {
  if (source == &Fanfare::I18n::getInstance()) {
    refreshLocalizedText();
    refreshSoundLibraryStatus();
    repaint();
  }
}

void QuadraOnboardingOverlay::timerCallback() {
  if (currentStep == Step::Sounds && isVisible())
    refreshSoundLibraryStatus();
}

juce::Rectangle<int> QuadraOnboardingOverlay::cardBounds() const {
  const int w = juce::jmin(760, getWidth() - 48);
  const int h = juce::jmin(560, getHeight() - 48);
  return getLocalBounds().withSizeKeepingCentre(juce::jmax(480, w),
                                                juce::jmax(380, h));
}

void QuadraOnboardingOverlay::paint(juce::Graphics &g) {
  g.fillAll(juce::Colour(kScrimColour));

  const auto card = cardBounds().toFloat();
  g.setColour(juce::Colour(kCardBgColour));
  g.fillRoundedRectangle(card, 8.0f);
  g.setColour(juce::Colour(kCardBorderColour));
  g.drawRoundedRectangle(card, 8.0f, 1.5f);

  // Subtle step progress bar along top edge of card
  const float frac =
      static_cast<float>(static_cast<int>(currentStep) + 1) / 3.0f;
  g.setColour(juce::Colour(kAccentColour));
  g.fillRect(card.getX() + 1.0f, card.getY() + 1.0f,
             (card.getWidth() - 2.0f) * frac, 3.0f);
}

void QuadraOnboardingOverlay::resized() {
  auto area = cardBounds().reduced(26, 22);

  auto header = area.removeFromTop(54);
  auto topRow = header.removeFromTop(28);
  stepIndicatorLabel.setBounds(topRow.removeFromRight(110));
  titleLabel.setBounds(topRow);
  subtitleLabel.setBounds(header);

  area.removeFromTop(10);
  auto footer = area.removeFromBottom(36);
  area.removeFromBottom(14);

  // Step 1 layout: 3-column language grid
  languageViewport.setBounds(area);
  const int cols = 3;
  const int gap = 8;
  const int gridW = juce::jmax(300, area.getWidth() - 16);
  const int cellW = (gridW - gap * (cols - 1)) / cols;
  const int cellH = 34;
  const int rows =
      (static_cast<int>(languageButtons.size()) + cols - 1) / cols;
  languageGrid.setSize(gridW, juce::jmax(area.getHeight(),
                                         rows * (cellH + gap)));
  for (int i = 0; i < static_cast<int>(languageButtons.size()); ++i) {
    const int r = i / cols;
    const int c = i % cols;
    languageButtons[static_cast<size_t>(i)]->setBounds(
        c * (cellW + gap), r * (cellH + gap), cellW, cellH);
  }

  // Step 2 layout: Audio & MIDI
  if (deviceSelector != nullptr)
    deviceSelector->setBounds(area);
  dawManagedLabel.setBounds(area.reduced(24, 48));

  // Step 3 layout: Sound Library
  auto soundsArea = area;
  soundsHeadlineLabel.setBounds(soundsArea.removeFromTop(28));
  soundsArea.removeFromTop(8);
  soundsBodyLabel.setBounds(soundsArea.removeFromTop(145));
  soundsArea.removeFromTop(12);

  auto folderRow = soundsArea.removeFromTop(34);
  chooseFolderButton.setBounds(folderRow.removeFromRight(155));
  folderRow.removeFromRight(10);
  folderPathLabel.setBounds(folderRow);

  soundsArea.removeFromTop(16);
  auto dlRow = soundsArea.removeFromTop(38);
  downloadPacksButton.setBounds(dlRow.removeFromLeft(250));
  dlRow.removeFromLeft(14);
  downloadStatusLabel.setBounds(dlRow);

  // Navigation buttons
  skipButton.setBounds(footer.removeFromLeft(110));
  if (currentStep == Step::Sounds) {
    startTourButton.setBounds(footer.removeFromRight(165));
    footer.removeFromRight(10);
    nextButton.setBounds(footer.removeFromRight(130));
  } else {
    nextButton.setBounds(footer.removeFromRight(120));
  }
  footer.removeFromRight(10);
  backButton.setBounds(footer.removeFromRight(96));
}
