#pragma once

#include <optional>

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <utility>
#include <vector>

#include "dsp/Params.h"

namespace ovt::params {

// ---- global parameter IDs ---------------------------------------------------
inline constexpr const char *masterGainId = "masterGain";
inline constexpr const char *polyphonyId = "polyphony";
inline constexpr const char *oneVoicePerKeyId = "oneVoicePerKey";
inline constexpr const char *bendRangeId = "bendRange";
inline constexpr const char *phaseResetId = "phaseReset";
inline constexpr const char *stretchId = "stretch";
inline constexpr const char *atSourceId = "atSource";
inline constexpr const char *slideDestId = "slideDest";
inline constexpr const char *trackId = "track";
inline constexpr const char *characterId = "character";
inline constexpr const char *wobbleId = "wobble";

inline constexpr const char *temperamentId = "temperament";
inline constexpr const char *tuningRootId = "tuningRoot";
inline constexpr const char *referenceHzId = "referenceHz";
inline constexpr const char *safetyClipId = "safetyClip";

/// Which of the nine machines the output stage uses, when it is on. Kept
/// beside the safetyClip switch, as echoTypeId is beside echoOn.
inline constexpr const char *clipTypeId = "clipType";

/// Whether the output stage is allowed its lookahead.
///
/// A session parameter in kSessionParamIds, so the latency belongs to the
/// session and presets leave it alone. Off by default, since only the Limiter,
/// Console, Cassette, Print and Preamp use the lookahead.
inline constexpr const char *lookaheadId = "lookahead";
inline constexpr const char *mpeId = "mpe";
inline constexpr const char *lofiRateId = "lofiRate";
inline constexpr const char *lofiBitsId = "lofiBits";
inline constexpr const char *pmInPhaseId = "pmInPhase";
inline constexpr const char *amInPhaseId = "amInPhase";
inline constexpr const char *glideTriggerId = "glideTrigger";
inline constexpr const char *glideModeId = "glideMode";

/// How every channel's VELOCITY row turns velocity into level, Classic or dB.
/// Part of the patch, and the switch beside the velocity caption. See
/// VelocityCurve.
inline constexpr const char *velocityCurveId = "velocityCurve";

/// Legato, beside the voice count. With one voice it is monophonic legato,
/// with more the top line, where the highest held note carries on into a new
/// key above the rest. See SynthEngine::setLegato.
inline constexpr const char *legatoId = "legato";

/// How long a held note takes to slide to its new tuning when the adaptive
/// temperament retunes it, from at once to a second. A session setting. See
/// SynthEngine::settleAdaptive.
inline constexpr const char *adaptiveRetuneId = "adaptiveRetune";

/// Whether Adaptive tunes a minor seventh on the harmonic seventh, 7:4 above
/// its root. On by default. A session setting.
inline constexpr const char *adaptiveSeventhId = "adaptiveSeventh";

/// Whether Adaptive keeps the held chord near home, moving a held note a
/// comma when a progression would drift. Off by default.
inline constexpr const char *adaptiveHomeId = "adaptiveHome";

/// Whether the keys take their tuning from an MTS-ESP master when one is in
/// the project, in place of the temperament. On by default. A session
/// setting. See ovt::mts.
inline constexpr const char *mtsFollowId = "mtsFollow";
/// Whether a glide sweeps a synced partial across its new note's harmonics,
/// where off the note glides with the partial. Part of the patch.
inline constexpr const char *syncGlideId = "syncGlide";

/// Whether every channel's pitch modulator, its amplitude modulator, or the
/// echo follows the host's tempo, where the RATE and TIME knobs pick a note
/// value. Part of the patch. See ovt::tempo.
inline constexpr const char *pmTempoId = "pmTempo";
inline constexpr const char *amTempoId = "amTempo";
inline constexpr const char *echoTempoId = "echoTempo";

/// The longest a retune can take, in seconds.
inline constexpr float kMaxAdaptiveRetuneSeconds = 1.0f;

/// Two named retune times the Settings menu offers. Fast is the default.
inline constexpr std::array<double, 2> kAdaptiveRetuneSeconds{0.03, 0.3};
inline constexpr std::array<const char *, 2> kAdaptiveRetuneNames{"Fast",
                                                                  "Smooth"};

// ---- master effects ---------------------------------------------------------
inline constexpr const char *echoOnId = "echoOn";

/// Which machine the repeats come from.
///
/// A parameter beside echoOn, so saved patches and automation lanes on echoOn
/// keep working. The panel shows one four-position control that writes both. A
/// patch that leaves the type unset gets the tape echo.
inline constexpr const char *echoTypeId = "echoType";
inline constexpr const char *echoMixId = "echoMix";
inline constexpr const char *echoTimeId = "echoTime";
inline constexpr const char *echoFeedbackId = "echoFeedback";
inline constexpr const char *echoAgeId = "echoAge";

inline constexpr const char *reverbOnId = "reverbOn";

/// Which machine the tail comes from. Beside reverbOn, as echoTypeId is
/// beside echoOn.
inline constexpr const char *reverbTypeId = "reverbType";
inline constexpr const char *reverbMixId = "reverbMix";
inline constexpr const char *reverbDecayId = "reverbDecay";
inline constexpr const char *reverbDampId = "reverbDamp";
inline constexpr const char *reverbPreDelayId = "reverbPreDelay";

/// The resonator between the summed channels and the bus drive, a bank of
/// sympathetic strings. See SympatheticStrings.
inline constexpr const char *resonatorModeId = "resonatorMode";
inline constexpr const char *resonatorMixId = "resonatorMix";
inline constexpr const char *resonatorDecayId = "resonatorDecay";
inline constexpr const char *resonatorDampId = "resonatorDamp";

/// How long an undamped sympathetic string rings at the longest, and its
/// default.
inline constexpr float kMaxResonatorDecaySeconds = 10.0f;
inline constexpr float kResonatorDecayDefault = 4.0f;

// ---- per-partial parameter IDs ----------------------------------------------
// Suffixes are appended to a stable "h01".."h32" prefix.
inline constexpr const char *tuneSuffix = "tune";
inline constexpr const char *pmRateSuffix = "pmRate";
inline constexpr const char *pmDepthSuffix = "pmDepth";
inline constexpr const char *pmShapeSuffix = "pmShape";
inline constexpr const char *glideSuffix = "glide";
inline constexpr const char *driftSuffix = "drift";
inline constexpr const char *delaySuffix = "delay";
inline constexpr const char *attackSuffix = "attack";
inline constexpr const char *strikeSuffix = "strike";
inline constexpr const char *decaySuffix = "decay";
inline constexpr const char *sustainSuffix = "sustain";
inline constexpr const char *swellSuffix = "swell";
inline constexpr const char *offLevelSuffix = "offLevel";
inline constexpr const char *releaseSuffix = "release";
inline constexpr const char *amRateSuffix = "amRate";
inline constexpr const char *amDepthSuffix = "amDepth";
inline constexpr const char *amShapeSuffix = "amShape";
inline constexpr const char *velSuffix = "vel";
inline constexpr const char *atSuffix = "aftertouch";
inline constexpr const char *keySuffix = "keyboard";
inline constexpr const char *muteSuffix = "mute";
inline constexpr const char *soloSuffix = "solo";
inline constexpr const char *volumeSuffix = "volume";
inline constexpr const char *panSuffix = "pan";
/// Whether a partial restarts on every cycle of its note. Partials only.
inline constexpr const char *syncSuffix = "sync";

// ---- macros -----------------------------------------------------------------

/// How many macros there are, so a row can be automated as one.
///
/// A fixed pool, since a plugin's parameter list is fixed once the host has it.
/// The panel shows the ones in use and the host sees all of them. Raising this
/// is safe, since parameters are appended. Lowering it would strand automation.
inline constexpr int kNumMacros = 8;

/// The rows a macro can drive, in the order the panel reads them. The same
/// rows LINK can gang. The UI names these again as ui::Role, and a test keeps
/// the two in step. A macro stores its row as a place in this list, so a new
/// row goes on the end.
inline constexpr const char *kMacroRows[] = {
    tuneSuffix,   glideSuffix,    pmRateSuffix,  pmDepthSuffix, driftSuffix,
    strikeSuffix, delaySuffix,    attackSuffix,  decaySuffix,   sustainSuffix,
    swellSuffix,  offLevelSuffix, releaseSuffix, amRateSuffix,  amDepthSuffix,
    velSuffix,    atSuffix,       panSuffix,     volumeSuffix,  keySuffix};

inline constexpr int kNumMacroRows =
    (int)(sizeof(kMacroRows) / sizeof(kMacroRows[0]));

/// Which channels a macro reaches.
///
/// All (named All partials), Odd, Even, then one entry per pitch class from
/// Interval onwards, so Interval + 7 is every channel a fifth above the
/// fundamental. Selected reaches the channels the macro was given from LINK's
/// selection when it was set. See MacroChannels. AllChannels is the partials
/// and the noise channel, the only scope that reaches the noise channel. The
/// list only grows at the end, so saved sessions keep their scope, and the
/// panel's menu places AllChannels right under All.
enum class MacroScope {
  All = 0,
  Odd,
  Even,
  Interval,
  Selected = Interval + 12,
  AllChannels
};

inline constexpr int kNumMacroScopes = (int)MacroScope::AllChannels + 1;

/// The channels each macro on Selected reaches, a bit per channel from the
/// fundamental. Kept apart from the parameters, since a channel list is
/// unsuited to automation. Saved in the session and in preset files
/// separately.
using MacroChannels = std::array<std::atomic<std::uint32_t>, kNumMacros>;

/// A channel mask as the harmonic numbers it holds, "3,5,9,12", as the
/// session and preset files write it, and back.
juce::String channelListText(std::uint32_t mask);
std::uint32_t channelListMask(const juce::String &text);

/// How a macro is shared out across the channels it reaches. Taper is
/// measured from the anchor channel.
enum class MacroCurve { Uniform = 0, Taper, NumCurves };

/// The colours a macro can wear. The first leaves the macro uncoloured.
inline constexpr int kNumMacroColours = 9;

const char *macroScopeName(int scope);

/// Whether a macro with this scope reaches this channel. Shared by the
/// snapshot and the window so the tint always matches what is driven.
///
/// @param selected  the macro's own channels, which only Selected reads.
bool macroReaches(int scope, int index0, std::uint32_t selected = 0);

/// Whether a macro with this scope reaches the noise channel. On a row the
/// noise channel has, it takes the macro's full amount, since a taper leans on
/// a harmonic number, which only the partials have.
bool macroReachesNoise(int scope);

/// Which of the noise channel's parameters a macro row drives, such as
/// "noise_attack", or an empty string for a row it lacks: TUNE, PITCH MOD rate
/// and depth and drift.
juce::String noiseMacroParamId(int row);

/// This channel's share of a macro. Shared by the snapshot and the window so
/// the knob ring shows what the engine plays.
/// @param anchor  the channel a taper leans on hardest, 0-based. Uniform
///                ignores it.
float macroWeight(MacroCurve curve, int index0, int anchor);

/// The range of a row a macro can drive: what an amount of 1 spans, and the
/// skew the macro's fader borrows. Row 0 is None.
juce::NormalisableRange<float>
macroRowRange(const juce::AudioProcessorValueTreeState &, int row);
const char *macroCurveName(MacroCurve);
const char *macroRowName(int row);
const char *macroColourName(int colour);

/// A macro's tint, or a fully transparent colour for the first entry.
/// Defined in Theme.cpp.
juce::Colour macroColour(int colour);

/// A macro's parameter ids, "macro3_row" for macro 2 and "row". The amount is
/// the one a host draws, and row 0 (None) marks the macro as unused.
juce::String macroParamId(int macro, const char *suffix);
juce::String macroAmountId(int macro);
juce::String macroRowId(int macro);
juce::String macroScopeId(int macro);
juce::String macroCurveId(int macro);
juce::String macroColourId(int macro);
juce::String macroAnchorId(int macro);

/// What each modulation destination offers, in the order its parameter stores.
/// Amplitude's list skips the unipolar square, since amplitude only comes down
/// from the fader. Entries are appended only, since the index is saved in
/// presets and sessions.
inline const std::array<LfoShape, 8> kPitchShapes{
    LfoShape::Sine,          LfoShape::Triangle,
    LfoShape::Sawtooth,      LfoShape::ReverseSawtooth,
    LfoShape::BipolarSquare, LfoShape::UnipolarSquare,
    LfoShape::SampleAndHold, LfoShape::Random};

inline const std::array<LfoShape, 7> kAmpShapes{
    LfoShape::Sine,          LfoShape::Triangle,
    LfoShape::Sawtooth,      LfoShape::ReverseSawtooth,
    LfoShape::BipolarSquare, LfoShape::SampleAndHold,
    LfoShape::Random};

/// The pitch modulator's one-shot shapes, a pitch envelope. The parameter
/// stores them at the end of its list, after the noise channel, so every older
/// index keeps its meaning. The menu shows them with the shapes.
inline const std::array<LfoShape, 2> kPitchOneShots{LfoShape::Fall,
                                                    LfoShape::Rise};

/// The amplitude modulator's one-shot shapes, a level envelope. Each list
/// stores them at its end, after the partials on the noise channel's and after
/// the noise channel on a partial's, so every older index keeps its meaning.
/// The menu shows them with the shapes.
inline const std::array<LfoShape, 2> kAmpOneShots{LfoShape::Fall,
                                                  LfoShape::Rise};

/// What the menus call them. Indexed the same as the lists above.
juce::StringArray pitchShapeNames();
juce::StringArray ampShapeNames();
juce::StringArray pitchOneShotNames();
juce::StringArray ampOneShotNames();

/// What a harmonic channel's amplitude modulator can follow: the shapes in
/// kAmpShapes, then each of the partials, "Partial 1" to "Partial 32", then
/// the noise channel, "Noise", then the shapes in kAmpOneShots.
juce::StringArray ampSourceNames();

/// What the noise channel's amplitude modulator can follow: the shapes and the
/// partials, then the shapes in kAmpOneShots. The same list with "Noise"
/// removed.
juce::StringArray noiseAmpSourceNames();

/// The source, 0 to 31 for a partial or kNoiseSource for the noise channel,
/// that a stored amplitude shape index on a partial's channel stands for, or
/// -1 for one of the shapes.
int ampSourcePartial(int index);

/// The same on the noise channel, whose list holds the partials only: 0 to 31,
/// or -1 for one of the shapes.
int noiseAmpSourcePartial(int index);

/// The stored index that stands for partial @p index0, or for the noise
/// channel at kNoiseSource.
inline int ampSourceIndex(int index0) {
  return (int)kAmpShapes.size() + index0;
}

/// The stored index of kAmpOneShots[@p k] on a partial's channel.
inline int ampOneShotIndex(int k) {
  return ampSourceIndex(kNoiseSource) + 1 + k;
}

/// The same on the noise channel, whose list ends at the last partial.
inline int noiseAmpOneShotIndex(int k) {
  return ampSourceIndex(kNumHarmonics - 1) + 1 + k;
}

/// The same for the pitch modulator: the shapes in kPitchShapes, then each of
/// the partials, then the noise channel, then the shapes in kPitchOneShots.
juce::StringArray pitchSourceNames();
int pitchSourcePartial(int index);

inline int pitchSourceIndex(int index0) {
  return (int)kPitchShapes.size() + index0;
}

/// The stored index of kPitchOneShots[@p k].
inline int pitchOneShotIndex(int k) {
  return pitchSourceIndex(kNoiseSource) + 1 + k;
}

/// The time a one-shot shape takes at a rate of @p hz, one period, as the RATE
/// readout shows it while Fall or Rise is chosen, for pitch or amplitude.
juce::String oneShotTimeText(float hz);

/// "h07_tune" for index0 == 6. Zero-padded so the IDs sort naturally.
juce::String oscParamId(const char *suffix, int index0);

/// "noise_attack". The noise channel reuses the strip suffixes where they
/// apply.
juce::String noiseParamId(const char *suffix);

// ---- a switch across the whole mixer ----------------------------------------
//
// For mute and solo, which every channel carries.

/// How many channels have this switch on, the noise channel among them.
int channelsSwitchedOn(juce::AudioProcessorValueTreeState &,
                       const char *suffix);

/// A parameter and the normalised value it is to be set to.
using Move = std::pair<juce::RangedAudioParameter *, float>;

/// Sets every one as one step in the undo history: every gesture is opened
/// before anything moves and closed after, as a LINK drag is.
void moveAsOneStep(const std::vector<Move> &);

/// Sets one parameter in a gesture of its own, so a host records it as one
/// step. Returns at once for nullptr.
void setAsOneStep(juce::RangedAudioParameter *, float normalised);

/// Turns it off wherever it is on, so a host sees a gesture only on the
/// channels that moved. One step in the undo history.
void clearChannelSwitch(juce::AudioProcessorValueTreeState &,
                        const char *suffix);

/// Switches the velocity curve between Classic and dB, and converts every
/// channel's VELOCITY amount, the noise channel's included, so a medium note
/// keeps the level it had. One step in the undo history. What the switch beside
/// the velocity caption does. See decibelsAmountFor.
void switchVelocityCurve(juce::AudioProcessorValueTreeState &);

/// Turns it on for one channel and off for every other, for soloing or muting
/// only that channel. One step in the undo history, with a gesture only on the
/// channels that moved.
///
/// @param onlyId  the one channel's parameter, which must carry this suffix
void switchOnlyChannel(juce::AudioProcessorValueTreeState &, const char *suffix,
                       const juce::String &onlyId);

inline constexpr const char *colourSuffix = "colour";

/// The string the noise strikes, the noise channel's own. See KarplusString.
inline constexpr const char *stringSuffix = "string";
inline constexpr const char *stringDecaySuffix = "stringDecay";
inline constexpr const char *stringDampSuffix = "stringDamp";
inline constexpr const char *stringPointSuffix = "stringPoint";

/// How long the noise channel's string rings at the longest, and its default.
inline constexpr float kMaxStringDecaySeconds = 10.0f;
inline constexpr float kStringDecayDefault = 1.5f;

/// Every parameter the plugin declares, in host order.
juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

/// Default fader level for a partial, a 1/n roll-off over the first octave
/// and a bit.
float defaultVolumeFor(int index0);

/// What a strike amount comes to on this strip, as the popup under the knob
/// shows it: "+81 %  2.0 ms to 512 ms". Kept to the panel, since it depends on
/// two other controls.
///
/// @param delay,attack  this strip's own two rows, in seconds. At an amount of
///                      zero only the percentage comes back.
juce::String strikeRangeText(float amount, float delay, float attack);

/// What a KEYBOARD amount comes to: the slope and the key it starts from, as
/// "6.0 dB/oct below C4", or "0 dB/oct" for a flat keyboard. The host gets it
/// too.
juce::String keyboardText(float amount, int maximumLength = 0);

/// The other way, for a host that lets you type a value. Reads the readout
/// back, or a percentage of the knob's travel when given one.
float keyboardValue(const juce::String &text);

/// Cached atomic pointers, resolved once so every lookup by string happens
/// before the audio thread runs.
struct Cache {
  struct Osc {
    std::atomic<float> *tune = nullptr;
    std::atomic<float> *pmRate = nullptr;
    std::atomic<float> *pmDepth = nullptr;
    std::atomic<float> *pmShape = nullptr;
    std::atomic<float> *glide = nullptr;
    std::atomic<float> *drift = nullptr;
    std::atomic<float> *delay = nullptr;
    std::atomic<float> *attack = nullptr;
    std::atomic<float> *strike = nullptr;
    std::atomic<float> *decay = nullptr;
    std::atomic<float> *sustain = nullptr;
    std::atomic<float> *swell = nullptr;
    std::atomic<float> *offLevel = nullptr;
    std::atomic<float> *release = nullptr;
    std::atomic<float> *amRate = nullptr;
    std::atomic<float> *amDepth = nullptr;
    std::atomic<float> *amShape = nullptr;
    std::atomic<float> *vel = nullptr;
    std::atomic<float> *at = nullptr;
    std::atomic<float> *key = nullptr;
    std::atomic<float> *mute = nullptr;
    std::atomic<float> *solo = nullptr;
    std::atomic<float> *volume = nullptr;
    std::atomic<float> *pan = nullptr;
    std::atomic<float> *sync = nullptr;
  };

