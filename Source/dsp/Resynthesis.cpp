#include "Resynthesis.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>

#include <memory>

#include "BusDrive.h"
#include "Character.h"
#include "Envelope.h"
#include "Exact.h"
#include "Lfo.h"
#include "SynthEngine.h"
#include "Velocity.h"
#include "dm/dsp/Filters.h"

namespace ovt::resynthesis {

namespace {

constexpr double kPi = 3.141592653589793;
constexpr double kTwoPi = 6.283185307179586;

/// ln(100), the "to within 1%" every envelope time is measured to. See
/// Envelope.
constexpr double kWithinOnePercent = 4.605170185988091;

/// The decibels an envelope time covers, 1% of the way being -40 dB.
constexpr double kTimeDecibels = 40.0;

/// How often the envelopes are read, in seconds.
constexpr double kHopSeconds = 0.00025;

/// The noise channel's tilt corner, as Voice has it.
constexpr double kNoiseTiltHz = 1000.0;

/// How far below each envelope's own peak its fit stops looking. Below this
/// a recording is mostly its own noise floor.
constexpr double kFitFloorDb = -80.0;

/// The ranges the controls reach. See PluginParameters.
constexpr double kShortestDecay = 0.001;
constexpr double kLongestDecay = 20.0;
constexpr double kLongestDelay = 5.0;

/// The silence put either side of a recording before it is read.
constexpr double kPadSeconds = 0.05;

/// How far a partial's peak must stand above the spectrum around it to count
/// as there, rather than as the noise between the partials.
constexpr double kProminenceDb = 12.0;

/// The longest click the key-off is found through, in seconds. See the
/// running median in analyse.
constexpr double kClickSeconds = 0.04;

/// How far either side of the fitted key-off the start of the fall is looked
/// for, and how soon after its start a fall must reach 20 dB down to count.
/// See refineKeyOff.
constexpr double kKeyOffReachSeconds = 0.3;
constexpr double kKeyOffFallSeconds = 0.1;

/// A partial may let go before the key-off, as some voices of an ensemble
/// do: a fall of 20 dB within kOwnFallSeconds that starts within
/// kOwnFallReachSeconds before the key-off and stays down. Its decay is
/// fitted up to where that fall starts. See ownFall.
constexpr double kOwnFallSeconds = 0.3;
constexpr double kOwnFallReachSeconds = 0.8;

/// How far over the level before it a clack at the key-off jumps, as an
/// amplitude. See refineKeyOff.
constexpr double kClackJump = 3.16;

/// How long after the onset a thump may last, and peak, and how long after
/// the key-off a click is looked for, how far the render is moved either way
/// to line up with the recording, and how far under the partials' peak power
/// a burst may sit and still be set. See readBursts. A thump peaks within
/// the first few periods: later, it is the partials themselves swelling, as
/// a piano's do when the hammer leaves the string.
constexpr double kThumpSeconds = 0.1;
constexpr double kThumpPeakSeconds = 0.03;
constexpr double kKeyOffSoundSeconds = 0.3;
/// The least a partial's key-off swell reaches, as a share of its peak, to
/// be read: 40 dB under it.
constexpr double kLeastPartialSwell = 0.01;

/// Half the power, as an amplitude, 3 dB down.
constexpr double kHalfPower = 0.7071067811865476;

/// How often each side is read for the width.
constexpr double kWidthHopSeconds = 0.005;

/// The partials' wander: read only from partials within 30 dB of the
/// loudest, over at least kLeastWanderSeconds held, through a running mean
/// kWanderSmoothSeconds each way, and set from kLeastWanderCents RMS. Its
/// rate is one of kWanderRates from kSlowestWanderHz to kFastestWanderHz, the
/// one whose crossings match among those with kLeastWanderTurns held, crossings
/// counted kWanderBand of the RMS past the line, and its depth comes from what
/// kWanderTrials partials of the Random shape at that rate read as over the
/// same times, up to kMostWanderCents.
constexpr double kLoudestWanderShare = 0.0316;
constexpr double kLeastWanderSeconds = 0.5;
constexpr double kWanderSmoothSeconds = 0.05;
constexpr double kLeastWanderCents = 0.5;
constexpr double kSlowestWanderHz = 0.25;
constexpr double kFastestWanderHz = 8.0;
constexpr int kWanderRates = 21;
constexpr int kWanderTrials = 64;
constexpr double kWanderBand = 0.25;
constexpr double kLeastWanderTurns = 4.0;
constexpr double kMostWanderCents = 50.0;
/// The wander, and the mean of the partials it is read apart from, take a
/// partial's pitch only near the tops of its beats: where its level over its
/// power's running mean, over kDipWindowSeconds either way, is within
/// kDipShare of the highest that ratio reaches over the same span. Two close
/// tones beating in one partial turn its phase at each dip, and the pitch
/// reading's window spreads that into the frames beside it, which reads as a
/// bend where nothing bends. Dividing by the mean takes out the decay, so a
/// steady or decaying partial keeps every frame. The chorus reads the dips,
/// since the beating of an ensemble's voices is what it stands in for.
constexpr double kDipWindowSeconds = 0.3;
constexpr double kDipShare = 0.708;

/// The partials' own level movement, read like the wander, in decibels about
/// each partial's own curve, through a running mean kFlutterSmoothSeconds
/// each way: set for a partial from kLeastFlutterDb RMS, as the Random
/// tremolo shape no deeper than kMostFlutterDepth, at the one of
/// kFlutterRates up to kFastestFlutterHz whose halfPowerHz matches, below
/// kFlutterTopHz, its depth looked up among kFlutterDepths.
constexpr double kLeastFlutterDb = 0.5;
constexpr double kMostFlutterDepth = 0.9;
constexpr double kFlutterSmoothSeconds = 0.01;
constexpr double kFastestFlutterHz = 30.0;
constexpr int kFlutterRates = 25;
constexpr int kFlutterDepths = 19;
constexpr double kFlutterTopHz = 40.0;

/// The partials' own pitch movement, as a chorus makes it, read like the
/// level movement but in cents apart from the partials' mean: set for a
/// partial from kLeastChorusCents RMS, as the Random pitch shape no deeper
/// than kMostWanderCents. Faster than the wander, which the smoothing it
/// takes against the reading's jitter keeps under 10 Hz. A partial standing
/// still reads under 2 cents here, one whose level moves included. Even the
/// fastest rate moves slower than a chorus, so a partial moving faster takes
/// it, unless half its movement lies above kChorusTopHz, the reading's own
/// jitter as a still partial shows it.
constexpr double kLeastChorusCents = 2.0;
/// The pitch is read for the chorus only where the partial is within 10 dB
/// of its peak. Near a dip its neighbours turn the phase, which reads as a
/// bend.
constexpr double kChorusShare = 0.316;
constexpr double kChorusTopHz = 25.0;
constexpr double kAlignSeconds = 0.01;
constexpr double kLeastBurstDb = -20.0;

/// How far under the partials' peak power a click at the key-off may sit and
/// still be set. The note may have died away by then, and the click be all
/// that is heard. See readBursts.
constexpr double kLeastClickDb = -40.0;
/// The lowest a key's knock at the onset is looked for above, and the
/// least it is taken at, in dB of the partials' peak power.
constexpr double kLowestKnockHz = 1000.0;
constexpr double kLeastKnockDb = -60.0;
constexpr double kLeastHighThumpDb = -40.0;
/// How far over the onset, in power, a key-off sound is let go: 10 dB, since
/// a knock shorter than a period reads low through the period's average.
constexpr double kMostClickOverOnset = 10.0;

/// The longest a burst takes to fall 20 dB. Anything slower is the note, or
/// a room, not a key. See readBursts.
constexpr double kLongestBurstSeconds = 0.15;

/// The least share of a strike's burst kept once what holds after it is
/// taken off. See readBursts.
constexpr double kLeastStrikeShare = 0.1;

/// A hit at the start of the hiss, see readHit. The band above the partials
/// is read through kHitWindowSeconds, far shorter than a period, since no
/// partials beat there, every kHitStepSeconds from the onset to the key-off,
/// or for kHitSeconds without one, where it is within 40 dB of its peak. The
/// peak, within kThumpPeakSeconds of the onset, stands kClackJump over the
/// band from kHitAfterSeconds to kHitAfterToSeconds after it. The rate runs
/// down from kFastestHitHz, the top of the control, in quarter octaves to a
/// hit that lasts kLongestBurstSeconds, the depth in kHitDepthStep steps up
/// to kDeepestHit, and the hit is set when it leaves kHitExplains of the
/// miss. The deepest hit starts 26 dB over the hiss it falls to.
constexpr double kHitWindowSeconds = 0.002;
constexpr double kHitStepSeconds = 0.0005;
constexpr double kHitSeconds = 1.0;
constexpr double kHitAfterSeconds = 0.015;
constexpr double kHitAfterToSeconds = 0.025;
constexpr double kFastestHitHz = 30.0;
constexpr double kHitDepthStep = 0.05;
constexpr double kDeepestHit = 0.95;
constexpr double kHitExplains = 0.8;

/// How far past a window's length after an envelope first comes near its
/// held level the top of its rise is looked for, in seconds. See measure.
constexpr double kRiseSearchSeconds = 0.05;

/// A partial that first reaches nine tenths of its peak within this many
/// seconds of reaching a tenth of it, and then dips back under a half or
/// nine tenths before its peak, is up by then and ripples. Read back from
/// the peak, as a detuned ensemble's level makes it, the half and nine
/// tenths fall on the last ripple and read a slow attack. Its attack is
/// read from the first crossings instead, from the rise to half as the
/// jump is, since a ripple can reach that far down.
constexpr double kRippleRiseSeconds = 0.1;

/// A partial's window three of its spacings long reads any attack shorter
/// than about a third of its length as no attack at all, which plays as a
/// click. A partial whose attack reads as the shortest takes the rise of the
/// whole note instead, see readNoteRise, no longer than the longest attack
/// whose rise through its own window comes within this share of an instant
/// attack's, see hiddenAttack, since its window would have read a longer
/// one.
constexpr double kHiddenShare = 0.1;

/// How far after the onset readNoteRise looks for the top of the note's rise.
constexpr double kNoteRiseSearchSeconds = 0.15;

/// A rise from a tenth of the peak to the peak that takes longer than this
/// is read again through a running mean of the power a quarter of it each
/// way. A slow rise keeps its shape through that, and a level that flutters
/// on the way, as an ensemble's does, stops moving where the attack seems
/// to end and stops putting the peak on a flutter.
constexpr double kSlowRiseSeconds = 0.1;

/// The share of the loudest RMS the first sample of the note reaches.
constexpr double kOnsetShare = 1.0 / 30.0;

/// How often the pitch and loudness are read for the vibrato and tremolo, in
/// frames, and how far inside the held part they are read.
constexpr int kMotionStride = 8;
constexpr double kMotionMarginSeconds = 0.05;

/// The rates a vibrato or tremolo is looked for at, in hertz.
constexpr double kSlowestWobbleHz = 1.5;
constexpr double kFastestWobbleHz = 15.0;

/// How deep a vibrato, in cents, and a tremolo, in decibels each way, must be
/// to be set, and how much of the pitch's or loudness's movement it must
/// explain, so a chorus or a beat between partials is not taken for one.
constexpr double kLeastVibratoCents = 3.0;
constexpr double kLeastTremoloDb = 0.5;
constexpr double kLeastWobbleShare = 0.5;

/// A vibrato is read again from the recording it was taken out of, up to
/// kVibratoRereads times, and what is left at its rate added to it, until
/// less than kVibratoLeftCents is left. The first reading can come out a
/// tenth short, and what it leaves smears the upper partials into the gaps,
/// where it reads as noise.
constexpr int kVibratoRereads = 3;
constexpr double kVibratoLeftCents = 0.5;

/// A partial's own steady tremolo, as two reeds or voices a little apart
/// beating or a sweep through one partial make it: read from its own
/// amplitude from the end of its attack, every frame however deep it dips,
/// about a straight line, from kSlowestSwellHz, and set when it swings
/// kLeastSwellShare of its mean each way and explains kLeastWobbleShare. In
/// amplitude, since the tremolo is a sine there, and a dip that nearly
/// cancels is a sharp notch in decibels that no sine fits.
constexpr double kSlowestSwellHz = 0.5;
constexpr double kLeastSwellShare = 0.25;

/// A decay that falls slowly at first and then faster, as a level faded out
/// in a straight line does, is made from the decay and half a turn of a slow
/// sine tremolo at full depth, which starts each note at full level. Fitted
/// in decibels from the end of the attack to the last frame above
/// kFadeFloorDb, held at that floor, judged where the partial is within
/// kFadeJudgeDb of its peak, and set when the straight decay misses by
/// kLeastFadeMissDb and the fade takes kFadeGain of its error away. Past the
/// fade the tremolo climbs back, so the decay must be kFadeSafeDb down by
/// half a fade after it, where the tremolo is back at half level.
constexpr double kFadeFloorDb = -60.0;
constexpr double kFadeJudgeDb = -40.0;
constexpr double kLeastFadeMissDb = 1.5;
constexpr double kFadeGain = 0.36;
constexpr double kFadeSafeDb = 66.0;
constexpr int kFadeLengths = 120;
/// How far a fade may move the peak, and how long the partial must stay
/// within kFadeJudgeDb of it, for the fade to be fitting the fall and not
/// the floor.
constexpr double kFadeMostShiftDb = 3.0;
constexpr double kLeastFadeJudgedSeconds = 0.5;
/// The slowest the tremolo's RATE goes, which a fade may not be slower than.
constexpr double kSlowestFadeHz = 0.01;

/// How often the pitch is read, and how many times, from the loudest point.
constexpr double kPitchStepSeconds = 0.1;
constexpr int kPitchReadings = 20;

/// How long before the key-off the noise stops being read.
constexpr double kReleaseMarginSeconds = 0.15;

/// The most partials above the 32nd that are looked for, to place the noise
/// readings between them.
constexpr int kMostUpperPartials = 480;

using Complex = std::complex<double>;

double toDb(double gain) noexcept {
  return 20.0 * std::log10(std::max(gain, 1.0e-12));
}

/// In-place radix-2 FFT. The size must be a power of two.
void fft(std::vector<Complex> &a) {
  const size_t n = a.size();

  for (size_t i = 1, j = 0; i < n; ++i) {
    size_t bit = n >> 1;

    for (; (j & bit) != 0; bit >>= 1)
      j ^= bit;

    j ^= bit;

    if (i < j)
      std::swap(a[i], a[j]);
  }

  for (size_t len = 2; len <= n; len <<= 1) {
    const double angle = -kTwoPi / (double)len;
    const Complex step(std::cos(angle), std::sin(angle));

    for (size_t i = 0; i < n; i += len) {
      Complex w(1.0, 0.0);

      for (size_t k = 0; k < len / 2; ++k) {
        const Complex u = a[i + k];
        const Complex v = a[i + k + len / 2] * w;
        a[i + k] = u + v;
        a[i + k + len / 2] = u - v;
        w *= step;
      }
    }
  }
}

/// The fundamental by the YIN method, or zero when the stretch has no clear
/// period.
double findPitch(const float *x, int n, double sampleRate) {
  const int minLag = std::max(2, (int)(sampleRate / kHighestHz));
  int maxLag = (int)(sampleRate / kLowestHz);

  // Two of the longest periods are compared against each other, so there has
  // to be room for three.
  maxLag = std::min(maxLag, n / 3);

  if (maxLag <= minLag + 2)
    return 0.0;

  const int width = std::min(n - maxLag, 2 * maxLag);
  std::vector<double> d((size_t)maxLag + 2, 0.0);

  for (int lag = 1; lag <= maxLag + 1; ++lag) {
    double sum = 0.0;

    for (int j = 0; j < width; ++j) {
      const double diff = (double)x[j] - (double)x[j + lag];
      sum += diff * diff;
    }

    d[(size_t)lag] = sum;
  }

  // The cumulative mean normalised difference.
  std::vector<double> cmnd(d.size(), 1.0);
  double running = 0.0;

  for (size_t lag = 1; lag < d.size(); ++lag) {
    running += d[lag];
    cmnd[lag] = running > 0.0 ? d[lag] * (double)lag / running : 1.0;
  }

  int best = -1;

  for (int lag = minLag; lag <= maxLag; ++lag) {
    if (cmnd[(size_t)lag] < 0.15) {
      while (lag + 1 <= maxLag && cmnd[(size_t)lag + 1] < cmnd[(size_t)lag])
        ++lag;

      best = lag;
      break;
    }
  }

  if (best < 0) {
    double lowest = 0.4;

    for (int lag = minLag; lag <= maxLag; ++lag)
      if (cmnd[(size_t)lag] < lowest) {
        lowest = cmnd[(size_t)lag];
        best = lag;
      }
  }

  if (best < 0)
    return 0.0;

  // A parabola through the dip and its neighbours.
  double lag = (double)best;
  const double a = cmnd[(size_t)best - 1], b = cmnd[(size_t)best],
               c = cmnd[(size_t)best + 1];
  const double denominator = a - 2.0 * b + c;

  if (std::abs(denominator) > 1.0e-12)
    lag += std::clamp(0.5 * (a - c) / denominator, -0.5, 0.5);

  return sampleRate / lag;
}

/// Where a partial was found, and how strong it was.
struct Peak {
  int number = 0; ///< 1 for the fundamental
  double hz = 0.0;
  double strength = 0.0;
};

/// The stiff-string fit through the partials found: the fundamental and the
/// STRETCH that place them best.
struct SeriesFit {
  double fundamentalHz = 0.0;
  double stretchCents = 0.0;
};

SeriesFit fitSeries(const std::vector<Peak> &peaks, bool withStretch) {
  SeriesFit best;

  if (peaks.empty())
    return best;

  // For a given stretch the best fundamental is the weighted mean of where
  // each partial puts it, so only the stretch is searched.
  const auto errorFor = [&peaks](double cents, double &log2Fundamental) {
    const double b = stiffnessFor(cents);
    double sumW = 0.0, sumU = 0.0;

    for (const auto &p : peaks) {
      const double n = (double)p.number;
      const double u = std::log2(p.hz / n) -
                       0.5 * std::log2(std::max(1.0e-9, 1.0 + b * n * n));
      sumW += p.strength;
      sumU += p.strength * u;
    }

    log2Fundamental = sumU / sumW;

    double error = 0.0;

    for (const auto &p : peaks) {
      const double n = (double)p.number;
      const double u = std::log2(p.hz / n) -
                       0.5 * std::log2(std::max(1.0e-9, 1.0 + b * n * n));
      error += p.strength * (u - log2Fundamental) * (u - log2Fundamental);
    }

    return error;
  };

  double log2Fundamental = 0.0;

  if (!withStretch) {
    errorFor(0.0, log2Fundamental);
    best.fundamentalHz = std::exp2(log2Fundamental);
    return best;
  }

  double bestCents = 0.0;
  double bestError = std::numeric_limits<double>::max();

  for (int c = -1200; c <= 1200; ++c) {
    const double e = errorFor((double)c, log2Fundamental);

    if (e < bestError) {
      bestError = e;
      bestCents = (double)c;
    }
  }

  const double from = bestCents - 1.0;

  for (int i = 0; i <= 200; ++i) {
    const double cents = from + (double)i * 0.01;
    const double e = errorFor(cents, log2Fundamental);

    if (e < bestError) {
      bestError = e;
      bestCents = cents;
    }
  }

  errorFor(bestCents, log2Fundamental);
  best.fundamentalHz = std::exp2(log2Fundamental);
  best.stretchCents = std::clamp(bestCents, -1200.0, 1200.0);
  return best;
}

/// The decay and sustain that fit an envelope's fall from its peak best,
/// compared in decibels, so the tail counts as much as the top.
struct DecayFit {
  double decay = 0.6;
  double sustain = 1.0;
  /// How far the fitted peak sits from the measured one, in dB. A single
  /// frame above the rest, from the onset or from ripple, leaves the fit
  /// where the body of the envelope is.
  double offsetDb = 0.0;
  double error = 0.0; ///< mean square, in dB
};

/// The most the fitted peak may sit from the measured one. It may sit well
/// above, for a fast fall the window rounds off.
constexpr double kLowestOffsetDb = -3.0;
constexpr double kHighestOffsetDb = 6.0;

/// A spike over a ring, see ringUnder.
constexpr std::array<double, 4> kRingSkips{0.03, 0.06, 0.12, 0.25};
constexpr double kLeastRingSeconds = 0.3;
constexpr double kRingGain = 0.8;
constexpr double kRingLonger = 3.0;
constexpr double kRingCleanShare = 0.25;
constexpr double kRingMoveShare = 0.5;
constexpr double kLeastSpikeDb = 6.0;
constexpr double kLowestRingOffsetDb = -40.0;
constexpr double kRingJudgeDb = 30.0;
constexpr double kRingWholeSustainDb = -40.0;

/// A partial that falls below kStruckSustainDb while the key is held was
/// struck or plucked, and its rise is read from its jump. See measure.
constexpr double kStruckSustainDb = -20.0;
constexpr double kJumpCostDb = 1.0;

/// How far a click at the strike stands over what a partial rings on with.
/// See holdClick.
constexpr double kLeastClickSpikeDb = 12.0;
/// How far a held partial's onset click and what it holds stand over the
/// dip between them, how close to its loudest it holds, and how soon after
/// the partial starts the dip comes. See holdClickBeforeRise.
constexpr double kClickDipDb = 10.0;
constexpr double kHeldWithinDb = 6.0;
constexpr double kClickDipSeconds = 0.06;

/// The partials the note's own pitch may sit on, lowest first, how long after
/// the onset the strike's spectrum reads, how close to a channel a tone counts
/// as caught, the least power missed, under all the tones', that a higher root
/// is tried for, and how far under that it must bring the miss, how far
/// under the loudest a tone still counts, how near, as a share of the pitch,
/// a louder bin keeps a bin from being a tone, and how far under the lowest
/// channel of the highest root, as a share of it, tones are looked for. See
/// chooseRoot.
constexpr std::array<int, 3> kRoots{1, 2, 4};
constexpr double kStrikeSeconds = 0.3;
constexpr double kCaughtCents = 30.0;
/// How far from its place a channel is moved to sound a tone between the
/// partials, in cents. Its pitch shape moves it back by about 7% of that
/// each second. See channelsFor.
constexpr double kMostToneShiftCents = 150.0;
/// How far over the spectrum around it a tone of the strike stands, in the
/// strike or in the steady part, to count as ringing, and how near, in
/// cents, the steady part is searched for it. See strikeTones.
constexpr double kClearToneDb = 15.0;
/// How many spacings of the partials around it a tone between them is read
/// through, where a partial is read through three.
constexpr double kToneWindowSpacings = 12.0;
constexpr double kClearToneCents = 10.0;
constexpr double kRootAudibleMissDb = -20.0;
/// The least power missed, under all the strike's tones', that a higher root
/// is tried for once channels off their places catch tones too, and how far
/// under that it must bring the miss. See chooseRoot.
constexpr double kShiftedMissDb = -30.0;
constexpr double kShiftedGainDb = 3.0;
constexpr double kRootGainDb = 10.0;
constexpr double kLowestToneShare = 0.75;
constexpr double kRootQuietestDb = -40.0;
constexpr double kPeakNeighbourhood = 0.1;

/// A thud under the pitch, see readBursts: below kThudShare of the pitch,
/// and no lower than kLowestThudHz, peaking within kThudSeconds of the
/// note's start, within kThudLeastDb of the loudest partial, and lasting at
/// least a period of the channel that plays it.
constexpr double kThudShare = 0.6;
constexpr double kLowestThudHz = 40.0;
constexpr double kThudSeconds = 0.1;
constexpr double kThudLeastDb = -18.0;

/// How far under the loudest partial the partials above the 16th must sit
/// together for a thud to take their channels. Above that they are part of
/// the note's tone, which it keeps even against a thud as loud as its
/// loudest partial, as a piano's is.
constexpr double kThudDroppedDb = -30.0;

/// The attacks and decays a thud's envelope is fitted from, and how far its
/// start may move from where its reading peaks with the recording's, see
/// fitThud.
constexpr double kShortestThudAttack = 0.0005;
constexpr double kLongestThudAttack = 0.1;
constexpr double kShortestThudDecay = 0.005;
constexpr double kLongestThudDecay = 2.0;
constexpr double kThudShiftSeconds = 0.004;
constexpr double kThudSmoothSeconds = 0.002;

/// How far under its place a channel can sound, in cents: the deepest the
/// Rise pitch shape reaches. See Channel::shiftCents.
constexpr double kMostLowerCents = 1200.0;

/// How far under the strike's loudest a partial the steady part did not show
/// is still taken from the strike. See findAtStrike.
constexpr double kStrikeQuietestDb = -40.0;

/// How far a partial's own energy must stand over what the others leak into
/// its window. See dropLeaked.
constexpr double kOverLeakDb = 6.0;

/// A decay fit's sustain when nothing is left, in place of minus infinity.
/// Outside the function, since MSVC will not let a lambda that captures
/// nothing read a local constant.
constexpr double kNothing = -1000.0;

/// What each square decibel of moving the peak costs a fit.
constexpr double kOffsetCost = 0.02;

/// The envelope model's level in dB at `t` seconds after the peak.
double decayModelDb(double t, double decay, double sustain) noexcept {
  const double k = kWithinOnePercent / decay;
  return toDb(sustain + (1.0 - sustain) * std::exp(-k * t));
}

/// The slope of decayModelDb, in dB a second.
double decayModelSlope(double t, double decay, double sustain) noexcept {
  const double k = kWithinOnePercent / decay;
  const double e = std::exp(-k * t);
  const double m = std::max(1.0e-12, sustain + (1.0 - sustain) * e);
  return 20.0 / std::log(10.0) * (-k * (1.0 - sustain) * e) / m;
}

/// Fits decayModelDb to the points.
///
/// @param t       seconds after the peak
/// @param db      the envelope there, in dB under its peak
/// @param fine    false for a quick, coarse fit
///
/// @param tracing  true when the peak lies before the points, behind the
///                 onset, so moving it costs nothing
/// @param lowestOffset  how far under the measured peak the fitted one may
///                 sit, in dB
DecayFit fitDecay(const std::vector<double> &t, const std::vector<double> &db,
                  bool fine, bool tracing = false,
                  double lowestOffset = kLowestOffsetDb) {
  DecayFit fit;

  if (t.size() < 3)
    return fit;

  // Spaced more closely at the start, where a fast decay happens.
  const size_t most = fine ? 200 : 80;
  std::vector<size_t> at;

  if (t.size() <= most) {
    for (size_t i = 0; i < t.size(); ++i)
      at.push_back(i);
  } else {
    for (size_t j = 0; j < most; ++j) {
      const double share = (double)j / (double)(most - 1);
      const auto i =
          (size_t)std::lround(share * share * (double)(t.size() - 1));

      if (at.empty() || i != at.back())
        at.push_back(i);
    }
  }

  std::vector<double> y(at.size());

  for (size_t j = 0; j < at.size(); ++j)
    y[j] = std::max(db[at[j]], kFitFloorDb);

  std::vector<double> fall(at.size()), model(at.size());
  double lastOffset = 0.0;
  double fallDecay = -1.0;

  // With the offset that suits it best, the mean of what is left, held to a
  // few decibels. The fall for a decay is kept, since the sustain is tried
  // many times over each one.
  const auto errorFor = [&](double decay, double sustain) {
    if (!exactly(decay, fallDecay)) {
      const double k = kWithinOnePercent / decay;

      for (size_t j = 0; j < at.size(); ++j)
        fall[j] = std::exp(-k * t[at[j]]);

      fallDecay = decay;
    }

    double sum = 0.0;

    for (size_t j = 0; j < at.size(); ++j) {
      model[j] =
          std::max(toDb(sustain + (1.0 - sustain) * fall[j]), kFitFloorDb);
      sum += y[j] - model[j];
    }

    const double offset =
        std::clamp(sum / (double)at.size(), lowestOffset, kHighestOffsetDb);
    double e = 0.0;

    for (size_t j = 0; j < at.size(); ++j) {
      const double d = y[j] - std::max(model[j] + offset, kFitFloorDb);
      e += d * d;
    }

    lastOffset = offset;

    // A small cost on moving the peak, so where the fall fits as well either
    // way, as a held level after a quick drop and a held level alone do, the
    // peak stays where it was measured.
    return e / (double)at.size() +
           (tracing ? 0.0 : kOffsetCost * offset * offset);
  };

  const auto sustainFor = [](double sustainDb) {
    return sustainDb <= kNothing ? 0.0 : std::pow(10.0, sustainDb / 20.0);
  };

  double bestError = std::numeric_limits<double>::max();
  double bestDecay = 0.6, bestSustainDb = 0.0;

  // Searched coarse to fine: the error changes smoothly with both, so each
  // finer grid only has to look around the best of the last.
  const auto search = [&](double decayFrom, double decayRatio, int decays,
                          double sustainFrom, double sustainStep, int sustains,
                          bool withNothing) {
    for (int i = 0; i < decays; ++i) {
      const double decay =
          std::clamp(decayFrom * std::pow(decayRatio, (double)i),
                     kShortestDecay, kLongestDecay);

      if (withNothing) {
        const double e = errorFor(decay, 0.0);

        if (e < bestError) {
          bestError = e;
          bestDecay = decay;
          bestSustainDb = kNothing;
        }
      }

      for (int j = 0; j < sustains; ++j) {
        const double sustainDb =
            std::min(0.0, sustainFrom + (double)j * sustainStep);

        if (sustainDb < kFitFloorDb)
          continue;

        const double e = errorFor(decay, sustainFor(sustainDb));

        if (e < bestError) {
          bestError = e;
          bestDecay = decay;
          bestSustainDb = sustainDb;
        }
      }
    }
  };

  // Forty decays from a millisecond to twenty seconds, and the sustain every
  // 4 dB from -80 dB, or nothing.
  const double ratio = std::pow(kLongestDecay / kShortestDecay, 1.0 / 39.0);
  search(kShortestDecay, ratio, 40, kFitFloorDb, 4.0, 21, true);

  if (fine) {
    const bool nothing = bestSustainDb <= kNothing;
    const double centre = nothing ? kFitFloorDb : bestSustainDb;

    // A tenth of a coarse step in the decay, half a decibel in the sustain,
    // then a hundredth and a tenth.
    search(bestDecay / ratio, std::pow(ratio, 0.1), 21, centre - 4.0, 0.5, 17,
           nothing);

    const double next = bestSustainDb <= kNothing ? kFitFloorDb : bestSustainDb;
    search(bestDecay / std::pow(ratio, 0.1), std::pow(ratio, 0.01), 21,
           next - 0.5, 0.1, 11, bestSustainDb <= kNothing);
  }

  fit.decay = std::clamp(bestDecay, kShortestDecay, kLongestDecay);
  fit.sustain = sustainFor(bestSustainDb);
  fit.error = errorFor(fit.decay, fit.sustain);
  fit.offsetDb = lastOffset;
  return fit;
}

/// The straight line in dB that runs from `startDb` at the first point and
/// fits the rest best, as a release does. Stops at the floor, which would
/// otherwise flatten it.
///
/// @returns the slope in dB a second, below zero for a fall
double fitReleaseSlope(const std::vector<double> &t,
                       const std::vector<double> &db, size_t from,
                       double startDb, double *error = nullptr) {
  double num = 0.0, den = 0.0;
  size_t last = from;

  for (size_t i = from; i < t.size(); ++i) {
    if (db[i] < kFitFloorDb + 6.0)
      break;

    const double dt = t[i] - t[from];
    num += (db[i] - startDb) * dt;
    den += dt * dt;
    last = i;
  }

  const double slope = den > 0.0 ? num / den : 0.0;

  if (error != nullptr) {
    double e = 0.0;

    for (size_t i = from; i <= last; ++i) {
      const double m = startDb + slope * (t[i] - t[from]);
      e += (m - db[i]) * (m - db[i]);
    }

    *error = e;
  }

  return slope;
}

/// Where the key was let go: the point after which the sound falls faster
/// than its decay explains and keeps falling.
///
/// @param t   seconds after the peak
/// @param db  the whole note's level there, in dB under its peak
/// @returns the index of the key-off, or -1 when the recording holds the
/// note to its end or lets it die away by itself.
int findKeyOff(const std::vector<double> &t, const std::vector<double> &db,
               double hop) {
  const auto n = (int)t.size();

  if (n < 40)
    return -1;

  const auto whole = fitDecay(t, db, false);

  // One envelope explains the lot.
  if (whole.error < 1.0)
    return -1;

  const int least1 = (int)std::ceil(0.02 / hop);
  const int least2 = (int)std::ceil(0.01 / hop);
  const int step = std::max(1, (n - least1 - least2) / 150);

  double bestError = std::numeric_limits<double>::max();
  int best = -1;
  double bestSlope = 0.0, bestModelSlope = 0.0, bestStart = 0.0;

  for (int j = least1; j < n - least2; j += step) {
    const std::vector<double> t1(t.begin(), t.begin() + j);
    const std::vector<double> d1(db.begin(), db.begin() + j);
    const auto before = fitDecay(t1, d1, false);
    const double start =
        decayModelDb(t[(size_t)j], before.decay, before.sustain);

    double releaseError = 0.0;
    const double slope =
        fitReleaseSlope(t, db, (size_t)j, start, &releaseError);

    const double total = (before.error * (double)j + releaseError) / (double)n;

    if (total < bestError) {
      bestError = total;
      best = j;
      bestSlope = slope;
      bestStart = start;
      bestModelSlope =
          decayModelSlope(t[(size_t)j], before.decay, before.sustain);
    }
  }

  if (best < 0)
    return -1;

  // How far it falls after it, before the floor.
  double lowest = bestStart;

  for (int i = best; i < n; ++i)
    lowest = std::min(lowest, db[(size_t)i]);

  const bool fitsBetter = bestError < 0.3 * whole.error;
  const bool fallsFaster =
      bestSlope < -20.0 && bestSlope < 3.0 * bestModelSlope;
  const bool fallsFar = lowest < bestStart - 20.0;

  return fitsBetter && fallsFaster && fallsFar ? best : -1;
}

/// Moves a key-off found by the fit to where the fall starts. The fit lays a
/// straight line over the release, and a release that drops to a floor in
/// a few milliseconds is a corner that line cannot follow, so the fit can
/// place it a few hundred milliseconds either side.
///
/// The fall starts at the last frame within kKeyOffReachSeconds of the
/// fitted key-off still within 6 dB of the level held just before it, when
/// the envelope comes 20 dB below that level within kKeyOffFallSeconds
/// after it. A level held more than 20 dB below the peak is the tail, not
/// the note. Otherwise the fitted key-off stands. A clack just before the
/// fall moves it back to where the clack starts.
///
/// @param total    the whole note's envelope, through the running median
/// @param peakAt   the frame the fit started from, the envelope's peak
/// @param fitted   the frame the fit placed the key-off at
int refineKeyOff(const std::vector<double> &total, int peakAt, int fitted,
                 double hop) {
  const auto frames = (int)total.size();
  const int reach = (int)std::lround(kKeyOffReachSeconds / hop);
  const int fall = (int)std::lround(kKeyOffFallSeconds / hop);
  const int heldLength = (int)std::lround(0.2 / hop);
  const double top = total[(size_t)peakAt];

  int best = -1;

  for (int f = std::max(peakAt + 1, fitted - reach);
       f <= std::min(frames - 2, fitted + reach); ++f) {
    // The level held over the 200 ms before this frame, as its median.
    const int from = std::max(peakAt, f - heldLength);
    std::vector<double> before(total.begin() + from, total.begin() + f);

    if (before.size() < 4)
      continue;

    const auto middle = before.begin() + (long)before.size() / 2;
    std::nth_element(before.begin(), middle, before.end());
    const double held = *middle;

    if (held < 0.1 * top || total[(size_t)f] < 0.5 * held)
      continue;

    const int last = std::min(frames - 1, f + fall);
    bool falls = false;

    for (int k = f + 1; k <= last && !falls; ++k)
      falls = total[(size_t)k] < 0.1 * held;

    if (falls)
      best = f;
  }

  const int found = best >= 0 ? best : fitted;

  // A key that clacks as it comes up, on a note that has died away by then,
  // jumps before it falls, and the fall is the end of the clack. The key-off
  // is where it jumps: the first frame within reach before the fall that
  // stands 10 dB over the median of the 50 ms before it, 10 ms back.
  const int gap = (int)std::lround(0.01 / hop);
  const int span = (int)std::lround(0.05 / hop);
  std::vector<double> before;

  for (int f = std::max(peakAt + gap + span, found - reach); f < found; ++f) {
    before.assign(total.begin() + (f - gap - span), total.begin() + (f - gap));
    const auto middle = before.begin() + (long)before.size() / 2;
    std::nth_element(before.begin(), middle, before.end());

    if (*middle > 0.0 && total[(size_t)f] >= kClackJump * *middle)
      return f;
  }

  return found;
}

/// A key that is let go after the note has died away has no fall to find,
/// only the sound of the key, such as a damper landing on a reed. The
/// key-off is then where that sound starts: the first frame from `from` on
/// that stands kClackJump over the median of the 50 ms before it, 10 ms
/// back, and comes within 60 dB of the note's peak.
///
/// @returns the frame, or -1 when there is none
int findLateKeyOff(const std::vector<double> &total, size_t from, double hop) {
  const auto peak = *std::max_element(total.begin(), total.end());
  const auto gap = (size_t)std::lround(0.01 / hop);
  const auto span = (size_t)std::lround(0.05 / hop);
  const double floor = peak * std::pow(10.0, -80.0 / 20.0);
  std::vector<double> before;

  for (size_t f = std::max(from, gap + span); f < total.size(); ++f) {
    if (total[f] < peak * std::pow(10.0, -60.0 / 20.0))
      continue;

    before.assign(total.begin() + (long)(f - gap - span),
                  total.begin() + (long)(f - gap));
    const auto middle = before.begin() + (long)before.size() / 2;
    std::nth_element(before.begin(), middle, before.end());

    if (total[f] >= kClackJump * std::max(*middle, floor))
      return (int)f;
  }

  return -1;
}

/// The times an envelope rising to `peak` crosses a share of it, searched
/// back from the peak, interpolated between frames.
///
/// @returns seconds, or -1 when it starts above that share
double crossingBefore(const std::vector<double> &env, size_t peakAt,
                      double level, double hop) {
  for (size_t k = peakAt; k > 0; --k) {
    if (env[k - 1] < level) {
      const double a = env[k - 1], b = env[k];
      const double share = b > a ? (level - a) / (b - a) : 0.0;
      return ((double)(k - 1) + share) * hop;
    }
  }

  return -1.0;
}

/// The time an envelope first crosses `level` going up between `from`
/// seconds and `peakAt`, interpolated between frames.
///
/// @returns seconds, or -1 when it stays below `level`
double crossingAfter(const std::vector<double> &env, double from, size_t peakAt,
                     double level, double hop) {
  const size_t last = std::min(peakAt, env.size() - 1);

  for (auto k = std::max<size_t>(1, (size_t)std::ceil(from / hop)); k <= last;
       ++k) {
    if (env[k] >= level) {
      const double a = env[k - 1], b = env[k];
      const double share = b > a ? (level - a) / (b - a) : 0.0;
      return ((double)(k - 1) + share) * hop;
    }
  }

  return -1.0;
}

/// A linear ramp from nought to one over `attack`, starting at nought, as a
/// centred Hann window `window` long reads it, at `t`. With `power`, the
/// window reads its square and the root of that is returned.
double smoothedRamp(double t, double attack, double window,
                    bool power = false) noexcept {
  const auto ramp = [attack, power](double u) {
    const double share = std::clamp(u / attack, 0.0, 1.0);
    return power ? share * share : share;
  };

  // Midpoint sums of the ramp under the window, which is smooth enough that
  // forty-eight slices are exact to far below what is measured.
  constexpr int slices = 48;
  const double width = window / (double)slices;
  double sum = 0.0;

  for (int i = 0; i < slices; ++i) {
    const double u = -0.5 * window + ((double)i + 0.5) * width;
    const double weight = (1.0 + std::cos(kTwoPi * u / window)) / window;
    sum += ramp(t - u) * weight * width;
  }

  return power ? std::sqrt(sum) : sum;
}

/// When smoothedRamp first reaches `level`.
double smoothedCrossing(double level, double attack, double window,
                        bool power = false) noexcept {
  double lo = -0.5 * window, hi = attack + 0.5 * window;

  for (int i = 0; i < 30; ++i) {
    const double mid = 0.5 * (lo + hi);
    (smoothedRamp(mid, attack, window, power) < level ? lo : hi) = mid;
  }

  return 0.5 * (lo + hi);
}

/// The linear attack whose 10% to 90% rise, read through a centred Hann
/// window `window` long, takes `rise` seconds. The window turns even an instant
/// attack into a ramp of its own length, so a rise shorter than the
/// shortest that leaves is the shortest attack. With `power`, the window
/// reads the square of the level, see smoothedRamp.
double attackFromRise(double rise, double window, bool power = false) noexcept {
  const auto riseOf = [window, power](double attack) {
    return smoothedCrossing(0.9, attack, window, power) -
           smoothedCrossing(0.1, attack, window, power);
  };

  double lo = (double)kShortestAttack, hi = (double)kMaxAttackSeconds;

  if (rise <= riseOf(lo))
    return lo;

  if (rise >= riseOf(hi))
    return hi;

  // Bisected in octaves, since the attacks span fifteen of them, to a
  // hundredth of a percent.
  for (int i = 0; i < 24; ++i) {
    const double mid = std::sqrt(lo * hi);
    (riseOf(mid) < rise ? lo : hi) = mid;
  }

  return std::sqrt(lo * hi);
}

/// The longest attack whose 10% to 90% rise through a centred Hann window
/// `window` long comes within kHiddenShare of an instant attack's. The window
/// reads any attack up to it as the shortest.
double hiddenAttack(double window) noexcept {
  const double instant =
      smoothedCrossing(0.9, (double)kShortestAttack, window) -
      smoothedCrossing(0.1, (double)kShortestAttack, window);
  return attackFromRise((1.0 + kHiddenShare) * instant, window);
}

/// The rise of the whole note, see kHiddenShare.
struct NoteRise {
  double attack = 0.0; ///< seconds, nought when it could not be read
  double start = 0.0;  ///< seconds into the recording
  double window = 0.0; ///< the length of the window that read it, in seconds
};

/// Reads the rise of the whole note from its power through a centred Hann
/// window two periods of `keyHz` long, whose nulls fall on every partial of
/// the key, so their beating leaves no ripple. It rises from `onsetSeconds`
/// to the first frame near the highest level in the kNoteRiseSearchSeconds
/// after it, and the attack and start are read from the rise to half of
/// that as Measured::jumpAttack is.
NoteRise readNoteRise(const std::vector<float> &x, double sampleRate,
                      double keyHz, double onsetSeconds) {
  NoteRise rise;
  const int n = (int)x.size();
  const int length =
      std::max(8, (int)std::lround(2.0 * sampleRate / std::max(1.0, keyHz)));
  const int hop = std::max(1, (int)std::lround(kHopSeconds * sampleRate));
  const double hopSeconds = (double)hop / sampleRate;
  const int onset = (int)std::lround(onsetSeconds * sampleRate);
  const int from = std::max(0, onset - length);
  const int to = std::min(
      n, onset + (int)std::lround(kNoteRiseSearchSeconds * sampleRate));

  if (to <= onset)
    return rise;

  rise.window = (double)length / sampleRate;
  std::vector<double> window((size_t)length);
  double weights = 0.0;

  for (int i = 0; i < length; ++i) {
    window[(size_t)i] =
        0.5 - 0.5 * std::cos(kTwoPi * ((double)i + 0.5) / (double)length);
    weights += window[(size_t)i];
  }

  std::vector<double> env;

  for (int centre = from; centre < to; centre += hop) {
    double power = 0.0;

    for (int i = 0; i < length; ++i) {
      const int at = centre - length / 2 + i;

      if (at >= 0 && at < n)
        power +=
            window[(size_t)i] * (double)x[(size_t)at] * (double)x[(size_t)at];
    }

    env.push_back(std::sqrt(power / weights));
  }

  const auto onsetFrame = (size_t)((onset - from) / hop);

  if (onsetFrame >= env.size())
    return rise;

  const double top =
      *std::max_element(env.begin() + (long)onsetFrame, env.end());
  size_t peakAt = onsetFrame;

  while (peakAt + 1 < env.size() && env[peakAt] < 0.97 * top)
    ++peakAt;

  const double level = env[peakAt];
  const double t10 = crossingBefore(env, peakAt, 0.1 * level, hopSeconds);
  const double t50 = crossingBefore(env, peakAt, 0.5 * level, hopSeconds);
  const double t90 = crossingBefore(env, peakAt, 0.9 * level, hopSeconds);

  if (level <= 0.0 || t10 < 0.0 || t50 < 0.0 || t90 < 0.0)
    return rise;

  rise.attack =
      attackFromRise(std::min(t90 - t10, 2.0 * (t50 - t10)), rise.window, true);
  rise.start = (double)from / sampleRate + t50 - 0.5 * rise.attack;
  return rise;
}

/// What a channel's envelope measured, before the times are put against the
/// start of the note.
struct Measured {
  /// The level the envelope peaks at, from the fit rather than the highest
  /// frame.
  double level = 0.0;
  double rampStart = 0.0; ///< seconds into the recording
  double attack = kShortestAttack;
  /// The attack and start read from the rise to half the peak alone, as if
  /// the rest of the rise took as long again.
  double jumpAttack = kShortestAttack;
  double jumpStart = 0.0;
  /// Whether the rise ripples, see kRippleRiseSeconds, and then the attack
  /// and start read from where the level first comes up through each share.
  /// The channel takes them when that attack is the shorter one. The noise
  /// is still read from where the attack read back from the peak ends, once
  /// the ripple has settled.
  bool ripples = false;
  double firstAttack = kShortestAttack;
  double firstStart = 0.0;
  DecayFit decay{};
  double release = 0.4;
  bool hasRelease = false;
  /// A sound at the key-off within the partial's own band, such as a damper
  /// meeting a string, as the level the key-off swells to, a share of
  /// `level`, and the seconds it takes. Zero when there is none.
  double offLevel = 0.0;
  double swell = 0.005;
  /// The seconds from where the envelope first reaches a tenth of its peak
  /// to the peak.
  double rise = 0.0;

