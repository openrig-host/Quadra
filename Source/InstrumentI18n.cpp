#include "InstrumentI18n.h"

#include "FanfareConstants.h"
#include "FanfareI18nBinaryData.h"
#include "I18n.h"

#include <mutex>

namespace quadra::i18n {

namespace {

constexpr juce::uint32 kFooterBgColour = 0xff111419;
constexpr juce::uint32 kFooterBorderColour = 0xff252b36;
constexpr juce::uint32 kFooterLinkColour = 0xff8fa3bf;
constexpr juce::uint32 kLangBtnBgColour = 0xff1c212b;
constexpr juce::uint32 kLangBtnBorderColour = 0xff323b4a;
constexpr juce::uint32 kLangBtnTextColour = 0xffd7e0ec;

void seedI18nCatalogs(const juce::File &appRoot) {
  const auto i18nDir = appRoot.getChildFile("i18n");
  i18nDir.createDirectory();

  for (int i = 0; i < FanfareI18nData::namedResourceListSize; ++i) {
    const char *resourceName = FanfareI18nData::namedResourceList[i];
    const char *originalName = FanfareI18nData::originalFilenames[i];
    if (resourceName == nullptr || originalName == nullptr)
      continue;

    int dataSize = 0;
    const char *data =
        FanfareI18nData::getNamedResource(resourceName, dataSize);
    if (data == nullptr || dataSize <= 0)
      continue;

    const auto dest = i18nDir.getChildFile(originalName);
    if (!dest.existsAsFile() ||
        dest.getSize() != static_cast<juce::int64>(dataSize)) {
      dest.replaceWithData(data, static_cast<size_t>(dataSize));
    }
  }
}

juce::String activeLanguageDisplayName() {
  const auto code = Fanfare::I18n::getInstance().getLanguage();
  for (const auto &lang : Fanfare::I18n::supportedLanguages()) {
    if (code == lang.code)
      return juce::String::fromUTF8(lang.nativeName);
  }
  return "English";
}

} // namespace

void ensureInitialised() {
  static std::once_flag initFlag;
  std::call_once(initFlag, [] {
    seedI18nCatalogs(FanfareConstants::getAppDirectory());
    Fanfare::I18n::getInstance().initialise();
  });
}

PluginFooterBar::PluginFooterBar(const juce::String &instrumentLabel)
    : instrumentName(instrumentLabel) {
  ensureInitialised();
  homeLink.setURL(juce::URL("https://openrig-host.github.io/fanfare/"));
  homeLink.setColour(juce::HyperlinkButton::textColourId,
                     juce::Colour(kFooterLinkColour));
  homeLink.setJustificationType(juce::Justification::centredLeft);
  addAndMakeVisible(homeLink);

  auto styleFooterBtn = [](juce::TextButton &btn) {
    btn.setColour(juce::TextButton::buttonColourId,
                  juce::Colour(kLangBtnBgColour));
    btn.setColour(juce::TextButton::buttonOnColourId,
                  juce::Colour(kLangBtnBorderColour));
    btn.setColour(juce::TextButton::textColourOffId,
                  juce::Colour(kLangBtnTextColour));
    btn.setColour(juce::TextButton::textColourOnId,
                  juce::Colour(kLangBtnTextColour));
  };

  styleFooterBtn(audioSettingsButton);
  audioSettingsButton.onClick = [this] {
    if (onOpenAudioSettings)
      onOpenAudioSettings();
  };
  addChildComponent(audioSettingsButton);

  styleFooterBtn(setupButton);
  setupButton.onClick = [this] {
    if (onOpenSetup)
      onOpenSetup();
  };
  addChildComponent(setupButton);

  styleFooterBtn(tourButton);
  tourButton.onClick = [this] {
    if (onStartTour)
      onStartTour();
  };
  addChildComponent(tourButton);

  styleFooterBtn(languageButton);
  languageButton.onClick = [this] { showLanguageMenu(); };
  addAndMakeVisible(languageButton);

  Fanfare::I18n::getInstance().addChangeListener(this);
  refreshLabels();
}

PluginFooterBar::~PluginFooterBar() {
  Fanfare::I18n::getInstance().removeChangeListener(this);
}

void PluginFooterBar::setOnOpenSetup(std::function<void()> callback) {
  onOpenSetup = std::move(callback);
  setupButton.setVisible(static_cast<bool>(onOpenSetup));
  resized();
}

void PluginFooterBar::setOnStartTour(std::function<void()> callback) {
  onStartTour = std::move(callback);
  tourButton.setVisible(static_cast<bool>(onStartTour));
  resized();
}

void PluginFooterBar::setOnOpenAudioSettings(std::function<void()> callback) {
  onOpenAudioSettings = std::move(callback);
  audioSettingsButton.setVisible(static_cast<bool>(onOpenAudioSettings));
  resized();
}

void PluginFooterBar::paint(juce::Graphics &g) {
  g.fillAll(juce::Colour(kFooterBgColour));
  g.setColour(juce::Colour(kFooterBorderColour));
  g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));
}