  std::array<Osc, kNumHarmonics> osc{};

  struct NoiseChannel {
    std::atomic<float> *colour = nullptr;
    std::atomic<float> *delay = nullptr;
    std::atomic<float> *attack = nullptr;
    std::atomic<float> *strike = nullptr;
    std::atomic<float> *decay = nullptr;
    std::atomic<float> *sustain = nullptr;
    std::atomic<float> *swell = nullptr;
    std::atomic<float> *offLevel = nullptr;
    std::atomic<float> *release = nullptr;
    std::atomic<float> *amRate = nullptr;
    std::atomic<float> *amDepth = nullptr;
    std::atomic<float> *amShape = nullptr;
    std::atomic<float> *vel = nullptr;
    std::atomic<float> *at = nullptr;
    std::atomic<float> *key = nullptr;
    std::atomic<float> *mute = nullptr;
    std::atomic<float> *solo = nullptr;
    std::atomic<float> *volume = nullptr;
    std::atomic<float> *pan = nullptr;
    std::atomic<float> *string = nullptr;
    std::atomic<float> *stringDecay = nullptr;
    std::atomic<float> *stringDamp = nullptr;
    std::atomic<float> *stringPoint = nullptr;
    std::atomic<float> *glide = nullptr;
  };

  NoiseChannel noise{};