  /// The level the envelope model gives at `t` seconds into the recording,
  /// up to the end of the decay. The key-off is left out.
  double levelAt(double t) const noexcept {
    const double since = t - rampStart;

    if (since <= 0.0)
      return 0.0;

    if (since < attack)
      return level * since / attack;

    const double k = kWithinOnePercent / decay.decay;
    return level * (decay.sustain +
                    (1.0 - decay.sustain) * std::exp(-k * (since - attack)));
  }
};

/// How far a centred Hann window `window` long brings down the peak of an
/// envelope that rises linearly over `attack` to one, then decays to
/// `sustain`, as a share of that peak. A fast fall loses most.
double roundedPeak(double attack, double decay, double sustain,
                   double window) noexcept {
  const double k = kWithinOnePercent / decay;
  const auto model = [&](double u) {
    if (u <= 0.0)
      return 0.0;

    if (u < attack)
      return u / attack;

    return sustain + (1.0 - sustain) * std::exp(-k * (u - attack));
  };

  constexpr int slices = 64;
  const double width = window / (double)slices;
  double best = 0.0;

  // Where the window sits over the peak, from its centre at the end of the
  // attack to half a window either side.
  for (int i = 0; i <= 40; ++i) {
    const double centre = attack + window * ((double)i / 40.0 - 0.5);
    double sum = 0.0;

    for (int j = 0; j < slices; ++j) {
      const double v = -0.5 * window + ((double)j + 0.5) * width;
      sum += model(centre - v) * (1.0 + std::cos(kTwoPi * v / window)) /
             window * width;
    }

    best = std::max(best, sum);
  }

  return std::clamp(best, 0.05, 1.0);
}

/// Where an envelope's own fall starts before `end`, the key-off or the end
/// of the recording, or `end` when it holds until then: the latest frame at
/// least 200 ms after `peakAt` and within kOwnFallReachSeconds of `end` that
/// stands within 6 dB of the median of the 200 ms before it, which holds
/// within 6 dB from its first half to its second and is at least a tenth of
/// `top`,
/// after which the envelope falls 20 dB under that median within
/// kOwnFallSeconds and stays there until `end`.
size_t ownFall(const std::vector<double> &env, size_t peakAt, size_t end,
               double top, double hop) {
  const auto reach = (size_t)std::lround(kOwnFallReachSeconds / hop);
  const auto fall = (size_t)std::lround(kOwnFallSeconds / hop);
  const auto heldLength = (size_t)std::lround(0.2 / hop);
  const size_t from =
      std::max(peakAt + heldLength, end > reach ? end - reach : 0);

  if (heldLength < 4)
    return end;

  const auto medianOf = [&](size_t a, size_t b) {
    std::vector<double> v(env.begin() + (long)a, env.begin() + (long)b);
    const auto middle = v.begin() + (long)v.size() / 2;
    std::nth_element(v.begin(), middle, v.end());
    return *middle;
  };

  for (size_t f = end; f-- > from;) {
    const size_t heldFrom = f - heldLength;
    const size_t half = heldFrom + heldLength / 2;
    const double held = medianOf(heldFrom, f);

    if (held < 0.1 * top || env[f] < 0.5 * held ||
        medianOf(heldFrom, half) > 2.0 * medianOf(half, f))
      continue;

    // Down 20 dB within kOwnFallSeconds, and never back up until the end.
    size_t down = f + 1;

    while (down < std::min(end, f + 1 + fall) && env[down] >= 0.1 * held)
      ++down;

    if (down >= std::min(end, f + 1 + fall))
      continue;

    bool stays = true;

    for (size_t k = down; k < end && stays; ++k)
      stays = env[k] < 0.316 * held;

    if (stays)
      return f;
  }

  return end;
}

/// The times the attack crosses a tenth, a half and nine tenths of `level`,
/// and the attack and start they give.
void readAttack(const std::vector<double> &env, size_t peakAt, double level,
                double hop, double smoothing, double startFallback,
                Measured &m) {
  // The attack is linear, so its middle sits halfway up, and a centred window
  // spreads it evenly about that middle.
  const double t10 = crossingBefore(env, peakAt, 0.1 * level, hop);
  const double t50 = crossingBefore(env, peakAt, 0.5 * level, hop);
  const double t90 = crossingBefore(env, peakAt, 0.9 * level, hop);

  if (t10 >= 0.0) {
    const double first50 = crossingAfter(env, t10, peakAt, 0.5 * level, hop);
    const double first90 = crossingAfter(env, t10, peakAt, 0.9 * level, hop);

    if (first50 >= 0.0 && first90 >= 0.0 &&
        (first50 < t50 - hop || first90 < t90 - hop) &&
        first90 - t10 <= kRippleRiseSeconds) {
      m.ripples = true;
      m.firstAttack = attackFromRise(
          std::min(first90 - t10, 2.0 * (first50 - t10)), smoothing);
      m.firstStart = std::max(0.0, first50 - 0.5 * m.firstAttack);
    }
  }

  if (t10 >= 0.0 && t50 >= 0.0 && t90 >= 0.0) {
    m.attack = attackFromRise(t90 - t10, smoothing);
    m.rampStart = std::max(0.0, t50 - 0.5 * m.attack);
    m.jumpAttack =
        attackFromRise(std::min(t90 - t10, 2.0 * (t50 - t10)), smoothing);
    m.jumpStart = std::max(0.0, t50 - 0.5 * m.jumpAttack);
  } else {
    m.attack = kShortestAttack;
    m.rampStart = startFallback;
    m.jumpAttack = m.attack;
    m.jumpStart = m.rampStart;
  }
}

/// The mean square miss of a decay fit over the points from `from` on that
/// stand above `floorDb`, in decibels.
double missFrom(const std::vector<double> &t, const std::vector<double> &db,
                size_t from, const DecayFit &fit, double floorDb) {
  double sum = 0.0, count = 0.0;

  for (size_t i = from; i < t.size(); ++i)
    if (db[i] >= floorDb) {
      const double d =
          db[i] - (decayModelDb(t[i], fit.decay, fit.sustain) + fit.offsetDb);
      sum += d * d;
      count += 1.0;
    }

  return sum / std::max(1.0, count);
}

/// A short spike at the strike over a slower ring, as a struck tine or bar
/// makes on its upper partials: the fit of the ring alone from one of
/// kRingSkips past the peak, traced back to the peak's time. A skip counts
/// when it leaves at least kLeastRingSeconds, its ring misses the ring's top
/// kRingJudgeDb by at most kRingGain of what the fit of the whole does there,
/// and either lasts at least kRingLonger times the decay of the whole or
/// misses by at most kRingCleanShare, and sits at least kLeastSpikeDb under the
/// peak, with the spike that far over it on average. The first skip that
/// counts is taken, and a later one in its place only when it misses by at
/// most kRingMoveShare of that, since an early skip can still hold the spike
/// as the window smears it. The decay is 0 when none counts. One decay cannot
/// follow both, and the fit of the whole follows the spike and loses the ring,
/// which carries the partial's sound. The spike is left to the thump. Looked
/// for only when the whole's sustain is under kRingWholeSustainDb, since a
/// higher one already holds the ring.
DecayFit ringUnder(const std::vector<double> &t, const std::vector<double> &db,
                   const DecayFit &whole) {
  DecayFit best;
  best.decay = 0.0;
  double bestShare = 0.0;

  for (const double skip : kRingSkips) {
    size_t from = 0;

    while (from < t.size() && t[from] - t.front() < skip)
      ++from;

    if (from < 4 || t.size() - from < 16 ||
        t.back() - t[from] < kLeastRingSeconds)
      continue;

    const std::vector<double> tr(t.begin() + (long)from, t.end());
    const std::vector<double> dr(db.begin() + (long)from, db.end());
    const auto ring = fitDecay(tr, dr, true, true, kLowestRingOffsetDb);

    // Judged over the ring's top kRingJudgeDb, since below that a recording
    // soon meets its own floor.
    const double floorDb = ring.offsetDb - kRingJudgeDb;
    const double share = missFrom(t, db, from, ring, floorDb) /
                         std::max(1e-9, missFrom(t, db, from, whole, floorDb));

    if (ring.offsetDb > -kLeastSpikeDb || share > kRingGain ||
        (ring.decay < kRingLonger * whole.decay && share > kRingCleanShare) ||
        (best.decay > 0.0 && share > kRingMoveShare * bestShare))
      continue;

    double above = 0.0;

    for (size_t i = 0; i < from; ++i)
      above += db[i] -
               (decayModelDb(t[i], ring.decay, ring.sustain) + ring.offsetDb);

    if (above / (double)from >= kLeastSpikeDb) {
      best = ring;
      bestShare = share;
    }
  }

  return best;
}

/// Reads one envelope: its peak, the linear attack that reaches it, the
/// decay and sustain after it and, given a key-off, the release.
///
/// The decay is fitted from where the window that made the envelope reads it
/// cleanly, half a window after the attack ends, or from `fitFrom` when that
/// is later, with time counted from the end of the attack. The level is the
/// fit's at the end of the attack, so a peak the window has rounded off, or
/// one hidden behind the onset, is read back from the fall after it.
///
/// @param smoothing      the length of the window that made the envelope, in
///                       seconds, which spreads a fast attack by as much
/// @param fitFrom        seconds into the recording before which the
///                       envelope is not to be trusted
/// @param startFallback  where the attack starts when it cannot be read
/// @param traceBack      true to take the level from the fall traced back to
///                       the end of the attack, for a peak the onset hides.
///                       Otherwise it is the measured peak over what the
///                       window takes off an envelope of the fitted shape,
///                       which leaves the onset's timing out of it.
Measured measureOnce(const std::vector<double> &env, double hop,
                     double smoothing, int keyOffFrame, double fitFrom,
                     double startFallback, bool traceBack) {
  Measured m;

  if (env.empty())
    return m;

  const size_t end = keyOffFrame >= 0 ? (size_t)keyOffFrame : env.size();

  // The peak is looked for up to a window and 10 ms before the key-off, so a
  // click at the key-off, which the window spreads back by half its length
  // and which may come a little before the key-off is found, is left out.
  const auto reach = (size_t)std::lround((smoothing + 0.01) / hop);
  const size_t searchEnd =
      keyOffFrame >= 0 && end > reach + 1 ? end - reach : end;
  const size_t searched = std::max<size_t>(1, searchEnd);
  const auto top = std::max_element(env.begin(), env.begin() + (long)searched);

  if (*top <= 0.0)
    return m;

  // The attack ends where the envelope first comes near its peak, or near
  // the level it holds for most of the note when that is lower. A held sound
  // whose tone moves, by a pulse width sweep or a slow beat, reaches its
  // loudest seconds in, and that is not where its attack ends. The peak is
  // then the highest point within a window and 50 ms of where the envelope
  // crosses that mark.
  std::vector<double> rest;

  for (size_t k = 0; k < searched; ++k)
    if (env[k] >= 0.1 * *top)
      rest.push_back(env[k]);

  std::nth_element(rest.begin(), rest.begin() + (long)(rest.size() / 2),
                   rest.end());
  const double mark = std::min(0.97 * *top, 0.9 * rest[rest.size() / 2]);

  size_t reached = (size_t)(top - env.begin());

  for (size_t k = 0; k < reached; ++k)
    if (env[k] >= mark) {
      reached = k;
      break;
    }

  const size_t riseEnd =
      std::min(searched,
               reached + 1 +
                   (size_t)std::lround((smoothing + kRiseSearchSeconds) / hop));
  const auto riseTop = std::max_element(env.begin() + (long)reached,
                                        env.begin() + (long)riseEnd);
  const double peak = *riseTop;

  // The first frame near that peak, so a held level with a little ripple on
  // it counts from where it arrived.
  size_t peakAt = (size_t)(riseTop - env.begin());

  for (size_t k = 0; k <= peakAt; ++k)
    if (env[k] >= 0.97 * peak) {
      peakAt = k;
      break;
    }

  readAttack(env, peakAt, peak, hop, smoothing, startFallback, m);

  for (size_t k = 0; k <= peakAt; ++k)
    if (env[k] >= 0.1 * peak) {
      m.rise = (double)(peakAt - k) * hop;
      break;
    }

  // Traced back, time runs from the end of the attack, and the fall is read
  // from half a window on, where the window reads it cleanly. Otherwise it
  // runs from the measured peak.
  const double origin =
      traceBack ? m.rampStart + m.attack : (double)peakAt * hop;
  const auto first = std::max(
      peakAt,
      (size_t)std::ceil(
          std::max(traceBack ? origin + 0.5 * smoothing : origin, fitFrom) /
          hop));

  const size_t fitEnd = ownFall(env, peakAt, end, peak, hop);
  DecayFit ringing;
  ringing.decay = 0.0;

  if (fitEnd > first + 3) {
    std::vector<double> t, db;

    for (size_t k = first; k < fitEnd; ++k) {
      t.push_back(std::max(0.0, (double)k * hop - origin));
      db.push_back(toDb(env[k] / peak));
    }

    if (t.back() - t.front() >= 0.02)
      m.decay = fitDecay(t, db, true, traceBack);

    if (!traceBack && toDb(m.decay.sustain) < kRingWholeSustainDb)
      ringing = ringUnder(t, db, m.decay);

    // A level within a decibel of the peak is a held one, with the ripple a
    // little noise or a neighbour leaves on it.
    if (m.decay.sustain >= std::pow(10.0, -1.0 / 20.0)) {
      m.decay.sustain = 1.0;
      m.decay.decay = 0.6;
    }
  }

  if (ringing.decay > 0.0)
    m.decay = ringing;

  // A struck or plucked partial gets its energy at the strike, so when it
  // jumps halfway up and then creeps to its peak, the creep is its
  // neighbours beating on it or the window, and the jump is its attack. The
  // decay then starts that much sooner, so the jump is only taken when that
  // costs the peak at most kJumpCostDb. A body that holds before it falls,
  // such as a drum's, keeps the slower rise that holds it up.
  if (!traceBack && m.jumpAttack < m.attack &&
      toDb(m.decay.sustain) < kStruckSustainDb &&
      -decayModelDb(m.attack - m.jumpAttack, m.decay.decay, m.decay.sustain) <=
          kJumpCostDb) {
    m.attack = m.jumpAttack;
    m.rampStart = m.jumpStart;
  }

  m.level = traceBack || ringing.decay > 0.0
                ? peak * std::pow(10.0, m.decay.offsetDb / 20.0)
                : peak / roundedPeak(m.attack, m.decay.decay, m.decay.sustain,
                                     smoothing);

  if (keyOffFrame >= 0 && (size_t)keyOffFrame + 3 < env.size()) {
    // A jump of kClackJump within kKeyOffSoundSeconds of the key-off, over
    // the median of the 50 ms that end half a window before it, which the
    // window has not yet spread the jump back to, is the key-off stage
    // swelling to it, when it reaches kLeastPartialSwell of the peak. The
    // release then runs from its top. Whether the jump has the note's pitch
    // is decided over every partial, by the caller.
    const auto k0 = (size_t)keyOffFrame;
    const auto halfWindow = (size_t)std::lround(0.5 * smoothing / hop);
    const size_t beforeEnd = k0 > halfWindow ? k0 - halfWindow : 0;
    const size_t beforeStart =
        beforeEnd - std::min(beforeEnd, (size_t)std::lround(0.05 / hop));
    std::vector<double> held(env.begin() + (long)beforeStart,
                             env.begin() + (long)beforeEnd + 1);
    std::nth_element(held.begin(), held.begin() + (long)held.size() / 2,
                     held.end());
    const double before = held[held.size() / 2];
    const size_t soundEnd = std::min(
        env.size(),
        k0 + 1 + (size_t)std::lround((kKeyOffSoundSeconds + smoothing) / hop));
    const auto jumpTop =
        std::max_element(env.begin() + (long)k0, env.begin() + (long)soundEnd);
    // The release from the key-off, and again from the top of a jump.
    const auto releaseFrom = [&](size_t from, double &release, bool &found) {
      std::vector<double> t, db;

      for (size_t k = from; k < env.size(); ++k) {
        t.push_back((double)(k - from) * hop);
        db.push_back(toDb(env[k] / m.level));
      }

      const double slope = fitReleaseSlope(t, db, 0, db.front());

      if (slope < 0.0) {
        release =
            std::clamp(-kTimeDecibels / slope, kShortestDecay, kLongestDecay);
        found = true;
      }
    };

    releaseFrom(k0, m.release, m.hasRelease);

    if (*jumpTop > kClackJump * before &&
        *jumpTop >= kLeastPartialSwell * m.level) {
      const auto jumpAt = (size_t)(jumpTop - env.begin());
      m.offLevel = std::min(1.0, *jumpTop / m.level);
      m.swell = std::max(0.001, (double)(jumpAt - k0) * hop);
      releaseFrom(jumpAt, m.release, m.hasRelease);
    }
  }

  return m;
}

/// The highest value within `half` entries either way of each entry.
std::vector<double> runningMax(const std::vector<double> &v, size_t half) {
  std::vector<double> out(v.size());
  std::deque<size_t> window;
  size_t next = 0;

  for (size_t k = 0; k < v.size(); ++k) {
    const size_t to = std::min(v.size(), k + half + 1);

    for (; next < to; ++next) {
      while (!window.empty() && v[window.back()] <= v[next])
        window.pop_back();

      window.push_back(next);
    }

    while (window.front() + half < k)
      window.pop_front();

    out[k] = v[window.front()];
  }

  return out;
}

/// The envelope's power through a running mean `half` frames each way, as
/// an amplitude.
std::vector<double> smoothPower(const std::vector<double> &env, size_t half) {
  std::vector<double> sums(env.size() + 1, 0.0), out(env.size());

  for (size_t k = 0; k < env.size(); ++k)
    sums[k + 1] = sums[k] + env[k] * env[k];

  for (size_t k = 0; k < env.size(); ++k) {
    const size_t from = k > half ? k - half : 0;
    const size_t to = std::min(env.size(), k + half + 1);
    out[k] = std::sqrt((sums[to] - sums[from]) / (double)(to - from));
  }

  return out;
}

/// A click at the strike, as a mallet or hammer makes across the whole
/// spectrum, which a partial's window reads for about its own length: a peak
/// within kThumpPeakSeconds of where the partial first comes within 40 dB of
/// its loudest, standing at least kLeastClickSpikeDb over everything the
/// partial does from one window after it. It is held down to that level, so
/// the partial is read from what rings on and the click is left to the
/// thump. A partial that hardly rings reads the click as its peak otherwise,
/// and sounds as loud as the click for as long as its decay.
void holdClick(std::vector<double> &env, double hop, double window) {
  if (env.empty() || hop <= 0.0)
    return;

  const double top = *std::max_element(env.begin(), env.end());

  if (top <= 0.0)
    return;

  size_t start = 0;

  while (start < env.size() && env[start] < 0.01 * top)
    ++start;

  const size_t searchEnd = std::min(
      env.size(), start + 1 + (size_t)std::lround(kThumpPeakSeconds / hop));
  const auto peakAt = (size_t)(std::max_element(env.begin() + (long)start,
                                                env.begin() + (long)searchEnd) -
                               env.begin());
  const size_t afterFrom = peakAt + (size_t)std::lround(window / hop);

  if (afterFrom >= env.size())
    return;

  const double after =
      *std::max_element(env.begin() + (long)afterFrom, env.end());

  if (after <= 0.0 || toDb(env[peakAt] / after) < kLeastClickSpikeDb)
    return;

  for (size_t k = start; k < afterFrom; ++k)
    env[k] = std::min(env[k], after);
}

/// A click at the onset of a held partial, such as a key going down before a
/// reed speaks: a peak within kThumpPeakSeconds of where the partial first
/// comes within 40 dB of its loudest, then a dip within kClickDipSeconds of
/// that start at least kClickDipDb under both the peak and what the partial
/// holds, the median from the dip to the key-off, and the partial then
/// holding within kHeldWithinDb of its loudest after the dip. Neither the
/// peak nor the dip may sit on the last frame searched, where the partial is
/// still on its way, and a window longer than kThumpPeakSeconds cannot show
/// the dip, so such a partial is left as it is.
///
/// The click is held down to the dip, so the partial's attack is read from
/// where it grows in and the click is left to the noise burst. A partial
/// that decays, such as a struck string's, keeps its peak, since the dips of
/// a beat between strings are not a click.
void holdClickBeforeRise(std::vector<double> &env, double hop, double window,
                         int keyOffFrame) {
  if (env.empty() || hop <= 0.0 || window > kThumpPeakSeconds)
    return;

  const double top = *std::max_element(env.begin(), env.end());

  if (top <= 0.0)
    return;

  size_t start = 0;

  while (start < env.size() && env[start] < 0.01 * top)
    ++start;

  // Read through a running mean one window long, so the narrow notches a
  // click leaves as it beats with the partial do not count as the dip.
  const auto sm = smoothPower(env, (size_t)std::lround(0.5 * window / hop));
  const size_t end =
      keyOffFrame > 0 ? std::min(env.size(), (size_t)keyOffFrame) : env.size();
  const size_t searchEnd =
      std::min(end, start + 1 + (size_t)std::lround(kThumpPeakSeconds / hop));

  if (searchEnd <= start)
    return;

  const auto peakAt = (size_t)(std::max_element(sm.begin() + (long)start,
                                                sm.begin() + (long)searchEnd) -
                               sm.begin());
  const size_t laterFrom = peakAt + (size_t)std::lround(window / hop);

  if (peakAt + 1 >= searchEnd || laterFrom >= end)
    return;

  const auto laterTopAt =
      (size_t)(std::max_element(sm.begin() + (long)laterFrom,
                                sm.begin() + (long)end) -
               sm.begin());
  const size_t dipEnd = std::min(
      laterTopAt + 1, start + 1 + (size_t)std::lround(kClickDipSeconds / hop));

  if (dipEnd <= peakAt + 1)
    return;

  const auto dipAt = (size_t)(std::min_element(sm.begin() + (long)peakAt,
                                               sm.begin() + (long)dipEnd) -
                              sm.begin());
  const double dip = sm[dipAt];

  if (dipAt + 1 >= dipEnd)
    return;

  std::vector<double> held(sm.begin() + (long)dipAt, sm.begin() + (long)end);
  const auto middle = held.begin() + (long)held.size() / 2;
  std::nth_element(held.begin(), middle, held.end());
  const double heldLevel = *middle;
  const double laterTop =
      *std::max_element(sm.begin() + (long)dipAt, sm.begin() + (long)end);

  if (toDb(sm[peakAt] / std::max(dip, 1.0e-30)) < kClickDipDb ||
      toDb(heldLevel / std::max(dip, 1.0e-30)) < kClickDipDb ||
      toDb(laterTop / std::max(heldLevel, 1.0e-30)) > kHeldWithinDb)
    return;

  for (size_t k = start; k < dipAt; ++k)
    env[k] = std::min(env[k], dip);
}

/// measureOnce, with a slow rise read again through smoothPower: the level,
/// attack and decay from there, the key-off from the envelope as it is.
Measured measure(const std::vector<double> &env, double hop, double smoothing,
                 int keyOffFrame, double fitFrom = 0.0,
                 double startFallback = 0.0, bool traceBack = false) {
  auto m = measureOnce(env, hop, smoothing, keyOffFrame, fitFrom, startFallback,
                       traceBack);

  if (m.rise <= kSlowRiseSeconds || m.level <= 0.0)
    return m;

  // A running mean W long spreads an edge as much as a Hann window about
  // 1.6 W long does, so the two windows add as that.
  const auto half = (size_t)std::lround(0.25 * m.rise / hop);
  const double box = (double)(2 * half + 1) * hop;
  const auto smooth =
      measureOnce(smoothPower(env, half), hop,
                  std::sqrt(smoothing * smoothing + 2.55 * box * box),
                  keyOffFrame, fitFrom, startFallback, traceBack);

  if (smooth.level <= 0.0)
    return m;

  // The reading whose attack runs closer to the envelope in decibels, from
  // where either starts to a rise after where either ends. A beat that
  // peaks after the attack has ended reads as a longer attack through the
  // mean, and is left out this way. The raw reading's attack is the one its
  // channel takes, from the first crossings when the rise ripples.
  auto raw = m;

  if (m.ripples && m.firstAttack < m.attack) {
    raw.rampStart = m.firstStart;
    raw.attack = m.firstAttack;
  }

  const double from = std::min(raw.rampStart, smooth.rampStart);
  const double to =
      std::max(raw.rampStart + raw.attack, smooth.rampStart + smooth.attack) +
      m.rise;
  const double floor = 0.01 * std::max(m.level, smooth.level);
  double rawMiss = 0.0, smoothMiss = 0.0;

  for (auto k = (size_t)std::max(0.0, std::floor(from / hop));
       k < env.size() && (double)k * hop <= to; ++k) {
    const double t = (double)k * hop;
    const double at = toDb(std::max(env[k], floor));
    rawMiss += std::pow(at - toDb(std::max(raw.levelAt(t), floor)), 2.0);
    smoothMiss += std::pow(at - toDb(std::max(smooth.levelAt(t), floor)), 2.0);
  }

  if (smoothMiss >= rawMiss)
    return m;

  // The mean has taken the ripple out, so the rise is slow for real.
  m.ripples = false;
  m.offLevel = std::min(1.0, m.offLevel * m.level / smooth.level);
  m.level = smooth.level;
  m.rampStart = smooth.rampStart;
  m.attack = smooth.attack;
  m.decay = smooth.decay;
  m.rise = smooth.rise;
  return m;
}

/// The noise channel's two mixes for a colour. See Voice::renderNoise.
void colourMixes(double colour, double &low, double &high) noexcept {
  low = colour < 0.5 ? 1.0 : 1.0 - (colour - 0.5) * 2.0;
  high = colour < 0.5 ? colour * 2.0 : 1.0;
}

/// The one-pole lowpass the noise channel splits its colour with, at `hz`.
Complex noiseLowpass(double hz, double sampleRate) noexcept {
  const double a = 1.0 - std::exp(-kTwoPi * kNoiseTiltHz / sampleRate);
  const double w = kTwoPi * hz / sampleRate;
  return a / (1.0 - (1.0 - a) * Complex(std::cos(w), -std::sin(w)));
}

/// The power the noise channel puts out at full level where its lowpass is
/// `lowpass`, as a share of the power of each sample: uniform noise, -1 to 1,
/// so a third, tilted by COLOUR between the two halves of the split.
double noisePower(Complex lowpass, double colour) noexcept {
  double low = 0.0, high = 0.0;
  colourMixes(colour, low, high);

  return std::norm(low * lowpass + high * (1.0 - lowpass)) / 3.0;
}

/// The noise channel's RMS at full level for a colour, across the band.
double noiseRms(double colour, double sampleRate) noexcept {
  constexpr int points = 2048;
  double sum = 0.0;

  for (int k = 0; k < points; ++k)
    sum += noisePower(
        noiseLowpass(((double)k + 0.5) / (double)points * 0.5 * sampleRate,
                     sampleRate),
        colour);

  return std::sqrt(sum / (double)points);
}

/// The 4-term Blackman-Harris window, whose sidelobes sit below -92 dB, so a
/// point between two partials reads the noise there and not their skirts.
std::vector<double> blackmanHarris(int length) {
  std::vector<double> w((size_t)length);

  for (int i = 0; i < length; ++i) {
    const double t = kTwoPi * (double)i / (double)(length - 1);
    w[(size_t)i] = 0.35875 - 0.48829 * std::cos(t) +
                   0.14128 * std::cos(2.0 * t) - 0.01168 * std::cos(3.0 * t);
  }

  return w;
}

/// How far a gap point's power may stand over the median of the
/// kToneNeighbours points either side of it and still be read as noise: 6
/// dB. See noisePoints.
constexpr double kToneOverNoise = 4.0;
constexpr size_t kToneNeighbours = 3;

/// The lowest the noise is read below the first partial.
constexpr double kLowestNoisePointHz = 150.0;

/// How far under the loudest octave of the noise a point is taken to hold
/// none, see readNoise.
constexpr double kEmptyOctaveDb = 40.0;

/// An attack at least this long rises too slowly to reach the gaps between
/// the partials, so the noise is read through it.
constexpr double kSlowAttackSeconds = 0.15;

/// The noise, read in the gaps between the partials.
struct NoiseReading {
  /// The noise's level over time, in the units of the recording, as the
  /// channel's fader times its envelope.
  std::vector<double> envelope;
  double hopSeconds = 0.0;
  /// The window's length, as the Hann window that spreads an attack as much.
  double smoothing = 0.0;
  double colour = 0.5;
  /// Seconds into the recording from which the reading is clean.
  double cleanFrom = 0.0;
};

/// Which of a row of readings across the gap points are noise: each one no
/// more than kToneOverNoise over the median of the kToneNeighbours either
/// side of it. One that stands over its neighbours has a tone on it, a
/// partial off the harmonic series, such as a bar's or a bell's, or a
/// partial's sidebands.
std::vector<bool> noisePoints(const std::vector<double> &values) {
  const auto count = values.size();
  std::vector<bool> noise(count, true);
  std::vector<double> around;

  for (size_t j = 0; j < count; ++j) {
    around.clear();

    for (size_t k = j > kToneNeighbours ? j - kToneNeighbours : 0;
         k <= std::min(count - 1, j + kToneNeighbours); ++k)
      if (k != j)
        around.push_back(values[k]);

    if (around.empty())
      continue;

    const auto middle = around.begin() + (long)around.size() / 2;
    std::nth_element(around.begin(), middle, around.end());
    noise[j] = values[j] <= kToneOverNoise * *middle;
  }

  return noise;
}

/// Short spectra of the recording, each read at the points halfway between
/// neighbouring partials and above the top one. The partials sit far down
/// the window's sidelobes there, so what is read is the noise. Its colour is
/// the one whose shape fits the body of the note best, and its level in each
/// spectrum is the mean of what is read over what that colour puts out.
///
/// @param upperHz  where the partials above the 32nd sit, found or placed,
///                 so the points miss those as well
/// @param settled  the sample the onset has passed by
/// @param keyOff   the sample the key goes up at, or -1
/// @param last     the sample the recording ends at, before its padding
NoiseReading readNoise(const std::vector<float> &x, double sampleRate,
                       const std::array<double, kNumHarmonics> &partialHz,
                       const std::vector<double> &upperHz, double topHz,
                       double settledSeconds, int keyOff, int last) {
  NoiseReading reading;
  const int n = (int)x.size();

  // Twelve of the narrowest spacing, which leaves every gap point six bins
  // from a partial, well clear of the window's main lobe.
  double spacing = partialHz[0];

  for (int h = 1; h < kNumHarmonics; ++h)
    spacing =
        std::min(spacing, partialHz[(size_t)h] - partialHz[(size_t)h - 1]);

  spacing = std::max(spacing, 1.0);

  const int length =
      std::clamp((int)std::lround(12.0 * sampleRate / spacing), 64, 1 << 16);
  size_t size = 1;

  while (size < (size_t)length * 2)
    size <<= 1;

  const auto window = blackmanHarris(length);
  double windowPower = 0.0;

  for (const double w : window)
    windowPower += w * w;

  // The points: halfway between each pair of partials, the ones above the
  // 32nd included, and below the first, so the colour is not guessed where
  // no point reads it, which on a high note is everything under it.
  std::vector<double> points;

  for (double below = 0.5 * partialHz[0]; below >= kLowestNoisePointHz;
       below *= 0.5)
    points.insert(points.begin(), below);

  for (int h = 1; h < kNumHarmonics; ++h) {
    const double mid = 0.5 * (partialHz[(size_t)h - 1] + partialHz[(size_t)h]);

    if (mid < topHz)
      points.push_back(mid);
  }

  {
    double below = partialHz[kNumHarmonics - 1];

    for (const double at : upperHz) {
      const double mid = 0.5 * (below + at);

      if (mid >= topHz)
        break;

      points.push_back(mid);
      below = at;
    }
  }

  if (points.empty())
    return reading;

  const double binHz = sampleRate / (double)size;
  const int hop = std::max(1, length / 4);
  const int frames = n / hop + 1;

  reading.hopSeconds = (double)hop / sampleRate;
  reading.smoothing = 0.75 * (double)length / sampleRate;

  // What each spectrum reads at each point, as a share of each sample's power.
  std::vector<std::vector<double>> read((size_t)frames,
                                        std::vector<double>(points.size()));
  std::vector<Complex> spectrum(size);

  for (int f = 0; f < frames; ++f) {
    std::fill(spectrum.begin(), spectrum.end(), Complex(0.0, 0.0));
    const int from = f * hop - length / 2;

    for (int i = 0; i < length; ++i) {
      const int at = from + i;

      if (at >= 0 && at < n)
        spectrum[(size_t)i] =
            Complex((double)x[(size_t)at] * window[(size_t)i], 0.0);
    }

    fft(spectrum);

    for (size_t j = 0; j < points.size(); ++j) {
      const auto bin = (size_t)std::lround(points[j] / binHz);
      double sum = 0.0;
      int count = 0;

      for (size_t k = bin > 0 ? bin - 1 : 0; k <= bin + 1 && k < size / 2;
           ++k) {
        sum += std::norm(spectrum[k]);
        ++count;
      }

      read[(size_t)f][j] = sum / (double)std::max(1, count) / windowPower;
    }
  }

  // Only spectra whose window lies wholly after the onset and before the end
  // of the recording read the noise: one that takes in either reads the
  // skirts of a partial starting or stopping. The rest are held to the
  // nearest one that does.
  const auto firstClean = std::min(
      frames - 1,
      (int)std::ceil((settledSeconds * sampleRate + 0.5 * length) / hop));
  const auto lastClean = std::max(
      firstClean, (int)std::floor(((double)last - 0.5 * length) / hop));

  // The colour and the body are read while the key is held, so a release
  // sound, such as a damper falling, is left out of them.
  // The key-off is found to within a few hops, and a damper can be heard a
  // little before it, so the reading stops short.
  const auto lastHeld =
      keyOff >= 0
          ? std::clamp((int)std::floor(((double)keyOff - 0.5 * length -
                                        kReleaseMarginSeconds * sampleRate) /
                                       hop),
                       firstClean, lastClean)
          : lastClean;

  reading.cleanFrom = (double)firstClean * reading.hopSeconds;

  std::vector<double> loudness((size_t)frames, 0.0);

  for (int f = firstClean; f <= std::min(lastHeld, frames - 1); ++f)
    for (const double v : read[(size_t)f])
      loudness[(size_t)f] += v;

  // The body is the frames within 20 dB of the loud ones, taken as the tenth
  // loudest in a hundred so a burst among them does not set it, and the
  // shape is each point's median over them, which a burst does not move.
  const int firstHeld = std::min(firstClean, frames - 1);
  const int heldEnd = std::min(lastHeld, frames - 1);
  std::vector<double> heldLoudness(loudness.begin() + firstHeld,
                                   loudness.begin() + heldEnd + 1);
  const auto tenth =
      heldLoudness.begin() + (long)((double)(heldLoudness.size() - 1) * 0.9);
  std::nth_element(heldLoudness.begin(), tenth, heldLoudness.end());
  const double loud = *tenth;

  if (loud <= 0.0)
    return reading;

  std::vector<int> bodyFrames;

  for (int f = firstHeld; f <= heldEnd; ++f)
    if (loudness[(size_t)f] >= 0.01 * loud)
      bodyFrames.push_back(f);

  std::vector<double> body(points.size(), 0.0);
  std::vector<double> values(bodyFrames.size());

  for (size_t j = 0; j < points.size(); ++j) {
    for (size_t i = 0; i < bodyFrames.size(); ++i)
      values[i] = read[(size_t)bodyFrames[i]][j];

    const auto middle = values.begin() + (long)values.size() / 2;
    std::nth_element(values.begin(), middle, values.end());
    body[j] = *middle;
  }

  std::vector<Complex> lowpass(points.size());

  for (size_t j = 0; j < points.size(); ++j)
    lowpass[j] = noiseLowpass(points[j], sampleRate);

  // The colour: the shape that leaves the least spread in decibels, over the
  // points that hold noise.
  const auto used = noisePoints(body);
  double bestSpread = std::numeric_limits<double>::max();

  for (int c = 0; c <= 100; ++c) {
    const double colour = (double)c / 100.0;
    double sum = 0.0, sumSquares = 0.0;
    int count = 0;

    for (size_t j = 0; j < points.size(); ++j)
      if (used[j]) {
        const double d = std::log(std::max(body[j], 1.0e-30)) -
                         std::log(noisePower(lowpass[j], colour));
        sum += d;
        sumSquares += d * d;
        ++count;
      }

    if (count == 0)
      continue;

    const double mean = sum / (double)count;
    const double spread = sumSquares / (double)count - mean * mean;

    if (spread < bestSpread) {
      bestSpread = spread;
      reading.colour = colour;
    }
  }

  std::vector<double> shape(points.size());

  for (size_t j = 0; j < points.size(); ++j)
    shape[j] = noisePower(lowpass[j], reading.colour);

  // How far the body's mean in decibels sits under its mean as power, over
  // the points that hold noise, as a share of power. Where the recording
  // falls faster than the darkest colour, the loud low points lift the mean
  // as power and the hiss above them comes out too loud. The level is taken
  // down to the mean in decibels, which the colour's fit centres on, so the
  // slope is missed as far under at the bottom as over at the top. Each
  // octave's points are averaged as power first, and the octaves count by
  // how many points they hold. A point more than kEmptyOctaveDb under the
  // loudest octave is where the recording stops, such as above a sampler's
  // band, and holds no noise to centre on, so it is left out of the mean in
  // decibels.
  double inDecibels = 1.0;
  {
    std::vector<double> octaveSum, octaveCount;
    double powerSum = 0.0;
    int powerCount = 0;

    for (size_t j = 0; j < points.size(); ++j)
      if (used[j] && body[j] > 0.0) {
        const auto o = (size_t)std::max(
            0.0, std::floor(std::log2(points[j] / kLowestNoisePointHz)));

        if (o >= octaveSum.size()) {
          octaveSum.resize(o + 1, 0.0);
          octaveCount.resize(o + 1, 0.0);
        }

        const double ratio = body[j] / shape[j];
        octaveSum[o] += ratio;
        octaveCount[o] += 1.0;
        powerSum += ratio;
        ++powerCount;
      }

    double loudestOctave = 0.0;

    for (size_t o = 0; o < octaveSum.size(); ++o)
      if (octaveCount[o] > 0.0)
        loudestOctave = std::max(loudestOctave, octaveSum[o] / octaveCount[o]);

    const double emptyBelow =
        loudestOctave * std::pow(10.0, -kEmptyOctaveDb / 10.0);
    std::vector<double> keptSum(octaveSum.size()), keptCount(octaveSum.size());

    for (size_t j = 0; j < points.size(); ++j)
      if (used[j] && body[j] >= emptyBelow * shape[j]) {
        const auto o = (size_t)std::max(
            0.0, std::floor(std::log2(points[j] / kLowestNoisePointHz)));
        keptSum[o] += body[j] / shape[j];
        keptCount[o] += 1.0;
      }

    double logSum = 0.0, logCount = 0.0;

    for (size_t o = 0; o < keptSum.size(); ++o)
      if (keptCount[o] > 0.0) {
        logSum += keptCount[o] * std::log(keptSum[o] / keptCount[o]);
        logCount += keptCount[o];
      }

    if (powerCount > 0 && powerSum > 0.0 && logCount > 0.0)
      inDecibels = std::min(1.0, std::exp(logSum / logCount) /
                                     (powerSum / (double)powerCount));
  }

  // Each spectrum's level is the mean over the points that hold noise in
  // it, so a tone on some of them does not set it, brought down as above.
  reading.envelope.assign((size_t)frames, 0.0);
  std::vector<double> ratios(points.size());

  for (int f = 0; f < frames; ++f) {
    for (size_t j = 0; j < points.size(); ++j)
      ratios[j] = read[(size_t)f][j] / shape[j];

    const auto noise = noisePoints(ratios);
    double sum = 0.0;
    int count = 0;

    for (size_t j = 0; j < points.size(); ++j)
      if (noise[j]) {
        sum += ratios[j];
        ++count;
      }

    reading.envelope[(size_t)f] =
        std::sqrt(inDecibels * sum / (double)std::max(1, count));
  }

  const auto lastFrame = std::min(lastClean, frames - 1);

  for (int f = 0; f < firstClean; ++f)
    reading.envelope[(size_t)f] = std::min(
        reading.envelope[(size_t)f], reading.envelope[(size_t)firstClean]);

  for (int f = lastFrame + 1; f < frames; ++f)
    reading.envelope[(size_t)f] = std::min(reading.envelope[(size_t)f],
                                           reading.envelope[(size_t)lastFrame]);

  // After the key-off the channel can only fall away, so a release sound
  // louder than the noise held is not read as it.
  if (keyOff >= 0) {
    const int held = std::clamp(lastHeld, 0, frames - 1);

    for (int f = held + 1; f < frames; ++f)
      reading.envelope[(size_t)f] =
          std::min(reading.envelope[(size_t)f], reading.envelope[(size_t)held]);
  }

  return reading;
}

/// A recording tuned in on one frequency, read through a centred Hann window
/// at any sample. A Hann window is a box less half of two boxes turned a
/// cycle of the window either way, so it is three running sums, and any
/// reading costs the same however long the window is.
class TunedIn {
public:
  explicit TunedIn(const std::vector<float> &signal)
      : x(signal), plain(signal.size() + 1), up(signal.size() + 1),
        down(signal.size() + 1) {}

