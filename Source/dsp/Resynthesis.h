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
};

/// Why a recording gave no settings.
enum class Outcome { Made, TooShort, Silent, NoPitch };

/// What a recording of one note sets.
struct Result {
  Outcome outcome = Outcome::Silent;

  /// The note's fundamental, in hertz, as the stiff-string law places it: the
  /// partials sit at n * fundamentalHz * sqrt(1 + B * n^2).
  double fundamentalHz = 0.0;

  /// STRETCH, in cents on the 32nd partial. See inharmonicCents.
  float stretchCents = 0.0f;

  /// Whether the recording shows the key being let go, which is the only way
  /// the release times can be measured. Without it they stay at the default.
  bool keyOffFound = false;

  /// Seconds from the start of the note to the key-off, when it was found.
  double keyOffSeconds = 0.0;

  std::array<Channel, kNumHarmonics> partials{};

  /// The noise channel, with its colour, 0 dark, 0.5 flat, 1 bright, as
  /// NoiseParams::colour.
  Channel noise{};
  float noiseColour = 0.5f;
};

/// The longest stretch of a recording that is read. Anything after it is
/// left out.
inline constexpr double kLongestSeconds = 10.0;

/// The lowest and highest fundamental it looks for.
inline constexpr double kLowestHz = 27.0;
inline constexpr double kHighestHz = 2100.0;

/// How far under the loudest partial a partial or the noise must sit to be
/// left off.
inline constexpr double kQuietestPartialDb = -70.0;
inline constexpr double kQuietestNoiseDb = -40.0;

/// Measures a recording of one note and works out the channel settings that
/// come closest to it with every partial a plain sine.
///
/// The loudest channel comes out at full level, the rest in proportion, and
/// the noise in the same units, so the balance matches the recording whatever
/// its level.
///
/// @param samples  one channel, at `sampleRate`. A stereo file is mixed down
///                 first by the caller.
Result analyse(const std::vector<float> &samples, double sampleRate);

/// Writes what a recording set into the channels and STRETCH, and puts every
/// other channel control at its plain value, so nothing left from the patch
/// before colours the result: TUNE on just, no glide, vibrato, drift, sync,
/// tremolo, strike, velocity, aftertouch or KEYBOARD row, the key-off level
/// at nought, every channel centred and heard, and the noise string off. The
/// character goes to Pure. Everything outside the channels stays as it is.
void applyTo(const Result &, SynthParams &);

} // namespace ovt::resynthesis