  /// A macro's parameters.
  struct Macro {
    std::atomic<float> *amount = nullptr;
    std::atomic<float> *row = nullptr;
    std::atomic<float> *scope = nullptr;
    std::atomic<float> *curve = nullptr;
    std::atomic<float> *anchor = nullptr;
  };

  std::array<Macro, (size_t)kNumMacros> macro{};

  /// What each macro on Selected reaches. Owned here, since it lives outside
  /// the parameter tree.
  MacroChannels macroChannels{};

  /// The tuning Temperament::Scala plays, set on the message thread when a file
  /// is loaded or a session restored, and read on the audio thread. One atomic
  /// each, so both threads run lock-free. A block read halfway through a change
  /// mixes two tunings for that block only, and only new notes take them.
  std::array<std::atomic<double>, ScaleTable::kMaxNotes> scaleCents{};
  std::atomic<double> scalePeriod{1200.0};
  std::atomic<int> scaleSize{12};

  /// Sets the above. Message thread only.
  void publishScale(const ScaleTable &);

  /// The range of every row a macro can drive, read once. Every channel shares
  /// one range per row.
  std::array<juce::NormalisableRange<float>, (size_t)kNumMacroRows> rowRange{};

  /// The noise channel's field for each row a macro can drive, or nullptr for
  /// a row it lacks, and its range, which can differ from the partials'.
  std::array<float NoiseParams::*, (size_t)kNumMacroRows> noiseField{};
  std::array<juce::NormalisableRange<float>, (size_t)kNumMacroRows>
      noiseRowRange{};

