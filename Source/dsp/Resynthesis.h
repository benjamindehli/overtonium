#pragma once

#include <array>
#include <vector>

#include "Harmonics.h"
#include "Params.h"

namespace ovt::resynthesis {

/// One channel's settings, in the units the engine reads them in. See
/// OscParams and NoiseParams.
struct Channel {
  /// Linear gain, as the fader stores it. Zero leaves the channel off.
  float level = 0.0f;
  float delay = 0.0f;    ///< seconds
  float attack = 0.005f; ///< seconds
  float decay = 0.6f;    ///< seconds, to within 1% of the sustain
  float sustain = 1.0f;  ///< 0..1
  float release = 0.4f;  ///< seconds, to within 1% of silence
  /// The key-off stage: the level, as a share of the fader, the channel
  /// swells to when the key comes up, and the seconds it takes. Zero skips
  /// it. See OscParams::offLevel.
  float swell = 0.005f;
  float offLevel = 0.0f;
  /// Where it sits, -1 hard left to 1 hard right. See OscParams::pan.
  float pan = 0.0f;
  /// How its level moves on its own, as two strings or a chorus beating
  /// make it, when there is no tremolo: the rate and depth of the Random
  /// tremolo shape. Zero depth when it follows its curve.
  /// Its own steady tremolo, as a slow beat or a sweep through this partial
  /// alone makes it, when the note has none: the rate and depth of the sine
  /// tremolo shape, in place of the flutter. Zero depth when it has none.
  float tremoloHz = 4.0f;
  float tremoloDepth = 0.0f;
  /// A decay that falls slowly at first and then faster, as a level faded
  /// out in a straight line does, when the tremolo is free: the seconds over
  /// which half a turn of a full-depth sine tremolo fades it out on top of
  /// the decay. Zero when the decay alone fits.
  float fadeSeconds = 0.0f;
  float flutterHz = 4.0f;
  float flutter = 0.0f;
  /// How its pitch moves on its own, as the voices of a chorus add up to
  /// bend it, when there is no vibrato: the rate and depth in cents of the
  /// Random pitch shape, in place of the wander. Zero depth when it holds
  /// its pitch.
  float chorusHz = 4.0f;
  float chorusCents = 0.0f;
  /// How far from its place the channel sounds, in cents, up to an octave
  /// either way: under it the depth of the Rise pitch shape at its slowest
  /// rate, over it the Fall's, in place of every other pitch shape. Either
  /// moves back towards the place by about 7% of the way each second. A
  /// thud's channel takes it to sound at the thud's own pitch, and a free
  /// channel to sound a tone that sits between the partials. Zero when it
  /// sounds at its place.
  float shiftCents = 0.0f;
};

/// Why a recording gave no settings.
enum class Outcome { Made, TooShort, Silent, NoPitch };

/// What a recording of one note sets.
struct Result {
  Outcome outcome = Outcome::Silent;

  /// The first partial, in hertz, as the stiff-string law places it: the
  /// partials sit at n * fundamentalHz * sqrt(1 + B * n^2). The note's own
  /// pitch is on partial rootPartial.
  double fundamentalHz = 0.0;

  /// STRETCH, in cents on the 32nd partial. See inharmonicCents.
  float stretchCents = 0.0f;

  /// Whether the recording shows the key being let go, which is the only way
  /// the release times can be measured. Without it they stay at the default.
  bool keyOffFound = false;

  /// Seconds from the start of the note to the key-off, when it was found.
  double keyOffSeconds = 0.0;

  /// Which partial the note's own pitch sits on: 1, or 2 or 4 when the
  /// recording has tones between its harmonics that channels closer together
  /// catch. fundamentalHz is then that many times under the note.
  int rootPartial = 1;

  std::array<Channel, kNumHarmonics> partials{};

  /// The noise channel, with its colour, 0 dark, 0.5 flat, 1 bright, as
  /// NoiseParams::colour.
  Channel noise{};
  float noiseColour = 0.5f;
  /// A hit at the onset of the noise over the envelope of its hiss, as a
  /// drum's head gives before its snares settle: the rate and depth of the
  /// Fall shape on the noise's level, which a fader raised by as much as the
  /// shape ends down puts on top of the hiss. Zero depth when there is none.
  /// See ampModGain.
  float noiseHitHz = 0.0f;
  float noiseHitDepth = 0.0f;

