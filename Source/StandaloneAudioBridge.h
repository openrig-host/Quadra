#pragma once

#include <JuceHeader.h>

namespace quadra::standalone {

using DeviceManagerGetter = juce::AudioDeviceManager *(*)();
using AudioSettingsOpener = void (*)();

void registerBridge(DeviceManagerGetter getter, AudioSettingsOpener opener);
juce::AudioDeviceManager *getDeviceManager();
bool openAudioSettingsDialog();

} // namespace quadra::standalone