  std::atomic<float> *masterGain = nullptr;
  std::atomic<float> *polyphony = nullptr;
  std::atomic<float> *oneVoicePerKey = nullptr;
  std::atomic<float> *bendRange = nullptr;
  std::atomic<float> *phaseReset = nullptr;
  std::atomic<float> *stretch = nullptr;
  std::atomic<float> *atSource = nullptr;
  std::atomic<float> *slideDest = nullptr;
  std::atomic<float> *track = nullptr;
  std::atomic<float> *character = nullptr;
  std::atomic<float> *wobble = nullptr;
  std::atomic<float> *temperament = nullptr;
  std::atomic<float> *tuningRoot = nullptr;
  std::atomic<float> *referenceHz = nullptr;
  std::atomic<float> *safetyClip = nullptr;
  std::atomic<float> *lookahead = nullptr;
  std::atomic<float> *clipType = nullptr;
  std::atomic<float> *mpe = nullptr;
  std::atomic<float> *lofiRate = nullptr;
  std::atomic<float> *lofiBits = nullptr;
  std::atomic<float> *pmInPhase = nullptr;
  std::atomic<float> *amInPhase = nullptr;
  std::atomic<float> *pmTempo = nullptr;
  std::atomic<float> *amTempo = nullptr;
  std::atomic<float> *echoTempo = nullptr;

