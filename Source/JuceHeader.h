// Stand-in for the Projucer-generated JuceHeader.h.
//
// The live Fanfare headers all `#include <JuceHeader.h>`. Since this
// plugin's Source directory is first on the include path, they get this file
// instead of JuceLibraryCode/JuceHeader.h, so the DSP and UI compile
// unmodified outside the app. Same pattern as plugin/Source/JuceHeader.h in
// the Fanfare trunk.
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_dsp/juce_dsp.h>
#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_gui_extra/juce_gui_extra.h>
