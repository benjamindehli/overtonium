#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

/// The lists both the Settings menu and the option bars offer, built and
/// carried out in one place so the two agree.
namespace ovt::ui::settings {

/// Item ids, the same wherever the item appears. Each list counts up from its
/// base, one id per choice, in the order the choices are listed.
enum Id : int {
  kVoices = 100,
  kBendRange = 200,
  kPhaseReset = 300,
  kSafetyClip = 301,
  kMpe = 302,
  kOneVoicePerKey = 303,
  kLookahead = 304,
  kLegato = 305,
  kHarmonicSevenths = 306,
  kAdaptiveHome = 307,
  kFollowMts = 308,
  kAftertouchFrom = 600,
  kTemperament = 900,
  kLoadScala = 950,
  kMtsMaster = 951,
  kRoot = 1000,
  kReferencePitch = 1100,
  kSlideTo = 1200,
  kRetune = 1300,
};

/// The voice counts, from one up, with the one in use ticked.
juce::PopupMenu voices(juce::AudioProcessorValueTreeState &);

/// The common bend ranges, in semitones.
juce::PopupMenu bendRange(juce::AudioProcessorValueTreeState &);

/// Which control the AT row listens to: pressure, the wheel or either.
juce::PopupMenu aftertouchFrom(juce::AudioProcessorValueTreeState &);

/// What an MPE slide moves.
juce::PopupMenu slideTo(juce::AudioProcessorValueTreeState &);

/// What the menus and the Tuning bar show of MTS-ESP. See ovt::mts.
struct MtsStatus {
  /// Whether the MTS-ESP library is on this computer.
  bool libraryFound = false;

  /// Whether a master is tuning the keys now, in place of the temperament.
  bool following = false;

  /// The name the master gives its tuning, which may be empty.
  juce::String scaleName;

  /// The master's frequencies for the keys from middle C to the B above it,
  /// while following.
  std::array<double, 12> hz{};
};

/// The temperaments, the root they are built on, and the reference pitch.
///
/// The temperament list ends with the session's Scala file, by name, when it
/// holds one, and with "Load Scala file...", which apply leaves to the caller,
/// since it opens a file chooser. Then, while a master is tuning the keys, an
/// MTS-ESP item, ticked in place of the temperament, and last the Follow
/// MTS-ESP switch, greyed out when the library is missing.
///
/// @param scaleName  the session's Scala file, empty when it holds none
/// @param canLoad    whether the caller can open a file chooser
/// @param mts        what MTS-ESP is doing
juce::PopupMenu temperament(juce::AudioProcessorValueTreeState &,
                            const juce::String &scaleName = {},
                            bool canLoad = false, const MtsStatus &mts = {});
juce::PopupMenu root(juce::AudioProcessorValueTreeState &);
juce::PopupMenu referencePitch(juce::AudioProcessorValueTreeState &);

/// Fast and Smooth, two quick settings of how long Adaptive takes to move a
/// held note.
juce::PopupMenu retune(juce::AudioProcessorValueTreeState &);

/// How many voices are in use, counting the voice list's old legato entry as
/// the one voice it was.
int voiceCount(juce::AudioProcessorValueTreeState &);

/// Whether Legato is on, counting the old legato entry, which was.
bool legatoOn(juce::AudioProcessorValueTreeState &);

/// Whether a switch parameter is on.
bool isOn(const juce::AudioProcessorValueTreeState &, juce::StringRef id);

/// The index of a choice parameter's current choice, or of an integer
/// parameter's value.
int choiceIndex(const juce::AudioProcessorValueTreeState &, juce::StringRef id);

/// Whether the root decides anything you can hear: under any temperament but
/// equal, unless an MTS-ESP master is tuning the keys in its place, or with
/// the resonator in Series or Fifths.
bool rootInUse(juce::AudioProcessorValueTreeState &, bool followingMts = false);

/// Carries out a choice from any of the lists above, or one of the switches.
/// Returns false and leaves everything as it is for any other id.
bool apply(juce::AudioProcessorValueTreeState &, int id);

} // namespace ovt::ui::settings