  /// The RATE and TIME ranges, read once, for the note value a knob picks.
  /// Every channel's RATE has the same range, the noise channel's included.
  juce::NormalisableRange<float> pmRateRange{0.0f, 1.0f};
  juce::NormalisableRange<float> amRateRange{0.0f, 1.0f};
  juce::NormalisableRange<float> echoTimeRange{0.0f, 1.0f};
  std::atomic<float> *glideTrigger = nullptr;
  std::atomic<float> *legato = nullptr;
  std::atomic<float> *adaptiveRetune = nullptr;
  std::atomic<float> *adaptiveSeventh = nullptr;
  std::atomic<float> *adaptiveHome = nullptr;
  std::atomic<float> *mtsFollow = nullptr;
  std::atomic<float> *syncGlide = nullptr;
  std::atomic<float> *glideMode = nullptr;
  std::atomic<float> *velocityCurve = nullptr;

  struct Echo {
    std::atomic<float> *on = nullptr;
    std::atomic<float> *type = nullptr;
    std::atomic<float> *mix = nullptr;
    std::atomic<float> *time = nullptr;
    std::atomic<float> *feedback = nullptr;
    std::atomic<float> *age = nullptr;
  };

  struct Reverb {
    std::atomic<float> *on = nullptr;
    std::atomic<float> *type = nullptr;
    std::atomic<float> *mix = nullptr;
    std::atomic<float> *decay = nullptr;
    std::atomic<float> *damp = nullptr;
    std::atomic<float> *preDelay = nullptr;
  };

