#include "StandaloneAudioBridge.h"

#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

namespace {

juce::AudioDeviceManager *getHolderDeviceManager() {
  if (auto *holder = juce::StandalonePluginHolder::getInstance())
    return &holder->deviceManager;
  return nullptr;
}

void openHolderAudioSettings() {
  if (auto *holder = juce::StandalonePluginHolder::getInstance())
    holder->showAudioSettingsDialog();
}

struct StandaloneBridgeRegistrar {
  StandaloneBridgeRegistrar() {
    quadra::standalone::registerBridge(&getHolderDeviceManager,
                                       &openHolderAudioSettings);
  }
};

const StandaloneBridgeRegistrar kStandaloneBridgeRegistrar;

} // namespace
