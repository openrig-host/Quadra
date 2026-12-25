#pragma once

#include <JuceHeader.h>

#include <functional>

namespace quadra::i18n {

// Seeds the bundled Fanfare i18n JSON catalogs into the shared
// %APPDATA%\Fanfare\i18n directory (when missing or size-changed) and
// initialises Fanfare::I18n once per process.
//
// Must be called on the message thread (e.g. from a plugin editor constructor,
// never from processBlock).
void ensureInitialised();

// Merges the embedded Quadra i18n overlay (Resources/quadra_i18n.json, all
// quadra:* and plugin:* TR_ID keys for the 23 non-English locales) over the
// live Fanfare catalog for the active language, then reloads the merged
// catalog into Fanfare::I18n. The trunk catalogs on disk are never modified.
//
// Called automatically by ensureInitialised() and by an internal change
// listener on every language switch; tests and other synchronous callers may
// invoke it directly right after Fanfare::I18n::setLanguage().
void applyQuadraLanguageOverlay();

// Compact, reusable 30 px footer bar shared by all Quadra instruments
// (Quadra, Quadra-B3, Quadra-DX, Quadra-EP, Quadra-V).
// Left: link to Fanfare Live. Right: live language selector backed by
// Fanfare::I18n and persisted to the shared ui_settings.json.
class PluginFooterBar : public juce::Component, private juce::ChangeListener {
public:
  explicit PluginFooterBar(const juce::String &instrumentLabel = "Quadra");
  ~PluginFooterBar() override;

  void setOnOpenSetup(std::function<void()> callback);
  void setOnStartTour(std::function<void()> callback);
  void setOnOpenAudioSettings(std::function<void()> callback);

  void paint(juce::Graphics &g) override;
  void resized() override;

private:
  void changeListenerCallback(juce::ChangeBroadcaster *source) override;
  void refreshLabels();
  void showLanguageMenu();

  juce::String instrumentName;
  juce::HyperlinkButton homeLink;
  juce::TextButton audioSettingsButton;
  juce::TextButton setupButton;
  juce::TextButton tourButton;
  juce::TextButton languageButton;

  std::function<void()> onOpenSetup;
  std::function<void()> onStartTour;
  std::function<void()> onOpenAudioSettings;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginFooterBar)
};

} // namespace quadra::i18n