  struct Resonator {
    std::atomic<float> *mode = nullptr;
    std::atomic<float> *mix = nullptr;
    std::atomic<float> *decay = nullptr;
    std::atomic<float> *damp = nullptr;
  };

  Echo echo{};
  Reverb reverb{};
  Resonator resonator{};

  /// Resolves every pointer. Call once, after the APVTS is built.
  void connect(juce::AudioProcessorValueTreeState &apvts);

  /// Builds an audio-thread snapshot. @param bendNormalised is -1..1 from the
  /// MIDI wheel.
  void snapshot(SynthParams &out, float bendNormalised) const;

  /// The voice count the polyphony choice allows.
  int polyphonyValue() const;

  /// Whether legato is on, from its switch or the old Legato choice.
  bool legatoValue() const;

  /// Whether Follow MTS-ESP is on.
  bool mtsFollowValue() const { return mtsFollow->load() > 0.5f; }

  /// One flag for each partial and, at kNoiseSource, the noise channel.
  using ChannelFlags = std::array<bool, kNumHarmonics + 1>;

  /// Where each channel takes its modulation from, by amplitude and then by
  /// pitch, as a partial or kNoiseSource, or -1 for an unlinked channel. A link
  /// at zero depth counts as unlinked, as in the voice, and so does following
  /// itself, which is feedback.
  using Sources = std::array<std::array<int, 2>, kNumHarmonics + 1>;
  Sources modulationSources() const;

