#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginParameters.h"
#include "dsp/Resynthesis.h"

namespace ovt::presets {

/// Factory preset names, in menu order.
juce::StringArray names();

/// Applies a factory preset by index. Must be called from the message thread.
void apply(juce::AudioProcessorValueTreeState &apvts, int index);

// -----------------------------------------------------------------------------
// User presets
//
// Stored as one small XML file each, holding plain parameter values and the
// channels each macro on Selected reaches. A preset holds only the sound, so
// loading one keeps the window, zoom and LINK settings as they are.
// -----------------------------------------------------------------------------

/// Where user presets live. Created on demand.
juce::File userDirectory();

/// The saved presets, sorted by name.
juce::Array<juce::File> userPresets();

/// Strips the characters some platform refuses in a filename, trims the
/// whitespace at either end and shortens the name to fit a menu. Returns an
/// empty string when every character goes.
juce::String sanitiseName(const juce::String &);

/// The sound as it stands, ready to be written out: every parameter except
/// the session ones, the same set a factory preset decides.
///
/// @param channels  what each macro on Selected reaches. Left out when null.
std::unique_ptr<juce::XmlElement>
capture(juce::AudioProcessorValueTreeState &, const juce::String &name,
        const params::MacroChannels *channels = nullptr);

/// Applies a captured preset. Parameters the document leaves out keep their
/// current values, so an older file loads into a newer build, except those
/// params::valueInOlderFiles names, which take the value every file from before
/// them was made with. Session parameters are ignored even when a file names
/// them. A macro on Selected reaches only the channels the document names for
/// it.
///
/// @returns how many parameters it recognised, or -1 for a document of
/// another kind.
int restore(juce::AudioProcessorValueTreeState &, const juce::XmlElement &,
            params::MacroChannels *channels = nullptr);

/// Writes the current state to the user directory under `name`, replacing a
/// preset of the same name.
bool save(juce::AudioProcessorValueTreeState &, const juce::String &name,
          juce::String &error, const params::MacroChannels *channels = nullptr);

/// Reads a user preset file and restores it.
bool load(juce::AudioProcessorValueTreeState &, const juce::File &,
          juce::String &error, params::MacroChannels *channels = nullptr);

/// The state every factory preset starts from, before it sets anything.
///
/// Differs from the parameter defaults: the per-partial levels go to zero,
/// where the defaults are a 1/n spectrum, so a preset states the spectrum it
/// wants.
void neutralBase(juce::AudioProcessorValueTreeState &);

/// Sets the channels from what a recording of one note measured, as
/// resynthesis::applyTo sets the engine: the levels, envelopes, key-off
/// stages, places, vibrato, tremolo, STRETCH and noise it measured, the
/// character it chose, and every other channel control at its plain value.
/// Everything outside the channels stays as it is.
void fromRecording(juce::AudioProcessorValueTreeState &,
                   const resynthesis::Result &);

/// The current state written out as the C++ that would add it to Presets.cpp
/// as a factory preset.
juce::String factoryCode(juce::AudioProcessorValueTreeState &,
                         const juce::String &name);

} // namespace ovt::presets