void PluginFooterBar::resized() {
  auto area = getLocalBounds().reduced(10, 4);
  const int langWidth = juce::jmin(168, juce::jmax(110, area.getWidth() / 5));
  languageButton.setBounds(area.removeFromRight(langWidth));
  area.removeFromRight(6);

  if (tourButton.isVisible()) {
    tourButton.setBounds(area.removeFromRight(72));
    area.removeFromRight(6);
  }
  if (setupButton.isVisible()) {
    setupButton.setBounds(area.removeFromRight(76));
    area.removeFromRight(6);
  }
  if (audioSettingsButton.isVisible()) {
    audioSettingsButton.setBounds(area.removeFromRight(104));
    area.removeFromRight(6);
  }

  area.removeFromRight(4);
  homeLink.setBounds(area);
}

void PluginFooterBar::changeListenerCallback(
    juce::ChangeBroadcaster *source) {
  if (source == &Fanfare::I18n::getInstance())
    refreshLabels();
}

void PluginFooterBar::refreshLabels() {
  const auto &i18n = Fanfare::I18n::getInstance();
  homeLink.setButtonText(
      instrumentName + " by Fanfare  -  " +
      TR_ID("plugin:footer_cta", "Part of Fanfare Live (Free Stage Host)"));
  homeLink.setTooltip(
      TR_ID("plugin:footer_tooltip", "Open the Fanfare Live website"));

  audioSettingsButton.setButtonText(
      TR_ID("plugin:footer_audio_midi", "Audio / MIDI"));
  audioSettingsButton.setTooltip(
      TR_ID("plugin:footer_audio_midi_tip", "Configure audio and MIDI devices"));

  setupButton.setButtonText(TR_ID("plugin:footer_setup", "Setup"));
  setupButton.setTooltip(
      TR_ID("plugin:footer_setup_tip", "Open language, audio & sound library setup"));

  tourButton.setButtonText(TR_ID("plugin:footer_tour", "Tour"));
  tourButton.setTooltip(
      TR_ID("plugin:footer_tour_tip", "Start the guided walkthrough"));

  languageButton.setButtonText(i18n.getIsoBadge() + "  " +
                               activeLanguageDisplayName());
  languageButton.setTooltip(TR_ID("tooltip:language", "Change UI language"));

  if (i18n.isCjkActive()) {
    const auto cjkFont = i18n.getPreferredCjkFontName();
    if (cjkFont.isNotEmpty())
      homeLink.setFont(juce::Font(juce::FontOptions(cjkFont, 12.5f, 0)), false);
  } else {
    homeLink.setFont(juce::Font(juce::FontOptions(12.5f)), false);
  }
  repaint();
}

void PluginFooterBar::showLanguageMenu() {
  juce::PopupMenu menu;
  const auto current = Fanfare::I18n::getInstance().getLanguage();
  const auto &langs = Fanfare::I18n::supportedLanguages();

  for (int i = 0; i < static_cast<int>(langs.size()); ++i) {
    const auto &lang = langs[static_cast<size_t>(i)];
    const juce::String code(lang.code);
    const juce::String label =
        code.toUpperCase() + "  " + juce::String::fromUTF8(lang.nativeName);
    menu.addItem(i + 1, label, true, code == current);
  }

  menu.showMenuAsync(
      juce::PopupMenu::Options().withTargetComponent(&languageButton),
      [](int chosenId) {
        if (chosenId <= 0)
          return;
        const auto &all = Fanfare::I18n::supportedLanguages();
        const auto idx = static_cast<size_t>(chosenId - 1);
        if (idx < all.size())
          Fanfare::I18n::getInstance().setLanguage(all[idx].code, true);
      });
}

} // namespace quadra::i18n