  /// The channels heard only through the ones they modulate, directly or along
  /// a chain of others, given which channels are heard. A link at zero depth
  /// counts as unlinked, as in the voice.
  static ChannelFlags feedingHeard(const Sources &, const ChannelFlags &heard);

  /// The loop each channel is in, named by its lowest member, or -1 for a
  /// channel outside every loop. A loop is two or more channels that each reach
  /// the others along the links, which the voice plays together a sample at a
  /// time.
  static std::array<int, kNumHarmonics + 1> loopsOf(const Sources &);
};

/// The voice count each polyphony choice allows, in parameter order. The
/// first two are both one voice. See kLegatoIndex.
inline const std::array<int, 8> kPolyphonyChoices{1, 1, 2, 4, 6, 8, 12, 16};

/// The list's first entry, monophonic legato. Legato is its own switch, and the
/// menu lists the entries after this one. The entry stays so stored choices
/// keep their position. A stored 0 plays as legato with one voice.
inline constexpr int kLegatoIndex = 0;

/// "Legato", "1 voice", "2 voices" and so on.
juce::String polyphonyName(int index);

/// What a preset leaves alone: how the instrument is played and what it is
/// tuned to, which is everything the Settings menu offers. Adding a setting
/// means adding it here too. Named here so the preset code and its test
/// share one list.
inline const std::array<const char *, 16> kSessionParamIds{
    polyphonyId,      bendRangeId,       atSourceId,     referenceHzId,
    temperamentId,    tuningRootId,      mpeId,          slideDestId,
    oneVoicePerKeyId, phaseResetId,      lookaheadId,    legatoId,
    adaptiveRetuneId, adaptiveSeventhId, adaptiveHomeId, mtsFollowId};

/// What a parameter reads as when a saved session or preset file comes from
/// before the parameter existed.
///
/// Otherwise a restored session puts a parameter missing from it at its
/// default, and a preset file leaves it at whatever the last patch set. The
/// velocity curve reads as Classic, since every patch made before it existed
/// was made on Classic and a new one starts on dB. The KEYBOARD rows read as
/// zero, so an old preset file is level across the keys, and SYNC and Glide
/// Sweeps Sync read as off. Returns a plain value.
std::optional<float> valueInOlderFiles(juce::StringRef id);

/// The parameter whose value another takes when a saved session or preset file
/// comes from before it existed, for one that used to follow another. The
/// noise channel's glide takes partial 1's, which its string and KEYBOARD row
/// followed until it had its own. Returns an empty string for every other
/// parameter.
juce::String sourceInOlderFiles(juce::StringRef id);

/// Whether `id` is one of those.
inline bool isSessionParam(juce::StringRef id) {
  for (auto *session : kSessionParamIds)
    if (id == juce::StringRef(session))
      return true;

  return false;
}

/// How far the two pitch wanderers can each take a partial, in cents. An
/// octave for the modulator so stepped shapes can play real intervals, with a
/// taper that puts 25 cents at half travel.
inline constexpr float kMaxPitchModCents = 1200.0f;
inline constexpr float kMaxDriftCents = 25.0f;

/// The longest glide a channel can be given, in seconds, or seconds per
/// octave under GlideMode::Rate.
inline constexpr float kMaxGlideSeconds = 5.0f;

/// Where the needle on the PITCH MOD lamp reads full scale, in cents.
///
/// Smaller than the knob's maximum so vibrato and drift are visible. Past
/// this the needle pegs. A test keeps it above the drift range.
inline constexpr float kPitchNeedleFullScaleCents = 225.0f;

/// The pitch classes a temperament can be built on, in parameter order.
inline const std::array<const char *, 12> kPitchClassNames{
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

/// Reference pitches worth offering, in parameter order, from baroque to old
/// concert pitch.
inline const std::array<int, 11> kReferenceHzChoices{
    415, 430, 432, 435, 438, 440, 442, 443, 444, 446, 466};

/// What drives the per-channel AT amount, in parameter order. Polyphonic
/// aftertouch is always routed, whatever this says.
enum class AftertouchSource { ChannelPressure = 0, ModWheel, Either };

inline const juce::StringArray slideDestChoices{"Off", "Brightness", "Tuning"};

/// What the oscillator characters are called, in parameter order, taken from
/// the DSP core's own names. See Character.h.
inline const juce::StringArray &characterChoices() {
  static const juce::StringArray names = [] {
    juce::StringArray out;

    for (int i = 0; i < (int)Character::NumCharacters; ++i)
      out.add(characterName((Character)i));

    return out;
  }();

  return names;
}

inline const std::array<const char *, 3> kAftertouchSourceNames{
    "Channel pressure", "Mod wheel", "Either"};

/// Render rates, in parameter order. Zero means the host's own rate, the
/// default.
inline const std::array<int, 10> kLofiRateChoices{
    0, 32000, 22050, 16000, 11025, 8000, 6000, 4000, 2000, 1000};

/// Quantiser depths, in parameter order. Zero turns quantising off, the
/// default.
inline const std::array<int, 10> kLofiBitChoices{0, 16, 12, 10, 8,
                                                 6, 4,  3,  2,  1};

/// What the menu calls each of them.
juce::String lofiRateName(int hz);
juce::String lofiBitName(int bits);

// ---- reading a level back -----------------------------------------------
//
// The channel readout, the noise readout and the host's text share this
// floor and test for silence.

/// The quietest level a readout shows, in decibels: -99.9 is the quietest
/// figure that fits the seven-segment display. The fader goes lower.
inline constexpr float kQuietestLevelDb = -99.9f;

/// Whether a gain is quieter than any reading could describe.
inline bool isSilentGain(float gain) noexcept {
  // Half a display step below the floor, so a level that rounds to the floor
  // still shows its number.
  return gain <= juce::Decibels::decibelsToGain(kQuietestLevelDb - 0.05f);
}

/// The decibel figure a readout shows for a gain, floored to what the
/// display can show.
inline float levelDecibels(float gain) noexcept {
  return juce::Decibels::gainToDecibels(gain, kQuietestLevelDb);
}

// The shape of a level fader's travel is levelRange in
// PluginParameters.cpp.

} // namespace ovt::params