  /// @param warp  when given, how many samples of the note's own pitch have
  ///               passed at each sample, so the tuning follows a pitch that
  ///               moves, such as a fall onto the note. See readFall.
  void tune(double omega, int windowLength,
            const std::vector<double> *warp = nullptr) {
    length = std::max(2, windowLength);
    turn = kTwoPi / (double)length;

    plain[0] = up[0] = down[0] = Complex(0.0, 0.0);

    // Both rotations are stepped by a multiply each sample and set again
    // from the exact angle every 1024, before rounding can build up. A
    // warped phase is set from its angle every sample.
    const Complex phaseStep(std::cos(omega), -std::sin(omega));
    const Complex turnStep(std::cos(turn), std::sin(turn));
    Complex phase, rotation;

    for (size_t i = 0; i < x.size(); ++i) {
      if (warp != nullptr) {
        const double p = std::fmod(omega * (*warp)[i], kTwoPi);
        phase = Complex(std::cos(p), -std::sin(p));
      }

      if ((i & 1023) == 0) {
        const double a = std::fmod(turn * (double)i, kTwoPi);
        rotation = Complex(std::cos(a), std::sin(a));

        if (warp == nullptr) {
          const double p = std::fmod(omega * (double)i, kTwoPi);
          phase = Complex(std::cos(p), -std::sin(p));
        }
      }

      const Complex d = (double)x[i] * phase;

      plain[i + 1] = plain[i] + d;
      up[i + 1] = up[i] + d * rotation;
      down[i + 1] = down[i] + d * std::conj(rotation);

      phase *= phaseStep;
      rotation *= turnStep;
    }
  }