  /// The oscillator every partial is. Pure unless another character's own
  /// harmonics bring the render clearly closer to the recording, above the
  /// 32nd partial especially, where only a character reaches.
  Character character = Character::Pure;

  /// The vibrato every partial gets: its rate and how far it swings either
  /// way, in cents, as OscParams::pmRateHz and pmDepthCents. Zero depth when
  /// the pitch holds still.
  float vibratoHz = 0.0f;
  float vibratoCents = 0.0f;

  /// How each partial's pitch wanders on its own, as a chorus, two strings a
  /// little apart or a tape's flutter move it, when there is no vibrato: the
  /// rate and depth of the Random pitch shape, which wanders each partial its
  /// own way. Zero depth when the partials hold still together.
  float wanderHz = 0.0f;
  float wanderCents = 0.0f;

  /// How far above the note every partial starts, in cents, and the rate of
  /// the Fall pitch shape that brings it onto the note, as a drum's tone or
  /// a plucked string pulled sharp by the strike falls. Below the note, as a
  /// negative depth, it is the Rise shape. Zero depth when the note starts
  /// on its pitch. It takes the pitch modulator when there is no vibrato, in
  /// place of the wander.
  float fallHz = 0.0f;
  float fallCents = 0.0f;

  /// The tremolo every channel gets, the noise too: its rate and depth, as
  /// OscParams::amRateHz and amDepth. Zero depth when the level holds still.
  float tremoloHz = 0.0f;
  float tremoloDepth = 0.0f;
};

/// The longest stretch of a recording that is read. Anything after it is
/// left out.
inline constexpr double kLongestSeconds = 20.0;

/// The lowest and highest fundamental it looks for.
inline constexpr double kLowestHz = 27.0;
inline constexpr double kHighestHz = 2100.0;

/// How far under the loudest partial a partial or the noise must sit to be
/// left off.
inline constexpr double kQuietestPartialDb = -70.0;
inline constexpr double kQuietestNoiseDb = -60.0;

/// The slowest pitch modulator rate, in hertz, which Channel::shiftCents
/// plays the Rise and Fall shapes at: they take 100 seconds to reach the
/// note.
inline constexpr float kSlowestPitchModHz = 0.01f;

/// Measures a recording of one note and works out the channel settings that
/// come closest to it.
///
/// A first reading finds any steady vibrato in the pitch and tremolo in the
/// level, and both are taken out of the recording before the rest is read.
/// The partials are measured as plain sines, and a jump in a partial just
/// after the key-off, such as a damper meeting a string, goes into its
/// key-off stage. How far each partial's pitch wanders on its own while the
/// note is held, as a chorus or tape flutter makes it, is read too. Then the
/// result is rendered on every character, with the levels refit to the
/// recording each time, and a character that matches its spectrum clearly
/// better than Pure is chosen, with the levels moved by what its harmonics add.
/// Last, a thump at the onset and a click at the key-off, beyond what the
/// partials make, are read into the noise channel, and a hit at the start of
/// its hiss into its level's Fall shape. That takes two to six
/// seconds, so it belongs off the message thread.
///
/// The loudest channel comes out at full level, the rest in proportion, and
/// the noise in the same units, so the balance matches the recording whatever
/// its level.
///
/// A stereo recording also sets where each partial sits, by how much of its
/// power each side has.
///
/// @param samples  the middle of the recording, at `sampleRate`: one channel,
///                 or the mean of a stereo file's two
/// @param side     half the left less the right, for a stereo file, or empty
Result analyse(const std::vector<float> &samples, double sampleRate,
               const std::vector<float> &side = {});

/// Writes what a recording set into the channels and STRETCH, and puts every
/// other channel control at its plain value, so nothing left from the patch
/// before colours the result: TUNE on just, no glide, drift, sync, strike,
/// velocity, aftertouch or KEYBOARD row, every channel heard, the noise
/// centred, and the noise string off. The key-off stages, the partials'
/// places, the vibrato or wander, the tremolo and the character are the ones
/// measured. The vibrato and tremolo are sines, the wander the Random shape
/// and the noise's hit the Fall shape, each off when there is none. Everything
/// outside the channels stays as it is.
void applyTo(const Result &, SynthParams &);

} // namespace ovt::resynthesis
