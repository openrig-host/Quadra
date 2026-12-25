#include "InstrumentI18n.h"

#include "FanfareConstants.h"
#include "FanfareI18nBinaryData.h"
#include "I18n.h"
#include "QuadraI18nOverlayBinaryData.h"

#include <mutex>

namespace quadra::i18n {

namespace {

constexpr juce::uint32 kFooterBgColour = 0xff111419;
constexpr juce::uint32 kFooterBorderColour = 0xff252b36;
constexpr juce::uint32 kFooterLinkColour = 0xff8fa3bf;
constexpr juce::uint32 kLangBtnBgColour = 0xff1c212b;
constexpr juce::uint32 kLangBtnBorderColour = 0xff323b4a;
constexpr juce::uint32 kLangBtnTextColour = 0xffd7e0ec;

// Reads RFC 1952 gzip trailer ISIZE (uncompressed byte count, little-endian).
juce::int64 gzipUncompressedSize(const char *data, int size) noexcept {
  if (data == nullptr || size < 18)
    return -1;
  const auto *u = reinterpret_cast<const unsigned char *>(data + size - 4);
  return static_cast<juce::int64>(
      static_cast<uint32_t>(u[0]) | (static_cast<uint32_t>(u[1]) << 8) |
      (static_cast<uint32_t>(u[2]) << 16) | (static_cast<uint32_t>(u[3]) << 24));
}

juce::MemoryBlock gunzipBytes(const char *data, int size) {
  juce::MemoryBlock out;
  if (data == nullptr || size <= 0)
    return out;
  juce::MemoryInputStream mem(data, static_cast<size_t>(size), false);
  juce::GZIPDecompressorInputStream gz(
      &mem, false, juce::GZIPDecompressorInputStream::gzipFormat);
  gz.readIntoMemoryBlock(out);
  return out;
}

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

    juce::String fileName(originalName);
    const bool isGzip = fileName.endsWithIgnoreCase(".gz");
    if (isGzip)
      fileName = fileName.dropLastCharacters(3);

    const auto dest = i18nDir.getChildFile(fileName);
    const juce::int64 expectedSize =
        isGzip ? gzipUncompressedSize(data, dataSize)
               : static_cast<juce::int64>(dataSize);
    if (!dest.existsAsFile() ||
        (expectedSize > 0 && dest.getSize() != expectedSize)) {
      if (isGzip) {
        const auto decoded = gunzipBytes(data, dataSize);
        if (decoded.getSize() > 0)
          dest.replaceWithData(decoded.getData(), decoded.getSize());
      } else {
        dest.replaceWithData(data, static_cast<size_t>(dataSize));
      }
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

juce::String loadQuadraOverlayText() {
  for (int i = 0; i < QuadraI18nOverlayData::namedResourceListSize; ++i) {
    const char *resourceName = QuadraI18nOverlayData::namedResourceList[i];
    const char *originalName = QuadraI18nOverlayData::originalFilenames[i];
    if (resourceName == nullptr || originalName == nullptr)
      continue;
    const juce::String name(originalName);
    if (name != "quadra_i18n.json" && name != "quadra_i18n.json.gz")
      continue;

    int dataSize = 0;
    const char *data =
        QuadraI18nOverlayData::getNamedResource(resourceName, dataSize);
    if (data == nullptr || dataSize <= 0)
      return {};
    if (name.endsWithIgnoreCase(".gz")) {
      const auto decoded = gunzipBytes(data, dataSize);
      return juce::String::fromUTF8(
          static_cast<const char *>(decoded.getData()),
          static_cast<int>(decoded.getSize()));
    }
    return juce::String::fromUTF8(data, dataSize);
  }
  return {};
}

// Mirrors the candidate search order of Fanfare::I18n::loadCatalogForLanguage
// so the merge base is the same catalog file the trunk loaded.
juce::String loadBaseCatalogText(const juce::String &lang) {
  const auto fileName = lang + ".json";
  std::vector<juce::File> candidates;
  candidates.push_back(FanfareConstants::getAppDirectory()
                           .getChildFile("i18n")
                           .getChildFile(fileName));

  const auto exeDir = juce::File::getSpecialLocation(
                          juce::File::currentExecutableFile)
                          .getParentDirectory();
  candidates.push_back(exeDir.getChildFile("i18n").getChildFile(fileName));
  candidates.push_back(exeDir.getParentDirectory()
                           .getChildFile("Resources")
                           .getChildFile("i18n")
                           .getChildFile(fileName));
  candidates.push_back(juce::File::getCurrentWorkingDirectory()
                           .getChildFile("i18n")
                           .getChildFile(fileName));

  for (const auto &f : candidates) {
    if (f.existsAsFile())
      return f.loadFileAsString();
  }
  return {};
}

// Applies the overlay for the active language. Registered inside
// ensureInitialised() before any UI component listeners, so the merged
// catalog is already in place when footers/editors refresh on a language
// change broadcast. Intentionally leaked: it must outlive the I18n singleton
// to avoid a dangling listener pointer at shutdown.
class QuadraOverlayBridge : public juce::ChangeListener {
public:
  void changeListenerCallback(juce::ChangeBroadcaster *source) override {
    if (source == &Fanfare::I18n::getInstance())
      quadra::i18n::applyQuadraLanguageOverlay();
  }
};

QuadraOverlayBridge &overlayBridge() {
  static auto *bridge = new QuadraOverlayBridge();
  return *bridge;
}

} // namespace

void ensureInitialised() {
  static std::once_flag initFlag;
  std::call_once(initFlag, [] {
    seedI18nCatalogs(FanfareConstants::getAppDirectory());
    auto &i18n = Fanfare::I18n::getInstance();
    i18n.initialise();
    // Register before any UI component listeners so the overlay is merged
    // before footers/editors refresh on a language change broadcast.
    i18n.addChangeListener(&overlayBridge());
    applyQuadraLanguageOverlay();
  });
}

void applyQuadraLanguageOverlay() {
  auto &i18n = Fanfare::I18n::getInstance();
  const auto lang = i18n.getLanguage().trim().toLowerCase();
  if (lang.isEmpty() || lang == "en")
    return;

  const auto baseText = loadBaseCatalogText(lang);
  const auto overlayText = loadQuadraOverlayText();
  if (baseText.isEmpty() || overlayText.isEmpty())
    return;

  auto base = juce::JSON::parse(baseText);
  auto *baseRoot = base.getDynamicObject();
  auto overlay = juce::JSON::parse(overlayText);
  auto *overlayRoot = overlay.getDynamicObject();
  if (baseRoot == nullptr || overlayRoot == nullptr)
    return;

  auto *locales = overlayRoot->getProperty("locales").getDynamicObject();
  if (locales == nullptr)
    return;
  auto *langEntry = locales->getProperty(lang).getDynamicObject();
  if (langEntry == nullptr)
    return;
  auto *overlayById = langEntry->getProperty("byId").getDynamicObject();
  if (overlayById == nullptr)
    return;

  // Overlay byId wins; the base byEn map is copied through unchanged so
  // TR(en) lookups and the prevTranslatedToEn snapshot keep working.
  if (baseRoot->getProperty("byId").getDynamicObject() == nullptr)
    baseRoot->setProperty("byId", juce::var(new juce::DynamicObject()));
  auto *baseById = baseRoot->getProperty("byId").getDynamicObject();
  if (baseById == nullptr)
    return;

  for (const auto &prop : overlayById->getProperties())
    baseById->setProperty(prop.name, prop.value);

  i18n.loadCatalogFromJsonText(juce::JSON::toString(base));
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