  /// The windowed mean around sample `i`, half the partial's amplitude.
  Complex at(int i) const {
    const int n = (int)x.size();
    const int from = std::max(0, i - length / 2);
    const int to = std::min(n, from + length);
    const int start = std::max(0, to - length);

    const double a = std::fmod(turn * (double)start, kTwoPi);
    const Complex back(std::cos(a), -std::sin(a));
    const Complex box = plain[(size_t)to] - plain[(size_t)start];
    const Complex turned =
        0.5 * (back * (up[(size_t)to] - up[(size_t)start]) +
               std::conj(back) * (down[(size_t)to] - down[(size_t)start]));

    // The window's weights are half the box less half the turned ones, and
    // sum to half its length.
    return (0.5 * box - 0.5 * turned) / (0.5 * (double)length);
  }

private:
  const std::vector<float> &x;
  std::vector<Complex> plain, up, down;
  int length = 2;
  double turn = 0.0;
};

// ---- the character ----------------------------------------------------------

/// How much of the steady part the characters are compared over, and the
/// latest after the start of the note that it starts.
constexpr double kCompareSeconds = 0.5;
constexpr double kLatestCompareSeconds = 0.5;

/// How many renders refit the levels before the one that scores, while
/// searching and then for the character chosen, whose levels are kept.
constexpr int kRefits = 2;
constexpr int kFinalRefits = 6;

/// How far under the loudest slot the comparison looks. Anything quieter is
/// taken as at this floor in both.
constexpr double kCompareRangeDb = 60.0;

/// The highest harmonic slot compared, in hertz, short of Nyquist.
constexpr double kHighestComparedHz = 16000.0;

/// How much better than Pure a character must match to be chosen: by this
/// many dB squared, and by this share of Pure's mismatch, so a character that
/// only ties with it leaves the partials plain.
constexpr double kCharacterMarginDb2 = 1.0;
constexpr double kCharacterShare = 0.8;

/// The power in each harmonic's slot, from halfway down to the one below to
/// halfway up to the one above, where the stiff-string law puts them. A slot
/// holds the partial and the noise around it, so the comparison sees both.
///
/// @param gaps  when given, also the power in the outer half of each slot,
///              more than a quarter of the way to the next harmonic, which
///              holds what sounds between the harmonics and not the partial
std::vector<double> slotPowers(const std::vector<float> &x, int from,
                               int length, double sampleRate,
                               double fundamentalHz, double stretchCents,
                               int count, std::vector<double> *gaps = nullptr) {
  size_t size = 1;

  while (size < (size_t)length * 2)
    size <<= 1;

  std::vector<Complex> spectrum(size, Complex(0.0, 0.0));

  for (int i = 0; i < length; ++i) {
    const int at = from + i;

    if (at < 0 || at >= (int)x.size())
      continue;

    const double w =
        0.5 - 0.5 * std::cos(kTwoPi * (double)i / (double)(length - 1));
    spectrum[(size_t)i] = Complex((double)x[(size_t)at] * w, 0.0);
  }

  fft(spectrum);

  const double binHz = sampleRate / (double)size;
  const double stiffness = stiffnessFor(stretchCents);
  const auto place = [fundamentalHz, stiffness](int k) {
    const double nk = (double)k;
    return nk * fundamentalHz *
           std::sqrt(std::max(1.0e-9, 1.0 + stiffness * nk * nk));
  };

  std::vector<double> power((size_t)count, 0.0);

  if (gaps != nullptr)
    gaps->assign((size_t)count, 0.0);

  for (int k = 1; k <= count; ++k) {
    const double lo = k == 1 ? 0.5 * place(1) : 0.5 * (place(k - 1) + place(k));
    const double hi = 0.5 * (place(k) + place(k + 1));
    const double at = place(k);

    for (auto b = (size_t)std::ceil(lo / binHz);
         b < size / 2 && (double)b * binHz < hi; ++b) {
      const double f = (double)b * binHz;
      power[(size_t)k - 1] += std::norm(spectrum[b]);

      if (gaps != nullptr &&
          (f < at - 0.5 * (at - lo) || f > at + 0.5 * (hi - at)))
        (*gaps)[(size_t)k - 1] += std::norm(spectrum[b]);
    }
  }

  return power;
}

/// One note of a patch through the engine, from its start, mixed to one
/// channel. The key goes up at `keyOff` samples, or never when that is
/// negative.
std::vector<float> renderNote(SynthParams p, double sampleRate, double hz,
                              int length, int keyOff) {
  const int note =
      std::clamp((int)std::lround(69.0 + 12.0 * std::log2(hz / 440.0)), 0, 127);

  // Where A has to sit for that key to play the recording's own pitch.
  p.global.temperament = Temperament::Equal;
  p.global.referenceHz = hz / std::exp2((double)(note - 69) / 12.0);
  p.global.busDrive = (float)BusDrive::amountFor(p.global.character);

  const auto engine = std::make_unique<SynthEngine>();
  engine->prepare(sampleRate);
  engine->setPolyphony(1);
  engine->noteOn(note, 1.0f, p);

  constexpr int kBlock = 256;
  std::vector<float> left((size_t)length), right((size_t)length);

  for (int done = 0; done < length;) {
    int block = std::min(kBlock, length - done);

    if (done < keyOff && done + block > keyOff)
      block = keyOff - done;

    if (done == keyOff)
      engine->noteOff(note);

    engine->render(left.data() + done, right.data() + done, block, p);
    done += block;
  }

  for (size_t i = 0; i < left.size(); ++i)
    left[i] = 0.5f * (left[i] + right[i]);

  return left;
}

/// How a pitch trace in cents moves about its straight line, after a running
/// mean `smooth` readings each way takes out the reading's own jitter: as an
/// RMS, and as how often a second it crosses the line. `t` is in seconds.
struct Wander {
  double rms = 0.0;
  double crossings = 0.0;
};

Wander wanderOf(const std::vector<double> &t, const std::vector<double> &y,
                size_t smooth) {
  std::vector<double> z(y.size());

  for (size_t i = 0; i < y.size(); ++i) {
    const size_t a = i > smooth ? i - smooth : 0;
    const size_t b = std::min(y.size(), i + smooth + 1);
    double sum = 0.0;

    for (size_t k = a; k < b; ++k)
      sum += y[k];

    z[i] = sum / (double)(b - a);
  }

  double mt = 0.0, mz = 0.0;

  for (size_t i = 0; i < z.size(); ++i) {
    mt += t[i];
    mz += z[i];
  }

  mt /= (double)z.size();
  mz /= (double)z.size();
  double stt = 0.0, stz = 0.0;

  for (size_t i = 0; i < z.size(); ++i) {
    stt += (t[i] - mt) * (t[i] - mt);
    stz += (t[i] - mt) * (z[i] - mz);
  }

  const double slope = stt > 0.0 ? stz / stt : 0.0;
  double squares = 0.0;

  for (size_t i = 0; i < z.size(); ++i) {
    z[i] -= mz + slope * (t[i] - mt);
    squares += z[i] * z[i];
  }

  const double rms = std::sqrt(squares / (double)z.size());

  // A crossing counts once the trace is kWanderBand of its RMS past the
  // line, so jitter about the line adds none.
  int crossings = 0, sign = 0;

  for (const double d : z)
    if (std::abs(d) > kWanderBand * rms) {
      const int now = d > 0.0 ? 1 : -1;

      if (sign != 0 && now != sign)
        ++crossings;

      sign = now;
    }

  const double span = t.back() - t.front();
  return {rms, span > 0.0 ? crossings / span : 0.0};
}

/// `y` less the parabola that fits it best over `t`, which takes a note's
/// decay out of its level in decibels and leaves what moves about it.
std::vector<double> withoutCurve(const std::vector<double> &t,
                                 const std::vector<double> &y) {
  const auto n = (double)t.size();
  const double mid = 0.5 * (t.front() + t.back());
  double s[5] = {}, r[3] = {};

  for (size_t i = 0; i < t.size(); ++i) {
    const double u = t[i] - mid;
    double power = 1.0;

    for (int k = 0; k < 5; ++k) {
      s[k] += power;

      if (k < 3)
        r[k] += power * y[i];

      power *= u;
    }
  }

  // The normal equations, three by three, by Cramer's rule.
  const auto det3 = [](double a, double b, double c, double d, double e,
                       double f, double g, double h, double k) {
    return a * (e * k - f * h) - b * (d * k - f * g) + c * (d * h - e * g);
  };
  const double det = det3(s[0], s[1], s[2], s[1], s[2], s[3], s[2], s[3], s[4]);
  std::vector<double> out(y);

  if (std::abs(det) < 1.0e-30 || n < 3.0)
    return out;

  const double c0 =
      det3(r[0], s[1], s[2], r[1], s[2], s[3], r[2], s[3], s[4]) / det;
  const double c1 =
      det3(s[0], r[0], s[2], s[1], r[1], s[3], s[2], r[2], s[4]) / det;
  const double c2 =
      det3(s[0], s[1], r[0], s[1], s[2], r[1], s[2], s[3], r[2]) / det;

  for (size_t i = 0; i < t.size(); ++i) {
    const double u = t[i] - mid;
    out[i] -= c0 + c1 * u + c2 * u * u;
  }

  return out;
}

/// The frequency below which half of a movement's power lies, read over
/// `t` with a Hann window, up to kFlutterTopHz. The large slow swings set it,
/// where a count of crossings would follow every small ripple on them.
double halfPowerHz(const std::vector<double> &t, const std::vector<double> &y) {
  const auto n = y.size();

  if (n < 8)
    return 0.0;

  const double step = (t.back() - t.front()) / (double)(n - 1);
  size_t size = 1;

  while (size < 2 * n)
    size <<= 1;

  std::vector<Complex> spectrum(size, Complex(0.0, 0.0));

  for (size_t i = 0; i < n; ++i) {
    const double w = 0.5 - 0.5 * std::cos(kTwoPi * (double)i / (double)(n - 1));
    spectrum[i] = Complex(y[i] * w, 0.0);
  }

  fft(spectrum);
  const double binHz = 1.0 / (step * (double)size);
  const auto top = std::min(size / 2, (size_t)(kFlutterTopHz / binHz));
  double total = 0.0;

  for (size_t b = 1; b < top; ++b)
    total += std::norm(spectrum[b]);

  double sum = 0.0;

  for (size_t b = 1; b < top; ++b) {
    sum += std::norm(spectrum[b]);

    if (sum >= 0.5 * total)
      return (double)b * binHz;
  }

  return 0.0;
}

/// What the Random tremolo shape at `hz` and `depth` reads as through
/// withoutCurve and wanderOf over the times `t`, in decibels, with its
/// halfPowerHz in place of the crossings, the mean over kWanderTrials
/// partials.
Wander flutterReading(const std::vector<double> &t, size_t smooth, double hz,
                      double depth, bool withRate = true) {
  Xorshift rng(1u);
  std::vector<double> y(t.size());
  Wander mean;

  for (int trial = 0; trial < kWanderTrials; ++trial) {
    Lfo lfo;
    lfo.restart(rng);
    double shape = (double)lfo.value(LfoShape::Random);

    for (size_t i = 0; i < t.size(); ++i) {
      if (i > 0)
        shape =
            (double)lfo.advance(rng, hz * (t[i] - t[i - 1]), LfoShape::Random);

      // As the voice's tremolo gain.
      const double gain =
          std::clamp(1.0 - depth * 0.5 * (1.0 - shape), 1.0e-3, 1.0);
      y[i] = 20.0 * std::log10(gain);
    }

    const auto flat = withoutCurve(t, y);
    mean.rms += wanderOf(t, flat, smooth).rms / kWanderTrials;
    if (withRate)
      mean.crossings += halfPowerHz(t, flat) / kWanderTrials;
  }

  return mean;
}

/// What the Random pitch shape at `hz` and one cent deep reads as through
/// withoutCurve and wanderOf over the times `t`, with its halfPowerHz in
/// place of the crossings, the mean over kWanderTrials partials.
Wander chorusReading(const std::vector<double> &t, size_t smooth, double hz) {
  Xorshift rng(1u);
  std::vector<double> y(t.size());
  Wander mean;

  for (int trial = 0; trial < kWanderTrials; ++trial) {
    Lfo lfo;
    lfo.restart(rng);
    y[0] = (double)lfo.value(LfoShape::Random);

    for (size_t i = 1; i < t.size(); ++i)
      y[i] = (double)lfo.advance(rng, hz * (t[i] - t[i - 1]), LfoShape::Random);

    const auto flat = withoutCurve(t, y);
    mean.rms += wanderOf(t, flat, smooth).rms / kWanderTrials;
    mean.crossings += halfPowerHz(t, flat) / kWanderTrials;
  }

  return mean;
}

/// What the Random pitch shape at `hz` and one cent deep reads as through
/// wanderOf over the times `t`: the mean over kWanderTrials partials, each
/// starting on fresh points as a partial does at every note.
Wander randomReading(const std::vector<double> &t, size_t smooth, double hz) {
  Xorshift rng(1u);
  std::vector<double> y(t.size());
  Wander mean;

  for (int trial = 0; trial < kWanderTrials; ++trial) {
    Lfo lfo;
    lfo.restart(rng);
    y[0] = (double)lfo.value(LfoShape::Random);

    for (size_t i = 1; i < t.size(); ++i)
      y[i] = (double)lfo.advance(rng, hz * (t[i] - t[i - 1]), LfoShape::Random);

    const auto w = wanderOf(t, y, smooth);
    mean.rms += w.rms / kWanderTrials;
    mean.crossings += w.crossings / kWanderTrials;
  }

  return mean;
}

/// The mean power halfway between neighbouring harmonics, through a
/// Blackman-Harris window, whose sidelobes leave the partials out of it, up
/// to the `count`th.
double gapPower(const std::vector<float> &x, int from, int length,
                double sampleRate, double fundamentalHz, double stretchCents,
                int count) {
  size_t size = 1;

  while (size < (size_t)length * 2)
    size <<= 1;

  const auto window = blackmanHarris(length);
  std::vector<Complex> spectrum(size, Complex(0.0, 0.0));

  for (int i = 0; i < length; ++i) {
    const int at = from + i;

    if (at >= 0 && at < (int)x.size())
      spectrum[(size_t)i] =
          Complex((double)x[(size_t)at] * window[(size_t)i], 0.0);
  }

  fft(spectrum);

  const double binHz = sampleRate / (double)size;
  const double stiffness = stiffnessFor(stretchCents);
  const auto place = [fundamentalHz, stiffness](int k) {
    const double nk = (double)k;
    return nk * fundamentalHz *
           std::sqrt(std::max(1.0e-9, 1.0 + stiffness * nk * nk));
  };

  double sum = 0.0;
  int points = 0;

  for (int k = 1; k < count; ++k) {
    const auto bin =
        (size_t)std::lround(0.5 * (place(k) + place(k + 1)) / binHz);

    for (size_t b = bin > 0 ? bin - 1 : 0; b <= bin + 1 && b < size / 2; ++b) {
      sum += std::norm(spectrum[b]);
      ++points;
    }
  }

  return points > 0 ? sum / (double)points : 0.0;
}

/// What a character's render of the result comes to against the recording.
struct Match {
  /// Mean squared dB over the slots, and over what the render puts between
  /// the harmonics beyond the recording.
  double mismatch = 0.0;
  std::array<float, kNumHarmonics> levels{};
};

/// Renders the result on one character, refitting the 32 levels to the
/// recording's slots, and scores the last render over every slot. A
/// character that sounds between the harmonics where the recording is
/// quieter, as Motor's thirds and the hiss of some do, is marked down by
/// how much louder it is there.
Match matchOn(Character character, const Result &result,
              const std::vector<double> &wanted,
              const std::vector<double> &wantedGaps, int from, int length,
              int noteStart, double sampleRate, int refits = kRefits) {
  SynthParams p;
  applyTo(result, p);
  p.global.character = character;
  p.global.safetyClip = false;

  const int count = (int)wanted.size();
  const double top = *std::max_element(wanted.begin(), wanted.end());
  const double floorDb =
      10.0 * std::log10(std::max(top, 1.0e-30)) - kCompareRangeDb;
  const auto asDb = [floorDb](double power) {
    return std::max(10.0 * std::log10(std::max(power, 1.0e-30)), floorDb);
  };

  const int keyOff = result.keyOffFound
                         ? (int)std::lround(result.keyOffSeconds * sampleRate)
                         : -1;
  const int offset = std::max(0, from - noteStart);
  Match match;

  for (int pass = 0; pass <= refits; ++pass) {
    const auto y = renderNote(p, sampleRate, result.fundamentalHz,
                              offset + length, keyOff);
    std::vector<double> gotGaps;
    const auto got =
        slotPowers(y, offset, length, sampleRate, result.fundamentalHz,
                   result.stretchCents, count, &gotGaps);

    // The render's level against the recording's, from the channels that
    // are on.
    double wantedSum = 0.0, gotSum = 0.0;

    for (int h = 0; h < std::min(count, kNumHarmonics); ++h)
      if (p.osc[(size_t)h].volume > 0.0f) {
        wantedSum += wanted[(size_t)h];
        gotSum += got[(size_t)h];
      }

    const double gain = gotSum > 0.0 ? wantedSum / gotSum : 1.0;

    if (pass == refits) {
      double sum = 0.0;

      for (int k = 0; k < count; ++k) {
        const double d = asDb(wanted[(size_t)k]) - asDb(got[(size_t)k] * gain);
        const double over = std::max(0.0, asDb(gotGaps[(size_t)k] * gain) -
                                              asDb(wantedGaps[(size_t)k]));
        sum += d * d + over * over;
      }

      match.mismatch = sum / (double)count;
      break;
    }

    for (int h = 0; h < std::min(count, kNumHarmonics); ++h) {
      auto &volume = p.osc[(size_t)h].volume;

      if (volume <= 0.0f)
        continue;

      const double ratio = std::sqrt(wanted[(size_t)h] /
                                     std::max(1.0e-30, got[(size_t)h] * gain));
      volume = (float)((double)volume * std::clamp(ratio, 0.03, 10.0));
    }
  }

  for (int h = 0; h < kNumHarmonics; ++h)
    match.levels[(size_t)h] = p.osc[(size_t)h].volume;

  return match;
}

/// Picks the character whose render comes closest to the recording, and moves
/// the levels by what it adds to each harmonic. Pure stays unless another
/// matches clearly better.
void chooseCharacter(Result &result, const std::vector<float> &x, int from,
                     int length, int noteStart, double sampleRate) {
  const int count =
      std::min(240, (int)(std::min(kHighestComparedHz, 0.45 * sampleRate) /
                          result.fundamentalHz));

  if (count < 2 || length < 16)
    return;

  // Held for the whole search, so each render does not build them again.
  const auto tables = CharacterTables::shared();

  std::vector<double> wantedGaps;
  const auto wanted =
      slotPowers(x, from, length, sampleRate, result.fundamentalHz,
                 result.stretchCents, count, &wantedGaps);

  const auto pure = matchOn(Character::Pure, result, wanted, wantedGaps, from,
                            length, noteStart, sampleRate);
  Character best = Character::Pure;
  Match bestMatch = pure;

  for (int c = 1; c < (int)Character::NumCharacters; ++c) {
    const auto match = matchOn((Character)c, result, wanted, wantedGaps, from,
                               length, noteStart, sampleRate);

    if (match.mismatch < bestMatch.mismatch) {
      best = (Character)c;
      bestMatch = match;
    }
  }

  if (best == Character::Pure ||
      bestMatch.mismatch > pure.mismatch - kCharacterMarginDb2 ||
      bestMatch.mismatch > kCharacterShare * pure.mismatch)
    return;

  // The levels kept come from a longer refit, on Pure as well, so the two
  // are compared alike.
  const auto pureLevels =
      matchOn(Character::Pure, result, wanted, wantedGaps, from, length,
              noteStart, sampleRate, kFinalRefits)
          .levels;
  bestMatch = matchOn(best, result, wanted, wantedGaps, from, length, noteStart,
                      sampleRate, kFinalRefits);

  // What the character adds to each harmonic, as Pure's refit against its
  // own, applied to the levels the envelopes gave, so only the character's
  // part moves them.
  int loudest = 0;

  for (int h = 0; h < kNumHarmonics; ++h)
    if (result.partials[(size_t)h].level >
        result.partials[(size_t)loudest].level)
      loudest = h;

  std::array<double, kNumHarmonics> moved{};

  for (int h = 0; h < kNumHarmonics; ++h) {
    const double before = pureLevels[(size_t)h];
    const double after = bestMatch.levels[(size_t)h];
    moved[(size_t)h] =
        before > 0.0 ? (double)result.partials[(size_t)h].level * after / before
                     : 0.0;
  }

  // The loudest keeps its level, so the noise stays where it was against it.
  const double keep = moved[(size_t)loudest] > 0.0
                          ? (double)result.partials[(size_t)loudest].level /
                                moved[(size_t)loudest]
                          : 1.0;
  double highest = 0.0;

  for (int h = 0; h < kNumHarmonics; ++h) {
    moved[(size_t)h] *= keep;
    highest = std::max(highest, moved[(size_t)h]);
  }

  // A fader stops at one.
  const double scale = highest > 1.0 ? 1.0 / highest : 1.0;
  const auto quietest = std::pow(10.0, kQuietestPartialDb / 20.0);

  for (int h = 0; h < kNumHarmonics; ++h) {
    const double level = moved[(size_t)h] * scale;
    result.partials[(size_t)h].level = level >= quietest ? (float)level : 0.0f;
  }

  result.noise.level = (float)((double)result.noise.level * scale);
  result.character = best;

  // Some characters make sound between the harmonics of their own, a hiss or
  // Motor's thirds, which the noise was read as. Rendered with the noise
  // channel off, at the recording's level, the share of what lies between
  // the harmonics that the character makes comes off the noise.
  if (result.noise.level > 0.0f) {
    SynthParams p;
    applyTo(result, p);
    p.noise.volume = 0.0f;
    p.global.safetyClip = false;

    const int keyOff = result.keyOffFound
                           ? (int)std::lround(result.keyOffSeconds * sampleRate)
                           : -1;
    const int offset = std::max(0, from - noteStart);
    const auto y = renderNote(p, sampleRate, result.fundamentalHz,
                              offset + length, keyOff);
    const auto got =
        slotPowers(y, offset, length, sampleRate, result.fundamentalHz,
                   result.stretchCents, count);

    double wantedSum = 0.0, gotSum = 0.0;

    for (int h = 0; h < std::min(count, kNumHarmonics); ++h)
      if (p.osc[(size_t)h].volume > 0.0f) {
        wantedSum += wanted[(size_t)h];
        gotSum += got[(size_t)h];
      }

    const double recorded =
        gapPower(x, from, length, sampleRate, result.fundamentalHz,
                 result.stretchCents, count);
    const double made =
        gapPower(y, offset, length, sampleRate, result.fundamentalHz,
                 result.stretchCents, count) *
        (gotSum > 0.0 ? wantedSum / gotSum : 1.0);

    if (recorded > 0.0)
      result.noise.level =
          (float)((double)result.noise.level *
                  std::sqrt(std::max(0.0, 1.0 - made / recorded)));

    // All but nothing left is the character's alone.
    if (toDb(result.noise.level) < kQuietestPartialDb)
      result.noise.level = 0.0f;
  }
}

/// A burst in a power envelope: its peak, where it peaks, and how long it
/// takes to fall 20 dB from there.
struct Burst {
  double power = 0.0;
  int at = -1;
  int fall = 0;
  /// How long it takes to rise to its peak from 20 dB under it.
  int rise = 0;
};

/// The loudest burst between `from` and `to` in an envelope of power.
Burst findBurst(const std::vector<double> &excess, int from, int to) {
  Burst b;
  const int n = (int)excess.size();

  for (int i = std::max(0, from); i < std::min(n, to); ++i)
    if (excess[(size_t)i] > b.power) {
      b.power = excess[(size_t)i];
      b.at = i;
    }

  if (b.at < 0)
    return b;

  int i = b.at;

  while (i + 1 < n && excess[(size_t)i] > 0.01 * b.power)
    ++i;

  b.fall = i - b.at;

  int j = b.at;

  while (j > 0 && excess[(size_t)j - 1] > 0.01 * b.power)
    --j;

  b.rise = b.at - j;
  return b;
}

/// A hit at the start of the hiss, over the envelope it was read with, as a
/// drum's head gives before its snares settle, played by the Fall shape on
/// the noise's level. One envelope cannot fall fast from a hit and then
/// slowly with the hiss, and the Fall takes up to all of the level away over
/// one period of its rate, so the envelope keeps the hiss and the fader is
/// raised by what the Fall ends down, which puts the hit on top.
///
/// Read in the band above the partials, over what the partials' render
/// spreads there at their onset, which leaves the noise alone, against the
/// envelope and its Fall over the same window, in decibels with the level
/// free. Each reading counts in proportion to how soon after the onset it
/// comes, so the first few milliseconds, where a hit is, count as much as the
/// held hiss after them. Only a hit the recording shows is looked for, and
/// the tremolo, when there is one, has the shape to itself.
///
/// Above `cutoff` through an eighth-order high-pass, steep enough that the
/// partials under it, beating as they leak through, stay under a quiet hiss.
///
/// @param x        the recording
/// @param made     the partials' render, lined up with it
/// @param gain2    what the render's power is scaled by to match
/// @param end      where the reading stops, in samples into `x`
void readHit(Result &result, const std::vector<float> &x,
             const std::vector<float> &made, double gain2, double cutoff,
             int noteStart, int end, double sampleRate) {
  auto &c = result.noise;
  const int n = (int)x.size();
  const int window =
      std::max(1, (int)std::lround(kHitWindowSeconds * sampleRate));
  end = std::min(end, n);

  if (c.level <= 0.0f || result.tremoloDepth > 0.0f || noteStart < 0 ||
      end - noteStart < 2 * window)
    return;

  // Running sums of the power above the cutoff.
  const auto sumAbove = [&](const std::vector<float> &s0, double scale) {
    std::array<dm::filters::Biquad, 4> f;
    const std::array<double, 4> q{0.5098, 0.6013, 0.9000, 2.5629};

    for (size_t j = 0; j < f.size(); ++j)
      dm::filters::highPass(f[j], cutoff, q[j], sampleRate);

    std::vector<double> out((size_t)n + 1, 0.0);

    for (int i = 0; i < n; ++i) {
      double v = (double)s0[(size_t)i];

      for (auto &g : f)
        v = g.run(v);

      out[(size_t)i + 1] = out[(size_t)i] + v * v * scale;
    }

    return out;
  };

  const auto sum = sumAbove(x, 1.0);
  const auto partials = sumAbove(made, gain2);

  // Power through the window, centred.
  const auto windowed = [&](const std::vector<double> &s0, int i) {
    const int size = (int)s0.size() - 1;
    const int a = std::clamp(i - window / 2, 0, size);
    const int b = std::clamp(a + window, 0, size);
    return (s0[(size_t)b] - s0[(size_t)a]) / (double)window;
  };

  // The recording's over the partials'.
  const auto noiseAt = [&](int i) {
    return std::max(0.0, windowed(sum, i) - windowed(partials, i));
  };

  int peak = noteStart;

  for (int i = noteStart;
       i < std::min(end, noteStart +
                             (int)std::lround(kThumpPeakSeconds * sampleRate));
       ++i)
    if (noiseAt(i) > noiseAt(peak))
      peak = i;

  const int afterFrom = peak + (int)std::lround(kHitAfterSeconds * sampleRate);
  const int afterTo = peak + (int)std::lround(kHitAfterToSeconds * sampleRate);

  if (afterTo > n || afterTo <= afterFrom)
    return;

  std::vector<double> after;

  for (int i = afterFrom; i < afterTo; ++i)
    after.push_back(noiseAt(i));

  const auto middle = after.begin() + (long)after.size() / 2;
  std::nth_element(after.begin(), middle, after.end());

  // It stands kClackJump over the band after it, and the recording stands 3
  // dB over the partials at it, as a burst must, so what is left of the
  // partials' own onset there is not taken for one.
  if (noiseAt(peak) < kClackJump * *middle ||
      windowed(sum, peak) < 2.0 * windowed(partials, peak))
    return;

  double top = 0.0;

  for (int i = noteStart; i < end; ++i)
    top = std::max(top, noiseAt(i));

  const int step = std::max(1, (int)std::lround(kHitStepSeconds * sampleRate));
  std::vector<int> at;
  std::vector<double> wanted, weight;

  for (int i = noteStart; i < end; i += step) {
    const double power = noiseAt(i);

    if (power > 0.0 && power >= 1.0e-4 * top) {
      at.push_back(i - noteStart);
      wanted.push_back(10.0 * std::log10(power));
      weight.push_back(1.0 / (double)(i - noteStart + window));
    }
  }

  if (at.size() < 2)
    return;

  const int length = end - noteStart + window;
  std::vector<double> hiss((size_t)length, 0.0);
  {
    Envelope e;
    e.setSampleRate(sampleRate);
    e.configure(c.delay, c.attack, c.decay, c.sustain, c.swell, c.offLevel,
                c.release);
    e.noteOn(true);

    for (auto &v : hiss)
      v = (double)e.tick();
  }

  std::vector<double> shaped((size_t)length + 1, 0.0);
  const auto miss = [&](double rate, double depth) {
    for (int i = 0; i < length; ++i) {
      const double gain = (double)ampModGain(
          LfoShape::Fall, Lfo::oneShotLevel((double)i * rate / sampleRate),
          (float)depth);
      const double v = hiss[(size_t)i] * gain;
      shaped[(size_t)i + 1] = shaped[(size_t)i] + v * v;
    }

    std::vector<double> apart(at.size());
    double mean = 0.0, total = 0.0;

    for (size_t k = 0; k < at.size(); ++k) {
      apart[k] = wanted[k] -
                 10.0 * std::log10(std::max(1.0e-12, windowed(shaped, at[k])));
      mean += weight[k] * apart[k];
      total += weight[k];
    }

    mean /= total;
    double spread = 0.0;

    for (size_t k = 0; k < at.size(); ++k)
      spread += weight[k] * (apart[k] - mean) * (apart[k] - mean);

    return std::sqrt(spread / total);
  };

  const double without = miss(0.0, 0.0);
  double best = without, bestHz = 0.0, bestDepth = 0.0;

  for (int r = 0;; ++r) {
    const double hz = kFastestHitHz * std::pow(2.0, -(double)r / 4.0);

    if (hz < 1.0 / kLongestBurstSeconds)
      break;

    for (int d = 1; (double)d * kHitDepthStep <= kDeepestHit + 1.0e-9; ++d) {
      const double depth = (double)d * kHitDepthStep;
      const double m = miss(hz, depth);

      if (m < best) {
        best = m;
        bestHz = hz;
        bestDepth = depth;
      }
    }
  }

  if (bestDepth <= 0.0 || best > kHitExplains * without)
    return;

  result.noiseHitHz = (float)bestHz;
  result.noiseHitDepth = (float)bestDepth;
  c.level = (float)((double)c.level / (1.0 - bestDepth));
}

/// A thud under the note's pitch at the strike, such as a piano's hammer and
/// soundboard make: its power through the period's average, where it
/// peaks, and how long it rises from 20 dB under its peak and falls back
/// there, in samples into the recording.
struct Thud {
  bool found = false;
  double power = 0.0;
  int at = 0, rise = 0, fall = 0;
  /// Its pitch, where its power sits in its band on average in octaves.
  double hz = 0.0;
  /// The envelope its channel plays it with, fitted through the same filter
  /// and averages it was read through, see fitThud: the delay from the
  /// note's start, the attack and decay in seconds, and the amplitude of
  /// its sine, in the recording's units.
  double delay = 0.0, attack = 0.0, decay = 0.0, amplitude = 0.0;
  /// The same band's sound at the key-off, over what the partials make
  /// there, which the thud's channel swells to: its power, where it peaks
  /// and how long it takes to fall 20 dB. No power when there is none.
  double offPower = 0.0;
  int offAt = 0, offFall = 0;
  /// The key-off sound between partials k and k + 1, index k - 1, which
  /// the channel between them, on the root on partial 2, makes. No power
  /// where there is none.
  std::array<double, kNumHarmonics / 2> gapPower{};
  std::array<int, kNumHarmonics / 2> gapAt{}, gapFall{};
};

/// The envelope a thud's channel plays it with. `reading` is the thud as
/// read through `read`, which a burst of many pitches comes through with a
/// shape a single sine does not. So the channel's own sine at `hz` is put
/// through the same `read` and compared with it, rather than the thud's
/// timing being taken from the reading. Its attack and decay run through
/// half octaves from kShortestThudAttack and kShortestThudDecay, then
/// quarter octaves around the best, each placed so its reading peaks where
/// the recording's does, then up to kThudShiftSeconds either way, and no
/// sooner than the note. The one that matches best in decibels, with its
/// level free, where the reading is within 20 dB of its peak from `from` to
/// `to`, sets the delay, attack, decay and amplitude.
///
/// @param read  what the recording went through, from a signal to a reading
///              of its amplitude squared, the same length
template <typename Read>
void fitThud(Thud &thud, const std::vector<double> &reading, int from, int to,
             int noteStart, double hz, double sampleRate, const Read &read) {
  const int n = (int)reading.size();
  from = std::max(from, noteStart);
  to = std::min(to, n);

  if (to - from < 2 || hz <= 0.0)
    return;

  double peak = 0.0;
  int peakAt = from;

  for (int i = from; i < to; ++i)
    if (reading[(size_t)i] > peak) {
      peak = reading[(size_t)i];
      peakAt = i;
    }

  std::vector<int> at;
  std::vector<double> wanted;
  const int step = std::max(1, (int)std::lround(0.0005 * sampleRate));

  for (int i = from; i < to; i += step)
    if (reading[(size_t)i] >= 0.01 * peak) {
      at.push_back(i);
      wanted.push_back(10.0 * std::log10(reading[(size_t)i]));
    }

  if (at.size() < 4)
    return;

  const int shift = (int)std::lround(kThudShiftSeconds * sampleRate);
  const int length =
      to - noteStart + shift + (int)std::lround(0.1 * sampleRate);

  // Led in by silence, since a filter run both ways answers a little before
  // what it is given.
  const int pad = (int)std::lround(0.05 * sampleRate);
  double best = std::numeric_limits<double>::max();

  const auto tryOne = [&](double attack, double decay) {
    Envelope e;
    e.setSampleRate(sampleRate);
    e.configure(0.0f, (float)attack, (float)decay, 0.0f, 0.001f, 0.0f,
                (float)decay);
    e.noteOn(true);

    std::vector<float> tone((size_t)(pad + length), 0.0f);

    for (int i = 0; i < length; ++i)
      tone[(size_t)(pad + i)] =
          e.tick() *
          (float)std::sin(6.283185307179586 * hz * (double)i / sampleRate);

    const auto got = read(tone);
    const int gotPeak =
        (int)(std::max_element(got.begin(), got.end()) - got.begin()) - pad;

    // Started at the note's start, its reading peaks at gotPeak, so it
    // starts that much before the recording's peak.
    for (int d = -shift; d <= shift; d += step) {
      const int start = peakAt - noteStart - gotPeak + d;

      if (start < 0)
        continue;

      std::vector<double> apart(at.size());
      double mean = 0.0;

      for (size_t k = 0; k < at.size(); ++k) {
        const int i = at[k] - noteStart - start + pad;
        const double v = i >= 0 && i < pad + length ? got[(size_t)i] : 0.0;
        apart[k] = wanted[k] - 10.0 * std::log10(std::max(1.0e-30, v));
        mean += apart[k];
      }

      mean /= (double)at.size();
      double miss = 0.0;

      for (const double a : apart)
        miss += (a - mean) * (a - mean);

      if (miss < best) {
        best = miss;
        thud.delay = (double)start / sampleRate;
        thud.attack = attack;
        thud.decay = decay;
        thud.amplitude = std::sqrt(std::pow(10.0, mean / 10.0));
      }
    }
  };

  const double half = std::sqrt(2.0), quarter = std::pow(2.0, 0.25);

  for (double attack = kShortestThudAttack; attack <= kLongestThudAttack;
       attack *= half)
    for (double decay = kShortestThudDecay; decay <= kLongestThudDecay;
         decay *= half)
      tryOne(attack, decay);

  if (thud.amplitude <= 0.0)
    return;

  const double attack = thud.attack, decay = thud.decay;

  for (int ea = -1; ea <= 1; ++ea)
    for (int ed = -1; ed <= 1; ++ed)
      if (ea != 0 || ed != 0)
        tryOne(attack * std::pow(quarter, ea), decay * std::pow(quarter, ed));
}

/// The pitch of a thud in `low`, the recording under `topHz`, between
/// samples `from` and `to`: where its power sits on average in octaves,
/// from kLowestThudHz down an octave up to `topHz`, through a Hann window
/// over that span.
///
/// @returns hertz, or 0 when the span holds nothing
double thudPitch(const std::vector<float> &low, int from, int to,
                 double sampleRate, double topHz) {
  from = std::max(0, from);
  to = std::min((int)low.size(), std::max(to, from + 1));
  const int length = to - from;

  if (length < 8)
    return 0.0;

  size_t size = 1;

  while (size < (size_t)length * 4)
    size <<= 1;

  std::vector<Complex> spectrum(size, Complex(0.0, 0.0));

  for (int i = 0; i < length; ++i) {
    const double w =
        0.5 - 0.5 * std::cos(kTwoPi * ((double)i + 0.5) / (double)length);
    spectrum[(size_t)i] = Complex((double)low[(size_t)(from + i)] * w, 0.0);
  }

  fft(spectrum);

  const double binHz = sampleRate / (double)size;
  double sum = 0.0, weight = 0.0;

  for (size_t k = 1; k < size / 2; ++k) {
    const double hz = (double)k * binHz;

    if (hz < 0.5 * kLowestThudHz || hz > topHz)
      continue;

    const double power = std::norm(spectrum[k]);
    sum += power * std::log2(hz);
    weight += power;
  }

  return weight > 0.0 ? std::exp2(sum / weight) : 0.0;
}

/// A thump as the key goes down and a click as it comes up, read into the
/// noise channel's envelope and its key-off stage, over the hiss already
/// read in the gaps.
///
/// The partials are rendered on their own, at the recording's level and
/// lined up with its onset, and the recording's power is compared with the
/// render's, each averaged over exactly one period of the note, which
/// cancels the beating between harmonics whatever their phases. Where the
/// recording comes more than 3 dB above the partials, near the onset or the
/// key-off, what is over them is the burst. A thump must come within
/// kLeastBurstDb of the partials' peak, and a click within kLeastClickDb,
/// since the note may have died away by the time the key comes up. With a
/// click, the thump is looked for down to the click's floor and then above
/// the partials, where a key's knock stands alone. The channel sounds at the
/// onset, so a click with nothing there to match it is left out, and one
/// much louder than the onset is brought down to what it can be. Each
/// burst's colour comes from how it splits either side of 1 kHz.
///
/// @param keyOff        the key-off, in samples into `x`, or -1
/// @param noteStart     where the note starts, in samples into `x`
/// @param from, length  the steady part, which sets the render's level
/// @param loudest       the loudest partial's amplitude in the recording,
///                      whose channel the levels were measured against
/// @param loudestIndex  which partial that is
/// @param noiseHop      the step the hiss was read in, in seconds
/// @param thud          set to a thud under the pitch, see below, when the
///                      root is on partial 1
void readBursts(Result &result, const std::vector<float> &x, int keyOff,
                int noteStart, int from, int length, double loudest,
                int loudestIndex, double sampleRate, double noiseHop,
                Thud &thud) {
  const int n = (int)x.size();
  const int count = std::min(
      kNumHarmonics, (int)(std::min(kHighestComparedHz, 0.45 * sampleRate) /
                           result.fundamentalHz));

  if (count < 1 || length < 16 || noteStart >= n || loudest <= 0.0)
    return;

  SynthParams p;
  applyTo(result, p);
  p.noise.volume = 0.0f;
  p.global.safetyClip = false;

  const auto y = renderNote(p, sampleRate, result.fundamentalHz, n - noteStart,
                            keyOff >= 0 ? keyOff - noteStart : -1);
  std::vector<float> z((size_t)n, 0.0f);
  std::copy(y.begin(), y.end(), z.begin() + noteStart);

  const auto wanted =
      slotPowers(x, from, length, sampleRate, result.fundamentalHz,
                 result.stretchCents, count);
  const auto got = slotPowers(z, from, length, sampleRate, result.fundamentalHz,
                              result.stretchCents, count);
  double wantedSum = 0.0, gotSum = 0.0;

  for (int h = 0; h < count; ++h)
    if (p.osc[(size_t)h].volume > 0.0f) {
      wantedSum += wanted[(size_t)h];
      gotSum += got[(size_t)h];
    }

  if (gotSum <= 0.0 || wantedSum <= 0.0)
    return;

  const double gain2 = wantedSum / gotSum;

  // Power over one period, centred.
  const int period =
      std::max(1, (int)std::lround(sampleRate / result.fundamentalHz));
  const auto powerOf = [&](const std::vector<float> &s0, double scale) {
    std::vector<double> sum((size_t)n + 1, 0.0);

    for (int i = 0; i < n; ++i)
      sum[(size_t)i + 1] = sum[(size_t)i] + (double)s0[(size_t)i] *
                                                (double)s0[(size_t)i] * scale;

    std::vector<double> e((size_t)n, 0.0);

    for (int i = 0; i < n; ++i) {
      const int a = std::clamp(i - period / 2, 0, n);
      const int b = std::clamp(a + period, 0, n);
      e[(size_t)i] = (sum[(size_t)b] - sum[(size_t)a]) / (double)period;
    }

    return e;
  };

  const auto ex = powerOf(x, 1.0);
  auto ez = powerOf(z, gain2);
  int bestLag = 0;

  // Lined up on the onset. The note start is read from the attacks to
  // within a few milliseconds, which moves the render's onset against the
  // recording's by more than a short thump lasts.
  {
    const int reach = (int)std::lround(kAlignSeconds * sampleRate);
    const int a = std::max(0, noteStart - 2 * reach);
    const int b = std::min(n, noteStart + 6 * reach);
    double bestError = std::numeric_limits<double>::max();

    for (int lag = -reach; lag <= reach; ++lag) {
      double error = 0.0;

      for (int i = a; i < b; ++i) {
        const int j = i - lag;
        const double d =
            ex[(size_t)i] - (j >= 0 && j < n ? ez[(size_t)j] : 0.0);
        error += d * d;
      }

      if (error < bestError) {
        bestError = error;
        bestLag = lag;
      }
    }

    std::vector<float> moved((size_t)n, 0.0f);

    for (int i = 0; i < n; ++i) {
      const int j = i - bestLag;

      if (j >= 0 && j < n)
        moved[(size_t)i] = z[(size_t)j];
    }

    z = std::move(moved);
    ez = powerOf(z, gain2);
  }

  const double partialsPeak = *std::max_element(ez.begin(), ez.end());

  if (partialsPeak <= 0.0)
    return;

  // A thud under the pitch: what the recording has below kThudShare of the
  // pitch, where no partial sits, over what the partials' render leaks
  // there through the filter, onsets and all, by at least as much again.
  // The onset of a note whose attacks are faster than the render's leaves a
  // little there too, which passes within a period of the channel under the
  // pitch, too soon to be played as a tone. The thud takes that channel, on
  // a root on partial 2, when the partials above the 16th, which the root
  // leaves no channel for, sit kThudDroppedDb under the loudest together.
  if (result.rootPartial == 1 &&
      kThudShare * result.fundamentalHz >= kLowestThudHz) {
    const auto lowOf = [&](const std::vector<float> &s0) {
      std::vector<float> out(s0);

      // Eighth-order Butterworth, as four sections.
      for (const double q : {0.5098, 0.6013, 0.9000, 2.5629}) {
        dm::filters::Biquad f;
        dm::filters::lowPass(f, kThudShare * result.fundamentalHz, q,
                             sampleRate);

        for (auto &v : out)
          v = (float)f.run((double)v);
      }

      return out;
    };

    const auto low = lowOf(x);
    const auto lx = powerOf(low, 1.0);
    const auto lz = powerOf(lowOf(z), gain2);
    std::vector<double> under((size_t)n, 0.0);

    for (int i = 0; i < n; ++i)
      if (lx[(size_t)i] > 2.0 * lz[(size_t)i])
        under[(size_t)i] = lx[(size_t)i] - lz[(size_t)i];

    auto b = findBurst(under, noteStart,
                       noteStart + (int)std::lround(kThudSeconds * sampleRate));

    // It lasts as long as it stands over the render. Its rise and fall then
    // count all it has over the render, so the fall runs on while it comes
    // down through what the render leaks.
    const int lasts = b.rise + b.fall;

    if (b.at >= 0) {
      for (int i = 0; i < n; ++i)
        under[(size_t)i] = std::max(0.0, lx[(size_t)i] - lz[(size_t)i]);

      // A period of the pitch is shorter than one of the thud's own, whose
      // power then drops to nothing at each of its crossings, which would
      // end its fall at the first and its rise at the last. Its rise and
      // fall are read with those dips filled, by the highest power within a
      // quarter of a period of the lowest thud either way.
      const auto held = runningMax(
          under, (size_t)std::lround(0.25 * sampleRate / kLowestThudHz));
      const auto all = findBurst(held, b.at, b.at + 1);
      b.fall = all.fall;

      // Its rise is read from where it comes within 10 dB, since a slow
      // swell from far under it is the render's leak giving way, as a
      // straight rise in level that has a third of the way to go there.
      int j = b.at;

      while (j > 0 && held[(size_t)j - 1] > 0.1 * b.power)
        --j;

      b.rise = (int)std::lround((double)(b.at - j) / (1.0 - std::sqrt(0.1)));
    }
    double dropped = 0.0;

    for (int h = kNumHarmonics / 2; h < kNumHarmonics; ++h)
      dropped +=
          std::pow((double)result.partials[(size_t)h].level /
                       (double)result.partials[(size_t)loudestIndex].level,
                   2.0);

    const double share = 2.0 * b.power / (loudest * loudest);

    if (b.at >= 0 && toDb(std::sqrt(share)) >= kThudLeastDb &&
        lasts >= 2 * period &&
        10.0 * std::log10(dropped + 1.0e-30) < kThudDroppedDb) {
      thud.found = true;
      thud.power = b.power;
      thud.at = b.at;
      thud.rise = b.rise;
      thud.fall = b.fall;
      thud.hz = thudPitch(low, b.at - b.rise, b.at + b.fall, sampleRate,
                          kThudShare * result.fundamentalHz);

      // Its channel's envelope, fitted through a reading of the band that
      // keeps the thud's shape. Its channel sounds at its pitch, as far down
      // as an octave under the channel, a quarter of the pitch. The reading
      // is its amplitude squared, as a sine at that pitch has it: the signal
      // squared and its slope squared over the pitch's, which sum to the
      // same at every point of a cycle. The filter runs forward and back, so
      // every frequency in the band comes out where it went in, and steep
      // enough that the partials over the band stay far under the thud. It
      // is averaged over kThudSmoothSeconds, which smooths the beating of a
      // thud of more than one pitch.
      const double chHz = std::max(thud.hz, 0.25 * result.fundamentalHz);
      const double omega = 6.283185307179586 * chHz / sampleRate;
      const int box =
          std::max(1, (int)std::lround(kThudSmoothSeconds * sampleRate));
      const auto readThud = [&](const std::vector<float> &s0) {
        auto filtered = lowOf(s0);
        std::reverse(filtered.begin(), filtered.end());
        filtered = lowOf(filtered);
        std::reverse(filtered.begin(), filtered.end());

        const int m = (int)filtered.size();
        std::vector<double> sum((size_t)m + 1, 0.0), out((size_t)m);

        for (int i = 0; i < m; ++i) {
          const double slope = i > 0 && i + 1 < m
                                   ? 0.5 *
                                         ((double)filtered[(size_t)i + 1] -
                                          (double)filtered[(size_t)i - 1]) /
                                         omega
                                   : 0.0;
          sum[(size_t)i + 1] =
              sum[(size_t)i] +
              (double)filtered[(size_t)i] * (double)filtered[(size_t)i] +
              slope * slope;
        }

        for (int i = 0; i < m; ++i) {
          const int a = std::clamp(i - box / 2, 0, m);
          const int e = std::clamp(a + box, 0, m);
          out[(size_t)i] = (sum[(size_t)e] - sum[(size_t)a]) / (double)box;
        }

        return out;
      };

      fitThud(thud, readThud(x), b.at - b.rise, b.at + b.fall, noteStart, chHz,
              sampleRate, readThud);

      // A damper or a key coming up sounds in the band too, as the note's
      // partials do not, and the channel under the pitch is what can make
      // it.
      if (keyOff >= 0) {
        for (int i = 0; i < n; ++i)
          under[(size_t)i] = lx[(size_t)i] > 2.0 * lz[(size_t)i]
                                 ? lx[(size_t)i] - lz[(size_t)i]
                                 : 0.0;

        const int reachOff = (int)std::lround(kAlignSeconds * sampleRate);
        const auto off = findBurst(
            under, keyOff - reachOff,
            keyOff + (int)std::lround(kKeyOffSoundSeconds * sampleRate));

        // A key-off sound in a band stands kClackJump over what the
        // recording held there in the 50 ms before the key-off, in level, as
        // a click does, so a held note's partials, spread into the band by the
        // filter and coming down a little unlike the render's, are not
        // taken for one.
        const auto standsOut = [&](const std::vector<double> &band, int at) {
          const int heldTo = std::clamp(keyOff - reachOff, 1, n);
          const int heldFrom =
              std::max(0, heldTo - (int)std::lround(0.05 * sampleRate));
          std::vector<double> held(band.begin() + heldFrom,
                                   band.begin() + heldTo);
          const auto middle = held.begin() + (long)held.size() / 2;
          std::nth_element(held.begin(), middle, held.end());
          return band[(size_t)at] >= kClackJump * kClackJump * *middle;
        };

        if (off.at >= 0 && standsOut(lx, off.at)) {
          thud.offPower = off.power;
          thud.offAt = off.at;
          thud.offFall = off.fall;
        }

        // Between the partials the same: a key-off sound with a pitch of
        // its own, off the note's, over what the partials make there. Read
        // from the middle three fifths of each gap, over the key-off alone.
        const int sliceFrom =
            std::max(0, keyOff - (int)std::lround(0.3 * sampleRate));
        const int sliceTo =
            std::min(n, keyOff + (int)std::lround((kKeyOffSoundSeconds + 0.3) *
                                                  sampleRate));
        const double leastGap =
            partialsPeak * std::pow(10.0, kLeastClickDb / 10.0);

        for (int k = 1; k <= kNumHarmonics / 2 - 1 && sliceTo > sliceFrom;
             ++k) {
          const double lo = ((double)k + 0.2) * result.fundamentalHz;
          const double hi = ((double)k + 0.8) * result.fundamentalHz;

          if (hi >= 0.45 * sampleRate)
            break;

          const auto bandOf = [&](const std::vector<float> &s0) {
            std::vector<float> out((size_t)n, 0.0f);
            std::array<dm::filters::Biquad, 8> f;

            for (size_t j = 0; j < 4; ++j) {
              const double q =
                  std::array<double, 4>{0.5098, 0.6013, 0.9000, 2.5629}[j];
              dm::filters::highPass(f[j], lo, q, sampleRate);
              dm::filters::lowPass(f[j + 4], hi, q, sampleRate);
            }

            for (int i = sliceFrom; i < sliceTo; ++i) {
              double v = (double)s0[(size_t)i];

              for (auto &g : f)
                v = g.run(v);

              out[(size_t)i] = (float)v;
            }

            return out;
          };

          const auto bx = powerOf(bandOf(x), 1.0);
          const auto bz = powerOf(bandOf(z), gain2);

          for (int i = 0; i < n; ++i)
            under[(size_t)i] =
                i >= keyOff - reachOff && bx[(size_t)i] > 2.0 * bz[(size_t)i]
                    ? bx[(size_t)i] - bz[(size_t)i]
                    : 0.0;

          const auto g = findBurst(
              under, keyOff - reachOff,
              keyOff + (int)std::lround(kKeyOffSoundSeconds * sampleRate));

          if (g.at >= 0 && g.power >= leastGap && standsOut(bx, g.at)) {
            // Its fall is the recording's in the gap, since the skirts of
            // the partials' own key-off swells, spread there by the filter,
            // soon cover what stands over them.
            for (int i = g.at; i < sliceTo; ++i)
              under[(size_t)i] = bx[(size_t)i];

            thud.gapPower[(size_t)k - 1] = g.power;
            thud.gapAt[(size_t)k - 1] = g.at;
            thud.gapFall[(size_t)k - 1] = findBurst(under, g.at, g.at + 1).fall;
          }
        }
      }
    }
  }

  std::vector<double> excess((size_t)n, 0.0);

  for (int i = 0; i < n; ++i)
    if (ex[(size_t)i] > 2.0 * ez[(size_t)i])
      excess[(size_t)i] = ex[(size_t)i] - ez[(size_t)i];

  const int reach = (int)std::lround(kAlignSeconds * sampleRate);
  const double least = partialsPeak * std::pow(10.0, kLeastBurstDb / 10.0);

  auto thump =
      findBurst(excess, noteStart - reach,
                noteStart + (int)std::lround(kThumpPeakSeconds * sampleRate));
  auto click = keyOff >= 0
                   ? findBurst(excess, keyOff - reach,
                               keyOff + (int)std::lround(kKeyOffSoundSeconds *
                                                         sampleRate))
                   : Burst{};

  // A burst lasts at least a quarter of a period through the period's
  // average, which spreads it over a whole one, and falls within
  // kLongestBurstSeconds. One that peaks in the last tenth of where it is
  // looked for is still rising, which a slow mismatch does.
  const auto real = [&](const Burst &b, int start, int end, double floor) {
    return b.at >= 0 && b.power >= floor && b.at < end - (end - start) / 10 &&
           4 * b.fall >= period &&
           b.fall <= (int)std::lround(kLongestBurstSeconds * sampleRate);
  };

  const int thumpEnd =
      noteStart + (int)std::lround(kThumpPeakSeconds * sampleRate);
  const int clickEnd =
      keyOff + (int)std::lround(kKeyOffSoundSeconds * sampleRate);

  const double leastClick = partialsPeak * std::pow(10.0, kLeastClickDb / 10.0);

  // What the channel under the pitch and the channels between the partials
  // make at the key-off is not the noise channel's to make as well.
  if (click.at >= 0 && thud.found) {
    double made = thud.offPower;

    for (const double g : thud.gapPower)
      made += g;

    click.power = std::max(0.0, click.power - made);
  }

  if (!real(click, keyOff - reach, std::min(n, clickEnd), leastClick))
    click = Burst{};

  // A key-off sound stands kClackJump over what the recording held in the 50
  // ms before the key-off, so a held note's own tail, coming down slower than
  // the partials do, is not taken for one.
  if (click.at >= 0 && keyOff >= 0) {
    const int heldTo = std::clamp(keyOff - reach, 0, n);
    const int heldFrom =
        std::max(0, heldTo - (int)std::lround(0.05 * sampleRate));

    if (heldTo > heldFrom) {
      std::vector<double> held(ex.begin() + heldFrom, ex.begin() + heldTo);
      const auto middle = held.begin() + (long)held.size() / 2;
      std::nth_element(held.begin(), middle, held.end());

      if (click.power < kClackJump * *middle)
        click = Burst{};
    }
  }

  // An instrument whose key sounds as it comes up sounds as it goes down
  // too, so with a click the thump is looked for down to the click's floor.
  // A click with no thump and no hiss is left out, since the channel would
  // sound at the onset too.
  if (!real(thump, noteStart - reach, std::min(n, thumpEnd),
            click.at >= 0 ? leastClick : least))
    thump = Burst{};

  // The period's average spreads a strike's click as far after its peak as
  // before it, so what lasts longer after it than it took to rise is
  // something else, such as the tones of a struck bar that no channel
  // plays, which a noise would only stand in for. The burst falls in its
  // rise, its power is what stands over what holds through the rest of the
  // fall, and its length is what is left once the half period the average
  // spreads it by is taken off, as for the rise.
  //
  // One that rises for longer than it falls holds and then stops, as a key
  // going down does for a few tens of milliseconds, and its loudest point is
  // wherever on it a ripple happens to be highest. It counts from where it
  // first comes within 3 dB of that after the onset, however far its ripples
  // dip on the way, and lasts to where it stops, or else the channel swells
  // all through it and is cut off at its end.
  const auto trimStrike = [&](Burst &b, const std::vector<double> &over) {
    if (b.at < 0)
      return;

    if (b.rise > b.fall) {
      const int end = b.at + b.fall;
      int arrival = b.at;

      for (int i = std::max(0, noteStart - reach); i < b.at; ++i)
        if (over[(size_t)i] >= 0.5 * b.power) {
          arrival = i;
          break;
        }

      int j = arrival;

      while (j > 0 && over[(size_t)j - 1] > 0.01 * b.power)
        --j;

      b.rise = arrival - j;
      b.fall = std::max(0, end - arrival - period / 2);
      b.at = arrival;
      return;
    }

    if (b.fall > b.rise) {
      std::vector<double> held(over.begin() + std::min(n, b.at + b.rise),
                               over.begin() + std::min(n, b.at + b.fall));

      if (!held.empty()) {
        const auto middle = held.begin() + (long)held.size() / 2;
        std::nth_element(held.begin(), middle, held.end());
        b.power = std::max(b.power - *middle, kLeastStrikeShare * b.power);
      }

      b.fall = b.rise;
    }

    b.fall = std::max(0, b.fall - period / 2);
  };

  trimStrike(thump, excess);

  // A key's knock or click at the onset is mostly above the partials, where
  // they rise with it and hide it in the whole band. Above the highest
  // partial within 40 dB of the loudest, it stands alone. It is taken down
  // to kLeastKnockDb with a click at the key-off to match, and to
  // kLeastHighThumpDb without.
  int top = 0;

  for (int h = 0; h < count; ++h)
    if (result.partials[(size_t)h].level >= 0.01 * loudest)
      top = h;

  const double cutoff = std::clamp(result.fundamentalHz * ((double)top + 1.5),
                                   kLowestKnockHz, 0.4 * sampleRate);
  const auto highOf = [&](const std::vector<float> &s0) {
    std::vector<float> out(s0);

    // Fourth-order Butterworth, as two sections.
    for (const double q : {0.5412, 1.3066}) {
      dm::filters::Biquad f;
      dm::filters::highPass(f, cutoff, q, sampleRate);

      for (auto &v : out)
        v = (float)f.run((double)v);
    }

    return out;
  };
  const auto hx = powerOf(highOf(x), 1.0);

  // The hiss is read in steps of noiseHop, too coarse for an attack shorter
  // than one. Above the partials the recording has the hiss alone, so an
  // attack that short is read again there, from where the power rises from
  // 20 dB under its first peak, less the half period the period's average
  // spreads it by. It is only ever shortened.
  if (result.noise.level > 0.0f && result.noise.attack < noiseHop) {
    const auto rise = findBurst(hx, noteStart - reach, thumpEnd);

    if (rise.at >= 0)
      result.noise.attack = (float)std::min(
          (double)result.noise.attack,
          std::max((double)kShortestAttack,
                   std::max(0.0, (double)rise.rise - 0.5 * (double)period) /
                       sampleRate));
  }

  // With no thump over the partials, a hit at the start of the hiss is the
  // burst at the onset, on top of the hiss's own envelope, and no knock is
  // read over it.
  if (thump.at < 0)
    readHit(result, x, z, gain2, cutoff, noteStart,
            keyOff >= 0
                ? keyOff
                : noteStart + (int)std::lround(kHitSeconds * sampleRate),
            sampleRate);

  if (thump.at < 0 && result.noiseHitDepth <= 0.0f) {
    const double leastKnock =
        partialsPeak *
        std::pow(10.0,
                 (click.at >= 0 ? kLeastKnockDb : kLeastHighThumpDb) / 10.0);
    const auto hz = powerOf(highOf(z), gain2);
    std::vector<double> high((size_t)n, 0.0);

    for (int i = 0; i < n; ++i)
      if (hx[(size_t)i] > 2.0 * hz[(size_t)i])
        high[(size_t)i] = hx[(size_t)i] - hz[(size_t)i];

    thump = findBurst(high, noteStart - reach, thumpEnd);

    // The partials take nothing from it here, so its level is what the
    // recording has, however quiet, and its rise counts towards its length.
    const int end = std::min(n, thumpEnd);

    // Its power stands kClackJump over what the recording holds in the band
    // over the 100 ms after it, so a hiss there, which rises with the note,
    // is not taken for it.
    double after = 0.0;
    {
      const int heldFrom = std::min(n, thumpEnd);
      const int heldTo =
          std::min(n, heldFrom + (int)std::lround(0.1 * sampleRate));

      if (heldTo > heldFrom) {
        std::vector<double> held(hx.begin() + heldFrom, hx.begin() + heldTo);
        const auto middle = held.begin() + (long)held.size() / 2;
        std::nth_element(held.begin(), middle, held.end());
        after = *middle;
      }
    }

    if (!(thump.at >= 0 && thump.power >= leastKnock &&
          thump.power >= kClackJump * after &&
          thump.at < end - (end - (noteStart - reach)) / 10 &&
          4 * (thump.rise + thump.fall) >= period &&
          thump.fall <= (int)std::lround(kLongestBurstSeconds * sampleRate)))
      thump = Burst{};

    trimStrike(thump, high);
  }

  if (thump.at < 0 && click.at < 0)
    return;

  // In the faders' units: the noise channel at a reading of one puts out
  // noiseRms of the colour, and the loudest partial's channel was one before
  // the character moved it.
  auto &c = result.noise;
  const bool hiss = c.level > 0.0f;

  // The bursts' colour, from how their power splits either side of the
  // noise channel's own split, against how each colour splits there.
  double burstColour = 0.5;
  {
    const double a = 1.0 - std::exp(-kTwoPi * kNoiseTiltHz / sampleRate);
    const auto split = [&](const std::vector<float> &s0,
                           std::vector<float> &low, std::vector<float> &high) {
      low.assign(s0.size(), 0.0f);
      high.assign(s0.size(), 0.0f);
      double state = 0.0;

      for (size_t i = 0; i < s0.size(); ++i) {
        state += a * ((double)s0[i] - state);
        low[i] = (float)state;
        high[i] = (float)((double)s0[i] - state);
      }
    };

    std::vector<float> xl, xh, zl, zh;
    split(x, xl, xh);
    split(z, zl, zh);
    const auto exl = powerOf(xl, 1.0), exh = powerOf(xh, 1.0);
    const auto ezl = powerOf(zl, gain2), ezh = powerOf(zh, gain2);
    double low = 0.0, high = 0.0;

    for (const auto *b : {&thump, &click})
      if (b->at >= 0)
        for (int i = std::max(0, b->at - period);
             i < std::min(n, b->at + b->fall); ++i) {
          low += std::max(0.0, exl[(size_t)i] - ezl[(size_t)i]);
          high += std::max(0.0, exh[(size_t)i] - ezh[(size_t)i]);
        }

    if (low > 0.0 && high > 0.0) {
      double bestMiss = std::numeric_limits<double>::max();

      for (int k = 0; k <= 100; ++k) {
        const double colour = (double)k / 100.0;
        double modelLow = 0.0, modelHigh = 0.0;

        for (int j = 0; j < 256; ++j) {
          const double hz = ((double)j + 0.5) / 256.0 * 0.5 * sampleRate;
          const auto lp = noiseLowpass(hz, sampleRate);
          const double power = noisePower(lp, colour);
          modelLow += power * std::norm(lp);
          modelHigh += power * std::norm(1.0 - lp);
        }

        const double miss =
            std::abs(std::log(low / high) - std::log(modelLow / modelHigh));

        if (miss < bestMiss) {
          bestMiss = miss;
          burstColour = colour;
        }
      }
    }
  }

  // The channel takes the colour of whichever is louder, the bursts or the
  // hiss.
  const double hissPower =
      hiss ? std::pow((double)c.level /
                          (double)result.partials[(size_t)loudestIndex].level *
                          loudest *
                          noiseRms((double)result.noiseColour, sampleRate),
                      2.0)
           : 0.0;

  // The channel peaks at its onset and its key-off level stops at 100%, so a
  // key-off sound can be no louder than the onset. One louder than that by
  // more than kMostClickOverOnset is played as loud as it can be, and one
  // with nothing at the onset is left out.
  const double onsetPower = std::max(thump.power, hissPower);

  if (click.at >= 0 && onsetPower <= 0.0) {
    click = Burst{};

    if (thump.at < 0 && !hiss)
      return;
  }

  click.power = std::min(click.power, kMostClickOverOnset * onsetPower);

  const double colour = std::max(thump.power, click.power) > hissPower
                            ? burstColour
                            : (double)result.noiseColour;
  const double perAmplitude =
      (double)result.partials[(size_t)loudestIndex].level / loudest /
      noiseRms(colour, sampleRate);
  const double thumpLevel = std::sqrt(thump.power) * perAmplitude;
  const double clickLevel = std::sqrt(click.power) * perAmplitude;

  // A fall of 20 dB in power is half the 40 dB a time to within 1% covers.
  const auto toWithinOnePercent = [&](int fall) {
    return std::clamp(2.0 * (double)fall / sampleRate, kShortestDecay,
                      kLongestDecay);
  };

  // The hiss at its peak and while the key is held, as levels in the
  // colour the channel now has, which the thump decays to.
  const double hissLevel =
      hiss
          ? (double)c.level * noiseRms((double)result.noiseColour, sampleRate) /
                noiseRms(colour, sampleRate)
          : 0.0;
  const double heldLevel = hissLevel * (double)c.sustain;
  const double fader = std::max({hissLevel, thumpLevel, clickLevel});

  if (!hiss)
    c = Channel{};

  result.noiseColour = (float)colour;

  if (thumpLevel > hissLevel) {
    // It starts where it rises from 20 dB under its peak, and rises in what
    // that takes less the half period the period's average spreads it by.
    const double rise =
        std::max(0.0, (double)thump.rise - 0.5 * (double)period) / sampleRate;
    c.delay = (float)std::clamp(
        (double)(thump.at - noteStart) / sampleRate - rise, 0.0, kLongestDelay);
    c.attack = (float)std::max((double)kShortestAttack, rise);
    c.decay = (float)toWithinOnePercent(thump.fall);
    c.sustain = (float)std::clamp(heldLevel / fader, 0.0, 1.0);
  } else {
    c.sustain = (float)std::clamp(heldLevel / fader, 0.0, 1.0);
  }

  if (click.at >= 0) {
    c.offLevel = (float)std::clamp(clickLevel / fader, 0.0, 1.0);
    c.swell = (float)std::max(0.001, (double)std::max(0, click.at - keyOff) /
                                         sampleRate);
    c.release = (float)toWithinOnePercent(click.fall);
  }

  c.level = (float)fader;
}

/// A steady wobble found in a reading: y = amplitude * cos(2 pi hz t + phase),
/// t in seconds into the recording.
struct Wave {
  double hz = 0.0, amplitude = 0.0, phase = 0.0;
  /// The share of what is left once the trend is taken out that the wave
  /// explains, 0 to 1.
  double explains = 0.0;
};

Wave findWave(const std::vector<double> &seconds, const std::vector<double> &y,
              double from, double to, int trendOrder,
              double slowestHz = kSlowestWobbleHz, double onlyHz = 0.0);

/// How the pitch and loudness of a note move, read on the way through
/// analyseOnce for the vibrato and tremolo. Times are seconds into the
/// recording as given, one reading every kMotionStride frames.
struct Motion {
  std::vector<double> seconds;
  /// The pitch, in cents from the partials' own frequencies, as the mean over
  /// the partials weighted by their power.
  std::vector<double> cents;
  /// The partials' summed power, as an amplitude.
  std::vector<double> total;
  /// The part of the note that is held: after the attacks and before the
  /// key-off, while it stays within 20 dB of its peak.
  double heldFrom = 0.0, heldTo = 0.0;
};

/// The peak within `reach` of `expected` in a spectrum, when there is one: the
/// highest bin there, away from either end of the range, where it would be
/// the slope of a neighbour, and standing kProminenceDb over the median
/// within `around` of it, or else it is noise. Its frequency is read between
/// bins.
bool peakNear(const std::vector<double> &magnitude, double binHz,
              double expected, double reach, double around, double &hz,
              double &strength) {
  const auto lo = (size_t)std::max(1.0, (expected - reach) / binHz);
  const auto hi =
      std::min(magnitude.size() - 2, (size_t)((expected + reach) / binHz));

  if (magnitude.size() < 4 || hi <= lo + 2)
    return false;

  size_t at = lo;

  for (size_t k = lo; k <= hi; ++k)
    if (magnitude[k] > magnitude[at])
      at = k;

  if (at == lo || at == hi || magnitude[at] <= 0.0)
    return false;

  const auto aroundLo = (size_t)std::max(1.0, (expected - around) / binHz);
  const auto aroundHi =
      std::min(magnitude.size() - 1, (size_t)((expected + around) / binHz));
  std::vector<double> near(magnitude.begin() + (long)aroundLo,
                           magnitude.begin() + (long)aroundHi + 1);
  std::nth_element(near.begin(), near.begin() + (long)near.size() / 2,
                   near.end());

  if (toDb(magnitude[at] / std::max(1.0e-300, near[near.size() / 2])) <
      kProminenceDb)
    return false;

  const double a = std::log(std::max(1.0e-300, magnitude[at - 1]));
  const double b = std::log(magnitude[at]);
  const double c = std::log(std::max(1.0e-300, magnitude[at + 1]));
  const double denominator = a - 2.0 * b + c;
  const double offset = std::abs(denominator) > 1.0e-12
                            ? std::clamp(0.5 * (a - c) / denominator, -0.5, 0.5)
                            : 0.0;

  hz = ((double)at + offset) * binHz;
  strength = magnitude[at];
  return true;
}

/// The partials found in a spectrum, peak by peak from `root` up, each looked
/// for where the series so far puts it, and the series fitted through them.
struct SeriesSearch {
  std::vector<Peak> peaks;
  std::array<double, kNumHarmonics> partialHz{};
  std::array<bool, kNumHarmonics> found{};
  SeriesFit series;
};

SeriesSearch searchSeries(const std::vector<double> &magnitude, double binHz,
                          double topHz, double fundamentalHz, int root) {
  SeriesSearch out;
  auto &peaks = out.peaks;
  auto &partialHz = out.partialHz;
  auto &found = out.found;
  auto &series = out.series;
  series.fundamentalHz = fundamentalHz;
  double strongest = 0.0;

  for (int h = 1; h <= kNumHarmonics; ++h) {
    const double nh = (double)h;
    const double expected =
        nh * series.fundamentalHz *
        std::sqrt(std::max(1.0e-9,
                           1.0 + stiffnessFor(series.stretchCents) * nh * nh));

    partialHz[(size_t)h - 1] = expected;

    if (expected >= topHz || h < root)
      continue;

    double hz = 0.0, strength = 0.0;

    if (!peakNear(magnitude, binHz, expected, 0.25 * series.fundamentalHz,
                  0.25 * series.fundamentalHz, hz, strength))
      continue;

    strongest = std::max(strongest, strength);

    if (strength < strongest * std::pow(10.0, kQuietestPartialDb / 20.0))
      continue;

    peaks.push_back({h, hz, strength});
    partialHz[(size_t)h - 1] = hz;
    found[(size_t)h - 1] = true;

    series = fitSeries(peaks, peaks.size() >= 4);
  }

  return out;
}

/// How much of a tone a Hann window lets through, `bins` of its own
/// bandwidth, one over its length, away from where it is tuned.
double hannResponse(double bins) {
  const double x = std::abs(bins);

  if (x < 1.0e-9)
    return 1.0;

  if (std::abs(x - 1.0) < 1.0e-9)
    return 0.5;

  return std::abs(std::sin(kPi * x) / (kPi * x * (1.0 - x * x)));
}

/// Takes out of `found` each partial whose own energy over the note, up to
/// the key-off, is less than kOverLeakDb over what the others leak into the
/// window it is read through, from their own envelopes. The window cancels a
/// neighbour a whole spacing away, but a faint peak found off its place,
/// nearer a loud one, reads that one in its place, and for as long as it
/// sounds.
void dropLeaked(const std::array<std::vector<double>, kNumHarmonics> &envelopes,
                const std::array<double, kNumHarmonics> &partialHz,
                const std::array<int, kNumHarmonics> &lengths,
                std::array<bool, kNumHarmonics> &found, int keyOffFrame,
                double sampleRate) {
  const auto before = found;

  for (size_t h = 0; h < kNumHarmonics; ++h) {
    if (!before[h] || envelopes[h].empty())
      continue;

    std::array<double, kNumHarmonics> through{};

    for (size_t j = 0; j < kNumHarmonics; ++j)
      if (j != h && before[j] && !envelopes[j].empty())
        through[j] = hannResponse((partialHz[j] - partialHz[h]) *
                                  (double)lengths[h] / sampleRate);

    const size_t end = keyOffFrame >= 0
                           ? std::min(envelopes[h].size(), (size_t)keyOffFrame)
                           : envelopes[h].size();
    double own = 0.0, leaked = 0.0;

    for (size_t f = 0; f < end; ++f) {
      own += envelopes[h][f] * envelopes[h][f];

      for (size_t j = 0; j < kNumHarmonics; ++j)
        if (through[j] > 0.0 && f < envelopes[j].size()) {
          const double v = envelopes[j][f] * through[j];
          leaked += v * v;
        }
    }

    if (own < leaked * std::pow(10.0, kOverLeakDb / 10.0))
      found[h] = false;
  }
}

/// A windowed spectrum's magnitudes, padded four times over.
std::vector<double>
magnitudes(const float *x, const std::vector<double> &window, size_t &size) {
  const auto length = (int)window.size();
  size = 1;

  while (size < (size_t)length * 4)
    size <<= 1;

  std::vector<Complex> spectrum(size, Complex(0.0, 0.0));

  for (int i = 0; i < length; ++i)
    spectrum[(size_t)i] = Complex((double)x[i] * window[(size_t)i], 0.0);

  fft(spectrum);
  std::vector<double> magnitude(size / 2);

  for (size_t k = 0; k < size / 2; ++k)
    magnitude[k] = std::abs(spectrum[k]);

  return magnitude;
}

/// Looks again in the spectrum of the strike for each partial from `root` up
/// the steady part did not show, where the series puts it, and takes it when
/// a peak stands there within kStrikeQuietestDb of the strike's loudest. A
/// struck bar's tone that lands on a channel may be gone before the steady
/// part starts. Such a tone's skirts are wide, so it is judged against the
/// median over a whole spacing either side. The series stays as the steady
/// part placed it.
void findAtStrike(const std::vector<double> &strike, double binHz, double topHz,
                  int root, SeriesSearch &search) {
  if (strike.empty() || search.peaks.empty())
    return;

  const double loudest = *std::max_element(strike.begin(), strike.end());
  const double b = stiffnessFor(search.series.stretchCents);
  const double f = search.series.fundamentalHz;

  for (int h = root; h <= kNumHarmonics; ++h) {
    if (search.found[(size_t)h - 1])
      continue;

    const double nh = (double)h;
    const double expected =
        nh * f * std::sqrt(std::max(1.0e-9, 1.0 + b * nh * nh));
    double hz = 0.0, strength = 0.0;

    if (expected >= topHz ||
        !peakNear(strike, binHz, expected, 0.25 * f, f, hz, strength) ||
        strength < loudest * std::pow(10.0, kStrikeQuietestDb / 20.0))
      continue;

    search.peaks.push_back({h, hz, strength});
    search.partialHz[(size_t)h - 1] = hz;
    search.found[(size_t)h - 1] = true;
  }
}

/// The spectrum of the strike: the first kStrikeSeconds after the onset,
/// through the falling half of a Hann window, since what a strike sets
/// ringing is loudest at once and may be gone in a tenth of a second. Empty
/// when the recording is too short.
std::vector<double> strikeSpectrum(const std::vector<float> &x, int onset,
                                   double sampleRate, double &binHz) {
  const int length = std::min((int)x.size() - onset,
                              (int)std::lround(kStrikeSeconds * sampleRate));

  if (length < 64)
    return {};

  std::vector<double> window((size_t)length);

  for (int i = 0; i < length; ++i)
    window[(size_t)i] = 0.5 + 0.5 * std::cos(kPi * (double)i / (double)length);

  size_t size = 0;
  auto magnitude = magnitudes(x.data() + onset, window, size);
  binHz = sampleRate / (double)size;
  return magnitude;
}

/// A tone of the strike: where it is, its power, and whether it stands
/// kClearToneDb over the median of the spectrum within a quarter of the
/// pitch either way, in the strike or in the steady part, as a ringing
/// tone does and a peak of noise does not.
struct StrikeTone {
  double hz = 0.0;
  double power = 0.0;
  bool clear = false;
};

/// The tones of the strike, loudest first: the peaks within kRootQuietestDb
/// of the loudest, from kLowestToneShare of the lowest channel of the
/// highest root up to `reachHz`, each the loudest bin within
/// kPeakNeighbourhood of the pitch either way.
std::vector<StrikeTone> strikeTones(const std::vector<double> &magnitude,
                                    double binHz,
                                    const std::vector<double> &steady,
                                    double steadyBinHz, double pitchHz,
                                    double reachHz) {
  std::vector<StrikeTone> tones;

  if (magnitude.empty())
    return tones;

  const auto neighbourhood =
      std::max<size_t>(2, (size_t)(kPeakNeighbourhood * pitchHz / binHz));
  std::vector<double> near;

  // How far the loudest bin within kClearToneCents of `hz` stands over the
  // median within a quarter of the pitch either way, when it is within
  // kRootQuietestDb of the spectrum's loudest, where a peak is more than a
  // loud partial's skirt between its nulls.
  const auto standsOver = [&near, pitchHz](const std::vector<double> &spectrum,
                                           double bin, double hz) {
    if (spectrum.size() < 3)
      return 0.0;

    const double loudestBin =
        *std::max_element(spectrum.begin() + 1, spectrum.end());

    const double spread = std::exp2(kClearToneCents / 1200.0);
    const auto last = spectrum.size() - 1;
    const auto lo = std::min(last, (size_t)(hz / spread / bin));
    const auto hi = std::min(last, (size_t)std::ceil(hz * spread / bin));
    size_t peak = lo;

    for (size_t k = lo; k <= hi; ++k)
      if (spectrum[k] > spectrum[peak])
        peak = k;

    if (spectrum[peak] < loudestBin * std::pow(10.0, kRootQuietestDb / 20.0))
      return 0.0;

    const auto around = std::max<size_t>(2, (size_t)(0.25 * pitchHz / bin));
    near.assign(spectrum.begin() + (long)(peak > around ? peak - around : 0),
                spectrum.begin() + (long)std::min(last, peak + around) + 1);
    std::nth_element(near.begin(), near.begin() + (long)near.size() / 2,
                     near.end());
    return toDb(spectrum[peak] / std::max(1.0e-300, near[near.size() / 2]));
  };
  const auto last = std::min(magnitude.size() - 1, (size_t)(reachHz / binHz));
  double loudest = 0.0;

  for (size_t k = 1; k <= last; ++k)
    loudest = std::max(loudest, magnitude[k]);

  const auto first =
      (size_t)(kLowestToneShare * pitchHz / (double)kRoots.back() / binHz);

  for (size_t k = std::max<size_t>(1, first); k <= last; ++k) {
    if (magnitude[k] < loudest * std::pow(10.0, kRootQuietestDb / 20.0))
      continue;

    const size_t lo = k > neighbourhood ? k - neighbourhood : 0;
    const size_t hi = std::min(magnitude.size() - 1, k + neighbourhood);
    bool top = true;

    for (size_t j = lo; j <= hi && top; ++j)
      top = j == k || magnitude[j] < magnitude[k] ||
            (exactly(magnitude[j], magnitude[k]) && j > k);

    if (!top)
      continue;

    const double hz = (double)k * binHz;
    const bool clear = standsOver(magnitude, binHz, hz) >= kClearToneDb ||
                       standsOver(steady, steadyBinHz, hz) >= kClearToneDb;
    tones.push_back({hz, magnitude[k] * magnitude[k], clear});
  }

  std::stable_sort(tones.begin(), tones.end(),
                   [](const StrikeTone &a, const StrikeTone &b) {
                     return a.power > b.power;
                   });
  return tones;
}

/// What a channel plays: nothing yet, a partial on its place, or a tone
/// off it that its pitch shape moves it to.
enum class Holds { Nothing, Partial, Tone };

/// Which channel each of `tones`, loudest first, takes: the one whose place
/// in `places` lies nearest it, when the tone is within kCaughtCents of that
/// place and no tone off it holds the channel, or when nothing holds the
/// channel yet and a clear tone is within `mostShiftCents` of the place.
/// `holds` says what each channel plays and is kept up to date. -1 for a
/// tone no channel takes.
std::vector<int> channelsFor(const std::vector<StrikeTone> &tones,
                             const std::array<double, kNumHarmonics> &places,
                             std::array<Holds, kNumHarmonics> &holds,
                             double mostShiftCents) {
  std::vector<int> taken(tones.size(), -1);

  for (size_t i = 0; i < tones.size(); ++i) {
    size_t nearest = 0;
    double cents = 0.0;

    for (size_t h = 0; h < kNumHarmonics; ++h) {
      const double c = 1200.0 * std::log2(tones[i].hz / places[h]);

      if (h == 0 || std::abs(c) < std::abs(cents)) {
        nearest = h;
        cents = c;
      }
    }

    auto &held = holds[nearest];

    if (held != Holds::Tone && std::abs(cents) <= kCaughtCents) {
      if (held == Holds::Nothing)
        held = Holds::Partial;
      taken[i] = (int)nearest;
    } else if (held == Holds::Nothing && tones[i].clear &&
               std::abs(cents) <= mostShiftCents) {
      held = Holds::Tone;
      taken[i] = (int)nearest;
    }
  }

  return taken;
}

/// The stretch, in cents on the 32nd partial, that keeps every partial
/// where it is when each moves `spread` channels up and the fundamental
/// that many times down.
double spreadStretch(double stretchCents, int spread) {
  const double q = (double)spread;
  const double b = stiffnessFor(stretchCents) / (q * q);
  return 600.0 * std::log2(1.0 + b * (double)(kNumHarmonics * kNumHarmonics));
}

/// Moves partial n of a series to channel n * `spread`, with the fundamental
/// that many times down and the stretch that keeps each where it is. The
/// channels between are left to be found or placed.
void spreadSeries(SeriesSearch &search, int spread) {
  if (spread <= 1)
    return;

  const auto partialHz = search.partialHz;
  const auto found = search.found;
  search.partialHz = {};
  search.found = {};

  for (int n = 1; n * spread <= kNumHarmonics; ++n) {
    search.partialHz[(size_t)(n * spread - 1)] = partialHz[(size_t)n - 1];
    search.found[(size_t)(n * spread - 1)] = found[(size_t)n - 1];
  }

  for (auto &peak : search.peaks)
    peak.number *= spread;

  search.series.stretchCents =
      spreadStretch(search.series.stretchCents, spread);
  search.series.fundamentalHz /= (double)spread;
}

/// Which partials the note's own pitch sits on: the one its series is
/// searched from, and the one it ends on once the partials are spread to
/// leave channels free between them, each one of kRoots.
struct Root {
  int series = 1;
  int channels = 1;
};

/// Which partial the note's own pitch sits on. A struck bar or bell has
/// tones between the harmonics, which no channel plays where they are, so
/// with the pitch on a higher partial the channels sit closer and catch
/// them, the ones under it left to the thump. Read from the spectrum of the
/// strike, since such tones are loudest there, first with the tones up to as
/// high as the highest root reaches caught only on a channel's place: the
/// series is searched from a higher root when the root before it misses
/// kRootAudibleMissDb or more of their power and the higher one misses at
/// least kRootGainDb less. Then with every clear tone, one that rings,
/// caught by a channel off its place too (see channelsFor), the ones over
/// the top channel counting against it: the partials are spread to every
/// other channel when the root chosen misses kShiftedMissDb or more and
/// twice it at least kShiftedGainDb less. Only once, since each spread
/// halves how high the channels reach.
Root chooseRoot(const std::vector<double> &magnitude, double binHz,
                const std::vector<double> &steady, double steadyBinHz,
                double pitchHz, double topHz) {
  // The share of the tones' power that channels on the places each series
  // puts them, fundamental and stretch, catch least of.
  const auto missedBy = [](const std::vector<StrikeTone> &tones,
                           const std::vector<SeriesFit> &fits,
                           double mostShiftCents) {
    double total = 0.0;

    for (const auto &tone : tones)
      total += tone.power;

    if (total <= 0.0)
      return -1.0;

    double caught = 0.0;

    for (const auto &fit : fits) {
      const double b = stiffnessFor(fit.stretchCents);
      std::array<double, kNumHarmonics> places{};

      for (size_t h = 0; h < kNumHarmonics; ++h) {
        const auto nh = (double)(h + 1);
        places[h] = nh * fit.fundamentalHz *
                    std::sqrt(std::max(1.0e-9, 1.0 + b * nh * nh));
      }

      std::array<Holds, kNumHarmonics> holds{};
      const auto taken = channelsFor(tones, places, holds, mostShiftCents);
      double sum = 0.0;

      for (size_t i = 0; i < tones.size(); ++i)
        if (taken[i] >= 0)
          sum += tones[i].power;

      caught = std::max(caught, sum);
    }

    return std::max(0.0, 1.0 - caught / total);
  };

  const auto powerDb = [](double share) {
    return 10.0 * std::log10(std::max(share, 1.0e-12));
  };

  // What a series catches, as the fit places it, or as the plain harmonic
  // series on the pitch does, whichever catches more, so a fit thrown by a
  // vibrato smearing the peaks does not count against its root.
  const double reachHz =
      std::min(topHz, pitchHz * (double)kNumHarmonics / (double)kRoots.back());
  const auto reached =
      strikeTones(magnitude, binHz, steady, steadyBinHz, pitchHz, reachHz);
  Root chosen;
  SeriesFit chosenFit{pitchHz, 0.0};
  double chosenMissed = -1.0;

  for (const int root : kRoots) {
    const auto search =
        searchSeries(magnitude, binHz, topHz, pitchHz / (double)root, root);

    if (search.peaks.empty())
      continue;

    const double missed =
        missedBy(reached, {search.series, {pitchHz / (double)root, 0.0}}, 0.0);

    if (missed < 0.0)
      continue;

    if (chosenMissed < 0.0 ||
        (powerDb(chosenMissed) >= kRootAudibleMissDb &&
         powerDb(missed) <= powerDb(chosenMissed) - kRootGainDb)) {
      chosen = {root, root};
      chosenFit = search.series;
      chosenMissed = missed;
    }
  }

  // The chosen series spread to a higher root keeps its partials where they
  // are and leaves channels free between them.
  auto every =
      strikeTones(magnitude, binHz, steady, steadyBinHz, pitchHz, topHz);
  every.erase(std::remove_if(every.begin(), every.end(),
                             [](const StrikeTone &t) { return !t.clear; }),
              every.end());
  const auto spreadMissed = [&](int root) {
    const int spread = root / chosen.series;
    return missedBy(every,
                    {{chosenFit.fundamentalHz / (double)spread,
                      spreadStretch(chosenFit.stretchCents, spread)},
                     {pitchHz / (double)root, 0.0}},
                    kMostToneShiftCents);
  };
  chosenMissed = spreadMissed(chosen.series);

  const int spread = 2 * chosen.series;

  if (chosenMissed >= 0.0 &&
      std::find(kRoots.begin(), kRoots.end(), spread) != kRoots.end()) {
    const double missed = spreadMissed(spread);

    if (missed >= 0.0 && powerDb(chosenMissed) >= kShiftedMissDb &&
        powerDb(missed) <= powerDb(chosenMissed) - kShiftedGainDb)
      chosen.channels = spread;
  }

  return chosen;
}

// ---- a fall onto the note --------------------------------------------------

/// The least depth a fall onto the note is taken at, in cents, and the share
/// of the pitch's movement over the onset, about the note, its curve must
/// explain.
constexpr double kLeastFallCents = 50.0;
constexpr double kFallExplains = 0.8;
/// How far either side of the note the pitch is looked for, in cents, in
/// steps of kFallStepCents, and over how long after the onset.
constexpr double kFallReachCents = 1000.0;
constexpr double kFallStepCents = 2.0;
constexpr double kFallSeconds = 1.0;
/// The shortest and longest falls tried, as periods of the Fall shape.
constexpr double kShortestFall = 0.02;
constexpr double kLongestFall = 1.0;

/// A fall onto the note: its depth in cents, negative for a rise, and the
/// rate of the Fall shape that plays it. No depth when there is none.
struct Fall {
  double cents = 0.0;
  double hz = 0.0;
};

/// How far above the note a recording starts, from how the Fall shape's
/// curve, Lfo::oneShotLevel, fits its pitch over the first kFallSeconds.
///
/// The pitch is read every 2 ms through a Hann window three periods of the
/// note long, at least 10 ms, as the one scale of the whole series, within
/// kFallReachCents of the note, that lines the found partials up best with
/// the spectrum, each counting by its level in the steady part. Every
/// partial votes, so a neighbour is not followed in place of the partial.
/// Each reading counts by the power of the series where it lines up, so a
/// reading where the partials have died under a noise or another tone
/// counts for little, and those more than 20 dB under the strongest not at
/// all. Of the curves from kShortestFall, and at least two windows, to
/// kLongestFall long, the one that misses least is taken when its depth
/// comes between kLeastFallCents and kFallReachCents and it explains
/// kFallExplains of how far the readings stand from the note.
///
/// @param onset      where the note starts, in samples into `x`
/// @param magnitude  the steady part's spectrum, in bins binHz wide
Fall readFall(const std::vector<float> &x, double sampleRate, int onset,
              double fundamentalHz, const std::array<double, kNumHarmonics> &hz,
              const std::array<bool, kNumHarmonics> &found,
              const std::vector<double> &magnitude, double binHz) {
  Fall fall;
  const int n = (int)x.size();

  if (fundamentalHz <= 0.0 || onset < 0 || onset >= n)
    return fall;

  const double highest =
      0.45 * sampleRate / std::exp2(kFallReachCents / 1200.0);
  std::vector<std::pair<double, double>> series;

  for (int h = 0; h < kNumHarmonics; ++h)
    if (found[(size_t)h] && hz[(size_t)h] < highest) {
      const auto bin = (size_t)std::lround(hz[(size_t)h] / binHz);

      if (bin < magnitude.size())
        series.emplace_back(hz[(size_t)h], magnitude[bin]);
    }

  if (series.empty())
    return fall;

  const int length = std::clamp(
      (int)std::lround(3.0 * sampleRate / fundamentalHz),
      (int)std::lround(0.01 * sampleRate), (int)std::lround(0.1 * sampleRate));
  size_t size = 1;

  while (size < (size_t)length * 8)
    size <<= 1;

  const double frameBinHz = sampleRate / (double)size;
  const int step = std::max(1, (int)std::lround(0.002 * sampleRate));
  const int last =
      std::min(n - length, onset + (int)std::lround(kFallSeconds * sampleRate));
  const int steps = (int)std::lround(kFallReachCents / kFallStepCents);
  std::vector<double> scales((size_t)(2 * steps + 1));

  for (int k = -steps; k <= steps; ++k)
    scales[(size_t)(k + steps)] =
        std::exp2((double)k * kFallStepCents / 1200.0);

  std::vector<double> times, cents, powers;
  std::vector<Complex> spectrum(size);
  std::vector<double> frame(size / 2);

  for (int from = onset; from <= last; from += step) {
    std::fill(spectrum.begin(), spectrum.end(), Complex(0.0, 0.0));

    for (int i = 0; i < length; ++i) {
      const double w =
          0.5 - 0.5 * std::cos(kTwoPi * (double)i / (double)(length - 1));
      spectrum[(size_t)i] = Complex((double)x[(size_t)(from + i)] * w, 0.0);
    }

    fft(spectrum);

    for (size_t k = 0; k < frame.size(); ++k)
      frame[k] = std::abs(spectrum[k]);

    const auto at = [&](double f) {
      const double b = f / frameBinHz;
      const auto k = (size_t)b;

      if (k + 1 >= frame.size())
        return 0.0;

      const double t = b - (double)k;
      return (1.0 - t) * frame[k] + t * frame[k + 1];
    };

    double bestScore = -1.0, bestCents = 0.0;

    for (int k = -steps; k <= steps; ++k) {
      double score = 0.0;

      for (const auto &[f, level] : series)
        score += level * at(scales[(size_t)(k + steps)] * f);

      if (score > bestScore) {
        bestScore = score;
        bestCents = (double)k * kFallStepCents;
      }
    }

    times.push_back((double)(from + length / 2 - onset) / sampleRate);
    cents.push_back(bestCents);
    powers.push_back(bestScore * bestScore);
  }

  if (times.empty())
    return fall;

  const double loudest = *std::max_element(powers.begin(), powers.end());
  double spread = 0.0;

  for (size_t k = 0; k < powers.size(); ++k) {
    if (powers[k] < 0.01 * loudest)
      powers[k] = 0.0;

    spread += powers[k] * cents[k] * cents[k];
  }

  if (spread <= 0.0)
    return fall;

  double bestMiss = spread;

  for (double period =
           std::max(kShortestFall, 2.0 * (double)length / sampleRate);
       period <= kLongestFall; period *= std::exp2(0.125)) {
    double across = 0.0, along = 0.0;

    for (size_t k = 0; k < times.size(); ++k) {
      const double b = (double)Lfo::oneShotLevel(times[k] / period);
      across += powers[k] * b * cents[k];
      along += powers[k] * b * b;
    }

    if (along <= 0.0)
      continue;

    const double depth = across / along;
    const double miss = spread - depth * across;

    if (miss < bestMiss) {
      bestMiss = miss;
      fall.cents = depth;
      fall.hz = 1.0 / period;
    }
  }

  if (std::abs(fall.cents) < kLeastFallCents ||
      std::abs(fall.cents) > kFallReachCents ||
      bestMiss > (1.0 - kFallExplains) * spread)
    return Fall{};

  return fall;
}

/// The analysis itself. analyse runs it more than once: first to read the
/// motion, then on the recording with the vibrato and tremolo taken out.
///
/// @param withCharacter  false to leave the character Pure and skip the
///                       search, which is most of the time it takes
/// @param motion         filled in when not null
/// @param tremoloFree    false when the note has a tremolo, which then
///                       leaves no partial's tremolo free for a fade
Result analyseOnce(const std::vector<float> &input, double sampleRate,
                   bool withCharacter, Motion *motion,
                   bool tremoloFree = true) {
  Result result;

  if (sampleRate <= 0.0 || input.size() < (size_t)(0.05 * sampleRate)) {
    result.outcome = Outcome::TooShort;
    return result;
  }

  const auto count =
      std::min(input.size(), (size_t)(kLongestSeconds * sampleRate));

  // With silence either side, so the windows that read the envelopes stay
  // centred on a note that starts at the very first sample. Any DC is left
  // in: every window that reads a partial is a whole number of its cycles
  // long, which cancels it, and the noise is read without it.
  const auto pad = (size_t)(kPadSeconds * sampleRate);
  const int n = (int)(count + 2 * pad);
  std::vector<float> x((size_t)n, 0.0f);
  double peakAbs = 0.0;

  for (size_t i = 0; i < count; ++i) {
    x[pad + i] = input[i];
    peakAbs = std::max(peakAbs, std::abs((double)x[pad + i]));
  }

  if (peakAbs < 1.0e-4) {
    result.outcome = Outcome::Silent;
    return result;
  }

  // Where the sound is loudest, as the median power of the 10 ms pieces in
  // each 110 ms, so the pitch is read from the body of the note. A click
  // shorter than half of that, such as a key going up, cannot move a median
  // however loud it is.
  const int hop = std::max(1, (int)std::lround(kHopSeconds * sampleRate));
  const double hopSeconds = (double)hop / sampleRate;
  const int frames = n / hop;

  int loudestAt = 0;
  double onsetSeconds = 0.0;
  {
    const int piece = std::max(1, (int)(0.01 * sampleRate));
    const int pieces = n / piece;
    std::vector<double> power((size_t)pieces, 0.0);

    for (int k = 0; k < pieces; ++k)
      for (int i = k * piece; i < (k + 1) * piece; ++i)
        power[(size_t)k] += (double)x[(size_t)i] * (double)x[(size_t)i];

    constexpr int kSpan = 5;
    double bestPower = -1.0;
    std::vector<double> around;

    for (int k = 0; k < pieces; ++k) {
      around.assign(power.begin() + std::max(0, k - kSpan),
                    power.begin() + std::min(pieces, k + kSpan + 1));
      const auto middle = around.begin() + (long)around.size() / 2;
      std::nth_element(around.begin(), middle, around.end());

      if (*middle > bestPower) {
        bestPower = *middle;
        loudestAt = k * piece;
      }
    }

    // The onset: the first sample above a thirtieth of the loudest RMS, in
    // the first piece that comes within 30 dB of the loudest power.
    const double rms = std::sqrt(bestPower / (double)piece);

    for (int k = 0; k < pieces; ++k)
      if (power[(size_t)k] >= 1.0e-3 * bestPower) {
        int i = std::max(0, k - 1) * piece;

        while (i < (k + 1) * piece &&
               std::abs((double)x[(size_t)i]) < kOnsetShare * rms)
          ++i;

        onsetSeconds = (double)i / sampleRate;
        break;
      }
  }

  // The steady part: from just after the loudest point, or from earlier when
  // that leaves too little.
  const int wantedPitchLength = (int)(3.0 * sampleRate / kLowestHz);
  int steadyFrom = std::min(loudestAt + (int)(0.02 * sampleRate), n - 1);

  if (n - steadyFrom < wantedPitchLength)
    steadyFrom = std::max(0, n - wantedPitchLength);

  // Read every tenth of a second over the next two, so a reading lost in the
  // onset or a breath, or one at the top of a vibrato, does not decide it.
  double guess = 0.0;
  {
    std::vector<double> readings;
    const int step = (int)std::lround(kPitchStepSeconds * sampleRate);

    for (int k = 0; k < kPitchReadings; ++k) {
      const int from = steadyFrom + k * step;

      if (n - from < wantedPitchLength && k > 0)
        break;

      const double hz = findPitch(x.data() + from, n - from, sampleRate);

      if (hz > 0.0)
        readings.push_back(hz);
    }

    // The mean of those within a semitone of the median, which sits in the
    // middle of a vibrato that dwells at its ends.
    if (!readings.empty()) {
      const auto middle = readings.begin() + (long)readings.size() / 2;
      std::nth_element(readings.begin(), middle, readings.end());
      const double median = *middle;
      double sum = 0.0;
      int near = 0;

      for (const double hz : readings)
        if (std::abs(std::log2(hz / median)) < 1.0 / 12.0) {
          sum += std::log2(hz);
          ++near;
        }

      guess = std::exp2(sum / (double)near);
    }
  }

  if (guess <= 0.0) {
    result.outcome = Outcome::NoPitch;
    return result;
  }

  // ---- where the partials sit ---------------------------------------------
  // A Hann-windowed spectrum of up to a second of the steady part, padded four
  // times over, read peak by peak from the bottom up. Each one is looked for
  // where the series so far puts it.
  const int steadyLength =
      std::min(n - steadyFrom, (int)std::lround(1.0 * sampleRate));

  size_t size = 1;

  while (size < (size_t)steadyLength * 4)
    size <<= 1;

  std::vector<Complex> spectrum(size, Complex(0.0, 0.0));

  for (int i = 0; i < steadyLength; ++i) {
    const double w =
        0.5 - 0.5 * std::cos(kTwoPi * (double)i / (double)(steadyLength - 1));
    spectrum[(size_t)i] = Complex((double)x[(size_t)(steadyFrom + i)] * w, 0.0);
  }

  fft(spectrum);

  const double binHz = sampleRate / (double)size;
  std::vector<double> magnitude(size / 2);

  for (size_t k = 0; k < size / 2; ++k)
    magnitude[k] = std::abs(spectrum[k]);

  const double topHz = 0.45 * sampleRate;
  double strikeBinHz = 1.0;
  const auto strike = strikeSpectrum(
      x, (int)std::lround(onsetSeconds * sampleRate), sampleRate, strikeBinHz);
  const auto root =
      chooseRoot(strike, strikeBinHz, magnitude, binHz, guess, topHz);
  result.rootPartial = root.channels;
  auto seriesFound = searchSeries(magnitude, binHz, topHz,
                                  guess / (double)root.series, root.series);
  findAtStrike(strike, strikeBinHz, topHz, root.series, seriesFound);
  spreadSeries(seriesFound, root.channels / root.series);
  auto &peaks = seriesFound.peaks;
  auto &partialHz = seriesFound.partialHz;
  auto &found = seriesFound.found;
  const auto &series = seriesFound.series;

  if (peaks.empty()) {
    result.outcome = Outcome::NoPitch;
    return result;
  }

  result.fundamentalHz = series.fundamentalHz;

  // Half a cent on the top partial is the plain harmonic series.
  result.stretchCents =
      std::abs(series.stretchCents) < 0.5
          ? 0.0f
          : (float)(std::round(series.stretchCents * 10.0) / 10.0);

  // The partials not found sit where the fit puts them.
  for (int h = 1; h <= kNumHarmonics; ++h)
    if (!found[(size_t)h - 1]) {
      const double nh = (double)h;
      partialHz[(size_t)h - 1] =
          nh * series.fundamentalHz *
          std::sqrt(std::max(1.0e-9, 1.0 + stiffnessFor(series.stretchCents) *
                                               nh * nh));
    }

  // ---- the partials above the 32nd -----------------------------------------
  // No channel plays them, but a recording may go on with them, and the noise
  // is read between them. Each is looked for one spacing on from the last,
  // as the spacing grows with the stretch, and placed there if not found.
  std::vector<double> upperHz;
  {
    double below = partialHz[kNumHarmonics - 2];
    double at = partialHz[kNumHarmonics - 1];

    for (int h = kNumHarmonics + 1; h <= kNumHarmonics + kMostUpperPartials;
         ++h) {
      const double spacing = std::max(at - below, 0.5 * series.fundamentalHz);
      double next = at + spacing;

      if (next >= topHz)
        break;

      const double reach = 0.25 * series.fundamentalHz;
      const auto lo = (size_t)std::max(1.0, (next - reach) / binHz);
      const auto hi =
          std::min(magnitude.size() - 2, (size_t)((next + reach) / binHz));

      if (hi > lo + 2) {
        size_t peak = lo;

        for (size_t k = lo; k <= hi; ++k)
          if (magnitude[k] > magnitude[peak])
            peak = k;

        std::vector<double> around(magnitude.begin() + (long)lo,
                                   magnitude.begin() + (long)hi + 1);
        std::nth_element(around.begin(),
                         around.begin() + (long)around.size() / 2,
                         around.end());

        if (peak != lo && peak != hi &&
            toDb(magnitude[peak] /
                 std::max(1.0e-300, around[around.size() / 2])) >=
                kProminenceDb)
          next = (double)peak * binHz;
      }

      upperHz.push_back(next);
      below = at;
      at = next;
    }
  }

  // ---- tones between the partials ------------------------------------------
  // A struck bar or tine has tones off the series. Each clear one takes the
  // nearest channel no partial holds, which its pitch shape moves to the
  // tone.
  std::array<double, kNumHarmonics> shiftCents{};
  std::array<bool, kNumHarmonics> tone{};
  {
    std::array<Holds, kNumHarmonics> holds{};

    for (size_t h = 0; h < kNumHarmonics; ++h)
      holds[h] = found[h] ? Holds::Partial : Holds::Nothing;

    const auto before = holds;
    const auto tones =
        strikeTones(strike, strikeBinHz, magnitude, binHz, guess, topHz);
    const auto taken =
        channelsFor(tones, partialHz, holds, kMostToneShiftCents);

    // A partial over the 32nd is not a tone between the partials.
    const auto upper = [&upperHz](double hz) {
      return std::any_of(upperHz.begin(), upperHz.end(), [hz](double at) {
        return std::abs(1200.0 * std::log2(hz / at)) <= kCaughtCents;
      });
    };

    for (size_t i = 0; i < tones.size(); ++i)
      if (const int h = taken[i]; h >= 0 && tones[i].clear &&
                                  before[(size_t)h] == Holds::Nothing &&
                                  !found[(size_t)h] && !upper(tones[i].hz)) {
        shiftCents[(size_t)h] =
            1200.0 * std::log2(tones[i].hz / partialHz[(size_t)h]);
        partialHz[(size_t)h] = tones[i].hz;
        found[(size_t)h] = true;
        tone[(size_t)h] = true;
      }
  }

  // ---- a fall onto the note -----------------------------------------------
  // Read before the partials, whose windows then follow it, so a partial
  // sliding down onto its place is read from the start.
  const int onsetSample = (int)std::lround(onsetSeconds * sampleRate);
  const auto fall = readFall(x, sampleRate, onsetSample, series.fundamentalHz,
                             partialHz, found, magnitude, binHz);
  result.fallCents = (float)fall.cents;
  result.fallHz = (float)fall.hz;
  std::vector<double> warp;

  if (std::abs(fall.cents) > 0.0) {
    warp.resize((size_t)n);
    double passed = 0.0;

    for (int i = 0; i < n; ++i) {
      warp[(size_t)i] = passed;
      const double turns = (double)(i - onsetSample) * fall.hz / sampleRate;
      passed +=
          std::exp2(fall.cents * (double)Lfo::oneShotLevel(turns) / 1200.0);
    }
  }

  // ---- each partial over time ---------------------------------------------
  // Tuned in on its own frequency and read through a Hann window three of its
  // spacings long. That puts the neighbours in the window's sidelobes, where
  // they stay far down even while they ramp, and even on a stretched series,
  // whose spacing grows up the series.
  std::array<std::vector<double>, kNumHarmonics> envelopes{};
  std::array<double, kNumHarmonics> smoothing{};
  std::array<int, kNumHarmonics> lengths{};
  TunedIn tuned(x);
  const auto readings = (size_t)((frames + kMotionStride - 1) / kMotionStride);
  std::vector<double> centsSum(motion != nullptr ? readings : 0, 0.0);
  std::vector<double> centsWeight(centsSum.size(), 0.0);

  // Each partial's own pitch over time, on the last pass, for its wander.
  std::array<std::vector<double>, kNumHarmonics> partialCents{};

  for (int h = 1; h <= kNumHarmonics; ++h) {
    const double hz = partialHz[(size_t)h - 1];

    if (hz >= topHz)
      continue;

    const double below = h > 1 ? partialHz[(size_t)h - 2] : 0.0;
    const double above =
        h < kNumHarmonics ? partialHz[(size_t)h] : 2.0 * hz - below;
    const double spacing =
        h > 1 ? 0.5 * (above - below) : std::max(above - hz, hz);
    // A tone between the partials is quieter than they are, so it is read
    // through a longer window, over which the strike's click and its
    // neighbours' leak average away.
    const double spacings = tone[(size_t)h - 1] ? kToneWindowSpacings : 3.0;
    const int length = std::max(
        8, (int)std::lround(spacings * sampleRate / std::max(1.0, spacing)));
    lengths[(size_t)h - 1] = length;
    smoothing[(size_t)h - 1] = (double)length / sampleRate;

    tuned.tune(kTwoPi * hz / sampleRate, length,
               warp.empty() ? nullptr : &warp);

    auto &env = envelopes[(size_t)h - 1];
    env.assign((size_t)frames, 0.0);

    for (int f = 0; f < frames; ++f)
      env[(size_t)f] = 2.0 * std::abs(tuned.at(f * hop));

    // Where the partial is, from how far its phase turns across an eighth of
    // the window. An eighth keeps the turn under half a cycle for anything
    // the window lets through.
    if ((motion != nullptr || withCharacter) && found[(size_t)h - 1]) {
      const int delta = std::max(1, length / 8);
      const double omega = kTwoPi * hz / sampleRate;

      if (withCharacter)
        partialCents[(size_t)h - 1].assign(readings, 0.0);

      for (int f = 0; f < frames; f += kMotionStride) {
        const int i = f * hop;
        const double turned =
            std::arg(tuned.at(i + delta) * std::conj(tuned.at(i - delta)));
        const double ratio = 1.0 + turned / (2.0 * (double)delta) / omega;
        const double power = env[(size_t)f] * env[(size_t)f];

        if (ratio <= 0.0)
          continue;

        const double cents = 1200.0 * std::log2(ratio);

        if (withCharacter)
          partialCents[(size_t)h - 1][(size_t)(f / kMotionStride)] = cents;

        if (motion != nullptr) {
          centsSum[(size_t)(f / kMotionStride)] += power * cents;
          centsWeight[(size_t)(f / kMotionStride)] += power;
        }
      }
    }
  }

  // ---- the key-off ----------------------------------------------------------
  // From the whole note: the sum of the partials' power.
  std::vector<double> total((size_t)frames, 0.0);

  for (int h = 0; h < kNumHarmonics; ++h)
    if (found[(size_t)h])
      for (size_t f = 0; f < envelopes[(size_t)h].size(); ++f)
        total[f] += envelopes[(size_t)h][f] * envelopes[(size_t)h][f];

  for (auto &v : total)
    v = std::sqrt(v);

  // Through a running median, so a click shorter than half of it, such as a
  // key or a damper, leaves neither a peak nor a step for the fit to take.
  {
    const int half =
        std::max(1, (int)std::lround(0.5 * kClickSeconds / hopSeconds));
    const auto raw = total;
    std::vector<double> around;

    for (int f = 0; f < (int)total.size(); ++f) {
      around.assign(raw.begin() + std::max(0, f - half),
                    raw.begin() + std::min((int)raw.size(), f + half + 1));
      const auto middle = around.begin() + (long)around.size() / 2;
      std::nth_element(around.begin(), middle, around.end());
      total[(size_t)f] = *middle;
    }
  }

  int keyOffFrame = -1;
  {
    // From the loudest point, or, with `early`, from where the note first
    // comes within 3 dB of it.
    const auto search = [&](size_t searchFrom, bool early) {
      const auto loudest =
          std::max_element(total.begin() + (long)searchFrom, total.end());

      if (*loudest <= 0.0)
        return -1;

      const auto top =
          early ? std::find_if(
                      total.begin() + (long)searchFrom, loudest,
                      [&](double v) { return v >= kHalfPower * *loudest; })
                : loudest;
      const auto peakAt = (size_t)(top - total.begin());
      std::vector<double> t, db;

      for (size_t f = peakAt; f < total.size(); ++f) {
        t.push_back((double)(f - peakAt) * hopSeconds);
        db.push_back(toDb(total[f] / *loudest));
      }

      const int at = findKeyOff(t, db, hopSeconds);
      return at >= 0 ? refineKeyOff(total, (int)peakAt, (int)peakAt + at,
                                    hopSeconds)
                     : -1;
    };

    // When the search finds the key-off within kThumpSeconds of the onset,
    // it has taken the fall of a thump for it, and it looks again from there
    // on.
    const auto thumpEnd = std::min(
        total.size() - 1,
        (size_t)std::lround((onsetSeconds + kThumpSeconds) / hopSeconds));

    for (const size_t searchFrom : {size_t{0}, thumpEnd}) {
      keyOffFrame = search(searchFrom, false);

      if (keyOffFrame < 0 || (size_t)keyOffFrame > thumpEnd)
        break;
    }

    // A held note that swells can be loudest just before it ends, and from
    // there no held part is left to tell its key-off from its decay, so it
    // looks again from where the note first nears that.
    if (keyOffFrame < 0 || (size_t)keyOffFrame <= thumpEnd) {
      keyOffFrame = search(0, true);

      if ((size_t)keyOffFrame <= thumpEnd)
        keyOffFrame = -1;
    }

    if (keyOffFrame < 0)
      keyOffFrame = findLateKeyOff(total, thumpEnd, hopSeconds);
  }

  // ---- the envelopes --------------------------------------------------------
  std::array<Measured, kNumHarmonics> measured{};
  double loudest = 0.0;

  // A tone between the partials is read through a window long enough to
  // average the click away, and a short one would read as a click itself.
  for (int h = 0; h < kNumHarmonics; ++h)
    if (found[(size_t)h] && !tone[(size_t)h] && !envelopes[(size_t)h].empty()) {
      holdClick(envelopes[(size_t)h], hopSeconds, smoothing[(size_t)h]);
      holdClickBeforeRise(envelopes[(size_t)h], hopSeconds,
                          smoothing[(size_t)h], keyOffFrame);
    }

  dropLeaked(envelopes, partialHz, lengths, found, keyOffFrame, sampleRate);

  for (int h = 0; h < kNumHarmonics; ++h) {
    if (!found[(size_t)h] || envelopes[(size_t)h].empty())
      continue;

    measured[(size_t)h] = measure(envelopes[(size_t)h], hopSeconds,
                                  smoothing[(size_t)h], keyOffFrame);

    if (found[(size_t)h])
      loudest = std::max(loudest, measured[(size_t)h].level);
  }

  if (loudest <= 0.0) {
    result.outcome = Outcome::Silent;
    return result;
  }

  // The rise of the whole note, see kHiddenShare.
  const auto noteRise = readNoteRise(
      x, sampleRate, partialHz[(size_t)std::max(1, root.channels) - 1],
      onsetSeconds);

  // No partial starts before the recording does, or before the note's power
  // starts to rise, which its short window reads more closely than a
  // partial's window does. A partial whose level wavers, from a vibrato or a
  // beat, reads a slow rise, and a slow rise traced back from its middle
  // starts in the silence before the note. Its attack keeps its end and
  // starts there.
  const double earliest = noteRise.attack > 0.0
                              ? std::max(onsetSeconds, noteRise.start)
                              : onsetSeconds;

  for (int h = 0; h < kNumHarmonics; ++h) {
    auto &m = measured[(size_t)h];

    if (found[(size_t)h] && m.rampStart < earliest) {
      m.attack =
          std::max((double)kShortestAttack, m.rampStart + m.attack - earliest);
      m.rampStart = earliest;
    }

    if (found[(size_t)h] && m.ripples && m.firstStart < earliest) {
      m.firstAttack = std::max((double)kShortestAttack,
                               m.firstStart + m.firstAttack - earliest);
      m.firstStart = earliest;
    }
  }

  // A partial whose attack reads as the shortest takes the rise of the whole
  // note, see kHiddenShare, about the same middle, so a partial that comes
  // in late still does. The note's window is shorter than its own, so its
  // delay is kept however short.
  std::array<bool, kNumHarmonics> riseFromNote{};

  for (int h = 0; h < kNumHarmonics && noteRise.attack > 0.0; ++h) {
    auto &m = measured[(size_t)h];

    if (!found[(size_t)h])
      continue;

    const double read =
        m.ripples ? std::min(m.attack, m.firstAttack) : m.attack;
    const double attack =
        std::min(noteRise.attack, hiddenAttack(smoothing[(size_t)h]));

    if (read > 1.01 * (double)kShortestAttack || attack <= read)
      continue;

    m.rampStart = std::max(earliest, m.rampStart + 0.5 * read - 0.5 * attack);
    m.attack = attack;
    m.ripples = false;
    riseFromNote[(size_t)h] = true;
  }

  // The start of the note is the earliest ramp among the partials that carry
  // it, within 30 dB of the loudest, so a faint one read early from the floor
  // does not move it.
  double noteStart = std::numeric_limits<double>::max();
  double longestAttack = 0.0, longestFastAttack = 0.0;

  for (int h = 0; h < kNumHarmonics; ++h)
    if (found[(size_t)h] &&
        measured[(size_t)h].level >= loudest * std::pow(10.0, -30.0 / 20.0)) {
      noteStart = std::min(noteStart, measured[(size_t)h].rampStart);
      longestAttack = std::max(longestAttack, measured[(size_t)h].attack);

      // A rise slower than kSlowAttackSeconds spreads too little to reach
      // the gaps, so the noise can be read through it.
      if (measured[(size_t)h].attack <= kSlowAttackSeconds)
        longestFastAttack =
            std::max(longestFastAttack, measured[(size_t)h].attack);
    }

  // A thud under the pitch, see readBursts, and the loudest partial, which
  // the channels' levels are measured against. The channels move to make
  // room for the thud once everything else is read, since that is read
  // partial by partial.
  Thud thud;
  int loudestIndex = 0;

  // ---- the noise
  // ------------------------------------------------------------- Through the
  // onset the gaps between the partials catch the skirts of their onsets, which
  // the channels make again, so the noise is read once the partials have
  // arrived. Noise that is only a burst at the very start is lost with it.
  auto noiseReading = readNoise(
      x, sampleRate, partialHz, upperHz, topHz, noteStart + longestFastAttack,
      keyOffFrame >= 0 ? keyOffFrame * hop : -1, (int)(pad + count));
  Measured noise;

  if (!noiseReading.envelope.empty()) {
    auto &env = noiseReading.envelope;

    const int keyOff = keyOffFrame >= 0
                           ? (int)std::lround((double)keyOffFrame * hopSeconds /
                                              noiseReading.hopSeconds)
                           : -1;

    noise = measure(env, noiseReading.hopSeconds, noiseReading.smoothing,
                    keyOff, noiseReading.cleanFrom, noteStart, true);
  }

  const auto place = [&](const Measured &m, Channel &c, double level,
                         double window) {
    // A rise that ripples comes up where it first crosses its shares.
    const bool first = m.ripples && m.firstAttack < m.attack;
    const double start = first ? m.firstStart : m.rampStart;
    c.level = (float)level;
    c.delay = (float)std::clamp(start - noteStart, 0.0, kLongestDelay);

    // Inside half a window the onsets of the partials run into each other,
    // so a delay that short cannot be told from the start of the note.
    if (c.delay < 0.5f * (float)window)
      c.delay = 0.0f;

    c.attack = (float)(first ? m.firstAttack : m.attack);
    c.decay = (float)m.decay.decay;
    c.sustain = (float)std::clamp(m.decay.sustain, 0.0, 1.0);

    if (m.hasRelease)
      c.release = (float)m.release;

    if (m.offLevel > 0.0) {
      c.offLevel = (float)m.offLevel;
      c.swell = (float)m.swell;
    }
  };

  for (int h = 0; h < kNumHarmonics; ++h) {
    const auto &m = measured[(size_t)h];

    // Only a partial the spectrum shows. Any other envelope is what the
    // onset and the noise leave at that frequency.
    if (!found[(size_t)h] ||
        m.level < loudest * std::pow(10.0, kQuietestPartialDb / 20.0))
      continue;

    place(m, result.partials[(size_t)h], m.level / loudest,
          riseFromNote[(size_t)h] ? 0.0 : smoothing[(size_t)h]);
    result.partials[(size_t)h].shiftCents = (float)shiftCents[(size_t)h];
  }

  // The noise in the units the partials are in: the fader is what the
  // reading gives at the envelope's peak, over the loudest partial. It is
  // left off unless its RMS comes within kQuietestNoiseDb of that partial's.
  if (noise.level > 0.0) {
    const double rms = noise.level * noiseRms(noiseReading.colour, sampleRate);
    const double againstPartials = rms / (loudest / std::sqrt(2.0));

    if (toDb(againstPartials) >= kQuietestNoiseDb) {
      place(noise, result.noise, noise.level / loudest, noiseReading.smoothing);
      result.noiseColour = (float)noiseReading.colour;
    }
  }

  result.keyOffFound = keyOffFrame >= 0;

  if (result.keyOffFound)
    result.keyOffSeconds =
        std::max(0.0, (double)keyOffFrame * hopSeconds - noteStart);

  // Which oscillator the partials are: whichever renders closest over the
  // steady part, measured from where the note starts. Every render runs from
  // the start of the note, so on a slow swell the comparison starts no later
  // than kLatestCompareSeconds into it.
  {
    const int noteStartSample =
        (int)std::lround(std::max(0.0, noteStart) * sampleRate);
    const int compareFrom = std::clamp(
        steadyFrom, noteStartSample,
        noteStartSample + (int)std::lround(kLatestCompareSeconds * sampleRate));
    const int compareLength = std::min(
        n - compareFrom, (int)std::lround(kCompareSeconds * sampleRate));

    if (withCharacter) {
      for (int h = 0; h < kNumHarmonics; ++h)
        if (result.partials[(size_t)h].level >
            result.partials[(size_t)loudestIndex].level)
          loudestIndex = h;

      chooseCharacter(result, x, compareFrom, compareLength, noteStartSample,
                      sampleRate);
      readBursts(result, x, keyOffFrame >= 0 ? keyOffFrame * hop : -1,
                 noteStartSample, compareFrom, compareLength, loudest,
                 loudestIndex, sampleRate, noiseReading.hopSeconds, thud);
    }
  }

  if (motion != nullptr) {
    const double padSeconds = (double)pad / sampleRate;
    double peak = 0.0;

    motion->seconds.resize(readings);
    motion->cents.resize(readings);
    motion->total.resize(readings);

    for (size_t r = 0; r < readings; ++r) {
      const auto f = r * (size_t)kMotionStride;
      double power = 0.0;

      for (int h = 0; h < kNumHarmonics; ++h)
        if (found[(size_t)h] && f < envelopes[(size_t)h].size())
          power += envelopes[(size_t)h][f] * envelopes[(size_t)h][f];

      motion->seconds[r] = (double)f * hopSeconds - padSeconds;
      motion->cents[r] =
          centsWeight[r] > 0.0 ? centsSum[r] / centsWeight[r] : 0.0;
      motion->total[r] = std::sqrt(power);
      peak = std::max(peak, motion->total[r]);
    }

    const double heldFrom = noteStart + longestAttack + kMotionMarginSeconds;
    double heldTo = keyOffFrame >= 0 ? (double)keyOffFrame * hopSeconds -
                                           kMotionMarginSeconds
                                     : (double)frames * hopSeconds;
    double lastLoud = heldFrom;

    for (size_t r = 0; r < readings; ++r) {
      const double at = motion->seconds[r] + padSeconds;

      if (at >= heldFrom && at <= heldTo && motion->total[r] >= 0.1 * peak)
        lastLoud = at;
    }

    heldTo = std::min(heldTo, lastLoud);
    motion->heldFrom = heldFrom - padSeconds;
    motion->heldTo = heldTo - padSeconds;
  }

  // Each partial's wander: how far its own pitch moves about its trend and
  // apart from the others while the note is held, where the partial is within
  // 20 dB of its peak, read as the Random pitch shape. A chorus, two strings
  // a little apart or a tape's flutter move each partial on its own like
  // this.
  if (withCharacter) {
    // Each partial is held from the end of its own attack, so one that
    // fades in slowly leaves the others' held part as it is.
    std::vector<double> heldFrom(kNumHarmonics);

    for (int h = 0; h < kNumHarmonics; ++h)
      heldFrom[(size_t)h] = std::max(noteStart, measured[(size_t)h].rampStart) +
                            measured[(size_t)h].attack + kMotionMarginSeconds;

    const double heldTo = keyOffFrame >= 0 ? (double)keyOffFrame * hopSeconds -
                                                 kMotionMarginSeconds
                                           : (double)frames * hopSeconds;
    const auto smooth =
        std::max<size_t>(1, (size_t)std::lround(kWanderSmoothSeconds /
                                                (kMotionStride * hopSeconds)));

    // Only partials loud enough are read, each while it is within 20 dB of
    // its peak.
    std::vector<bool> heard(kNumHarmonics, false);
    std::vector<double> tops(kNumHarmonics, 0.0);

    for (int h = 0; h < kNumHarmonics; ++h)
      if (!partialCents[(size_t)h].empty() &&
          result.partials[(size_t)h].level > 0.0f &&
          measured[(size_t)h].level >= kLoudestWanderShare * loudest) {
        heard[(size_t)h] = true;
        tops[(size_t)h] = *std::max_element(envelopes[(size_t)h].begin(),
                                            envelopes[(size_t)h].end());
      }

    const auto steady = [&](int h, size_t r) {
      const auto f = r * (size_t)kMotionStride;
      const double at = (double)f * hopSeconds;
      return heard[(size_t)h] && at >= heldFrom[(size_t)h] && at <= heldTo &&
             f < envelopes[(size_t)h].size() &&
             envelopes[(size_t)h][f] >= 0.1 * tops[(size_t)h];
    };

    // Each partial's level over its running mean, and the highest that
    // reaches nearby, for steadyOutOfDips.
    std::vector<std::vector<double>> overMean(kNumHarmonics),
        nearTops(kNumHarmonics);
    const auto dipHalf = (size_t)std::lround(kDipWindowSeconds / hopSeconds);

    for (int h = 0; h < kNumHarmonics; ++h)
      if (heard[(size_t)h]) {
        const auto &env = envelopes[(size_t)h];
        const auto mean = smoothPower(env, dipHalf);
        auto &ratio = overMean[(size_t)h];
        ratio.resize(env.size());

        for (size_t f = 0; f < env.size(); ++f)
          ratio[f] = mean[f] > 0.0 ? env[f] / mean[f] : 0.0;

        nearTops[(size_t)h] = runningMax(ratio, dipHalf);
      }

    // Steady, and out of the dips of a beat. See kDipWindowSeconds.
    const auto steadyOutOfDips = [&](int h, size_t r) {
      const auto f = r * (size_t)kMotionStride;
      return steady(h, r) &&
             overMean[(size_t)h][f] >= kDipShare * nearTops[(size_t)h][f];
    };

    // A partial is read when it holds steady long enough.
    const auto held = [&](const std::vector<double> &t) {
      return t.size() >= 2 * smooth + 2 &&
             t.back() - t.front() >= kLeastWanderSeconds;
    };

    std::vector<bool> read(kNumHarmonics, false);

    for (int h = 0; h < kNumHarmonics; ++h) {
      std::vector<double> t;

      for (size_t r = 0; r < partialCents[(size_t)h].size(); ++r)
        if (steady(h, r))
          t.push_back((double)(r * (size_t)kMotionStride) * hopSeconds);

      read[(size_t)h] = held(t);
    }

    // What the partials read do together, a vibrato left over or the whole
    // note bending, is not a partial's own, so their plain mean is taken out
    // first. Weighting it by level would let the loudest partial take out
    // its own wander.
    std::vector<double> together(readings, 0.0), sharing(readings, 0.0);
    std::vector<double> togetherClear(readings, 0.0),
        sharingClear(readings, 0.0);

    for (int h = 0; h < kNumHarmonics; ++h)
      if (read[(size_t)h])
        for (size_t r = 0; r < partialCents[(size_t)h].size(); ++r)
          if (steady(h, r)) {
            together[r] += partialCents[(size_t)h][r];
            sharing[r] += 1.0;

            if (steadyOutOfDips(h, r)) {
              togetherClear[r] += partialCents[(size_t)h][r];
              sharingClear[r] += 1.0;
            }
          }

    for (size_t r = 0; r < readings; ++r) {
      together[r] = sharing[r] > 0.0 ? together[r] / sharing[r] : 0.0;
      togetherClear[r] =
          sharingClear[r] > 0.0 ? togetherClear[r] / sharingClear[r] : 0.0;
    }

    // Read over all the partials together, as the Random shape sets one
    // rate and depth for every partial and lets each wander its own way.
    // Only where two or more are read, since one alone has nothing to be
    // apart from. A partial is part of the mean it is set against, which
    // takes 1 / n of its own wander out of n, so that is put back.
    Wander heardWander;
    std::vector<double> longest;
    int partials = 0;

    for (int h = 0; h < kNumHarmonics; ++h) {
      if (!read[(size_t)h])
        continue;

      std::vector<double> t, y;

      for (size_t r = 0; r < partialCents[(size_t)h].size(); ++r)
        if (steadyOutOfDips(h, r) && sharingClear[r] >= 2.0) {
          t.push_back((double)(r * (size_t)kMotionStride) * hopSeconds);
          y.push_back((partialCents[(size_t)h][r] - togetherClear[r]) *
                      std::sqrt(sharingClear[r] / (sharingClear[r] - 1.0)));
        }

      if (!held(t))
        continue;

      const auto w = wanderOf(t, y, smooth);
      heardWander.rms += w.rms;
      heardWander.crossings += w.crossings;
      ++partials;

      if (t.size() > longest.size())
        longest = std::move(t);
    }

    if (partials > 0 && heardWander.rms >= kLeastWanderCents * partials) {
      heardWander.rms /= partials;
      heardWander.crossings /= partials;

      // The rate whose Random shape crosses its line as often, and the depth
      // that reads as far over the same times, so a short note is set as
      // deep as a long one.
      double bestHz = 0.0, bestMiss = 0.0;
      Wander best;

      // A rate with fewer than kLeastWanderTurns over the note reads its
      // depth too unsteadily to trust, so a slower wander is set at the
      // slowest rate that has them, the shallower guess.
      const double span = longest.back() - longest.front();
      bool any = false, fastest = false;

      for (int i = 0; i < kWanderRates; ++i) {
        const double hz =
            kSlowestWanderHz * std::pow(kFastestWanderHz / kSlowestWanderHz,
                                        (double)i / (kWanderRates - 1));

        if (hz * span < kLeastWanderTurns)
          continue;

        const auto w = randomReading(longest, smooth, hz);
        const double miss =
            w.crossings > 0.0 && heardWander.crossings > 0.0
                ? std::abs(std::log(w.crossings / heardWander.crossings))
                : std::numeric_limits<double>::infinity();

        if (!any || miss < bestMiss) {
          any = true;
          bestHz = hz;
          fastest = i == kWanderRates - 1;
          bestMiss = miss;
          best = w;
        }
      }

      // Crossing faster than the fastest rate does is the reading's own
      // jitter, which no one hears as a wander.
      const bool jitter = fastest && heardWander.crossings > best.crossings;

      if (any && !jitter && best.rms > 0.0) {
        result.wanderHz = (float)bestHz;
        result.wanderCents =
            (float)std::min(kMostWanderCents, heardWander.rms / best.rms);
      }
    }

    // The same for each partial's level in decibels, about its own curve:
    // two strings or a chorus beating, or a phaser's sweep, move each
    // partial on its own. A steady tremolo was taken out before this
    // reading and the curve takes out the decay, so nothing is shared to
    // take out first, and a sweep through some partials leaves the others
    // still. The level reads steadier than the pitch, so it is smoothed
    // less, and each partial takes its own rate and depth, since one can
    // beat while the next holds still.
    const auto flutterSmooth =
        std::max<size_t>(1, (size_t)std::lround(kFlutterSmoothSeconds /
                                                (kMotionStride * hopSeconds)));
    std::array<Wander, kNumHarmonics> own{};
    std::vector<double> flutterTimes;

    for (int h = 0; h < kNumHarmonics; ++h) {
      if (!read[(size_t)h])
        continue;

      std::vector<double> t, y;

      for (size_t r = 0; r < readings; ++r)
        if (steady(h, r)) {
          const auto f = r * (size_t)kMotionStride;
          t.push_back((double)f * hopSeconds);
          y.push_back(20.0 *
                      std::log10(std::max(envelopes[(size_t)h][f], 1.0e-12)));
        }

      if (!held(t))
        continue;

      y = withoutCurve(t, y);
      own[(size_t)h] = wanderOf(t, y, flutterSmooth);
      own[(size_t)h].crossings = halfPowerHz(t, y);

      if (own[(size_t)h].rms >= kLeastFlutterDb &&
          t.size() > flutterTimes.size())
        flutterTimes = std::move(t);
    }

    if (!flutterTimes.empty()) {
      // What the Random shape at each rate reads as, at half depth, since
      // how fast the level moves hardly depends on how deep. A rate with
      // fewer than kLeastWanderTurns over the note is left out.
      const double span = flutterTimes.back() - flutterTimes.front();
      std::array<double, kFlutterRates> rateHz{}, rateReads{};

      for (int i = 0; i < kFlutterRates; ++i) {
        rateHz[(size_t)i] =
            kSlowestWanderHz * std::pow(kFastestFlutterHz / kSlowestWanderHz,
                                        (double)i / (kFlutterRates - 1));

        if (rateHz[(size_t)i] * span >= kLeastWanderTurns)
          rateReads[(size_t)i] = flutterReading(flutterTimes, flutterSmooth,
                                                rateHz[(size_t)i], 0.5)
                                     .crossings;
      }

      // What each depth reads as at a rate, from none to the deepest, made
      // once for each rate a partial takes.
      std::array<std::array<double, kFlutterDepths>, kFlutterRates> readsAs{};
      std::array<bool, kFlutterRates> made{};

      for (int h = 0; h < kNumHarmonics; ++h) {
        const auto &w = own[(size_t)h];

        if (w.rms < kLeastFlutterDb || w.crossings <= 0.0)
          continue;

        // Its own rate, the one whose Random shape moves as fast, since two
        // strings or reeds a little apart beat faster on each partial up.
        int best = -1;
        double bestMiss = 0.0;

        for (int i = 0; i < kFlutterRates; ++i)
          if (rateReads[(size_t)i] > 0.0) {
            const double miss =
                std::abs(std::log(rateReads[(size_t)i] / w.crossings));

            if (best < 0 || miss < bestMiss) {
              best = i;
              bestMiss = miss;
            }
          }

        // Moving faster than the fastest rate does is the reading's own
        // jitter, and slower than the slowest that has kLeastWanderTurns is
        // a slow drift that the fastest would wobble.
        int slowest = 0;

        while (slowest < kFlutterRates && rateReads[(size_t)slowest] <= 0.0)
          ++slowest;

        if (best < 0 ||
            (best == kFlutterRates - 1 &&
             w.crossings > rateReads[(size_t)best]) ||
            (best == slowest && w.crossings < rateReads[(size_t)best]))
          continue;

        if (!made[(size_t)best]) {
          for (int k = 0; k < kFlutterDepths; ++k)
            readsAs[(size_t)best][(size_t)k] =
                flutterReading(
                    flutterTimes, flutterSmooth, rateHz[(size_t)best],
                    kMostFlutterDepth * k / (kFlutterDepths - 1), false)
                    .rms;

          made[(size_t)best] = true;
        }

        const auto &reads = readsAs[(size_t)best];
        int k = 1;

        while (k < kFlutterDepths - 1 && reads[(size_t)k] < w.rms)
          ++k;

        const double share = std::clamp(
            (w.rms - reads[(size_t)k - 1]) /
                std::max(1.0e-9, reads[(size_t)k] - reads[(size_t)k - 1]),
            0.0, 1.0);
        auto &c = result.partials[(size_t)h];
        c.flutterHz = (float)rateHz[(size_t)best];
        c.flutter =
            (float)(kMostFlutterDepth * (k - 1 + share) / (kFlutterDepths - 1));
      }
    }

    // A partial that swells and dips steadily on its own, as a slow beat
    // between two of its voices or a sweep through it alone makes it, takes
    // its own sine tremolo in place of the flutter. Every frame counts,
    // however deep it dips, and its level is held at the top of the swing,
    // which is where the tremolo starts and returns to.
    for (int h = 0; h < kNumHarmonics; ++h) {
      if (!heard[(size_t)h])
        continue;

      const auto &env = envelopes[(size_t)h];
      std::vector<double> t, y;
      double mean = 0.0;

      for (size_t f = 0; f < env.size(); f += (size_t)kMotionStride) {
        const double at = (double)f * hopSeconds;

        if (at >= heldFrom[(size_t)h] && at <= heldTo) {
          t.push_back(at);
          y.push_back(env[f]);
          mean += env[f];
        }
      }

      if (t.size() < 2 || mean <= 0.0)
        continue;

      mean /= (double)t.size();
      const auto wave = findWave(t, y, t.front(), t.back(), 1, kSlowestSwellHz);

      // At the slowest rate it is a curve the line leaves, not a swell.
      const double slowest =
          std::max(kSlowestSwellHz, 2.0 / (t.back() - t.front()));

      if (wave.amplitude < kLeastSwellShare * mean ||
          wave.explains < kLeastWobbleShare || wave.hz < 1.02 * slowest)
        continue;

      // The tremolo takes the level from the top of the swing down to the
      // bottom.
      const double swing = std::min(wave.amplitude, mean);
      const double top = mean + swing;
      auto &c = result.partials[(size_t)h];
      c.tremoloHz = (float)wave.hz;
      c.tremoloDepth = (float)(2.0 * swing / top);
      c.flutter = 0.0f;
      c.sustain = (float)std::clamp(
          top / std::max(measured[(size_t)h].level, 1.0e-12), 0.0, 1.0);
    }

    // A partial that decays slowly at first and then faster, with its
    // tremolo free, takes the decay that fits with half a turn of a slow sine
    // tremolo fading it out.
    for (int h = 0; h < kNumHarmonics; ++h) {
      auto &c = result.partials[(size_t)h];
      const auto &m = measured[(size_t)h];

      if (!tremoloFree || !found[(size_t)h] || c.level <= 0.0f ||
          c.flutter > 0.0f || c.tremoloDepth > 0.0f || m.decay.sustain > 0.01 ||
          m.level <= 0.0)
        continue;

      // Seconds since the end of the attack for the decay, since the note
      // starts for the tremolo, and the level in decibels under the peak.
      const auto &env = envelopes[(size_t)h];
      const double from = std::max(noteStart, m.rampStart) + m.attack;
      const auto last = keyOffFrame >= 0 ? (size_t)keyOffFrame : env.size();
      std::vector<double> since, fromNote, y;
      // Up to the last frame above the floor, so a partial that dips into a
      // beat and comes back counts its return against a fade.
      const double floor = m.level * std::pow(10.0, kFadeFloorDb / 20.0);
      const auto first = (size_t)std::ceil(from / hopSeconds);
      size_t end = std::min(last, env.size());

      while (end > first && env[end - 1] < floor)
        --end;

      for (auto f = first; f < end; f += (size_t)kMotionStride) {
        since.push_back((double)f * hopSeconds - from);
        fromNote.push_back((double)f * hopSeconds - noteStart);
        y.push_back(std::max(toDb(env[f] / m.level), kFadeFloorDb));
      }

      if (since.size() < 16)
        continue;

      // The line in decibels that fits best under `shape`, falling at least
      // `least` dB a second, and its mean square miss over the top
      // kFadeJudgeDb.
      struct Line {
        double at = 0.0, fall = 0.0, miss = 0.0;
      };
      const auto lineUnder = [&](const std::vector<double> &shape,
                                 double least) {
        double st = 0.0, sy = 0.0, stt = 0.0, sty = 0.0;
        const auto points = (double)since.size();

        for (size_t i = 0; i < since.size(); ++i) {
          const double v = y[i] - shape[i];
          st += since[i];
          sy += v;
          stt += since[i] * since[i];
          sty += since[i] * v;
        }

        Line l;
        const double den = points * stt - st * st;
        l.fall = den > 0.0 ? -(points * sty - st * sy) / den : least;
        l.fall = std::max(l.fall, least);
        l.at = (sy + l.fall * st) / points;
        double judged = 0.0;

        for (size_t i = 0; i < since.size(); ++i)
          if (y[i] >= kFadeJudgeDb) {
            const double d =
                y[i] -
                std::max(l.at - l.fall * since[i] + shape[i], kFadeFloorDb);
            l.miss += d * d;
            judged += 1.0;
          }

        l.miss /= std::max(1.0, judged);
        return l;
      };

      const std::vector<double> flat(since.size(), 0.0);
      const auto straight = lineUnder(flat, 0.0);

      if (straight.miss < kLeastFadeMissDb * kLeastFadeMissDb)
        continue;

      Line best;
      double bestLength = 0.0;
      std::vector<double> shape(since.size());
      const double span = fromNote.back();

      for (int i = 0; i < kFadeLengths; ++i) {
        const double length =
            span * (0.8 + 5.2 * (double)i / (double)(kFadeLengths - 1));

        for (size_t k = 0; k < since.size(); ++k)
          shape[k] = toDb(std::max(
              0.5 * (1.0 + std::cos(kPi * std::min(fromNote[k] / length, 1.0))),
              1.0e-4));

        const auto l = lineUnder(shape, kFadeSafeDb / (1.5 * length));

        if (bestLength <= 0.0 || l.miss < best.miss) {
          best = l;
          bestLength = length;
        }
      }

      // A fade that moves the peak, or one judged over too short a fall, is
      // fitting the floor.
      double judgedFor = 0.0;

      for (size_t k = 0; k < since.size(); ++k)
        if (y[k] >= kFadeJudgeDb)
          judgedFor = since[k];

      if (best.miss > kFadeGain * straight.miss ||
          std::abs(best.at) > kFadeMostShiftDb ||
          judgedFor < kLeastFadeJudgedSeconds ||
          0.5 / bestLength < kSlowestFadeHz)
        continue;

      c.fadeSeconds = (float)bestLength;
      c.decay =
          (float)std::clamp(kTimeDecibels / best.fall, (double)kShortestDecay,
                            (double)kLongestDecay);
      c.sustain = 0.0f;
      c.level = (float)std::min(1.0, (double)c.level *
                                         std::pow(10.0, best.at / 20.0));
    }

    // And each partial's own pitch, apart from the mean of the partials as
    // the wander is, but smoothed as little as the level: the voices of a
    // chorus or an ensemble add up differently on each partial, so each
    // bends its own way, and faster than the wander can follow. Only where
    // three or more are read, since with two each takes half the other's
    // bend.
    std::array<Wander, kNumHarmonics> bends{};
    std::vector<double> chorusTimes;

    for (int h = 0; h < kNumHarmonics; ++h) {
      if (!read[(size_t)h])
        continue;

      std::vector<double> t, y;

      for (size_t r = 0; r < partialCents[(size_t)h].size(); ++r)
        if (steady(h, r) && sharing[r] >= 3.0 &&
            envelopes[(size_t)h][r * (size_t)kMotionStride] >=
                kChorusShare * tops[(size_t)h]) {
          t.push_back((double)(r * (size_t)kMotionStride) * hopSeconds);
          y.push_back((partialCents[(size_t)h][r] - together[r]) *
                      std::sqrt(sharing[r] / (sharing[r] - 1.0)));
        }

      if (!held(t))
        continue;

      y = withoutCurve(t, y);
      bends[(size_t)h] = wanderOf(t, y, flutterSmooth);
      bends[(size_t)h].crossings = halfPowerHz(t, y);

      if (bends[(size_t)h].rms >= kLeastChorusCents &&
          t.size() > chorusTimes.size())
        chorusTimes = std::move(t);
    }

    if (!chorusTimes.empty()) {
      // What the Random shape at each rate reads as, one cent deep, since
      // the pitch, unlike the level, reads in step with the depth. The same
      // rates as the level, the same left out.
      const double span = chorusTimes.back() - chorusTimes.front();
      std::array<double, kFlutterRates> rateHz{};
      std::array<Wander, kFlutterRates> rateReads{};
      int slowest = -1;

      for (int i = 0; i < kFlutterRates; ++i) {
        rateHz[(size_t)i] =
            kSlowestWanderHz * std::pow(kFastestFlutterHz / kSlowestWanderHz,
                                        (double)i / (kFlutterRates - 1));

        if (rateHz[(size_t)i] * span >= kLeastWanderTurns) {
          rateReads[(size_t)i] =
              chorusReading(chorusTimes, flutterSmooth, rateHz[(size_t)i]);

          if (slowest < 0)
            slowest = i;
        }
      }

      for (int h = 0; h < kNumHarmonics; ++h) {
        const auto &w = bends[(size_t)h];

        if (w.rms < kLeastChorusCents || w.crossings <= 0.0)
          continue;

        int best = -1;
        // Always the nearest rate, the fastest for anything faster.
        double bestMiss = 0.0;

        for (int i = 0; i < kFlutterRates; ++i)
          if (rateReads[(size_t)i].crossings > 0.0) {
            const double miss = std::abs(
                std::log(rateReads[(size_t)i].crossings / w.crossings));

            if (best < 0 || miss < bestMiss) {
              best = i;
              bestMiss = miss;
            }
          }

        // Slower than the slowest is a drift the wander is there for, and
        // the wander, read over all the partials, is the steadier reading of
        // a bend it is fast enough to make.
        if (best < 0 || w.crossings >= kChorusTopHz ||
            (result.wanderCents > 0.0f &&
             rateHz[(size_t)best] <= kFastestWanderHz) ||
            (best == slowest &&
             w.crossings < rateReads[(size_t)best].crossings) ||
            rateReads[(size_t)best].rms <= 0.0)
          continue;

        auto &c = result.partials[(size_t)h];
        c.chorusHz = (float)rateHz[(size_t)best];
        c.chorusCents = (float)std::min(kMostWanderCents,
                                        w.rms / rateReads[(size_t)best].rms);
      }
    }
  }

  // Partial n becomes channel 2n, with the stretch kept on every partial,
  // and the channel under the pitch plays the thud: a sine of its power, in
  // the partials' units, rising and falling as it does, less the half
  // period the average spreads it by.
  if (thud.found) {
    const double perAmplitude =
        (double)result.partials[(size_t)loudestIndex].level / loudest;
    const auto before = result.partials;
    result.partials = {};

    for (int h = 0; h < kNumHarmonics / 2; ++h)
      result.partials[(size_t)(2 * h + 1)] = before[(size_t)h];

    const double b = stiffnessFor((double)result.stretchCents) / 4.0;
    const double cents =
        600.0 * std::log2(1.0 + b * (double)(kNumHarmonics * kNumHarmonics));
    result.stretchCents =
        std::abs(cents) < 0.5 ? 0.0f : (float)(std::round(cents * 10.0) / 10.0);
    result.fundamentalHz *= 0.5;
    result.rootPartial = 2;

    const double spread = 0.25 / result.fundamentalHz;
    const double rise = std::max(0.0, (double)thud.rise / sampleRate - spread);
    auto &c = result.partials[0];
    c.level = (float)std::min(1.0, std::sqrt(2.0 * thud.power) * perAmplitude);
    c.delay = (float)std::clamp((double)thud.at / sampleRate - rise - noteStart,
                                0.0, kLongestDelay);
    c.attack = (float)std::max((double)kShortestAttack, rise);
    c.decay = (float)std::clamp(
        2.0 * std::max(0.0, (double)thud.fall / sampleRate - spread),
        kShortestDecay, kLongestDecay);

    // The envelope fitted through what the recording was read through,
    // when there is one.
    if (thud.amplitude > 0.0) {
      c.level = (float)std::min(1.0, thud.amplitude * perAmplitude);
      c.delay = (float)std::min(thud.delay, kLongestDelay);
      c.attack = (float)std::max((double)kShortestAttack, thud.attack);
      c.decay = (float)thud.decay;
    }
    c.sustain = 0.0f;
    c.release = c.decay;

    // It sounds at the thud's own pitch when that lies under its place, as
    // far down as the Rise shape reaches.
    if (thud.hz > 0.0)
      c.shiftCents =
          -(float)std::clamp(1200.0 * std::log2(result.fundamentalHz / thud.hz),
                             0.0, kMostLowerCents);

    // The channels between the partials sound only at the key-off. They
    // start at full level and fall at once, a millisecond that the note's
    // own onset covers, and swell back at the key-off.
    for (int k = 1; k < kNumHarmonics / 2 && result.keyOffFound; ++k)
      if (const double power = thud.gapPower[(size_t)k - 1]; power > 0.0) {
        auto &g = result.partials[(size_t)(2 * k)];
        g = Channel{};
        g.level = (float)std::min(1.0, std::sqrt(2.0 * power) * perAmplitude);
        g.attack = (float)kShortestAttack;
        g.decay = (float)kShortestDecay;
        g.sustain = 0.0f;
        g.offLevel = 1.0f;
        g.swell = (float)std::max(0.001, (double)thud.gapAt[(size_t)k - 1] /
                                                 sampleRate -
                                             noteStart - result.keyOffSeconds);
        g.release = (float)std::clamp(
            2.0 *
                std::max(0.0, (double)thud.gapFall[(size_t)k - 1] / sampleRate -
                                  spread),
            kShortestDecay, kLongestDecay);
      }

    if (thud.offPower > 0.0 && result.keyOffFound) {
      const double offAmplitude = std::sqrt(2.0 * thud.offPower) * perAmplitude;
      c.offLevel = (float)std::clamp(offAmplitude / (double)c.level, 0.0, 1.0);
      c.swell = (float)std::max(0.001, (double)thud.offAt / sampleRate -
                                           noteStart - result.keyOffSeconds);
      c.release = (float)std::clamp(
          2.0 * std::max(0.0, (double)thud.offFall / sampleRate - spread),
          kShortestDecay, kLongestDecay);
    }
  }

  // A fader stops at one, so noise louder than that takes everything down
  // with it.
  if (result.noise.level > 1.0f) {
    const float scale = 1.0f / result.noise.level;

    for (auto &p : result.partials)
      p.level *= scale;

    result.noise.level = 1.0f;
  }

  result.outcome = Outcome::Made;
  return result;
}

/// The wave that best explains a reading over the held part, once a trend of
/// the given order is taken out, searched from `slowestHz` to
/// kFastestWobbleHz and no slower than two cycles across what is held, or
/// at `onlyHz` alone when that is set.
Wave findWave(const std::vector<double> &seconds, const std::vector<double> &y,
              double from, double to, int trendOrder, double slowestHz,
              double onlyHz) {
  std::vector<double> t, v;

  for (size_t i = 0; i < seconds.size(); ++i)
    if (seconds[i] >= from && seconds[i] <= to) {
      t.push_back(seconds[i]);
      v.push_back(y[i]);
    }

  Wave best;

  if (t.size() < 32 || to - from < 2.0 / kFastestWobbleHz)
    return best;

  // The trend, by least squares on powers of the time from the middle.
  const double middle = 0.5 * (t.front() + t.back());
  const auto terms = (size_t)trendOrder + 1;
  std::vector<double> normal(terms * terms, 0.0), right(terms, 0.0);

  for (size_t i = 0; i < t.size(); ++i) {
    double pi = 1.0;

    for (size_t a = 0; a < terms; ++a) {
      double pj = 1.0;

      for (size_t b = 0; b < terms; ++b) {
        normal[a * terms + b] += pi * pj;
        pj *= t[i] - middle;
      }

      right[a] += pi * v[i];
      pi *= t[i] - middle;
    }
  }

  // Gaussian elimination, the system being small and well conditioned.
  for (size_t c = 0; c < terms; ++c) {
    const double pivot = normal[c * terms + c];

    if (std::abs(pivot) < 1.0e-12)
      return best;

    for (size_t r = c + 1; r < terms; ++r) {
      const double k = normal[r * terms + c] / pivot;

      for (size_t b = c; b < terms; ++b)
        normal[r * terms + b] -= k * normal[c * terms + b];

      right[r] -= k * right[c];
    }
  }

  std::vector<double> trend(terms, 0.0);

  for (size_t c = terms; c-- > 0;) {
    double sum = right[c];

    for (size_t b = c + 1; b < terms; ++b)
      sum -= normal[c * terms + b] * trend[b];

    trend[c] = sum / normal[c * terms + c];
  }

  double variance = 0.0;

  for (size_t i = 0; i < t.size(); ++i) {
    double fit = 0.0, power = 1.0;

    for (size_t a = 0; a < terms; ++a) {
      fit += trend[a] * power;
      power *= t[i] - middle;
    }

    v[i] -= fit;
    variance += v[i] * v[i];
  }

  if (variance <= 0.0)
    return best;

  const auto fitAt = [&](double hz) {
    double cc = 0.0, ss = 0.0, cs = 0.0, cy = 0.0, sy = 0.0;

    for (size_t i = 0; i < t.size(); ++i) {
      const double w = kTwoPi * hz * t[i];
      const double c = std::cos(w), s = std::sin(w);
      cc += c * c;
      ss += s * s;
      cs += c * s;
      cy += c * v[i];
      sy += s * v[i];
    }

    const double det = cc * ss - cs * cs;
    Wave w;

    if (std::abs(det) < 1.0e-12)
      return w;

    const double a = (cy * ss - sy * cs) / det;
    const double b = (sy * cc - cy * cs) / det;

    w.hz = hz;
    w.amplitude = std::hypot(a, b);
    w.phase = std::atan2(-b, a);
    w.explains = (a * cy + b * sy) / variance;
    return w;
  };

  if (onlyHz > 0.0)
    return fitAt(onlyHz);

  const double slowest = std::max(slowestHz, 2.0 / (to - from));

  for (double hz = slowest; hz <= kFastestWobbleHz; hz += 0.02) {
    const auto w = fitAt(hz);

    if (w.explains > best.explains)
      best = w;
  }

  for (double hz = best.hz - 0.02; hz <= best.hz + 0.02; hz += 0.001) {
    const auto w = fitAt(hz);

    if (w.explains > best.explains)
      best = w;
  }

  return best;
}

/// The recording read faster where the vibrato takes it flat and slower
/// where it takes it sharp, so the pitch holds still. Through a windowed
/// sinc, so nothing up to the top of the band is dulled.
std::vector<float> holdPitch(const std::vector<float> &x, double sampleRate,
                             const Wave &vibrato) {
  const auto n = x.size();
  std::vector<double> place(n + 1, 0.0);

  for (size_t i = 0; i < n; ++i) {
    const double t = (double)i / sampleRate;
    const double cents =
        vibrato.amplitude * std::cos(kTwoPi * vibrato.hz * t + vibrato.phase);
    place[i + 1] = place[i] + std::exp2(cents / 1200.0);
  }

  constexpr int kHalf = 16;
  std::vector<float> y((size_t)std::floor(place[n]), 0.0f);
  size_t i = 0;

  for (size_t k = 0; k < y.size(); ++k) {
    while (i + 1 < n && place[i + 1] <= (double)k)
      ++i;

    const double from =
        (double)i +
        ((double)k - place[i]) / std::max(1.0e-9, place[i + 1] - place[i]);
    const auto centre = (long)std::floor(from);
    double sum = 0.0;

    for (long j = centre - kHalf + 1; j <= centre + kHalf; ++j) {
      if (j < 0 || j >= (long)n)
        continue;

      const double d = from - (double)j;
      const double sinc =
          std::abs(d) < 1.0e-9 ? 1.0 : std::sin(kPi * d) / (kPi * d);
      const double window = 0.5 + 0.5 * std::cos(kPi * d / (double)kHalf);
      sum += (double)x[(size_t)j] * sinc * window;
    }

    y[k] = (float)sum;
  }

  return y;
}

/// The recording with a tremolo of `tremolo` decibels taken back out.
std::vector<float> holdLevel(std::vector<float> x, double sampleRate,
                             const Wave &tremolo) {
  for (size_t i = 0; i < x.size(); ++i) {
    const double t = (double)i / sampleRate;
    const double db =
        tremolo.amplitude * std::cos(kTwoPi * tremolo.hz * t + tremolo.phase);
    x[i] = (float)((double)x[i] * std::pow(10.0, -db / 20.0));
  }

  return x;
}

/// Where each partial sits between the two sides of a stereo recording, as
/// its pan. Each side is tuned in on the partial through the window its
/// level was read with, every kWidthHopSeconds, and summed over the whole
/// recording by power, so the loud part counts most. A partial louder on one
/// side is panned there by equal power, the way the engine pans it, so it
/// keeps the share of its power each side has.
void readWidth(Result &result, const std::vector<float> &left,
               const std::vector<float> &right, double sampleRate) {
  const double b = stiffnessFor((double)result.stretchCents);
  const auto place = [&](int k) {
    const double nk = (double)k;
    return nk * (double)result.fundamentalHz *
           std::sqrt(std::max(1.0e-9, 1.0 + b * nk * nk));
  };

  const int hop = std::max(1, (int)std::lround(kWidthHopSeconds * sampleRate));
  const int n = (int)std::min(left.size(), right.size());
  TunedIn onLeft(left), onRight(right);

  for (int h = 1; h <= kNumHarmonics; ++h) {
    auto &c = result.partials[(size_t)h - 1];

    if (c.level <= 0.0f || place(h) >= 0.45 * sampleRate)
      continue;

    const double spacing = 0.5 * (place(h + 1) - place(h - 1));
    const int length = std::max(
        8, (int)std::lround(3.0 * sampleRate / std::max(1.0, spacing)));
    const double omega = kTwoPi * place(h) / sampleRate;

    onLeft.tune(omega, length);
    onRight.tune(omega, length);

    double powerLeft = 0.0, powerRight = 0.0;

    for (int i = 0; i < n; i += hop) {
      powerLeft += std::norm(onLeft.at(i));
      powerRight += std::norm(onRight.at(i));
    }

    const double sum = powerLeft + powerRight;

    if (sum > 0.0)
      c.pan = (float)std::clamp((powerRight - powerLeft) / sum, -1.0, 1.0);
  }
}

} // namespace

Result analyse(const std::vector<float> &input, double sampleRate,
               const std::vector<float> &side) {
  Motion motion;
  const auto first = analyseOnce(input, sampleRate, false, &motion);

  if (first.outcome != Outcome::Made)
    return first;

  std::vector<float> steady(
      input.begin(),
      input.begin() +
          (long)std::min(input.size(), (size_t)(kLongestSeconds * sampleRate)));

  // The vibrato, from the pitch. Taken out before anything else is read, so
  // the partials stand still in their windows and leave the gaps between
  // them to the noise.
  auto vibrato =
      findWave(motion.seconds, motion.cents, motion.heldFrom, motion.heldTo, 1);
  const bool hasVibrato = vibrato.amplitude >= kLeastVibratoCents &&
                          vibrato.explains >= kLeastWobbleShare;

  if (hasVibrato) {
    const auto raw = steady;
    steady = holdPitch(raw, sampleRate, vibrato);
    analyseOnce(steady, sampleRate, false, &motion);

    // What is left at its rate, added as the same wave, with the recording
    // held again from the start each time.
    for (int k = 0; k < kVibratoRereads; ++k) {
      const auto left =
          findWave(motion.seconds, motion.cents, motion.heldFrom, motion.heldTo,
                   1, kSlowestWobbleHz, vibrato.hz);

      if (left.amplitude < kVibratoLeftCents)
        break;

      const double re = vibrato.amplitude * std::cos(vibrato.phase) +
                        left.amplitude * std::cos(left.phase);
      const double im = vibrato.amplitude * std::sin(vibrato.phase) +
                        left.amplitude * std::sin(left.phase);
      vibrato.amplitude = std::hypot(re, im);
      vibrato.phase = std::atan2(im, re);
      steady = holdPitch(raw, sampleRate, vibrato);
      analyseOnce(steady, sampleRate, false, &motion);
    }
  }

  // The tremolo, from the loudness in decibels, with the decay taken out as
  // a curve.
  std::vector<double> db(motion.total.size());

  for (size_t i = 0; i < db.size(); ++i)
    db[i] = toDb(motion.total[i]);

  const auto tremolo =
      findWave(motion.seconds, db, motion.heldFrom, motion.heldTo, 2);
  const bool hasTremolo = tremolo.amplitude >= kLeastTremoloDb &&
                          tremolo.explains >= kLeastWobbleShare;

  if (hasTremolo)
    steady = holdLevel(std::move(steady), sampleRate, tremolo);

  auto result = analyseOnce(steady, sampleRate, true, nullptr, !hasTremolo);

  if (result.outcome != Outcome::Made)
    return first;

  // The pitch modulator plays a vibrato, a fall onto the note or a wander,
  // in that order, from the steadiest.
  if (hasVibrato) {
    result.vibratoHz = (float)vibrato.hz;
    result.vibratoCents = (float)vibrato.amplitude;
    result.fallHz = 0.0f;
    result.fallCents = 0.0f;
  }

  if (hasVibrato || std::abs(result.fallCents) > 0.0f) {
    result.wanderHz = 0.0f;
    result.wanderCents = 0.0f;

    for (auto &c : result.partials)
      c.chorusCents = 0.0f;
  }

  // The tremolo and the partials' own level movement share the tremolo,
  // and the steady tremolo comes first.
  if (hasTremolo)
    for (auto &c : result.partials) {
      c.flutter = 0.0f;
      c.tremoloDepth = 0.0f;
    }

  // The tremolo takes away from the fader: full at the top of its swing and
  // 1 - depth at the bottom, which is twice its swing in decibels below.
  if (hasTremolo) {
    result.tremoloHz = (float)tremolo.hz;
    result.tremoloDepth =
        (float)(1.0 - std::pow(10.0, -2.0 * tremolo.amplitude / 20.0));
  }

  // The two sides, from the middle and the side, with the vibrato taken out
  // of both the way it was out of the middle.
  if (!side.empty()) {
    const auto length = std::min(input.size(), side.size());
    std::vector<float> left(length), right(length);

    for (size_t i = 0; i < length; ++i) {
      left[i] = input[i] + side[i];
      right[i] = input[i] - side[i];
    }

    if (hasVibrato) {
      left = holdPitch(left, sampleRate, vibrato);
      right = holdPitch(right, sampleRate, vibrato);
    }

    readWidth(result, left, right, sampleRate);
  }

  return result;
}

void applyTo(const Result &result, SynthParams &p) {
  for (int h = 0; h < kNumHarmonics; ++h) {
    const auto &c = result.partials[(size_t)h];
    auto &o = p.osc[(size_t)h];

    o = OscParams{};
    o.tuneBlend = 1.0f;
    o.volume = c.level;
    o.delay = c.delay;
    o.attack = c.attack;
    o.decay = c.decay;
    o.sustain = c.sustain;
    o.release = c.release;
    o.swell = c.swell;
    o.offLevel = c.offLevel;
    o.pan = c.pan;
    o.audible = true;

    if (std::abs(c.shiftCents) > 0.0f) {
      o.pmShape = c.shiftCents < 0.0f ? LfoShape::Rise : LfoShape::Fall;
      o.pmRateHz = kSlowestPitchModHz;
      o.pmDepthCents = std::abs(c.shiftCents);
    } else if (result.vibratoCents > 0.0f) {
      o.pmRateHz = result.vibratoHz;
      o.pmDepthCents = result.vibratoCents;
    } else if (std::abs(result.fallCents) > 0.0f) {
      o.pmShape = result.fallCents > 0.0f ? LfoShape::Fall : LfoShape::Rise;
      o.pmRateHz = result.fallHz;
      o.pmDepthCents = std::abs(result.fallCents);
    } else if (c.chorusCents > 0.0f) {
      o.pmShape = LfoShape::Random;
      o.pmRateHz = c.chorusHz;
      o.pmDepthCents = c.chorusCents;
    } else if (result.wanderCents > 0.0f) {
      o.pmShape = LfoShape::Random;
      o.pmRateHz = result.wanderHz;
      o.pmDepthCents = result.wanderCents;
    }

    if (result.tremoloDepth > 0.0f) {
      o.amRateHz = result.tremoloHz;
      o.amDepth = result.tremoloDepth;
    } else if (c.tremoloDepth > 0.0f) {
      o.amShape = LfoShape::Sine;
      o.amRateHz = c.tremoloHz;
      o.amDepth = c.tremoloDepth;
    } else if (c.fadeSeconds > 0.0f) {
      o.amShape = LfoShape::Sine;
      o.amRateHz = 0.5f / c.fadeSeconds;
      o.amDepth = 1.0f;
    } else if (c.flutter > 0.0f) {
      o.amShape = LfoShape::Random;
      o.amRateHz = c.flutterHz;
      o.amDepth = c.flutter;
    }
  }

  const auto &c = result.noise;
  p.noise = NoiseParams{};
  p.noise.colour = result.noiseColour;
  p.noise.volume = c.level;
  p.noise.delay = c.delay;
  p.noise.attack = c.attack;
  p.noise.decay = c.decay;
  p.noise.sustain = c.sustain;
  p.noise.release = c.release;
  p.noise.swell = c.swell;
  p.noise.offLevel = c.offLevel;
  p.noise.audible = true;

  if (result.tremoloDepth > 0.0f) {
    p.noise.amRateHz = result.tremoloHz;
    p.noise.amDepth = result.tremoloDepth;
  } else if (result.noiseHitDepth > 0.0f) {
    p.noise.amShape = LfoShape::Fall;
    p.noise.amRateHz = result.noiseHitHz;
    p.noise.amDepth = result.noiseHitDepth;
  }

  p.global.stretchCents = result.stretchCents;
  p.global.character = result.character;
}

} // namespace ovt::resynthesis
