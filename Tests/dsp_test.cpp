// Standalone tests for the JUCE-free DSP core.
//
//   c++ -std=c++17 -O2 -I Source Tests/dsp_test.cpp Source/dsp/*.cpp -o
//   dsp_test && ./dsp_test
//
// Every SynthEngine here is built on the heap and read through a reference,
// since a few of them on the stack overflow the 1 MB main thread stack MSVC
// gives.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <functional>
#include <limits>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "dm/dsp/OutputStage.h"
#include "dsp/BucketEcho.h"
#include "dsp/BusDrive.h"
#include "dsp/Character.h"
#include "dsp/DigitalEcho.h"
#include "dsp/Drift.h"
#include "dsp/Envelope.h"
#include "dsp/Halfband.h"
#include "dsp/Harmonics.h"
#include "dsp/KarplusString.h"
#include "dsp/PlateReverb.h"
#include "dsp/Resynthesis.h"
#include "dsp/Reverb.h"
#include "dsp/SineTable.h"
#include "dsp/SympatheticStrings.h"
#include "dsp/SynthEngine.h"
#include "dsp/TapeEcho.h"
#include "dsp/Temperament.h"
#include "dsp/Tempo.h"
#include "dsp/Voice.h"
#include "dsp/Wobble.h"

#include "music_utils_chord_types.h"

using namespace ovt;

namespace {

int failures = 0;
int checks = 0;

/// Counts a check, and prints it when it fails.
void check(bool ok, const std::string &what) {
  ++checks;
  if (!ok) {
    ++failures;
    std::printf("  FAIL  %s\n", what.c_str());
  }
}

void section(const char *name) { std::printf("\n== %s ==\n", name); }

/// How far under the note's harmonics what a synced partial folds back must
/// stay, A6 with its third partial a whole tone and more off its harmonic,
/// the hardest case in testSyncToTheNote. The polyBLEP and polyBLAMP leave
/// -40 dB there at 44.1 kHz, -41 dB at 48 kHz and -48 dB at 96 kHz, where
/// the restart left plain gives -27, -29 and -34.
constexpr double kSyncAliasDb = -38.0;

/// Single-bin DFT magnitude with a Hann window, whose low sidelobes keep a
/// strong partial from hiding the low-level alias images being looked for.
double binMagnitude(const std::vector<float> &x, double freq,
                    double sampleRate) {
  double re = 0.0, im = 0.0, norm = 0.0;
  const double w = 6.283185307179586 * freq / sampleRate;
  const double N = (double)x.size();

  for (size_t n = 0; n < x.size(); ++n) {
    const double win =
        0.5 * (1.0 - std::cos(6.283185307179586 * (double)n / N));

    re += win * x[n] * std::cos(w * (double)n);
    im -= win * x[n] * std::sin(w * (double)n);
    norm += win;
  }

  return std::sqrt(re * re + im * im) / norm;
}

/// The amplitude of one frequency between two samples, through a Hann window
/// over just that stretch, so a sine at full scale reads one. Each sample is
/// measured at its place in the whole buffer, so stretches can be compared by
/// phase as well.
double levelBetween(const std::vector<float> &x, size_t from, size_t to,
                    double hz, double sr) {
  constexpr double kTwoPi = 6.283185307179586;
  double re = 0.0, im = 0.0, norm = 0.0;

  for (size_t n = from; n < to && n < x.size(); ++n) {
    const auto w =
        0.5 *
        (1.0 - std::cos(kTwoPi * (double)(n - from) / (double)(to - from)));

    re += w * (double)x[n] * std::cos(kTwoPi * hz * (double)n / sr);
    im -= w * (double)x[n] * std::sin(kTwoPi * hz * (double)n / sr);
    norm += w;
  }

  return norm > 0.0 ? 2.0 * std::hypot(re, im) / norm : 0.0;
}

/// Mean magnitude across a band. A single bin of noise varies wildly, so a
/// spectral claim about noise needs many bins averaged.
double bandMagnitude(const std::vector<float> &x, double lowHz, double highHz,
                     double sampleRate, int bins = 40) {
  double sum = 0.0;

  for (int k = 0; k < bins; ++k) {
    const double t = (double)k / (double)(bins - 1);
    sum += binMagnitude(x, lowHz + t * (highHz - lowHz), sampleRate);
  }

  return sum / (double)bins;
}

/// A patch with every partial at the same fader, a short envelope, full level
/// at any velocity and every modulation amount at zero.
SynthParams makeFlatParams(float volumePerPartial) {
  SynthParams p;

  for (auto &o : p.osc) {
    o.tuneBlend = 0.0f;
    o.pmRateHz = 4.0f;
    o.pmDepthCents = 0.0f;
    o.attack = 0.001f;
    o.decay = 0.100f;
    o.sustain = 1.0f;
    o.release = 0.100f;
    o.amRateHz = 4.0f;
    o.amDepth = 0.0f;
    o.velAmount = 0.0f; // full level regardless of velocity
    o.volume = volumePerPartial;
    o.audible = true;
  }

  p.global.masterGain = 1.0f;
  p.global.bendSemitones = 0.0f;
  p.global.phaseReset = true;
  p.global.safetyClip = false;

  // The curve the velocity tests were written against. The Decibels curve has
  // its own, see testVelocityCurve.
  p.global.velocityCurve = VelocityCurve::Classic;

  return p;
}

} // namespace

// -----------------------------------------------------------------------------
// 1. The tuning table the synth derives must match the reference overtone
// table.
// -----------------------------------------------------------------------------
void testTuningTable() {
  section("Tuning table vs reference");

  struct Row {
    int n, semis, cents;
    const char *interval;
  };

  static const Row reference[32] = {
      {1, 0, 0, "prime/octave"},
      {2, 12, 0, "prime/octave"},
      {3, 19, 2, "fifth"},
      {4, 24, 0, "prime/octave"},
      {5, 28, -14, "major third"},
      {6, 31, 2, "fifth"},
      {7, 34, -31, "minor seventh"},
      {8, 36, 0, "prime/octave"},
      {9, 38, 4, "major second"},
      {10, 40, -14, "major third"},
      {11, 42, -49, "tritone"},
      {12, 43, 2, "fifth"},
      {13, 44, 41, "minor sixth"},
      {14, 46, -31, "minor seventh"},
      {15, 47, -12, "major seventh"},
      {16, 48, 0, "prime/octave"},
      {17, 49, 5, "minor second"},
      {18, 50, 4, "major second"},
      {19, 51, -2, "minor third"},
      {20, 52, -14, "major third"},
      {21, 53, -29, "fourth"},
      {22, 54, -49, "tritone"},
      {23, 54, 28, "tritone"},
      {24, 55, 2, "fifth"},
      {25, 56, -27, "minor sixth"},
      {26, 56, 41, "minor sixth"},
      {27, 57, 6, "major sixth"},
      {28, 58, -31, "minor seventh"},
      {29, 58, 30, "minor seventh"},
      {30, 59, -12, "major seventh"},
      {31, 59, 45, "major seventh"},
      {32, 60, 0, "prime/octave"},
  };

  for (int i = 0; i < kNumHarmonics; ++i) {
    const auto &h = harmonic(i);
    const auto &r = reference[i];

    check(h.harmonic == r.n, "harmonic number " + std::to_string(i));
    check(h.etSemitones == r.semis, "semitones for n=" + std::to_string(r.n) +
                                        " got " +
                                        std::to_string(h.etSemitones) +
                                        " want " + std::to_string(r.semis));
    check((int)std::lround(h.jiCents) == r.cents,
          "cents for n=" + std::to_string(r.n) + " got " +
              std::to_string(std::lround(h.jiCents)) + " want " +
              std::to_string(r.cents));
    check(std::string(intervalName(h.pitchClass)) == r.interval,
          "interval for n=" + std::to_string(r.n) + " got " +
              intervalName(h.pitchClass) + " want " + r.interval);
  }
}

// -----------------------------------------------------------------------------
// 2. blend == 1 must land on an exact n:1 ratio, blend == 0 on an exact 12-TET
// semitone.
// -----------------------------------------------------------------------------
void testStretch() {
  section("Stretch");

  // Zero has to be exactly the harmonic series, or every preset ever saved
  // changes underneath it.
  bool neutral = true;
  for (int i = 0; i < kNumHarmonics; ++i) {
    neutral &= inharmonicCents(i, 0.0) == 0.0;
    neutral &= semitoneOffset(i, 1.0, 0.0) == semitoneOffset(i, 1.0);
  }

  check(neutral, "zero stretch is the plain harmonic series");

  // The dial is calibrated on the top partial, so it should read back exactly.
  bool calibrated = true;
  for (double cents : {-600.0, -100.0, 25.0, 150.0, 1200.0})
    calibrated &=
        std::abs(inharmonicCents(kNumHarmonics - 1, cents) - cents) < 1.0e-9;

  check(calibrated, "the dial reads the displacement of the top partial");

  // The fundamental is the fundamental whatever else moves.
  bool rooted = true;
  for (double cents : {-600.0, -100.0, 150.0, 1200.0})
    rooted &= std::abs(inharmonicCents(0, cents)) < 3.0;

  check(rooted, "and barely moves the fundamental (" +
                    std::to_string(inharmonicCents(0, 1200.0)) +
                    " cents at "
                    "full stretch)");

  // Rising faster than linearly up the series is what makes it a stiff string.
  // A detune moves every gap alike. Here each gap is wider than the one below.
  bool accelerating = true;
  double previous = 0.0;

  for (int i = 1; i < kNumHarmonics; ++i) {
    const auto gap = inharmonicCents(i, 300.0) - inharmonicCents(i - 1, 300.0);
    accelerating &= gap > previous;
    previous = gap;
  }

  check(accelerating, "every partial is pushed further than the one below it");

  // Negative compresses, and stays a real frequency all the way down.
  bool compresses = true;
  for (int i = 0; i < kNumHarmonics; ++i)
    compresses &= inharmonicCents(i, -600.0) <= 0.0 &&
                  std::isfinite(inharmonicCents(i, -600.0));

  check(compresses, "and negative pulls them in without collapsing");

  // A quarter of a semitone on the octave above the fundamental is roughly
  // where a real piano sits, so partial 2 should still be nearly clean when
  // partial 32 is 150 cents out.
  std::printf("  at +150 ct on the top: partial 2 %+.2f, partial 8 %+.2f, "
              "partial 32 %+.2f cents\n",
              inharmonicCents(1, 150.0), inharmonicCents(7, 150.0),
              inharmonicCents(31, 150.0));

  check(inharmonicCents(1, 150.0) < 1.0,
        "piano-sized stretch leaves the low partials alone");
}

/// Keyboard tracking thins a high note's upper partials and keeps its
/// fundamental, and leaves everything at or below the fundamental alone.
void testTracking() {
  section("Keyboard tracking");

  constexpr double sr = 48000.0;
  constexpr int N = 24000;

  // Off has to be exactly off.
  bool neutral = true;
  for (double hz : {50.0, 500.0, 5000.0, 20000.0})
    neutral &= trackingGain(hz, 100.0, 0.0) == 1.0f;

  check(neutral, "zero dB per octave changes nothing");

  // Everything at or below the fundamental is left alone, whatever the slope.
  check(trackingGain(100.0, 100.0, 12.0) == 1.0f,
        "the fundamental is never touched");

  // A bass note lives below the rolloff, so most of its series survives.
  const auto bassTop = trackingGain(55.0 * 32.0, 55.0, 6.0);
  const auto trebleTop = trackingGain(880.0 * 32.0, 880.0, 6.0);

  std::printf("  at 6 dB/oct, partial 32 keeps %.3f at A1 and %.3f at A5\n",
              bassTop, trebleTop);

  check(bassTop > trebleTop,
        "the same partial survives better on a low note than a high one");

  check(bassTop > 0.4f, "a bass note keeps most of its series");
  check(trebleTop < 0.1f, "a treble note loses the top of its");

  // Rendered, which is the claim that matters: the same patch played two
  // octaves apart thins out, and the drop is in the upper partials alone.
  const auto ratioAt = [&](int note, float slope) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(4);

    auto p = makeFlatParams(0.0f);
    for (auto &o : p.osc) {
      o.sustain = 1.0f;
      o.tuneBlend = 1.0f;
    }

    p.global.trackDbPerOctave = slope;
    p.osc[0].volume = 0.4f;
    p.osc[7].volume = 0.4f;

    engine.noteOn(note, 1.0f, p);

    std::vector<float> l((size_t)N), r((size_t)N);
    engine.render(l.data(), r.data(), N, p);

    const auto f0 = 440.0 * std::exp2((double)(note - 69) / 12.0);

    return std::make_pair(binMagnitude(l, f0, sr),
                          binMagnitude(l, f0 * 8.0, sr));
  };

  const auto lowOff = ratioAt(45, 0.0f);  // A2
  const auto highOff = ratioAt(81, 0.0f); // A5
  const auto lowOn = ratioAt(45, 8.0f);
  const auto highOn = ratioAt(81, 8.0f);

  const auto balance = [](std::pair<double, double> v) {
    return v.second / std::max(1.0e-9, v.first);
  };

  std::printf("  partial 8 against the fundamental: off %.3f at A2, %.3f at "
              "A5; on %.3f and %.3f\n",
              balance(lowOff), balance(highOff), balance(lowOn),
              balance(highOn));

  check(std::abs(balance(lowOff) - balance(highOff)) < 0.1,
        "with tracking off the spectrum is the same at both pitches");

  check(balance(highOn) < 0.4 * balance(lowOn),
        "with it on the high note is markedly thinner");

  // Duller at the same level: the fundamental must survive the move.
  check(lowOn.first > 0.5 * lowOff.first && highOn.first > 0.5 * highOff.first,
        "and the fundamental is left where it was at both pitches");
}

/// Where a partial starts its cycle with phase reset on. The bottom of the
/// ATTACK row moves it from a rising zero crossing at the shortest attack, the
/// softest onset, to the partial's own peak, the hardest. A low note's onset is
/// set by its period.
void testStartPhase() {
  section("Start phase");

  constexpr double sr = 48000.0;
  constexpr int N = 4800;

  // ---- the scale ----------------------------------------------------------
  const auto close = [](double a, double b) { return std::abs(a - b) < 1e-4; };

  check(close(struckOnset(0.005f, 1.0f).seconds, 0.005) &&
            close(struckOnset(0.005f, 4.0f).seconds,
                  struckAttack(0.005f, 4.0f)) &&
            close(struckOnset(2.0f, 256.0f).seconds, kMaxAttackSeconds),
        "within the times, the onset is the attack it always was, ceiling "
        "and all");

  check(close(struckOnset(-1.0f, 1.0f).turns, 0.25) &&
            close(struckOnset(-0.5f, 1.0f).turns, 0.125) &&
            struckOnset(-1.0f, 1.0f).seconds <= 0.0f,
        "below them, the knob chooses where in its cycle a partial starts, "
        "with no attack time");

  // A light touch moves up the same scale: two octaves is the whole region.
  check(close(struckOnset(-1.0f, 2.0f).turns, 0.125),
        "an octave of STRIKE takes a peak start halfway to the crossing");
  check(close(struckOnset(-1.0f, 256.0f).seconds,
              kShortestAttack * std::pow(2.0, 6.0)),
        "and eight carry it past the crossing into a short attack");

  // ---- what that does to a low note ---------------------------------------
  //
  // A1, where the fundamental needs 4.5 ms to reach its peak from a zero
  // crossing and the shortest attack is 0.2 ms.
  const auto onsetOf = [&](float attack) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(1);

    auto p = makeFlatParams(0.0f);
    for (auto &o : p.osc) {
      o.attack = 0.0005f;
      o.sustain = 1.0f;
      o.decay = 1.0f;
      o.velAmount = 0.0f;
    }

    p.osc[0].volume = 0.8f;
    p.osc[0].attack = attack;
    p.global.phaseReset = true;
    p.global.safetyClip = false;

    engine.noteOn(33, 1.0f, p); // A1, 55 Hz

    std::vector<float> l((size_t)N), r((size_t)N);
    engine.render(l.data(), r.data(), N, p);

    // How much has arrived one millisecond in, against everything it reaches,
    // counted from where the sound starts, a little after the first sample.
    // The bus stage and the output stage lookahead both delay it, see
    // BusDrive::kLatency and dm::OutputStage::kLookaheadSeconds.
    const int late = BusDrive::kLatency + engine.outputLatency();

    double early = 0.0, whole = 0.0;
    for (int n = late; n < N; ++n) {
      const auto v = std::abs((double)l[(size_t)n]);
      whole = std::max(whole, v);
      if (n - late < (int)(0.001 * sr))
        early = std::max(early, v);
    }

    return whole > 0.0 ? early / whole : 0.0;
  };

  const auto atZero = onsetOf(0.0005f);
  const auto atHalf = onsetOf(-0.5f);
  const auto atPeak = onsetOf(-1.0f);

  std::printf("  A1 after 1 ms: %.0f%% from a zero crossing, %.0f%% from 45 "
              "degrees, %.0f%% from the peak\n",
              100.0 * atZero, 100.0 * atHalf, 100.0 * atPeak);

  // A millisecond at 55 Hz is 20 degrees of the cycle, and sin(20) is 0.34:
  // the envelope finished half a millisecond ago and a third of the sound has
  // arrived, which is the zero crossing doing its job.
  check(atZero > 0.28 && atZero < 0.40,
        "from a zero crossing a low note is a third started after a "
        "millisecond, whatever the attack says (" +
            std::to_string(atZero) + ")");
  check(atPeak > 0.9, "from the peak it is essentially all there (" +
                          std::to_string(atPeak) + ")");
  check(atHalf > atZero + 0.2 && atHalf < atPeak,
        "and from 45 degrees it is in between (" + std::to_string(atHalf) +
            ")");
}

/// Moving ATTACK while a note sounds changes the attack that note is running.
void testAttackFollowsTheKnob() {
  section("ATTACK moved while a note sounds");

  // Moving the attack knob mid-note has to take effect: a note started on a
  // two-second attack and moved to five milliseconds a tenth of a second in
  // should be all there shortly after.
  constexpr double sr = 48000.0;
  constexpr int first = 4800, second = 2400;

  const auto levelAfter = [&](float startAttack, float movedAttack) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(1);

    auto p = makeFlatParams(0.0f);
    for (auto &o : p.osc) {
      o.sustain = 1.0f;
      o.decay = 1.0f;
      o.velAmount = 0.0f;
    }

    p.osc[0].volume = 0.8f;
    p.osc[0].attack = startAttack;
    p.global.safetyClip = false;

    engine.noteOn(57, 1.0f, p);

    std::vector<float> l((size_t)first), r((size_t)first);
    engine.render(l.data(), r.data(), first, p);

    p.osc[0].attack = movedAttack;
    l.assign((size_t)second, 0.0f);
    r.assign((size_t)second, 0.0f);
    engine.render(l.data(), r.data(), second, p);

    // The last 20 ms, by which time a 5 ms attack is long finished.
    double peak = 0.0;
    for (int n = second - 960; n < second; ++n)
      peak = std::max(peak, std::abs((double)l[(size_t)n]));
    return peak;
  };

  const double full = levelAfter(0.005f, 0.005f);
  const double moved = levelAfter(2.0f, 0.005f);
  const double kept = levelAfter(2.0f, 2.0f);

  check(full > 0.0 && moved > 0.9 * full,
        "a slow attack moved to a fast one mid-note arrives at full level");
  check(kept < 0.2 * full,
        "and one left slow is still on its way, so the test can tell");
}

/// The fixed temperaments: their defining intervals, closed circles, A on the
/// reference, the root rotating the pattern and the wolf where an organ builder
/// puts it.
void testTemperaments() {
  section("Temperaments");

  // The two commas everything else is built from.
  check(std::abs(tuning::kPythagoreanComma - 23.460) < 0.001,
        "the Pythagorean comma comes out at 23.460 cents (" +
            std::to_string(tuning::kPythagoreanComma) + ")");

  check(std::abs(tuning::kSyntonicComma - 21.506) < 0.001,
        "the syntonic comma comes out at 21.506 cents (" +
            std::to_string(tuning::kSyntonicComma) + ")");

  const auto interval = [](Temperament t, int semitones) {
    const auto &o = temperamentOffsets(t);
    return 100.0 * semitones + o[(size_t)semitones] - o[0];
  };

  const auto pureThird = tuning::kPureMajorThird;

  // Quarter-comma meantone exists to make the major third pure. The third
  // has to be exact for the quarter to be a quarter.
  check(std::abs(interval(Temperament::QuarterComma, 4) - pureThird) < 0.001,
        "quarter-comma meantone's major third is pure (" +
            std::to_string(interval(Temperament::QuarterComma, 4)) + ")");

  check(std::abs(interval(Temperament::Just, 4) - pureThird) < 0.001,
        "and so is just intonation's");

  // Pythagorean exists to make the fifth pure, at the third's expense.
  check(std::abs(interval(Temperament::Pythagorean, 7) - tuning::kPureFifth) <
            0.001,
        "Pythagorean's fifth is pure (" +
            std::to_string(interval(Temperament::Pythagorean, 7)) + ")");

  check(interval(Temperament::Pythagorean, 4) > 407.0,
        "and its major third is wide, which is the price (" +
            std::to_string(interval(Temperament::Pythagorean, 4)) + ")");

  // The two well temperaments are known by their thirds.
  check(std::abs(interval(Temperament::Werckmeister3, 4) - 390.225) < 0.01,
        "Werckmeister III's major third is 390.2 cents (" +
            std::to_string(interval(Temperament::Werckmeister3, 4)) + ")");

  check(std::abs(interval(Temperament::Young, 4) - 392.18) < 0.01,
        "Young's is 392.2 (" + std::to_string(interval(Temperament::Young, 4)) +
            ")");

  // Kirnberger III keeps meantone's pure C-E, and puts the whole of the
  // syntonic comma into the four fifths that make it.
  check(std::abs(interval(Temperament::KirnbergerIII, 4) - pureThird) < 0.001,
        "Kirnberger III's major third is pure (" +
            std::to_string(interval(Temperament::KirnbergerIII, 4)) + ")");

  check(std::abs(interval(Temperament::KirnbergerIII, 7) -
                 (tuning::kPureFifth - tuning::kSyntonicComma / 4.0)) < 0.001,
        "and its fifth is meantone's (" +
            std::to_string(interval(Temperament::KirnbergerIII, 7)) + ")");

  // Vallotti is Young's pattern a fifth lower, so on any root it is Young on
  // the root a fifth below, note for note.
  {
    bool same = true;
    for (int root = 0; root < 12; ++root)
      for (int note = 0; note < 128; ++note)
        same &=
            std::abs(noteFrequency(note, Temperament::Vallotti, root, 440.0) -
                     noteFrequency(note, Temperament::Young, (root + 5) % 12,
                                   440.0)) < 1.0e-9;

    check(same, "Vallotti on any root is Young on the root a fifth below");
  }

  // Which makes them two temperaments on the same root: Vallotti tempers F-C
  // and leaves B-F# pure, and Young the other way round.
  const auto fifthOn = [](Temperament t, int pitchClass) {
    const auto &o = temperamentOffsets(t);
    return 700.0 + o[(size_t)((pitchClass + 7) % 12)] - o[(size_t)pitchClass];
  };

  const auto sixth = tuning::kPureFifth - tuning::kPythagoreanComma / 6.0;

  check(std::abs(fifthOn(Temperament::Vallotti, 5) - sixth) < 0.001 &&
            std::abs(fifthOn(Temperament::Vallotti, 11) - tuning::kPureFifth) <
                0.001,
        "Vallotti tempers F-C and leaves B-F# pure (" +
            std::to_string(fifthOn(Temperament::Vallotti, 5)) + ", " +
            std::to_string(fifthOn(Temperament::Vallotti, 11)) + ")");

  check(std::abs(fifthOn(Temperament::Young, 5) - tuning::kPureFifth) < 0.001 &&
            std::abs(fifthOn(Temperament::Young, 11) - sixth) < 0.001,
        "and Young the other way round");

  std::printf("  major third and fifth, in cents:\n");
  for (int t = 0; t < (int)Temperament::NumTemperaments; ++t) {
    const auto which = (Temperament)t;
    std::printf("    %-24s %7.2f %8.2f\n", temperamentName(which),
                interval(which, 4), interval(which, 7));
  }

  // Every circle has to close, or the octaves drift.
  for (int t = 0; t < (int)Temperament::NumTemperaments; ++t) {
    const auto &o = temperamentOffsets((Temperament)t);

    bool sane = true;
    for (auto cents : o)
      sane &= std::abs(cents) < 60.0;

    check(sane, std::string(temperamentName((Temperament)t)) +
                    " stays within a semitone of equal");
  }

  // A is where the reference says it is, whatever the temperament, because a
  // tuner tunes A first and works outwards from it.
  bool anchored = true;
  for (int t = 0; t < (int)Temperament::NumTemperaments; ++t)
    for (int root = 0; root < 12; ++root)
      anchored &= std::abs(noteFrequency(69, (Temperament)t, root, 440.0) -
                           440.0) < 1.0e-9;

  check(anchored, "A stays on the reference in every temperament and root");

  // Equal temperament has to be exactly what it always was.
  bool unchanged = true;
  for (int note = 0; note < 128; ++note) {
    const auto was = 440.0 * std::exp2((double)(note - 69) / 12.0);
    unchanged &= std::abs(noteFrequency(note, Temperament::Equal, 0, 440.0) -
                          was) < 1.0e-9;
  }

  check(unchanged, "and equal temperament is bit for bit what it was before");

  // The reference pitch moves everything together.
  check(std::abs(noteFrequency(69, Temperament::Equal, 0, 415.0) - 415.0) <
            1.0e-9,
        "the reference pitch sets A");

  const auto c4at415 = noteFrequency(60, Temperament::Equal, 0, 415.0);
  const auto c4at440 = noteFrequency(60, Temperament::Equal, 0, 440.0);

  check(std::abs(c4at415 / c4at440 - 415.0 / 440.0) < 1.0e-9,
        "and moves the rest of the keyboard with it");

  // The root rotates the pattern and keeps its shape.
  const auto thirdFromRoot = [](int root) {
    const auto t = Temperament::QuarterComma;

    return 1200.0 * std::log2(noteFrequency(64 + root, t, root, 440.0) /
                              noteFrequency(60 + root, t, root, 440.0));
  };

  bool rotates = true;
  for (int root = 0; root < 12; ++root)
    rotates &= std::abs(thirdFromRoot(root) - pureThird) < 0.001;

  check(rotates, "meantone's pure third follows the root wherever it is put");

  // The wolf goes where an organ builder puts it: on C the chain runs from Eb
  // to G#, so F and Bb major are in tune and G#-Eb is the wolf.
  const auto cents = [](Temperament t, int root, int from, int semitones) {
    return 1200.0 *
           std::log2(noteFrequency(60 + from + semitones, t, root, 440.0) /
                     noteFrequency(60 + from, t, root, 440.0));
  };

  bool flatKeys = true;
  for (int from : {3, 5, 10}) // Eb, F and Bb
    flatKeys &= std::abs(cents(Temperament::QuarterComma, 0, from, 4) -
                         pureThird) < 0.001;

  check(flatKeys, "meantone on C has pure thirds on Eb, F and Bb");

  for (const auto t : {Temperament::QuarterComma, Temperament::Pythagorean}) {
    const auto wolf = 8400.0 - 11.0 * (interval(t, 7));

    bool placed = true;
    for (int root = 0; root < 12; ++root)
      for (int from = 0; from < 12; ++from) {
        const auto fifth = cents(t, root, (root + from) % 12, 7);
        placed &= std::abs(fifth - (from == 8 ? wolf : interval(t, 7))) < 0.001;
      }

    check(placed, std::string(temperamentName(t)) +
                      " has its wolf a minor sixth above the root, G#-Eb on "
                      "C, on every root (" +
                      std::to_string(cents(t, 0, 8, 7)) + " on C)");
  }
}

/// Adaptive tuning: chords come out pure, the same keys tune the same however
/// they are played, the comma pump stays bounded, held notes move only when
/// they must, and the engine reports the tuning it played.
void testAdaptiveTuning() {
  section("Adaptive tuning");

  // Adaptive retunes the keyboard as it is played: every pitch class has three
  // versions a comma apart around its just-major place on the root, on Groven's
  // fifths, and a key takes whichever is purest against what is sounding. Those
  // fifths are an eighth of a schisma narrow, so "pure" below means within a
  // quarter of a cent. The checks measure the intervals the engine actually
  // tuned.
  constexpr double sr = 48000.0;
  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;
  std::vector<float> l, r;

  const auto render = [&](const SynthParams &p, double seconds) {
    const auto n = (size_t)(seconds * sr);
    l.assign(n, 0.0f);
    r.assign(n, 0.0f);
    engine.render(l.data(), r.data(), (int)n, p);
  };

  const auto patch = [](Temperament t, float release) {
    auto p = makeFlatParams(0.0f);
    p.osc[0].volume = 0.5f;
    for (auto &o : p.osc)
      o.release = release;
    p.global.temperament = t;
    p.global.tuningRoot = 0;
    p.global.referenceHz = 440.0;
    return p;
  };

  const auto start = [&]() {
    engine.prepare(sr);
    engine.setPolyphony(16);
  };

  // A cheap restart for loops that start over hundreds of times: reset clears
  // the voices and what each pitch class used last, and keeps every effect as
  // it is built.
  const auto restart = [&]() {
    engine.reset();
    engine.setPolyphony(16);
  };

  // How far two keys are from pure, as the interval they spell: seven semitones
  // is a fifth however it is tuned. Seconds, sevenths and the tritone count
  // zero, as in the engine, since they are meant to stay impure.
  const auto offPure = [](int keyA, double hzA, int keyB, double hzB) {
    const auto span = std::abs(keyA - keyB);
    const double fifth = tuning::kPureFifth - 700.0;
    const double third = tuning::kPureMajorThird - 400.0;
    const double minorThird =
        tuning::kPureFifth - tuning::kPureMajorThird - 300.0;
    const double pureOff[12] = {0.0,    1.0e9,       1.0e9, minorThird,
                                third,  -fifth,      1.0e9, fifth,
                                -third, -minorThird, 1.0e9, 1.0e9};
    const auto off = pureOff[span % 12];
    if (off > 1.0e8)
      return 0.0;
    const auto cents =
        std::abs(1200.0 * std::log2(keyA >= keyB ? hzA / hzB : hzB / hzA));
    return std::abs(cents - (100.0 * (double)span + off));
  };

  const auto worstOf = [&](const std::vector<int> &keys) {
    double worst = 0.0;
    for (size_t a = 0; a < keys.size(); ++a)
      for (size_t b = a + 1; b < keys.size(); ++b)
        worst =
            std::max(worst, offPure(keys[a], engine.frequencyOfNote(keys[a]),
                                    keys[b], engine.frequencyOfNote(keys[b])));
    return worst;
  };

  // Strikes a chord, every key a moment after the last, measures its worst
  // consonance, and lets it go.
  const auto chordWorst = [&](const SynthParams &p,
                              const std::vector<int> &notes) {
    for (const auto note : notes)
      engine.noteOn(note, 0.8f, p);
    render(p, 0.05);

    const auto worst = worstOf(notes);

    for (const auto note : notes)
      engine.noteOff(note);
    render(p, 0.3); // the short release is over before the next chord
    return worst;
  };

  const std::vector<int> cMaj{48, 60, 64, 67}, fMaj{41, 53, 57, 60},
      gMaj{43, 55, 59, 62}, dMaj{50, 62, 66, 69}, aMin{45, 57, 60, 64},
      dMin{50, 62, 65, 69};

  // ---- every key, the root's and the other eleven ---------------------------
  {
    const auto inG = [&](Temperament t) {
      start();
      const auto p = patch(t, 0.02f);
      double worst = 0.0;
      for (const auto *c : {&gMaj, &cMaj, &dMaj, &gMaj})
        worst = std::max(worst, chordWorst(p, *c));
      return worst;
    };

    const auto fixed = inG(Temperament::Just);
    const auto adaptive = inG(Temperament::Adaptive);

    std::printf("  I IV V I in G on a root of C: worst %.2f cents off pure "
                "fixed, %.4f adaptive\n",
                fixed, adaptive);

    check(fixed > 20.0, "just major fixed on C has a chord a comma out in G");
    check(adaptive < 0.3, "adaptive plays every chord of it pure");

    // And in every key, F sharp included, six fifths from the root. The root
    // places the middle versions and centres the bound on drift, and the key
    // is separate: a key far from it has to be as pure as one beside it.
    double everyKey = 0.0;
    for (int key = 0; key < 12; ++key) {
      start();
      const auto p = patch(Temperament::Adaptive, 0.02f);
      for (const int degree : {0, 5, 7, 0}) {
        const int root = 48 + (key + degree) % 12;
        everyKey = std::max(
            everyKey, chordWorst(p, {root - 12, root, root + 4, root + 7}));
      }
    }

    check(everyKey < 0.3, "and I IV V I in all twelve keys on a root of C");
  }

  // ---- the comma pump, bounded ----------------------------------------------
  {
    start();
    const auto p = patch(Temperament::Adaptive, 0.02f);
    double worst = 0.0, firstC = 0.0, lastC = 0.0;

    for (int round = 0; round < 4; ++round)
      for (const auto *c : {&cMaj, &aMin, &dMin, &gMaj}) {
        if (c == &cMaj) {
          for (const auto note : *c)
            engine.noteOn(note, 0.8f, p);
          render(p, 0.05);
          (round == 0 ? firstC : lastC) = engine.frequencyOfNote(60);
          for (const auto note : *c)
            engine.noteOff(note);
          render(p, 0.3);
          continue;
        }
        worst = std::max(worst, chordWorst(p, *c));
      }

    const auto drift = 1200.0 * std::log2(lastC / firstC);
    std::printf("  C Am Dm G four times: worst %.4f cents off pure, C ends "
                "%+.2f cents from where it began\n",
                worst, drift);

    check(worst < 0.3, "the comma pump plays pure");
    check(std::abs(drift) < tuning::kAdaptiveComma + 0.01,
          "and C never ends more than a comma from where it began");
  }

  // ---- the pump played legato, with Home off and on -------------------------
  //
  // Each chord keeps the notes it shares with the next held across the change:
  // C to A minor keeps C and E, A minor to D minor keeps A, D minor to G keeps
  // D, and G back to C keeps G. Left alone the keyboard drifts a comma lower
  // each time round. With Home on, a held note moves a comma and C comes back
  // where it was.
  for (const bool home : {false, true}) {
    start();
    auto p = patch(Temperament::Adaptive, 0.01f);
    p.global.adaptiveHome = home;

    const auto change = [&](std::initializer_list<int> off,
                            std::initializer_list<int> on) {
      for (const auto k : off)
        engine.noteOff(k);
      for (const auto k : on)
        engine.noteOn(k, 0.8f, p);
      render(p, 0.15);
    };

    change({}, {60, 64, 67});
    const auto firstC = engine.frequencyOfNote(60);
    double worst = 0.0;

    for (int round = 0; round < 2; ++round) {
      change({67}, {57});
      worst = std::max(worst, worstOf({57, 60, 64}));
      change({60, 64}, {62, 65});
      worst = std::max(worst, worstOf({57, 62, 65}));
      change({57, 65}, {55, 59});
      worst = std::max(worst, worstOf({55, 59, 62}));
      change({59, 62}, {60, 64});
      worst = std::max(worst, worstOf({55, 60, 64}));
      change({55}, {67});
    }

    const auto drift = 1200.0 * std::log2(engine.frequencyOfNote(60) / firstC);
    std::printf("  the pump held legato twice round, Home %s: C ends %+.2f "
                "cents from where it began, worst %.3f off pure\n",
                home ? "on" : "off", drift, worst);

    check(worst < 0.3, home ? "with Home on every chord is still pure"
                            : "the pump held legato plays pure");
    if (home)
      check(std::abs(drift) < 0.01,
            "and C comes back exactly where it began, a held note having "
            "moved instead");
    else
      check(std::abs(drift) > tuning::kAdaptiveComma - 0.5,
            "and C ends at least a comma from where it began, the keyboard "
            "having gone with it");

    for (const auto k : {60, 64, 67})
      engine.noteOff(k);
    render(p, 0.1);
  }

  // ---- a held note stays where it is ----------------------------------------
  {
    start();
    const auto p = patch(Temperament::Adaptive, 0.02f);

    engine.noteOn(69, 0.8f, p); // A, held throughout
    for (const auto note : {41, 53, 60})
      engine.noteOn(note, 0.8f, p);
    render(p, 0.05);
    const auto aOverF = engine.frequencyOfNote(69);

    for (const auto note : {41, 53, 60})
      engine.noteOff(note);
    render(p, 0.3);

    for (const auto note : {50, 62, 65})
      engine.noteOn(note, 0.8f, p);
    render(p, 0.05);

    const auto aOverD = engine.frequencyOfNote(69);
    const auto fifth = 1200.0 * std::log2(aOverD / engine.frequencyOfNote(62));

    check(exactly(aOverF, aOverD), "a held A does not move when the chord "
                                   "under it changes");
    check(std::abs(fifth - tuning::kGrovenFifth) < 0.001,
          "and the D struck under it takes the version a fifth below");
  }

  // ---- a lone note remembers ------------------------------------------------
  {
    start();
    const auto p = patch(Temperament::Adaptive, 0.02f);

    // D struck under a held F and A takes the version a fifth below the A, a
    // comma under the middle one.
    for (const auto note : {53, 57, 60})
      engine.noteOn(note, 0.8f, p);
    render(p, 0.05);
    engine.noteOff(60);
    render(p, 0.05);
    engine.noteOn(62, 0.8f, p);
    render(p, 0.01);
    const auto inChord = engine.frequencyOfNote(62);

    for (const auto note : {53, 57, 62})
      engine.noteOff(note);
    render(p, 0.5);

    // Then D alone, as the only note sounding.
    engine.noteOn(62, 0.8f, p);
    render(p, 0.01);
    const auto alone = engine.frequencyOfNote(62);
    const auto middle = noteFrequency(62, Temperament::Adaptive, 0, 440.0);

    check(std::abs(1200.0 * std::log2(inChord / middle) +
                   tuning::kAdaptiveComma) < 0.01,
          "a D struck under a held F and A takes the version a comma low");
    check(exactly(alone, inChord),
          "and played alone afterwards takes that version again");
    engine.noteOff(62);
  }

  // ---- an audible tail counts -----------------------------------------------
  {
    const auto dAfterF = [&](double wait) {
      start();
      const auto p = patch(Temperament::Adaptive, 1.5f);
      for (const auto note : fMaj)
        engine.noteOn(note, 0.8f, p);
      render(p, 0.2);
      for (const auto note : fMaj)
        engine.noteOff(note);
      render(p, wait);
      engine.noteOn(62, 0.8f, p);
      render(p, 0.01);
      return 1200.0 *
             std::log2(engine.frequencyOfNote(62) /
                       noteFrequency(62, Temperament::Adaptive, 0, 440.0));
    };

    const auto ringing = dAfterF(0.01);
    const auto silent = dAfterF(12.0);

    std::printf("  D after F major: %+.2f cents from the middle version while "
                "the chord rings, %+.2f once it has died\n",
                ringing, silent);

    check(std::abs(ringing + tuning::kAdaptiveComma) < 0.01,
          "a D struck into a ringing F major fits it, a comma low");
    check(std::abs(silent) < 0.01,
          "and one struck after it has died takes its own middle version");
  }

  // ---- random chords, with tails and dry ------------------------------------
  //
  // Seeded triads and bare twelfths on random roots in a random order, each
  // struck while the last may still be ringing. After every chord every
  // consonant pair of its keys has to be pure. Played twice, as chords with a
  // couple of milliseconds between keys and as arpeggios with 60 to 120 between
  // them.
  for (const double apart : {0.002, 0.06})
    for (const float release : {0.01f, 1.0f}) {
      std::mt19937 rng(7);
      int failed = 0;
      double worstSeen = 0.0;

      for (int trial = 0; trial < 60; ++trial) {
        restart();
        const auto p = patch(Temperament::Adaptive, release);

        for (int step = 0; step < 6; ++step) {
          const int root = 48 + (int)(rng() % 12);
          const auto kind = rng() % 3;
          std::vector<int> chord =
              kind == 0   ? std::vector<int>{root, root + 4, root + 7}
              : kind == 1 ? std::vector<int>{root, root + 3, root + 7}
                          : std::vector<int>{root, root + 19};
          std::shuffle(chord.begin(), chord.end(), rng);

          for (const auto note : chord) {
            engine.noteOn(note, 0.8f, p);
            render(p, apart * (1.0 + (double)(rng() % 100) / 100.0));
          }
          render(p, 0.02);

          const auto worst = worstOf(chord);

          worstSeen = std::max(worstSeen, worst);
          failed += worst > 0.3 ? 1 : 0;

          for (const auto note : chord)
            engine.noteOff(note);
          render(p, 0.05 + 0.1 * (double)(rng() % 100) / 100.0);
        }
      }

      const auto how = apart < 0.01 ? "struck" : "arpeggiated";
      std::printf("  360 random chords %s, release %.2f s: worst held "
                  "consonance %.3f cents off pure\n",
                  how, (double)release, worstSeen);
      check(failed == 0, std::string("every chord of 360 random ones plays "
                                     "pure, ") +
                             how + ", release " +
                             std::to_string(release).substr(0, 4) + " s");
    }

  // ---- a chord turning into the next a key at a time ------------------------
  //
  // Common notes held and the rest changing one key at a time, sometimes the
  // new key before the old one comes up. The whole held chord settles on every
  // key, up as well as down, so it stays pure as it changes.
  {
    std::mt19937 rng(5);
    int failed = 0;
    double worstSeen = 0.0;

    const auto voicing = [](int root, bool minor,
                            const std::vector<int> &near) {
      std::vector<int> out;
      for (const int step : {0, minor ? 3 : 4, 7}) {
        const int pc = (root + step) % 12;
        int best = 0, bestDistance = 1000;
        for (int key = 48 + pc; key < 76; key += 12) {
          int distance = near.empty() ? std::abs(key - 60) : 1000;
          for (const int held : near)
            distance = std::min(distance, std::abs(key - held));
          if (distance < bestDistance) {
            bestDistance = distance;
            best = key;
          }
        }
        out.push_back(best);
      }
      return out;
    };

    for (int trial = 0; trial < 60; ++trial) {
      restart();
      const auto p = patch(Temperament::Adaptive, 0.01f);
      std::vector<int> held;
      int root = (int)(rng() % 12);

      for (int step = 0; step < 8; ++step) {
        const int moves[] = {5, 7, 9, 3, 2, 10};
        root = (root + moves[rng() % 6]) % 12;
        const auto next = voicing(root, rng() % 2 == 1, held);

        std::vector<int> leaving, arriving;
        for (const int key : held)
          if (std::find(next.begin(), next.end(), key) == next.end())
            leaving.push_back(key);
        for (const int key : next)
          if (std::find(held.begin(), held.end(), key) == held.end())
            arriving.push_back(key);

        for (size_t k = 0; k < std::max(leaving.size(), arriving.size()); ++k) {
          const bool newFirst = rng() % 2 == 1;
          if (newFirst && k < arriving.size())
            engine.noteOn(arriving[k], 0.8f, p);
          if (k < leaving.size())
            engine.noteOff(leaving[k]);
          if (!newFirst && k < arriving.size())
            engine.noteOn(arriving[k], 0.8f, p);
          render(p, 0.03 + 0.12 * (double)(rng() % 100) / 100.0);
        }

        held = next;
        const auto worst = worstOf(held);
        worstSeen = std::max(worstSeen, worst);
        failed += worst > 0.3 ? 1 : 0;
      }
    }

    std::printf("  480 chords turning a key at a time: worst %.3f cents off "
                "pure\n",
                worstSeen);
    check(failed == 0, "a chord turning into the next a key at a time stays "
                       "pure all the way");
  }

  // ---- a held note moves when it has to -------------------------------------
  //
  // C and F sharp held, a tritone apart and so unrelated, then A under both: a
  // minor third below the C and a major sixth below the F sharp, and for both
  // to be pure one of the held notes has to move a comma. Every root here has
  // its minor seventh free, so every note is on the chain. The fewest notes
  // move, and they slide at the chosen speed.
  {
    start();
    auto p = patch(Temperament::Adaptive, 0.01f);
    engine.noteOn(60, 0.8f, p);
    engine.noteOn(66, 0.8f, p);
    render(p, 0.1); // older than the chord window
    const auto cBefore = engine.frequencyOfNote(60);
    const auto fSharpBefore = engine.frequencyOfNote(66);

    engine.noteOn(57, 0.8f, p);
    render(p, 0.01);

    const auto moved =
        1200.0 * std::log2(engine.frequencyOfNote(60) / cBefore) +
        1200.0 * std::log2(engine.frequencyOfNote(66) / fSharpBefore);

    check(worstOf({57, 60, 66}) < 0.3,
          "A under a held C and F sharp makes both intervals pure");
    check(std::abs(std::abs(moved) - tuning::kAdaptiveComma) < 0.01,
          "by moving one held note a single comma");
  }

  {
    // How fast, on one voice: a fifth of a second into a Smooth retune most of
    // the way is still to go, and a Fast one is done.
    const auto remaining = [&](double seconds) {
      Voice v;
      v.prepare(sr, 1);
      auto p = patch(Temperament::Equal, 0.1f);
      v.noteOn(1, 64, 0.8f, p);
      std::vector<float> vl(4800), vr(4800);
      v.render(vl.data(), vr.data(), 480, p, SharedModulation{});
      v.retuneTo(v.getFrequency() * std::exp2(tuning::kAdaptiveComma / 1200.0),
                 seconds);
      v.render(vl.data(), vr.data(), (int)(0.06 * sr), p, SharedModulation{});
      return -v.getPartialPitches()[0];
    };

    const auto fast = remaining(0.03);
    const auto smooth = remaining(0.3);
    std::printf("  60 ms into a retune of a comma: %.2f cents still to go "
                "Fast, %.2f Smooth\n",
                fast, smooth);
    check(std::abs(fast) < 0.01, "a Fast retune has arrived in 60 ms");
    check(smooth > 14.0 && smooth < 18.0,
          "a Smooth one is about a fifth of the way there");
  }

  // ---- sevenths -------------------------------------------------------------
  //
  // A minor seventh is the harmonic one, 7:4 above its root, alone, over the
  // fifth, over the major third, and in a dominant seventh or ninth, and the
  // rest of the chord stays pure. Judged on its own, apart from the interval
  // it spells, since against the fifth it spells a minor third and is meant to
  // be the narrow 7:6 of a 4:5:6:7 chord.
  {
    const auto centsAbove = [&](int high, int low) {
      return 1200.0 * std::log2(engine.frequencyOfNote(high) /
                                engine.frequencyOfNote(low));
    };

    const auto harmonic = 1200.0 * std::log2(1.75);
    double worstSeventh = 0.0, worstRest = 0.0;

    const std::vector<std::vector<int>> harmonicShapes{
        {0, 10}, {0, 7, 10}, {0, 4, 10}, {0, 4, 7, 10}, {0, 4, 7, 10, 14}};
    for (const auto &shape : harmonicShapes)
      for (int key = 0; key < 12; ++key) {
        start();
        const auto p = patch(Temperament::Adaptive, 0.01f);
        const int root = 48 + key;
        std::vector<int> chord;
        for (const auto step : shape)
          chord.push_back(root + step);

        for (const auto k : chord)
          engine.noteOn(k, 0.8f, p);
        render(p, 0.05);

        worstSeventh = std::max(
            worstSeventh, std::abs(centsAbove(root + 10, root) - harmonic));
        std::vector<int> rest;
        for (const auto k : chord)
          if (k != root + 10)
            rest.push_back(k);
        worstRest = std::max(worstRest, worstOf(rest));

        for (const auto k : chord)
          engine.noteOff(k);
        render(p, 0.05);
      }

    std::printf("  harmonic sevenths in all twelve keys: seventh %.4f cents "
                "from 7:4, the rest %.3f from pure\n",
                worstSeventh, worstRest);
    check(worstSeventh < 0.01, "a minor seventh over its root, third, fifth "
                               "and ninth is 7:4 in every key");
    check(worstRest < 0.3, "and the rest of the chord stays pure");

    // Switched off, every seventh takes the chain's size, 9:5 over C.
    {
      start();
      auto off = patch(Temperament::Adaptive, 0.01f);
      off.global.harmonicSevenths = false;
      for (const auto k : {48, 52, 55, 58})
        engine.noteOn(k, 0.8f, off);
      render(off, 0.05);
      const auto ninefive = tuning::kGrovenFifth +
                            (tuning::kGrovenFifth - tuning::kPureMajorThird);
      check(std::abs(centsAbove(58, 48) - ninefive) < 0.01,
            "with the harmonic seventh switched off, C7's seventh is 9:5");
      for (const auto k : {48, 52, 55, 58})
        engine.noteOff(k);
      render(off, 0.05);
    }

    // A minor seventh and a major seventh keep the sizes the chain gives
    // them, a fifth and a minor third and a fifth and a major third.
    const auto tempered = [](double third) {
      return tuning::kGrovenFifth + third;
    };

    start();
    auto p = patch(Temperament::Adaptive, 0.01f);
    for (const auto k : {50, 62, 65, 69, 72}) // D minor seventh
      engine.noteOn(k, 0.8f, p);
    render(p, 0.05);
    const auto minorSeventh = centsAbove(72, 62);
    for (const auto k : {50, 62, 65, 69, 72})
      engine.noteOff(k);
    render(p, 0.05);

    for (const auto k : {48, 60, 64, 67, 71}) // C major seventh
      engine.noteOn(k, 0.8f, p);
    render(p, 0.05);
    const auto majorSeventh = centsAbove(71, 60);
    for (const auto k : {48, 60, 64, 67, 71})
      engine.noteOff(k);
    render(p, 0.05);

    check(std::abs(minorSeventh - tempered(tuning::kGrovenFifth -
                                           tuning::kPureMajorThird)) < 0.01,
          "a minor seventh chord keeps its seventh at 9:5");
    check(std::abs(majorSeventh - tempered(tuning::kPureMajorThird)) < 0.01,
          "and a major seventh chord at 15:8");

    // A minor third over the root keeps the seventh at 9:5 whether the fifth
    // is held or free, and a fourth over it keeps it at 16:9, two fourths, so
    // the fourth to the seventh stays pure.
    const auto seventhOf = [&](std::initializer_list<int> keys) {
      for (const auto k : keys)
        engine.noteOn(k, 0.8f, p);
      render(p, 0.05);
      const auto cents = centsAbove(70, 60);
      for (const auto k : keys)
        engine.noteOff(k);
      render(p, 0.05);
      return cents;
    };
    const auto minorNine =
        tempered(tuning::kGrovenFifth - tuning::kPureMajorThird);
    const auto fourth = 1200.0 - tuning::kGrovenFifth;
    check(std::abs(seventhOf({60, 63, 70}) - minorNine) < 0.01 &&
              std::abs(seventhOf({60, 63, 67, 70}) - minorNine) < 0.01,
          "a seventh over a minor third stays at 9:5, with the fifth or "
          "without");
    check(std::abs(seventhOf({60, 65, 67, 70}) - 2.0 * fourth) < 0.01,
          "and over a fourth at two fourths, as in a suspended seventh");
    // A sharp eleventh, a tritone above the root, is a major third below the
    // seventh, which at 7:4 would be 7:5 to it and well off 5:4.
    check(std::abs(seventhOf({60, 64, 66, 67, 70}) - minorNine) < 0.01 &&
              worstOf({66, 70}) < 0.3,
          "and over a sharp eleventh at 9:5, a pure major third above it");

    // The seventh joins a held triad, and leaves again: when G and B come up
    // the F held under D is a minor third above it once more and slides back
    // onto the chain.
    start();
    for (const auto k : {55, 59, 62})
      engine.noteOn(k, 0.8f, p);
    render(p, 0.1);
    engine.noteOn(65, 0.8f, p);
    render(p, 0.1);
    const auto joined = centsAbove(65, 55); // G3 to F4, ten semitones

    engine.noteOff(55);
    engine.noteOff(59);
    render(p, 0.1);
    const auto left = centsAbove(65, 62);

    check(std::abs(joined - harmonic) < 0.01,
          "an F added to a held G major is the harmonic seventh");
    check(std::abs(left - (tuning::kGrovenFifth - tuning::kPureMajorThird)) <
              0.01,
          "and goes back to a pure minor third over D when G and B let go");
    engine.noteOff(62);
    engine.noteOff(65);

    // A sharp ninth keeps the seventh on the chain, since at 7:4 the fifth
    // from the sharp ninth up to it would be 49 cents flat.
    start();
    for (const auto k : {48, 52, 55, 58, 63})
      engine.noteOn(k, 0.8f, p);
    render(p, 0.05);
    check(std::abs(centsAbove(58, 48) - minorNine) < 0.01 &&
              worstOf({48, 52, 55, 58, 63}) < 0.3,
          "a seventh chord with a sharp ninth keeps its seventh at 9:5 and "
          "every interval pure");
    for (const auto k : {48, 52, 55, 58, 63})
      engine.noteOff(k);
    render(p, 0.1);
  }

  // ---- the same keys, the same tuning ---------------------------------------
  //
  // However a chord is played, all at once, a key at a time in any order, or
  // turned into from another chord, the keys held decide how it is tuned. Only
  // where the whole chord sits can differ, by whole commas, so it stays in
  // place.
  {
    const auto shape = [&](const std::vector<int> &keys) {
      std::vector<double> out;
      for (const auto k : keys)
        out.push_back(1200.0 * std::log2(engine.frequencyOfNote(k) /
                                         engine.frequencyOfNote(keys[0])));
      return out;
    };

    const std::vector<std::vector<int>> chords{
        {60, 70},     {48, 55, 58},     {60, 62, 64},
        {60, 64, 68}, {60, 63, 66, 69}, {60, 63, 67, 71},
        {60, 66},     {60, 62, 63},     {48, 52, 55, 57, 62}};

    std::mt19937 rng(23);
    double worst = 0.0;
    for (const auto &chord : chords) {
      std::vector<double> first;
      for (int way = 0; way < 6; ++way) {
        start();
        const auto p = patch(Temperament::Adaptive, 0.01f);
        // Something played before it, so memory has a say if it can.
        for (const auto k : {50, 57, 66})
          engine.noteOn(k + way % 3, 0.8f, p);
        render(p, 0.1);
        for (const auto k : {50, 57, 66})
          engine.noteOff(k + way % 3);
        render(p, 0.05);

        auto order = chord;
        std::shuffle(order.begin(), order.end(), rng);
        for (const auto k : order) {
          engine.noteOn(k, 0.8f, p);
          render(p, way < 2 ? 0.0 : 0.1);
        }
        render(p, 0.05);

        const auto now = shape(chord);
        if (first.empty())
          first = now;
        for (size_t i = 0; i < now.size(); ++i)
          worst = std::max(worst, std::abs(now[i] - first[i]));
        for (const auto k : chord)
          engine.noteOff(k);
        render(p, 0.1);
      }
    }

    // And turned into from another chord: G minor becoming C, so the held B
    // flat is a seventh over C and its fifth, as when they are struck.
    start();
    auto p = patch(Temperament::Adaptive, 0.01f);
    for (const auto k : {55, 58, 62})
      engine.noteOn(k, 0.8f, p);
    render(p, 0.1);
    engine.noteOff(62);
    engine.noteOn(48, 0.8f, p);
    render(p, 0.5);
    const auto turned = shape({48, 55, 58});
    for (const auto k : {48, 55, 58})
      engine.noteOff(k);
    render(p, 0.1);
    for (const auto k : {48, 55, 58})
      engine.noteOn(k, 0.8f, p);
    render(p, 0.05);
    const auto struck = shape({48, 55, 58});
    for (size_t i = 0; i < struck.size(); ++i)
      worst = std::max(worst, std::abs(turned[i] - struck[i]));
    for (const auto k : {48, 55, 58})
      engine.noteOff(k);

    std::printf("  nine chords struck six ways and one turned into: %.4f "
                "cents apart at most\n",
                worst);
    check(worst < 0.01, "the same keys are tuned the same however they are "
                        "played");
  }

  // ---- as little out of tune as it can be -----------------------------------
  //
  // Where a chord has to be impure somewhere, it gives up as little as it can.
  // C E G A D keeps its thirds and sixths and gives up the fourth from A to D.
  // Keeping that fourth would give up three. And C E flat D keeps its minor
  // third, the D being a ninth over C as the root.
  {
    start();
    const auto p = patch(Temperament::Adaptive, 0.01f);
    for (const auto k : {48, 52, 55, 57, 62})
      engine.noteOn(k, 0.8f, p);
    render(p, 0.05);
    check(worstOf({48, 52, 55, 57}) < 0.3,
          "C6 with an added ninth keeps C, E, G and A pure");
    for (const auto k : {48, 52, 55, 57, 62})
      engine.noteOff(k);
    render(p, 0.1);

    for (const auto k : {48, 51, 62})
      engine.noteOn(k, 0.8f, p);
    render(p, 0.05);
    check(worstOf({48, 51}) < 0.3,
          "C minor with an added ninth keeps its minor third pure");
    for (const auto k : {48, 51, 62})
      engine.noteOff(k);
  }

  // ---- what it tells the screen ---------------------------------------------
  //
  // After every settle the engine publishes the held chord: each key, where it
  // is tuned, its version and whether it is the harmonic seventh. The Tuning
  // bar reads it, so it has to match what the voices are playing.
  {
    start();
    const auto p = patch(Temperament::Adaptive, 0.01f);

    AdaptiveSnapshot seen;
    engine.readAdaptiveSnapshot(seen); // whatever was left from before

    for (const auto k : {58, 48, 55, 52}) // C7, struck out of order
      engine.noteOn(k, 0.8f, p);
    render(p, 0.05);

    const bool fresh = engine.readAdaptiveSnapshot(seen);
    const int keys[] = {48, 52, 55, 58};

    bool inOrder = seen.count == 4;
    double worstHz = 0.0;
    for (int i = 0; inOrder && i < 4; ++i) {
      inOrder &= seen.notes[(size_t)i].key == keys[i];
      worstHz = std::max(
          worstHz,
          std::abs(1200.0 * std::log2(seen.notes[(size_t)i].hz /
                                      engine.frequencyOfNote(keys[i]))));
    }

    check(fresh && inOrder, "C7 is published as its four keys, lowest first");
    check(worstHz < 1.0e-6, "at the frequencies the voices are playing");
    check(seen.notes[3].harmonic && !seen.notes[0].harmonic &&
              !seen.notes[1].harmonic && !seen.notes[2].harmonic &&
              seen.harmonicRoot == 48,
          "with B flat as the harmonic seventh on C");

    bool remembers = true;
    for (int i = 0; i < 3; ++i)
      remembers &= seen.remembered[(size_t)(keys[i] % 12)] ==
                   seen.notes[(size_t)i].version;
    check(remembers, "and each pitch class it holds is remembered at the "
                     "version it is sounding, the root being C");

    check(!engine.readAdaptiveSnapshot(seen),
          "and nothing new is read until it is settled again");

    for (const auto k : keys)
      engine.noteOff(k);
    render(p, 0.05);

    check(engine.readAdaptiveSnapshot(seen) && seen.count == 0 &&
              seen.harmonicRoot < 0,
          "letting go of every key publishes an empty chord");
  }

  // The handover, with one thread publishing as fast as it can and another
  // reading. Every copy read has to be one copy whole and at least as new as
  // the one before it. Run under the thread sanitizer too, which is what shows
  // the handover is sound.
  {
    struct Stamp {
      std::array<int, 64> value{};
    };

    TripleBuffer<Stamp> buffer;
    constexpr int kCopies = 200000;
    std::atomic<bool> done{false};

    std::thread writer([&] {
      Stamp s;
      for (int n = 1; n <= kCopies; ++n) {
        s.value.fill(n);
        buffer.publish(s);
      }
      done = true;
    });

    int last = 0, reads = 0;
    bool whole = true, forwards = true;
    Stamp got;

    // Done is read before trying, so a failed read after the writer has
    // finished means the queue is empty.
    for (;;) {
      const bool finished = done.load();

      if (buffer.read(got)) {
        ++reads;
        for (const auto v : got.value)
          whole &= v == got.value[0];
        forwards &= got.value[0] > last;
        last = got.value[0];
        continue;
      }

      if (finished)
        break;
    }

    writer.join();

    std::printf("  %d copies published, %d read, the last %d\n", kCopies, reads,
                last);
    check(whole, "every copy read is one copy whole");
    check(forwards, "and each is newer than the one before");
    check(last == kCopies, "and the last one read is the last one published");
  }

  check(std::string(temperamentName(Temperament::Adaptive)) == "Adaptive",
        "it is called Adaptive");
}

/// A key table, which an MTS-ESP master fills: while active it decides every
/// key under any temperament, Adaptive included, a legato phrase falling back
/// to a held key keeps it, and the temperament plays again the moment it is
/// inactive.
void testKeyTable() {
  section("Key table");

  constexpr double sr = 48000.0;
  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;
  std::vector<float> l, r;

  const auto render = [&](const SynthParams &p, double seconds) {
    const auto n = (size_t)(seconds * sr);
    l.assign(n, 0.0f);
    r.assign(n, 0.0f);
    engine.render(l.data(), r.data(), (int)n, p);
  };

  // Uneven, on 432 Hz, so it lies apart from every temperament.
  KeyTable keys;
  keys.active = true;
  for (int n = 0; n < 128; ++n)
    keys.hz[(size_t)n] =
        432.0 * std::exp2(((double)(n - 69) + 0.37 * (double)(n % 5)) / 12.0);

  check(exactly(keys.at(-5), keys.hz[0]) && exactly(keys.at(200), keys.hz[127]),
        "a key outside 0 to 127 takes the nearest end");

  const auto patch = [&keys](Temperament t, bool active) {
    auto p = makeFlatParams(0.0f);
    p.osc[0].volume = 0.5f;
    p.global.temperament = t;
    p.global.tuningRoot = 2;
    p.global.referenceHz = 440.0;
    p.global.keys = keys;
    p.global.keys.active = active;
    return p;
  };

  const auto close = [](double a, double b) {
    return std::abs(a / b - 1.0) < 1.0e-12;
  };

  const std::vector<int> chord{36, 60, 61, 64, 67, 70};

  for (const auto t : {Temperament::Equal, Temperament::Werckmeister3,
                       Temperament::Scala, Temperament::Adaptive}) {
    engine.prepare(sr);
    engine.setPolyphony(16);
    const auto p = patch(t, true);

    for (const auto note : chord)
      engine.noteOn(note, 0.8f, p);
    render(p, 0.05);

    bool played = close(engine.restingFrequency(62, p), keys.hz[62]);
    for (const auto note : chord)
      played &= close(engine.frequencyOfNote(note), keys.hz[(size_t)note]);

    check(played, std::string("every key plays the table under ") +
                      temperamentName(t) + ", held and at rest");
  }

  {
    engine.prepare(sr);
    engine.setPolyphony(16);
    const auto p = patch(Temperament::Werckmeister3, false);
    engine.noteOn(64, 0.8f, p);
    render(p, 0.01);

    check(close(engine.frequencyOfNote(64),
                noteFrequency(64, Temperament::Werckmeister3, 2, 440.0)) &&
              close(engine.restingFrequency(62, p),
                    noteFrequency(62, Temperament::Werckmeister3, 2, 440.0)),
          "not active, the temperament plays");
  }

  {
    engine.prepare(sr);
    engine.setPolyphony(1);
    engine.setLegato(true);
    const auto p = patch(Temperament::Equal, true);
    engine.noteOn(60, 0.8f, p);
    render(p, 0.01);
    engine.noteOn(64, 0.8f, p);
    render(p, 0.01);
    engine.noteOff(64);
    render(p, 0.01);

    check(close(engine.frequencyOfNote(60), keys.hz[60]),
          "a legato phrase falling back to a held key plays the table");
    engine.setLegato(false);
  }
}

/// Every chord type music-utils knows, in all twelve keys, held to the two
/// things Adaptive promises: the same keys are tuned the same however they
/// are played, and a chord that has to be impure somewhere gives up as little
/// as it can. See music_utils_chord_types.h for where the list comes from.
void testAdaptiveChordTypes() {
  section("Adaptive against every chord type in music-utils");

  constexpr double sr = 48000.0;
  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;
  engine.prepare(sr);
  std::vector<float> l, r;

  auto p = makeFlatParams(0.0f);
  p.osc[0].volume = 0.5f;
  p.global.temperament = Temperament::Adaptive;
  p.global.tuningRoot = 0;
  p.global.referenceHz = 440.0;

  const auto render = [&](double seconds) {
    const auto n = (size_t)(seconds * sr);
    l.assign(n, 0.0f);
    r.assign(n, 0.0f);
    engine.render(l.data(), r.data(), (int)n, p);
  };

  // How the engine weighs an interval and the difference it wants, by the
  // semitones the keys spell: the same tables settleAdaptive uses, copied so
  // the test measures the engine with arithmetic of its own. A step is a
  // tempered fifth, and twelve of them a comma.
  static constexpr int kWeight[12] = {4, 0, 0, 2, 2, 3, 0, 3, 2, 2, 1, 1};
  static constexpr int kStep[12] = {0, 7, 2, 9, -8, -1, -6, 1, 8, -9, 10, -7};

  int orderFaults = 0, worseThanBest = 0;
  std::string orderExample, worseNames;
  double worstSpread = 0.0;

  for (const auto &type : music_utils::kChordTypes)
    for (int key = 0; key < 12; ++key) {
      std::vector<int> keys;
      for (const auto step : type.halfSteps)
        keys.push_back(48 + key + step);
      const auto n = keys.size();

      // ---- the same keys, the same tuning ---------------------------------
      //
      // At once, then a key at a time from the top down and in a turned
      // order, each key further from the last than the chord window.
      std::vector<std::vector<int>> orders{
          keys, {keys.rbegin(), keys.rend()}, keys};
      std::rotate(orders[2].begin(),
                  orders[2].begin() + (long)((size_t)key % n), orders[2].end());

      std::vector<double> first;
      std::vector<int> versions(n);
      std::vector<bool> harmonic(n, false);

      for (size_t way = 0; way < orders.size(); ++way) {
        engine.reset();
        engine.setPolyphony(16);

        for (const auto k : orders[way]) {
          engine.noteOn(k, 0.8f, p);
          if (way > 0)
            render(0.06);
        }
        render(0.05);

        std::vector<double> shape;
        for (const auto k : keys)
          shape.push_back(1200.0 * std::log2(engine.frequencyOfNote(k) /
                                             engine.frequencyOfNote(keys[0])));

        if (way == 0) {
          first = shape;

          // Which version each key took, and which is off the chain.
          for (size_t i = 0; i < n; ++i) {
            const auto middle = noteFrequency(keys[i], Temperament::Adaptive, 0,
                                              p.global.referenceHz);
            const auto commas =
                1200.0 * std::log2(engine.frequencyOfNote(keys[i]) / middle) /
                tuning::kAdaptiveComma;
            versions[i] = (int)std::lround(commas);
            harmonic[i] = std::abs(commas - versions[i]) > 0.1;
          }
          continue;
        }

        for (size_t i = 0; i < n; ++i) {
          const auto spread = std::abs(shape[i] - first[i]);
          worstSpread = std::max(worstSpread, spread);
          if (spread > 0.01) {
            ++orderFaults;
            if (orderExample.empty())
              orderExample =
                  std::string(type.name) + " on key " + std::to_string(key);
            break;
          }
        }
      }

      // ---- as little out of tune as it can be -----------------------------
      //
      // Each consonant pair's distance from pure, in commas, weighed as the
      // engine weighs it, summed for the engine's tuning and for the best of
      // every assignment within three commas of the first key's.
      const auto cost = [&](const std::vector<int> &at) {
        int total = 0;
        for (size_t a = 0; a < n; ++a)
          for (size_t b = a + 1; b < n; ++b) {
            if (harmonic[a] || harmonic[b])
              continue;
            const auto c = (keys[b] - keys[a]) % 12;
            if (kWeight[c] == 0)
              continue;
            const auto want =
                (kStep[c] - (kStep[keys[b] % 12] - kStep[keys[a] % 12])) / 12;
            total += kWeight[c] * std::abs(at[b] - at[a] - want);
          }
        return total;
      };

      const auto engineCost = cost(versions);
      int best = engineCost;
      std::vector<int> at(n, 0);
      std::function<void(size_t)> search = [&](size_t i) {
        if (i == n) {
          best = std::min(best, cost(at));
          return;
        }
        if (i == 0 || harmonic[i]) {
          at[i] = 0;
          search(i + 1);
          return;
        }
        for (int v = -3; v <= 3; ++v) {
          at[i] = v;
          search(i + 1);
        }
      };
      search(0);

      if (engineCost > best) {
        ++worseThanBest;
        if (worseNames.find(type.name) == std::string::npos)
          worseNames +=
              (worseNames.empty() ? "" : ", ") + std::string(type.name);
      }
    }

  std::printf("  %zu chord types in twelve keys, struck three ways: %d came "
              "out differently, at most %.4f cents; %d short of the best "
              "tuning (%s)\n",
              music_utils::kChordTypes.size(), orderFaults, worstSpread,
              worseThanBest, worseNames.c_str());

  check(music_utils::kChordTypes.size() >= 125,
        "the whole of music-utils' list is here");
  check(orderFaults == 0,
        "every one comes out the same however it is struck" +
            (orderExample.empty() ? std::string() : " (" + orderExample + ")"));

  // The Petrushka chord, two major triads a tritone apart, is the one the
  // search stops short on: it lands on 9 where 6 is possible, in every key.
  // Anything else short of the best is a regression.
  check(
      worseNames.empty() || worseNames == "Petrushka chord",
      "and every one is tuned as well as it can be but the Petrushka chord (" +
          worseNames + ")");
}

/// The tuning blend lands on exact n:1 ratios at one end and exact 12-TET at
/// the other, and is halfway in cents between them.
void testBlendEndpoints() {
  section("Tuning blend endpoints");

  for (int i = 0; i < kNumHarmonics; ++i) {
    const int n = i + 1;

    const double ji = std::exp2(semitoneOffset(i, 1.0) / 12.0);
    const double et = std::exp2(semitoneOffset(i, 0.0) / 12.0);
    const double etRef = std::exp2((double)harmonic(i).etSemitones / 12.0);

    check(std::abs(ji - (double)n) < 1.0e-12 * n,
          "JI ratio for n=" + std::to_string(n) + " = " + std::to_string(ji));
    check(std::abs(et - etRef) < 1.0e-12,
          "ET ratio for n=" + std::to_string(n));
  }

  // Halfway must sit halfway in cents.
  const int i7 = 6; // 7th harmonic, -31.17 cents
  const double half = semitoneOffset(i7, 0.5);
  check(std::abs(half - (34.0 + 0.5 * harmonic(i7).jiCents * 0.01)) < 1.0e-12,
        "50% blend is linear in cents");
}

// -----------------------------------------------------------------------------
// 3. Sine lookup accuracy.
// -----------------------------------------------------------------------------
void testSineTable() {
  section("Sine table");

  const auto &sine = SineTable::instance();

  double worst = 0.0;
  for (int k = 0; k < 100000; ++k) {
    const double ph = (double)k / 100000.0;
    const double ref = std::sin(6.283185307179586 * ph);
    worst = std::max(worst, std::abs(ref - (double)sine(ph)));
  }

  std::printf("  peak sine error: %.3e (%.1f dB)\n", worst,
              20.0 * std::log10(worst));
  check(worst < 1.0e-4, "sine table error below -80 dB");

  check(std::abs((double)sine.cosine(0.0) - 1.0) < 1.0e-5, "cosine(0) == 1");
  check(std::abs((double)sine(0.25) - 1.0) < 1.0e-5, "sine(0.25) == 1");

  // Out-of-range phases must wrap and read inside the table.
  check(std::abs((double)sine(1.25) - (double)sine(0.25)) < 1.0e-6,
        "phase wraps above 1");
  check(std::abs((double)wrapPhase(-0.25) - 0.75) < 1.0e-12,
        "wrapPhase handles negatives");
}

// -----------------------------------------------------------------------------
// 3b. Oscillator character: the tables, and what they do to a rendered note.
// -----------------------------------------------------------------------------
/// The oscillator tables are shared by every engine and freed with the last
/// one, so a host that keeps the plugin loaded after its last instance closes
/// gets the memory back.
void testCharacterTablesShared() {
  section("The oscillator tables are shared and freed");

  std::weak_ptr<const CharacterTables> seen;

  {
    auto first = std::make_unique<SynthEngine>();
    auto second = std::make_unique<SynthEngine>();
    first->prepare(48000.0);
    second->prepare(44100.0);

    const auto held = CharacterTables::shared();
    seen = held;

    check(held.use_count() > 2,
          "two prepared engines and this call share one set of tables");

    first.reset();
    check(!seen.expired(), "the tables stay while one engine is left");
  }

  check(seen.expired(), "the tables are freed with the last engine");

  const auto again = CharacterTables::shared();
  check(again != nullptr && &again->table(Character::Wheel, 110.0, 64) !=
                                &SineTable::instance(),
        "the tables are built again for the next engine");
}

void testCharacter() {
  section("Oscillator character");

  const auto tablesHeld = CharacterTables::shared();
  const auto &tables = *tablesHeld;

  const auto level = [&tables](Character c, int n) {
    const auto &h = tables.harmonics(c)[(size_t)(n - 1)];
    return std::hypot((double)h.sine, (double)h.cosine);
  };

  // Pure and Bulb read the plain sine table itself, the same object, so the
  // character costs only once one is chosen that changes the waveform.
  for (auto c : {Character::Pure, Character::Bulb})
    check(&tables.table(c, 220.0, kMaxCharacterHarmonic) ==
              &SineTable::instance(),
          "a character with no harmonics reads the plain sine table");

  check(&tables.table(Character::Rail, 220.0, 1) == &SineTable::instance(),
        "and so does one with no room under Nyquist for a second harmonic");

  // The fundamental is what the fader means, so every character has to deliver
  // the same one. Otherwise choosing a character would be choosing a level.
  // On a table spanning three cycles it is the third component.
  for (int c = 0; c < (int)Character::NumCharacters; ++c)
    check(std::abs(level((Character)c, cyclesFor((Character)c)) - 1.0) < 1.0e-4,
          "character " + std::to_string(c) + " keeps the fundamental at unity");

  // What each circuit is. A symmetrical limit can only make odd harmonics, and
  // an asymmetrical shaper is the only way to get even ones, which is the
  // whole difference between these two.
  check(level(Character::Rail, 3) > 0.03 && level(Character::Rail, 3) < 0.15,
        "the rail has a third harmonic, at " +
            std::to_string(20.0 * std::log10(level(Character::Rail, 3))) +
            " dB");

  check(level(Character::Rail, 2) < 1.0e-4,
        "and no second, since it clips both halves alike");

  check(level(Character::Diode, 2) > 0.005,
        "the diode pair has a second harmonic, at " +
            std::to_string(20.0 * std::log10(level(Character::Diode, 2))) +
            " dB");

  // A valve is the one with an octave worth hearing. Its square law gives the
  // second harmonic, far stronger than the diode pair's, and its table sits
  // where the twelfth has caught up, within a few decibels of it.
  check(level(Character::Valve, 2) > 4.0 * level(Character::Diode, 2),
        "Valve has the strong octave (" +
            std::to_string(20.0 * std::log10(level(Character::Valve, 2))) +
            " dB against the diode pair's " +
            std::to_string(20.0 * std::log10(level(Character::Diode, 2))) +
            " dB)");

  check(std::abs(20.0 * std::log10(level(Character::Valve, 2) /
                                   level(Character::Valve, 3))) < 3.0,
        "and its twelfth is level with it, within 3 dB (" +
            std::to_string(20.0 * std::log10(level(Character::Valve, 3))) +
            " dB for the third)");

  check(level(Character::Valve, 2) > 0.03,
        "and it is there to be heard rather than only measured");

  // ---- the one whose shape moves -------------------------------------------
  //
  // Slewing depends on how fast the wave is moving, so the same character has
  // to be a different waveform at different pitches. Below the corner the
  // amplifier is always asked for less than it has.
  check(slewBandFor(kSlewCornerHz * 0.5) < 0,
        "a partial below the slew corner is not limited at all");

  check(&tables.table(Character::Opamp, kSlewCornerHz * 0.5,
                      kMaxCharacterHarmonic) == &SineTable::instance(),
        "so it reads the plain sine");

  check(slewBandFor(kSlewCornerHz * 10.0) == (int)kSlewRatios.size() - 1,
        "and one far above it reads the last band, since past there a "
        "triangle is a triangle");

  // What a rate limit does to a wave: it takes the top off the slopes and
  // leaves the slopes, which is a triangle, and a triangle has odd harmonics
  // alone.
  const auto &hard =
      tables.harmonics(Character::Opamp, (int)kSlewRatios.size() - 1);

  const auto hardLevel = [&hard](int n) {
    return std::hypot((double)hard[(size_t)(n - 1)].sine,
                      (double)hard[(size_t)(n - 1)].cosine);
  };

  check(hardLevel(3) > 0.05,
        "a heavily slewed partial has a third harmonic, at " +
            std::to_string(20.0 * std::log10(hardLevel(3))) + " dB");

  check(hardLevel(2) < 0.01, "and next to no second, which is what a wave "
                             "with both halves alike sounds like");

  // Each band harder than the one below it, which is what makes this a
  // family of steps between off and on.
  double previous = 0.0;
  bool climbing = true;

  for (int band = 0; band < (int)kSlewRatios.size(); ++band) {
    const auto &h = tables.harmonics(Character::Opamp, band);
    const auto third = std::hypot((double)h[2].sine, (double)h[2].cosine);

    climbing &= third >= previous - 1.0e-6;
    previous = third;
  }

  check(climbing, "and the higher a partial climbs the harder it is limited");

  // Every table, at every band, has to come back with zero offset and at most
  // the peak of the sine it replaces, or 512 oscillators add up to a level
  // shift or an early clip.
  for (int c = 0; c < (int)Character::NumCharacters; ++c) {
    // Every shape a character has, which for the rate-limited one means every
    // band of frequency it behaves differently in, asked for by a frequency
    // inside each band as the voice asks. Built by appending only, from an
    // empty list.
    std::vector<double> pitches;

    // Every recorded note of the motor pedal, at the top note of each shape,
    // which is the one its fewest harmonics were chosen for, and one past the
    // last, where the top shape is held.
    const auto everyNote = [&pitches](const auto &tops) {
      for (int top : tops)
        pitches.push_back(440.0 * std::exp2(((double)top - 69.0) / 12.0));

      pitches.push_back(12000.0);
    };

    if ((Character)c == Character::Wheel) {
      // Every band of recorded wheels. The lowest band has the strongest
      // harmonics of any character.
      pitches.push_back(65.4);

      for (auto edge : kWheelBandEdges)
        pitches.push_back(edge * 1.01);
    } else if ((Character)c == Character::Motor) {
      everyNote(kMotorBandTops);
    } else if ((Character)c == Character::Coil) {
      everyNote(kCoilBandTops);
    } else {
      pitches.push_back(220.0);

      if ((Character)c == Character::Opamp)
        for (auto ratio : kSlewRatios)
          pitches.push_back(kSlewCornerHz * ratio * 1.01);
    }

    // The motor pedal's lowest notes are the one exception: its square, and
    // its motor's strong low harmonics and thirds, peak at up to 1.72 there,
    // measured, on a level only 2 dB over a sine's. They are kept as
    // recorded. Cut to 6 to 15 harmonics, which a partial whose phase is
    // moved far above its pitch reads, Motor's lowest shape peaks at up to
    // 1.81.
    const bool pedal =
        (Character)c == Character::Motor || (Character)c == Character::Coil;
    const double mostPeak = pedal ? 1.85 : 1.25;

    for (double pitch : pitches)
      for (int highest = 1; highest <= harmonicsFor((Character)c); ++highest) {
        const auto &w = tables.table((Character)c, pitch, highest);

        double dc = 0.0, peak = 0.0;
        for (int i = 0; i < 4096; ++i) {
          const double v = (double)w.at((double)i / 4096.0);
          dc += v;
          peak = std::max(peak, std::abs(v));
        }

        dc /= 4096.0;

        check(std::abs(dc) < 1.0e-4, "character " + std::to_string(c) +
                                         " band " + std::to_string(highest) +
                                         " carries no DC");

        // A shape is normalised by its fundamental, so that choosing a
        // character keeps the level. Everything here peaks a little above a
        // sine for that reason, and a triangle, which is what a heavily
        // slewed wave becomes, peaks at pi squared over eight.
        check(peak < mostPeak, "character " + std::to_string(c) + " band " +
                                   std::to_string(highest) + " peaks at " +
                                   std::to_string(peak));
      }
  }

  // The bands keep the harmonics under Nyquist, so each one has to stop where
  // it says it does. Measured with a plain correlation over exactly one turn,
  // since binMagnitude's window would spread each harmonic into its neighbours
  // here.
  const auto harmonicOf = [](const Wave &w, int n) {
    constexpr int kPoints = 4096;
    double re = 0.0, im = 0.0;

    for (int i = 0; i < kPoints; ++i) {
      const double turns = (double)i / (double)kPoints;
      const double v = (double)w.at(turns);

      re += v * std::cos(6.283185307179586 * (double)n * turns);
      im += v * std::sin(6.283185307179586 * (double)n * turns);
    }

    return 2.0 * std::hypot(re, im) / (double)kPoints;
  };

  for (int highest = 2; highest < kMaxCharacterHarmonic; ++highest) {
    const auto &w = tables.table(Character::Diode, 220.0, highest);

    check(harmonicOf(w, highest) > 1.0e-3,
          "the band stopping at " + std::to_string(highest) + " has one");

    check(harmonicOf(w, highest + 1) < 1.0e-5, "the band stopping at " +
                                                   std::to_string(highest) +
                                                   " has nothing above it");
  }

  check(highestHarmonicUnder(1000.0, 48000.0) == 23,
        "a partial at a kilohertz has room for its 23rd harmonic");
  check(highestHarmonicUnder(20000.0, 48000.0) == 1,
        "one near the top has room for none");

  // ---- and now through the engine ------------------------------------------
  constexpr double sr = 48000.0;
  constexpr int N = 24000;

  const auto renderOnePartial = [sr, N](Character c, int note, double volume) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(1);

    auto p = makeFlatParams(0.0f);
    p.osc[0].volume = (float)volume;
    p.osc[0].tuneBlend = 1.0f;
    p.osc[0].decay = 8.0f;
    p.global.character = c;

    std::vector<float> l((size_t)N), r((size_t)N);
    engine.noteOn(note, 1.0f, p);
    engine.render(l.data(), r.data(), N, p);

    return l;
  };

  // A3, one partial, sounding alone. Its third harmonic is at 660 Hz, where
  // the plain sine is silent.
  const double f0 = 220.0;

  const auto pure = renderOnePartial(Character::Pure, 57, 0.5);
  const auto rail = renderOnePartial(Character::Rail, 57, 0.5);

  const double pureThird = binMagnitude(pure, f0 * 3.0, sr);
  const double railThird = binMagnitude(rail, f0 * 3.0, sr);

  check(binMagnitude(rail, f0, sr) > 0.5 * binMagnitude(pure, f0, sr),
        "a character does not cost the partial its own level");

  check(railThird > 20.0 * std::max(1.0e-9, pureThird),
        "the rail puts a third harmonic where a sine has none (" +
            std::to_string(20.0 *
                           std::log10(railThird / binMagnitude(rail, f0, sr))) +
            " dB below the fundamental)");

  // Slewing through the engine, which is where the frequency comes from. A
  // low partial stays a sine and a high one changes, on the same character and
  // the same patch.
  const auto lowLimited = renderOnePartial(Character::Opamp, 45, 0.5); // A2
  const auto lowPure = renderOnePartial(Character::Pure, 45, 0.5);
  const auto highLimited = renderOnePartial(Character::Opamp, 93, 0.5); // A6

  const auto thirdOf = [sr](const std::vector<float> &x, double f) {
    return binMagnitude(x, f * 3.0, sr) / binMagnitude(x, f, sr);
  };

  check(thirdOf(lowLimited, 110.0) < 2.0 * thirdOf(lowPure, 110.0) + 1.0e-6,
        "a partial under the corner is as clean slewed as it is pure");

  check(thirdOf(highLimited, 1760.0) > 0.02,
        "one above it has a third harmonic on it (" +
            std::to_string(20.0 * std::log10(thirdOf(highLimited, 1760.0))) +
            " dB below its own fundamental)");

  // The point of the bands. A partial this high has room for its fundamental
  // alone, so it has to come back as clean as the sine does. A second
  // harmonic on it would fold back down into the middle of the spectrum.
  const auto highPure = renderOnePartial(Character::Pure, 117, 0.5);
  const auto highDiode = renderOnePartial(Character::Diode, 117, 0.5);

  double worstAlias = 0.0, worstClean = 0.0;
  for (double f = 200.0; f < 9000.0; f += 200.0) {
    worstClean = std::max(worstClean, binMagnitude(highPure, f, sr));
    worstAlias = std::max(worstAlias, binMagnitude(highDiode, f, sr));
  }

  check(worstAlias < 1.0e-3 && worstAlias < 10.0 * worstClean + 1.0e-6,
        "a partial with no room for harmonics folds nothing back down (worst " +
            std::to_string(worstAlias) + " against " +
            std::to_string(worstClean) + ")");

  // ---- the lamp ------------------------------------------------------------
  //
  // Bulb keeps the harmonics of a sine, so what it changes is the level, and
  // only when the pitch moves. Measured as the dB between the quietest and
  // loudest the partial gets once the attack is over.
  const auto swingDb = [sr](Character c, float pmCents, float bendSemitones) {
    SynthParams p;

    for (auto &o : p.osc) {
      o.volume = 0.0f;
      o.velAmount = 0.0f;
      o.attack = 0.005f;
      o.decay = 20.0f;
      o.sustain = 1.0f;
      o.audible = true;
    }

    p.osc[0].volume = 0.7f;
    p.osc[0].pmDepthCents = pmCents;
    p.osc[0].pmRateHz = 5.0f;
    p.global.masterGain = 1.0f;
    p.global.safetyClip = false;
    p.global.character = c;

    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(1);
    engine.noteOn(57, 1.0f, p);

    const int total = (int)(sr * 6.0);
    std::vector<float> l((size_t)total), r((size_t)total);

    // In blocks, so a bend can arrive part way through the note.
    constexpr int chunk = 256;
    for (int n = 0; n < total; n += chunk) {
      if (bendSemitones != 0.0f)
        p.global.bendSemitones = n > total / 2 ? bendSemitones : 0.0f;

      engine.render(l.data() + n, r.data() + n, std::min(chunk, total - n), p);
    }

    // Peak per 20 ms, over everything after the attack.
    const int win = (int)(sr * 0.02);
    double lo = 1.0e9, hi = 0.0;

    for (int n = (int)(sr * 2.0); n + win < total; n += win) {
      double peak = 0.0;
      for (int i = 0; i < win; ++i)
        peak = std::max(peak, (double)std::abs(l[(size_t)(n + i)]));

      if (peak > 1.0e-6) {
        lo = std::min(lo, peak);
        hi = std::max(hi, peak);
      }
    }

    return 20.0 * std::log10(hi / std::max(1.0e-9, lo));
  };

  // ---- crossing from one table to the next ---------------------------------
  //
  // A partial whose pitch crosses one of the lines between tables reads a
  // different table on the far side, and two tables hold different numbers at
  // the same phase, so a plain swap is a click. Measured as the largest step
  // from one sample to the next, against the same note played on the plain
  // sine.
  const auto worstStep = [sr](Character c, double centreHz, float pmCents) {
    SynthParams p;

    for (auto &o : p.osc) {
      o.volume = 0.0f;
      o.velAmount = 0.0f;
      o.attack = 0.005f;
      o.decay = 20.0f;
      o.sustain = 1.0f;
      o.audible = true;
    }

    p.osc[0].volume = 0.7f;
    p.osc[0].pmDepthCents = pmCents;
    p.osc[0].pmRateHz = 5.0f;
    p.global.masterGain = 1.0f;
    p.global.safetyClip = false;
    p.global.character = c;

    // The note whose fundamental sits on the line, so the vibrato spends the
    // whole of its time crossing and recrossing it.
    const int note =
        (int)std::lround(69.0 + 12.0 * std::log2(centreHz / 440.0));

    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(1);
    engine.noteOn(note, 1.0f, p);

    const int total = (int)(sr * 3.0);
    std::vector<float> l((size_t)total), r((size_t)total);
    engine.render(l.data(), r.data(), total, p);

    float worst = 0.0f;
    for (int n = (int)(sr * 0.5) + 1; n < total; ++n)
      worst = std::max(worst, std::abs(l[(size_t)n] - l[(size_t)n - 1]));

    return worst;
  };

  {
    // Right on the first slew line, with a vibrato wide enough to sit across
    // it.
    const double line = kSlewCornerHz * kSlewRatios.front();

    const float limited = worstStep(Character::Opamp, line, 60.0f);
    const float pure = worstStep(Character::Pure, line, 60.0f);

    std::printf("  worst sample step across a slew line: %.5f limited, %.5f "
                "pure\n",
                limited, pure);

    // A slewed wave may step more between samples than a sine, so this only
    // asks for steps below what the ear would hear as a click. Swapping the
    // table with a hard cut reads 0.145 here against the sine's 0.083.
    check(limited < pure * 1.25f + 1.0e-4f,
          "crossing a slew line does not put a step in the wave");
  }

  {
    // The other kind of line, which every character has: where a harmonic
    // passes Nyquist and the table gives it up. It is the gentler crossing,
    // since that harmonic is the quietest in the recipe, but it is held to the
    // same bound so a recipe with more in its top harmonic stays click-free
    // here too.
    const double line = 0.49 * sr / (double)kMaxCharacterHarmonic;

    const float rail = worstStep(Character::Rail, line, 60.0f);
    const float pure = worstStep(Character::Pure, line, 60.0f);

    std::printf("  worst sample step across a Nyquist line: %.5f rail, "
                "%.5f pure\n",
                rail, pure);

    check(rail < pure * 1.25f + 1.0e-4f,
          "and neither does crossing the line where a harmonic runs out of "
          "room");
  }

  const double still = swingDb(Character::Bulb, 0.0f, 0.0f);
  const double vibrato = swingDb(Character::Bulb, 25.0f, 0.0f);
  const double bent = swingDb(Character::Bulb, 0.0f, 2.0f);

  std::printf("  bulb: %.2f dB held still, %.2f dB under a 25 ct vibrato, "
              "%.2f dB across a two-semitone bend\n",
              still, vibrato, bent);

  check(still < 0.01, "a held note with nothing moving is left alone, which "
                      "is what the circuit does");

  check(swingDb(Character::Pure, 25.0f, 0.0f) < 0.01,
        "and Pure is left alone whatever the pitch does");

  // The numbers that make it audible, calibrated to the movements this
  // instrument makes, which are cents, far smaller than a decade of sweep.
  check(vibrato > 2.0, "a vibrato is heard in the level as well as the pitch");
  check(bent > 1.0, "and so is a bend");
  check(vibrato < 8.0 && bent < 8.0,
        "without turning into a tremolo nobody asked for");
}

// -----------------------------------------------------------------------------
// 3b. Thirty-two units built to one spec are thirty-two slightly different
// units.
// -----------------------------------------------------------------------------
/// Each unit distorts by a slightly different amount too. Each character has
/// three drives, each baked into its own table. One per channel would need
/// thirty-two tables per character.
void testDriveVariants() {
  section("Three drives per character");

  const auto tablesHeld = CharacterTables::shared();
  const auto &tables = *tablesHeld;

  const auto level = [&tables](Character c, int n, int drive) {
    const auto &h = tables.harmonics(c, 0, drive)[(size_t)(n - 1)];
    return std::hypot((double)h.sine, (double)h.cosine);
  };

  check(kDriveVariants.size() == 3, "there are three of them");

  check(exactly(kDriveVariants[(size_t)kNominalDrive], 1.0),
        "and the middle one is the drive every figure written down describes");

  // Each character's own imperfection, taken at the three drives. Which
  // harmonic carries it differs, so each is asked about its own.
  const struct {
    Character c;
    int harmonic;
  } carries[] = {{Character::Rail, 3},
                 {Character::Diode, 2},
                 {Character::Valve, 3},
                 {Character::Opamp, 3}};

  for (const auto &probe : carries) {
    const auto soft = level(probe.c, probe.harmonic, 0);
    const auto nominal = level(probe.c, probe.harmonic, 1);
    const auto hard = level(probe.c, probe.harmonic, 2);

    std::printf("  %-7s harmonic %d: %.1f, %.1f and %.1f dB\n",
                characterName(probe.c), probe.harmonic,
                20.0 * std::log10(std::max(1.0e-9, soft)),
                20.0 * std::log10(std::max(1.0e-9, nominal)),
                20.0 * std::log10(std::max(1.0e-9, hard)));

    check(soft < nominal && nominal < hard,
          std::string(characterName(probe.c)) +
              " distorts more the harder it is driven");

    // Far enough apart to be a rack of units, and close enough that every
    // channel reads as the same character.
    check(hard / std::max(1.0e-9, soft) > 1.10 &&
              hard / std::max(1.0e-9, soft) < 2.5,
          std::string(characterName(probe.c)) +
              " spreads them by a sensible amount (" +
              std::to_string(hard / std::max(1.0e-9, soft)) + " across)");

    // The fundamental is normalised per variant, so a drive changes what the
    // partial sounds like and keeps how loud it is.
    for (int drive = 0; drive < 3; ++drive)
      check(std::abs(level(probe.c, 1, drive) - 1.0) < 1.0e-4,
            std::string(characterName(probe.c)) +
                " keeps the fundamental at unity at drive " +
                std::to_string(drive));
  }

  // ---- and that the tables are indexed by it -------------------------------
  //
  // Reading the wrong table would sound like a character, which is hard to
  // hear as a fault, so it is checked directly.
  for (const auto &probe : carries) {
    const Wave *seen[3] = {};

    for (int drive = 0; drive < 3; ++drive)
      // Above the slew corner, where the rate-limited one differs from a
      // plain sine at every drive and the comparison has something to read.
      seen[drive] =
          &tables.table(probe.c, 2000.0, kMaxCharacterHarmonic, drive);

    check(seen[0] != seen[1] && seen[1] != seen[2] && seen[0] != seen[2],
          std::string(characterName(probe.c)) +
              " reads a different table for each drive");
  }

  // The bands still work inside a drive: a partial with less room under
  // Nyquist reads a shorter table, at whichever drive it was built to.
  for (int drive = 0; drive < 3; ++drive)
    check(&tables.table(Character::Rail, 220.0, 5, drive) !=
              &tables.table(Character::Rail, 220.0, 3, drive),
          "and a partial with less room under Nyquist still reads a shorter "
          "one at drive " +
              std::to_string(drive));

  // ---- which unit got which ------------------------------------------------
  const auto &rack = UnitSpread::instance().rack(Character::Valve);

  check(rack.drive[0] == kNominalDrive,
        "the unit the rest were tuned against is on the nominal drive");

  std::array<int, 3> counts{};

  for (int i = 0; i < kNumHarmonics; ++i)
    counts[(size_t)std::clamp(rack.drive[(size_t)i], 0, 2)] += 1;

  std::printf("  the rack draws %d, %d and %d of the three\n", counts[0],
              counts[1], counts[2]);

  check(counts[0] > 3 && counts[1] > 3 && counts[2] > 3,
        "and all three are used across the thirty-two");
}

/// The recorded characters, read back from their tables and then played through
/// the engine. What can go wrong is the numbers getting lost on the way to the
/// output: a band chosen for the wrong pitch, a recipe built into the wrong
/// slot, or a shape so quiet that the builder skips its table.
void testMeasuredCharacters() {
  section("Recorded characters");

  const auto tablesHeld = CharacterTables::shared();
  const auto &tables = *tablesHeld;

  const auto harmonicDb = [](const Wave &w, int n) {
    constexpr int kPoints = Wave::kSize;
    double re = 0.0, im = 0.0;

    for (int i = 0; i < kPoints; ++i) {
      const double turns = (double)i / (double)kPoints;
      const double v = (double)w.at(turns);

      re += v * std::cos(6.283185307179586 * (double)n * turns);
      im += v * std::sin(6.283185307179586 * (double)n * turns);
    }

    return 20.0 * std::log10(std::max(1.0e-12, 2.0 * std::hypot(re, im) /
                                                   (double)kPoints));
  };

  const auto recipeDb = [](const auto &r, int n) {
    const auto &h = r[(size_t)(n - 1)];

    return 20.0 * std::log10(std::max(1.0e-12,
                                      std::hypot((double)h[0], (double)h[1])));
  };

  // ---- which wheel a pitch is ----------------------------------------------
  check(wheelBandFor(20.0) == 0 && wheelBandFor(65.4) == 0,
        "the bottom of the organ and anything under it read the lowest band");

  check(wheelBandFor(220.0) == 2 && wheelBandFor(261.6) == 3,
        "A3 and C4 sit either side of the step in the octave");

  check(wheelBandFor(20000.0) == (int)kWheelRecipes.size() - 1,
        "and anything above the organ reads the highest");

  bool stepping = true;

  for (size_t i = 0; i < kWheelBandEdges.size(); ++i) {
    stepping &= wheelBandFor(kWheelBandEdges[i] * 0.999) == (int)i;
    stepping &= wheelBandFor(kWheelBandEdges[i] * 1.001) == (int)i + 1;
  }

  check(stepping, "each edge is where one band hands over to the next");

  // ---- which band of the combo organ a pitch is ----------------------------
  check(comboBandFor(20.0) == 0 && comboBandFor(65.4) == 0,
        "the combo organ's bottom octave reads its lowest band");

  check(comboBandFor(20000.0) == (int)kComboRecipes.size() - 1,
        "and anything above C7 holds the top band");

  bool comboStepping = true;

  for (size_t i = 0; i < kComboBandEdges.size(); ++i) {
    comboStepping &= comboBandFor(kComboBandEdges[i] * 0.999) == (int)i;
    comboStepping &= comboBandFor(kComboBandEdges[i] * 1.001) == (int)i + 1;
  }

  check(comboStepping,
        "each of the combo organ's edges hands one band over to the next");

  // The motor pedal's shapes hand over halfway between semitones, and the
  // end ones hold beyond the recorded notes.
  bool noteStepping = true;

  for (size_t i = 0; i + 1 < kCoilBandTops.size(); ++i) {
    const double edge =
        440.0 * std::exp2(((double)kCoilBandTops[i] + 0.5 - 69.0) / 12.0);
    noteStepping &= noteBandFor(kCoilBandTops, edge * 0.999) == (int)i;
    noteStepping &= noteBandFor(kCoilBandTops, edge * 1.001) == (int)i + 1;
  }

  noteStepping &= noteBandFor(kMotorBandTops, 20.0) == 0;
  noteStepping &=
      noteBandFor(kMotorBandTops, 15000.0) == (int)kMotorBandTops.size() - 1;

  check(noteStepping, "the motor pedal's shapes hand over halfway between "
                      "semitones and hold past the recorded notes");

  // Every shape is built at every count, so a partial whose phase is moved
  // far above its pitch, and so has room for fewer harmonics, keeps its own
  // shape. Motor's tables span three cycles, so its third harmonic is their
  // ninth component.
  {
    const auto &w = tables.table(Character::Motor, 110.0, 3);
    const auto &recipe =
        tables.harmonics(Character::Motor, noteBandFor(kMotorBandTops, 110.0));
    const double next = harmonicDb(w, 10);
    double worst = 0.0;

    for (int n = 1; n <= 9; ++n) {
      const auto &h = recipe[(size_t)(n - 1)];
      const double want =
          20.0 * std::log10(std::max(
                     1.0e-12, std::hypot((double)h.sine, (double)h.cosine)));

      if (want > -80.0)
        worst = std::max(worst, std::abs(harmonicDb(w, n) - want));
    }

    check(next < -90.0 && worst < 0.05,
          "a low motor shape asked for three harmonics carries its own first "
          "three (" +
              std::to_string(worst) + " dB out, the next component at " +
              std::to_string(next) + " dB)");
  }

  // With room for its fundamental alone, Motor keeps the two thirds under
  // it, the first three components of its table, and nothing above them.
  // Coil has no thirds, so it reads the plain sine.
  {
    const auto &w = tables.table(Character::Motor, 110.0, 1);
    const auto &recipe =
        tables.harmonics(Character::Motor, noteBandFor(kMotorBandTops, 110.0));
    double worst = 0.0;

    for (int n = 1; n <= 3; ++n) {
      const auto &h = recipe[(size_t)(n - 1)];
      worst = std::max(
          worst, std::abs(harmonicDb(w, n) -
                          20.0 * std::log10(std::hypot((double)h.sine,
                                                       (double)h.cosine))));
    }

    check(&w != &SineTable::instance() && worst < 0.05 &&
              harmonicDb(w, 4) < -90.0 &&
              &tables.table(Character::Coil, 110.0, 1) ==
                  &SineTable::instance(),
          "Motor with room for its fundamental alone keeps its thirds (" +
              std::to_string(worst) + " dB out), and Coil reads the sine");
  }

  // A Motor or Coil partial whose phase is moved blends between two tables
  // by the room it has, so as the room shrinks its wave changes a little at
  // a time, and every harmonic it reads fits in the room.
  for (const auto c : {Character::Motor, Character::Coil}) {
    const int shape = c == Character::Motor ? noteBandFor(kMotorBandTops, 110.0)
                                            : noteBandFor(kCoilBandTops, 110.0);
    const int cycles = cyclesFor(c);
    std::vector<float> was;
    float jump = 0.0f;
    double jumpAt = 0.0, overAt = 0.0;
    bool fits = true;

    for (double room = 100.0; room > 0.5; room /= 1.002) {
      const auto b = tables.pedalBlend(c, shape, room);
      std::vector<float> now((size_t)Wave::kSize);

      // Over one of the table's turns. The plain sine is read at the
      // partial's own pitch, so on Motor it goes round three times.
      const auto read = [cycles](const Wave &w, double turns) {
        return &w == &SineTable::instance()
                   ? w.at(std::fmod((double)cycles * turns, 1.0))
                   : w.at(turns);
      };

      for (int i = 0; i < Wave::kSize; ++i) {
        const double turns = (double)i / (double)Wave::kSize;
        const float upper = read(*b.upper, turns);
        const float lower = b.lower == nullptr ? upper : read(*b.lower, turns);
        now[(size_t)i] = lower + (upper - lower) * b.mix;
      }

      for (size_t i = 0; i < was.size(); ++i)
        if (std::abs(now[i] - was[i]) > jump) {
          jump = std::abs(now[i] - was[i]);
          jumpAt = room;
        }

      was = now;

      // The first component past the room. The lower table holds fewer.
      if (room >= 1.0 && room < 64.0 &&
          harmonicDb(*b.upper, cycles * (int)room + 1) > -90.0) {
        fits = false;
        overAt = room;
      }
    }

    check(jump < 0.01f,
          std::string(characterName(c)) +
              " moved fades its harmonics out as its room shrinks (largest "
              "change " +
              std::to_string(jump) + " at " + std::to_string(jumpAt) + ")");
    check(fits, std::string(characterName(c)) +
                    " moved reads no harmonic past its room (" +
                    std::to_string(overAt) + ")");
  }

  // Their noise follows the measured figures between the notes and holds
  // beyond them.
  {
    double low = 0.0, high = 0.0, lowBelow = 0.0, highBelow = 0.0;

    noiseAt(kCoilNoise, 440.0 * std::exp2((80.0 - 69.0) / 12.0), low, high);
    noiseAt(kCoilNoise, 30.0, lowBelow, highBelow);

    // MIDI 80 falls between two of the coil's notes.
    size_t i = 0;

    while (kCoilNoise[i + 1].note < 80.0)
      ++i;

    const auto &a = kCoilNoise[i];
    const auto &b = kCoilNoise[i + 1];
    const double at80 = 10.0 * std::log10(low);
    const double want =
        a.lowDb + (80.0 - a.note) / (b.note - a.note) * (b.lowDb - a.lowDb);

    check(std::abs(at80 - want) < 0.01 &&
              std::abs(10.0 * std::log10(lowBelow) - kCoilNoise[0].lowDb) <
                  0.01 &&
              std::abs(10.0 * std::log10(highBelow) - kCoilNoise[0].highDb) <
                  0.01,
          "the coil's noise is interpolated between notes and held below them");
  }

  // ---- what each table holds -----------------------------------------------
  //
  // Read from the table itself, since a recipe built into the wrong slot
  // would still match itself. The synthesizers' harmonics are played
  // stronger than measured by what kFmByEar and kPdByEar add, and the
  // tonewheel's as measured.
  struct Probe {
    Character c;
    double freq;
    const MeasuredRecipe *recipe;
    double liftDb;
    const char *what;
  };

  std::vector<Probe> probes{
      {Character::Fm, 440.0, &kFmRecipe, kFmByEar.harmonicsDb, "FM"},
      {Character::Pd, 440.0, &kPdRecipe, kPdByEar.harmonicsDb, "PD"},
      {Character::Vco, 440.0, &kVcoRecipe, 0.0, "the VCO"},
  };

  const double wheelPitches[] = {65.4,  98.0,   174.6, 293.7,
                                 587.3, 1174.7, 3520.0};

  for (size_t band = 0; band < kWheelRecipes.size(); ++band)
    probes.push_back({Character::Wheel, wheelPitches[band],
                      &kWheelRecipes[band], 0.0, "a tonewheel"});

  const double comboPitches[] = {65.4,  146.8, 261.6,  370.0,
                                 523.3, 740.0, 1174.7, 2093.0};

  for (size_t band = 0; band < kComboRecipes.size(); ++band)
    probes.push_back({Character::Combo, comboPitches[band],
                      &kComboRecipes[band], 0.0, "the combo organ"});

  for (const auto &probe : probes) {
    const auto &w = tables.table(probe.c, probe.freq, harmonicsFor(probe.c));

    check(&w != &SineTable::instance(),
          std::string(probe.what) + " at " + std::to_string(probe.freq) +
              " Hz has a table of its own rather than the plain sine");

    double worst = 0.0;

    for (int n = 1; n <= harmonicsFor(probe.c); ++n) {
      // Below -80 dB the table's interpolation error affects the reading, so
      // those harmonics only have to be quiet.
      const double want =
          recipeDb(*probe.recipe, n) + (n > 1 ? probe.liftDb : 0.0);
      const double got = harmonicDb(w, n);

      // PD's second harmonic is made on the bus, so its table holds zero
      // there. See testPdSumming.
      if (probe.c == Character::Pd && n == 2) {
        worst = std::max(worst, std::max(0.0, got + 100.0));
        continue;
      }

      worst = std::max(worst, want > -80.0 ? std::abs(got - want)
                                           : std::max(0.0, got + 75.0));
    }

    check(worst < 0.05, std::string(probe.what) + " at " +
                            std::to_string(probe.freq) +
                            " Hz holds the harmonics it was recorded with (" +
                            std::to_string(worst) + " dB out at the worst)");
  }

  // The motor pedal's, each at the top note of its shape, with all 32
  // harmonics.
  const auto pedalHolds = [&](Character c, const auto &tops,
                              const auto &recipes, const char *what) {
    double worst = 0.0;

    for (size_t band = 0; band < recipes.size(); ++band) {
      const double freq = 440.0 * std::exp2(((double)tops[band] - 69.0) / 12.0);
      const auto &w = tables.table(c, freq, harmonicsFor(c));

      for (int n = 1; n <= cyclesFor(c) * harmonicsFor(c); ++n) {
        const double want = recipeDb(recipes[band], n);
        const double got = harmonicDb(w, n);

        worst = std::max(worst, want > -80.0 ? std::abs(got - want)
                                             : std::max(0.0, got + 75.0));
      }
    }

    check(worst < 0.05, std::string(what) +
                            " holds the harmonics it was recorded with at "
                            "every shape (" +
                            std::to_string(worst) + " dB out at the worst)");
  };

  pedalHolds(Character::Motor, kMotorBandTops, kMotorRecipes, "the motor");
  pedalHolds(Character::Coil, kCoilBandTops, kCoilRecipes, "the coil");

  // The claims Measured.h makes about the recordings.
  const auto &valve = tables.harmonics(Character::Valve);
  const double valveOctave =
      20.0 *
      std::log10(std::hypot((double)valve[1].sine, (double)valve[1].cosine));

  check(recipeDb(kWheelRecipes[0], 2) > valveOctave,
        "the lowest wheels have a stronger second harmonic than Valve (" +
            std::to_string(recipeDb(kWheelRecipes[0], 2)) + " against " +
            std::to_string(valveOctave) + " dB)");

  check(recipeDb(kWheelRecipes[2], 2) - recipeDb(kWheelRecipes[3], 2) > 15.0,
        "and it drops by more than fifteen decibels between A3 and C4");

  for (const auto *r : {&kFmRecipe, &kPdRecipe})
    check(recipeDb(*r, 2) > -60.0 && recipeDb(*r, 2) < -55.0,
          "a synthesizer's sine has a quiet second harmonic (" +
              std::to_string(recipeDb(*r, 2)) + " dB)");

  // ---- ten harmonics on the synthesizers ------------------------------------
  //
  // Their upper harmonics stay around -70 dB all the way up, so they carry
  // ten. Everything else carries five.
  check(harmonicsFor(Character::Fm) == 10 &&
            harmonicsFor(Character::Pd) == 10 &&
            harmonicsFor(Character::Wheel) == 5 &&
            harmonicsFor(Character::Valve) == 5,
        "the synthesizers carry ten harmonics and every other character five");

  // And each of FM's bands stops where it says, which is what keeps
  // the extra harmonics from folding back down on a high partial.
  {
    bool stops = true;

    for (int highest = 2; highest < harmonicsFor(Character::Fm); ++highest) {
      const auto &w = tables.table(Character::Fm, 440.0, highest);

      stops &= harmonicDb(w, highest) > -80.0;
      stops &= harmonicDb(w, highest + 1) < -100.0;
    }

    check(stops, "every band of FM stops at its own harmonic");
  }

  // ---- one of everything ---------------------------------------------------
  //
  // A recording has one fixed drive, so every unit reads the same table,
  // whichever drive the rack gave it.
  for (auto c : {Character::Wheel, Character::Fm, Character::Pd}) {
    check(driveCountFor(c) == 1,
          std::string(characterName(c)) + " is built at one drive");

    check(&tables.table(c, 440.0, kMaxCharacterHarmonic, 0) ==
                  &tables.table(c, 440.0, kMaxCharacterHarmonic, 2) &&
              &tables.table(c, 440.0, kMaxCharacterHarmonic, 1) ==
                  &tables.table(c, 440.0, kMaxCharacterHarmonic, 2),
          std::string(characterName(c)) +
              " reads the same table whatever drive a unit drew");
  }

  // ---- and through the engine ----------------------------------------------
  constexpr double sr = 48000.0;
  constexpr int N = 24000;

  const auto octaveOf = [sr, N](Character c, int note) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(1);

    auto p = makeFlatParams(0.0f);
    p.osc[0].volume = 0.5f;
    p.osc[0].tuneBlend = 1.0f;
    p.osc[0].decay = 8.0f;
    p.global.character = c;

    std::vector<float> l((size_t)N), r((size_t)N);
    engine.noteOn(note, 1.0f, p);
    engine.render(l.data(), r.data(), N, p);

    const double f0 = 440.0 * std::exp2(((double)note - 69.0) / 12.0);

    return 20.0 * std::log10(std::max(1.0e-12, binMagnitude(l, 2.0 * f0, sr)) /
                             binMagnitude(l, f0, sr));
  };

  // C2, the lowest key the 8' was recorded on, and C5 well above the step.
  const double low = octaveOf(Character::Wheel, 36);
  const double high = octaveOf(Character::Wheel, 72);

  check(std::abs(low - recipeDb(kWheelRecipes[0], 2)) < 1.0,
        "a C2 partial on Wheel has the second harmonic it was recorded with "
        "(" +
            std::to_string(low) + " dB)");

  check(high < -40.0,
        "and a C5 one has the much weaker one of the middle of the organ (" +
            std::to_string(high) + " dB)");

  // A little, and only a little. See kFmByEar.
  check(kFmByEar.harmonicsDb >= 0.0 && kFmByEar.harmonicsDb <= 10.0 &&
            kPdByEar.harmonicsDb >= 0.0 && kPdByEar.harmonicsDb <= 10.0 &&
            std::abs(kFmByEar.noiseDb) <= 10.0 &&
            std::abs(kPdByEar.noiseDb) <= 10.0 &&
            std::abs(kComboByEar.noiseDb) <= 10.0,
        "what was set by ear moves a few decibels and no more");

  check(octaveOf(Character::Fm, 69) > -62.0 &&
            octaveOf(Character::Pure, 69) < -90.0,
        "FM's second harmonic reaches the output, and Pure has none");

  // The combo organ filters each key once for every lever, so partial 4 of a
  // C3 note, which is the 2' lever's pitch on that key, has C3's shape. The
  // 8' has a darker one at C5, where the partial sounds.
  {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(1);

    auto p = makeFlatParams(0.0f);
    p.osc[3].volume = 0.5f;
    p.osc[3].tuneBlend = 1.0f;
    p.osc[3].decay = 8.0f;
    p.global.character = Character::Combo;

    std::vector<float> l((size_t)N), r((size_t)N);
    engine.noteOn(48, 1.0f, p);
    engine.render(l.data(), r.data(), N, p);

    const double key = 440.0 * std::exp2((48.0 - 69.0) / 12.0);
    const double third =
        20.0 * std::log10(std::max(1.0e-12, binMagnitude(l, 12.0 * key, sr)) /
                          binMagnitude(l, 4.0 * key, sr));

    const auto &keyed = kComboRecipes[(size_t)comboBandFor(key)];
    const auto &own = kComboRecipes[(size_t)comboBandFor(4.0 * key)];

    check(std::abs(third - recipeDb(keyed, 3)) < 1.0 &&
              recipeDb(keyed, 3) - recipeDb(own, 3) > 6.0,
          "a high partial on Combo has the shape of the key played (" +
              std::to_string(third) + " dB against " +
              std::to_string(recipeDb(keyed, 3)) + ")");
  }
}

/// The VCO's wander: a held note's pitch moving about 0.2 cents rms, as the
/// recorded oscillator's did, and holding still on Pure.
///
/// Read from the zero crossings of one partial, each cycle's length against
/// the mean. Two seconds of A4 is 880 cycles, plenty to read an rms from.
void testVcoWander() {
  section("VCO wander");

  constexpr double sr = 48000.0;
  constexpr int kLength = 120000;

  const auto spread = [sr, kLength](Character c) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);

    auto p = makeFlatParams(0.0f);
    p.osc[0].volume = 0.25f;
    p.osc[0].tuneBlend = 1.0f;
    p.osc[0].decay = 8.0f;
    p.global.character = c;

    std::vector<float> l((size_t)kLength), r((size_t)kLength);
    engine.noteOn(69, 1.0f, p);
    engine.render(l.data(), r.data(), kLength, p);

    std::vector<double> crossings;

    for (int n = 24000; n < kLength; ++n)
      if (l[(size_t)n - 1] < 0.0f && l[(size_t)n] >= 0.0f)
        crossings.push_back(
            (double)(n - 1) +
            (double)(-l[(size_t)n - 1] / (l[(size_t)n] - l[(size_t)n - 1])));

    std::vector<double> periods;

    for (size_t i = 1; i < crossings.size(); ++i)
      periods.push_back(crossings[i] - crossings[i - 1]);

    double mean = 0.0;

    for (double t : periods)
      mean += t;

    mean /= (double)periods.size();

    double sum = 0.0;

    for (double t : periods) {
      const double cents = 1200.0 * std::log2(mean / t);
      sum += cents * cents;
    }

    return std::sqrt(sum / (double)periods.size());
  };

  const double vco = spread(Character::Vco);
  const double pure = spread(Character::Pure);

  std::printf("  A4, cycle by cycle: %.3f cents rms on VCO, %.4f on Pure\n",
              vco, pure);

  check(vco > 0.12 && vco < 0.3,
        "a held note on VCO wanders about as much as the recording did");
  check(pure < 0.01, "and on Pure it holds still");
}

/// The tonewheel's wobble, measured the way the organ was: as the pair of
/// sidebands either side of a wheel's tone, split into the part that moves the
/// level and the part that moves the pitch.
///
/// With the carrier turned to be real, the upper sideband plus the conjugate
/// of the lower is the level modulation and their difference is the pitch
/// modulation, each as a modulation index.
void testPedalFollowsKey() {
  section("Motor and Coil follow the key");

  // Each partial plays the measured note of the key played, so a bend that
  // crosses halfway to the next semitone keeps the key's tone. Measured as
  // the second harmonic against the first, which neighbouring notes differ
  // in by several decibels.
  constexpr double sr = 48000.0;
  constexpr double kTwoPi = 6.283185307179586;
  constexpr int kStart = 12000;
  constexpr int kEnd = 36000;

  const auto render = [sr, kEnd](Character c, float bend) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(4);

    auto p = makeFlatParams(0.0f);
    p.osc[0].volume = 0.25f;
    p.osc[0].tuneBlend = 1.0f;
    p.osc[0].decay = 8.0f;
    p.global.character = c;
    p.global.bendSemitones = bend;

    std::vector<float> l((size_t)kEnd), r((size_t)kEnd);
    engine.noteOn(57, 1.0f, p);
    engine.render(l.data(), r.data(), kEnd, p);
    return l;
  };

  const auto at = [kTwoPi, sr, kStart, kEnd](const std::vector<float> &x,
                                             double hz) {
    std::complex<double> sum{};
    double norm = 0.0;

    for (int n = kStart; n < kEnd; ++n) {
      const double w = 0.5 - 0.5 * std::cos(kTwoPi * (double)(n - kStart) /
                                            (double)(kEnd - kStart));
      sum += w * (double)x[(size_t)n] *
             std::polar(1.0, -kTwoPi * hz * (double)n / sr);
      norm += w;
    }

    return std::abs(2.0 * sum / norm);
  };

  const auto secondDb = [&](Character c, float bend) {
    const auto x = render(c, bend);
    const double f = 220.0 * std::exp2((double)bend / 12.0);

    return 20.0 * std::log10(at(x, 2.0 * f) / at(x, f));
  };

  for (const auto c : {Character::Motor, Character::Coil}) {
    const double below = secondDb(c, 0.45f);
    const double above = secondDb(c, 0.55f);

    check(std::abs(above - below) < 0.3,
          std::string(characterName(c)) +
              " keeps A3's second harmonic bent either side of halfway to "
              "the next semitone (" +
              std::to_string(below) + " and " + std::to_string(above) + " dB)");
  }
}

void testPedalFeedbackSweep() {
  section("Motor and Coil under a feedback sweep");

  // Feedback turned up slowly, 0.1 a second from 0.8 to 1.9, on A3. Each
  // 0.1 s frame is measured at every component the character makes, and
  // what changes from one frame to the next is summed as power against the
  // frame's own. Stepping through table sizes changed up to a tenth of it at
  // once, and the plain sine took Motor's thirds away together.
  constexpr double sr = 48000.0;
  constexpr double kTwoPi = 6.283185307179586;
  constexpr int kChunk = 480;
  constexpr int kChunks = 1100;
  constexpr int kFrame = 4800;
  constexpr int kHop = 2400;

  for (const auto c : {Character::Motor, Character::Coil}) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);

    auto p = makeFlatParams(0.0f);
    p.osc[0].volume = 0.5f;
    p.osc[0].pmSource = 0;
    p.global.character = c;

    std::vector<float> l((size_t)(kChunk * kChunks)), r(l.size());
    engine.noteOn(57, 1.0f, p);

    for (int k = 0; k < kChunks; ++k) {
      p.osc[0].pmDepthCents = 80.0f + 110.0f * (float)k / (float)kChunks;
      engine.render(l.data() + (size_t)k * kChunk,
                    r.data() + (size_t)k * kChunk, kChunk, p);
    }

    const int cycles = cyclesFor(c);
    const double spacing = 220.0 / (double)cycles;
    const int components = (int)(20000.0 / spacing);
    std::vector<double> was;
    double worst = 0.0;

    for (size_t at = 0; at + kFrame <= l.size(); at += kHop) {
      std::vector<double> now((size_t)components);

      for (int m = 1; m <= components; ++m) {
        // Goertzel, windowed.
        const double w = kTwoPi * spacing * (double)m / sr;
        const double coeff = 2.0 * std::cos(w);
        double s1 = 0.0, s2 = 0.0, norm = 0.0;

        for (int n = 0; n < kFrame; ++n) {
          const double win =
              0.5 - 0.5 * std::cos(kTwoPi * (double)n / (double)(kFrame - 1));
          const double s0 = win * (double)l[at + (size_t)n] + coeff * s1 - s2;
          s2 = s1;
          s1 = s0;
          norm += win;
        }

        now[(size_t)(m - 1)] =
            2.0 *
            std::sqrt(std::max(0.0, s1 * s1 + s2 * s2 - coeff * s1 * s2)) /
            norm;
      }

      if (!was.empty()) {
        double power = 0.0, change = 0.0;

        for (size_t m = 0; m < now.size(); ++m) {
          power += now[m] * now[m];
          change += (now[m] - was[m]) * (now[m] - was[m]);
        }

        worst = std::max(worst, change / power);
      }

      was = now;
    }

    const double worstDb = 10.0 * std::log10(worst);

    check(worstDb < -22.0, std::string(characterName(c)) +
                               " changes a little at a time as feedback "
                               "rises (largest change " +
                               std::to_string(worstDb) + " dB)");
  }
}

void testWheelWobble() {
  section("Tonewheel wobble");

  constexpr double sr = 48000.0;
  constexpr double kTwoPi = 6.283185307179586;
  constexpr int kStart = 24000;
  constexpr int kEnd = 24000 + 96000;

  const auto render = [sr, kEnd](Character c, std::initializer_list<int> notes,
                                 int secondAt) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(4);

    auto p = makeFlatParams(0.0f);
    p.osc[0].volume = 0.25f;
    p.osc[0].tuneBlend = 1.0f;
    p.osc[0].decay = 8.0f;
    p.global.character = c;

    std::vector<float> l((size_t)kEnd), r((size_t)kEnd);
    int at = 0;
    bool first = true;

    for (int note : notes) {
      const int until = first ? 0 : secondAt;

      if (until > at) {
        engine.render(l.data() + at, r.data() + at, until - at, p);
        at = until;
      }

      engine.noteOn(note, 1.0f, p);
      first = false;
    }

    engine.render(l.data() + at, r.data() + at, kEnd - at, p);
    return l;
  };

  // A windowed correlation at one frequency, with every frequency measured
  // from the same sample, so that phases can be compared between them.
  const auto at = [kTwoPi, sr, kStart, kEnd](const std::vector<float> &x,
                                             double hz) {
    std::complex<double> sum{};
    double norm = 0.0;

    for (int n = kStart; n < kEnd; ++n) {
      const double w = 0.5 - 0.5 * std::cos(kTwoPi * (double)(n - kStart) /
                                            (double)(kEnd - kStart));
      sum += w * (double)x[(size_t)n] *
             std::polar(1.0, -kTwoPi * hz * (double)n / sr);
      norm += w;
    }

    return 2.0 * sum / norm;
  };

  struct Modulation {
    double levelIndex, pitchIndex;
    std::complex<double> pitchPhasor;
  };

  const auto modulation = [&at](const std::vector<float> &x, double f,
                                double rate) {
    const auto carrier = at(x, f);
    const auto turn = std::conj(carrier) / std::abs(carrier);
    const auto lower = at(x, f - rate) * turn / std::abs(carrier);
    const auto upper = at(x, f + rate) * turn / std::abs(carrier);

    return Modulation{std::abs(upper + std::conj(lower)),
                      std::abs(upper - std::conj(lower)),
                      upper - std::conj(lower)};
  };

  const auto cents = [](double index, double rate, double f) {
    return 1731.2340490667560 * index * rate / f;
  };

  // C6, one partial, which is the first unit of the rack.
  const double f = 440.0 * std::exp2((84.0 - 69.0) / 12.0);
  const double shaft = wheelShaftHz(f);
  const auto &rack = UnitSpread::instance().rack(Character::Wheel);

  check(std::abs(shaft - 16.3516) < 0.01,
        "a C turns on the C shaft, at 16.35 Hz (" + std::to_string(shaft) +
            ")");

  check(std::abs(wheelShaftHz(30.87) - 30.87) < 1.0e-9 &&
            std::abs(wheelShaftHz(7902.1) - 30.868) < 0.01,
        "and a B on the fastest, at 30.87 Hz, from any octave");

  const auto wheel = render(Character::Wheel, {84}, 0);
  const auto onShaft = modulation(wheel, f, shaft);
  const auto onMotor = modulation(wheel, f, kWheelMotorHz);

  const double shaftCents = cents(onShaft.pitchIndex, shaft, f);
  const double shaftDb = 20.0 * std::log10(1.0 + onShaft.levelIndex);
  const double motorCents = cents(onMotor.pitchIndex, kWheelMotorHz, f);

  std::printf("  C6 on Wheel: %.2f ct and %.3f dB once a turn (drawn %.2f ct "
              "and %.3f dB), %.2f ct from the motor\n",
              shaftCents, shaftDb, (double)rack.shaftCents[0],
              20.0 * std::log10(1.0 + (double)rack.shaftLevel[0]), motorCents);

  check(std::abs(shaftCents / (double)rack.shaftCents[0] - 1.0) < 0.1,
        "the wheel moves in pitch once a turn by what its unit was drawn with");

  check(std::abs(onShaft.levelIndex / (double)rack.shaftLevel[0] - 1.0) < 0.1,
        "and in level");

  check(std::abs(motorCents / kWheelMotorCents - 1.0) < 0.1,
        "and the motor moves it by its own 0.9 cent");

  // ---- one motor --------------------------------------------------------
  //
  // Two notes, the second started a third of a second after the first. Each
  // wheel's own shaft starts wherever the key found it, but the motor was
  // already turning, so both notes have to be moving with it in step. D6's
  // shaft turns at 18.35 Hz, well clear of the motor's 25.
  {
    const double d = 440.0 * std::exp2((86.0 - 69.0) / 12.0);
    const auto both = render(Character::Wheel, {84, 86}, 16000);

    const auto c6 = modulation(both, f, kWheelMotorHz).pitchPhasor;
    const auto d6 = modulation(both, d, kWheelMotorHz).pitchPhasor;

    const double apart = std::abs(std::arg(c6 / d6));

    check(apart < 0.2,
          "two notes struck at different moments move with the one motor in "
          "step (" +
              std::to_string(apart) + " rad apart)");
  }

  // ---- and steady on everything else ------------------------------------
  for (auto c : {Character::Pure, Character::Valve, Character::Fm}) {
    const auto x = render(c, {84}, 0);
    const auto m = modulation(x, f, kWheelMotorHz);
    const auto s = modulation(x, f, shaft);

    check(m.pitchIndex < 1.0e-4 && s.pitchIndex < 1.0e-4 &&
              s.levelIndex < 1.0e-4,
          std::string(characterName(c)) + " has no shaft and no motor");
  }

  // The rack draws inside the ranges written down, for every unit.
  bool inside = true;

  for (size_t i = 0; i < (size_t)kNumHarmonics; ++i) {
    inside &= rack.shaftCents[i] >= kWheelShaftCents[0] - 1.0e-6 &&
              rack.shaftCents[i] <= kWheelShaftCents[1] + 1.0e-6;
    inside &= rack.twiceHz[i] >= kWheelTwiceHz[0] - 1.0e-6 &&
              rack.twiceHz[i] <= kWheelTwiceHz[1] + 1.0e-6;
  }

  check(inside, "every wheel's wobble is inside the measured range");
}

/// The wheels that leak into a note on Wheel, read off a rendered note at
/// the frequencies they are meant to be at.
void testWheelLeaks() {
  section("Tonewheel leakage");

  constexpr double sr = 48000.0;
  constexpr double kTwoPi = 6.283185307179586;
  constexpr int kLength = 72000;
  constexpr int kStart = 24000;

  // Held for the whole render unless a release is asked for, in which case
  // the key comes up half way and the release is a tenth of a second.
  const auto render = [sr, kLength](Character c, int note, int partials,
                                    bool release) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(2);

    auto p = makeFlatParams(0.0f);

    for (int i = 0; i < partials; ++i) {
      p.osc[(size_t)i].volume = 0.25f;
      p.osc[(size_t)i].tuneBlend = 1.0f;
      p.osc[(size_t)i].decay = 8.0f;
      p.osc[(size_t)i].release = 0.1f;
    }

    p.global.character = c;

    std::vector<float> l((size_t)kLength), r((size_t)kLength);
    engine.noteOn(note, 1.0f, p);

    if (release) {
      engine.render(l.data(), r.data(), kLength / 2, p);
      engine.noteOff(note);
      engine.render(l.data() + kLength / 2, r.data() + kLength / 2, kLength / 2,
                    p);
    } else {
      engine.render(l.data(), r.data(), kLength, p);
    }

    return l;
  };

  const auto levelAt = [kTwoPi, sr, kStart,
                        kLength](const std::vector<float> &x, double hz) {
    std::complex<double> sum{};
    double norm = 0.0;

    for (int n = kStart; n < kLength; ++n) {
      const double w = 0.5 - 0.5 * std::cos(kTwoPi * (double)(n - kStart) /
                                            (double)(kLength - kStart));
      sum += w * (double)x[(size_t)n] *
             std::polar(1.0, -kTwoPi * hz * (double)n / sr);
      norm += w;
    }

    return 20.0 * std::log10(std::max(1.0e-12, 2.0 * std::abs(sum) / norm));
  };

  // C6, one partial. Each leak against the partial, as measured. High
  // enough that the leaking wheels are clean ones: under C4 the wheel two
  // octaves down has a second harmonic at -13 dB, which lands on the wheel an
  // octave down and adds to it, on the organ as here.
  const double c6 = 440.0 * std::exp2((84.0 - 69.0) / 12.0);
  const auto one = render(Character::Wheel, 84, 1, false);
  const double played = levelAt(one, c6);

  double worst = 0.0;

  for (const auto &leak : kWheelLeaks) {
    const double got = levelAt(one, c6 * leak.ratio) - played;

    std::printf("  a wheel at %.3f of C6: %.1f dB, measured on the organ at "
                "%.1f\n",
                leak.ratio, got, leak.db);

    worst = std::max(worst, std::abs(got - leak.db));
  }

  check(worst < 0.5, "each leaking wheel sounds at the level it was measured "
                     "at (" +
                         std::to_string(worst) + " dB out at the worst)");

  // Two partials at the same fader leak with their powers added, since each
  // wheel leaks on its own. The second is another unit, so it is as loud as
  // its own level spread makes it.
  {
    const auto two = render(Character::Wheel, 84, 2, false);
    const double more = levelAt(two, c6 * kWheelLeaks[0].ratio) -
                        levelAt(one, c6 * kWheelLeaks[0].ratio);

    const double second =
        (double)UnitSpread::instance().rack(Character::Wheel).gain[1];
    const double expected = 10.0 * std::log10(1.0 + second * second);

    check(std::abs(more - expected) < 0.2,
          "two partials leak their powers added (" + std::to_string(more) +
              " dB, expected " + std::to_string(expected) + ")");
  }

  // C2. Two octaves down is below the organ's lowest wheel, so it stays silent.
  // An octave down is C1, the lowest wheel there is. Its level is left
  // unchecked here: C2's shaft turns at 16.35 Hz, so its twice-a-turn
  // wobble lands exactly on C1 too, as it does on every note from 65 to 131
  // Hz, on the organ as here.
  {
    const double c2 = 440.0 * std::exp2((36.0 - 69.0) / 12.0);
    const auto low = render(Character::Wheel, 36, 1, false);
    const double played2 = levelAt(low, c2);

    check(levelAt(low, c2 * 0.25) - played2 < -100.0,
          "no wheel leaks from below C1");

    check(levelAt(low, c2 * 0.5) - played2 > -60.0, "and C1 itself does");
  }

  // On the other characters the leak frequencies stay silent.
  for (auto c : {Character::Pure, Character::Valve, Character::Fm}) {
    const auto x = render(c, 84, 1, false);

    check(levelAt(x, c6 * 0.25) - levelAt(x, c6) < -100.0,
          std::string(characterName(c)) + " has no wheels to leak");
  }

  // The leaks follow the note out, so once its release is over they have
  // ended too.
  {
    const auto x = render(Character::Wheel, 84, 1, true);
    double tail = 0.0;

    for (int n = kLength - 4800; n < kLength; ++n)
      tail = std::max(tail, std::abs((double)x[(size_t)n]));

    check(tail < 1.0e-6, "and nothing is left once the note has been "
                         "released (" +
                             std::to_string(tail) + ")");
  }
}

/// The noise under each note on FM and PD, measured off a render as
/// what is left once the note's harmonics are taken out.
///
/// A4 at 48 kHz is exactly 440 cycles in a second, so a one-second window
/// holds a whole number of cycles of every harmonic and taking them out
/// removes them whole. What is left is the noise, and its variance per
/// channel against the fundamental is the level per hertz times half the rate.
void testSynthesizerNoise() {
  section("Synthesizer noise");

  constexpr double sr = 48000.0;
  constexpr double kTwoPi = 6.283185307179586;
  constexpr int kStart = 24000;
  constexpr int kWindow = 48000;
  constexpr int kLength = kStart + kWindow;

  const auto render = [sr, kStart, kWindow, kLength](Character c,
                                                     bool release) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(1);

    auto p = makeFlatParams(0.0f);
    p.osc[0].volume = 0.5f;
    p.osc[0].tuneBlend = 1.0f;
    p.osc[0].decay = 8.0f;
    p.osc[0].release = 0.1f;
    p.global.character = c;

    std::vector<float> l((size_t)kLength), r((size_t)kLength);
    engine.noteOn(69, 1.0f, p);

    if (release) {
      engine.render(l.data(), r.data(), kStart, p);
      engine.noteOff(69);
      engine.render(l.data() + kStart, r.data() + kStart, kWindow, p);
    } else {
      engine.render(l.data(), r.data(), kLength, p);
    }

    return l;
  };

  /// The noise's variance against the fundamental's power, in dB.
  const auto noiseAgainstNote = [kTwoPi, kStart,
                                 kWindow](const std::vector<float> &x) {
    std::vector<double> rest(x.begin() + kStart, x.begin() + kStart + kWindow);
    double fundamental = 0.0;

    for (int n = 1; n <= 12; ++n) {
      std::complex<double> c{};

      for (int t = 0; t < kWindow; ++t)
        c += rest[(size_t)t] *
             std::polar(1.0, -kTwoPi * 440.0 * n * (double)t / 48000.0);

      c *= 2.0 / (double)kWindow;

      if (n == 1)
        fundamental = std::abs(c);

      for (int t = 0; t < kWindow; ++t)
        rest[(size_t)t] -= std::real(
            c * std::polar(1.0, kTwoPi * 440.0 * n * (double)t / 48000.0));
    }

    double mean = 0.0, variance = 0.0;

    for (double v : rest)
      mean += v;

    mean /= (double)rest.size();

    for (double v : rest)
      variance += (v - mean) * (v - mean);

    variance /= (double)rest.size();

    return 10.0 * std::log10(std::max(1.0e-30, variance) /
                             (0.5 * fundamental * fundamental));
  };

  for (const auto &[c, dbPerHz] :
       {std::pair{Character::Fm, kFmNoiseDbPerHz + kFmByEar.noiseDb},
        std::pair{Character::Pd, kPdNoiseDbPerHz + kPdByEar.noiseDb}}) {
    const double got = noiseAgainstNote(render(c, false));
    const double want = dbPerHz + 10.0 * std::log10(0.5 * sr);

    std::printf("  %-8s noise %.1f dB against the note, %.1f dB per hertz "
                "over half the rate\n",
                characterName(c), got, want);

    check(std::abs(got - want) < 0.5,
          std::string(characterName(c)) +
              " has the noise it was measured with under its note");
  }

  // Above zero, since single-precision rounding leaves about -140 dB, but
  // far below either synthesizer.
  const double pure = noiseAgainstNote(render(Character::Pure, false));

  check(pure < -120.0, "and Pure has none (" + std::to_string(pure) + " dB)");

  {
    const auto x = render(Character::Fm, true);
    double tail = 0.0;

    for (int n = kLength - 4800; n < kLength; ++n)
      tail = std::max(tail, std::abs((double)x[(size_t)n]));

    check(tail < 1.0e-6, "and the noise goes with the note when it is "
                         "released (" +
                             std::to_string(tail) + ")");
  }
}

/// How the synthesizers' noise grows as keys are added.
///
/// Four notes, A3 to A6, one partial each at the same fader, against A3 alone.
/// Every harmonic of all four is a multiple of 220 Hz and a whole number of
/// cycles in a second, so the noise can be read cleanly at the frequencies in
/// between. FM's noise is a fixed share sized by the loudest note plus the
/// rest sized by all of them, in two bands, and PD's is all the second kind.
void testHissOverKeys() {
  section("Synthesizer noise over several keys");

  constexpr double sr = 48000.0;
  constexpr double kTwoPi = 6.283185307179586;
  constexpr int kStart = 24000;
  constexpr int kWindow = 48000;
  constexpr int kLength = kStart + kWindow;

  const auto render = [sr, kLength](Character c,
                                    std::initializer_list<int> notes) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(4);

    auto p = makeFlatParams(0.0f);
    p.osc[0].volume = 0.25f;
    p.osc[0].tuneBlend = 1.0f;
    p.osc[0].decay = 8.0f;
    p.global.character = c;

    for (int note : notes)
      engine.noteOn(note, 1.0f, p);

    std::vector<float> l((size_t)kLength), r((size_t)kLength);
    engine.render(l.data(), r.data(), kLength, p);
    return l;
  };

  // Mean power at every third bin between two frequencies, leaving out the
  // multiples of 220 Hz, where the notes are.
  const auto noiseBetween = [kTwoPi, kStart, kWindow](
                                const std::vector<float> &x, int from, int to) {
    double total = 0.0;
    int bins = 0;

    for (int k = from; k < to; k += 3) {
      if (k % 220 == 0)
        continue;

      std::complex<double> c{};
      const auto step = std::polar(1.0, -kTwoPi * (double)k / (double)kWindow);
      std::complex<double> turn{1.0, 0.0};

      for (int t = 0; t < kWindow; ++t) {
        c += (double)x[(size_t)(kStart + t)] * turn;
        turn *= step;
      }

      total += std::norm(c);
      ++bins;
    }

    return total / (double)bins;
  };

  // The split's own filter, so that what is expected is exact at each band.
  // The idealised two flat halves would be off near the split.
  const double a = 1.0 - std::exp(-kTwoPi * kHissSplitHz / sr);
  const auto expected = [a, kTwoPi, sr](const FixedHiss &fixed, double notes,
                                        int from, int to) {
    const double low = fixed.low + (1.0 - fixed.low) * notes;
    const double high = fixed.high + (1.0 - fixed.high) * notes;
    double total = 0.0;
    int bins = 0;

    for (int k = from; k < to; k += 3) {
      if (k % 220 == 0)
        continue;

      const auto z = std::polar(1.0, -kTwoPi * (double)k / sr);
      const auto onePole = a / (1.0 - (1.0 - a) * z);
      const auto lowPass = onePole * onePole;
      total += std::norm(std::sqrt(low) * lowPass +
                         std::sqrt(high) * (1.0 - lowPass));
      ++bins;
    }

    return 10.0 * std::log10(total / (double)bins);
  };

  for (const auto &[c, fixed] : {std::pair{Character::Fm, kFmFixedHiss},
                                 std::pair{Character::Pd, kPdFixedHiss},
                                 std::pair{Character::Sid, kSidFixedHiss}}) {
    const auto one = render(c, {57});
    const auto four = render(c, {57, 69, 81, 93});

    for (const auto &[from, to] :
         {std::pair{1000, 3000}, std::pair{15000, 19000}}) {
      const double grew = 10.0 * std::log10(noiseBetween(four, from, to) /
                                            noiseBetween(one, from, to));
      const double want = expected(fixed, 4.0, from, to);

      std::printf("  %-3s %5d to %5d Hz: four keys %+.2f dB over one, "
                  "expected %+.2f\n",
                  characterName(c), from, to, grew, want);

      check(std::abs(grew - want) < 0.4,
            std::string(characterName(c)) + "'s noise from " +
                std::to_string(from) + " Hz grows as measured with four keys");
    }
  }
}

/// PD's second harmonic, made on the bus by the measured bow in the
/// phase distortion synthesizer's mix, and the sum and difference tones that
/// bow makes between notes.
///
/// One quadratic on the mix gives a single sine a second harmonic of c A / 2
/// and two sines sum and difference tones of c A against each, which is 6 dB
/// above it. That ratio is what the instrument measured, and is what showed
/// the bow is on the mix.
void testPdSumming() {
  section("PD summing");

  constexpr double sr = 48000.0;
  constexpr double kTwoPi = 6.283185307179586;
  constexpr int kStart = 24000;
  constexpr int kLength = 72000;

  const auto render = [sr, kLength](Character c,
                                    std::initializer_list<int> notes,
                                    float volume) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(4);

    auto p = makeFlatParams(0.0f);
    p.osc[0].volume = volume;
    p.osc[0].tuneBlend = 1.0f;
    p.osc[0].decay = 8.0f;
    p.global.character = c;
    p.global.busDrive = (float)BusDrive::amountFor(c);

    for (int note : notes)
      engine.noteOn(note, 1.0f, p);

    std::vector<float> l((size_t)kLength), r((size_t)kLength);
    engine.render(l.data(), r.data(), kLength, p);
    return l;
  };

  const auto levelAt = [kTwoPi, sr, kStart,
                        kLength](const std::vector<float> &x, double hz) {
    std::complex<double> sum{};
    double norm = 0.0;

    for (int n = kStart; n < kLength; ++n) {
      const double t = (double)(n - kStart) / (double)(kLength - kStart);
      const double w =
          0.42 - 0.5 * std::cos(kTwoPi * t) + 0.08 * std::cos(2.0 * kTwoPi * t);
      sum += w * (double)x[(size_t)n] *
             std::polar(1.0, -kTwoPi * hz * (double)n / sr);
      norm += w;
    }

    return 20.0 * std::log10(std::max(1.0e-12, 2.0 * std::abs(sum) / norm));
  };

  const double a4 = 440.0;
  const double e5 = 440.0 * std::exp2(7.0 / 12.0);
  const double second = kPdSummingH2Db + kPdByEar.harmonicsDb;

  // One partial at full fader: the second harmonic it was measured with.
  {
    const auto x = render(Character::Pd, {69}, 1.0f);
    const double got = levelAt(x, 2.0 * a4) - levelAt(x, a4);

    std::printf("  one partial at full fader: second harmonic %.1f dB, "
                "expected %.1f\n",
                got, second);

    check(std::abs(got - second) < 0.3,
          "one partial at full fader gets the measured second harmonic");

    // Half the fader, half the bow: 6 dB less.
    const auto half = render(Character::Pd, {69}, 0.5f);
    const double quieter = levelAt(half, 2.0 * a4) - levelAt(half, a4);

    check(std::abs(quieter - (second - 6.02)) < 0.3,
          "and 6 dB less at half the fader (" + std::to_string(quieter) +
              " dB)");
  }

  // Two notes: sum and difference tones 6 dB above that, as measured.
  {
    const auto x = render(Character::Pd, {69, 76}, 1.0f);
    const double note = levelAt(x, a4);
    const double sum = levelAt(x, a4 + e5) - note;
    const double difference = levelAt(x, e5 - a4) - note;

    std::printf("  A4 and E5: sum tone %.1f dB and difference tone %.1f dB, "
                "expected %.1f\n",
                sum, difference, second + 6.02);

    check(std::abs(sum - (second + 6.02)) < 0.5 &&
              std::abs(difference - (second + 6.02)) < 0.5,
          "two notes make sum and difference tones 6 dB above the second "
          "harmonic, as the instrument does");
  }

  // FM's mix measured clean, so its sum and difference tones are at zero.
  // The bound is -100 dB,
  // because its own noise comes to about -101 in this window.
  {
    const auto x = render(Character::Fm, {69, 76}, 1.0f);

    check(levelAt(x, a4 + e5) - levelAt(x, a4) < -80.0,
          "and FM makes no sum tone");
  }
}

/// The 6581: a sine run through the chip's measured converter and the bow
/// after it, as a table of 32 harmonics, with the chip's fixed hiss.
void testSid6581() {
  section("6581");

  const auto tablesHeld = CharacterTables::shared();
  const auto &tables = *tablesHeld;

  const auto db = [](const Harmonic &h) {
    return 20.0 * std::log10(std::max(
                      1.0e-12, std::hypot((double)h.sine, (double)h.cosine)));
  };

  // ---- the converter, as measured ------------------------------------------
  //
  // Every bit worth less than twice the one below, which is what makes the
  // output fall back where many bits change at once.
  bool short_ = true;

  for (size_t b = 1; b < kSidBitWeights.size() - 2; ++b)
    short_ &= kSidBitWeights[b] < 2.0 * kSidBitWeights[b - 1];

  check(short_, "every bit up to the tenth is worth less than twice the one "
                "below it");

  const auto levelOf = [](int code) {
    double sum = 0.0;
    for (int b = 0; b < 12; ++b)
      sum += ((code >> b) & 1) * kSidBitWeights[(size_t)b];
    return sum;
  };

  const double step = 1.0 / 4095.0;
  const double middle = (levelOf(2048) - levelOf(2047)) / step;

  check(middle < -50.0, "and the output falls back by " +
                            std::to_string(-middle) +
                            " average steps from code 2047 to 2048");

  // ---- the table -----------------------------------------------------------
  check(harmonicsFor(Character::Sid) == 32 &&
            driveCountFor(Character::Sid) == 1,
        "the 6581 carries 32 harmonics at one drive");

  // The table carries the part of the bow inside each voice, and the bus the
  // part on the mix. Together they give a full partial the whole of it.
  const auto &h = tables.harmonics(Character::Sid);
  const double inVoice =
      20.0 * std::log10((kSidQuadratic - kSidMixQuadratic) / 2.0);
  const double second = 20.0 * std::log10(kSidQuadratic / 2.0);

  check(std::abs(db(h[1]) - inVoice) < 0.3,
        "its table's second harmonic is the bow inside each voice (" +
            std::to_string(db(h[1])) + " dB against " +
            std::to_string(inVoice) + ")");

  check(db(h[2]) > -45.0 && db(h[2]) < -40.0,
        "its third is the converter's (" + std::to_string(db(h[2])) + " dB)");

  bool tail = true;

  for (int n = 11; n <= 31; n += 2)
    tail &= db(h[(size_t)(n - 1)]) > -66.0 && db(h[(size_t)(n - 1)]) < -52.0;

  check(tail, "and its odd harmonics stay between -66 and -52 dB from the "
              "11th to the 31st");

  // Every band stops where it says, so on a high partial the tail drops out.
  // A tail kept past Nyquist would fold back down.
  {
    const auto harmonicDb = [](const Wave &w, int n) {
      double re = 0.0, im = 0.0;
      for (int i = 0; i < Wave::kSize; ++i) {
        const double turns = (double)i / (double)Wave::kSize;
        const double v = (double)w.at(turns);
        re += v * std::cos(6.283185307179586 * (double)n * turns);
        im += v * std::sin(6.283185307179586 * (double)n * turns);
      }
      return 20.0 * std::log10(std::max(1.0e-12, 2.0 * std::hypot(re, im) /
                                                     (double)Wave::kSize));
    };

    bool stops = true;

    for (int highest = 2; highest < 32; ++highest) {
      const auto &w = tables.table(Character::Sid, 100.0, highest);
      stops &= harmonicDb(w, highest + 1) < -100.0;
    }

    check(stops, "every band of the 6581 stops at its own harmonic");
  }

  // ---- through the engine --------------------------------------------------
  constexpr double sr = 48000.0;
  constexpr double kTwoPi = 6.283185307179586;
  constexpr int kStart = 24000;
  constexpr int kWindow = 48000;
  constexpr int kLength = kStart + kWindow;

  // One partial at full fader, with the 6581's bus, which is how the
  // instrument plays it: the table's half of the bow and the bus's together.
  const auto renderNotes = [sr, kLength](std::initializer_list<int> notes,
                                         bool bus) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(2);

    auto p = makeFlatParams(0.0f);
    p.osc[0].volume = 1.0f;
    p.osc[0].tuneBlend = 1.0f;
    p.osc[0].decay = 8.0f;
    p.global.character = Character::Sid;
    p.global.busDrive = bus ? (float)BusDrive::amountFor(Character::Sid) : 0.0f;

    for (int note : notes)
      engine.noteOn(note, 1.0f, p);

    std::vector<float> out((size_t)kLength), right((size_t)kLength);
    engine.render(out.data(), right.data(), kLength, p);
    return out;
  };

  const auto l = renderNotes({69}, true);

  // A4 is a whole number of cycles in the window, so every bin is exact.
  const auto bin = [&l, kTwoPi, kStart, kWindow](int k) {
    std::complex<double> c{};
    const auto stepBy = std::polar(1.0, -kTwoPi * (double)k / (double)kWindow);
    std::complex<double> turn{1.0, 0.0};

    for (int t = 0; t < kWindow; ++t) {
      c += (double)l[(size_t)(kStart + t)] * turn;
      turn *= stepBy;
    }

    return c;
  };

  const double carrier = std::norm(bin(440));
  const double rendered2 = 10.0 * std::log10(std::norm(bin(880)) / carrier);
  const double rendered23 =
      10.0 * std::log10(std::norm(bin(23 * 440)) / carrier);

  std::printf("  A4 on the 6581: second harmonic %.1f dB, 23rd %.1f dB\n",
              rendered2, rendered23);

  check(std::abs(rendered2 - second) < 0.5 && rendered23 > -66.0,
        "a rendered note has the whole bow's second harmonic and the "
        "converter's high odd ones");

  // Two notes: sum and difference tones from the part of the bow on the mix,
  // a times one partial's swing against each note. A4 and E5, read at their
  // exact frequencies.
  {
    const auto pair = renderNotes({69, 76}, true);
    const double a4 = 440.0, e5 = 440.0 * std::exp2(7.0 / 12.0);

    const auto levelAt = [&pair, kTwoPi, sr, kStart, kLength](double hz) {
      std::complex<double> sum{};
      double norm = 0.0;

      for (int n = kStart; n < kLength; ++n) {
        const double t = (double)(n - kStart) / (double)(kLength - kStart);
        const double w = 0.42 - 0.5 * std::cos(kTwoPi * t) +
                         0.08 * std::cos(2.0 * kTwoPi * t);
        sum += w * (double)pair[(size_t)n] *
               std::polar(1.0, -kTwoPi * hz * (double)n / sr);
        norm += w;
      }

      return 20.0 * std::log10(2.0 * std::abs(sum) / norm);
    };

    const double note = levelAt(a4);
    const double sumTone = levelAt(a4 + e5) - note;
    const double want = 20.0 * std::log10(kSidMixQuadratic);

    std::printf("  A4 and E5 on the 6581: sum tone %.1f dB, expected %.1f\n",
                sumTone, want);

    check(std::abs(sumTone - want) < 0.5,
          "two notes make the sum tone the part of the bow on the mix gives");
  }

  // The noise per hertz against the fundamental, in a band below the split
  // and one above it, worked out from the split's own filter. Read with the
  // bus off: the noise is the chip's as it comes out of the voices, and the
  // bus's half-band filters take a decibel or two off the top of everything.
  const auto quiet = renderNotes({69}, false);
  const auto quietBin = [&quiet, kTwoPi, kStart, kWindow](int k) {
    std::complex<double> c{};
    const auto stepBy = std::polar(1.0, -kTwoPi * (double)k / (double)kWindow);
    std::complex<double> turn{1.0, 0.0};

    for (int t = 0; t < kWindow; ++t) {
      c += (double)quiet[(size_t)(kStart + t)] * turn;
      turn *= stepBy;
    }

    return c;
  };
  const double quietCarrier = std::norm(quietBin(440));
  const double a = 1.0 - std::exp(-kTwoPi * kHissSplitHz / sr);
  const double low = std::pow(10.0, kSidNoiseLowDbPerHz / 10.0);
  const double high = std::pow(10.0, kSidNoiseHighDbPerHz / 10.0);

  for (const auto &[from, to] :
       {std::pair{1000, 3000}, std::pair{15000, 19000}}) {
    double measured = 0.0, expected = 0.0;
    int bins = 0;

    for (int k = from; k < to; k += 3) {
      if (k % 440 == 0)
        continue;

      measured += std::norm(quietBin(k));

      const auto z = std::polar(1.0, -kTwoPi * (double)k / sr);
      const auto onePole = a / (1.0 - (1.0 - a) * z);
      const auto lowPass = onePole * onePole;
      expected += std::norm(std::sqrt(low) * lowPass +
                            std::sqrt(high) * (1.0 - lowPass));
      ++bins;
    }

    const double got = 10.0 * std::log10(measured / (double)bins * kWindow /
                                         (sr * quietCarrier));
    const double want = 10.0 * std::log10(expected / (double)bins);

    std::printf("  noise from %d to %d Hz: %.1f dB per hertz, expected %.1f\n",
                from, to, got, want);

    check(std::abs(got - want) < 0.5, "the 6581's noise from " +
                                          std::to_string(from) +
                                          " Hz is the measured level");
  }
}

/// Each character's rack of thirty-two units is spread within its tolerance,
/// starts with one unit exactly on spec, and comes out at the pitch and level
/// the rack says through the engine.
void testUnitSpread() {
  section("Unit tolerance");

  const auto &spread = UnitSpread::instance();

  const auto dbOf = [](float gain) {
    return 20.0 * std::log10(std::max(1.0e-9, (double)gain));
  };

  // Pure is a plain sine with one exact unit for every channel, and every
  // Pure patch plays exactly as it did.
  {
    bool flat = true;

    for (int i = 0; i < kNumHarmonics; ++i) {
      const auto &rack = spread.rack(Character::Pure);

      flat &= rack.cents[(size_t)i] == 0.0f && rack.gain[(size_t)i] == 1.0f;
    }

    check(flat, "a rack of Pure oscillators has no spread in it at all");
  }

  for (int c = 1; c < (int)Character::NumCharacters; ++c) {
    const auto which = (Character)c;
    const auto &rack = spread.rack(which);
    const auto tolerance = unitToleranceFor(which);
    const std::string name = characterName(which);

    // The first unit is exactly on spec, so a note lands on the key that asked
    // for it and a patch keeps its level when the character changes.
    check(rack.cents[0] == 0.0f && rack.gain[0] == 1.0f,
          name + " leaves the unit the rest were tuned against alone");

    double widestCents = 0.0, widestDb = 0.0, meanCents = 0.0;

    for (int i = 1; i < kNumHarmonics; ++i) {
      widestCents =
          std::max(widestCents, std::abs((double)rack.cents[(size_t)i]));
      widestDb = std::max(widestDb, std::abs(dbOf(rack.gain[(size_t)i])));
      meanCents += std::abs((double)rack.cents[(size_t)i]);
    }

    meanCents /= (double)(kNumHarmonics - 1);

    std::printf("  %-9s %.2f ct and %.2f dB at the widest, %.2f ct on "
                "average\n",
                name.c_str(), widestCents, widestDb, meanCents);

    check(widestCents <= (double)tolerance.cents + 1.0e-4 &&
              widestDb <= (double)tolerance.decibels + 1.0e-4,
          name + " holds to the tolerance it claims");

    // A spread across the tolerance. Uniform over the tolerance puts the mean
    // at half of it, so these bounds are wide enough for a draw and narrow
    // enough to catch one that collapsed. A zero tolerance has to give units
    // exactly on spec.
    if (tolerance.cents > 0.0f) {
      check(widestCents > 0.7 * (double)tolerance.cents,
            name + " uses the range it is given");

      check(meanCents > 0.25 * (double)tolerance.cents &&
                meanCents < 0.75 * (double)tolerance.cents,
            name + " is spread across it rather than sitting at the ends");
    } else {
      check(widestCents < 1.0e-9, name + " holds every unit in tune");
    }

    if (tolerance.decibels > 0.0f)
      check(widestDb > 0.7 * (double)tolerance.decibels,
            name + " uses the level range it is given");
    else
      check(widestDb < 1.0e-9, name + " holds every unit at one level");
  }

  // Two characters are two racks. A character that reused the same draw would
  // sound like the same detuning wearing a different waveform.
  {
    int same = 0;

    for (int i = 0; i < kNumHarmonics; ++i)
      same += spread.rack(Character::Valve).cents[(size_t)i] ==
                      spread.rack(Character::Rail).cents[(size_t)i]
                  ? 1
                  : 0;

    check(same <= 1, "two characters are two different racks");
  }

  // ---- and now through the engine ------------------------------------------
  constexpr double sr = 48000.0;
  constexpr int N = 24000;

  /// Where a rendered partial came out, in cents from where it was asked for,
  /// by how far its phase slipped against a reference at the nominal frequency
  /// over a known distance. That resolves a fraction of a cent on half a
  /// second, where counting zero crossings resolves about two.
  const auto centsOff = [sr](const std::vector<float> &x, double nominalHz) {
    constexpr double kTwoPi = 6.283185307179586;
    constexpr size_t window = 4096;

    // Close enough that every offset this wide stays inside one turn between
    // the two: half a turn over this gap is 11.7 Hz, and the widest tolerance
    // here is under 4 Hz at the pitches it is measured at.
    constexpr size_t gap = 2048;
    constexpr size_t first = 4800; // after the attack

    const double w = kTwoPi * nominalHz / sr;

    const auto phaseAt = [&](size_t from) {
      double re = 0.0, im = 0.0;

      for (size_t n = 0; n < window; ++n) {
        const double win =
            0.5 * (1.0 - std::cos(kTwoPi * (double)n / (double)window));
        const double t = (double)(from + n);

        re += win * (double)x[from + n] * std::cos(w * t);
        im -= win * (double)x[from + n] * std::sin(w * t);
      }

      return std::atan2(im, re);
    };

    double slipped = phaseAt(first + gap) - phaseAt(first);

    while (slipped > 3.141592653589793)
      slipped -= kTwoPi;
    while (slipped < -3.141592653589793)
      slipped += kTwoPi;

    const double hz = slipped * sr / (kTwoPi * (double)gap);

    return 1200.0 * std::log2((nominalHz + hz) / nominalHz);
  };

  // One partial of one note, everything else silent, so what comes out is one
  // unit of the rack alone.
  const auto renderUnit = [sr, N](Character c, int partial) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(1);

    auto p = makeFlatParams(0.0f);
    p.osc[(size_t)partial].volume = 0.5f;
    p.osc[(size_t)partial].tuneBlend = 1.0f; // exact multiples to measure from
    p.osc[(size_t)partial].decay = 8.0f;
    p.global.character = c;

    std::vector<float> l((size_t)N), r((size_t)N);
    engine.noteOn(45, 1.0f, p); // A2, so a few cents is a few hertz at worst
    engine.render(l.data(), r.data(), N, p);

    return l;
  };

  const auto &valve = spread.rack(Character::Valve);

  for (int partial : {0, 3, 8, 19, 31}) {
    const double nominal = 110.0 * (double)(partial + 1);
    const double wanted = (double)valve.cents[(size_t)partial];

    const auto pure = renderUnit(Character::Pure, partial);
    const auto shifted = renderUnit(Character::Valve, partial);

    const double measured = centsOff(shifted, nominal);

    check(std::abs(centsOff(pure, nominal)) < 0.05,
          "partial " + std::to_string(partial + 1) +
              " is exactly where it was asked for when no circuit is chosen (" +
              std::to_string(centsOff(pure, nominal)) + " ct)");

    check(std::abs(measured - wanted) < 0.2,
          "and is out by its own unit's " + std::to_string(wanted) +
              " ct under Valve (measured " + std::to_string(measured) + ")");

    // At the frequency it actually came out at.
    const double level =
        binMagnitude(shifted, nominal * std::exp2(wanted / 1200.0), sr);
    const double reference = binMagnitude(pure, nominal, sr);

    check(std::abs(20.0 * std::log10(level / reference) -
                   dbOf(valve.gain[(size_t)partial])) < 0.05,
          "and comes out at its own unit's " +
              std::to_string(dbOf(valve.gain[(size_t)partial])) + " dB");
  }
}

// -----------------------------------------------------------------------------
// 4. A rendered note must be finite, audible and correctly tuned.
// -----------------------------------------------------------------------------
void testRenderedSpectrum() {
  section("Rendered spectrum");

  constexpr double sr = 48000.0;
  constexpr int N = 24000;

  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;
  engine.prepare(sr);
  engine.setPolyphony(8);

  auto p = makeFlatParams(0.02f);
  for (auto &o : p.osc)
    o.tuneBlend =
        1.0f; // pure just intonation: partial n sits exactly at n * f0

  engine.noteOn(57, 1.0f, p); // A3 = 220 Hz
  std::vector<float> l((size_t)N), r((size_t)N);
  engine.render(l.data(), r.data(), N, p);

  bool finite = true;
  float peak = 0.0f;
  for (int n = 0; n < N; ++n) {
    finite &= std::isfinite(l[(size_t)n]) && std::isfinite(r[(size_t)n]);
    peak = std::max(peak, std::abs(l[(size_t)n]));
  }

  check(finite, "output is finite");
  check(peak > 0.05f, "output is audible (peak " + std::to_string(peak) + ")");

  const double f0 = 220.0;
  const double m1 = binMagnitude(l, f0, sr);

  // Every partial up to the Nyquist guard should be present at a comparable
  // level.
  for (int n = 1; n <= 16; ++n) {
    const double m = binMagnitude(l, f0 * n, sr);
    check(m > 0.3 * m1, "partial " + std::to_string(n) + " present (" +
                            std::to_string(m / m1) + " of f0)");
  }

  // ...and only a negligible level should sit between them.
  const double between = binMagnitude(l, f0 * 3.5, sr);
  check(between < 0.01 * m1, "no energy between partials");
}

// -----------------------------------------------------------------------------
// 5. Aliasing: partials pushed past Nyquist must stay out of the band.
// -----------------------------------------------------------------------------
void testAliasing() {
  section("Nyquist guard / aliasing");

  check(nyquistGain(1000.0, 44100.0) == 1.0f, "low partial passes");
  check(nyquistGain(22000.0, 44100.0) == 0.0f,
        "partial above Nyquist silenced");
  check(nyquistGain(44100.0 * 0.455, 44100.0) > 0.0f &&
            nyquistGain(44100.0 * 0.455, 44100.0) < 1.0f,
        "fade region is gradual");

  constexpr double sr = 44100.0;
  constexpr int N = 22050;

  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;
  engine.prepare(sr);

  auto p = makeFlatParams(0.02f);
  for (auto &o : p.osc)
    o.tuneBlend = 1.0f;

  engine.noteOn(96, 1.0f,
                p); // C7 = 2093 Hz, so the 32nd partial wants to sit at 67 kHz
  std::vector<float> l((size_t)N), r((size_t)N);
  engine.render(l.data(), r.data(), N, p);

  const double f0 = 440.0 * std::exp2((96 - 69) / 12.0);
  const double m1 = binMagnitude(l, f0, sr);

  double worstAlias = 0.0;
  int worstN = 0;

  for (int n = 11; n <= 32; ++n) {
    // Where partial n would fold back to if it were sounding.
    double f = f0 * n;
    while (f > sr * 0.5)
      f = std::abs(sr - std::fmod(f, sr));

    if (f < 20.0)
      continue;

    const double m = binMagnitude(l, f, sr);
    if (m > worstAlias) {
      worstAlias = m;
      worstN = n;
    }
  }

  const double dB = 20.0 * std::log10(worstAlias / m1);
  std::printf("  worst alias image: partial %d at %.1f dB relative to f0\n",
              worstN, dB);
  check(dB < -70.0, "alias images below -70 dB");
}

// -----------------------------------------------------------------------------
// 6. Envelopes, mute and solo.
// -----------------------------------------------------------------------------
void testEnvelopeAndMuteSolo() {
  section("Envelope, mute, solo");

  Envelope env;
  env.setSampleRate(1000.0);
  env.configure(0.0f, 0.1f, 0.1f, 0.5f, 0.0f, 0.0f, 0.1f);
  env.noteOn(true);

  for (int i = 0; i < 100; ++i)
    env.tick();

  check(std::abs(env.getLevel() - 1.0f) < 1.0e-3f, "attack reaches full level");

  for (int i = 0; i < 200; ++i)
    env.tick();

  // "Decay time" means 99% of the distance covered, so two decay times in the
  // level is close to sustain but still short of latched.
  check(std::abs(env.getLevel() - 0.5f) < 1.0e-2f, "decays to sustain");

  for (int i = 0; i < 300; ++i)
    env.tick();

  check(env.getStage() == Envelope::Stage::Sustain, "settles in sustain");

  env.noteOff();
  for (int i = 0; i < 500; ++i)
    env.tick();

  check(!env.isActive(), "release completes and voice frees");

  // A zero-sustain envelope must free itself before any note-off.
  Envelope perc;
  perc.setSampleRate(1000.0);
  perc.configure(0.0f, 0.001f, 0.05f, 0.0f, 0.0f, 0.0f, 0.1f);
  perc.noteOn(true);
  for (int i = 0; i < 1000; ++i)
    perc.tick();

  check(!perc.isActive(), "zero-sustain envelope frees itself");

  // --- delay before the attack ----------------------------------------------
  {
    Envelope d;
    d.setSampleRate(1000.0);
    d.configure(0.2f, 0.05f, 0.1f, 1.0f, 0.0f, 0.0f, 0.1f); // 200 ms delay
    d.noteOn(true);

    check(d.isActive(), "a delayed envelope counts as active straight away");

    for (int i = 0; i < 190; ++i)
      d.tick();
    check(d.getLevel() < 1.0e-6f, "nothing sounds during the delay");
    check(d.getStage() == Envelope::Stage::Delay, "still waiting");

    for (int i = 0; i < 20; ++i)
      d.tick();
    check(d.getStage() != Envelope::Stage::Delay, "the delay ends on time");
    check(d.getLevel() > 0.0f, "the attack starts once the delay is up");

    for (int i = 0; i < 200; ++i)
      d.tick();
    check(std::abs(d.getLevel() - 1.0f) < 1.0e-3f, "it still reaches full");

    // Letting go before the delay elapses has to cancel the note outright.
    Envelope cancelled;
    cancelled.setSampleRate(1000.0);
    cancelled.configure(0.5f, 0.05f, 0.1f, 1.0f, 0.0f, 0.0f, 0.1f);
    cancelled.noteOn(true);
    for (int i = 0; i < 50; ++i)
      cancelled.tick();
    cancelled.noteOff();
    for (int i = 0; i < 50; ++i)
      cancelled.tick();

    check(!cancelled.isActive(),
          "releasing during the delay cancels the note without a burst");

    // Retiming the knob must leave a note already waiting as it is.
    Envelope latched;
    latched.setSampleRate(1000.0);
    latched.configure(0.2f, 0.05f, 0.1f, 1.0f, 0.0f, 0.0f, 0.1f);
    latched.noteOn(true);
    latched.configure(2.0f, 0.05f, 0.1f, 1.0f, 0.0f, 0.0f,
                      0.1f); // moved mid-note
    for (int i = 0; i < 260; ++i)
      latched.tick();

    check(latched.getLevel() > 0.0f,
          "the delay is latched at note-on, not re-read while waiting");
  }

  // --- mute / solo ----------------------------------------------------------
  constexpr double sr = 48000.0;
  constexpr int N = 4800;

  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;
  engine.prepare(sr);

  auto p = makeFlatParams(0.05f);
  for (auto &o : p.osc)
    o.tuneBlend = 1.0f;

  // Only partial 3 audible, as if it were soloed.
  for (int i = 0; i < kNumHarmonics; ++i)
    p.osc[(size_t)i].audible = (i == 2);

  engine.noteOn(57, 1.0f, p);
  std::vector<float> l((size_t)N), r((size_t)N);
  engine.render(l.data(), r.data(), N, p);

  const double f0 = 220.0;
  check(binMagnitude(l, f0 * 3.0, sr) > 0.005, "soloed partial sounds");
  check(binMagnitude(l, f0 * 1.0, sr) < 1.0e-4, "fundamental silenced by solo");
  check(binMagnitude(l, f0 * 5.0, sr) < 1.0e-4,
        "other partials silenced by solo");
}

// -----------------------------------------------------------------------------
// 7. Muting mid-note must ramp.
// -----------------------------------------------------------------------------
void testNoClickOnMute() {
  section("Click-free parameter changes");

  constexpr double sr = 48000.0;
  constexpr int N = 2048;

  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;
  engine.prepare(sr);

  auto p = makeFlatParams(0.03f);
  engine.noteOn(45, 1.0f,
                p); // A2, low enough that a legitimate slope stays small

  std::vector<float> a((size_t)N), b((size_t)N);
  engine.render(a.data(), b.data(), N, p); // settle
  engine.render(a.data(), b.data(), N, p);

  float steadyDelta = 0.0f;
  for (int n = 1; n < N; ++n)
    steadyDelta =
        std::max(steadyDelta, std::abs(a[(size_t)n] - a[(size_t)n - 1]));

  for (auto &o : p.osc)
    o.audible = false; // hard mute of all 32 strips at once

  std::vector<float> c((size_t)N), d((size_t)N);
  engine.render(c.data(), d.data(), N, p);

  float muteDelta = 0.0f;
  for (int n = 1; n < N; ++n)
    muteDelta = std::max(muteDelta, std::abs(c[(size_t)n] - c[(size_t)n - 1]));

  std::printf("  steady max delta %.5f, mute max delta %.5f\n", steadyDelta,
              muteDelta);
  check(muteDelta <= steadyDelta * 1.5f + 1.0e-4f,
        "muting does not introduce a step discontinuity");

  float tail = 0.0f;
  for (int n = N - 64; n < N; ++n)
    tail = std::max(tail, std::abs(c[(size_t)n]));

  check(tail < 1.0e-6f, "fully muted output reaches silence");
}

// -----------------------------------------------------------------------------
// 8. Voice allocation and stealing.
// -----------------------------------------------------------------------------
/// Legato: one voice, and the envelope carries on while a key is still down. A
/// second key moves the pitch and the attack carries on, letting a key go
/// while another is held falls back to that one, and only the last key coming
/// up releases the note.
void testLegato() {
  section("Legato");

  constexpr double sr = 48000.0;

  auto p = makeFlatParams(0.0f);
  p.osc[0].volume = 0.6f;
  p.osc[0].attack = 0.25f; // long enough that a restart is unmistakable
  p.osc[0].decay = 8.0f;
  p.osc[0].sustain = 1.0f;
  p.osc[0].release = 4.0f;
  p.osc[0].velAmount = 0.0f;
  p.global.masterGain = 1.0f;
  p.global.safetyClip = false;

  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;
  engine.prepare(sr);
  engine.setPolyphony(1);
  engine.setLegato(true);

  std::vector<float> l, r;
  const auto render = [&](double seconds) {
    const auto n = (size_t)(seconds * sr);
    l.assign(n, 0.0f);
    r.assign(n, 0.0f);
    engine.render(l.data(), r.data(), (int)n, p);
  };

  const auto peak = [&]() {
    double m = 0.0;
    for (auto x : l)
      m = std::max(m, std::abs((double)x));
    return m;
  };

  // ---- the attack carries on -----------------------------------------------
  engine.noteOn(60, 1.0f, p);
  render(0.5); // well past the attack

  const auto sustained = peak();
  check(sustained > 0.05,
        "a held note reaches its sustain (" + std::to_string(sustained) + ")");

  engine.noteOn(64, 1.0f, p); // second key, first still down
  render(0.02);

  const auto afterSecond = peak();

  std::printf("  sustained %.3f, just after the second key %.3f\n", sustained,
              afterSecond);

  // A restart would put the level back at the bottom of a quarter-second
  // attack, so anything near the sustain says the envelope carried on.
  check(afterSecond > 0.7 * sustained,
        "and a second key does not start the attack again (" +
            std::to_string(afterSecond / sustained) + " of it)");

  check(engine.getActiveVoiceCount() == 1,
        "with one voice doing both (" +
            std::to_string(engine.getActiveVoiceCount()) + ")");

  // ---- releasing the newer key falls back to the one still held ------------
  //
  // Measured as a pitch, since a four second release has barely moved the
  // level after twenty milliseconds and the pitch says plainly which key is
  // sounding.
  const auto hz = [sr](const std::vector<float> &x) {
    int crossings = 0;
    size_t first = 0, last = 0;

    for (size_t n = 1; n < x.size(); ++n)
      if (x[n - 1] <= 0.0f && x[n] > 0.0f) {
        if (crossings == 0)
          first = n;

        last = n;
        ++crossings;
      }

    if (crossings < 2)
      return 0.0;

    return (double)(crossings - 1) * sr / (double)(last - first);
  };

  render(0.2);
  const auto onSecond = hz(l);

  engine.noteOff(64);
  render(0.2);

  const auto onFallback = hz(l);

  std::printf("  second key at %.1f Hz, after letting it go %.1f Hz\n",
              onSecond, onFallback);

  check(std::abs(onSecond - 329.63) < 4.0,
        "the second key is the one sounding (" + std::to_string(onSecond) +
            " Hz)");
  check(std::abs(onFallback - 261.63) < 4.0,
        "and letting it go falls back to the key still held (" +
            std::to_string(onFallback) + " Hz)");

  check(engine.getActiveVoiceCount() == 1,
        "letting the second key go does not end the note");

  // Long enough that a release would be unmistakable.
  render(1.5);

  const auto afterFallback = peak();
  check(afterFallback > 0.7 * sustained,
        "and the note is still held rather than releasing (" +
            std::to_string(afterFallback / sustained) + " of the sustain)");

  // ---- and the last key up does end it -------------------------------------
  engine.noteOff(60);
  render(3.0);
  render(3.0);

  const auto afterAll = peak();
  std::printf("  after the last key came up: %.4f\n", afterAll);

  check(afterAll < 0.25 * sustained, "the last key coming up releases it (" +
                                         std::to_string(afterAll / sustained) +
                                         " of the sustain)");

  // ---- and it is monophonic ------------------------------------------------
  const auto monoOwner = std::make_unique<SynthEngine>();
  auto &mono = *monoOwner;
  mono.prepare(sr);
  mono.setPolyphony(1);
  mono.setLegato(true);

  for (int note : {60, 64, 67})
    mono.noteOn(note, 1.0f, p);

  std::vector<float> ml((size_t)(0.05 * sr)), mr((size_t)(0.05 * sr));
  mono.render(ml.data(), mr.data(), (int)ml.size(), p);

  check(mono.getActiveVoiceCount() == 1,
        "three keys at once are still one voice (" +
            std::to_string(mono.getActiveVoiceCount()) + ")");

  // ---- switched off, the same keys behave as they always did ---------------
  const auto polyOwner = std::make_unique<SynthEngine>();
  auto &poly = *polyOwner;
  poly.prepare(sr);
  poly.setPolyphony(8);
  poly.setLegato(false);

  for (int note : {60, 64, 67})
    poly.noteOn(note, 1.0f, p);

  poly.render(ml.data(), mr.data(), (int)ml.size(), p);

  check(poly.getActiveVoiceCount() == 3,
        "and with legato off they are three again (" +
            std::to_string(poly.getActiveVoiceCount()) + ")");

  // ---- keys forgotten by a panic or a change of mode -----------------------
  //
  // A key that was down when the sound was stopped, or when legato was
  // switched off, must stay forgotten. If it came back as held, letting go of
  // the next key would move the note to it and keep the note going.
  //
  // A short release, so a note that ends is gone well inside the wait.
  auto quick = p;
  quick.osc[0].release = 0.1f;

  const auto endsAfter = [&](const std::function<void(SynthEngine &)> &between,
                             const std::string &what) {
    const auto owner = std::make_unique<SynthEngine>();
    auto &e = *owner;
    e.prepare(sr);
    e.setPolyphony(1);
    e.setLegato(true);

    std::vector<float> bl((size_t)(0.05 * sr)), br((size_t)(0.05 * sr));
    const auto run = [&](double seconds) {
      for (int done = 0; done < (int)(seconds * sr); done += (int)bl.size())
        e.render(bl.data(), br.data(), (int)bl.size(), quick);
    };

    e.noteOn(60, 1.0f, quick);
    e.noteOn(62, 1.0f, quick);
    run(0.1);

    between(e);

    e.noteOn(64, 1.0f, quick);
    run(0.1);
    e.noteOff(64);
    run(2.0);

    check(e.getActiveVoiceCount() == 0,
          "after " + what + ", letting go of the next key ends the note (" +
              std::to_string(e.getActiveVoiceCount()) + " still sounding)");
  };

  endsAfter([](SynthEngine &e) { e.allSoundOff(); }, "all sound off");
  endsAfter([](SynthEngine &e) { e.allNotesOff(); }, "all notes off");
  endsAfter([](SynthEngine &e) { e.reset(); }, "a reset");
  endsAfter(
      [](SynthEngine &e) {
        e.setLegato(false);
        e.noteOff(60);
        e.noteOff(62);
        e.setLegato(true);
      },
      "the keys came up with legato off");
}

/// Glide: each partial travels to a new note's pitch over its own channel's
/// time, from wherever the note before it was, under the two triggers and the
/// two readings of the time. Pitch is read from single partials, so what is
/// measured is one channel's journey on its own.
void testGlide() {
  section("Glide");

  constexpr double sr = 48000.0;

  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;

  std::vector<float> l, r;

  // Renders on from where the last call stopped, so a phrase can be played a
  // piece at a time and measured between the pieces.
  const auto render = [&](SynthParams &p, double seconds) {
    const auto n = (size_t)(seconds * sr);
    l.assign(n, 0.0f);
    r.assign(n, 0.0f);
    engine.render(l.data(), r.data(), (int)n, p);
  };

  // Pitch from interpolated rising zero crossings over part of the last render,
  // which resolves a fraction of a hertz in a few cycles. A window measuring a
  // note's first moments starts 10 ms in, past the output stage's 2 ms
  // lookahead and the 4 ms fade of a stolen voice.
  const auto hz = [&](double t0, double t1) {
    const auto a = (size_t)(t0 * sr), b = std::min(l.size(), (size_t)(t1 * sr));
    double first = -1.0, last = -1.0;
    int crossings = 0;

    for (size_t i = std::max<size_t>(a, 1); i < b; ++i) {
      if (l[i - 1] < 0.0f && l[i] >= 0.0f) {
        const double at =
            (double)(i - 1) + (double)(-l[i - 1] / (l[i] - l[i - 1]));

        if (first < 0.0)
          first = at;
        last = at;
        ++crossings;
      }
    }

    return crossings < 2 ? 0.0 : (double)(crossings - 1) * sr / (last - first);
  };

  const auto midiHz = [](double note) {
    return 440.0 * std::pow(2.0, (note - 69.0) / 12.0);
  };

  // How many semitones a measured pitch is off a note, to compare in the unit
  // a glide is defined in.
  const auto semisOff = [&](double measured, double note) {
    return measured > 0.0 ? 12.0 * std::log2(measured / midiHz(note)) : 99.0;
  };

  const auto base = [](int partial) {
    auto p = makeFlatParams(0.0f);
    p.osc[(size_t)partial].volume = 0.5f;
    p.osc[(size_t)partial].sustain = 1.0f;
    p.osc[(size_t)partial].release = 0.02f;
    return p;
  };

  const auto start = [&](int voices, bool legato) {
    engine.prepare(sr);
    engine.setPolyphony(voices);
    engine.setLegato(legato);
  };

  // ---- time: any interval takes the knob's time ----------------------------
  {
    auto p = base(0);
    p.osc[0].glideSeconds = 0.4f;
    p.global.glideMode = GlideMode::Time;

    start(1, true);
    engine.noteOn(48, 1.0f, p);
    render(p, 0.2);
    engine.noteOn(60, 1.0f, p); // held over the first, so a legato move
    render(p, 0.6);

    const auto atStart = semisOff(hz(0.0, 0.02), 48.0);
    const auto halfway = semisOff(hz(0.19, 0.21), 54.0);
    const auto arrived = semisOff(hz(0.45, 0.55), 60.0);

    std::printf("  an octave in 0.4 s: %+.2f st off C3 at the start, %+.2f off "
                "F#3 halfway, %+.2f off C4 after\n",
                atStart, halfway, arrived);

    check(std::abs(atStart) < 0.6, "a glide starts from the note before it");
    check(std::abs(halfway) < 0.35, "is halfway at half its time");
    check(std::abs(arrived) < 0.02, "and arrives at the end of it");
  }

  // ---- short render calls: the same time -----------------------------------
  //
  // The processor renders one stretch per MIDI event, so a dense MPE stream
  // hands the engine calls shorter than a control block. The glide takes as
  // long as in whole blocks.
  {
    auto p = base(0);
    p.osc[0].glideSeconds = 0.4f;
    p.global.glideMode = GlideMode::Time;

    start(1, true);
    engine.noteOn(48, 1.0f, p);
    render(p, 0.2);
    engine.noteOn(60, 1.0f, p);

    const auto n = (size_t)(0.6 * sr);
    l.assign(n, 0.0f);
    r.assign(n, 0.0f);

    for (size_t at = 0; at < n; at += 7) {
      const auto len = std::min<size_t>(7, n - at);
      engine.render(l.data() + at, r.data() + at, (int)len, p);
    }

    const auto halfway = semisOff(hz(0.19, 0.21), 54.0);
    const auto arrived = semisOff(hz(0.45, 0.55), 60.0);

    std::printf("  an octave in 0.4 s, 7 samples a call: %+.2f st off F#3 "
                "halfway, %+.2f off C4 after\n",
                halfway, arrived);

    check(std::abs(halfway) < 0.35,
          "rendered 7 samples at a time, a glide is still halfway at half "
          "its time");
    check(std::abs(arrived) < 0.02, "and arrives at the end of it");
  }

  // ---- rate: the time is per octave, so two octaves take twice it ----------
  {
    auto p = base(0);
    p.osc[0].glideSeconds = 0.3f;
    p.global.glideMode = GlideMode::Rate;

    start(1, true);
    engine.noteOn(36, 1.0f, p);
    render(p, 0.2);
    engine.noteOn(60, 1.0f, p);
    render(p, 0.8);

    const auto oneOctave = semisOff(hz(0.29, 0.31), 48.0);
    const auto arrived = semisOff(hz(0.65, 0.75), 60.0);

    std::printf("  0.3 s an octave over two: %+.2f st off C2+12 at 0.3 s, "
                "%+.2f off C4 at 0.7 s\n",
                oneOctave, arrived);

    check(std::abs(oneOctave) < 0.35,
          "under Rate one octave of two is covered in one knob's time");
    check(std::abs(arrived) < 0.02, "and both in two");
  }

  // ---- zero time, a jump ----------------------------------------------------
  {
    auto p = base(0);
    start(1, true);
    engine.noteOn(48, 1.0f, p);
    render(p, 0.2);
    engine.noteOn(60, 1.0f, p);
    render(p, 0.1);

    check(std::abs(semisOff(hz(0.01, 0.04), 60.0)) < 0.02,
          "a channel with no glide time lands on the note at once, as every "
          "patch did before glide existed");
  }

  // ---- the two triggers, after the first key is up -------------------------
  for (const auto trigger : {GlideTrigger::Always, GlideTrigger::Legato}) {
    auto p = base(0);
    p.osc[0].glideSeconds = 0.4f;
    p.global.glideMode = GlideMode::Time;
    p.global.glideTrigger = trigger;

    start(8, false);
    engine.noteOn(48, 1.0f, p);
    render(p, 0.2);
    engine.noteOff(48);
    render(p, 0.3); // long past the release, so it has ended
    engine.noteOn(60, 1.0f, p);
    render(p, 0.1);

    const auto off = semisOff(hz(0.01, 0.04), 60.0);
    const bool always = trigger == GlideTrigger::Always;

    check(always ? off < -3.0 : std::abs(off) < 0.02,
          always ? "Always glides from the last note even after its key is "
                   "up and its sound gone (" +
                       std::to_string(off) + " st)"
                 : "Legato starts a detached note at its own pitch (" +
                       std::to_string(off) + " st)");
  }

  // ---- legato, polyphonic: from the key still down -------------------------
  {
    auto p = base(0);
    p.osc[0].glideSeconds = 0.4f;
    p.global.glideMode = GlideMode::Time;
    p.global.glideTrigger = GlideTrigger::Legato;

    start(8, false);
    engine.noteOn(48, 1.0f, p);
    render(p, 0.2);

    // Joined: the second key goes down while the first is held, which is all
    // Legato asks. The first then lets go, and its 20 ms release leaves the new
    // voice to be heard alone.
    engine.noteOn(60, 1.0f, p);
    engine.noteOff(48);
    render(p, 0.1);

    const auto off = semisOff(hz(0.05, 0.07), 60.0);

    check(off < -6.0, "a joined phrase glides under Legato when polyphonic (" +
                          std::to_string(off) + " st below C4 at 60 ms)");
  }

  // ---- the pedal holds the sound, after the hand lets go -------------------
  {
    auto p = base(0);
    p.osc[0].glideSeconds = 0.4f;
    p.global.glideMode = GlideMode::Time;
    p.global.glideTrigger = GlideTrigger::Legato;

    start(1, false);
    engine.setSustainPedal(true);
    engine.noteOn(48, 1.0f, p);
    render(p, 0.2);
    engine.noteOff(48); // held by the pedal now
    render(p, 0.1);
    engine.noteOn(60, 1.0f, p);
    render(p, 0.1);

    check(std::abs(semisOff(hz(0.01, 0.04), 60.0)) < 0.02,
          "Legato does not glide from a note only the pedal is holding");
  }

  // ---- each channel its own time -------------------------------------------
  {
    // The second partial heard alone, with a glide time of zero, while the
    // first is given a long one that goes unheard.
    auto p = base(1);
    p.osc[0].glideSeconds = 0.5f;
    p.osc[1].glideSeconds = 0.0f;
    p.global.glideMode = GlideMode::Time;

    start(1, true);
    engine.noteOn(48, 1.0f, p);
    render(p, 0.2);
    engine.noteOn(60, 1.0f, p);
    render(p, 0.1);

    check(std::abs(semisOff(hz(0.01, 0.04) / 2.0, 60.0)) < 0.02,
          "a channel without a glide lands at once even when its neighbour "
          "is still travelling");
  }

  // ---- the noise channel's string glides on its own time -------------------
  {
    // The string's pitch 0.2 s into a legato move up an octave on one voice,
    // with the given glide times on the noise channel and on partial 1.
    const auto stringHz = [&](float noiseGlide, float partialGlide) {
      auto p = makeFlatParams(0.0f);
      p.noise.volume = 0.5f;
      p.noise.stringAmount = 1.0f;
      p.noise.glideSeconds = noiseGlide;
      p.osc[0].glideSeconds = partialGlide;
      p.global.glideMode = GlideMode::Time;

      Voice v;
      v.prepare(sr, 1);
      std::vector<float> vl((size_t)(0.2 * sr)), vr(vl.size());

      v.noteOn(1, 48, 1.0f, p);
      v.render(vl.data(), vr.data(), (int)(0.1 * sr), p, SharedModulation{});

      const auto from = v.notePitches();
      v.retune(1, 60, midiHz(60.0));
      v.startGlide(from, GlideSettings::of(p));
      v.render(vl.data(), vr.data(), (int)vl.size(), p, SharedModulation{});

      return v.getStringFrequency();
    };

    const auto halfway = semisOff(stringHz(0.4f, 0.0f), 54.0);
    const auto landed = semisOff(stringHz(0.0f, 0.4f), 60.0);

    std::printf("  the string 0.2 s into an octave: %+.2f st off F#3 on a "
                "0.4 s glide of its own, %+.2f off C4 with only partial 1 "
                "gliding\n",
                halfway, landed);

    check(std::abs(halfway) < 0.1,
          "the noise channel's string glides on its own time");
    check(std::abs(landed) < 0.001,
          "and lands at once when only partial 1 glides");
  }

  // ---- a new note mid-glide starts from where the glide had got to ---------
  {
    auto p = base(0);
    p.osc[0].glideSeconds = 0.4f;
    p.global.glideMode = GlideMode::Time;

    start(1, true);
    engine.noteOn(48, 1.0f, p);
    render(p, 0.2);
    engine.noteOn(60, 1.0f, p);
    render(p, 0.2); // halfway, at about F#3
    engine.noteOn(48, 1.0f, p);
    render(p, 0.1);

    const auto off = semisOff(hz(0.0, 0.02), 54.0);

    std::printf("  turned back halfway: %+.2f st off F#3\n", off);
    check(std::abs(off) < 0.6, "a note played mid-glide starts from where the "
                               "glide had got to, not from either end of it");
  }

  // ---- the needle: a partial still on its way reads off its note ----------
  //
  // The pitch a partial reports for the PITCH MOD needle carries its glide, so
  // the needle swings back to centre as the partial arrives. The reading is the
  // loudest voice's, taken from the loudest moment of a render, which on a
  // steady note is its start, so each reading is a short render of its own.
  {
    auto p = base(0);
    p.osc[1].volume = 0.5f;
    p.osc[1].sustain = 1.0f;
    p.osc[0].glideSeconds = 0.4f;
    p.osc[1].glideSeconds = 0.0f;
    p.global.glideMode = GlideMode::Time;

    start(1, true);
    engine.noteOn(48, 1.0f, p);
    render(p, 0.2);
    engine.noteOn(60, 1.0f, p);
    render(p, 0.1);
    render(p, 0.001);

    const auto onTheWay = engine.getPartialPitch(0);
    const auto noGlide = engine.getPartialPitch(1);

    render(p, 0.5);
    render(p, 0.001);
    const auto arrived = engine.getPartialPitch(0);

    std::printf("  needle a quarter of the way up an octave: %+.0f cents, with "
                "no glide %+.0f, arrived %+.1f\n",
                (double)onTheWay, (double)noGlide, (double)arrived);

    check(onTheWay < -800.0f && onTheWay > -1000.0f,
          "a partial gliding up reads flat by what it has still to travel");
    check(std::abs(noGlide) < 1.0f,
          "one with no glide reads on its note beside it");
    check(std::abs(arrived) < 1.0f,
          "and the glide reads nothing once it lands");
  }
}

/// Legato with more than one voice: a key landing above everything held but
/// the highest note carries that note's phrase on in a voice of its own, and
/// every other key plays as it always does. Whether a key carried the phrase
/// is read from its level once everything else has been let go: with a
/// quarter-second attack, a carried note is at full level and a fresh one a
/// few tens of milliseconds in is a fraction of it.
void testTopLineLegato() {
  section("Top line legato");

  constexpr double sr = 48000.0;

  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;

  auto p = makeFlatParams(0.0f);
  p.osc[0].volume = 0.5f;
  p.osc[0].attack = 0.25f;
  p.osc[0].decay = 8.0f;
  p.osc[0].sustain = 1.0f;

  // Every envelope short at the end, the silent partials and the noise
  // included: a voice is active until all thirty-three have finished.
  for (auto &o : p.osc)
    o.release = 0.02f;
  p.noise.release = 0.02f;

  std::vector<float> l, r;
  const auto render = [&](double seconds) {
    const auto n = (size_t)(seconds * sr);
    l.assign(n, 0.0f);
    r.assign(n, 0.0f);
    engine.render(l.data(), r.data(), (int)n, p);
  };

  const auto peakOfLast = [&](double seconds) {
    double m = 0.0;
    const auto from = l.size() - std::min(l.size(), (size_t)(seconds * sr));
    for (size_t i = from; i < l.size(); ++i)
      m = std::max(m, std::abs((double)l[i]));
    return m;
  };

  const auto hz = [&](double t0, double t1) {
    const auto a = (size_t)(t0 * sr), b = std::min(l.size(), (size_t)(t1 * sr));
    double first = -1.0, last = -1.0;
    int crossings = 0;

    for (size_t i = std::max<size_t>(a, 1); i < b; ++i) {
      if (l[i - 1] < 0.0f && l[i] >= 0.0f) {
        const double at =
            (double)(i - 1) + (double)(-l[i - 1] / (l[i] - l[i - 1]));
        if (first < 0.0)
          first = at;
        last = at;
        ++crossings;
      }
    }

    return crossings < 2 ? 0.0 : (double)(crossings - 1) * sr / (last - first);
  };

  const auto semisOff = [&](double measured, double note) {
    const double target = 440.0 * std::pow(2.0, (note - 69.0) / 12.0);
    return measured > 0.0 ? 12.0 * std::log2(measured / target) : 99.0;
  };

  const auto start = [&](int polyphony) {
    engine.prepare(sr);
    engine.setPolyphony(polyphony);
    engine.setLegato(true);
  };

  const auto voices = [&]() { return engine.getActiveVoiceCount(); };

  // A held note at full level, for the rest to be measured against.
  start(16);
  engine.noteOn(72, 1.0f, p);
  render(0.4);
  const auto full = peakOfLast(0.05);
  engine.noteOff(72);
  render(0.2);

  // Whether `note` carried a phrase on, read once it is the only thing left:
  // `others` are let go first, and their tails have gone by the reading.
  const auto carried = [&](std::initializer_list<int> others) {
    for (auto k : others)
      engine.noteOff(k);
    render(0.06);
    return peakOfLast(0.01) / full;
  };

  // ---- the melody going up --------------------------------------------------
  start(16);
  engine.noteOn(72, 1.0f, p);
  render(0.3);
  engine.noteOn(74, 1.0f, p);

  const auto up = carried({72});

  check(up > 0.7, "a key above the melody carries it on without starting "
                  "again (" +
                      std::to_string(up) + " of full)");
  check(std::abs(semisOff(hz(0.03, 0.06), 74.0)) < 0.02,
        "and plays its own note");

  // ---- over a held chord ----------------------------------------------------
  start(16);
  engine.noteOn(48, 1.0f, p);
  engine.noteOn(52, 1.0f, p);
  engine.noteOn(55, 1.0f, p);
  render(0.3);
  engine.noteOn(72, 1.0f, p);
  render(0.3);
  engine.noteOn(76, 1.0f, p);

  const auto overChord = carried({48, 52, 55, 72});

  check(overChord > 0.7,
        "over a held chord the melody goes on from note to note (" +
            std::to_string(overChord) + ")");

  // ---- stepping down on the beat, with a chord ------------------------------
  for (const bool melodyLast : {true, false}) {
    start(16);
    engine.noteOn(76, 1.0f, p);
    render(0.3);

    if (melodyLast) {
      engine.noteOn(60, 1.0f, p);
      engine.noteOn(64, 1.0f, p);
      engine.noteOn(74, 1.0f, p);
    } else {
      engine.noteOn(74, 1.0f, p);
      engine.noteOn(60, 1.0f, p);
      engine.noteOn(64, 1.0f, p);
    }

    check(voices() == 4, "every key of the chord sounds (" +
                             std::to_string(voices()) + " voices)");

    const auto onBeat = carried({76, 60, 64});

    check(onBeat > 0.7, std::string("a melody stepping down with a chord "
                                    "carries on, struck ") +
                            (melodyLast ? "after" : "before") + " the chord (" +
                            std::to_string(onBeat) + ")");
  }

  // ---- a staccato chord under a held melody ---------------------------------
  start(16);
  engine.noteOn(76, 1.0f, p);
  render(0.3);
  engine.noteOn(52, 1.0f, p);
  engine.noteOn(55, 1.0f, p);
  engine.noteOn(59, 1.0f, p);

  check(voices() == 4, "a chord struck under a held melody sounds, every "
                       "note of it (" +
                           std::to_string(voices()) + " voices)");

  const auto chordTop = carried({76, 52, 55});

  check(chordTop < 0.5, "and starts again rather than taking the melody's "
                        "phrase (" +
                            std::to_string(chordTop) + " of full)");

  // ---- a chord under a lone melody, close to it -----------------------------
  start(16);
  engine.noteOn(72, 1.0f, p);
  render(0.3);
  engine.noteOn(60, 1.0f, p);
  engine.noteOn(64, 1.0f, p);
  engine.noteOn(69, 1.0f, p);
  render(0.02);

  check(voices() == 4, "a chord close under a lone melody sounds, every "
                       "note of it (" +
                           std::to_string(voices()) + " voices)");

  // ---- a leap down over a held chord ----------------------------------------
  start(16);
  engine.noteOn(48, 1.0f, p);
  engine.noteOn(52, 1.0f, p);
  engine.noteOn(55, 1.0f, p);
  render(0.3);
  engine.noteOn(79, 1.0f, p);
  render(0.3);
  engine.noteOn(72, 1.0f, p); // a fifth down, still above the chord

  const auto leap = carried({48, 52, 55, 79});

  check(leap > 0.7, "a leap down over a held chord carries on, however far (" +
                        std::to_string(leap) + ")");

  // ---- a trill -------------------------------------------------------------
  start(16);
  engine.noteOn(72, 1.0f, p);
  render(0.3);
  engine.noteOn(74, 1.0f, p);
  render(0.1);
  engine.noteOff(74); // back onto the key still held
  render(0.1);

  check(voices() == 1 && std::abs(semisOff(hz(0.05, 0.1), 72.0)) < 0.02,
        "lifting the upper note of a trill leaves the lower one sounding, "
        "and the upper goes quickly");

  engine.noteOff(72);
  render(0.1);

  check(voices() == 0, "and the last key up lets it go");

  // ---- the melody survives the steal ---------------------------------------
  start(2);
  engine.noteOn(76, 1.0f, p);
  render(0.3);
  engine.noteOn(48, 1.0f, p);
  render(0.1);
  engine.noteOn(52, 1.0f, p); // a third key with two voices

  const auto spared = carried({48, 52});

  check(spared > 0.7, "with the voices full, the melody is not the one taken "
                      "(" +
                          std::to_string(spared) + " of full left)");

  // ---- MPE: the new note brings its own bend -------------------------------
  start(16);
  engine.noteOnPerNote(2, 72, 1.0f, p);
  engine.setNoteBend(2, 72, 2.0f);
  render(0.3);
  engine.noteOnPerNote(3, 74, 1.0f, p); // carried on, on its own channel
  engine.noteOffPerNote(2, 72);
  render(0.1);

  const auto mpeOff = semisOff(hz(0.04, 0.1), 74.0);

  check(std::abs(mpeOff) < 0.02,
        "a note carried on onto a key of its own channel is not bent by the "
        "old one (" +
            std::to_string(mpeOff) + " st off D5)");
}

/// All Sound Off silences the effects too: a long echo and reverb tail stop
/// at once, on every echo machine and every reverb.
void testAllSoundOffSilencesTheEffects() {
  section("All Sound Off silences the effects");

  constexpr double sr = 48000.0;

  for (int e = 0; e < (int)EchoType::NumTypes; ++e)
    for (int v = 0; v < (int)ReverbType::NumTypes; ++v) {
      const auto owner = std::make_unique<SynthEngine>();
      auto &engine = *owner;
      engine.prepare(sr);
      engine.setPolyphony(8);

      auto p = makeFlatParams(0.0f);
      p.osc[0].volume = 0.5f;
      p.osc[0].sustain = 1.0f;
      p.global.masterGain = 1.0f;

      p.echo.enabled = true;
      p.echo.type = (EchoType)e;
      p.echo.mix = 0.5f;
      p.echo.feedback = 0.9f;

      p.reverb.enabled = true;
      p.reverb.type = (ReverbType)v;
      p.reverb.mix = 0.5f;
      p.reverb.decaySeconds = 8.0f;

      std::vector<float> l(4800), r(4800);
      const auto peak = [&] {
        engine.render(l.data(), r.data(), (int)l.size(), p);
        float m = 0.0f;
        for (size_t i = 0; i < l.size(); ++i)
          m = std::max({m, std::abs(l[i]), std::abs(r[i])});
        return m;
      };

      engine.noteOn(60, 1.0f, p);
      for (int i = 0; i < 5; ++i)
        peak();
      engine.noteOff(60);

      const auto ringing = peak();
      engine.allSoundOff();
      const auto after = peak();

      check(ringing > 0.01f && after < 1.0e-6f,
            std::string("All Sound Off stops the ") +
                echoTypeName((EchoType)e) + " echo and the " +
                reverbTypeName((ReverbType)v) + " reverb at once (" +
                std::to_string(ringing) + " ringing, " + std::to_string(after) +
                " after)");
    }
}

/// Mono legato under MPE, where every finger has its own channel. A note that
/// falls back to a key still held takes that key's channel and bend, so the
/// key's own note-off ends it.
void testMpeLegatoFallsBackToTheHeldFinger() {
  section("MPE legato falls back to the held finger");

  constexpr double sr = 48000.0;

  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;

  auto p = makeFlatParams(0.0f);
  p.osc[0].volume = 0.5f;
  p.osc[0].attack = 0.01f;
  p.osc[0].decay = 8.0f;
  p.osc[0].sustain = 1.0f;

  for (auto &o : p.osc)
    o.release = 0.02f;
  p.noise.release = 0.02f;

  std::vector<float> l, r;
  const auto render = [&](double seconds) {
    const auto n = (size_t)(seconds * sr);
    l.assign(n, 0.0f);
    r.assign(n, 0.0f);
    engine.render(l.data(), r.data(), (int)n, p);
  };

  const auto hz = [&](double t0, double t1) {
    const auto a = (size_t)(t0 * sr), b = std::min(l.size(), (size_t)(t1 * sr));
    double first = -1.0, last = -1.0;
    int crossings = 0;

    for (size_t i = std::max<size_t>(a, 1); i < b; ++i) {
      if (l[i - 1] < 0.0f && l[i] >= 0.0f) {
        const double at =
            (double)(i - 1) + (double)(-l[i - 1] / (l[i] - l[i - 1]));
        if (first < 0.0)
          first = at;
        last = at;
        ++crossings;
      }
    }

    return crossings < 2 ? 0.0 : (double)(crossings - 1) * sr / (last - first);
  };

  const auto semisOff = [&](double measured, double note) {
    const double target = 440.0 * std::pow(2.0, (note - 69.0) / 12.0);
    return measured > 0.0 ? 12.0 * std::log2(measured / target) : 99.0;
  };

  const auto start = [&] {
    engine.prepare(sr);
    engine.setPolyphony(1);
    engine.setLegato(true);
  };

  const auto voices = [&]() { return engine.getActiveVoiceCount(); };

  // ---- the upper key up, then the lower ------------------------------------
  start();
  engine.noteOnPerNote(2, 72, 1.0f, p);
  engine.setNoteBend(2, 72, 1.0f);
  render(0.2);
  engine.noteOnPerNote(3, 76, 1.0f, p);
  render(0.2);
  engine.setNoteBend(2, 72, 2.0f); // the held finger bends on, unheard
  render(0.1);
  engine.noteOffPerNote(3, 76);
  render(0.2);

  const auto back = semisOff(hz(0.1, 0.2), 74.0);

  check(std::abs(back) < 0.05,
        "falling back to the held finger takes its bend (" +
            std::to_string(back) + " st off two above C5)");

  engine.setNoteBend(2, 72, 0.0f);
  render(0.2);

  const auto followed = semisOff(hz(0.1, 0.2), 72.0);

  check(std::abs(followed) < 0.05,
        "and follows that finger's bend from then on (" +
            std::to_string(followed) + " st off C5)");

  engine.noteOffPerNote(2, 72);
  render(0.2);

  check(voices() == 0, "the held finger's note-off ends the note");

  // ---- the lower key up, then the upper ------------------------------------
  start();
  engine.noteOnPerNote(2, 72, 1.0f, p);
  render(0.2);
  engine.noteOnPerNote(3, 76, 1.0f, p);
  engine.setNoteBend(3, 76, 1.0f);
  render(0.2);
  engine.noteOffPerNote(2, 72);
  render(0.2);

  const auto stays = semisOff(hz(0.1, 0.2), 77.0);

  check(std::abs(stays) < 0.05,
        "letting go of the lower key leaves the upper one and its bend (" +
            std::to_string(stays) + " st off F5)");

  engine.noteOffPerNote(3, 76);
  render(0.2);

  check(voices() == 0, "the upper key's note-off ends the note");
}

/// A key struck again while it rings retriggers its own voice, cleanly, under
/// the pedal too, and stacks a new voice only when that rule is switched off.
void testOneVoicePerKey() {
  section("One voice per key");

  constexpr double sr = 48000.0;

  auto p = makeFlatParams(0.0f);
  p.osc[0].volume = 0.6f;
  p.osc[0].attack = 0.002f;
  p.osc[0].decay = 8.0f;
  p.osc[0].sustain = 1.0f;
  p.osc[0].release = 8.0f; // a tail that is still loud a long time later
  p.osc[0].velAmount = 0.0f;
  p.global.masterGain = 1.0f;
  p.global.safetyClip = false;

  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;
  engine.prepare(sr);
  engine.setPolyphony(8);

  const auto render = [&](double seconds, std::vector<float> &l) {
    const auto n = (size_t)(seconds * sr);
    l.assign(n, 0.0f);
    std::vector<float> r(n, 0.0f);
    engine.render(l.data(), r.data(), (int)n, p);
  };

  const auto peakOf = [](const std::vector<float> &v) {
    double m = 0.0;
    for (auto x : v)
      m = std::max(m, std::abs((double)x));
    return m;
  };

  std::vector<float> buf;

  // One tap, left to ring.
  engine.noteOn(60, 1.0f, p);
  render(0.2, buf);
  engine.noteOff(60);
  render(0.2, buf);

  const auto single = peakOf(buf);
  check(single > 0.05,
        "a tap rings on after the key is up (" + std::to_string(single) + ")");

  // Tap the same key four more times while the first is still ringing.
  for (int i = 0; i < 4; ++i) {
    engine.noteOn(60, 1.0f, p);
    render(0.05, buf);
    engine.noteOff(60);
    render(0.05, buf);
  }

  render(0.05, buf);
  const auto stacked = peakOf(buf);

  std::printf("  one tap peaks at %.3f, five overlapping taps at %.3f\n",
              single, stacked);

  // Two coherent copies of one note is exactly twice the amplitude, so
  // anything approaching that is a stack, where a retrigger stays near one.
  check(stacked < 1.4 * single,
        "repeated taps do not pile up on top of each other (" +
            std::to_string(stacked / single) + " times one tap)");

  check(engine.getActiveVoiceCount() == 1,
        "and only one voice is left holding the key (" +
            std::to_string(engine.getActiveVoiceCount()) + ")");

  // The cut has to be quick and clean: every step smaller than the signal.
  engine.noteOn(60, 1.0f, p);
  std::vector<float> across;
  render(0.03, across);

  double biggestStep = 0.0;
  for (size_t n = 1; n < across.size(); ++n)
    biggestStep =
        std::max(biggestStep, std::abs((double)across[n] - across[n - 1]));

  const auto perSample = 2.0 * 3.14159265 * 261.6 / sr * peakOf(across);

  std::printf("  retrigger: biggest sample step %.5f against %.5f for the "
              "waveform itself\n",
              biggestStep, perSample);

  check(biggestStep < 3.0 * perSample,
        "and the cut does not put a step in the output");

  // The same again, with the note held by the sustain pedal. A pedalled note
  // is still sustaining, so it is retriggered at its sustain level, and
  // restarting the envelope from there must keep the output step-free.
  {
    const auto pedalOwner = std::make_unique<SynthEngine>();
    auto &pedal = *pedalOwner;
    pedal.prepare(sr);
    pedal.setPolyphony(8);

    auto held = p;
    held.osc[0].decay = 0.05f;
    held.osc[0].sustain = 1.0f; // holds at full, so the step would be full size

    const auto renderInto = [&](double seconds, std::vector<float> &out) {
      const auto n = (size_t)(seconds * sr);
      std::vector<float> bl(n, 0.0f), br(n, 0.0f);
      pedal.render(bl.data(), br.data(), (int)n, held);
      out.insert(out.end(), bl.begin(), bl.end());
    };

    std::vector<float> warm;
    pedal.setSustainPedal(true);
    pedal.noteOn(60, 0.9f, held);
    renderInto(0.30, warm); // let it reach sustain
    pedal.noteOff(60);      // the pedal keeps it sounding
    renderInto(0.05, warm);

    std::vector<float> second;
    pedal.noteOn(60, 0.9f, held); // struck again, still ringing
    renderInto(0.10, second);

    double step = 0.0;
    for (size_t n = 1; n < second.size(); ++n)
      step = std::max(step, std::abs((double)second[n] - second[n - 1]));

    // Across the seam as well as inside the new block.
    if (!warm.empty() && !second.empty())
      step = std::max(step, std::abs((double)second[0] - warm.back()));

    const auto slope = 2.0 * 3.14159265 * 261.6 / sr * peakOf(second);

    std::printf("  pedalled retrigger: biggest sample step %.5f against %.5f "
                "for the waveform itself\n",
                step, slope);

    check(step < 3.0 * slope,
          "striking a pedalled note again does not put a step in the output");
  }

  // Different keys still stack, which is the whole point of polyphony.
  const auto chordOwner = std::make_unique<SynthEngine>();
  auto &chord = *chordOwner;
  chord.prepare(sr);
  chord.setPolyphony(8);

  for (int note : {60, 64, 67})
    chord.noteOn(note, 1.0f, p);

  std::vector<float> cl((size_t)(0.1 * sr)), cr((size_t)(0.1 * sr));
  chord.render(cl.data(), cr.data(), (int)cl.size(), p);

  check(chord.getActiveVoiceCount() == 3,
        "three different keys are still three voices");

  // ---- and it stops tails eating the pool --------------------------------
  //
  // A repeatedly tapped key with a long tail must leave room in the pool,
  // since past that the allocator takes the oldest voice outright, with a hard
  // cut, whether a key is still down on it or up.
  const auto poolOwner = std::make_unique<SynthEngine>();
  auto &pool = *poolOwner;
  pool.prepare(sr);
  pool.setPolyphony(8);

  for (int note : {48, 52, 55, 59})
    pool.noteOn(note, 1.0f, p);

  std::vector<float> pl((size_t)(0.02 * sr)), pr((size_t)(0.02 * sr));
  pool.render(pl.data(), pr.data(), (int)pl.size(), p);

  const auto heldBefore = pool.getActiveVoiceCount();

  for (int i = 0; i < 25; ++i) {
    pool.noteOn(72, 1.0f, p);
    pool.render(pl.data(), pr.data(), (int)pl.size(), p);
    pool.noteOff(72);
    pool.render(pl.data(), pr.data(), (int)pl.size(), p);
  }

  pool.render(pl.data(), pr.data(), (int)pl.size(), p);

  std::printf("  four keys held, one tapped 25 times: %d voices before, %d "
              "after (pool holds %d)\n",
              heldBefore, pool.getActiveVoiceCount(), SynthEngine::kPoolSize);

  check(heldBefore == 4, "four held keys are four voices");

  // Four still held plus at most the one tail from the last tap.
  check(pool.getActiveVoiceCount() <= 5,
        "and tapping a fifth key 25 times does not fill the pool (" +
            std::to_string(pool.getActiveVoiceCount()) + ")");

  // ---- and the same keyboard with the rule switched off --------------------
  //
  // Off has to stack, so a bell struck over and over builds up. The checks are
  // the ones above with their inequalities turned round, so the two settings
  // stay distinct.
  auto stacking = p;
  stacking.global.oneVoicePerKey = false;

  const auto looseOwner = std::make_unique<SynthEngine>();
  auto &loose = *looseOwner;
  loose.prepare(sr);
  loose.setPolyphony(8);

  const auto renderLoose = [&](double seconds, std::vector<float> &l) {
    const auto n = (size_t)(seconds * sr);
    l.assign(n, 0.0f);
    std::vector<float> r(n, 0.0f);
    loose.render(l.data(), r.data(), (int)n, stacking);
  };

  std::vector<float> loose_buf;

  loose.noteOn(60, 1.0f, stacking);
  renderLoose(0.2, loose_buf);
  loose.noteOff(60);
  renderLoose(0.2, loose_buf);

  const auto looseSingle = peakOf(loose_buf);

  for (int i = 0; i < 4; ++i) {
    loose.noteOn(60, 1.0f, stacking);
    renderLoose(0.05, loose_buf);
    loose.noteOff(60);
    renderLoose(0.05, loose_buf);
  }

  renderLoose(0.05, loose_buf);
  const auto loosePiled = peakOf(loose_buf);

  std::printf("  with the rule off: one tap %.3f, five overlapping taps %.3f\n",
              looseSingle, loosePiled);

  check(loosePiled > 1.4 * looseSingle,
        "with the rule off the taps do pile up (" +
            std::to_string(loosePiled / looseSingle) + " times one tap)");

  check(loose.getActiveVoiceCount() > 1,
        "and each strike keeps a voice of its own (" +
            std::to_string(loose.getActiveVoiceCount()) + ")");
}

/// A partial whose fader is down follows the note just played. Every note is at
/// zero there, so its lamps are a tie between every voice still sounding, and
/// the tie has to go to the newest note. An old one may have its noise channel
/// still releasing.
void testLampsFollowNewestNote() {
  section("Lamps follow the newest note");

  constexpr double sr = 48000.0;
  constexpr int kBlock = 256;

  auto p = makeFlatParams(0.0f);

  for (auto &o : p.osc) {
    o.attack = 0.002f;
    o.release = 0.002f;
    o.decay = 0.1f;
    o.sustain = 1.0f;
  }

  p.osc[0].volume = 1.0f;

  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;
  engine.prepare(sr);
  engine.setPolyphony(8);

  std::vector<float> l((size_t)kBlock), r((size_t)kBlock);

  const int notes[] = {60, 62, 60, 62, 64, 62};
  int wrong = 0, read = 0;

  for (int note : notes) {
    engine.noteOn(note, 1.0f, p);

    for (int b = 0; b < (int)(0.2 * sr / kBlock); ++b) {
      engine.render(l.data(), r.data(), kBlock, p);

      // Once the attack is over, both a raised partial and a lowered one show
      // this note at full. A finished note would show zero.
      if (b > 0) {
        ++read;
        wrong += engine.getPartialEnvelope(5) < 0.5f ? 1 : 0;
      }
    }

    engine.noteOff(note);

    for (int b = 0; b < (int)(0.05 * sr / kBlock); ++b)
      engine.render(l.data(), r.data(), kBlock, p);
  }

  check(wrong == 0, "a partial with its fader down shows the note just "
                    "played (" +
                        std::to_string(wrong) + " of " + std::to_string(read) +
                        " readings showed an older one)");
}

/// What the lamps between the knob groups are told. They are fed from the voice
/// pool, so they show what is happening to a note: dark over silence, and
/// which half of the envelope is running.
void testActivity() {
  section("Strip activity");

  constexpr double sr = 48000.0;

  auto p = makeFlatParams(0.0f);
  p.osc[0].volume = 0.5f;
  p.osc[0].attack = 0.005f;
  p.osc[0].decay = 8.0f;
  p.osc[0].sustain = 1.0f;
  p.osc[0].swell = 0.005f;
  p.osc[0].offLevel = 0.0f;
  p.osc[0].release = 0.4f;
  p.noise.release = 0.02f;
  p.global.masterGain = 1.0f;
  p.global.safetyClip = false;

  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;
  engine.prepare(sr);
  engine.setPolyphony(8);

  std::vector<float> l, r;

  const auto render = [&](double seconds) {
    const auto n = (size_t)(seconds * sr);
    l.assign(n, 0.0f);
    r.assign(n, 0.0f);
    engine.render(l.data(), r.data(), (int)n, p);
  };

  // ---- silence reads dark ---------------------------------------------------
  render(0.05);

  check(engine.getPartialEnvelope(0) == 0.0f,
        "with nothing sounding the envelope lamp is dark");
  check(engine.getPartialTremolo(0) == 0.0f, "and so is the tremolo lamp");
  check(engine.getPartialPitch(0) == 0.0f, "and the needle has nothing to say");

  // ---- the two envelope lamps hand over at the key ------------------------
  engine.noteOn(60, 1.0f, p);
  render(0.2);

  const auto held = engine.getPartialEnvelope(0);
  std::printf("  key down: envelope reads %+.3f\n", held);

  check(held > 0.5f,
        "a held note lights the envelope lamp (" + std::to_string(held) + ")");

  engine.noteOff(60);
  render(0.05);

  const auto letGo = engine.getPartialEnvelope(0);
  std::printf("  key up:   envelope reads %+.3f\n", letGo);

  check(letGo < 0.0f,
        "letting go flips the sign, which is the key-off lamp taking over (" +
            std::to_string(letGo) + ")");

  check(std::abs(letGo) > 0.1f,
        "and the level carries over rather than restarting");

  // In blocks, the way a host calls it, so what is left published is what a
  // lamp on screen would show.
  for (int i = 0; i < 8; ++i)
    render(0.25);

  check(engine.getPartialEnvelope(0) == 0.0f,
        "once the release is done both lamps are dark again (" +
            std::to_string(engine.getPartialEnvelope(0)) + ")");

  // ---- the tremolo lamp shows the excursion --------------------------------
  //
  // Zero depth has to read zero. Reading full would leave every strip with
  // zero tremolo lit and still.
  {
    engine.allSoundOff();
    p.osc[0].amDepth = 0.0f;
    p.osc[0].amRateHz = 5.0f;

    engine.noteOn(60, 1.0f, p);
    render(0.3);

    check(engine.getPartialTremolo(0) == 0.0f,
          "a partial with no tremolo on it reads zero (" +
              std::to_string(engine.getPartialTremolo(0)) + ")");

    engine.allSoundOff();
    p.osc[0].amDepth = 1.0f;
    engine.noteOn(60, 1.0f, p);

    // Sample across a cycle and check it uses the range and moves across it.
    float lowest = 2.0f, highest = -1.0f;
    for (int i = 0; i < 40; ++i) {
      render(0.005);
      const auto t = engine.getPartialTremolo(0);
      lowest = std::min(lowest, t);
      highest = std::max(highest, t);
    }

    std::printf("  at full depth the tremolo lamp swings %.2f to %.2f\n",
                lowest, highest);

    check(lowest < 0.15f && highest > 0.85f,
          "at full depth it swings across the whole range");

    p.osc[0].amDepth = 0.0f;
  }

  // ---- the needle follows the modulation ----------------------------------
  {
    engine.allSoundOff();
    p.osc[0].pmDepthCents = 0.0f;
    p.osc[0].driftCents = 0.0f;
    p.osc[0].pmRateHz = 6.0f;

    engine.noteOn(60, 1.0f, p);
    render(0.3);

    check(engine.getPartialPitch(0) == 0.0f,
          "a partial with nothing modulating it parks at zero");

    engine.allSoundOff();
    p.osc[0].pmDepthCents = 50.0f;
    engine.noteOn(60, 1.0f, p);

    float lowest = 1000.0f, highest = -1000.0f;
    for (int i = 0; i < 40; ++i) {
      render(0.005);
      const auto c = engine.getPartialPitch(0);
      lowest = std::min(lowest, c);
      highest = std::max(highest, c);
    }

    std::printf("  at 50 cents the needle covers %+.1f to %+.1f cents\n",
                lowest, highest);

    check(lowest < -40.0f && highest > 40.0f,
          "and one set to 50 cents swings both ways by nearly that much");

    // At most what the strip is set to do, or the needle would peg.
    check(lowest >= -50.5f && highest <= 50.5f,
          "without ever exceeding the depth the knob asks for");
  }

  // ---- the lamps follow the loudest voice, like the meter ------------------
  //
  // Two notes, one much louder. The lamp should describe the one you can
  // actually hear. The maximum of both would take a part from each note and
  // describe a mix of the two.
  {
    engine.allSoundOff();
    p.osc[0].pmDepthCents = 0.0f;
    p.osc[0].attack = 0.005f;

    engine.noteOn(60, 1.0f, p);
    render(0.3); // this one is up at sustain

    engine.noteOn(67, 0.05f, p); // and this one has barely started
    render(0.002);

    const auto reading = engine.getPartialEnvelope(0);
    std::printf("  a loud held note beside a quiet new one reads %+.3f\n",
                reading);

    check(reading > 0.5f,
          "the lamp follows the voice the meter follows, not the newest one");
  }

  // ---- the two lamps over OUTPUT, one for each row -----------------------
  //
  // Each reads its own row alone, unsummed and unsigned. The VELOCITY lamp
  // shows the gain the row leaves, so full is a partial the blow has left
  // whole and dark is one the row has taken entirely. That row can only
  // subtract, so the lamp is full at rest.
  {
    engine.allSoundOff();
    p.osc[0].velAmount = 0.0f;
    p.osc[0].atAmount = 0.0f;

    // Centred: every velocity gives the same gain, so the lamp is full
    // throughout.
    bool flat = true;

    for (int i = 1; i <= 127; ++i) {
      engine.allSoundOff();
      engine.noteOn(60, (float)i / 127.0f, p);
      render(0.2);
      flat = flat && engine.getPartialEnvelope(0) > 0.0f &&
             std::abs(engine.getPartialVelocity(0) - 1.0f) < 1.0e-6f;
    }

    check(flat, "a row at the centre leaves the velocity lamp full at every "
                "velocity there is");

    // Full one way: the softest blow takes the whole partial and the
    // hardest leaves it whole. The softest blow is 1 of 127, since 0 is a
    // note-off and a lamp reads dark whatever its row once its note is gone,
    // so the envelope is asserted alongside.
    constexpr float kSoftest = 1.0f / 127.0f;

    engine.allSoundOff();
    p.osc[0].velAmount = 1.0f;

    engine.noteOn(60, kSoftest, p);
    render(0.2);
    const auto positiveSoft = engine.getPartialVelocity(0);

    check(engine.getPartialEnvelope(0) > 0.0f,
          "the softest blow a keyboard can send still starts a note, so the "
          "lamp under it is reporting its row rather than the silence");

    engine.allSoundOff();
    engine.noteOn(60, 1.0f, p);
    render(0.2);
    const auto positiveHard = engine.getPartialVelocity(0);

    std::printf("  at +100 the lamp reads %.3f soft and %.3f hard\n",
                positiveSoft, positiveHard);

    check(positiveSoft < 0.01f,
          "at full positive the softest blow takes all but a hundredth of the "
          "partial (" +
              std::to_string(positiveSoft) + ")");
    check(std::abs(positiveHard - 1.0f) < 1.0e-6f,
          "and a blow at full velocity takes none of it (" +
              std::to_string(positiveHard) + ")");

    // Full the other way is the exact mirror.
    engine.allSoundOff();
    p.osc[0].velAmount = -1.0f;

    engine.noteOn(60, kSoftest, p);
    render(0.2);
    const auto negativeSoft = engine.getPartialVelocity(0);

    engine.allSoundOff();
    engine.noteOn(60, 1.0f, p);
    render(0.2);
    const auto negativeHard = engine.getPartialVelocity(0);

    std::printf("  at -100 the lamp reads %.3f soft and %.3f hard\n",
                negativeSoft, negativeHard);

    check(negativeSoft > 0.99f,
          "at full negative the softest blow takes almost none of it (" +
              std::to_string(negativeSoft) + ")");
    check(negativeHard < 1.0e-6f,
          "and a blow at full velocity takes the whole partial (" +
              std::to_string(negativeHard) + ")");

    // The two halves of the row are exact mirrors: what +100 does at one
    // velocity is what -100 does at the opposite one. Walked across the range,
    // since the ends are the readings above.
    bool mirrors = true;

    for (int i = 1; i <= 126; ++i) {
      const float v = (float)i / 127.0f;

      engine.allSoundOff();
      p.osc[0].velAmount = 1.0f;
      engine.noteOn(60, v, p);
      render(0.05);
      const auto up = engine.getPartialVelocity(0);

      engine.allSoundOff();
      p.osc[0].velAmount = -1.0f;
      engine.noteOn(60, 1.0f - v, p);
      render(0.05);

      mirrors =
          mirrors && std::abs(up - engine.getPartialVelocity(0)) < 1.0e-6f;
    }

    check(mirrors,
          "and the two halves of the row mirror each other at every velocity "
          "between");

    // What it reads is what the row actually leaves of the fader.
    engine.allSoundOff();
    p.osc[0].velAmount = 0.6f;
    p.osc[0].volume = 1.0f;
    p.osc[0].amDepth = 0.0f;

    engine.noteOn(60, 0.25f, p);
    render(0.2);

    const auto lamp = engine.getPartialVelocity(0);
    const auto expected = velocityGain(0.6f, 0.25f, p.global.velocityCurve);

    std::printf("  a blow at 0.25 into a row at 0.6 reads %.3f, the row "
                "leaves %.3f\n",
                lamp, expected);

    check(std::abs(lamp - expected) < 1.0e-6f,
          "the lamp is the gain the row leaves and not a shape of its own");

    p.osc[0].volume = 0.5f;

    // The pressure lamp is the other way about, because its row is: dark
    // until the key is leaned on.
    engine.allSoundOff();
    p.osc[0].velAmount = 0.0f;
    p.osc[0].atAmount = 0.5f;

    engine.noteOn(60, 1.0f, p);
    render(0.2);

    const auto resting = engine.getPartialPressure(0);

    engine.setPolyPressure(60, 1.0f);
    for (int i = 0; i < 4; ++i)
      render(0.2);

    const auto pressed = engine.getPartialPressure(0);
    std::printf("  pressure takes its lamp from %.3f to %.3f\n", resting,
                pressed);

    check(resting == 0.0f && pressed > 0.4f,
          "leaning on the key lights the pressure lamp (" +
              std::to_string(pressed) + ")");

    // A row set to push down counts as much as one set to push up, since what
    // that lamp answers is how much the row is doing, whichever way.
    engine.allSoundOff();
    p.osc[0].atAmount = -0.5f;
    p.osc[0].volume = 1.0f;

    engine.noteOn(60, 1.0f, p);
    render(0.2);
    engine.setPolyPressure(60, 1.0f);

    for (int i = 0; i < 4; ++i)
      render(0.2);

    const auto pushedDown = engine.getPartialPressure(0);
    std::printf("  the same amount pushing down reads %.3f\n", pushedDown);

    check(std::abs(pushedDown - pressed) < 0.001f,
          "and a row pushing down counts the same as one pushing up (" +
              std::to_string(pushedDown) + ")");

    // Each is independent of the other. A strip taking only pressure leaves
    // its velocity lamp full, and the pressure lamp of a strip taking only
    // velocity stays dark.
    engine.allSoundOff();
    p.osc[0].velAmount = 0.0f;
    p.osc[0].atAmount = 0.8f;

    engine.noteOn(60, 0.1f, p);
    render(0.2);
    engine.setPolyPressure(60, 1.0f);

    for (int i = 0; i < 4; ++i)
      render(0.2);

    check(std::abs(engine.getPartialVelocity(0) - 1.0f) < 1.0e-6f,
          "pressure does not reach the velocity lamp (" +
              std::to_string(engine.getPartialVelocity(0)) + ")");

    engine.allSoundOff();
    p.osc[0].velAmount = 0.8f;
    p.osc[0].atAmount = 0.0f;

    engine.noteOn(60, 0.1f, p);
    render(0.2);
    engine.setPolyPressure(60, 1.0f);

    for (int i = 0; i < 4; ++i)
      render(0.2);

    check(engine.getPartialPressure(0) == 0.0f,
          "and the blow does not reach the pressure lamp (" +
              std::to_string(engine.getPartialPressure(0)) + ")");

    // ---- a partial silenced by its own rows still reports ---------------
    //
    // A negative AFTERTOUCH amount at enough pressure takes the partial to the
    // bottom of the clamp while the note is held. Everything on that strip has
    // to go on reporting through that, the velocity lamp in particular. The
    // pool picks the loudest voice per partial, and a partial at exactly zero
    // must stay in that pick.
    {
      engine.allSoundOff();
      p.osc[0].volume = 0.5f;
      p.osc[0].velAmount = 0.5f;
      p.osc[0].atAmount = -1.0f;

      engine.noteOn(60, 0.6f, p);
      render(0.2);

      const auto before = engine.getPartialVelocity(0);

      engine.setPolyPressure(60, 1.0f);
      for (int i = 0; i < 4; ++i)
        render(0.2);

      std::printf("  pressed into silence: level %.3f, velocity lamp %.3f, "
                  "aftertouch lamp %.3f\n",
                  engine.getPartialLevel(0), engine.getPartialVelocity(0),
                  engine.getPartialPressure(0));

      check(engine.getPartialLevel(0) == 0.0f,
            "a full negative amount under full pressure silences the partial");

      check(engine.getPartialEnvelope(0) > 0.0f,
            "and the envelope lamp goes on reporting through it (" +
                std::to_string(engine.getPartialEnvelope(0)) + ")");

      check(std::abs(engine.getPartialVelocity(0) - before) < 1.0e-6f,
            "the velocity lamp is untouched by the row that silenced it (" +
                std::to_string(engine.getPartialVelocity(0)) + " against " +
                std::to_string(before) + ")");

      check(engine.getPartialPressure(0) > 0.9f,
            "and the aftertouch lamp reads the pressure that did it (" +
                std::to_string(engine.getPartialPressure(0)) + ")");

      p.osc[0].atAmount = 0.0f;
      p.osc[0].velAmount = 0.0f;
    }

    // Once the note has gone both read zero, since the strip gates them on
    // the envelope.
    engine.allSoundOff();
    for (int i = 0; i < 8; ++i)
      render(0.25);

    check(engine.getPartialVelocity(0) == 0.0f &&
              engine.getPartialPressure(0) == 0.0f,
          "and neither has anything to say over silence");

    p.osc[0].volume = 0.5f;
    p.osc[0].velAmount = 0.0f;
    p.osc[0].atAmount = 0.0f;
  }
}

/// The pitch of a signal near `expectedHz`, from the autocorrelation peak
/// refined by a parabola through its neighbours, so a fraction of a cent shows.
double pitchNear(const std::vector<float> &x, size_t from, size_t count,
                 double rate, double expectedHz) {
  const auto expected = rate / expectedHz;
  const auto lo = std::max<size_t>(2, (size_t)(expected * 0.95));
  const auto hi = (size_t)(expected * 1.05) + 2;

  const auto corr = [&](size_t lag) {
    double sum = 0.0, a = 0.0, b = 0.0;
    for (size_t n = from; n < from + count; ++n) {
      sum += (double)x[n] * (double)x[n + lag];
      a += (double)x[n] * (double)x[n];
      b += (double)x[n + lag] * (double)x[n + lag];
    }
    return sum / std::sqrt(std::max(1.0e-30, a * b));
  };

  size_t best = lo;
  double bestValue = -2.0;
  for (size_t lag = lo; lag <= hi; ++lag)
    if (const auto v = corr(lag); v > bestValue) {
      bestValue = v;
      best = lag;
    }

  const auto before = corr(best - 1), after = corr(best + 1);
  const auto bend = before - 2.0 * bestValue + after;
  const auto shift =
      std::abs(bend) > 1.0e-12 ? 0.5 * (before - after) / bend : 0.0;
  return rate / ((double)best + shift);
}

/// The string the noise channel strikes: in tune, ringing for as long as
/// DECAY says, following a pitch that moves, quiet outside the range it can
/// be tuned to, and as loud as the noise that breathes into it.
/// The resonator's strings follow STRETCH. Two allpasses in each loop spread
/// a string's overtones the way the stiff-string law spreads the partials, so
/// a stretched partial still finds its string.
void testStiffStrings() {
  section("Stiff strings");

  constexpr double sr = 48000.0;

  // A string rung by one impulse and left, with its top left whole, so its
  // modes stay sharp.
  const auto ring = [&](double hz, double stiffness, bool stiffable,
                        int samples) {
    KarplusString s;
    s.setStiffable(stiffable);
    s.prepare(sr, 20.0);
    std::vector<float> out((size_t)samples);
    for (int n = 0; n < samples; n += 256) {
      s.setBlock(hz, 20.0, 0.0f, -1.0f, 256, stiffness);
      for (int i = 0; i < 256 && n + i < samples; ++i)
        out[(size_t)(n + i)] = s.tick(n + i == 0 ? 1.0f : 0.0f);
    }
    return out;
  };

  // Where a mode near `near` really is: the loudest point of a Hann-windowed
  // transform within 40 cents of it, a cent apart, refined by a parabola.
  const auto peakNear = [&](const std::vector<float> &x, double near) {
    const auto power = [&](double hz) {
      const double w = 6.283185307179586 * hz / sr;
      const double c = 2.0 * std::cos(w);
      double s1 = 0.0, s2 = 0.0;
      const auto len = x.size();
      for (size_t n = 0; n < len; ++n) {
        const double hann =
            0.5 - 0.5 * std::cos(6.283185307179586 * (double)n / (double)len);
        const double s0 = (double)x[n] * hann + c * s1 - s2;
        s2 = s1;
        s1 = s0;
      }
      return std::log(s1 * s1 + s2 * s2 - c * s1 * s2 + 1.0e-30);
    };

    int best = -40;
    double bestPower = -1.0e300;
    std::vector<double> p(81);
    for (int cents = -40; cents <= 40; ++cents) {
      p[(size_t)(cents + 40)] = power(near * std::exp2(cents / 1200.0));
      if (p[(size_t)(cents + 40)] > bestPower) {
        bestPower = p[(size_t)(cents + 40)];
        best = cents;
      }
    }

    if (best == -40 || best == 40)
      return near * std::exp2(best / 1200.0);

    const auto a = p[(size_t)(best + 39)], b = p[(size_t)(best + 40)],
               c = p[(size_t)(best + 41)];
    const auto shift = 0.5 * (a - c) / (a - 2.0 * b + c);
    return near * std::exp2((best + shift) / 1200.0);
  };

  // How far the string's modes up to `last` are from where the law moves
  // them, worst first. Measured against the plain string's own modes, so
  // what the loop does to the series at zero stiffness, which the lowpass
  // and the interpolation both do a little at the top, is left out, and only
  // what stiffness adds is judged.
  const auto worstCents = [&](double hz, double stretch, double stiffness,
                              int last) {
    const auto plain = ring(hz, 0.0, true, 1 << 16);
    const auto x = ring(hz, stiffness, true, 1 << 16);
    const auto b = stiffnessFor(stretch);
    double worst = 0.0;
    for (int k = 1; k <= last; ++k) {
      const auto ratio = std::sqrt(1.0 + b * (double)(k * k));
      const auto own = peakNear(plain, (double)k * hz);
      const auto law = own * ratio;
      worst =
          std::max(worst, std::abs(1200.0 * std::log2(peakNear(x, law) / law)));
    }
    return worst;
  };

  // ---- at zero stiffness, exactly the plain string --------------------------
  {
    const auto plain = ring(220.0, 0.0, false, 20000);
    const auto stiffable = ring(220.0, 0.0, true, 20000);
    check(plain == stiffable,
          "with no stiffness the loop rings exactly as the plain string does, "
          "sample for sample");
  }

  // ---- the allpasses go in and out of the loop cleanly ---------------------
  //
  // They are only there while a string is stiff. A vanishingly small
  // stiffness puts them in and taking it away takes them out, and the string
  // has to carry on exactly as before. Moving the line by the wrong amount
  // would put it a whole wave out.
  {
    const auto driven = [&](bool tiny) {
      KarplusString s;
      s.setStiffable(true);
      s.prepare(sr, 20.0);
      std::vector<float> out;
      for (int block = 0; block < 60; ++block) {
        const bool in = tiny && block >= 20 && block < 40;
        s.setBlock(220.0, 4.0, 0.25f, -1.0f, 256,
                   in ? stiffnessFor(1.0e-6) : 0.0);
        for (int n = 0; n < 256; ++n)
          out.push_back(
              s.tick(0.01f * (float)std::sin(6.283185307179586 * 331.0 *
                                             (double)(block * 256 + n) / sr)));
      }
      return out;
    };

    const auto plain = driven(false);
    const auto through = driven(true);
    float worst = 0.0f, peak = 0.0f;
    for (size_t n = 0; n < plain.size(); ++n) {
      worst = std::max(worst, std::abs(plain[n] - through[n]));
      peak = std::max(peak, std::abs(plain[n]));
    }
    check(worst < 1.0e-6f * peak,
          "the allpasses go into the loop and out again without a trace (" +
              std::to_string(worst / peak) + " of the level)");
  }

  // ---- with it, the modes sit where the law puts the partials ---------------
  {
    const auto b24 = stiffnessFor(24.0);
    const auto stiff = worstCents(220.0, 24.0, b24, 16);
    const auto plain = worstCents(220.0, 24.0, 0.0, 16);

    check(stiff < 0.5 && plain > 5.0,
          "at 24 cents of STRETCH the first sixteen modes of A3 are within "
          "half a cent of the partials, where the plain string misses by " +
              std::to_string(plain) + " (" + std::to_string(stiff) + ")");

    const auto high = worstCents(1046.5, 24.0, b24, 16);
    // Its sixteenth mode is near 17 kHz, where the interpolation's own delay
    // starts to bend and the fit, which takes it as flat, is a little out.
    check(high < 1.0,
          "and on C6, whose sixteenth mode is near 17 kHz, within a cent (" +
              std::to_string(high) + ")");

    const auto b80 = stiffnessFor(80.0);
    const auto far = worstCents(220.0, 80.0, b80, 16);
    check(far < 3.0,
          "and at 80 cents within three (" + std::to_string(far) + ")");

    // Squeezed, where an allpass can only help where little is needed.
    const auto bLess = stiffnessFor(-3.0);
    const auto squeezed = worstCents(1046.5, -3.0, bLess, 16);
    const auto unsqueezed = worstCents(1046.5, -3.0, 0.0, 16);
    check(squeezed < unsqueezed && squeezed < 0.5,
          "pulled in, a high string follows too (" + std::to_string(squeezed) +
              " cents, against " + std::to_string(unsqueezed) + " without)");
  }

  // ---- so a stretched partial rings its string ------------------------------
  //
  // The twelfth partial of A3 at 24 cents of STRETCH, played into the
  // resonator with A3's string free. What comes back is what matters.
  {
    const auto wet = [&](double stiffness) {
      const auto owner = std::make_unique<SympatheticStrings>();
      auto &strings = *owner;
      strings.prepare(sr);

      ResonatorParams rp;
      rp.mode = ResonatorMode::Octave;
      rp.mix = 1.0f;
      rp.decaySeconds = 4.0f;
      rp.damping = 0.0f;

      SympatheticStrings::Plan plan;
      const auto s = (size_t)SympatheticStrings::stringOf(57);
      plan.hz[s] = 220.0;
      plan.free[s] = true;
      plan.stiffness = stiffness;

      const auto b = stiffnessFor(24.0);
      const auto hz = 12.0 * 220.0 * std::sqrt(1.0 + b * 144.0);

      std::vector<float> l(512), r(512);
      double energy = 0.0;
      for (int block = 0; block < 400; ++block) {
        for (int n = 0; n < 512; ++n)
          l[(size_t)n] = r[(size_t)n] =
              0.1f * (float)std::sin(6.283185307179586 * hz *
                                     (double)(block * 512 + n) / sr);
        strings.process(l.data(), r.data(), 512, rp, plan);
        if (block >= 200)
          for (float x : l)
            energy += (double)x * (double)x;
      }
      return energy;
    };

    const auto stiff = wet(stiffnessFor(24.0));
    const auto plain = wet(0.0);
    check(stiff > 10.0 * plain,
          "a stretched partial rings its string far more once the string is "
          "as stiff (" +
              std::to_string(10.0 * std::log10(stiff / plain)) + " dB more)");
  }

  // ---- moving STRETCH under a ringing string is smooth ----------------------
  //
  // Driven by a steady sine at its own pitch, a string's output is as smooth
  // as the sine, whose second difference is tiny. A step in the loop, where
  // STRETCH moves, would stand far above it.
  {
    KarplusString s;
    s.setStiffable(true);
    s.prepare(sr, 20.0);
    std::vector<float> out;
    for (int block = 0; block < 60; ++block) {
      const auto stretch = block < 20 ? 0.0 : block < 40 ? 24.0 : 180.0;
      s.setBlock(220.0, 4.0, 0.25f, -1.0f, 256, stiffnessFor(stretch));
      for (int n = 0; n < 256; ++n)
        out.push_back(
            s.tick(0.01f * (float)std::sin(6.283185307179586 * 220.0 *
                                           (double)(block * 256 + n) / sr)));
    }

    float atMove = 0.0f, elsewhere = 0.0f, peak = 0.0f;
    for (size_t n = 10 * 256; n < out.size(); ++n) {
      const auto bend = std::abs(out[n] - 2.0f * out[n - 1] + out[n - 2]);
      const auto block = n / 256;
      peak = std::max(peak, std::abs(out[n]));
      if (block == 20 || block == 40)
        atMove = std::max(atMove, bend);
      else
        elsewhere = std::max(elsewhere, bend);
    }

    check(atMove <= 2.0f * elsewhere && elsewhere < 0.01f * peak,
          "moving STRETCH under a ringing string changes it without a step "
          "(the sharpest bend where it moves " +
              std::to_string(atMove / peak) + " of the level, elsewhere " +
              std::to_string(elsewhere / peak) + ")");
  }
}

void testKarplusString() {
  section("The string in the noise channel");

  std::mt19937 rng(11);
  std::uniform_real_distribution<float> white(-1.0f, 1.0f);

  // Struck with a short burst and left to ring.
  const auto pluck = [&](KarplusString &string, double rate, double hz,
                         double decay, float damp, double seconds) {
    const auto n = (size_t)(seconds * rate);
    std::vector<float> out(n);
    const auto burst = (size_t)(0.004 * rate);
    for (size_t i = 0; i < n; i += 32) {
      const auto len = (int)std::min<size_t>(32, n - i);
      string.setBlock(hz, decay, damp, 0.0f, len);
      for (size_t k = i; k < i + (size_t)len; ++k)
        out[k] = string.tick(k < burst ? white(rng) : 0.0f);
    }
    return out;
  };

  // ---- in tune --------------------------------------------------------------
  double worst = 0.0;
  std::string worstCase;
  for (const double rate : {44100.0, 48000.0, 96000.0})
    for (const double hz : {55.0, 110.0, 261.6, 440.0, 1000.0})
      for (const float damp : {0.0f, 0.5f, 1.0f}) {
        KarplusString string;
        string.prepare(rate);
        const auto out = pluck(string, rate, hz, 3.0, damp, 0.5);
        const auto from = (size_t)(0.1 * rate);
        const auto measured =
            pitchNear(out, from, (size_t)(0.25 * rate), rate, hz);
        const auto cents = std::abs(1200.0 * std::log2(measured / hz));
        if (cents > worst) {
          worst = cents;
          worstCase = std::to_string((int)hz) + " Hz at " +
                      std::to_string((int)rate) + ", damp " +
                      std::to_string(damp);
        }
      }
  check(worst < 1.0, "the string is in tune at every pitch, rate and damping "
                     "(worst " +
                         std::to_string(worst) + " cents, " + worstCase + ")");

  // ---- rings as long as DECAY says ------------------------------------------
  {
    const double rate = 48000.0, decay = 1.0;
    bool asLong = true;
    std::string readings;
    // High as well as low, since the damping costs a high note far more of
    // its fundamental each second than a low one.
    for (const auto &[hz, damp] :
         {std::pair{110.0, 0.0f}, std::pair{110.0, 1.0f},
          std::pair{880.0, 1.0f}}) {
      KarplusString string;
      string.prepare(rate);
      const auto out = pluck(string, rate, hz, decay, damp, 1.2);

      const auto level = [&](double at) {
        double sum = 0.0;
        const auto from = (size_t)(at * rate), count = (size_t)(0.05 * rate);
        for (size_t k = from; k < from + count; ++k)
          sum += (double)out[k] * (double)out[k];
        return std::sqrt(sum / (double)count);
      };

      // Late enough that the upper harmonics, which die faster, are gone.
      const auto dB = 20.0 * std::log10(level(0.9) / level(0.4));
      const auto t60 = -60.0 * 0.5 / dB;
      readings += std::to_string(t60) + " ";
      asLong &= t60 > 0.85 * decay && t60 < 1.15 * decay;
    }
    check(asLong, "and rings for the time DECAY says, bright or dark (" +
                      readings + "s)");
  }

  // ---- follows a pitch that moves -------------------------------------------
  {
    const double rate = 48000.0;
    KarplusString string;
    string.prepare(rate);
    const auto n = (size_t)(1.0 * rate);
    std::vector<float> out(n);
    bool finite = true;
    for (size_t i = 0; i < n; i += 32) {
      // A breath held under an octave's slide up and back down, then held.
      const auto t = (double)i / rate;
      const auto hz = t < 0.4   ? 220.0 * std::exp2(t / 0.4)
                      : t < 0.6 ? 440.0
                                : 440.0;
      string.setBlock(hz, 0.5, 0.4f, 0.25f, 32);
      for (size_t k = i; k < i + 32 && k < n; ++k) {
        out[k] = string.tick(0.2f * white(rng));
        finite &= std::isfinite(out[k]) && std::abs(out[k]) < 4.0f;
      }
    }
    const auto measured =
        pitchNear(out, (size_t)(0.7 * rate), (size_t)(0.2 * rate), rate, 440.0);
    check(finite && std::abs(1200.0 * std::log2(measured / 440.0)) < 3.0,
          "it follows a slide an octave up, and lands in tune (" +
              std::to_string(measured) + " Hz)");
  }

  // ---- faded outside the range it can be tuned to ---------------------------
  {
    const double rate = 48000.0;
    const auto audibleAt = [&](double hz) {
      KarplusString string;
      string.prepare(rate);
      string.setBlock(hz, 1.0, 0.4f, 0.25f, 32);
      return string.audibility();
    };
    check(exactly(audibleAt(440.0), 1.0f) && exactly(audibleAt(1500.0), 1.0f),
          "it is heard where the loop is long enough to tune");
    check(exactly(audibleAt(rate / 6.0), 0.0f) && exactly(audibleAt(5.0), 0.0f),
          "and gone where it is not, at the top and below the lowest string");
    const auto between = audibleAt(rate / 16.0);
    check(between > 0.0f && between < 1.0f,
          "with a fade between (" + std::to_string(between) + ")");
  }

  // ---- a pluck keeps what it was struck with --------------------------------
  {
    const double rate = 48000.0;
    std::vector<double> rings;
    std::string readings;
    for (const double decay : {0.3, 1.5, 5.0}) {
      KarplusString string;
      string.prepare(rate);
      const auto n = (size_t)(0.04 * rate), burst = (size_t)(0.01 * rate);
      double in = 0.0, ring = 0.0;
      size_t counted = 0;
      for (size_t i = 0; i < n; i += 32) {
        string.setBlock(220.0, decay, 0.4f, 0.25f, 32);
        for (size_t k = i; k < i + 32; ++k) {
          const auto x = k < burst ? white(rng) : 0.0f;
          in += (double)x * x;
          const auto y = string.tick(x);
          // Just after the burst, before a short decay has had time to tell.
          if (k >= (size_t)(0.012 * rate) && k < (size_t)(0.03 * rate)) {
            ring += (double)y * y;
            ++counted;
          }
        }
      }
      const auto under =
          10.0 * std::log10((in / (double)burst) / (ring / (double)counted));
      rings.push_back(under);
      readings += std::to_string(under) + " ";
    }
    const auto [lo, hi] = std::minmax_element(rings.begin(), rings.end());
    check(*hi < 12.0 && *hi - *lo < 4.0,
          "a pluck rings at about the level of the noise that struck it, "
          "however long DECAY lets it ring (" +
              readings + "dB under)");
  }

  // ---- and builds up when it is breathed into -------------------------------
  {
    const double rate = 48000.0;
    std::vector<double> ratios;
    bool bounded = true;
    for (const double decay : {0.1, 1.0, 5.0}) {
      KarplusString string;
      string.prepare(rate);
      double in = 0.0, out = 0.0;
      const auto n = (size_t)(3.0 * rate);
      for (size_t i = 0; i < n; i += 32) {
        string.setBlock(220.0, decay, 0.0f, 0.5f, 32);
        for (size_t k = 0; k < 32; ++k) {
          const auto x = 0.3f * white(rng);
          const auto y = string.tick(x);
          bounded &= std::isfinite(y) && std::abs(y) < 4.0f;
          if (i > n / 2) {
            in += (double)x * x;
            out += (double)y * y;
          }
        }
      }
      ratios.push_back(std::sqrt(out / in));
    }
    check(bounded && ratios[0] < ratios[1] && ratios[1] < ratios[2] &&
              ratios[2] < 10.0,
          "breathed into steadily it builds up more the longer it rings, and "
          "stays bounded (" +
              std::to_string(ratios[0]) + ", " + std::to_string(ratios[1]) +
              ", " + std::to_string(ratios[2]) + ")");
  }

  // ---- in the noise channel -------------------------------------------------
  const double sr = 48000.0;
  const auto channel = [&](float amount, float bend, bool letGo) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    auto p = makeFlatParams(0.0f);
    // Every partial silent and its envelope gone within a few milliseconds,
    // so the string alone is keeping the voice alive.
    for (auto &o : p.osc) {
      o.volume = 0.0f;
      o.decay = 0.01f;
      o.sustain = 0.0f;
      o.offLevel = 0.0f;
    }
    p.noise.volume = 0.6f;
    p.noise.velAmount = 0.0f;
    p.noise.attack = 0.001f;
    p.noise.decay = 0.01f;
    p.noise.sustain = 0.0f;
    p.noise.release = 0.05f;
    p.noise.stringAmount = amount;
    p.noise.stringDecay = 2.0f;
    p.noise.stringDamp = 0.3f;
    p.noise.stringPoint = 0.1f;
    p.global.bendSemitones = bend;

    engine.noteOn(57, 1.0f, p); // A3, 220 Hz
    const auto n = (size_t)(0.6 * sr);
    std::vector<float> l(n), r(n);

    // In blocks the size a host hands over, since whether a voice is still
    // alive is decided between them.
    bool letGone = false;
    for (size_t done = 0; done < n; done += 512) {
      if (letGo && !letGone && done >= n / 2) {
        engine.noteOff(57);
        letGone = true;
      }
      const auto len = (int)std::min<size_t>(512, n - done);
      engine.render(l.data() + done, r.data() + done, len, p);
    }
    return l;
  };

  const auto rms = [](const std::vector<float> &x, double from, double to) {
    double sum = 0.0;
    const auto a = (size_t)(from * 48000.0), b = (size_t)(to * 48000.0);
    for (size_t k = a; k < b; ++k)
      sum += (double)x[k] * (double)x[k];
    return std::sqrt(sum / (double)(b - a));
  };

  const auto plain = channel(0.0f, 0.0f, false);
  const auto strung = channel(1.0f, 0.0f, false);
  const auto bent = channel(1.0f, 2.0f, false);
  const auto damped = channel(1.0f, 0.0f, true);

  check(rms(plain, 0.15, 0.25) < 1.0e-6 && rms(strung, 0.15, 0.25) > 1.0e-3,
        "a burst of noise that has ended leaves the string ringing");

  const auto played =
      pitchNear(strung, (size_t)(0.1 * sr), (size_t)(0.15 * sr), sr, 220.0);
  const auto bentTo = pitchNear(bent, (size_t)(0.1 * sr), (size_t)(0.15 * sr),
                                sr, 220.0 * std::exp2(2.0 / 12.0));
  check(std::abs(1200.0 * std::log2(played / 220.0)) < 2.0,
        "at the note's pitch (" + std::to_string(played) + " Hz)");
  check(std::abs(1200.0 * std::log2(bentTo / (220.0 * std::exp2(2.0 / 12.0)))) <
            2.0,
        "and follows the pitch wheel (" + std::to_string(bentTo) + " Hz)");

  check(rms(damped, 0.45, 0.5) < 0.1 * rms(strung, 0.45, 0.5),
        "letting the key go damps it over the channel's release");
}

/// The strings left unplayed: which ones sound, tuned where, with whose
/// dampers up, and what they do to the sound.
/// The sostenuto pedal holds the keys that were down when it went down, and
/// those alone. With the resonator in Piano a string is free while its note
/// is held, by its key or by a pedal, so the plan shows which notes are held.
void testSostenutoPedal() {
  section("Sostenuto pedal");

  constexpr double sr = 48000.0;
  using Strings = SympatheticStrings;

  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;
  engine.prepare(sr);

  // Every release short, since a voice lasts until all its channels have
  // finished, at any level.
  auto p = makeFlatParams(0.0f);
  p.osc[0].volume = 0.5f;
  for (auto &o : p.osc)
    o.release = 0.03f;
  p.noise.release = 0.02f;
  p.global.masterGain = 1.0f;
  p.global.safetyClip = false;
  p.resonator.mode = ResonatorMode::Piano;

  std::vector<float> l(512), r(512);
  const auto render = [&](int blocks) {
    for (int b = 0; b < blocks; ++b)
      engine.render(l.data(), r.data(), 512, p);
  };

  // Long enough for a 30 ms release to finish, with room to spare.
  const auto settle = [&] { render(20); };

  const auto held = [&](int key) {
    return (bool)engine.planStrings(p).free[(size_t)Strings::stringOf(key)];
  };
  const auto sounding = [&] { return engine.getActiveVoiceCount(); };

  // ---- it holds the key that was down, and lets one played after go --------
  {
    engine.noteOn(60, 1.0f, p);
    render(2);
    engine.setSostenutoPedal(true);
    engine.noteOff(60);
    engine.noteOn(64, 1.0f, p);
    render(2);
    engine.noteOff(64);
    settle();

    check(held(60) && !held(64) && sounding() == 1,
          "a key down when the pedal goes down holds after it comes up, and "
          "one played after the pedal does not (" +
              std::to_string(sounding()) + " sounding)");

    engine.setSostenutoPedal(false);
    settle();
    check(!held(60) && sounding() == 0,
          "and lifting the pedal lets it go and damps its string");
  }

  // ---- a note only the sustain pedal holds stays uncaught ------------------
  {
    engine.setSustainPedal(true);
    engine.noteOn(60, 1.0f, p);
    render(2);
    engine.noteOff(60);
    engine.setSostenutoPedal(true);
    engine.setSustainPedal(false);
    settle();

    check(!held(60) && sounding() == 0,
          "a note held only by the sustain pedal is not caught, so it goes "
          "when that pedal comes up");
    engine.setSostenutoPedal(false);

    // Where it shows: played again while both pedals are down, then let go
    // once the sustain pedal is up, an uncaught note goes, where a caught one
    // would hold.
    engine.setSustainPedal(true);
    engine.noteOn(62, 1.0f, p);
    render(2);
    engine.noteOff(62);
    engine.setSostenutoPedal(true);
    engine.noteOn(62, 1.0f, p);
    render(2);
    engine.setSustainPedal(false);
    engine.noteOff(62);
    settle();

    check(!held(62) && sounding() == 0,
          "and played again under the sostenuto pedal it still is not");
    engine.setSostenutoPedal(false);
    settle();
  }

  // ---- with both down, lifting the sustain pedal leaves what it caught ------
  {
    engine.noteOn(60, 1.0f, p);
    render(2);
    engine.setSostenutoPedal(true);
    engine.setSustainPedal(true);
    engine.noteOn(64, 1.0f, p);
    render(2);
    engine.noteOff(60);
    engine.noteOff(64);
    render(2);
    engine.setSustainPedal(false);
    settle();

    check(held(60) && !held(64) && sounding() == 1,
          "with both pedals down, lifting the sustain pedal lets go of what "
          "only it held and keeps what the sostenuto pedal caught");

    engine.setSostenutoPedal(false);
    settle();
    check(sounding() == 0, "until that comes up too");
  }

  // ---- the sustain pedal takes over a note when the sostenuto pedal lifts ---
  {
    engine.noteOn(60, 1.0f, p);
    render(2);
    engine.setSostenutoPedal(true);
    engine.noteOff(60);
    render(2);
    engine.setSustainPedal(true);
    engine.setSostenutoPedal(false);
    settle();

    check(held(60) && sounding() == 1,
          "a caught note whose key is up stays when the sostenuto pedal lifts "
          "under the sustain pedal");

    engine.setSustainPedal(false);
    settle();
    check(!held(60) && sounding() == 0, "and goes when that lifts");
  }

  // ---- under MPE the processor says which zones are sustained ---------------
  {
    engine.noteOnPerNote(2, 60, 1.0f, p);
    engine.noteOnPerNote(3, 64, 1.0f, p);
    render(2);
    engine.setSostenutoPedal(true);
    engine.noteOffPerNote(2, 60);
    engine.noteOffPerNote(3, 64);
    render(2);

    // Channel 2's zone has its sustain pedal down, channel 3's up.
    engine.setZoneSustainDepth(1u << 2, 1.0f);
    engine.setSostenutoPedal(false, 1u << 2);
    settle();
    check(held(60) && !held(64) && sounding() == 1,
          "under MPE a note passes to the sustain pedal only if its own "
          "zone's is down");

    engine.releaseHeldBySustain(1u << 3);
    settle();
    check(held(60), "and another zone's pedal coming up does not touch it");

    engine.setZoneSustainDepth(1u << 2, 0.0f);
    engine.releaseHeldBySustain(1u << 2);
    settle();
    check(!held(60) && sounding() == 0, "while its own zone's does");
  }

  // ---- played again under the pedal, a caught key stays caught -------------
  {
    engine.noteOn(60, 1.0f, p);
    render(2);
    engine.setSostenutoPedal(true);
    engine.noteOff(60);
    render(2);
    engine.noteOn(60, 1.0f, p);
    render(2);
    const auto once = sounding();
    engine.noteOff(60);
    settle();

    check(once == 1 && held(60) && sounding() == 1,
          "a caught key played again sounds once, and still holds after it "
          "comes up (" +
              std::to_string(once) + " voice)");

    engine.setSostenutoPedal(false);
    settle();
  }

  // ---- down with every key up, its catch stays empty ------------------------
  {
    engine.setSostenutoPedal(true);
    engine.noteOn(60, 1.0f, p);
    render(2);
    engine.noteOff(60);
    settle();
    check(!held(60) && sounding() == 0,
          "down with no key held, it catches nothing");

    // A continuous pedal sends more values on the way down. They must leave
    // the catch as it is.
    engine.noteOn(62, 1.0f, p);
    render(2);
    engine.setSostenutoPedal(true);
    engine.noteOff(62);
    settle();
    check(!held(62) && sounding() == 0,
          "and a second value above the middle does not catch again");

    engine.setSostenutoPedal(false);
  }

  // ---- the panics let go
  // -----------------------------------------------------
  {
    engine.noteOn(60, 1.0f, p);
    render(2);
    engine.setSostenutoPedal(true);
    engine.noteOff(60);
    engine.allNotesOff();
    settle();

    check(!engine.isSostenutoDown() && sounding() == 0,
          "All Notes Off lets go of what it holds and lifts it");

    engine.noteOn(60, 1.0f, p);
    render(2);
    engine.setSostenutoPedal(true);
    engine.allSoundOff();
    check(!engine.isSostenutoDown() && sounding() == 0,
          "and so does All Sound Off");

    // The panic clears every caught note.
    engine.noteOn(60, 1.0f, p);
    render(2);
    engine.setSostenutoPedal(true);
    engine.setSostenutoPedal(false);
    engine.noteOff(60);
    settle();
    check(sounding() == 0, "and nothing it caught before is held after");
  }

  // ---- a stolen voice forgets it was caught ---------------------------------
  {
    engine.setPolyphony(1);
    engine.noteOn(60, 1.0f, p);
    render(2);
    engine.setSostenutoPedal(true);
    engine.noteOn(64, 1.0f, p); // takes 60's voice
    render(2);
    engine.noteOff(64);
    settle();

    check(!held(64) && sounding() == 0,
          "a note on a voice taken from a caught one is not caught itself");

    engine.setSostenutoPedal(false);
    engine.setPolyphony(16);
    engine.allSoundOff();
  }
}

/// Half-pedalling. A note the sustain pedal holds fades at a share of its
/// release rate set by how far down the pedal is, between holding, at the
/// bottom of the pedal's travel, and its own release, at the top. The
/// resonator's dampers rest on their strings as far as the pedal is up.
void testHalfPedal() {
  section("Half-pedalling");

  constexpr double sr = 48000.0;
  constexpr int kBlock = 512;
  using Strings = SympatheticStrings;

  // The pedal's travel: 0 and 127 are up and down exactly, as an on/off
  // pedal sends them, and between the ends it rises evenly.
  check(exactly(SynthEngine::sustainDepthFor(0), 0.0f) &&
            exactly(SynthEngine::sustainDepthFor(SynthEngine::kPedalUpTo),
                    0.0f) &&
            SynthEngine::sustainDepthFor(SynthEngine::kPedalUpTo + 1) > 0.0f &&
            std::abs(SynthEngine::sustainDepthFor(64) - 0.5f) < 1.0e-6f &&
            exactly(SynthEngine::sustainDepthFor(SynthEngine::kPedalDownFrom),
                    1.0f) &&
            exactly(SynthEngine::sustainDepthFor(127), 1.0f),
        "CC 64 at 0 is up and at 127 all the way down, with 64 half way");

  check(exactly(SynthEngine::pedalFadeRate(1.0f), 0.0f) &&
            exactly(SynthEngine::pedalFadeRate(0.0f), 1.0f) &&
            SynthEngine::pedalFadeRate(0.75f) <
                SynthEngine::pedalFadeRate(0.25f),
        "all the way down holds, and the less it is down the faster a note "
        "fades, up to its own release");

  // One partial, held at full sustain, released over 100 ms.
  auto p = makeFlatParams(0.0f);
  p.osc[0].volume = 0.5f;
  for (auto &o : p.osc)
    o.release = 0.1f;
  p.noise.release = 0.1f;
  p.global.masterGain = 1.0f;
  p.global.safetyClip = false;

  // Each block's peak, from a note struck and let go under a pedal at
  // `depth`, `blocks` long after its key comes up.
  const auto afterKeyUp =
      [&](float depth, int blocks,
          const std::function<void(SynthEngine &, int)> &during = {}) {
        const auto owner = std::make_unique<SynthEngine>();
        auto &e = *owner;
        e.prepare(sr);
        std::vector<float> l(kBlock), r(kBlock);
        std::vector<float> peaks;

        const auto block = [&] {
          e.render(l.data(), r.data(), kBlock, p);
          float peak = 0.0f;
          for (int n = 0; n < kBlock; ++n)
            peak = std::max(peak, std::abs(l[(size_t)n]));
          return peak;
        };

        e.noteOn(69, 1.0f, p);
        for (int b = 0; b < 10; ++b)
          block();

        if (depth >= 0.0f)
          e.setSustainDepth(depth);
        e.noteOff(69);

        for (int b = 0; b < blocks; ++b) {
          if (during)
            during(e, b);
          peaks.push_back(block());
        }

        return peaks;
      };

  // When the peaks first fall 40 dB under where they started, in blocks, or
  // -1 if they never do.
  const auto fortyDown = [](const std::vector<float> &peaks) {
    for (size_t b = 0; b < peaks.size(); ++b)
      if (peaks[b] < peaks[0] * 0.01f)
        return (int)b;
    return -1;
  };

  const auto noPedal = afterKeyUp(-1.0f, 400);
  const auto upAtNought = afterKeyUp(0.0f, 400);
  const auto down = afterKeyUp(1.0f, 400);

  check(noPedal == upAtNought,
        "a pedal at nought lets a note go exactly as no pedal does");
  check(std::abs(down.back() - down.front()) < down.front() * 1.0e-3f &&
            down.front() > 0.1f,
        "all the way down it holds a note at its level, as before (" +
            std::to_string(down.front()) + " to " +
            std::to_string(down.back()) + ")");

  // Part way down, it fades over the release time divided by the share of
  // the release rate the depth gives. 40 dB is 99% of the way, which is what
  // a release time covers.
  {
    const double blockSeconds = kBlock / sr;
    const int release = fortyDown(noPedal);
    int last = release;
    bool slower = true, onTime = true;
    std::string seen;

    for (const float depth : {0.25f, 0.5f, 0.75f}) {
      const auto when = fortyDown(afterKeyUp(depth, 2000));
      const auto expected =
          0.1 / (double)SynthEngine::pedalFadeRate(depth) / blockSeconds;

      slower &= when > last;
      onTime &= when > 0 && std::abs((double)when - expected) < 0.1 * expected;
      last = when;
      seen += std::to_string(when) + " ";
    }

    check(release > 0 && slower,
          "the further down, the longer a note takes to fade, and never "
          "quicker than its release (" +
              std::to_string(release) + " blocks with no pedal, then " + seen +
              ")");
    check(onTime, "each in the time its depth gives, within a tenth");
  }

  // Moved while a note fades, it changes the rate from there smoothly, and
  // back all the way down it holds the note where it has got to. A step shows
  // as one block's fall standing outside the falls either side of it.
  {
    const auto moved = afterKeyUp(0.5f, 60, [](SynthEngine &e, int b) {
      if (b == 10)
        e.setSustainDepth(0.9f);
      if (b == 30)
        e.setSustainDepth(1.0f);
    });

    const auto fall = [&moved](int b) {
      return moved[(size_t)b] / moved[(size_t)b - 1];
    };
    const auto between = [&](int b) {
      return fall(b) >= std::min(fall(b - 2), fall(b + 2)) - 0.005f &&
             fall(b) <= std::max(fall(b - 2), fall(b + 2)) + 0.005f;
    };

    bool neverUp = true;
    for (int b = 1; b < 60; ++b)
      neverUp &= fall(b) <= 1.0001f;

    check(between(10) && between(11) && between(30) && between(31) && neverUp,
          "moving it while a note fades changes the rate without a step, "
          "and never brings the note back up (falls " +
              std::to_string(fall(9)) + ", " + std::to_string(fall(11)) + ", " +
              std::to_string(fall(13)) + ")");
    check(fall(20) > fall(5) &&
              std::abs(moved[59] - moved[40]) < moved[40] * 1.0e-3f,
          "further down it fades more slowly, and all the way down it holds "
          "the note where it had got to");

    const auto lifted = afterKeyUp(0.5f, 120, [](SynthEngine &e, int b) {
      if (b == 10)
        e.setSustainDepth(0.0f);
    });

    int gone = -1;
    for (size_t b = 10; b < lifted.size() && gone < 0; ++b)
      if (lifted[b] < lifted[9] * 0.01f)
        gone = (int)b - 10;

    check(lifted[10] <= lifted[9] && gone > 0 &&
              std::abs(gone - fortyDown(noPedal)) <= 2,
          "and lifted all the way it lets the note go from where it was, "
          "over its own release (" +
              std::to_string(gone) + " blocks against " +
              std::to_string(fortyDown(noPedal)) + ")");
  }

  // Sample by sample, the fade is a ramp. A sine's second difference is
  // (2 pi f / rate) squared of its amplitude, about 0.3% at 440 Hz, and a step
  // of a few percent at a block boundary stands far above that. A block's
  // peak would hide it.
  {
    const auto owner = std::make_unique<SynthEngine>();
    auto &e = *owner;
    e.prepare(sr);
    std::vector<float> l(kBlock), r(kBlock), out;

    e.noteOn(69, 1.0f, p);
    for (int b = 0; b < 10; ++b)
      e.render(l.data(), r.data(), kBlock, p);
    e.setSustainDepth(0.5f);
    e.noteOff(69);

    for (int b = 0; b < 30; ++b) {
      if (b == 15)
        e.setSustainDepth(0.8f);
      e.render(l.data(), r.data(), kBlock, p);
      out.insert(out.end(), l.begin(), l.end());
    }

    float peak = 0.0f, bend = 0.0f;
    for (size_t n = 2; n < out.size(); ++n) {
      peak = std::max(peak, std::abs(out[n]));
      bend = std::max(bend, std::abs(out[n] - 2.0f * out[n - 1] + out[n - 2]));
    }

    const auto sine = std::pow(6.283185307179586 * 440.0 / sr, 2.0);
    check(bend < 2.0 * sine * peak,
          "and sample by sample the fade has no step in it (" +
              std::to_string(bend / peak) + " of the peak, a sine alone " +
              std::to_string(sine) + ")");
  }

  // A note the sostenuto pedal holds stays out of the sustain pedal's fade.
  {
    const auto owner = std::make_unique<SynthEngine>();
    auto &e = *owner;
    e.prepare(sr);
    std::vector<float> l(kBlock), r(kBlock);
    e.noteOn(69, 1.0f, p);
    for (int b = 0; b < 10; ++b)
      e.render(l.data(), r.data(), kBlock, p);
    e.setSostenutoPedal(true);
    e.setSustainDepth(0.3f);
    e.noteOff(69);
    float first = 0.0f, last = 0.0f;
    for (int b = 0; b < 200; ++b) {
      e.render(l.data(), r.data(), kBlock, p);
      float peak = 0.0f;
      for (float x : l)
        peak = std::max(peak, std::abs(x));
      (b == 0 ? first : last) = peak;
    }
    check(std::abs(last - first) < first * 1.0e-3f,
          "a note the sostenuto pedal caught holds under a half pedal");
  }

  // Under MPE each zone's pedal fades its own notes.
  {
    const auto owner = std::make_unique<SynthEngine>();
    auto &e = *owner;
    e.prepare(sr);
    std::vector<float> l(kBlock), r(kBlock);

    e.setZoneSustainDepth(1u << 2, 0.5f);
    e.setZoneSustainDepth(1u << 3, 1.0f);
    e.noteOnPerNote(2, 60, 1.0f, p);
    e.noteOnPerNote(3, 64, 1.0f, p);
    for (int b = 0; b < 10; ++b)
      e.render(l.data(), r.data(), kBlock, p);

    // The parser holds the notes and says so.
    e.holdByPedal(2, 60, 1.0f);
    e.holdByPedal(3, 64, 1.0f);
    for (int b = 0; b < 600; ++b)
      e.render(l.data(), r.data(), kBlock, p);

    check(e.getActiveVoiceCount() == 1 && e.frequencyOfNote(64) > 0.0 &&
              e.frequencyOfNote(60) <= 0.0,
          "under MPE a zone's pedal half way down fades its notes, and "
          "another zone's all the way down holds its own");
  }

  // ---- the resonator's dampers ----------------------------------------------
  {
    const auto owner = std::make_unique<SynthEngine>();
    auto &e = *owner;
    e.prepare(sr);
    std::vector<float> l(kBlock), r(kBlock);

    auto q = p;
    q.resonator.mode = ResonatorMode::Piano;
    const auto c4 = (size_t)Strings::stringOf(60);
    const auto a4 = (size_t)Strings::stringOf(69);

    q.pedalDown = true;
    q.pedalDepth = 1.0f;
    const auto all = e.planStrings(q);
    q.pedalDepth = 0.5f;
    const auto half = e.planStrings(q);

    check(all.free[a4] && exactly(all.rest[a4], 0.0f) && half.free[a4] &&
              std::abs(half.rest[a4] - 0.5f) < 1.0e-6f,
          "all the way down every damper is off its string, and half way "
          "they rest half way");

    // A key that is down has its damper off whatever the pedal does. Its
    // note held by the pedal has its key up, so its damper follows the pedal.
    e.setSustainDepth(0.5f);
    e.noteOn(60, 1.0f, q);
    e.render(l.data(), r.data(), kBlock, q);
    const auto keyDown = e.planStrings(q);
    e.noteOff(60);
    e.render(l.data(), r.data(), kBlock, q);
    const auto keyUp = e.planStrings(q);

    check(keyDown.free[c4] && exactly(keyDown.rest[c4], 0.0f) &&
              keyUp.free[c4] && std::abs(keyUp.rest[c4] - 0.5f) < 1.0e-6f,
          "a key that is down has its string free, and once the pedal holds "
          "its note, its damper rests as far as the pedal is up");

    q.pedalDown = false;
    e.allSoundOff();
  }

  // A string rings longer the further its damper is off.
  {
    float after[3] = {};
    const float rests[3] = {0.0f, 0.5f, 1.0f};

    for (int k = 0; k < 3; ++k) {
      const auto owner = std::make_unique<Strings>();
      auto &strings = *owner;
      strings.prepare(sr);

      ResonatorParams rp;
      rp.mode = ResonatorMode::Octave;
      rp.mix = 1.0f;
      rp.decaySeconds = 4.0f;

      Strings::Plan plan;
      const auto s = (size_t)Strings::stringOf(57); // A3
      plan.hz[s] = 220.0;
      plan.free[s] = true;
      plan.rest[s] = rests[k];

      std::vector<float> l(kBlock), r(kBlock);
      for (int b = 0; b < 40; ++b) {
        for (int n = 0; n < kBlock; ++n)
          l[(size_t)n] = r[(size_t)n] =
              b < 10 ? 0.3f * (float)std::sin(6.283185307179586 * 220.0 *
                                              (double)(b * kBlock + n) / sr)
                     : 0.0f;
        strings.process(l.data(), r.data(), kBlock, rp, plan);
      }

      for (int n = 0; n < kBlock; ++n)
        after[k] = std::max(after[k], std::abs(l[(size_t)n]));
    }

    check(after[0] > after[1] && after[1] > after[2] && after[2] >= 0.0f,
          "a string rings on longest free, less with its damper resting "
          "half way, and least with it settled (" +
              std::to_string(after[0]) + ", " + std::to_string(after[1]) +
              ", " + std::to_string(after[2]) + ")");
  }
}

/// The resonator rings each string back on the side of what drives it, so a
/// panned patch keeps its resonator with it, and a centred one is as it was.
void testStereoResonator() {
  section("Stereo resonator");

  constexpr double sr = 48000.0;
  constexpr int kBlock = 512;
  using Strings = SympatheticStrings;

  // One partial or two, the resonator alone, ringing A4's string.
  const auto setUp = [](float firstPan, float secondPan, float second) {
    auto p = makeFlatParams(0.0f);
    p.osc[0].volume = 0.5f;
    p.osc[0].pan = firstPan;
    p.osc[1].volume = second;
    p.osc[1].pan = secondPan;
    p.global.masterGain = 1.0f;
    p.global.safetyClip = false;
    p.resonator.mode = ResonatorMode::Piano;
    p.resonator.mix = 1.0f;
    p.pedalDown = true;
    return p;
  };

  // ---- a centred patch is exactly as it was
  // ----------------------------------
  {
    const auto owner = std::make_unique<SynthEngine>();
    auto &e = *owner;
    e.prepare(sr);
    auto p = setUp(0.0f, 0.0f, 0.3f);
    p.resonator.mix = 0.5f;
    std::vector<float> l(kBlock), r(kBlock);
    e.noteOn(57, 1.0f, p);
    bool same = true;
    for (int b = 0; b < 100; ++b) {
      e.render(l.data(), r.data(), kBlock, p);
      same &= l == r;
    }
    check(same, "a centred patch's resonator rings in the middle, the two "
                "sides the same sample for sample");
  }

  // ---- a string takes the side of what drives it ----------------------------
  {
    const auto owner = std::make_unique<SynthEngine>();
    auto &e = *owner;
    e.prepare(sr);
    auto p = setUp(1.0f, 1.0f, 0.0f);
    std::vector<float> l(kBlock), r(kBlock);
    e.noteOn(69, 1.0f, p);
    double left = 0.0, right = 0.0;
    for (int b = 0; b < 200; ++b) {
      e.render(l.data(), r.data(), kBlock, p);
      if (b >= 100)
        for (int n = 0; n < kBlock; ++n) {
          left += (double)l[(size_t)n] * l[(size_t)n];
          right += (double)r[(size_t)n] * r[(size_t)n];
        }
    }
    check(right > 0.0 && left < right * 1.0e-3,
          "a partial panned hard right rings its string on the right (left " +
              std::to_string(10.0 * std::log10(left / right + 1.0e-30)) +
              " dB under it)");
  }

  // ---- driven from both sides it sits between them, by how much each feeds --
  {
    const auto sideOf = [&](float second) {
      const auto owner = std::make_unique<SynthEngine>();
      auto &e = *owner;
      e.prepare(sr);
      auto p = setUp(1.0f, -1.0f, second);
      p.osc[0].volume = 0.5f;
      std::vector<float> l(kBlock), r(kBlock);
      e.noteOn(69, 1.0f, p);
      e.noteOn(57, 1.0f, p);
      for (int b = 0; b < 4; ++b)
        e.render(l.data(), r.data(), kBlock, p);
      auto plan = e.planStrings(p);
      e.panStrings(plan, p);
      return plan.pan[(size_t)Strings::stringOf(69)];
    };

    // Three partials feed A4's string: A4's first, panned right, and two
    // panned left, A3's second and A4's own second, which lands on the
    // string's second mode. With the second partials at 1/sqrt(2) of the
    // first's level, the two on the left feed as much power as the one on the
    // right, so it sits in the middle. At half the level they feed a quarter
    // each, and it leans right, at (1 - 2/4) / (1 + 2/4), a third.
    const auto even = sideOf(0.5f / std::sqrt(2.0f));
    const auto lean = sideOf(0.25f);
    check(std::abs(even) < 0.02f,
          "fed as much from each side, a string sits in the middle (" +
              std::to_string(even) + ")");
    check(std::abs(lean - 1.0f / 3.0f) < 0.02f,
          "and fed more from the right, it leans right, weighted by what each "
          "feeds it (" +
              std::to_string(lean) + ")");
  }

  // ---- as loud wherever it is, and it moves smoothly ------------------------
  {
    const auto ringAt = [&](const std::function<float(int)> &panAt,
                            std::vector<float> &l, std::vector<float> &r) {
      const auto owner = std::make_unique<Strings>();
      auto &strings = *owner;
      strings.prepare(sr);

      ResonatorParams rp;
      rp.mode = ResonatorMode::Octave;
      rp.mix = 1.0f;
      rp.decaySeconds = 4.0f;

      Strings::Plan plan;
      const auto s = (size_t)Strings::stringOf(57);
      plan.hz[s] = 220.0;
      plan.free[s] = true;

      std::vector<float> bl(kBlock), br(kBlock);
      for (int b = 0; b < 200; ++b) {
        const auto pan = panAt(b);
        plan.driven[s] = pan > -2.0f;
        plan.pan[s] = std::max(-1.0f, pan);
        for (int n = 0; n < kBlock; ++n)
          bl[(size_t)n] = br[(size_t)n] =
              0.01f * (float)std::sin(6.283185307179586 * 220.0 *
                                      (double)(b * kBlock + n) / sr);
        strings.process(bl.data(), br.data(), kBlock, rp, plan);
        l.insert(l.end(), bl.begin(), bl.end());
        r.insert(r.end(), br.begin(), br.end());
      }
    };

    const auto power = [](const std::vector<float> &l,
                          const std::vector<float> &r, size_t from) {
      double sum = 0.0;
      for (size_t n = from; n < l.size(); ++n)
        sum += (double)l[n] * l[n] + (double)r[n] * r[n];
      return sum;
    };

    std::vector<float> lc, rc, lr, rr;
    ringAt([](int) { return 0.0f; }, lc, rc);
    ringAt([](int) { return 1.0f; }, lr, rr);
    const auto from = (size_t)(100 * kBlock);
    const auto db =
        10.0 * std::log10(power(lr, rr, from) / power(lc, rc, from));
    check(std::abs(db) < 0.1,
          "a string hard right is as loud as one in the middle (" +
              std::to_string(db) + " dB)");

    // Moved from the middle to the right and back, with the drive silent in
    // between, which keeps the side it had.
    std::vector<float> lm, rm;
    ringAt(
        [](int b) {
          return b < 60 ? 0.0f : b < 100 ? 1.0f : b < 140 ? -5.0f : 0.0f;
        },
        lm, rm);

    // Every block of the glide to a new side starts with the gains moving on,
    // so each one's first samples are where a step would be.
    float bend = 0.0f, sine = 0.0f, peak = 0.0f;
    for (size_t n = 50 * kBlock; n < lm.size(); ++n)
      for (const auto *x : {&lm, &rm}) {
        const auto d = std::abs((*x)[n] - 2.0f * (*x)[n - 1] + (*x)[n - 2]);
        peak = std::max(peak, std::abs((*x)[n]));
        if (((n / kBlock >= 60 && n / kBlock < 90) ||
             (n / kBlock >= 140 && n / kBlock < 170)) &&
            n % kBlock < 4)
          bend = std::max(bend, d);
        else
          sine = std::max(sine, d);
      }
    check(bend <= 2.0f * sine,
          "it moves to a new side without a step (sharpest bend where it "
          "moves " +
              std::to_string(bend / peak) + " of the level, elsewhere " +
              std::to_string(sine / peak) + ")");

    float leftAt120 = 0.0f, rightAt120 = 0.0f;
    for (size_t n = 120 * kBlock; n < 121 * kBlock; ++n) {
      leftAt120 = std::max(leftAt120, std::abs(lm[n]));
      rightAt120 = std::max(rightAt120, std::abs(rm[n]));
    }
    check(leftAt120 < 0.05f * rightAt120,
          "and with nothing driving it, it keeps the side it had");

    bool backInMiddle = true;
    for (size_t n = 190 * kBlock; n < lm.size(); ++n)
      backInMiddle &= exactly(lm[n], rm[n]);
    check(backInMiddle, "back in the middle it is exactly in the middle again");
  }
}

/// The resonator's Fifths and Chord modes: Fifths rings a drone of the root
/// and its fifth, pure, and Chord holds the last chord struck after its keys
/// come up, while a line played over it leaves it be.
void testFifthsAndChord() {
  section("Fifths and Chord");

  constexpr double sr = 48000.0;
  constexpr int kBlock = 256;
  using Strings = SympatheticStrings;

  const auto near = [](double a, double b) {
    return a > 0.0 && b > 0.0 && std::abs(1200.0 * std::log2(a / b)) < 0.01;
  };
  const auto equal = [](int key) {
    return 440.0 * std::exp2((double)(key - 69) / 12.0);
  };

  // Which strings a plan has free, by key.
  const auto freeKeys = [](const Strings::Plan &plan) {
    std::vector<int> keys;
    for (int s = 0; s < Strings::kStrings; ++s)
      if (plan.free[(size_t)s])
        keys.push_back(Strings::keyOf(s));
    return keys;
  };

  // ---- Fifths ---------------------------------------------------------------
  {
    const auto owner = std::make_unique<SynthEngine>();
    auto &e = *owner;
    e.prepare(sr);
    auto p = makeFlatParams(0.0f);
    p.resonator.mode = ResonatorMode::Fifths;

    bool right = true;
    std::string got;
    for (const int root : {0, 2, 11}) {
      p.global.tuningRoot = root;
      const auto plan = e.planStrings(p);
      const auto keys = freeKeys(plan);
      const auto bottom = 36 + root;
      std::vector<int> want;
      for (int o = 0; o < SynthEngine::kFifthsOctaves; ++o) {
        want.push_back(bottom + 12 * o);
        want.push_back(bottom + 12 * o + 7);
      }
      std::sort(want.begin(), want.end());
      right &= keys == want;
      for (int o = 0; o < SynthEngine::kFifthsOctaves; ++o) {
        const auto hz = equal(bottom) * (double)(1 << o);
        right &= near(plan.hz[(size_t)Strings::stringOf(bottom + 12 * o)], hz);
        right &= near(plan.hz[(size_t)Strings::stringOf(bottom + 12 * o + 7)],
                      hz * 1.5);
      }
      if (!right && got.empty())
        got = "root " + std::to_string(root);
    }
    check(right, "Fifths rings the root from its second octave and the pure "
                 "fifth above it, in four octaves, undamped, for any root" +
                     (got.empty() ? std::string() : " (wrong at " + got + ")"));

    // The root's own key, as Series takes it, under an unequal temperament.
    p.global.tuningRoot = 2;
    p.global.temperament = Temperament::Werckmeister3;
    const auto plan = e.planStrings(p);
    check(
        near(plan.hz[(size_t)Strings::stringOf(38)],
             noteFrequency(38, Temperament::Werckmeister3, 2, 440.0)) &&
            near(plan.hz[(size_t)Strings::stringOf(45)],
                 1.5 * noteFrequency(38, Temperament::Werckmeister3, 2, 440.0)),
        "and its fifths are pure whatever the temperament makes of the "
        "root");
  }

  // ---- Chord: what it holds -------------------------------------------------
  {
    const auto owner = std::make_unique<SynthEngine>();
    auto &e = *owner;
    e.prepare(sr);
    auto p = makeFlatParams(0.0f);
    p.osc[0].volume = 0.5f;
    p.resonator.mode = ResonatorMode::Chord;
    std::vector<float> l(kBlock), r(kBlock);
    const auto wait = [&](double seconds) {
      for (int b = 0; b < (int)(seconds * sr) / kBlock + 1; ++b)
        e.render(l.data(), r.data(), kBlock, p);
    };
    const auto press = [&](std::initializer_list<int> keys) {
      for (int k : keys)
        e.noteOn(k, 0.8f, p);
    };
    const auto lift = [&](std::initializer_list<int> keys) {
      for (int k : keys)
        e.noteOff(k);
    };
    const auto freeNow = [&] { return freeKeys(e.planStrings(p)); };
    using Keys = std::vector<int>;

    press({48, 52, 55});
    wait(0.2);
    check(freeNow() == Keys{48, 52, 55},
          "Chord frees the strings of a chord while it is held, as Piano does");

    lift({48, 52, 55});
    wait(0.2);
    check(freeNow() == Keys{48, 52, 55},
          "and keeps them free once its keys come up");

    // A line over it: one key at a time, overlapping, each struck well apart.
    press({72});
    wait(0.1);
    const auto lineHeld = freeNow();
    press({74});
    wait(0.1);
    lift({72});
    wait(0.1);
    lift({74});
    wait(0.2);
    check(lineHeld == Keys{48, 52, 55, 72} && freeNow() == Keys{48, 52, 55},
          "a line played over it rings its own strings while each key is "
          "held, and leaves the chord as it was");

    // A key added while the chord is down joins it.
    press({53, 57, 60});
    wait(0.2);
    press({64});
    wait(0.1);
    lift({53, 57, 60, 64});
    wait(0.2);
    check(freeNow() == Keys{53, 57, 60, 64},
          "a new chord struck after letting go replaces the old one, and a key "
          "added while it is down joins it");

    // Under the sustain pedal the keys are up, so a chord struck while the
    // pedal holds the last one is new, apart from it.
    p.pedalDown = true;
    e.setSustainPedal(true);
    press({50, 57});
    wait(0.1);
    lift({50, 57});
    wait(0.1);
    press({52, 59});
    wait(0.1);
    lift({52, 59});
    p.pedalDown = false;
    e.setSustainPedal(false);
    wait(0.2);
    check(freeNow() == Keys{52, 59},
          "keys the pedal holds are up, so a chord struck after them is new");

    // A note struck alone after everything is up leaves the chord.
    press({62});
    wait(0.1);
    lift({62});
    wait(0.2);
    check(freeNow() == Keys{52, 59}, "a lone note is not a chord");

    // Another mode, and back, and the chord is still there.
    p.resonator.mode = ResonatorMode::Piano;
    wait(0.1);
    const auto piano = freeNow();
    p.resonator.mode = ResonatorMode::Chord;
    check(piano.empty() && freeNow() == Keys{52, 59},
          "Piano lets the chord's strings go, and Chord, chosen again, has "
          "them back");

    e.allNotesOff();
    check(freeNow().empty(), "and all notes off forgets it");
  }

  // ---- Chord: the strings follow Adaptive -----------------------------------
  //
  // C and F sharp struck together, then A under both: one of the two held
  // notes has to move a comma to make both intervals pure, and its string
  // goes with it, and stays there once the keys come up.
  {
    const auto owner = std::make_unique<SynthEngine>();
    auto &e = *owner;
    e.prepare(sr);
    auto p = makeFlatParams(0.0f);
    p.osc[0].volume = 0.5f;
    p.global.temperament = Temperament::Adaptive;
    p.global.adaptiveRetuneSeconds = 0.05f;
    p.resonator.mode = ResonatorMode::Chord;
    std::vector<float> l(kBlock), r(kBlock);

    e.noteOn(60, 0.8f, p);
    e.noteOn(66, 0.8f, p);
    for (int b = 0; b < 20; ++b)
      e.render(l.data(), r.data(), kBlock, p);
    const auto before = e.frequencyOfNote(60) * e.frequencyOfNote(66);

    e.noteOn(57, 0.8f, p);
    bool following = true;
    for (int b = 0; b < 40; ++b) {
      e.render(l.data(), r.data(), kBlock, p);
      const auto plan = e.planStrings(p);
      for (int key : {57, 60, 66})
        following &= near(plan.hz[(size_t)Strings::stringOf(key)],
                          e.frequencyOfNote(key));
    }
    const auto moved = 1200.0 * std::log2(e.frequencyOfNote(60) *
                                          e.frequencyOfNote(66) / before);
    const auto sounded = std::array<double, 3>{
        e.frequencyOfNote(57), e.frequencyOfNote(60), e.frequencyOfNote(66)};

    for (int key : {57, 60, 66})
      e.noteOff(key);
    for (int b = 0; b < 40; ++b)
      e.render(l.data(), r.data(), kBlock, p);
    const auto after = e.planStrings(p);
    bool stayed = true;
    int i = 0;
    for (int key : {57, 60, 66})
      stayed &=
          after.free[(size_t)Strings::stringOf(key)] &&
          near(after.hz[(size_t)Strings::stringOf(key)], sounded[(size_t)i++]);

    check(std::abs(std::abs(moved) - tuning::kAdaptiveComma) < 0.01 &&
              following,
          "under Adaptive the chord's strings follow a held key as it is "
          "retuned (" +
              std::to_string(moved) + " cents)");
    check(stayed, "and stay where its keys last sounded once they come up");
  }

  // ---- Chord rings on where Piano stops -------------------------------------
  {
    const auto ringing = [sr](ResonatorMode mode) {
      constexpr int block = 256;
      const auto owner = std::make_unique<SynthEngine>();
      auto &e = *owner;
      e.prepare(sr);
      auto p = makeFlatParams(0.0f);
      p.osc[0].volume = 0.5f;
      p.osc[0].release = 0.03f;
      p.global.masterGain = 1.0f;
      p.global.safetyClip = false;
      p.resonator.mode = mode;
      p.resonator.mix = 1.0f;
      p.resonator.decaySeconds = 3.0f;
      std::vector<float> l(block), r(block);
      for (int k : {48, 52, 55})
        e.noteOn(k, 0.8f, p);
      double sum = 0.0;
      long counted = 0;
      for (int b = 0; b < (int)(1.5 * sr) / block; ++b) {
        if (b == (int)(0.5 * sr) / block)
          for (int k : {48, 52, 55})
            e.noteOff(k);
        e.render(l.data(), r.data(), block, p);
        if (b > (int)(1.2 * sr) / block)
          for (auto x : l) {
            sum += (double)x * x;
            ++counted;
          }
      }
      return std::sqrt(sum / (double)counted);
    };
    const auto chord = ringing(ResonatorMode::Chord);
    const auto piano = ringing(ResonatorMode::Piano);
    check(chord > 1.0e-3 && chord > 30.0 * piano,
          "the chord rings on after its keys come up, where Piano's strings "
          "are damped (" +
              std::to_string(chord) + " against " + std::to_string(piano) +
              ")");
  }

  // ---- clean changes --------------------------------------------------------
  //
  // A chord of sines that start and stop smoothly, the resonator alone,
  // switched between modes and moved from chord to chord. Every change is
  // ramped, so the energy above 16 kHz just after each stays far under the
  // signal. Strings freed or damped leave a trace there, about 90 dB under
  // it, as they do switching between the older modes. A level stepped is 30
  // to 45 dB under it.
  {
    const auto owner = std::make_unique<SynthEngine>();
    auto &e = *owner;
    e.prepare(sr);
    auto p = makeFlatParams(0.0f);
    p.osc[0].volume = 0.4f;
    p.osc[0].attack = 0.05f;
    p.osc[0].release = 0.05f;
    p.osc[1].volume = 0.2f;
    p.osc[1].attack = 0.05f;
    p.osc[1].release = 0.05f;
    p.osc[1].audible = true;
    p.global.masterGain = 1.0f;
    p.global.safetyClip = false;
    p.resonator.mix = 1.0f;
    p.resonator.decaySeconds = 2.0f;
    p.resonator.damping = 0.0f;

    struct Event {
      double at;
      ResonatorMode mode;
      std::vector<int> press, lift;
    };
    using M = ResonatorMode;
    const std::vector<Event> events{{0.0, M::Fifths, {48, 52, 55}, {}},
                                    {0.6, M::Chord, {}, {}},
                                    {1.2, M::Chord, {}, {48, 52, 55}},
                                    {1.8, M::Chord, {50, 53, 57}, {}},
                                    {2.4, M::Chord, {}, {50, 53, 57}},
                                    {3.0, M::Chord, {52, 55, 59}, {}},
                                    {3.6, M::Series, {}, {}},
                                    {4.2, M::Chord, {}, {}},
                                    {4.8, M::Fifths, {}, {}},
                                    {5.4, M::Chord, {}, {}},
                                    {6.0, M::Chord, {}, {52, 55, 59}},
                                    {6.6, M::Piano, {}, {}},
                                    {7.2, M::Fifths, {}, {}}};

    std::vector<float> out;
    std::vector<size_t> changes;
    std::vector<float> l(kBlock), r(kBlock);
    size_t next = 0;
    for (int b = 0; b < (int)(7.8 * sr) / kBlock; ++b) {
      const auto t = (double)b * kBlock / sr;
      while (next < events.size() && t >= events[next].at) {
        const auto &ev = events[next++];
        p.resonator.mode = ev.mode;
        for (int k : ev.press)
          e.noteOn(k, 0.8f, p);
        for (int k : ev.lift)
          e.noteOff(k);
        changes.push_back(out.size());
      }
      e.render(l.data(), r.data(), kBlock, p);
      out.insert(out.end(), l.begin(), l.end());
    }

    const int w = 240;
    const auto above16k = [&out, w, sr](size_t start) {
      double energy = 0.0;
      for (int k = (int)(16000.0 / sr * w); k < w / 2; ++k) {
        double re = 0.0, im = 0.0;
        for (int n = 0; n < w; ++n) {
          const auto hann = 0.5 - 0.5 * std::cos(6.283185307 * n / (w - 1));
          re +=
              out[start + (size_t)n] * hann * std::cos(6.283185307 * k * n / w);
          im -=
              out[start + (size_t)n] * hann * std::sin(6.283185307 * k * n / w);
        }
        energy += re * re + im * im;
      }
      return energy;
    };

    // The first change is the chord starting out of silence, so it is left
    // out of the comparison.
    // Against the run's own level, as the energy the same window would hold
    // of it, Hann and all, since a change into near silence has little of
    // its own to be under.
    double signal = 0.0;
    for (auto x : out)
      signal += (double)x * x;
    signal *= (double)w * w * 0.375 / 2.0 / (double)out.size();

    double closest = 1.0e9;
    std::string worst;
    for (size_t c = 1; c < changes.size(); ++c) {
      const auto at = changes[c];
      double here = 0.0;
      for (size_t from = at - 240; from < at + 960; from += 60)
        here = std::max(here, above16k(from));
      const auto under = 10.0 * std::log10(signal / here);
      if (under < closest) {
        closest = under;
        worst = std::string(resonatorModeName(events[c - 1].mode)) + " to " +
                resonatorModeName(events[c].mode) + " at " +
                std::to_string(events[c].at).substr(0, 3) + " s";
      }
    }
    check(
        closest > 70.0,
        "switching into and out of Fifths and Chord, and from one chord to "
        "the next, makes no click (energy above 16 kHz at a change at least " +
            std::to_string(closest) + " dB under the signal, " + worst + ")");
  }
}

void testSympatheticStrings() {
  section("Sympathetic strings");

  constexpr double sr = 48000.0;
  using Strings = SympatheticStrings;

  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;
  engine.prepare(sr);

  auto p = makeFlatParams(0.0f);
  p.osc[0].volume = 0.5f;
  p.osc[0].tuneBlend = 0.0f;
  p.osc[0].release = 0.03f;
  p.noise.release = 0.02f;
  p.global.masterGain = 1.0f;
  p.global.safetyClip = false;

  const auto equal = [](int key) {
    return 440.0 * std::exp2((double)(key - 69) / 12.0);
  };
  const auto near = [](double a, double b) {
    return std::abs(1200.0 * std::log2(a / b)) < 0.01;
  };

  // ---- the plan ------------------------------------------------------------
  {
    p.resonator.mode = ResonatorMode::Off;
    const auto off = engine.planStrings(p);
    check(std::all_of(off.hz.begin(), off.hz.end(),
                      [](double hz) { return exactly(hz, 0.0); }),
          "off, no string is in use");

    p.resonator.mode = ResonatorMode::Octave;
    const auto octave = engine.planStrings(p);
    int inUse = 0;
    bool right = true;
    for (int s = 0; s < Strings::kStrings; ++s)
      if (octave.hz[(size_t)s] > 0.0) {
        ++inUse;
        const auto key = Strings::keyOf(s);
        right &= key >= 48 && key < 60 && octave.free[(size_t)s] &&
                 near(octave.hz[(size_t)s], equal(key));
      }
    check(inUse == 12 && right,
          "Octave rings twelve strings from C3, in tune and undamped");

    p.resonator.mode = ResonatorMode::Series;
    p.global.tuningRoot = 2; // D
    const auto series = engine.planStrings(p);
    bool harmonics = true;
    const int keys[] = {38, 50, 57, 62, 66, 69, 72, 74};
    for (int h = 1; h <= 8; ++h) {
      const auto s = (size_t)Strings::stringOf(keys[h - 1]);
      harmonics &= series.free[s] && near(series.hz[s], equal(38) * h);
    }
    check(harmonics, "Series rings D's first eight harmonics, pure");
    p.global.tuningRoot = 0;
  }

  // ---- Piano: held keys free, the rest damped, all free under the pedal -----
  {
    p.resonator.mode = ResonatorMode::Piano;
    engine.noteOn(60, 1.0f, p);
    p.global.bendSemitones = 2.0f;
    std::vector<float> l(512), r(512);
    engine.render(l.data(), r.data(), 512, p);

    const auto held = engine.planStrings(p);
    const auto c4 = (size_t)Strings::stringOf(60);
    int free = 0;
    for (bool f : held.free)
      free += f ? 1 : 0;

    check(free == 1 && held.free[c4] && near(held.hz[c4], equal(60)),
          "Piano frees only the held key's string, at its pitch before the "
          "bend");
    check(near(held.hz[(size_t)Strings::stringOf(69)], 440.0),
          "and keeps the others where a key struck now would sound");

    p.pedalDown = true;
    const auto pedal = engine.planStrings(p);
    bool pedalledRight = true;
    for (int s = 0; s < Strings::kStrings; ++s)
      pedalledRight &= pedal.pedalled[(size_t)s] == ((size_t)s != c4);
    check(std::all_of(pedal.free.begin(), pedal.free.end(),
                      [](bool f) { return f; }) &&
              pedalledRight,
          "and the pedal frees every one, marking all but the held key's as "
          "freed by the pedal");
    p.pedalDown = false;

    // Open is the same with the pedal down or up.
    p.resonator.mode = ResonatorMode::Open;
    const auto open = engine.planStrings(p);
    bool sameAsPedal = true;
    for (size_t s = 0; s < (size_t)Strings::kStrings; ++s)
      sameAsPedal &= open.free[s] == pedal.free[s] &&
                     open.pedalled[s] == pedal.pedalled[s] &&
                     exactly(open.hz[s], pedal.hz[s]);
    check(sameAsPedal, "Open plans the strings the way Piano does with the "
                       "pedal down, without it");

    p.global.bendSemitones = 0.0f;
    engine.allSoundOff();
  }

  // ---- under Adaptive an unheld string waits where its key last sounded -----
  {
    p.resonator.mode = ResonatorMode::Piano;
    p.global.temperament = Temperament::Adaptive;
    // D under a B flat major chord takes the version a third above B flat.
    // Alone on a root of C, D has another.
    for (int key : {58, 62, 65})
      engine.noteOn(key, 1.0f, p);
    std::vector<float> l(512), r(512);
    engine.render(l.data(), r.data(), 512, p);
    const auto sounded = engine.frequencyOfNote(62);
    for (int key : {58, 62, 65})
      engine.noteOff(key);
    for (int b = 0; b < 20; ++b)
      engine.render(l.data(), r.data(), 512, p);

    const auto plan = engine.planStrings(p);
    check(near(plan.hz[(size_t)Strings::stringOf(62)], sounded) &&
              !plan.free[(size_t)Strings::stringOf(62)],
          "under Adaptive a string nobody holds waits where its key last "
          "sounded, damped");
    p.global.temperament = Temperament::Equal;
    engine.allSoundOff();
  }

  // ---- what they do to the sound --------------------------------------------
  const auto ringAfter = [&](ResonatorMode mode, bool holdC3, bool pedal,
                             bool pedalUpAfter) {
    const auto owner = std::make_unique<SynthEngine>();
    auto &e = *owner;
    e.prepare(sr);
    auto q = p;
    q.resonator.mode = mode;
    q.resonator.mix = 1.0f;
    q.resonator.decaySeconds = 3.0f;
    q.resonator.damping = 0.2f;
    q.pedalDown = pedal;
    q.osc[0].velAmount = 1.0f;

    // C3 held silently, its velocity so low it is inaudible on its own.
    if (holdC3)
      e.noteOn(48, 1.0e-4f, q);
    e.noteOn(60, 1.0f, q);

    const auto n = (size_t)(0.8 * sr);
    std::vector<float> l(n), r(n);
    bool bounded = true;
    for (size_t done = 0; done < n; done += 512) {
      if (done == 512 * 20)
        e.noteOff(60);
      if (pedalUpAfter && done == 512 * 30)
        q.pedalDown = false;
      e.render(l.data() + done, r.data() + done, 512, q);
    }
    for (auto x : l)
      bounded &= std::isfinite(x) && std::abs(x) < 4.0f;

    double sum = 0.0;
    const auto from = (size_t)(0.6 * sr), to = (size_t)(0.8 * sr);
    for (size_t k = from; k < to; ++k)
      sum += (double)l[k] * l[k];
    return bounded ? std::sqrt(sum / (double)(to - from)) : 1.0e9;
  };

  const auto none = ringAfter(ResonatorMode::Off, false, false, false);
  const auto octave = ringAfter(ResonatorMode::Octave, false, false, false);
  const auto alone = ringAfter(ResonatorMode::Piano, false, false, false);
  const auto heldUnder = ringAfter(ResonatorMode::Piano, true, false, false);
  const auto pedalled = ringAfter(ResonatorMode::Piano, false, true, false);
  const auto liftedPedal = ringAfter(ResonatorMode::Piano, false, true, true);
  const auto open = ringAfter(ResonatorMode::Open, false, false, false);

  check(none < 1.0e-6 && octave > 1.0e-3,
        "the octave's strings ring on after a note has stopped (" +
            std::to_string(octave) + ")");
  check(heldUnder > 1.0e-4 && heldUnder > 10.0 * alone,
        "a key held silently rings along with the octave played above it, "
        "and does not when nobody holds it (" +
            std::to_string(heldUnder) + " against " + std::to_string(alone) +
            ")");
  check(pedalled > 1.0e-4 && pedalled > 10.0 * alone &&
            liftedPedal < 0.1 * pedalled,
        "the pedal lets every string ring, and letting it up stops them (" +
            std::to_string(pedalled) + ", " + std::to_string(liftedPedal) +
            ")");
  check(open > 1.0e-4 && open > 10.0 * alone,
        "Open rings every string with no pedal down (" + std::to_string(open) +
            " against " + std::to_string(alone) + " for Piano)");

  // ---- bounded at the extremes ----------------------------------------------
  {
    // The loudest the strings can be asked to ring, against the same chord
    // dry: they may add to it, and they must stay bounded.
    const auto peakOf = [&](ResonatorMode mode) {
      const auto owner = std::make_unique<SynthEngine>();
      auto &e = *owner;
      e.prepare(sr);
      auto q = p;
      for (auto &o : q.osc)
        o.volume = 1.0f;
      q.resonator.mode = mode;
      q.resonator.mix = 1.0f;
      q.resonator.decaySeconds = 10.0f;
      q.resonator.damping = 0.0f;
      q.pedalDown = true;
      for (int key : {24, 36, 48, 55, 60, 64, 67, 72, 84, 96})
        e.noteOn(key, 1.0f, q);
      std::vector<float> l(512), r(512);
      float peak = 0.0f;
      for (int b = 0; b < 200; ++b) {
        e.render(l.data(), r.data(), 512, q);
        for (auto x : l)
          peak = std::isfinite(x) ? std::max(peak, std::abs(x)) : 1.0e9f;
      }
      return peak;
    };

    const auto dry = peakOf(ResonatorMode::Off);
    const auto wet = peakOf(ResonatorMode::Piano);
    check(wet < 4.0f * dry,
          "every string free, ringing ten seconds, bright, under a loud chord, "
          "stays bounded (" +
              std::to_string(wet) + " against " + std::to_string(dry) +
              " without them)");
  }

  // ---- a damper stops a bass string slower than a treble one ---------------
  //
  // A string driven at its own pitch, then damped. What is left a tenth of a
  // second later, and whether anything is left after three.
  {
    const auto afterDamping = [sr](int key, double later) {
      Strings bank;
      bank.prepare(sr);
      Strings::Plan plan{};
      const auto s = (size_t)Strings::stringOf(key);
      const auto hz = 440.0 * std::exp2((double)(key - 69) / 12.0);
      plan.hz[s] = hz;
      plan.free[s] = true;
      ResonatorParams params;
      params.mode = ResonatorMode::Piano;
      params.mix = 1.0f;

      std::vector<float> l(256), r(256);
      double phase = 0.0;
      float before = 0.0f, after = 0.0f;
      const int drive = (int)(1.0 * sr) / 256, rest = (int)(later * sr) / 256;
      for (int b = 0; b < drive + rest + 2; ++b) {
        if (b == drive)
          plan.free[s] = false;
        for (int n = 0; n < 256; ++n) {
          const auto x = b < drive ? (float)(0.5 * std::sin(phase)) : 0.0f;
          phase += 2.0 * 3.14159265358979 * hz / sr;
          l[(size_t)n] = r[(size_t)n] = x;
        }
        bank.process(l.data(), r.data(), 256, params, plan);
        float peak = 0.0f;
        for (auto y : l)
          peak = std::max(peak, std::abs(y));
        if (b == drive - 1)
          before = peak;
        if (b >= drive + rest)
          after = std::max(after, peak);
      }
      return std::make_pair(20.0 * std::log10(after / before + 1.0e-12),
                            bank.isRinging());
    };

    const auto bass = afterDamping(33, 0.1);
    const auto treble = afterDamping(96, 0.1);
    const auto gone = afterDamping(33, 3.0);

    check(Strings::damperSeconds(0) > 2.0 * Strings::damperSeconds(87) &&
              bass.first > -15.0 && treble.first < bass.first - 8.0,
          "a damped bass string rings on for a moment and a treble one "
          "stops sooner (" +
              std::to_string(bass.first) + " and " +
              std::to_string(treble.first) + " dB a tenth of a second on)");
    check(!gone.second, "and three seconds on neither is ringing");
  }

  // ---- a damper rings a string at most as long as DECAY would -----------
  {
    Strings bank;
    bank.prepare(sr);
    Strings::Plan plan{};
    const auto s = (size_t)Strings::stringOf(33); // A1, the slowest damper
    const auto hz = 55.0;
    plan.hz[s] = hz;
    plan.free[s] = true;
    ResonatorParams params;
    params.mode = ResonatorMode::Piano;
    params.mix = 1.0f;
    params.decaySeconds = 0.2f;

    std::vector<float> l(256), r(256);
    double phase = 0.0;
    float before = 0.0f, after = 0.0f;
    const int drive = (int)(1.0 * sr) / 256, rest = (int)(0.25 * sr) / 256;
    for (int b = 0; b < drive + rest + 2; ++b) {
      if (b == drive)
        plan.free[s] = false;
      for (int n = 0; n < 256; ++n) {
        const auto x = b < drive ? (float)(0.5 * std::sin(phase)) : 0.0f;
        phase += 2.0 * 3.14159265358979 * hz / sr;
        l[(size_t)n] = r[(size_t)n] = x;
      }
      bank.process(l.data(), r.data(), 256, params, plan);
      float peak = 0.0f;
      for (auto y : l)
        peak = std::max(peak, std::abs(y));
      if (b == drive - 1)
        before = peak;
      if (b >= drive + rest)
        after = std::max(after, peak);
    }
    const auto down = 20.0 * std::log10(after / before + 1.0e-12);
    check(down < -60.0,
          "a damper stops a string with a short DECAY as fast as DECAY "
          "would, not at the damper's own slower pace (" +
              std::to_string(down) + " dB a quarter second on)");
  }

  // ---- the level holds across DECAY, the pedal and how it is played ------
  //
  // A held note drives a string continuously, so its level grows with how
  // long the string rings. A short note only gets in what its moment allows,
  // whatever DECAY is. The feed splits the difference, so each moves a
  // little, and a string freed only by the pedal is fed little enough that
  // pressing the pedal blooms the chord at about the same level.
  {
    const auto level = [sr](float mix, float decay, bool pedal, bool staccato,
                            bool pedalChanges = false,
                            std::vector<float> *keep = nullptr) {
      const auto owner = std::make_unique<SynthEngine>();
      auto &e = *owner;
      e.prepare(sr);
      SynthParams q;
      for (int i = 0; i < kNumHarmonics; ++i) {
        auto &o = q.osc[(size_t)i];
        o.tuneBlend = 0.0f;
        o.attack = 0.002f;
        o.sustain = 1.0f;
        o.release = 0.05f;
        o.velAmount = 0.0f;
        o.volume = 0.4f / (float)(i + 1);
        o.audible = true;
      }
      q.global.masterGain = 1.0f;
      q.global.safetyClip = false;
      q.resonator.mode = ResonatorMode::Piano;
      q.resonator.mix = mix;
      q.resonator.decaySeconds = decay;
      q.pedalDown = pedal;

      const int chords[3][3] = {{48, 55, 64}, {50, 57, 65}, {52, 59, 67}};
      std::vector<float> l(256), r(256);
      double sum = 0.0;
      long counted = 0;
      const int every = (int)(0.5 * sr) / 256, hold = (int)(0.15 * sr) / 256;
      if (!staccato)
        for (int n : {48, 52, 55, 60})
          e.noteOn(n, 0.9f, q);
      for (int b = 0; b < (int)(3.0 * sr) / 256; ++b) {
        if (staccato && b % every == 0)
          for (int n : chords[(b / every) % 3])
            e.noteOn(n, 0.9f, q);
        if (staccato && b % every == hold)
          for (int n : chords[(b / every) % 3])
            e.noteOff(n);
        if (pedalChanges)
          q.pedalDown = (b / every) % 2 == 1;
        e.render(l.data(), r.data(), 256, q);
        if (keep != nullptr)
          keep->insert(keep->end(), l.begin(), l.end());
        if (b * 256 > (int)(1.5 * sr))
          for (auto x : l) {
            sum += (double)x * x;
            ++counted;
          }
      }
      return std::sqrt(sum / (double)counted);
    };

    double furthest = 0.0;
    std::string worst;
    double bloom = 0.0;
    for (const float decay : {0.2f, 4.0f, 10.0f})
      for (const bool staccato : {false, true})
        for (const bool pedal : {false, true}) {
          const auto off =
              20.0 * std::log10(level(0.5f, decay, pedal, staccato) /
                                level(0.0f, decay, pedal, staccato));
          if (std::abs(off) > std::abs(furthest)) {
            furthest = off;
            worst = std::to_string(decay).substr(0, 4) + " s, " +
                    (staccato ? "staccato" : "held") +
                    (pedal ? ", pedal down" : ", pedal up");
          }
          if (!staccato && pedal)
            bloom = std::max(
                bloom,
                std::abs(20.0 * std::log10(level(1.0f, decay, true, false) /
                                           level(1.0f, decay, false, false))));
        }

    check(std::abs(furthest) < 4.5,
          "at half MIX the level stays within 4.5 dB of the instrument from "
          "0.2 to 10 s of DECAY, held or staccato, pedal up or down "
          "(furthest " +
              std::to_string(furthest) + " dB, " + worst + ")");
    check(bloom < 2.0,
          "and pressing the pedal changes a held chord by less than 2 dB at "
          "any DECAY (" +
              std::to_string(bloom) + " dB)");

    // The pedal going down and up must stay click-free: every string it frees
    // or damps has its feed and its loop gain ramped across a block, or
    // eighty-seven strings click at once. Measured as the energy above 16 kHz,
    // where the partials and the strings both have little, just after each
    // change against the same in steady play.
    std::vector<float> out;
    level(1.0f, 1.0f, false, false, true, &out);
    const int w = 240;
    const auto above16k = [&out, w, sr](size_t start) {
      double e = 0.0;
      for (int k = (int)(16000.0 / sr * w); k < w / 2; ++k) {
        double re = 0.0, im = 0.0;
        for (int n = 0; n < w; ++n) {
          const auto hann = 0.5 - 0.5 * std::cos(6.283185307 * n / (w - 1));
          re +=
              out[start + (size_t)n] * hann * std::cos(6.283185307 * k * n / w);
          im -=
              out[start + (size_t)n] * hann * std::sin(6.283185307 * k * n / w);
        }
        e += re * re + im * im;
      }
      return e;
    };
    const auto every = (size_t)((int)(0.5 * sr) / 256 * 256);
    double changing = 0.0, steady = 0.0;
    for (size_t c = 2 * every; c + every < out.size(); c += every) {
      for (size_t at = c - 240; at < c + 480; at += 60)
        changing = std::max(changing, above16k(at));
      for (size_t at = c + 4800; at < c + every - 720; at += 240)
        steady = std::max(steady, above16k(at));
    }
    check(changing < 2.0 * steady,
          "and the pedal going down or up makes no click (energy above 16 kHz "
          "at a change " +
              std::to_string(10.0 * std::log10(changing / steady)) +
              " dB against steady play)");
  }

  // ---- switching it on and off ramps the level -----------------------------
  {
    // A held note with the resonator off, then on at half MIX, then off while
    // its string still rings. The instrument's level and the resonator's have
    // to slide each time: a step shows as the output moving further in one
    // sample than a held note ever makes it move.
    Strings bank;
    bank.prepare(sr);
    Strings::Plan plan{};
    const auto s = (size_t)Strings::stringOf(57);
    plan.hz[s] = 220.0;
    ResonatorParams params;
    params.mix = 0.5f;

    const int blocks = (int)(3.0 * sr) / 256;
    const int on = (int)(0.5 * sr) / 256, off = (int)(1.5 * sr) / 256;
    std::vector<float> l(256), r(256), out;
    double phase = 0.0;
    bool busyAfter = true, plainAfter = false;
    for (int b = 0; b < blocks; ++b) {
      const bool running = b >= on && b < off;
      params.mode = running ? ResonatorMode::Piano : ResonatorMode::Off;
      plan.free[s] = running;
      for (int n = 0; n < 256; ++n) {
        l[(size_t)n] = r[(size_t)n] = (float)(0.5 * std::sin(phase));
        phase += 2.0 * 3.14159265358979 * 220.0 / sr;
      }
      const auto in = l;
      if (params.mode != ResonatorMode::Off || bank.isBusy())
        bank.process(l.data(), r.data(), 256, params, plan);
      out.insert(out.end(), l.begin(), l.end());
      if (b == blocks - 1) {
        busyAfter = bank.isBusy();
        plainAfter = l == in;
      }
    }

    const auto jump = [&out](size_t from, size_t to) {
      float most = 0.0f;
      for (size_t n = from + 1; n < to; ++n)
        most = std::max(most, std::abs(out[n] - out[n - 1]));
      return most;
    };
    const auto at = [](int block) { return (size_t)block * 256; };
    const auto steady =
        std::max(jump(at(off) - at(8), at(off)), jump(0, at(on)));
    const auto switching = std::max(jump(at(on) - 256, at(on) + at(40)),
                                    jump(at(off) - 256, at(off) + at(40)));

    check(switching < 1.2f * steady,
          "switching the resonator on or off moves the level rather than "
          "stepping it (largest move in a sample " +
              std::to_string(switching) + " against " + std::to_string(steady) +
              " in steady play)");
    check(!busyAfter && plainAfter,
          "and once off and faded out, it stops and leaves the instrument as "
          "it was");
  }

  // ---- a string the pedal frees is fed less than a held key's --------------
  {
    const auto ringing = [sr](bool pedalled) {
      Strings bank;
      bank.prepare(sr);
      Strings::Plan plan{};
      const auto s = (size_t)Strings::stringOf(57);
      plan.hz[s] = 220.0;
      plan.free[s] = true;
      plan.pedalled[s] = pedalled;
      ResonatorParams params;
      params.mode = ResonatorMode::Piano;
      params.mix = 1.0f;

      std::vector<float> l(256), r(256);
      double phase = 0.0;
      float peak = 0.0f;
      for (int b = 0; b < (int)(3.0 * sr) / 256; ++b) {
        for (int n = 0; n < 256; ++n) {
          l[(size_t)n] = r[(size_t)n] = (float)(0.5 * std::sin(phase));
          phase += 2.0 * 3.14159265358979 * 220.0 / sr;
        }
        bank.process(l.data(), r.data(), 256, params, plan);
        // Once the string has come up, and the instrument's level has gone.
        if (b * 256 > (int)(2.0 * sr))
          for (auto y : l)
            peak = std::max(peak, std::abs(y));
      }
      return peak;
    };

    const auto held = ringing(false), pedalled = ringing(true);
    check(std::abs(pedalled / held - Strings::kPedalSend) < 0.05f,
          "a string freed by the pedal rings at its share of a held key's (" +
              std::to_string(pedalled / held) + ")");
  }

  // ---- MIX crossfades, as the echo's and the reverb's do ------------------
  {
    const auto through = [sr](float mix) {
      Strings bank;
      bank.prepare(sr);
      Strings::Plan quiet{}; // an empty plan, every string silent
      ResonatorParams params;
      params.mode = ResonatorMode::Octave;
      params.mix = mix;
      // Long enough for the levels to have slid to where MIX puts them.
      std::vector<float> l(256), r(256);
      for (int b = 0; b < (int)(0.5 * sr) / 256; ++b) {
        std::fill(l.begin(), l.end(), 0.5f);
        std::fill(r.begin(), r.end(), 0.5f);
        bank.process(l.data(), r.data(), 256, params, quiet);
      }
      return l[100];
    };

    // Half way, the instrument is about 4.5 dB down: between a straight
    // crossfade, which dips because the two add partly out of phase, and an
    // equal-power one, which bulges because they partly add in phase.
    const auto halfway = 0.5f * std::pow(std::cos(0.7853982f), 1.5f);
    check(std::abs(through(1.0f)) < 1.0e-6f &&
              std::abs(through(0.5f) - halfway) < 1.0e-4f &&
              std::abs(through(0.0f) - 0.5f) < 1.0e-6f,
          "MIX goes from the instrument alone to the resonator alone, the "
          "instrument about 4.5 dB down half way (" +
              std::to_string(through(0.0f)) + ", " +
              std::to_string(through(0.5f)) + ", " +
              std::to_string(through(1.0f)) + ")");
  }

  // ---- turning MIX up keeps a held chord's level --------------------------
  {
    const auto level = [sr](ResonatorMode mode, float mix) {
      const auto owner = std::make_unique<SynthEngine>();
      auto &e = *owner;
      e.prepare(sr);
      SynthParams q;
      for (int i = 0; i < kNumHarmonics; ++i) {
        auto &o = q.osc[(size_t)i];
        o.tuneBlend = 0.0f;
        o.attack = 0.002f;
        o.sustain = 1.0f;
        o.release = 0.05f;
        o.velAmount = 0.0f;
        o.volume = 0.4f / (float)(i + 1);
        o.audible = true;
      }
      q.global.masterGain = 1.0f;
      q.global.safetyClip = false;
      q.resonator.mode = mode;
      q.resonator.mix = mix;

      for (int n : {48, 52, 55, 60})
        e.noteOn(n, 0.9f, q);
      std::vector<float> l(256), r(256);
      double sum = 0.0;
      long counted = 0;
      for (int b = 0; b < (int)(3.0 * sr) / 256; ++b) {
        e.render(l.data(), r.data(), 256, q);
        if (b * 256 > (int)(1.0 * sr))
          for (auto x : l) {
            sum += (double)x * x;
            ++counted;
          }
      }
      return std::sqrt(sum / (double)counted);
    };

    std::string worst;
    double furthest = 0.0;
    for (const auto mode :
         {ResonatorMode::Piano, ResonatorMode::Open, ResonatorMode::Octave,
          ResonatorMode::Series, ResonatorMode::Fifths, ResonatorMode::Chord}) {
      const auto dry = level(mode, 0.0f);
      for (const float mix : {0.25f, 0.5f, 0.75f, 1.0f}) {
        const auto off = 20.0 * std::log10(level(mode, mix) / dry);
        if (std::abs(off) > std::abs(furthest)) {
          furthest = off;
          worst = std::string(resonatorModeName(mode)) + " at " +
                  std::to_string((int)(mix * 100.0f)) + " %";
        }
      }
    }
    check(std::abs(furthest) < 3.0,
          "on a held chord every mode stays within 3 dB of the instrument "
          "across MIX (furthest " +
              std::to_string(furthest) + " dB, " + worst + ")");
  }
}

/// What the Playing bar's meters read off the engine: the widest bend and the
/// strongest pressure on any key still down. A key the pedal holds counts as
/// down, and a key let go counts as up, however long its tail rings.
void testHeldExpression() {
  section("Held expression");

  constexpr double sr = 48000.0;

  auto p = makeFlatParams(0.0f);
  p.osc[0].volume = 0.5f;
  p.osc[0].decay = 8.0f;
  p.osc[0].sustain = 1.0f;
  p.osc[0].release = 2.0f;

  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;
  engine.prepare(sr);
  engine.setPolyphony(8);

  std::vector<float> l(512), r(512);
  const auto render = [&] { engine.render(l.data(), r.data(), 512, p); };

  const auto resting = engine.heldExpression();
  check(exactly(resting.bendSemitones, 0.0f) && exactly(resting.pressure, 0.0f),
        "nothing held is nothing bent or pressed");

  engine.noteOnPerNote(2, 60, 1.0f, p);
  engine.noteOnPerNote(3, 64, 1.0f, p);
  engine.noteOnPerNote(4, 67, 1.0f, p);
  engine.setNoteBend(2, 60, 1.5f);
  engine.setNoteBend(3, 64, -3.0f);
  engine.setNotePressure(2, 60, 0.2f);
  engine.setNotePressure(4, 67, 0.7f);
  render();

  const auto three = engine.heldExpression();
  check(exactly(three.bendSemitones, -3.0f) && exactly(three.pressure, 0.7f),
        "the widest bend, either way, and the strongest pressure (" +
            std::to_string(three.bendSemitones) + ", " +
            std::to_string(three.pressure) + ")");

  // Let go with the pedal up: gone from the reading while its tail still rings.
  engine.noteOffPerNote(3, 64, 1.0f);
  render();
  const auto two = engine.heldExpression();
  check(exactly(two.bendSemitones, 1.5f) && engine.getActiveVoiceCount() == 3,
        "a key let go drops out while its tail still sounds (" +
            std::to_string(two.bendSemitones) + ")");

  // Let go under the pedal: still held.
  engine.setSustainPedal(true);
  engine.noteOffPerNote(4, 67, 1.0f);
  render();
  const auto pedalled = engine.heldExpression();
  engine.setSustainPedal(false);
  render();
  const auto released = engine.heldExpression();

  check(exactly(pedalled.pressure, 0.7f) && exactly(released.pressure, 0.2f),
        "a key the pedal holds still counts, until the pedal comes up (" +
            std::to_string(pedalled.pressure) + ", " +
            std::to_string(released.pressure) + ")");
}

/// Notes that own a channel each, as an MPE controller sends. The same key down
/// on two channels is two notes bent their own ways, while within one channel a
/// key keeps one voice, and both rules hold at once.
void testPerNoteChannels() {
  section("Per-note channels");

  constexpr double sr = 48000.0;

  auto p = makeFlatParams(0.0f);
  p.osc[0].volume = 0.5f;
  p.osc[0].tuneBlend = 0.0f; // the fundamental alone, so pitch is measurable
  p.osc[0].attack = 0.002f;
  p.osc[0].decay = 8.0f;
  p.osc[0].sustain = 1.0f;
  p.osc[0].release = 0.05f;
  // The noise channel's default release would hold a voice open for a second
  // after the key is up, so it is shortened.
  p.noise.release = 0.02f;
  p.global.masterGain = 1.0f;
  p.global.safetyClip = false;

  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;
  engine.prepare(sr);
  engine.setPolyphony(8);

  std::vector<float> l, r;

  const auto render = [&](double seconds) {
    const auto n = (size_t)(seconds * sr);
    l.assign(n, 0.0f);
    r.assign(n, 0.0f);
    engine.render(l.data(), r.data(), (int)n, p);
  };

  // Pitch from interpolated zero crossings, since whole crossings only resolve
  // about ten cents.
  const auto measureHz = [&]() {
    std::vector<double> crossings;
    for (size_t i = 1; i < l.size(); ++i)
      if (l[i - 1] <= 0.0f && l[i] > 0.0f) {
        const auto frac = -l[i - 1] / (l[i] - l[i - 1]);
        crossings.push_back(((double)(i - 1) + frac) / sr);
      }

    if (crossings.size() < 2)
      return 0.0;

    return (double)(crossings.size() - 1) /
           (crossings.back() - crossings.front());
  };

  const auto peak = [&]() {
    double m = 0.0;
    for (auto x : l)
      m = std::max(m, std::abs((double)x));
    return m;
  };

  // ---- the same key on two channels is two notes ---------------------------
  {
    engine.noteOnPerNote(2, 60, 1.0f, p);
    render(0.05);
    const auto one = engine.getActiveVoiceCount();

    engine.noteOnPerNote(3, 60, 1.0f, p);
    render(0.05);
    const auto two = engine.getActiveVoiceCount();

    check(one == 1, "one channel holding a key is one voice (" +
                        std::to_string(one) + ")");
    check(two == 2, "the same key on a second channel is a second voice (" +
                        std::to_string(two) + ")");

    // ...and the same key twice on one channel is still one voice, because
    // within a channel the ordinary rule still holds.
    engine.noteOnPerNote(3, 60, 1.0f, p);
    render(0.05);

    check(engine.getActiveVoiceCount() == 2,
          "but retriggering it on the same channel is not a third (" +
              std::to_string(engine.getActiveVoiceCount()) + ")");

    engine.noteOffPerNote(2, 60);
    engine.noteOffPerNote(3, 60);
    render(0.5);
  }

  // ---- an ordinary note and a per-note note stay apart ---------------------
  //
  // The channel is part of a note's identity. Leaving it out would let a note
  // on the master channel take over the per-note voice, or its key-up silence
  // it.
  {
    engine.allSoundOff();

    engine.noteOnPerNote(2, 60, 1.0f, p);
    engine.noteOn(60, 1.0f, p);
    render(0.05);

    check(engine.getActiveVoiceCount() == 2,
          "an ordinary note on the same key is its own voice (" +
              std::to_string(engine.getActiveVoiceCount()) + ")");

    // The ordinary key comes up. The per-note one is still held.
    engine.noteOff(60);
    render(0.4);

    check(engine.getActiveVoiceCount() == 1,
          "letting the ordinary key up leaves the per-note voice sounding (" +
              std::to_string(engine.getActiveVoiceCount()) + ")");

    check(peak() > 0.05,
          "and it is still making sound (" + std::to_string(peak()) + ")");

    engine.allSoundOff();
  }

  // ---- bend belongs to its own note ----------------------------------------
  {
    const auto a4 = 440.0;

    engine.allSoundOff();
    engine.noteOnPerNote(2, 69, 1.0f, p); // A4
    render(0.3);

    const auto plain = measureHz();

    // Addressed to another channel than the one holding it. The pitch should
    // stay where it is.
    engine.setNoteBend(3, 69, 2.0f);
    render(0.3);
    const auto elsewhere = measureHz();

    // Addressed to the channel that is.
    engine.setNoteBend(2, 69, 2.0f);
    render(0.3);
    const auto bent = measureHz();

    std::printf("  A4 renders at %.2f Hz, %.2f after a bend sent to another "
                "channel, %.2f after one sent to its own\n",
                plain, elsewhere, bent);

    check(std::abs(plain - a4) < 1.0, "an unbent note renders at its pitch");
    check(std::abs(elsewhere - a4) < 1.0,
          "a bend on another channel leaves it alone");

    const auto wanted = a4 * std::exp2(2.0 / 12.0);
    check(std::abs(bent - wanted) < 2.0,
          "and a bend on its own channel moves it two semitones (" +
              std::to_string(bent) + " against " + std::to_string(wanted) +
              ")");

    // The wheel still works, and the two add.
    p.global.bendSemitones = -2.0f;
    render(0.3);
    const auto cancelled = measureHz();

    std::printf("  a wheel of -2 against a note bend of +2 gives %.2f Hz\n",
                cancelled);

    check(std::abs(cancelled - a4) < 1.0,
          "the wheel adds to the note's own bend rather than replacing it");

    p.global.bendSemitones = 0.0f;

    // A new note on a channel starts unbent, or the last note's bend would be
    // inherited by whatever lands on that channel next.
    engine.noteOffPerNote(2, 69);
    render(0.3);
    engine.noteOnPerNote(2, 69, 1.0f, p);
    render(0.3);

    const auto fresh = measureHz();
    check(std::abs(fresh - a4) < 1.0,
          "and a new note on that channel starts unbent (" +
              std::to_string(fresh) + ")");

    engine.allSoundOff();
  }

  // ---- pressure belongs to its own note ------------------------------------
  //
  // Measured through a partial that is silent until pressed, so any level at
  // all is the pressure arriving.
  {
    auto pressed = makeFlatParams(0.0f);
    pressed.osc[0].volume = 0.0f;
    pressed.osc[0].atAmount = 1.0f;
    pressed.osc[0].attack = 0.002f;
    pressed.osc[0].decay = 8.0f;
    pressed.osc[0].sustain = 1.0f;
    pressed.global.masterGain = 1.0f;
    pressed.global.safetyClip = false;

    const auto e2Owner = std::make_unique<SynthEngine>();
    auto &e2 = *e2Owner;
    e2.prepare(sr);
    e2.setPolyphony(8);

    const auto renderInto = [&](double seconds) {
      const auto n = (size_t)(seconds * sr);
      l.assign(n, 0.0f);
      r.assign(n, 0.0f);
      e2.render(l.data(), r.data(), (int)n, pressed);
    };

    e2.noteOnPerNote(2, 60, 1.0f, pressed);
    renderInto(0.3);

    check(peak() < 0.01, "a partial held down by pressure alone starts silent");

    e2.setNotePressure(3, 60, 1.0f);
    renderInto(0.3);

    check(peak() < 0.01, "pressure on another channel does not reach it (" +
                             std::to_string(peak()) + ")");

    e2.setNotePressure(2, 60, 1.0f);
    renderInto(0.3);

    const auto pressedLevel = peak();
    std::printf("  pressed on its own channel it reaches %.3f\n", pressedLevel);

    check(pressedLevel > 0.2, "pressure on its own channel brings it in (" +
                                  std::to_string(pressedLevel) + ")");
  }
}

/// What happens when the pool runs out. Past the polyphony surplus a voice has
/// to go at once with a hard cut, so the step it leaves is its current level,
/// and which voice is taken decides how big that step is.
void testPoolExhaustion() {
  section("Pool exhaustion");

  constexpr double sr = 48000.0;

  auto p = makeFlatParams(0.0f);
  for (auto &o : p.osc) {
    o.attack = 0.002f;
    o.decay = 6.0f;
    o.sustain = 1.0f;
    o.release = 6.0f; // long enough that every voice outlasts the test
    o.velAmount = 0.0f;
  }

  p.osc[0].volume = 0.5f;
  p.osc[1].volume = 0.25f;
  p.global.masterGain = 1.0f;
  p.global.safetyClip = false;

  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;
  engine.prepare(sr);
  engine.setPolyphony(SynthEngine::kMaxPolyphony);

  std::vector<float> l(256), r(256);
  const auto run = [&](int blocks) {
    for (int i = 0; i < blocks; ++i)
      engine.render(l.data(), r.data(), (int)l.size(), p);
  };

  // Fill the pool: sixteen held, then let them all go so they are all
  // releasing, then start sixteen more on top.
  for (int n = 0; n < SynthEngine::kMaxPolyphony; ++n)
    engine.noteOn(40 + n, 1.0f, p);

  run(8);

  for (int n = 0; n < SynthEngine::kMaxPolyphony; ++n)
    engine.noteOff(40 + n);

  run(4);

  double biggestStep = 0.0, loudest = 0.0;

  for (int n = 0; n < SynthEngine::kMaxPolyphony; ++n) {
    engine.noteOn(64 + n, 1.0f, p);

    engine.render(l.data(), r.data(), (int)l.size(), p);

    for (size_t i = 1; i < l.size(); ++i) {
      biggestStep = std::max(biggestStep, std::abs((double)l[i] - l[i - 1]));
      loudest = std::max(loudest, std::abs((double)l[i]));
    }
  }

  check(engine.getActiveVoiceCount() == SynthEngine::kPoolSize,
        "the pool really did fill up (" +
            std::to_string(engine.getActiveVoiceCount()) + " of " +
            std::to_string(SynthEngine::kPoolSize) + ")");

  std::printf("  pool full, 16 more notes forced in: biggest step %.4f "
              "against a %.4f signal\n",
              biggestStep, loudest);

  // A step the size of the whole signal is a voice at full level vanishing.
  check(biggestStep < 0.25 * loudest,
        "the step stays small when the tails are the old ones (" +
            std::to_string(biggestStep / std::max(1.0e-9, loudest)) +
            " of the signal)");

  // ---- and when the oldest voice is the one you least want taken ---------
  //
  // One loud note held since before everything else, with the rest of the pool
  // full of quiet tails. Oldest-first would take exactly the wrong voice.
  auto q = makeFlatParams(0.0f);
  for (auto &o : q.osc) {
    o.attack = 0.002f;
    o.decay = 6.0f;
    o.sustain = 1.0f;
    o.release = 6.0f;
    o.velAmount = 1.0f; // so the tails can be played quietly
  }

  q.osc[0].volume = 0.7f;
  q.global.masterGain = 1.0f;
  q.global.safetyClip = false;

  const auto keeperOwner = std::make_unique<SynthEngine>();
  auto &keeper = *keeperOwner;
  keeper.prepare(sr);
  keeper.setPolyphony(SynthEngine::kMaxPolyphony);

  constexpr int kHeld = 60; // C4
  const auto heldHz = 440.0 * std::exp2((double)(kHeld - 69) / 12.0);

  keeper.noteOn(kHeld, 1.0f, q);

  std::vector<float> kl(512), kr(512);
  for (int i = 0; i < 20; ++i)
    keeper.render(kl.data(), kr.data(), (int)kl.size(), q);

  // Fill the rest of the pool with quiet tails, played and let go at once.
  for (int i = 0; i < SynthEngine::kPoolSize - 1; ++i) {
    keeper.noteOn(24 + i, 0.05f, q);
    keeper.render(kl.data(), kr.data(), (int)kl.size(), q);
    keeper.noteOff(24 + i);
  }

  keeper.render(kl.data(), kr.data(), (int)kl.size(), q);

  check(keeper.getActiveVoiceCount() == SynthEngine::kPoolSize,
        "the pool is full with one loud note held among quiet tails");

  // One more note, with the pool already full.
  keeper.noteOn(80, 1.0f, q);

  std::vector<float> after((size_t)(0.25 * sr)), afterR(after.size());
  keeper.render(after.data(), afterR.data(), (int)after.size(), q);

  const auto heldAfter = binMagnitude(after, heldHz, sr);

  std::printf("  a loud held note among quiet tails: %.4f left at its "
              "fundamental after the pool overflowed\n",
              heldAfter);

  check(heldAfter > 0.02, "the note still being held survives the overflow (" +
                              std::to_string(heldAfter) + ")");
}

/// Voice allocation: the pool stays within its size, the polyphony limit
/// holds after fades, all-sound-off silences the pool, a repeated note reuses
/// its voice, and the sustain pedal holds released notes.
void testVoiceAllocation() {
  section("Voice allocation");

  constexpr double sr = 48000.0;
  constexpr int N = 256;

  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;
  engine.prepare(sr);
  engine.setPolyphony(4);

  auto p = makeFlatParams(0.02f);
  p.osc[0].release = 2.0f;

  std::vector<float> l((size_t)N), r((size_t)N);

  for (int note = 40; note < 60; ++note) {
    engine.noteOn(note, 1.0f, p);
    engine.render(l.data(), r.data(), N, p);
  }

  check(engine.getActiveVoiceCount() <= SynthEngine::kPoolSize,
        "pool is never over-subscribed");

  // Let the stolen tails finish, then only the polyphony limit should still be
  // held.
  for (int i = 0; i < 40; ++i)
    engine.render(l.data(), r.data(), N, p);

  check(engine.getActiveVoiceCount() <= 4,
        "polyphony limit respected after fades (" +
            std::to_string(engine.getActiveVoiceCount()) + " active)");

  engine.allSoundOff();
  check(engine.getActiveVoiceCount() == 0, "all-sound-off silences the pool");

  // Retriggering the same note must reuse its voice.
  engine.noteOn(60, 1.0f, p);
  engine.render(l.data(), r.data(), N, p);
  const int after1 = engine.getActiveVoiceCount();
  engine.noteOn(60, 1.0f, p);
  engine.render(l.data(), r.data(), N, p);
  check(engine.getActiveVoiceCount() == after1,
        "repeated note-on reuses the same voice");

  // Sustain pedal holds released notes.
  engine.allSoundOff();
  p.osc[0].release =
      0.05f; // the 2 s release set above would outlast this sub-test
  engine.setSustainPedal(true);
  engine.noteOn(62, 1.0f, p);
  engine.render(l.data(), r.data(), N, p);
  engine.noteOff(62);
  engine.render(l.data(), r.data(), N, p);
  check(engine.getActiveVoiceCount() == 1, "sustain pedal holds the note");
  engine.setSustainPedal(false);
  for (int i = 0; i < 200; ++i)
    engine.render(l.data(), r.data(), N, p);
  check(engine.getActiveVoiceCount() == 0,
        "releasing the pedal releases the note");
}

// -----------------------------------------------------------------------------
// The Decibels velocity curve, and the conversion the switch on the row makes.
// -----------------------------------------------------------------------------
void testVelocityCurve() {
  section("Velocity curve in decibels");

  const auto db = [](float gain) { return 20.0f * std::log10(gain); };
  constexpr auto kDb = VelocityCurve::Decibels;
  constexpr auto kClassic = VelocityCurve::Classic;

  // Equal steps of velocity are equal steps of dB, and full amount reaches
  // the whole range on the softest note.
  const auto at = [&db](float amount, float velocity) {
    return db(velocityGain(amount, velocity, VelocityCurve::Decibels));
  };

  std::printf("  at 100%%: velocity 0 %.1f dB, 0.25 %.1f, 0.5 %.1f, 0.75 %.1f, "
              "1 %.1f\n",
              at(1.0f, 0.0f), at(1.0f, 0.25f), at(1.0f, 0.5f), at(1.0f, 0.75f),
              at(1.0f, 1.0f));

  check(std::abs(at(1.0f, 0.0f) + kVelocityRangeDb) < 1.0e-3f &&
            std::abs(at(1.0f, 0.5f) + kVelocityRangeDb * 0.5f) < 1.0e-3f &&
            std::abs(at(1.0f, 1.0f)) < 1.0e-4f,
        "at full amount the softest note is 40 dB down, a medium one 20 and "
        "the hardest untouched");

  bool even = true;

  for (int i = 0; i < 10; ++i) {
    const auto step =
        at(1.0f, (float)(i + 1) / 10.0f) - at(1.0f, (float)i / 10.0f);
    even &= std::abs(step - kVelocityRangeDb / 10.0f) < 1.0e-3f;
  }

  check(even, "every tenth of velocity is the same number of dB");

  check(std::abs(at(0.5f, 0.5f) - 0.5f * at(1.0f, 0.5f)) < 1.0e-3f,
        "half the amount is half the dB, where Classic at 50% leaves a medium "
        "note 2.5 dB down");

  check(std::abs(at(-1.0f, 1.0f) - at(1.0f, 0.0f)) < 1.0e-3f &&
            std::abs(at(-1.0f, 0.0f)) < 1.0e-4f,
        "a negative amount is the mirror, taking the hardest note down");

  check(std::abs(velocityGain(0.0f, 0.1f, kDb) - 1.0f) < 1.0e-6f &&
            std::abs(velocityGain(0.0f, 0.1f, kClassic) - 1.0f) < 1.0e-6f,
        "zero amount leaves the fader alone on both curves");

  // The conversion keeps a medium note where it was, in both directions and
  // with the sign kept.
  bool keepsMiddle = true, roundTrips = true;

  for (int i = -10; i <= 10; ++i) {
    const auto classic = (float)i / 10.0f;
    const auto converted = decibelsAmountFor(classic);

    keepsMiddle &= std::abs(velocityGain(classic, 0.5f, kClassic) -
                            velocityGain(converted, 0.5f, kDb)) < 1.0e-5f;
    keepsMiddle &= (classic < 0.0f) == (converted < 0.0f);
    roundTrips &= std::abs(classicAmountFor(converted) - classic) < 1.0e-5f;
  }

  check(keepsMiddle, "converting to dB keeps a medium note at the level it "
                     "had, on both sides of zero");

  check(roundTrips, "and converting back gives the amount it started from");

  std::printf("  Classic 100%% converts to %.3f and 70%% to %.3f\n",
              decibelsAmountFor(1.0f), decibelsAmountFor(0.7f));

  check(std::abs(decibelsAmountFor(1.0f) - 0.30103f) < 1.0e-4f,
        "Classic at full becomes about 30% on the dB curve");

  check(std::abs(classicAmountFor(1.0f) - 1.0f) < 1.0e-6f &&
            std::abs(classicAmountFor(-0.8f) + 1.0f) < 1.0e-6f,
        "a dB amount past what Classic can reach is held at full");

  // Through the engine: the curve the global setting names is the one a note
  // is struck with.
  constexpr double sr = 48000.0;
  SynthEngine engine;
  engine.prepare(sr);

  auto p = makeFlatParams(0.0f);
  p.osc[0].volume = 1.0f;
  p.osc[0].velAmount = 1.0f;

  std::vector<float> l(256), r(256);

  const auto lampFor = [&](VelocityCurve curve) {
    p.global.velocityCurve = curve;
    engine.allSoundOff();
    engine.noteOn(60, 0.5f, p);
    engine.render(l.data(), r.data(), 256, p);
    return engine.getPartialVelocity(0);
  };

  const auto classicLamp = lampFor(kClassic);
  const auto dbLamp = lampFor(kDb);

  check(std::abs(classicLamp - 0.5f) < 1.0e-5f &&
            std::abs(dbLamp - 0.1f) < 1.0e-5f,
        "a medium note at full amount is struck at half its fader on Classic "
        "and a tenth on dB (" +
            std::to_string(classicLamp) + ", " + std::to_string(dbLamp) + ")");
}

void testKeyboardRow() {
  section("The keyboard row");

  // Middle C stays where it is while the tilt turns around it.
  bool middleKept = true;
  for (int i = -20; i <= 20; ++i)
    middleKept &=
        std::abs(keyboardGain((float)i / 20.0f, 60.0) - 1.0f) < 1.0e-6f;

  check(middleKept, "middle C keeps its level at every amount up to 100% "
                    "either way");

  // The slope at full amount, and the side it turns down.
  check(std::abs(keyboardDecibels(1.0f, 48.0) + 24.0f) < 1.0e-4f &&
            std::abs(keyboardDecibels(1.0f, 36.0) + 48.0f) < 1.0e-4f &&
            std::abs(keyboardDecibels(1.0f, 84.0)) < 1.0e-6f,
        "at 100% the keys below middle C fall 24 dB an octave and the keys "
        "above are left alone");

  check(std::abs(keyboardDecibels(-1.0f, 72.0) + 24.0f) < 1.0e-4f &&
            std::abs(keyboardDecibels(-1.0f, 36.0)) < 1.0e-6f,
        "and at -100% it is the keys above");

  // Shaped so the gentle slopes get most of the travel.
  check(std::abs(keyboardTilt(0.5f).dbPerOctave - 6.0f) < 1.0e-4f &&
            std::abs(keyboardTilt(0.25f).dbPerOctave - 1.5f) < 1.0e-4f &&
            std::abs(keyboardTilt(-0.5f).dbPerOctave - 6.0f) < 1.0e-4f,
        "50% is 6 dB an octave and 25% is 1.5");

  // Past 100% the slope holds and the centre moves an octave for every 20%.
  const auto at = [](float amount) { return keyboardTilt(amount); };

  check(std::abs(at(1.2f).centre - 72.0f) < 1.0e-3f &&
            std::abs(at(1.2f).dbPerOctave - 24.0f) < 1.0e-6f &&
            std::abs(at(-1.2f).centre - 48.0f) < 1.0e-3f &&
            std::abs(at(2.0f).centre - 120.0f) < 1.0e-3f &&
            std::abs(at(-2.0f).centre) < 1.0e-3f && at(2.0f).below &&
            !at(-2.0f).below,
        "past 100% the slope stays at 24 and the centre moves an octave for "
        "every 20%, to key 120 at 200% and key 0 at -200%");

  check(std::abs(keyboardDecibels(1.2f, 72.0)) < 1.0e-6f &&
            std::abs(keyboardDecibels(1.2f, 60.0) + 24.0f) < 1.0e-3f,
        "and the fade starts at the moved centre");

  check(std::abs(at(1.0001f).centre - at(1.0f).centre) < 0.01f &&
            std::abs(at(0.9999f).dbPerOctave - at(1.0f).dbPerOctave) < 0.01f,
        "the two halves meet at 100% without a jump");

  // Every step away from zero turns more of the keyboard down, on every key.
  bool monotonic = true;
  for (int key = 0; key <= 127; ++key)
    for (int step = 1; step <= 200; ++step) {
      const auto a = (float)step / 100.0f, b = (float)(step - 1) / 100.0f;
      monotonic &= keyboardGain(a, key) <= keyboardGain(b, key) + 1.0e-7f &&
                   keyboardGain(-a, key) <= keyboardGain(-b, key) + 1.0e-7f;
    }

  check(monotonic, "every step away from zero turns each key down further or "
                   "leaves it, on both sides");

  bool neverLouder = true;
  for (int key = 0; key <= 127; ++key)
    for (int step = -200; step <= 200; ++step)
      neverLouder &= keyboardGain((float)step / 100.0f, key) <= 1.0f;

  check(neverLouder, "and no amount ever raises a key above the fader");

  // Through the engine, on a partial and on the noise.
  constexpr double sr = 48000.0;
  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;

  std::vector<float> l(4800), r(4800);

  const auto settled = [&](SynthParams &p, int note) {
    engine.prepare(sr);
    engine.noteOn(note, 1.0f, p);
    engine.render(l.data(), r.data(), (int)l.size(), p);
    return std::pair<float, float>{engine.getPartialLevel(0),
                                   engine.getPartialKeyboard(0)};
  };

  auto p = makeFlatParams(0.0f);
  p.osc[0].volume = 0.5f;
  p.osc[0].sustain = 1.0f;

  const auto flat = settled(p, 48);
  p.osc[0].keyAmount = 1.0f;
  const auto tilted = settled(p, 48);

  std::printf("  C3 at 100%%: level %.4f against %.4f, lamp %.4f\n",
              tilted.first, flat.first, tilted.second);

  check(std::abs(flat.second - 1.0f) < 1.0e-6f &&
            std::abs(tilted.second - 0.0631f) < 1.0e-4f &&
            std::abs(tilted.first / flat.first - tilted.second) < 1.0e-3f,
        "an octave under middle C at 100% plays 24 dB down, which the lamp "
        "shows");

  // The key number decides, whatever the pitch.
  p.global.bendSemitones = 2.0f;
  for (auto &o : p.osc)
    o.tuneBlend = 1.0f;

  const auto bent = settled(p, 48);

  check(std::abs(bent.second - tilted.second) < 1.0e-6f,
        "bend and TUNE leave the level alone, since the row reads the key");

  p = makeFlatParams(0.0f);
  p.noise.volume = 0.5f;
  p.noise.keyAmount = -1.0f;

  engine.prepare(sr);
  engine.noteOn(84, 1.0f, p);
  engine.render(l.data(), r.data(), (int)l.size(), p);

  check(std::abs(engine.getNoiseKeyboard() - 0.003981f) < 1.0e-5f,
        "the noise channel has its own row, two octaves above middle C at "
        "-100% being 48 dB down (" +
            std::to_string(engine.getNoiseKeyboard()) + ")");

  // Under Glide the level follows the key across smoothly.
  {
    p = makeFlatParams(0.0f);
    p.osc[0].volume = 0.5f;
    p.osc[0].sustain = 1.0f;
    p.osc[0].keyAmount = 1.0f;
    p.osc[0].glideSeconds = 0.4f;
    p.global.glideMode = GlideMode::Time;

    engine.prepare(sr);
    engine.setPolyphony(1);
    engine.setLegato(true);
    engine.noteOn(36, 1.0f, p);
    engine.render(l.data(), r.data(), 4800, p);

    const auto low = engine.getPartialKeyboard(0);
    engine.noteOn(60, 1.0f, p);

    float last = low, biggestStep = 0.0f;
    bool rising = true;
    std::vector<float> chunk(256), chunkR(256);

    for (int i = 0; i < (int)(0.5 * sr) / 256; ++i) {
      engine.render(chunk.data(), chunkR.data(), 256, p);
      const auto now = engine.getPartialKeyboard(0);
      rising &= now >= last - 1.0e-6f;
      biggestStep = std::max(biggestStep, std::abs(20.0f * std::log10(now) -
                                                   20.0f * std::log10(last)));
      last = now;
    }

    std::printf("  glide C2 to C4: lamp %.4f to %.4f, largest step %.2f dB\n",
                low, last, biggestStep);

    check(std::abs(low - 0.003981f) < 1.0e-4f &&
              std::abs(last - 1.0f) < 1.0e-5f,
          "a glide from two octaves below middle C starts 48 dB down and "
          "arrives at the fader");

    check(rising && biggestStep < 1.0f,
          "and the level follows the key there in steps under a dB, without "
          "a jump");
  }
}

// -----------------------------------------------------------------------------
// 9. Modulation actually modulates.
// -----------------------------------------------------------------------------
// -----------------------------------------------------------------------------
// 10. Velocity is per partial, so a soft note can be a different timbre as well
//     as a quieter one.
// -----------------------------------------------------------------------------
void testPerPartialVelocity() {
  section("Per-partial velocity");

  constexpr double sr = 48000.0;
  constexpr int N = 24000;

  auto measure = [&](float velocity) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);

    auto p = makeFlatParams(0.0f);
    for (auto &o : p.osc)
      o.tuneBlend = 1.0f;

    // Partial 1 ignores velocity entirely, partial 4 follows it completely.
    p.osc[0].volume = 0.4f;
    p.osc[0].velAmount = 0.0f;
    p.osc[3].volume = 0.4f;
    p.osc[3].velAmount = 1.0f;

    engine.noteOn(57, velocity, p);
    std::vector<float> l((size_t)N), r((size_t)N);
    engine.render(l.data(), r.data(), N, p);

    return std::pair<double, double>{binMagnitude(l, 220.0, sr),
                                     binMagnitude(l, 880.0, sr)};
  };

  const auto hard = measure(1.0f);
  const auto soft = measure(0.25f);

  check(std::abs(hard.first - soft.first) < 0.02 * hard.first,
        "the insensitive partial is unchanged by velocity");
  check(soft.second < 0.4 * hard.second,
        "the sensitive partial drops when played softly");

  // The point of the feature: the balance between partials moves, so the tone
  // itself changes along with the level.
  const double hardRatio = hard.second / hard.first;
  const double softRatio = soft.second / soft.first;
  std::printf("  partial 4 / partial 1: %.3f hard, %.3f soft\n", hardRatio,
              softRatio);
  check(softRatio < 0.5 * hardRatio, "the spectral balance shifts with touch");

  // A uniform setting must still behave like a plain velocity control.
  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;
  engine.prepare(sr);
  auto p = makeFlatParams(0.02f);
  for (auto &o : p.osc)
    o.velAmount = 1.0f;

  engine.noteOn(57, 0.5f, p);
  std::vector<float> l((size_t)N), r((size_t)N);
  engine.render(l.data(), r.data(), N, p);

  float peakHalf = 0.0f;
  for (int n = 0; n < N; ++n)
    peakHalf = std::max(peakHalf, std::abs(l[(size_t)n]));

  const auto fullOwner = std::make_unique<SynthEngine>();
  auto &full = *fullOwner;
  full.prepare(sr);
  full.noteOn(57, 1.0f, p);
  std::vector<float> l2((size_t)N), r2((size_t)N);
  full.render(l2.data(), r2.data(), N, p);

  float peakFull = 0.0f;
  for (int n = 0; n < N; ++n)
    peakFull = std::max(peakFull, std::abs(l2[(size_t)n]));

  check(std::abs(peakHalf / peakFull - 0.5f) < 0.05f,
        "uniform full sensitivity scales level linearly with velocity");

  // --- the inverted half --------------------------------------------------
  auto atVelocity = [&](float amount, float velocity) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);

    auto p = makeFlatParams(0.0f);
    for (auto &o : p.osc) {
      o.tuneBlend = 1.0f;
      o.volume = 0.0f;
    }
    p.osc[0].volume = 0.5f;
    p.osc[0].velAmount = amount;

    engine.noteOn(57, velocity, p);
    std::vector<float> l((size_t)N), r((size_t)N);
    engine.render(l.data(), r.data(), N, p);
    return binMagnitude(l, 220.0, sr);
  };

  const double invertedSoft = atVelocity(-1.0f, 0.05f);
  const double invertedHard = atVelocity(-1.0f, 1.0f);
  check(invertedSoft > 5.0 * invertedHard,
        "a negative amount makes soft playing the loud end");
  check(invertedHard < 0.02 * invertedSoft,
        "full negative silences a hard hit");

  // Zero is the hinge: both directions leave the level there as it is.
  check(std::abs(atVelocity(0.0f, 0.1f) - atVelocity(0.0f, 1.0f)) <
            0.02 * atVelocity(0.0f, 1.0f),
        "zero amount ignores velocity from either side");

  // Mirror image: -0.5 at velocity v should match +0.5 at 1 - v.
  check(std::abs(atVelocity(-0.5f, 0.25f) - atVelocity(0.5f, 0.75f)) <
            0.02 * atVelocity(0.5f, 0.75f),
        "the two halves are mirror images");

  // The point of the feature: opposite signs crossfade two sets of partials.
  {
    auto balance = [&](float velocity) {
      const auto engineOwner = std::make_unique<SynthEngine>();
      auto &engine = *engineOwner;
      engine.prepare(sr);

      auto p = makeFlatParams(0.0f);
      for (auto &o : p.osc) {
        o.tuneBlend = 1.0f;
        o.volume = 0.0f;
      }
      p.osc[0].volume = 0.5f;
      p.osc[0].velAmount = -1.0f; // soft timbre
      p.osc[3].volume = 0.5f;
      p.osc[3].velAmount = 1.0f; // hard timbre

      engine.noteOn(57, velocity, p);
      std::vector<float> l((size_t)N), r((size_t)N);
      engine.render(l.data(), r.data(), N, p);
      return binMagnitude(l, 880.0, sr) / binMagnitude(l, 220.0, sr);
    };

    const double soft = balance(0.15f);
    const double hard = balance(0.95f);
    std::printf("  partial 4 / partial 1: %.3f soft, %.3f hard\n", soft, hard);
    check(hard > 10.0 * soft,
          "opposite signs crossfade between two timbres across the range");
  }
}

// -----------------------------------------------------------------------------
// 11. Stereo spread must be symmetric, balanced, and actually wide where a real
//     spectrum keeps its energy.
// -----------------------------------------------------------------------------
void testPanning() {
  section("Panning");

  constexpr double sr = 48000.0;
  constexpr int N = 24000;
  constexpr double f0 = 110.0; // A2, so all 32 partials stay under Nyquist

  struct Rendered {
    std::vector<float> l, r;
  };

  /// Renders with a pan position per partial, taken from fn(index).
  const auto render = [&](auto &&fn, bool rollOff) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);

    auto p = makeFlatParams(0.02f);
    for (int i = 0; i < kNumHarmonics; ++i) {
      p.osc[(size_t)i].tuneBlend = 1.0f;
      p.osc[(size_t)i].pan = (float)fn(i);

      if (rollOff)
        p.osc[(size_t)i].volume = i < 8 ? 0.02f / (float)(i + 1) : 0.0f;
    }

    engine.noteOn(45, 1.0f, p);
    Rendered out{std::vector<float>((size_t)N), std::vector<float>((size_t)N)};
    engine.render(out.l.data(), out.r.data(), N, p);
    return out;
  };

  /// Where each partial ended up, as -1 hard left to +1 hard right, read back
  /// out of the rendered audio.
  ///
  /// Measured as a balance of power, which is what an equal-power pan law is
  /// defined against: half left means half the power on the right.
  const auto balances = [&](const Rendered &x) {
    std::vector<double> b;

    for (int n = 1; n <= kNumHarmonics; ++n) {
      const double ml = binMagnitude(x.l, f0 * n, sr);
      const double mr = binMagnitude(x.r, f0 * n, sr);
      const double pl = ml * ml, pr = mr * mr;

      b.push_back(pl + pr > 1.0e-24 ? (pr - pl) / (pr + pl) : 0.0);
    }

    return b;
  };

  const auto imbalanceDb = [&](const Rendered &x) {
    double sl = 0.0, sr = 0.0;

    for (int n = 0; n < N; ++n) {
      sl += (double)x.l[(size_t)n] * x.l[(size_t)n];
      sr += (double)x.r[(size_t)n] * x.r[(size_t)n];
    }

    return 20.0 * std::log10(std::sqrt(sr / N) / std::sqrt(sl / N));
  };

  // Everything centred must be exactly mono.
  {
    const auto mono = render([](int) { return 0.0; }, false);
    float worst = 0.0f;

    for (int n = 0; n < N; ++n)
      worst = std::max(worst, std::abs(mono.l[(size_t)n] - mono.r[(size_t)n]));

    check(worst < 1.0e-7f, "centred partials leave the channels identical");
  }

  // A partial put somewhere has to arrive there. Odd partials hard left, even
  // hard right, which is a placement only a per-partial pan can make.
  {
    const auto split =
        render([](int i) { return (i % 2) == 0 ? -1.0 : 1.0; }, false);
    const auto b = balances(split);

    double worstLeft = 0.0, worstRight = 0.0;

    for (int i = 0; i < kNumHarmonics; ++i) {
      if ((i % 2) == 0)
        worstLeft = std::max(worstLeft, b[(size_t)i] + 1.0);
      else
        worstRight = std::max(worstRight, 1.0 - b[(size_t)i]);
    }

    std::printf("  hard panned: worst error left %.4f, right %.4f\n", worstLeft,
                worstRight);

    check(worstLeft < 0.01 && worstRight < 0.01,
          "each partial arrives where it was put");
  }

  // Half left has to land exactly half left: equal power means the number on
  // the knob and the number in the audio agree.
  {
    const auto half = render([](int) { return -0.5; }, false);
    const auto b = balances(half);

    double worst = 0.0;
    for (auto v : b)
      worst = std::max(worst, std::abs(v + 0.5));

    std::printf("  half left: worst error %.4f\n", worst);
    check(worst < 0.02, "a partial at half left images at half left");
  }

  // Equal power, so a partial sweeping across holds its level in the middle
  // and at the edges.
  {
    double loudest = 0.0, quietest = 1.0e9;

    for (float pan : {-1.0f, -0.5f, 0.0f, 0.5f, 1.0f}) {
      const auto x = render([pan](int) { return (double)pan; }, false);

      double energy = 0.0;
      for (int n = 0; n < N; ++n)
        energy += (double)x.l[(size_t)n] * x.l[(size_t)n] +
                  (double)x.r[(size_t)n] * x.r[(size_t)n];

      loudest = std::max(loudest, energy);
      quietest = std::min(quietest, energy);
    }

    const auto spreadDb = 10.0 * std::log10(loudest / quietest);
    std::printf("  loudness across the sweep varies by %.2f dB\n", spreadDb);

    check(spreadDb < 0.1, "panning holds the level as it crosses the field");
  }

  // Mirrored pairs, widening up the series, written into the pans as a preset
  // would.
  const auto fan = [](int i) {
    constexpr int lastPair = kNumHarmonics / 2 - 1;

    const int pairIndex = i / 2;
    const bool second = (i % 2) != 0;
    const bool flip = (pairIndex % 2) != 0;

    return (second != flip ? 1.0 : -1.0) *
           std::sqrt((double)pairIndex / (double)lastPair);
  };

  const auto wide = render(fan, false);
  auto sorted = balances(wide);
  std::sort(sorted.begin(), sorted.end());

  double worstMirror = 0.0;
  for (int k = 0; k < kNumHarmonics / 2; ++k)
    worstMirror = std::max(
        worstMirror,
        std::abs(sorted[(size_t)k] + sorted[(size_t)(kNumHarmonics - 1 - k)]));

  std::printf("  mirrored fan: worst mirror error %.4f\n", worstMirror);
  check(worstMirror < 0.01, "every position in the fan has an opposite number");
  check(sorted.front() < -0.99, "the field reaches hard left");
  check(sorted.back() > 0.99, "the field reaches hard right");

  const double flatDb = imbalanceDb(wide);
  std::printf("  channel imbalance: %+.2f dB flat", flatDb);
  check(std::abs(flatDb) < 0.2, "a flat spectrum stays centred");

  // A rolled-off spectrum must stay centred too, and must still be placed where
  // its energy actually lives.
  const auto rolled = render(fan, true);
  const double rolledDb = imbalanceDb(rolled);
  std::printf(", %+.2f dB rolled off\n", rolledDb);
  check(std::abs(rolledDb) < 0.5, "a 1/n spectrum stays centred");

  auto rb = balances(rolled);
  double widest = 0.0;
  for (int n = 0; n < 8; ++n)
    widest = std::max(widest, std::abs(rb[(size_t)n]));

  std::printf("  widest of the first eight partials: %.3f\n", widest);
  check(widest > 0.2,
        "the partials carrying the energy are actually placed, not bunched "
        "in the middle");
}

// -----------------------------------------------------------------------------
// 12. Aftertouch adds to the fader, so a strip parked at silence can be brought
//     in by pressure alone.
// -----------------------------------------------------------------------------
void testAftertouch() {
  section("Aftertouch");

  constexpr double sr = 48000.0;
  constexpr int N = 24000;

  auto build = [&](float atAmount, float volume) {
    auto p = makeFlatParams(0.0f);
    for (auto &o : p.osc) {
      o.tuneBlend = 1.0f;
      o.volume = 0.0f;
      o.atAmount = 0.0f;
      o.velAmount = 0.0f;
    }
    p.osc[0].volume = volume;
    p.osc[0].atAmount = atAmount;
    p.osc[0].velAmount = 1.0f;
    return p;
  };

  auto level = [&](float atAmount, float volume, float pressure, float velocity,
                   bool poly) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);

    auto p = build(atAmount, volume);
    if (!poly)
      p.global.aftertouch = pressure;

    engine.noteOn(57, velocity, p);
    if (poly)
      engine.setPolyPressure(57, pressure);

    std::vector<float> l((size_t)N), r((size_t)N);
    engine.render(l.data(), r.data(), N, p);
    return binMagnitude(l, 220.0, sr);
  };

  check(level(1.0f, 0.0f, 0.0f, 1.0f, false) < 1.0e-4,
        "a fader at zero with no pressure is silent");

  const double pressed = level(1.0f, 0.0f, 1.0f, 1.0f, false);
  check(pressed > 0.1, "pressure alone brings the partial in");

  // The whole point of adding: the pressure works at any velocity.
  const double softKey = level(1.0f, 0.0f, 1.0f, 0.05f, false);
  check(std::abs(softKey - pressed) < 0.02 * pressed,
        "aftertouch is independent of velocity");

  const double viaPoly = level(1.0f, 0.0f, 1.0f, 1.0f, true);
  check(std::abs(viaPoly - pressed) < 0.02 * pressed,
        "polyphonic aftertouch reaches the voice");

  // Additive: pressure lifts a partly open fader further.
  const double faderOnly = level(0.0f, 0.4f, 0.0f, 1.0f, false);
  const double faderPlus = level(0.3f, 0.4f, 1.0f, 1.0f, false);
  check(faderPlus > faderOnly * 1.2, "pressure adds on top of the fader");

  check(level(0.0f, 0.4f, 1.0f, 1.0f, false) < faderOnly * 1.02,
        "a strip with no aftertouch amount ignores pressure");

  // A negative amount subtracts, so pressure fades an open strip out.
  check(level(-0.3f, 0.4f, 1.0f, 1.0f, false) < faderOnly * 0.8,
        "negative aftertouch fades a partial out under pressure");
  check(level(-1.0f, 0.4f, 1.0f, 1.0f, false) < 1.0e-4,
        "enough negative aftertouch silences it entirely");

  // Seven-bit pressure arriving at MIDI rate must move the gain smoothly.
  {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);

    auto p = build(1.0f, 0.0f);
    engine.noteOn(45, 1.0f, p); // low note, so a legitimate slope stays small

    constexpr int block = 2048;
    std::vector<float> a((size_t)block), b((size_t)block);
    engine.render(a.data(), b.data(), block, p);

    p.global.aftertouch = 1.0f; // slam it from zero to full
    std::vector<float> c((size_t)block), d((size_t)block);
    engine.render(c.data(), d.data(), block, p);

    float worst = 0.0f;
    for (int n = 1; n < block; ++n)
      worst = std::max(worst, std::abs(c[(size_t)n] - c[(size_t)n - 1]));

    std::printf("  max step on a full pressure jump: %.5f\n", worst);
    check(worst < 0.05f, "a pressure jump is smoothed, not stepped");
  }

  // ---- a key struck under held pressure starts where the controller is ----
  //
  // Pressure already standing when the key goes down is a controller the player
  // has left still, so the note begins there. Ramping up to it spends the first
  // 15 ms at the wrong level: a thump with a negative amount, a fade in with a
  // positive one.
  {
    auto p = makeFlatParams(0.0f);
    for (auto &o : p.osc) {
      o.tuneBlend = 1.0f;
      o.sustain = 1.0f;
      o.attack = 0.0f;
      o.release = 0.0f;
      o.volume = 0.0f;
      o.audible = false;
    }

    p.osc[0].audible = true;
    p.osc[0].volume = 1.0f;
    p.osc[0].atAmount = -1.0f;
    p.global.masterGain = 1.0f;
    p.global.safetyClip = false;

    // Full pressure already on the channel before the key goes down, which is
    // what a bench test with the aftertouch slider parked at 127 does.
    p.global.aftertouch = 1.0f;

    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(8);
    engine.noteOn(60, 1.0f, p);

    // The first 60 ms, well past the 15 ms the smoothing takes.
    std::vector<float> a(2880), b(2880);
    engine.render(a.data(), b.data(), 2880, p);

    float peak = 0.0f;
    for (auto v : a)
      peak = std::max(peak, std::abs(v));

    std::printf("  struck under held pressure, a cancelling amount peaks at "
                "%.5f\n",
                peak);

    check(peak < 1.0e-4f,
          "a key struck under held pressure starts at that pressure rather "
          "than thumping its way down to it (" +
              std::to_string(peak) + ")");

    // And the other way about: a row that adds starts added.
    p.osc[0].atAmount = 1.0f;
    p.osc[0].volume = 0.0f;

    const auto riseOwner = std::make_unique<SynthEngine>();
    auto &rise = *riseOwner;
    rise.prepare(sr);
    rise.setPolyphony(8);
    rise.noteOn(60, 1.0f, p);

    std::vector<float> c(480), d(480); // 10 ms, inside the smoothing
    rise.render(c.data(), d.data(), 480, p);

    float early = 0.0f;
    for (auto v : c)
      early = std::max(early, std::abs(v));

    std::vector<float> e(4800), f(4800);
    rise.render(e.data(), f.data(), 4800, p);

    float settled = 0.0f;
    for (auto v : e)
      settled = std::max(settled, std::abs(v));

    std::printf("  and an adding amount is at %.3f within 10 ms against "
                "%.3f settled\n",
                early, settled);

    check(settled > 0.1f && early > 0.9f * settled,
          "and one that adds is at its level from the first block rather than "
          "fading in (" +
              std::to_string(early) + " against " + std::to_string(settled) +
              ")");
  }
}

// -----------------------------------------------------------------------------
// 13. Pitch drift: smooth random wander, a different rate per partial and per
//     note, and continuous.
// -----------------------------------------------------------------------------
void testDrift() {
  section("Pitch drift");

  // --- the generator on its own ---------------------------------------------
  {
    Xorshift rng(12345u);
    SmoothRandom sr;
    sr.restart(rng, 1.0, 1000.0); // one new point per 1000 steps

    float previous = sr.current();
    float worstStep = 0.0f, lowest = 1.0f, highest = -1.0f;

    for (int i = 0; i < 200000; ++i) {
      const float v = sr.advance(rng);
      worstStep = std::max(worstStep, std::abs(v - previous));
      lowest = std::min(lowest, v);
      highest = std::max(highest, v);
      previous = v;
    }

    std::printf("  generator: range %.3f to %.3f, largest step %.5f\n", lowest,
                highest, worstStep);

    // Sample and hold would show steps approaching the full 2.0 range here.
    check(worstStep < 0.02f, "the contour is smooth, not stepped");
    check(lowest < -0.5f && highest > 0.5f, "it uses the range");
    check(lowest > -1.35f && highest < 1.35f, "it stays near +-1");

    // It must actually keep wandering.
    double sum = 0.0;
    for (int i = 0; i < 20000; ++i)
      sum += std::abs(sr.advance(rng));
    check(sum / 20000.0 > 0.1, "the contour keeps moving");
  }

  // --- two streams must be independent --------------------------------------
  //
  // Correlation is only meaningful over many independent draws, so the raw
  // generator is checked directly and the contour is run long enough to gather
  // thousands of points.
  {
    Xorshift a(1u), b(2u); // adjacent seeds are the hard case for xorshift
    double dot = 0.0, ea = 0.0, eb = 0.0;

    for (int i = 0; i < 200000; ++i) {
      const double u = a.bipolar(), v = b.bipolar();
      dot += u * v;
      ea += u * u;
      eb += v * v;
    }

    const double raw = dot / std::sqrt(ea * eb);
    std::printf("  raw generator correlation: %+.4f\n", raw);
    check(std::abs(raw) < 0.02, "adjacent seeds give uncorrelated streams");
  }

  {
    Xorshift a(1u), b(2u);
    SmoothRandom x, y;
    x.restart(a, 10.0, 1000.0); // a new point every 100 steps
    y.restart(b, 10.0, 1000.0);

    constexpr int steps = 500000; // about 5000 points each
    double dot = 0.0, ex = 0.0, ey = 0.0;

    for (int i = 0; i < steps; ++i) {
      const double u = x.advance(a), v = y.advance(b);
      dot += u * v;
      ex += u * u;
      ey += v * v;
    }

    const double correlation = dot / std::sqrt(ex * ey);
    std::printf("  contour correlation over ~5000 points: %+.4f\n",
                correlation);
    check(std::abs(correlation) < 0.08, "separate contours are uncorrelated");
  }

  // --- in the synth ---------------------------------------------------------
  constexpr double sr = 48000.0;
  constexpr int N = 48000;

  auto renderOne = [&](float driftCents, int note) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);

    auto p = makeFlatParams(0.0f);
    for (auto &o : p.osc) {
      o.tuneBlend = 1.0f;
      o.volume = 0.0f;
    }
    p.osc[0].volume = 0.5f;
    p.osc[0].driftCents = driftCents;

    engine.noteOn(note, 1.0f, p);
    std::vector<float> l((size_t)N), r((size_t)N);
    engine.render(l.data(), r.data(), N, p);
    return l;
  };

  // Drift at zero must leave the pitch untouched.
  const auto clean = renderOne(0.0f, 57);
  const auto drifted = renderOne(25.0f, 57);

  const double cleanCarrier = binMagnitude(clean, 220.0, sr);
  const double driftedCarrier = binMagnitude(drifted, 220.0, sr);

  check(cleanCarrier > 0.1, "the undrifted partial is present");
  check(driftedCarrier < 0.98 * cleanCarrier,
        "drift smears the carrier out of its bin");

  bool finite = true;
  for (int n = 0; n < N; ++n)
    finite &= std::isfinite(drifted[(size_t)n]);
  check(finite, "drifted output is finite");

  // The wander is shallow by design: a hard cap keeps this chorusing rather
  // than vibrato.
  check(binMagnitude(drifted, 220.0 * 1.02, sr) < 0.05 * cleanCarrier,
        "drift stays close to the nominal pitch");

  // Two notes on the same engine must receive different contours. This has to
  // share one engine: a fresh one is reseeded and would legitimately repeat.
  {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);

    auto p = makeFlatParams(0.0f);
    for (auto &o : p.osc) {
      o.tuneBlend = 1.0f;
      o.volume = 0.0f;
    }
    p.osc[0].volume = 0.5f;
    p.osc[0].driftCents = 25.0f;

    auto play = [&] {
      engine.allSoundOff();
      engine.noteOn(57, 1.0f, p);
      std::vector<float> l((size_t)N), r((size_t)N);
      engine.render(l.data(), r.data(), N, p);
      return l;
    };

    const auto first = play();
    const auto second = play();

    double difference = 0.0;
    for (int n = 0; n < N; ++n)
      difference += std::abs(first[(size_t)n] - second[(size_t)n]);

    std::printf("  divergence between two notes: %.1f\n", difference);
    check(difference > 100.0, "consecutive notes drift differently");
  }
}

// -----------------------------------------------------------------------------
// 14. The per-partial meter has to follow what is actually coming out, so the
//     display stays with the sound.
// -----------------------------------------------------------------------------
void testPartialMetering() {
  section("Per-partial metering");

  constexpr double sr = 48000.0;
  constexpr int block = 512;

  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;
  engine.prepare(sr);

  auto p = makeFlatParams(0.0f);
  for (int i = 0; i < kNumHarmonics; ++i) {
    p.osc[(size_t)i].tuneBlend = 1.0f;
    p.osc[(size_t)i].volume = i < 4 ? 0.8f / (float)(i + 1) : 0.0f;
  }

  std::vector<float> l((size_t)block), r((size_t)block);

  engine.render(l.data(), r.data(), block, p);
  bool allQuiet = true;
  for (int i = 0; i < kNumHarmonics; ++i)
    allQuiet &= engine.getPartialLevel(i) < 1.0e-6f;
  check(allQuiet, "meters read zero while nothing sounds");

  engine.noteOn(45, 1.0f, p);
  for (int b = 0; b < 20; ++b)
    engine.render(l.data(), r.data(), block, p);

  // The meter should trace the fader shape it was given.
  for (int i = 0; i < 4; ++i)
    check(engine.getPartialLevel(i) > 0.5f * 0.8f / (float)(i + 1),
          "partial " + std::to_string(i + 1) + " meters near its fader");

  for (int i = 4; i < kNumHarmonics; ++i)
    check(engine.getPartialLevel(i) < 1.0e-6f,
          "silent partial " + std::to_string(i + 1) + " meters zero");

  check(engine.getPartialLevel(0) > engine.getPartialLevel(1),
        "the meters follow the spectral shape");

  // Muting has to show, since the meter is meant to say what you can hear.
  p.osc[0].audible = false;
  for (int b = 0; b < 4; ++b)
    engine.render(l.data(), r.data(), block, p);
  check(engine.getPartialLevel(0) < 1.0e-6f, "a muted partial meters zero");

  p.osc[0].audible = true;

  // And it has to fall away with the release.
  engine.allNotesOff();
  for (int b = 0; b < 400; ++b)
    engine.render(l.data(), r.data(), block, p);

  bool decayed = true;
  for (int i = 0; i < kNumHarmonics; ++i)
    decayed &= engine.getPartialLevel(i) < 1.0e-4f;
  check(decayed, "meters fall to zero once the note has released");

  // The master meter has to report the finished output, after master gain and
  // the clipper, so it says what actually leaves the plugin.
  {
    const auto outOwner = std::make_unique<SynthEngine>();
    auto &out = *outOwner;
    out.prepare(sr);

    auto q = makeFlatParams(0.05f);
    q.global.masterGain = 1.0f;
    q.global.safetyClip = false;

    out.render(l.data(), r.data(), block, q);
    check(out.getOutputLevelLeft() < 1.0e-6f &&
              out.getOutputLevelRight() < 1.0e-6f,
          "output meter is zero when idle");

    out.noteOn(45, 1.0f, q);
    for (int b = 0; b < 20; ++b)
      out.render(l.data(), r.data(), block, q);

    float actual = 0.0f;
    for (int n = 0; n < block; ++n)
      actual = std::max(actual, std::abs(l[(size_t)n]));

    check(out.getOutputLevelLeft() >= actual - 1.0e-6f,
          "output meter is at least the buffer peak");
    check(out.getOutputLevelLeft() > 0.01f,
          "output meter reads a sounding patch");

    // Halving the master gain has to halve the reading.
    const float loud = out.getOutputLevelLeft();
    q.global.masterGain = 0.5f;
    for (int b = 0; b < 40; ++b)
      out.render(l.data(), r.data(), block, q);

    check(std::abs(out.getOutputLevelLeft() / loud - 0.5f) < 0.05f,
          "output meter tracks master gain");

    // Mono until spread is dialled in, which is why the two are reported
    // separately at all.
    check(std::abs(out.getOutputLevelLeft() - out.getOutputLevelRight()) <
              1.0e-6f,
          "the channels match with no spread");

    q.global.masterGain = 1.0f;
    for (auto &o : q.osc)
      o.volume = 0.0f;

    q.osc[3].volume = 0.5f; // a partial placed off centre
    q.osc[3].pan = 0.9f;

    const auto wideOwner = std::make_unique<SynthEngine>();
    auto &wide = *wideOwner;
    wide.prepare(sr);
    wide.noteOn(45, 1.0f, q);
    for (int b = 0; b < 20; ++b)
      wide.render(l.data(), r.data(), block, q);

    check(std::abs(wide.getOutputLevelLeft() - wide.getOutputLevelRight()) >
              0.05f * wide.getOutputLevelLeft(),
          "spread drives the channels apart");
  }
}

// -----------------------------------------------------------------------------
// 15. A delayed partial has to stay out of the mix until its time comes.
// -----------------------------------------------------------------------------
void testEnvelopeDelay() {
  section("Envelope delay");

  constexpr double sr = 48000.0;
  constexpr int block = 4800; // 100 ms

  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;
  engine.prepare(sr);

  auto p = makeFlatParams(0.0f);
  for (auto &o : p.osc) {
    o.tuneBlend = 1.0f;
    o.volume = 0.0f;
  }
  p.osc[0].volume = 0.5f; // immediate
  p.osc[3].volume = 0.5f; // held back
  p.osc[3].delay = 0.30f;
  p.osc[3].attack = 0.01f;

  std::vector<float> l((size_t)block), r((size_t)block);
  engine.noteOn(45, 1.0f, p);

  auto slice = [&] {
    engine.render(l.data(), r.data(), block, p);
    return std::pair<double, double>{binMagnitude(l, 110.0, sr),
                                     binMagnitude(l, 440.0, sr)};
  };

  const auto first = slice(); // 0 to 100 ms
  check(first.first > 0.05, "the undelayed partial sounds immediately");
  check(first.second < 0.002, "the delayed partial is absent while it waits (" +
                                  std::to_string(first.second) + ")");

  slice(); // 100 to 200 ms, still waiting
  slice(); // 200 to 300 ms, arriving

  const auto after = slice(); // 300 to 400 ms
  check(after.second > 0.05, "the delayed partial arrives once its time is up");
  check(after.first > 0.05, "the undelayed partial is still going");

  engine.allSoundOff();
}

// -----------------------------------------------------------------------------
// 16. The noise channel: broadband, enveloped like a strip, tilted by colour.
// -----------------------------------------------------------------------------
/// Runs one envelope directly and reports the level at every sample, which is
/// the only way to see the shape itself. A spectrum only hints at it.
std::vector<float> envelopeTrace(double sr, float sustain, float swell,
                                 float offLevel, float release,
                                 double holdSeconds, double tailSeconds,
                                 float lift = 1.0f) {
  Envelope env;
  env.setSampleRate(sr);
  env.configure(0.0f, 0.002f, 0.05f, sustain, swell, offLevel, release);
  env.noteOn(true);

  std::vector<float> out;
  out.reserve((size_t)((holdSeconds + tailSeconds) * sr));

  for (int n = 0; n < (int)(holdSeconds * sr); ++n)
    out.push_back(env.tick());

  env.noteOff(lift);

  for (int n = 0; n < (int)(tailSeconds * sr); ++n)
    out.push_back(env.tick());

  return out;
}

/// The key-off stage: a swell to its own level when the key comes up, then the
/// release, with a level of zero leaving a plain release.
void testKeyOffEnvelope() {
  section("Key-off envelope");

  constexpr double sr = 48000.0;
  constexpr double hold = 0.5;

  const auto at = [&](const std::vector<float> &v, double seconds) {
    const auto i = (size_t)(seconds * sr);
    return i < v.size() ? (double)v[i] : 0.0;
  };

  const auto peakAfter = [&](const std::vector<float> &v, double from,
                             double to) {
    double m = 0.0;
    for (auto i = (size_t)(from * sr); i < (size_t)(to * sr) && i < v.size();
         ++i)
      m = std::max(m, (double)v[i]);

    return m;
  };

  // ---- a key-off level of zero is a plain release ---------------------------
  {
    const auto trace = envelopeTrace(sr, 0.5f, 0.2f, 0.0f, 0.4f, hold, 2.0);

    check(std::abs(at(trace, 0.4) - 0.5) < 1.0e-4,
          "it sustains at the sustain level");

    // Straight down from the sustain, below it all the way.
    check(peakAfter(trace, hold, hold + 2.0) <= 0.5 + 1.0e-6,
          "the release never rises above the sustain");

    // Within 1% after the release time, which is the convention everywhere
    // else in this envelope.
    check(at(trace, hold + 0.4) < 0.5 * 0.02,
          "and is down to 1% after the release time (" +
              std::to_string(at(trace, hold + 0.4)) + ")");
  }

  // ---- a key-off level above the sustain: the point of the exercise ---------
  {
    const auto trace = envelopeTrace(sr, 0.3f, 0.15f, 0.9f, 0.5f, hold, 3.0);

    const auto peak = peakAfter(trace, hold, hold + 3.0);
    std::printf("  sustain 0.30, key-off level 0.90: peak after the key is "
                "let go %.3f\n",
                peak);

    check(peak > 0.85, "letting go can be louder than holding");
    check(std::abs(at(trace, hold + 0.15) - 0.9) < 1.0e-3,
          "the swell arrives at the key-off level on time (" +
              std::to_string(at(trace, hold + 0.15)) + ")");

    // Rising the whole way there, landing on the target from below.
    // Up to the last sample of the swell itself: one further along is the
    // first sample of the release, which is meant to be lower.
    bool rising = true;
    for (auto i = (size_t)(hold * sr); i + 1 < (size_t)((hold + 0.15) * sr);
         ++i)
      rising &= trace[i + 1] >= trace[i] - 1.0e-6f;

    check(rising, "and gets there without wobbling on the way");

    check(at(trace, hold + 0.15 + 0.5) < 0.9 * 0.02,
          "then releases from there on schedule (" +
              std::to_string(at(trace, hold + 0.15 + 0.5)) + ")");
  }

  // ---- a key-off level below the sustain: the piano case -------------------
  {
    const auto trace = envelopeTrace(sr, 0.9f, 0.03f, 0.2f, 4.0f, hold, 6.0);

    check(at(trace, hold + 0.03) < 0.25,
          "a level below the sustain drops fast (" +
              std::to_string(at(trace, hold + 0.03)) + ")");

    check(at(trace, hold + 1.0) > 0.02,
          "and then hangs on in a long tail (" +
              std::to_string(at(trace, hold + 1.0)) + ")");

    // The whole point: the tail outlasts what a single release from 0.9 would
    // have given at the same setting, because it starts from a low level and
    // takes the full release time from there.
    check(at(trace, hold + 4.0) < 0.2 * 0.05, "before falling silent");
  }

  // ---- the key-off sound happens even for a note let go before it arrives --
  {
    Envelope env;
    env.setSampleRate(sr);
    env.configure(1.0f, 0.01f, 0.1f, 0.5f, 0.05f, 0.8f, 0.3f);
    env.noteOn(true);

    for (int n = 0; n < (int)(0.1 * sr); ++n)
      env.tick(); // still inside the delay

    check(env.getLevel() < 1.0e-6f, "nothing sounds during the delay");

    env.noteOff();

    double peak = 0.0;
    for (int n = 0; n < (int)(1.0 * sr); ++n)
      peak = std::max(peak, (double)env.tick());

    std::printf("  released inside the delay, key-off level 0.80: peak %.3f\n",
                peak);

    check(peak > 0.7,
          "a key let go before the note arrives still makes its key-off sound");
  }

  // ---- and stays silent when the key-off stage is off -----------------------
  {
    Envelope env;
    env.setSampleRate(sr);
    env.configure(1.0f, 0.01f, 0.1f, 0.5f, 0.05f, 0.0f, 0.3f);
    env.noteOn(true);

    for (int n = 0; n < (int)(0.1 * sr); ++n)
      env.tick();

    env.noteOff();

    double peak = 0.0;
    for (int n = 0; n < (int)(1.0 * sr); ++n)
      peak = std::max(peak, (double)env.tick());

    check(peak < 1.0e-6, "with no key-off stage it is cancelled as before");
    check(!env.isActive(), "and the partial frees itself");
  }

  // ---- a decay that lands on silence still has a key-off to come ------------
  //
  // The music box case: at zero sustain, the decay reaches zero while the key
  // is still down, and the key-off level is still to come.
  {
    Envelope env;
    env.setSampleRate(sr);
    env.configure(0.0f, 0.002f, 0.05f, 0.0f, 0.02f, 0.6f, 0.4f);
    env.noteOn(true);

    // Long past the end of a 50 ms decay to zero.
    for (int n = 0; n < (int)(0.5 * sr); ++n)
      env.tick();

    check(env.getLevel() < 1.0e-6f, "a decay to no sustain reaches silence");
    check(env.isActive(),
          "but the partial stays alive while the key is still down");
    check(env.isSilentlyHolding(),
          "and says it is holding silently, so the oscillator can be skipped");

    env.noteOff();

    double peak = 0.0;
    for (int n = 0; n < (int)(0.1 * sr); ++n)
      peak = std::max(peak, (double)env.tick());

    std::printf("  decayed to silence, key-off level 0.60: peak %.3f\n", peak);

    check(peak > 0.55, "letting go brings it back up to the key-off level (" +
                           std::to_string(peak) + ")");

    for (int n = 0; n < (int)(2.0 * sr); ++n)
      env.tick();

    check(!env.isActive(), "and after the release it frees itself");
  }

  // ---- at zero key-off level it still frees itself at once ------------------
  {
    Envelope env;
    env.setSampleRate(sr);
    env.configure(0.0f, 0.002f, 0.05f, 0.0f, 0.02f, 0.0f, 0.4f);
    env.noteOn(true);

    for (int n = 0; n < (int)(0.5 * sr); ++n)
      env.tick();

    check(!env.isActive(),
          "no sustain and no key-off level is still a finished note");
  }
}

/// MPE slide, measured as movement from where the finger lands.
///
/// The controllers disagree about what the timbre axis is. A Seaboard reports
/// where the finger sits on the keywave and rests at the centre. An Osmose
/// spends the first part of the key travel on pressure and only then starts
/// sending CC74, from the bottom of its range upward, so its rest is an end of
/// the axis.
void testSlideDisplacement() {
  section("Slide displacement");

  // A controller resting at the centre.
  check(std::abs(slideDisplacement(0.0f, 1.0f) - 1.0f) < 1.0e-6f &&
            std::abs(slideDisplacement(0.0f, -1.0f) + 1.0f) < 1.0e-6f &&
            std::abs(slideDisplacement(0.0f, 0.0f)) < 1.0e-6f,
        "from the centre the axis reads as it always did");

  // One resting at the bottom, which is the Osmose. Engaging the axis has to
  // leave the patch alone, where a position reading would jump to the far end.
  check(std::abs(slideDisplacement(-1.0f, -1.0f)) < 1.0e-6f,
        "a rest at the bottom starts at nought rather than at full slide");

  check(std::abs(slideDisplacement(-1.0f, 1.0f) - 1.0f) < 1.0e-6f,
        "and still reaches the whole of the slide at the top of its travel");

  check(std::abs(slideDisplacement(-1.0f, 0.0f) - 0.5f) < 1.0e-6f,
        "halfway along is half of it, so the axis is not squashed into one "
        "half of its own travel");

  // The same from the other end.
  check(std::abs(slideDisplacement(1.0f, -1.0f) + 1.0f) < 1.0e-6f,
        "a rest at the top reaches the whole slide going the other way");

  // ---- the short side keeps the long side's sensitivity -------------------
  //
  // Scaling each direction on its own would turn the sliver of travel under a
  // rest near the bottom into the whole slide. On an Osmose that is ten codes
  // of lift between untouched and fully dark.
  const auto nearBottom = 10.0f / 127.0f * 2.0f - 1.0f;

  const auto lifted = slideDisplacement(nearBottom, -1.0f);
  const auto pressed = slideDisplacement(nearBottom, -0.528f);

  std::printf("  resting near the bottom: ten codes down %.3f, twenty up "
              "%.3f\n",
              lifted, pressed);

  check(std::abs(lifted) < 0.1f,
        "lifting back off a rest near the bottom is a small move, not the "
        "whole slide (" +
            std::to_string(lifted) + ")");

  // Both directions move at one rate, which is what stops either being a
  // hair-trigger. Ten codes down against twenty up should be half as far.
  check(std::abs(std::abs(pressed) / std::max(1.0e-9f, std::abs(lifted)) -
                 2.0f) < 0.1f,
        "and the two directions move at the same rate (" +
            std::to_string(pressed) + " up against " + std::to_string(lifted) +
            " down)");

  // An axis already at its end reads nought, with the division by the room
  // left kept safe.
  check(std::abs(slideDisplacement(1.0f, 1.0f)) < 1.0e-6f &&
            std::abs(slideDisplacement(-1.0f, -1.0f)) < 1.0e-6f,
        "an axis already at its end reads nought");

  // Everything here has to stay in the range the voice expects.
  bool bounded = true;
  for (int i = -20; i <= 20; ++i)
    for (int j = -20; j <= 20; ++j) {
      const auto d = slideDisplacement((float)i / 20.0f, (float)j / 20.0f);
      bounded &= d >= -1.0f - 1.0e-6f && d <= 1.0f + 1.0e-6f;
    }

  check(bounded, "and every rest and position between them stays in range");
}

/// Strike velocity, aimed at the front of the envelope. How hard a key is
/// struck decides how soon the note starts and how quickly it arrives as well
/// as how loudly, which is the difference between a hammer and a swell.
void testStrikeVelocity() {
  section("Strike velocity");

  // The two mappings first. The timings below only say the ordering came out
  // right, and these say by how much.
  check(std::abs(strikeAttackScale(0.0f, 0.0f) - 1.0f) < 1.0e-6f &&
            std::abs(strikeAttackScale(0.0f, 1.0f) - 1.0f) < 1.0e-6f &&
            std::abs(strikeDelayScale(0.0f, 0.0f) - 1.0f) < 1.0e-6f &&
            std::abs(strikeDelayScale(0.0f, 1.0f) - 1.0f) < 1.0e-6f,
        "at zero amount both times are exactly what the knobs set");

  check(std::abs(strikeAttackScale(1.0f, 1.0f) - 1.0f) < 1.0e-6f,
        "and a note at full velocity attacks as set whatever the amount, so "
        "the attack knob is always the fastest the partial gets");

  check(std::abs(strikeAttackScale(1.0f, 0.0f) - 256.0f) < 1.0e-2f,
        "the softest note at full amount takes two hundred and fifty-six "
        "times as long, which is what makes 2 ms against half a second "
        "reachable from one setting");

  check(std::abs(strikeAttackScale(-1.0f, 1.0f) - 256.0f) < 1.0e-2f &&
            std::abs(strikeAttackScale(-1.0f, 0.0f) - 1.0f) < 1.0e-6f,
        "and a negative amount is the mirror of that");

  // That ratio is only allowed to reach as far as the knob itself could.
  check(std::abs(struckAttack(0.002f, strikeAttackScale(1.0f, 0.0f)) - 0.512f) <
            1.0e-4f,
        "a 2 ms attack at full amount stretches to 512 ms, well inside the "
        "row's own range");

  check(std::abs(struckAttack(1.0f, strikeAttackScale(1.0f, 0.0f)) -
                 kMaxAttackSeconds) < 1.0e-6f,
        "and a one second attack stops at the longest the knob could have "
        "been set to rather than running to four minutes");

  check(std::abs(struckAttack(0.002f, 1.0f) - 0.002f) < 1.0e-9f,
        "a scale of one leaves the attack exactly alone");

  // The delay leans the other way: velocity only ever pulls it in.
  check(std::abs(strikeDelayScale(1.0f, 0.0f) - 1.0f) < 1.0e-6f,
        "the softest note waits exactly as long as the delay knob says, so "
        "that knob is always the latest the partial arrives");

  check(std::abs(strikeDelayScale(1.0f, 1.0f) - 1.0f / 256.0f) < 1.0e-6f,
        "and the hardest waits a two hundred and fifty-sixth of it, so a blow "
        "at the top of the travel simply cancels the wait");

  check(std::abs(strikeDelayScale(-1.0f, 0.0f) - 1.0f / 256.0f) < 1.0e-6f &&
            std::abs(strikeDelayScale(-1.0f, 1.0f) - 1.0f) < 1.0e-6f,
        "a negative amount mirrors that too");

  bool neverLonger = true, neverShorter = true;
  for (int i = -10; i <= 10; ++i)
    for (int j = 0; j <= 10; ++j) {
      const auto a = (float)i / 10.0f;
      const auto v = (float)j / 10.0f;

      neverLonger &= strikeDelayScale(a, v) <= 1.0f + 1.0e-6f;
      neverShorter &= strikeAttackScale(a, v) >= 1.0f - 1.0e-6f;
    }

  check(neverLonger && neverShorter,
        "across the whole of both travels the delay only ever comes in and "
        "the attack only ever stretches");

  // The three rows are one shape read three ways, which the header claims and
  // this holds it to: what the fader gives up is exactly what the times take.
  bool oneShape = true;
  for (int i = -10; i <= 10; ++i)
    for (int j = 0; j <= 10; ++j) {
      const auto a = (float)i / 10.0f;
      const auto v = (float)j / 10.0f;

      oneShape &= std::abs(velocityGain(a, v, VelocityCurve::Classic) -
                           (1.0f - velocityReach(a, v))) < 1.0e-6f;
    }

  check(oneShape,
        "the velocity row and the strike row are the same curve read in "
        "opposite directions");

  constexpr double sr = 48000.0;

  // How long the partial takes to get halfway to its held level, in seconds.
  // A linear attack passes half at half the attack time, so this is the attack
  // the envelope actually ran, to within the cycle the sine is on.
  const auto riseTimeFor = [&](float amount, float velocity) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(4);

    auto p = makeFlatParams(0.0f);
    p.osc[0].volume = 1.0f;
    p.osc[0].attack = 0.005f;
    p.osc[0].sustain = 1.0f; // held, so the level after the attack is flat
    p.osc[0].strikeAmount = amount;
    p.osc[0].delay = 0.0f;

    engine.noteOn(60, velocity, p);

    std::vector<float> l((size_t)(1.0 * sr)), r(l.size());
    engine.render(l.data(), r.data(), (int)l.size(), p);

    // The held level, taken from the last tenth of the second, by which point
    // even the longest attack here has arrived.
    double held = 0.0;
    for (size_t n = l.size() - (size_t)(0.1 * sr); n < l.size(); ++n)
      held = std::max(held, std::abs((double)l[n]));

    for (size_t n = 0; n < l.size(); ++n)
      if (std::abs((double)l[n]) >= 0.5 * held)
        return (double)n / sr;

    return 1.0;
  };

  // Off by default: the blow decides the level alone.
  const auto ignoredSoft = riseTimeFor(0.0f, 0.2f);
  const auto ignoredHard = riseTimeFor(0.0f, 1.0f);

  check(std::abs(ignoredSoft - ignoredHard) < 0.005,
        "at zero amount velocity does not move the attack (" +
            std::to_string(ignoredSoft) + " s against " +
            std::to_string(ignoredHard) + " s)");

  // Turned up, the soft note is the slow one. A 5 ms attack, snappy at the top
  // of the travel, with the softest notes expected to swell, which is more than
  // a lag.
  const auto soft = riseTimeFor(1.0f, 0.2f);
  const auto hard = riseTimeFor(1.0f, 1.0f);

  std::printf("  half level at: soft %.1f ms, hard %.1f ms, ignored %.1f ms\n",
              soft * 1000.0, hard * 1000.0, ignoredHard * 1000.0);

  check(soft > 20.0 * hard,
        "at full amount a soft note takes far longer to arrive (" +
            std::to_string(soft / std::max(1.0e-9, hard)) + " times)");

  check(hard < 0.006 && soft > 0.1,
        "and the two are a snap and a swell rather than two kinds of snap (" +
            std::to_string(hard * 1000.0) + " ms against " +
            std::to_string(soft * 1000.0) + " ms)");

  check(std::abs(hard - ignoredHard) < 0.005,
        "and a note at full velocity arrives when it always did");

  // Negative inverts it, the way the velocity row does.
  const auto invertedSoft = riseTimeFor(-1.0f, 0.2f);
  const auto invertedHard = riseTimeFor(-1.0f, 1.0f);

  check(invertedHard > 20.0 * invertedSoft,
        "a negative amount makes the hard note the slow one (" +
            std::to_string(invertedHard / std::max(1.0e-9, invertedSoft)) +
            " times)");

  // ---- and the delay, from the outside ------------------------------------
  //
  // When the partial first makes a sound at all, which for a delayed note is
  // the moment the delay runs out, whatever the attack is.
  const auto onsetFor = [&](float amount, float velocity) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(4);

    auto p = makeFlatParams(0.0f);
    p.osc[0].volume = 1.0f;
    p.osc[0].delay = 0.4f;
    p.osc[0].attack = 0.002f;
    p.osc[0].sustain = 1.0f;
    p.osc[0].strikeAmount = amount;

    engine.noteOn(60, velocity, p);

    std::vector<float> l((size_t)(1.0 * sr)), r(l.size());
    engine.render(l.data(), r.data(), (int)l.size(), p);

    // A low bar on purpose: the partial is silent to the sample until the delay
    // runs out, and a higher bar would measure the stretched attack that
    // follows.
    for (size_t n = 0; n < l.size(); ++n)
      if (std::abs((double)l[n]) > 0.001)
        return (double)n / sr;

    return 1.0;
  };

  const auto waitedSoft = onsetFor(1.0f, 0.0f);
  const auto waitedHard = onsetFor(1.0f, 1.0f);
  const auto waitedOff = onsetFor(0.0f, 1.0f);

  std::printf("  onset of a 400 ms delay: soft %.0f ms, hard %.0f ms, "
              "ignored %.0f ms\n",
              waitedSoft * 1000.0, waitedHard * 1000.0, waitedOff * 1000.0);

  check(std::abs(waitedOff - 0.4) < 0.005,
        "at zero amount the delay is the 400 ms it was set to (" +
            std::to_string(waitedOff) + " s)");

  check(std::abs(waitedSoft - waitedOff) < 0.005,
        "the softest note still waits the whole of it (" +
            std::to_string(waitedSoft) + " s)");

  check(waitedHard < 0.01, "and the hardest comes in almost at once (" +
                               std::to_string(waitedHard * 1000.0) + " ms)");

  // A fresh patch leaves it at zero.
  SynthParams fresh;
  check(fresh.osc[0].strikeAmount == 0.0f && fresh.noise.strikeAmount == 0.0f,
        "and it is off in a fresh patch, so nothing already made changes");
}

/// What the speed of the key coming up does to the tail. It sits off the panel,
/// so on a keyboard that only sends a neutral lift the instrument has to be
/// exactly as before, sample for sample, which the first half checks.
void testLift() {
  section("Lift");

  constexpr double sr = 48000.0;
  constexpr double hold = 0.5;
  constexpr float swell = 0.005f;

  // ---- the curve -----------------------------------------------------------

  check(exactly(liftFromVelocity(64), 1.0f), "64 is neutral");

  check(exactly(liftFromVelocity(0), 1.0f),
        "and so is 0, which is what a keyboard that cannot sense a release "
        "sends, if it sends anything at all");

  check(std::abs(liftFromVelocity(127) - 2.0f) < 1.0e-5f,
        "the hardest lift doubles (" + std::to_string(liftFromVelocity(127)) +
            ")");

  check(std::abs(liftFromVelocity(1) - 0.5f) < 1.0e-5f,
        "and the softest halves (" + std::to_string(liftFromVelocity(1)) + ")");

  bool climbs = true;
  for (int v = 2; v <= 127; ++v)
    climbs &= liftFromVelocity(v) > liftFromVelocity(v - 1);

  check(climbs, "and every step between is bigger than the one below it");

  // ---- a neutral lift is the instrument exactly as it was -------------------
  //
  // The same samples exactly, since the panel leaves it out and it is
  // always on, in every patch.
  for (const auto offLevel : {0.0f, 0.4f, 0.9f}) {
    const auto plain =
        envelopeTrace(sr, 0.5f, swell, offLevel, 0.4f, hold, 1.5);
    const auto lifted =
        envelopeTrace(sr, 0.5f, swell, offLevel, 0.4f, hold, 1.5, 1.0f);

    bool same = plain.size() == lifted.size();
    for (size_t i = 0; same && i < plain.size(); ++i)
      same = exactly(plain[i], lifted[i]);

    check(same, "a key-off level of " + std::to_string(offLevel) +
                    " released neutrally is the same envelope, sample for "
                    "sample");
  }

  // ---- and a sensed one moves the level the tail starts from ---------------
  //
  // Read at the moment the release begins, since a scaled lift reaches its
  // level through the swell and a neutral one skips it, which alone puts six
  // percent on a sum of the tail's energy.
  const auto releasesFrom = [sr](const std::vector<float> &v, double when) {
    const auto i = (size_t)(when * sr);
    return i < v.size() ? (double)v[i] : 0.0;
  };

  // Sustaining at 0.40, with room above it for a hard lift to use.
  {
    const auto soft = envelopeTrace(sr, 0.4f, swell, 0.0f, 0.4f, hold, 2.0,
                                    liftFromVelocity(1));
    const auto hard = envelopeTrace(sr, 0.4f, swell, 0.0f, 0.4f, hold, 2.0,
                                    liftFromVelocity(127));

    const auto begins = hold + (double)swell;

    std::printf("  sustaining at 0.40: the tail starts from %.3f lifted "
                "softly and %.3f lifted hard\n",
                releasesFrom(soft, begins), releasesFrom(hard, begins));

    check(std::abs(releasesFrom(soft, begins) - 0.2) < 0.005,
          "a soft lift halves the level the tail starts from (" +
              std::to_string(releasesFrom(soft, begins)) + ")");

    check(std::abs(releasesFrom(hard, begins) - 0.8) < 0.005,
          "and a hard one doubles it (" +
              std::to_string(releasesFrom(hard, begins)) + ")");

    // Both took the same path to get there, so what is left over the whole
    // tail is the ratio between them alone.
    const auto energy = [sr](const std::vector<float> &v, double from) {
      double sum = 0.0;
      for (auto i = (size_t)(from * sr); i < v.size(); ++i)
        sum += (double)v[i];

      return sum;
    };

    check(std::abs(energy(hard, begins) / energy(soft, begins) - 4.0) < 0.02,
          "which is four times the tail across the two ends (" +
              std::to_string(energy(hard, begins) / energy(soft, begins)) +
              ")");
  }

  // ---- at full, a hard lift stays at full ----------------------------------
  //
  // A partial already at full leaves a tail at most as loud as the note, so
  // the hard end stops there, unclipped and unscaled.
  {
    const auto hard = envelopeTrace(sr, 1.0f, swell, 0.0f, 0.4f, hold, 2.0,
                                    liftFromVelocity(127));

    check(std::abs(releasesFrom(hard, hold + (double)swell) - 1.0) < 0.005,
          "a partial at full level lifts no louder (" +
              std::to_string(releasesFrom(hard, hold + (double)swell)) + ")");

    bool underOne = true;
    for (const auto x : hard)
      underOne &= x <= 1.0f + 1.0e-6f;

    check(underOne, "and never goes over one on the way");
  }

  // ---- a key-off level of its own is what moves, when there is one ---------
  {
    const auto soft = envelopeTrace(sr, 0.2f, swell, 0.4f, 0.4f, hold, 2.0,
                                    liftFromVelocity(1));
    const auto hard = envelopeTrace(sr, 0.2f, swell, 0.4f, 0.4f, hold, 2.0,
                                    liftFromVelocity(127));

    const auto begins = hold + (double)swell;

    check(std::abs(releasesFrom(soft, begins) - 0.2) < 0.005,
          "a key-off level of 0.40 lifted softly releases from 0.20 (" +
              std::to_string(releasesFrom(soft, begins)) + ")");

    check(std::abs(releasesFrom(hard, begins) - 0.8) < 0.005,
          "and lifted hard from 0.80 (" +
              std::to_string(releasesFrom(hard, begins)) + ")");
  }
}

/// A note whose decay lands on silence under a held key still makes its key-off
/// sound when the key comes up, and then frees its voice.
void testKeyOffAfterSilentDecay() {
  section("Key-off after a silent decay");

  constexpr double sr = 48000.0;

  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;
  engine.prepare(sr);
  engine.setPolyphony(8);

  auto p = makeFlatParams(0.05f);
  for (auto &o : p.osc) {
    o.attack = 0.002f;
    o.decay = 0.05f;
    o.sustain = 0.0f; // dies away under a held key
    o.swell = 0.02f;
    o.offLevel = 0.6f; // and speaks again when the key comes up
    o.release = 0.3f;
  }

  engine.noteOn(60, 1.0f, p);

  // Half a second of holding, by which time a 50 ms decay to zero is long
  // over.
  constexpr int held = (int)(0.5 * sr);
  std::vector<float> l((size_t)held), r((size_t)held);
  engine.render(l.data(), r.data(), held, p);

  double tailWhileHeld = 0.0;
  for (auto i = (size_t)(0.3 * sr); i < l.size(); ++i)
    tailWhileHeld = std::max(tailWhileHeld, std::abs((double)l[i]));

  check(tailWhileHeld < 1.0e-4,
        "the note goes quiet under a held key as the patch asks (" +
            std::to_string(tailWhileHeld) + ")");

  check(engine.getActiveVoiceCount() == 1,
        "but the voice is still there to be let go of");

  engine.noteOff(60);

  constexpr int after = (int)(0.5 * sr);
  std::vector<float> al((size_t)after), ar((size_t)after);
  engine.render(al.data(), ar.data(), after, p);

  double keyOff = 0.0;
  for (auto v : al)
    keyOff = std::max(keyOff, std::abs((double)v));

  std::printf("  held peak %.6f, key-off peak %.4f\n", tailWhileHeld, keyOff);

  check(keyOff > 0.05, "and letting go sounds the key-off stage (" +
                           std::to_string(keyOff) + ")");

  // It has to end, or a patch like this would pile up voices forever.
  std::vector<float> el((size_t)after), er((size_t)after);
  for (int i = 0; i < 6; ++i)
    engine.render(el.data(), er.data(), after, p);

  check(engine.getActiveVoiceCount() == 0, "then the voice frees itself");
}

/// The noise channel: silent at zero, broadband, tilted by colour, following
/// velocity and mute like a strip, and different in every voice.
void testNoiseChannel() {
  section("Noise channel");

  constexpr double sr = 48000.0;
  constexpr int N = 24000;

  auto render = [&](float volume, float colour, float velocity = 1.0f) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);

    auto p = makeFlatParams(0.0f);
    for (auto &o : p.osc)
      o.volume = 0.0f; // noise only, so the noise alone sets the measurement

    p.noise.volume = volume;
    p.noise.colour = colour;
    p.noise.velAmount = 0.0f;
    p.noise.attack = 0.001f;
    p.noise.sustain = 1.0f;
    p.noise.audible = true;

    engine.noteOn(45, velocity, p);
    std::vector<float> l((size_t)N), r((size_t)N);
    engine.render(l.data(), r.data(), N, p);
    return l;
  };

  // Silent at zero, and it needs a note like everything else.
  {
    const auto quiet = render(0.0f, 0.5f);
    float peak = 0.0f;
    for (int n = 0; n < N; ++n)
      peak = std::max(peak, std::abs(quiet[(size_t)n]));
    check(peak < 1.0e-6f, "the noise channel is silent at zero level");
  }

  const auto flat = render(0.6f, 0.5f);

  float peak = 0.0f;
  bool finite = true;
  for (int n = 0; n < N; ++n) {
    peak = std::max(peak, std::abs(flat[(size_t)n]));
    finite &= std::isfinite(flat[(size_t)n]);
  }

  check(finite, "noise output is finite");
  check(peak > 0.05f, "noise sounds");

  // Broadband, unlike a partial: energy everywhere, where a partial fills one
  // bin.
  const double low = bandMagnitude(flat, 150.0, 350.0, sr);
  const double mid = bandMagnitude(flat, 1800.0, 2200.0, sr);
  const double high = bandMagnitude(flat, 7000.0, 11000.0, sr);
  check(low > 1.0e-5 && mid > 1.0e-5 && high > 1.0e-5,
        "noise covers the spectrum rather than one frequency");

  // Colour tilts it. Dark should favour the bottom, bright the top.
  const auto dark = render(0.6f, 0.0f);
  const auto bright = render(0.6f, 1.0f);

  const auto tilt = [&](const std::vector<float> &x) {
    return bandMagnitude(x, 7000.0, 11000.0, sr) /
           bandMagnitude(x, 150.0, 350.0, sr);
  };

  const double darkTilt = tilt(dark);
  const double flatTilt = tilt(flat);
  const double brightTilt = tilt(bright);

  std::printf("  high/low ratio: %.3f dark, %.3f flat, %.3f bright\n", darkTilt,
              flatTilt, brightTilt);

  check(darkTilt < 0.5 * flatTilt, "colour at zero rolls the top off");
  check(brightTilt > 2.0 * flatTilt, "colour at full rolls the bottom off");

  // The centre is genuinely flat: the complementary pair has to reconstruct the
  // original white noise there.
  check(flatTilt > 0.7 && flatTilt < 1.4,
        "the centre of the colour knob is flat (" + std::to_string(flatTilt) +
            ")");

  // It answers to velocity like a strip.
  {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);

    auto p = makeFlatParams(0.0f);
    for (auto &o : p.osc)
      o.volume = 0.0f;

    p.noise.volume = 0.6f;
    p.noise.velAmount = 1.0f;
    p.noise.attack = 0.001f;

    engine.noteOn(45, 0.25f, p);
    std::vector<float> l((size_t)N), r((size_t)N);
    engine.render(l.data(), r.data(), N, p);

    float soft = 0.0f;
    for (int n = 0; n < N; ++n)
      soft = std::max(soft, std::abs(l[(size_t)n]));

    check(soft < 0.5f * peak, "the noise channel follows velocity");
  }

  // Muting it silences it, and the meter agrees.
  {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);

    auto p = makeFlatParams(0.0f);
    for (auto &o : p.osc)
      o.volume = 0.0f;

    p.noise.volume = 0.6f;
    p.noise.velAmount = 0.0f;
    p.noise.attack = 0.001f;

    engine.noteOn(45, 1.0f, p);
    std::vector<float> l((size_t)N), r((size_t)N);
    engine.render(l.data(), r.data(), N, p);
    check(engine.getNoiseLevel() > 0.05f, "the noise meter reads it");

    // Muting ramps over one control block, so measure once that ramp is behind
    // us.
    p.noise.audible = false;
    engine.render(l.data(), r.data(), N, p);
    engine.render(l.data(), r.data(), N, p);

    float muted = 0.0f;
    for (int n = 0; n < N; ++n)
      muted = std::max(muted, std::abs(l[(size_t)n]));

    check(muted < 1.0e-6f, "muting the noise channel silences it");
    check(engine.getNoiseLevel() < 1.0e-6f, "and its meter falls to zero");
  }

  // With the string on, the meter follows the string as well as the burst that
  // strikes it, which is over long before the string stops ringing.
  {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);

    auto p = makeFlatParams(0.0f);
    for (auto &o : p.osc)
      o.volume = 0.0f;

    p.noise.volume = 0.6f;
    p.noise.velAmount = 0.0f;
    p.noise.attack = 0.0005f;
    p.noise.decay = 0.02f;
    p.noise.sustain = 0.0f;
    p.noise.stringAmount = 1.0f;
    p.noise.stringDecay = 4.0f;

    std::vector<float> l((size_t)N), r((size_t)N);
    engine.noteOn(45, 1.0f, p);

    // The second half second, well past the burst, with the key still down.
    engine.render(l.data(), r.data(), N, p);
    engine.render(l.data(), r.data(), N, p);

    float heard = 0.0f;
    for (int n = 0; n < N; ++n)
      heard = std::max(heard, std::abs(l[(size_t)n]));

    const auto ringing = engine.getNoiseLevel();
    check(heard > 0.01f, "the string still rings after the burst (" +
                             std::to_string(heard) + ")");
    check(ringing > 0.05f, "and the noise meter still reads it (" +
                               std::to_string(ringing) + ")");

    // Let go, the string is damped over RELEASE, and the meter goes with it.
    engine.noteOff(45);
    for (int b = 0; b < 8; ++b)
      engine.render(l.data(), r.data(), N, p);

    check(engine.getNoiseLevel() < 0.01f * ringing,
          "and falls once the string has died away (" +
              std::to_string(engine.getNoiseLevel()) + ")");
  }

  // Two voices must each have their own noise.
  {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);

    auto p = makeFlatParams(0.0f);
    for (auto &o : p.osc)
      o.volume = 0.0f;

    p.noise.volume = 0.4f;
    p.noise.velAmount = 0.0f;
    p.noise.attack = 0.001f;

    engine.noteOn(45, 1.0f, p);
    std::vector<float> one((size_t)N), r1((size_t)N);
    engine.render(one.data(), r1.data(), N, p);

    engine.allSoundOff();
    engine.noteOn(45, 1.0f, p);
    engine.noteOn(52, 1.0f, p);
    std::vector<float> two((size_t)N), r2((size_t)N);
    engine.render(two.data(), r2.data(), N, p);

    double energyOne = 0.0, energyTwo = 0.0;
    for (int n = 0; n < N; ++n) {
      energyOne += (double)one[(size_t)n] * one[(size_t)n];
      energyTwo += (double)two[(size_t)n] * two[(size_t)n];
    }

    // Independent streams add in power, so two voices land near sqrt(2) rather
    // than at exactly double, which is what identical noise would give.
    const double ratio = std::sqrt(energyTwo / energyOne);
    std::printf("  two voices against one: %.3f\n", ratio);
    check(ratio > 1.2 && ratio < 1.7,
          "each voice gets its own noise instead of layering the same signal");
  }
}

/// Every shape a modulator can be set to, checked against its own definition,
/// exactly where the values are exact. The amplitude reads a quarter turn
/// ahead, which keeps Sine the cosine the tremolo has always been, so presets
/// with a tremolo start in the same place.
void testLfoShapes() {
  section("LFO shapes");

  const auto at = [](LfoShape shape, double turns, double offset = 0.0) {
    Xorshift rng(1);
    Lfo lfo;
    lfo.advance(rng, turns, shape, offset);
    return lfo.value(shape, offset);
  };

  const auto near = [](float a, float b) { return std::abs(a - b) < 1.0e-4f; };

  check(near(at(LfoShape::Sine, 0.0), 0.0f) &&
            near(at(LfoShape::Sine, 0.25), 1.0f) &&
            near(at(LfoShape::Sine, 0.75), -1.0f),
        "sine rises from zero, peaks at a quarter and troughs at three");

  check(near(at(LfoShape::Triangle, 0.0), 0.0f) &&
            near(at(LfoShape::Triangle, 0.125), 0.5f) &&
            near(at(LfoShape::Triangle, 0.25), 1.0f) &&
            near(at(LfoShape::Triangle, 0.75), -1.0f),
        "the triangle is straight between its corners");

  check(near(at(LfoShape::Sawtooth, 0.0), -1.0f) &&
            near(at(LfoShape::Sawtooth, 0.5), 0.0f),
        "the sawtooth climbs from the bottom");
  check(near(at(LfoShape::ReverseSawtooth, 0.0), 1.0f) &&
            near(at(LfoShape::ReverseSawtooth, 0.5), 0.0f),
        "and the reverse one falls from the top");

  check(near(at(LfoShape::BipolarSquare, 0.25), 1.0f) &&
            near(at(LfoShape::BipolarSquare, 0.75), -1.0f),
        "the bipolar square goes the same distance either side");
  check(near(at(LfoShape::UnipolarSquare, 0.25), 1.0f) &&
            near(at(LfoShape::UnipolarSquare, 0.75), 0.0f),
        "and the unipolar one only ever adds");

  // The whole turn, since a shape that is right at four points can still be
  // wrong between them.
  for (int s = 0; s < 6; ++s) {
    const auto shape = (LfoShape)s;

    Xorshift rng(7);
    Lfo lfo;
    float lo = 2.0f, hi = -2.0f;

    for (int i = 0; i < 4096; ++i) {
      const auto v = lfo.advance(rng, 1.0 / 4096.0, shape);
      lo = std::min(lo, v);
      hi = std::max(hi, v);
    }

    const auto floorFor = shape == LfoShape::UnipolarSquare ? 0.0f : -1.0f;

    check(hi <= 1.0001f && lo >= floorFor - 0.0001f,
          "shape " + std::to_string(s) + " stays inside its range (" +
              std::to_string(lo) + " to " + std::to_string(hi) + ")");
  }

  // Sine starts at the top, which existing presets depend on.
  check(near(at(LfoShape::Sine, 0.0, 0.25), 1.0f),
        "read a quarter turn ahead, sine is the cosine the tremolo has always "
        "used, so a note still begins at full level and dips");

  // Sample and hold and the smooth random draw the same points, one stepping
  // between them and one gliding.
  {
    Xorshift a(42), b(42);
    Lfo stepped, glided;
    stepped.restart(a);
    glided.restart(b);

    bool held = true;
    bool moved = false;
    float last = stepped.value(LfoShape::SampleAndHold);

    for (int i = 0; i < 24; ++i) {
      const auto s1 = stepped.advance(a, 0.1, LfoShape::SampleAndHold);
      const auto s2 = glided.advance(b, 0.1, LfoShape::Random);

      // The stepped one only ever sits on a value it has been given.
      if (std::abs(s1 - last) > 0.0f) {
        last = s1;
        moved = true;
      }

      if (std::abs(s2) > 1.25f)
        held = false;
    }

    check(moved, "sample and hold does move on");
    check(held, "and the smooth one stays near its points");
  }
}

/// Fall and Rise, the pitch envelope: they start the depth away from the note
/// and arrive on it after one period of the rate, start again with every note,
/// carry on through a legato note, and stay with each note when the keyboard
/// shares one modulator.
void testSyncToTheNote() {
  section("Sync to the note");

  // The left channel of a note's first `samples`, played in blocks of `block`.
  const auto play = [](SynthEngine &engine, const SynthParams &p, int samples,
                       int block = 256) {
    std::vector<float> l((size_t)samples), r((size_t)samples);
    for (int at = 0; at < samples; at += block) {
      const int len = std::min(block, samples - at);
      engine.render(l.data() + at, r.data() + at, len, p);
    }
    return l;
  };

  const auto note = [&](const SynthParams &p, double sr, int key, int samples,
                        int block = 256) {
    const auto owner = std::make_unique<SynthEngine>();
    owner->prepare(sr);
    owner->noteOn(key, 1.0f, p);
    return play(*owner, p, samples, block);
  };

  const auto largestGap = [](const std::vector<float> &a,
                             const std::vector<float> &b) {
    double most = 0.0;
    for (size_t n = 0; n < a.size() && n < b.size(); ++n)
      most = std::max(most, (double)std::abs(a[n] - b[n]));
    return most;
  };

  // ---- pure harmonic tuning ------------------------------------------------
  //
  // Every partial fits a whole number of cycles into the note's, so every
  // restart lands where the cycle already was.
  for (const auto character : {Character::Pure, Character::Motor}) {
    auto p = makeFlatParams(0.0f);
    p.global.character = character;
    for (int i = 0; i < 8; ++i) {
      p.osc[(size_t)i].volume = 0.1f;
      p.osc[(size_t)i].tuneBlend = 1.0f;
    }

    const auto free = note(p, 48000.0, 57, 24000);
    for (int i = 0; i < 8; ++i)
      p.osc[(size_t)i].sync = true;
    const auto synced = note(p, 48000.0, 57, 24000);

    const double gap = largestGap(free, synced);
    check(gap < 1.0e-5,
          std::string("at pure harmonic tuning a synced partial plays the same "
                      "samples as a free one on ") +
              characterName(character) + " (" + std::to_string(gap) + ")");
  }

  // ---- a detuned partial repeats with its note -----------------------------
  //
  // The third partial held 238 cents above its harmonic: the unipolar square
  // at its slowest stays at the top for fifty seconds.
  const auto detuned = [](SynthParams p) {
    p.osc[2].volume = 0.3f;
    p.osc[2].tuneBlend = 1.0f;
    p.osc[2].pmShape = LfoShape::UnipolarSquare;
    p.osc[2].pmRateHz = 0.01f;
    p.osc[2].pmDepthCents = 238.0f;
    return p;
  };

  // A at 441 Hz at 44.1 kHz, a cycle of exactly 100 samples.
  const auto at441 = [&] {
    auto p = makeFlatParams(0.0f);
    p.global.referenceHz = 441.0;
    return detuned(p);
  };

  // The largest difference between a sample and the one a note's cycle later,
  // across a second once the attack is over, against the largest sample.
  const auto unrepeated = [](const std::vector<float> &x) {
    double most = 0.0, peak = 0.0;
    for (size_t n = 8820; n + 100 < x.size(); ++n) {
      most = std::max(most, (double)std::abs(x[n + 100] - x[n]));
      peak = std::max(peak, (double)std::abs(x[n]));
    }
    return most / std::max(peak, 1.0e-30);
  };

  {
    auto p = at441();
    const double free = unrepeated(note(p, 44100.0, 69, 52920));
    p.osc[2].sync = true;
    const double synced = unrepeated(note(p, 44100.0, 69, 52920));

    check(free > 0.5 && synced < 1.0e-3,
          "a synced partial off its harmonic repeats once per cycle of the "
          "note, where a free one drifts across it (" +
              std::to_string(synced) + " against " + std::to_string(free) +
              ")");
  }

  // Played as a modulator only, muted, it passes on its synced wave, so the
  // fundamental it ring modulates repeats with the note too.
  {
    auto p = at441();
    p.osc[0].volume = 0.3f;
    p.osc[0].amSource = 2;
    p.osc[0].amDepth = 1.0f;
    p.osc[2].audible = false;
    const double free = unrepeated(note(p, 44100.0, 69, 52920));
    p.osc[2].sync = true;
    const double synced = unrepeated(note(p, 44100.0, 69, 52920));

    check(free > 0.5 && synced < 1.0e-3,
          "and passes on its synced wave to a partial it modulates (" +
              std::to_string(synced) + " against " + std::to_string(free) +
              ")");
  }

  // ---- aliasing ------------------------------------------------------------
  //
  // A6, 1760 Hz, with its third partial 238 cents up. A second of
  // it holds exactly 1760 cycles of the note, so everything a synced partial
  // makes lands on the note's harmonics, and whatever folds back from above
  // Nyquist lands between them. The power between them, against the power on
  // them, is the aliasing.
  for (const double sr : {44100.0, 48000.0, 96000.0}) {
    auto p = detuned(makeFlatParams(0.0f));

    const auto aliasDb = [&](const SynthParams &patch) {
      const int length = (int)sr;
      const auto x = note(patch, sr, 93, length + (int)(0.2 * sr));
      const std::vector<float> second(x.end() - length, x.end());

      double total = 0.0;
      for (const float v : second)
        total += (double)v * (double)v;
      total /= (double)length;

      double harmonic = 0.0;
      constexpr double kTwoPi = 6.283185307179586;
      for (int k = 0; (double)k * 1760.0 < sr * 0.5; ++k) {
        double re = 0.0, im = 0.0;
        for (int n = 0; n < length; ++n) {
          const double a = kTwoPi * 1760.0 * (double)k * (double)n / sr;
          re += (double)second[(size_t)n] * std::cos(a);
          im -= (double)second[(size_t)n] * std::sin(a);
        }
        const double power = (re * re + im * im) / ((double)length * length);
        harmonic += k == 0 ? power : 2.0 * power;
      }

      return 10.0 * std::log10(std::max(total - harmonic, 1.0e-30) /
                               std::max(harmonic, 1.0e-30));
    };

    p.osc[2].sync = true;
    const double synced = aliasDb(p);

    std::printf("  aliasing at %.0f Hz: %.1f dB\n", sr, synced);
    check(synced < kSyncAliasDb,
          "a synced partial at the top of the keyboard aliases under " +
              std::to_string((int)kSyncAliasDb) + " dB at " +
              std::to_string((int)sr) + " Hz (" + std::to_string(synced) +
              " dB)");
  }

  // ---- a glide sweeps the sync, when asked --------------------------------
  //
  // With the glide sweeping the sync, the note is the new key at once, so
  // while the partial glides down to A it already repeats with A's cycle of
  // 100 samples, sweeping across A's harmonics, where a free partial drifts
  // across the cycle as it glides. Off, the default, the note glides with the
  // partial, so neither repeats with A yet.
  {
    auto p = at441();
    p.osc[2].glideSeconds = 2.0f;

    const auto midGlide = [&](bool synced, bool sweeps = true) {
      auto patch = p;
      patch.osc[2].sync = synced;
      patch.global.glideSweepsSync = sweeps;
      const auto owner = std::make_unique<SynthEngine>();
      auto &engine = *owner;
      engine.prepare(44100.0);
      engine.setPolyphony(1);
      engine.noteOn(72, 1.0f, patch);
      play(engine, patch, 22050);
      engine.noteOn(69, 1.0f, patch);
      play(engine, patch, 4410);
      auto x = play(engine, patch, 8820 + 2205);
      return unrepeated(x);
    };

    const double free = midGlide(false);
    const double synced = midGlide(true);

    check(synced < 0.25 && free > 0.5,
          "with the glide sweeping the sync, a gliding synced partial repeats "
          "with the new key's cycle (" +
              std::to_string(synced) + " against " + std::to_string(free) +
              ")");

    const double gliding = midGlide(true, false);
    check(!SynthParams{}.global.glideSweepsSync && gliding > 0.5,
          "off by default, the note glides with the partial (" +
              std::to_string(gliding) + ")");
  }

  // ---- a new key and a bend with no click ---------------------------------
  //
  // The largest step from one sample to the next across a change of key and
  // under a bend is no larger than on the notes either side, so neither adds a
  // click of its own. Both keep the partial where it is against the note. A
  // glide sweeps through other places, some with larger restarts, which is the
  // sound of the sweep, and the sweep's own section checks it.
  {
    auto p = at441();
    p.osc[2].sync = true;

    const auto owner = std::make_unique<SynthEngine>();
    auto &engine = *owner;
    engine.prepare(44100.0);
    engine.setPolyphony(1);
    engine.noteOn(69, 1.0f, p);
    const auto before = play(engine, p, 22050);
    engine.noteOn(72, 1.0f, p);
    const auto gliding = play(engine, p, 13230);
    const auto after = play(engine, p, 22050);

    p.global.bendSemitones = 2.0f;
    const auto bent = play(engine, p, 4410, 32);

    const auto steepest = [](const std::vector<float> &x, size_t from) {
      double most = 0.0;
      for (size_t n = from + 1; n < x.size(); ++n)
        most = std::max(most, (double)std::abs(x[n] - x[n - 1]));
      return most;
    };

    const double steady = std::max(steepest(before, 4410), steepest(after, 0));
    const double moving = std::max(steepest(gliding, 0), steepest(bent, 0));

    check(moving < steady * 1.25,
          "a new key and a bend add no step larger than a steady note's (" +
              std::to_string(moving) + " against " + std::to_string(steady) +
              ")");
  }
}

void testFallAndRise() {
  section("Fall and Rise");

  constexpr double sr = 48000.0;
  constexpr int kBlock = 480; // 10 ms

  check(std::abs(Lfo::oneShotLevel(0.0) - 1.0f) < 1.0e-6f &&
            Lfo::oneShotLevel(1.0) == 0.0f && Lfo::oneShotLevel(5.0) == 0.0f,
        "the curve runs from 1 at the note to 0 after one turn, and stays");

  bool falling = true;
  for (int i = 1; i <= 100; ++i)
    falling = falling &&
              Lfo::oneShotLevel(i / 100.0) < Lfo::oneShotLevel((i - 1) / 100.0);
  check(falling, "and falls the whole way");

  check(Lfo::oneShotLevel(0.25) < 0.2f,
        "fast at first, like the envelope's decay: under a fifth left after a "
        "quarter of the time (" +
            std::to_string(Lfo::oneShotLevel(0.25)) + ")");

  // Partial 1 alone, at full depth, arriving after half a second.
  const auto paramsFor = [](LfoShape shape) {
    auto p = makeFlatParams(0.0f);
    p.osc[0].volume = 0.5f;
    p.osc[0].pmShape = shape;
    p.osc[0].pmRateHz = 2.0f;
    p.osc[0].pmDepthCents = 1200.0f;
    p.osc[0].driftCents = 0.0f;
    return p;
  };

  // The pitch the engine reports for partial 1 after each 10 ms block. The
  // value a block plays at is read when it starts, so a first block one control
  // block long reports where the note starts.
  const auto run = [&](SynthEngine &engine, const SynthParams &p, int blocks,
                       int length = 0) {
    const int size = length > 0 ? length : kBlock;
    std::vector<float> l((size_t)size), r((size_t)size), cents;
    for (int b = 0; b < blocks; ++b) {
      engine.render(l.data(), r.data(), size, p);
      cents.push_back(engine.getPartialPitch(0));
    }
    return cents;
  };

  for (auto shape : {LfoShape::Fall, LfoShape::Rise}) {
    const auto name = std::string(shape == LfoShape::Fall ? "Fall" : "Rise");
    const float sign = shape == LfoShape::Fall ? 1.0f : -1.0f;
    const auto p = paramsFor(shape);

    const auto owner = std::make_unique<SynthEngine>();
    auto &engine = *owner;
    engine.prepare(sr);
    // One voice, so the next note plays on the voice that played this one.
    engine.setPolyphony(1);
    engine.noteOn(57, 1.0f, p);

    const auto start = run(engine, p, 1, Voice::kControlBlock);
    const auto cents = run(engine, p, 80);

    check(std::abs(sign * start.front() - 1200.0f) < 1.0f,
          name + " starts 1200 cents " +
              (shape == LfoShape::Fall ? "above" : "below") + " the note (" +
              std::to_string(start.front()) + ")");

    bool towards = true;
    for (size_t b = 1; b < 50; ++b)
      towards = towards && sign * cents[b] < sign * cents[b - 1];
    check(towards, name + " moves towards the note the whole way");

    check(std::abs(cents[50]) < 1.0f && std::abs(cents.back()) < 1.0f,
          name + " is within a cent of the note after half a second (" +
              std::to_string(cents[50]) + ")");

    // The key struck again while it still sounds starts the curve again. The
    // partial carries on sounding, so only Fall and Rise's own restart can
    // bring it back to the top. A voice that has gone silent starts clean
    // anyway.
    const auto &carryOn = p;
    engine.noteOn(57, 1.0f, carryOn);
    const auto again = run(engine, carryOn, 1, Voice::kControlBlock);
    check(std::abs(sign * again.front() - 1200.0f) < 1.0f,
          name + " starts again with the next note (" +
              std::to_string(again.front()) + ")");
  }

  // Legato: the second key carries the envelope on, and the curve with it.
  {
    const auto p = paramsFor(LfoShape::Fall);
    const auto owner = std::make_unique<SynthEngine>();
    auto &engine = *owner;
    engine.prepare(sr);
    engine.setPolyphony(1);
    engine.setLegato(true);
    engine.noteOn(57, 1.0f, p);
    const auto first = run(engine, p, 30);

    engine.noteOn(60, 1.0f, p);
    const auto second = run(engine, p, 1);

    check(second.front() < first.back(),
          "a legato note carries the curve on from where it was (" +
              std::to_string(first.back()) + " then " +
              std::to_string(second.front()) + ")");
  }

  // Shared by all notes leaves Fall and Rise with each note, so a note that
  // starts late still starts at the top.
  {
    auto p = paramsFor(LfoShape::Fall);
    p.global.pitchModInPhase = true;

    const auto owner = std::make_unique<SynthEngine>();
    auto &engine = *owner;
    engine.prepare(sr);
    engine.setPolyphony(8);
    run(engine, p, 100);

    engine.noteOn(57, 1.0f, p);
    const auto cents = run(engine, p, 1, Voice::kControlBlock);

    check(std::abs(cents.front() - 1200.0f) < 1.0f,
          "with the modulator shared, a note a second in still starts at the "
          "top (" +
              std::to_string(cents.front()) + ")");
  }
}

/// The note values the rates and the echo time follow: the knob's travel picks
/// one, the tempo turns it into a rate or a time, and a shared modulator lines
/// up with the song while the host plays.
void testTempo() {
  section("Following the tempo");

  // ---- the host's transport -----------------------------------------------
  {
    const auto said = tempo::transportFrom(140.0, 8.0, true);
    check(said.playing && exactly(said.beats, 8.0) && exactly(said.bpm, 140.0),
          "a host that says its tempo, position and that it plays is taken at "
          "its word");

    const auto nowhere = tempo::transportFrom(140.0, std::nullopt, true);
    check(!nowhere.playing && exactly(nowhere.bpm, 140.0),
          "a host that plays without a song position counts as stopped, so "
          "a note-value modulator keeps its own time");

    const auto silent = tempo::transportFrom(std::nullopt, std::nullopt, false);
    check(!silent.playing && exactly(silent.bpm, tempo::kDefaultBpm),
          "a host that says nothing is stopped at the default tempo");

    const auto nonsense =
        tempo::transportFrom(std::numeric_limits<double>::quiet_NaN(),
                             std::numeric_limits<double>::infinity(), true);
    const auto tooFast = tempo::transportFrom(5000.0, 1.0, true);
    check(!nonsense.playing && exactly(nonsense.bpm, tempo::kDefaultBpm) &&
              exactly(tooFast.bpm, 999.0),
          "a tempo or position that is not a number, or a tempo out of range, "
          "still gives one that plays");
  }

  // ---- the tables ---------------------------------------------------------
  bool faster = true;
  for (size_t i = 1; i < tempo::kRateValues.size(); ++i)
    faster =
        faster && tempo::kRateValues[i].beats < tempo::kRateValues[i - 1].beats;

  bool longer = true;
  for (size_t i = 1; i < tempo::kEchoValues.size(); ++i)
    longer =
        longer && tempo::kEchoValues[i].beats > tempo::kEchoValues[i - 1].beats;

  check(faster && longer, "the rates get faster and the echo times longer "
                          "along the knob's travel");

  check(std::string(tempo::at(tempo::kRateValues, 0.0).name) == "4 bars" &&
            std::string(tempo::at(tempo::kRateValues, 1.0).name) == "1/32" &&
            std::string(tempo::at(tempo::kEchoValues, 0.0).name) == "1/32" &&
            std::string(tempo::at(tempo::kEchoValues, 1.0).name) == "1/1",
        "the ends of the knob are the ends of each table");

  // Equal steps: each value takes a sixteenth of a RATE knob's travel.
  check(std::string(tempo::at(tempo::kRateValues, 7.5 / 16.0).name) == "1/4" &&
            std::string(tempo::at(tempo::kRateValues, 10.5 / 16.0).name) ==
                "1/8",
        "the knob picks a value in equal steps");

  // ---- rates and times ----------------------------------------------------
  {
    auto p = makeFlatParams(0.0f);
    p.osc[0].pmBeats = 1.0f;
    p.osc[1].amBeats = 0.5f;
    p.osc[2].pmRateHz = 3.0f;
    p.noise.amBeats = 4.0f;
    p.echo.beats = 0.75f;
    tempo::follow(p, 120.0);

    check(std::abs(p.osc[0].pmRateHz - 2.0f) < 1.0e-5f &&
              std::abs(p.osc[1].amRateHz - 4.0f) < 1.0e-5f &&
              std::abs(p.noise.amRateHz - 0.5f) < 1.0e-5f &&
              std::abs(p.osc[2].pmRateHz - 3.0f) < 1.0e-6f,
          "at 120 BPM a quarter note is 2 Hz, an eighth 4 Hz and a bar "
          "0.5 Hz, and a channel without a note value keeps its hertz");

    check(std::abs(p.echo.timeSeconds - 0.375f) < 1.0e-5f,
          "a dotted eighth at 120 BPM is 375 ms of echo (" +
              std::to_string(p.echo.timeSeconds) + ")");

    p.echo.beats = 4.0f;
    tempo::follow(p, 30.0);
    check(std::abs(p.echo.timeSeconds - echo::kMaxTimeSeconds) < 1.0e-6f,
          "and a note value longer than the echo holds is held at its "
          "longest");
  }

  // ---- the phase ----------------------------------------------------------
  {
    Xorshift rng{1u};
    Lfo lfo;
    lfo.reset();
    lfo.moveTo(rng, 0.3);
    const auto forward = lfo.value(LfoShape::Sawtooth);
    lfo.moveTo(rng, 0.1);
    const auto back = lfo.value(LfoShape::Sawtooth);

    check(std::abs(forward - (2.0f * 0.3f - 1.0f)) < 1.0e-5f &&
              std::abs(back - (2.0f * 0.1f - 1.0f)) < 1.0e-5f,
          "a modulator moves to the song's phase, forward and back");
  }

  // A shared tremolo on a quarter note, half a beat apart in the song, is half
  // a cycle apart: one starts at full level, the other at the bottom of its
  // dip. Stopped, the two run alike.
  {
    constexpr double sr = 48000.0;

    const auto levelAt = [&](double songBeats, bool playing) {
      const auto owner = std::make_unique<SynthEngine>();
      auto &engine = *owner;
      engine.prepare(sr);
      engine.setPolyphony(8);

      auto p = makeFlatParams(0.0f);
      for (auto &o : p.osc)
        o.audible = false;

      p.osc[0].audible = true;
      p.osc[0].volume = 1.0f;
      p.osc[0].amDepth = 1.0f;
      p.osc[0].amShape = LfoShape::Sine;
      p.osc[0].amBeats = 1.0f;
      p.global.ampModInPhase = true;
      tempo::follow(p, 120.0);

      engine.noteOn(57, 1.0f, p);

      // Past the attack, then a sixteenth of the beat measured.
      std::vector<float> l(512, 0.0f), r(512, 0.0f);
      for (int b = 0; b < 4; ++b) {
        engine.setTransport(songBeats, playing);
        engine.render(l.data(), r.data(), 512, p);
      }

      engine.setTransport(songBeats, playing);
      engine.render(l.data(), r.data(), 512, p);

      double sum = 0.0;
      for (auto x : l)
        sum += (double)x * (double)x;

      return std::sqrt(sum / (double)l.size());
    };

    const auto onBeat = levelAt(0.0, true);
    const auto offBeat = levelAt(0.5, true);
    const auto stoppedA = levelAt(0.0, false);
    const auto stoppedB = levelAt(0.5, false);

    check(onBeat > 4.0 * offBeat,
          "playing, a shared quarter-note tremolo is at full level on the "
          "beat and at the bottom of its dip half a beat later (" +
              std::to_string(onBeat) + " and " + std::to_string(offBeat) + ")");

    check(std::abs(stoppedA - stoppedB) < 1.0e-6 * (1.0 + stoppedA),
          "stopped, the song's position leaves it alone");
  }
}

/// Fall and Rise on amplitude, a level envelope: Fall starts at the fader and
/// ends the depth under it, Rise starts the depth under it and ends at it,
/// both after one period of the rate. They start again with every note, on
/// the noise channel too, and stay with each note when the keyboard shares
/// one modulator.
void testAmpFallAndRise() {
  section("Fall and Rise on amplitude");

  constexpr double sr = 48000.0;
  constexpr int kBlock = 480; // 10 ms

  // The gain the voice plays, at the note and after one period.
  check(std::abs(ampModGain(LfoShape::Fall, Lfo::oneShotLevel(0.0), 1.0f) -
                 1.0f) < 1.0e-6f &&
            ampModGain(LfoShape::Fall, Lfo::oneShotLevel(1.0), 1.0f) <= 0.0f &&
            ampModGain(LfoShape::Rise, -Lfo::oneShotLevel(0.0), 1.0f) <=
                1.0e-6f &&
            std::abs(ampModGain(LfoShape::Rise, -Lfo::oneShotLevel(1.0), 1.0f) -
                     1.0f) < 1.0e-6f,
        "at full depth Fall goes from the fader to silence, and Rise from "
        "silence to the fader");
  check(std::abs(ampModGain(LfoShape::Fall, 0.0f, 0.5f) - 0.5f) < 1.0e-6f &&
            std::abs(ampModGain(LfoShape::Rise, -1.0f, 0.5f) - 0.5f) < 1.0e-6f,
        "at half depth each reaches half the fader");

  // Partial 1 alone, or the noise alone, at full depth, arriving after half a
  // second.
  const auto paramsFor = [](LfoShape shape, bool noise) {
    auto p = makeFlatParams(0.0f);

    if (noise) {
      for (auto &o : p.osc)
        o.audible = false;

      p.noise.audible = true;
      p.noise.volume = 0.5f;
      p.noise.attack = 0.001f;
      p.noise.sustain = 1.0f;
      p.noise.amShape = shape;
      p.noise.amRateHz = 2.0f;
      p.noise.amDepth = 1.0f;
    } else {
      p.osc[0].volume = 0.5f;
      p.osc[0].amShape = shape;
      p.osc[0].amRateHz = 2.0f;
      p.osc[0].amDepth = 1.0f;
    }

    return p;
  };

  // The output's RMS over each 10 ms block.
  const auto run = [&](SynthEngine &engine, const SynthParams &p, int blocks) {
    std::vector<float> l((size_t)kBlock), r((size_t)kBlock), rms;

    for (int b = 0; b < blocks; ++b) {
      engine.render(l.data(), r.data(), kBlock, p);
      double sum = 0.0;

      for (auto v : l)
        sum += (double)v * (double)v;

      rms.push_back((float)std::sqrt(sum / kBlock));
    }

    return rms;
  };

  // The RMS over the last 200 ms, steady enough for the noise.
  const auto tail = [](const std::vector<float> &rms) {
    double sum = 0.0;

    for (size_t b = rms.size() - 20; b < rms.size(); ++b)
      sum += (double)rms[b] * (double)rms[b];

    return (float)std::sqrt(sum / 20.0);
  };

  for (bool noise : {false, true})
    for (auto shape : {LfoShape::Fall, LfoShape::Rise}) {
      const auto name = std::string(noise ? "the noise's " : "") +
                        (shape == LfoShape::Fall ? "Fall" : "Rise");
      const auto p = paramsFor(shape, noise);

      // Its level with the shape held still at the fader.
      auto still = p;
      (noise ? still.noise.amDepth : still.osc[0].amDepth) = 0.0f;
      const auto heldOwner = std::make_unique<SynthEngine>();
      heldOwner->prepare(sr);
      heldOwner->noteOn(57, 1.0f, still);
      const auto full = tail(run(*heldOwner, still, 80));

      const auto owner = std::make_unique<SynthEngine>();
      auto &engine = *owner;
      engine.prepare(sr);
      // One voice, so the next note plays on the voice that played this one.
      engine.setPolyphony(1);
      engine.noteOn(57, 1.0f, p);
      const auto level = run(engine, p, 80);

      // The second block, past the attack, and the last, past the curve.
      const auto start = level[1] / full;
      const auto end = tail(level) / full;

      if (shape == LfoShape::Fall)
        check(start > 0.7f && end < 0.01f,
              name + " starts near the fader and falls to silence (" +
                  std::to_string(start) + " then " + std::to_string(end) + ")");
      else
        check(start < 0.3f && std::abs(end - 1.0f) < 0.05f,
              name + " starts near silence and rises to the fader (" +
                  std::to_string(start) + " then " + std::to_string(end) + ")");

      // The key struck again while it still sounds starts the curve again.
      engine.noteOn(57, 1.0f, p);
      run(engine, p, 1);
      const auto again = run(engine, p, 1).front() / full;

      check(std::abs(again - start) < 0.15f,
            name + " starts again with the next note (" +
                std::to_string(again) + " against " + std::to_string(start) +
                ")");
    }

  // Shared by all notes leaves Fall with each note, so a note that starts a
  // second in still starts at the fader.
  {
    auto p = paramsFor(LfoShape::Fall, false);
    p.global.ampModInPhase = true;

    const auto owner = std::make_unique<SynthEngine>();
    auto &engine = *owner;
    engine.prepare(sr);
    engine.setPolyphony(8);
    run(engine, p, 100);

    auto still = p;
    still.osc[0].amDepth = 0.0f;
    const auto heldOwner = std::make_unique<SynthEngine>();
    heldOwner->prepare(sr);
    heldOwner->noteOn(57, 1.0f, still);
    const auto full = tail(run(*heldOwner, still, 80));

    engine.noteOn(57, 1.0f, p);
    const auto level = run(engine, p, 2);

    check(level[1] / full > 0.7f,
          "with the modulator shared, a note a second in still starts near the "
          "fader (" +
              std::to_string(level[1] / full) + ")");
  }
}

/// Every shape keeps the output step-free, the square ones included, since the
/// gain ramps across a control block and an edge arrives as a slew of two
/// thirds of a millisecond. Measured against the slope of the tone itself.
void testEveryAmpShapeIsClickFree() {
  section("Every tremolo shape is click free");

  constexpr double sr = 48000.0;

  float worst = 0.0f;
  int worstShape = -1;
  float aboveFader = 0.0f;

  for (int s = 0; s < kNumLfoShapes; ++s) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(8);

    auto p = makeFlatParams(0.0f);
    for (auto &o : p.osc)
      o.audible = false;

    p.osc[0].audible = true;
    p.osc[0].volume = 1.0f;
    p.osc[0].amRateHz = 6.0f;
    p.osc[0].amDepth = 1.0f; // the whole way down, so an edge is full size
    p.osc[0].amShape = (LfoShape)s;

    engine.noteOn(45, 1.0f, p);

    std::vector<float> out;
    for (int b = 0; b < 100; ++b) {
      std::vector<float> l(512, 0.0f), r(512, 0.0f);
      engine.render(l.data(), r.data(), 512, p);
      out.insert(out.end(), l.begin(), l.end());
    }

    // Past the attack, so only the shape's own edges are counted.
    const size_t from = (size_t)(0.1 * sr);
    float step = 0.0f, peak = 0.0f;

    for (size_t n = from + 1; n < out.size(); ++n) {
      step = std::max(step, std::abs(out[n] - out[n - 1]));
      peak = std::max(peak, std::abs(out[n]));
    }

    const auto slope =
        (float)(2.0 * 3.14159265358979324 * 110.0 / sr) * std::max(peak, 1e-9f);

    if (step / slope > worst) {
      worst = step / slope;
      worstShape = s;
    }

    // The tremolo only ever takes away, so everything has to stay at or under
    // the partial's own fader. Random is a spline and overshoots its points,
    // which is exactly what the clamp is there for.
    aboveFader = std::max(aboveFader, peak);
  }

  std::printf("  worst step is %.2f times the waveform's own slope, on shape "
              "%d\n",
              worst, worstShape);

  check(worst < 3.0f, "no shape steps more than the tone does by itself (" +
                          std::to_string(worst) + " times)");

  check(aboveFader <= 1.0f,
        "and none of them lifts a partial above its fader (" +
            std::to_string(aboveFader) + ")");
}

/// Tremolo puts sidebands either side of the carrier, vibrato spreads energy
/// out of the carrier bin, and the modulated output stays finite.
void testModulation() {
  section("Pitch and amplitude modulation");

  constexpr double sr = 48000.0;
  constexpr int N = 48000;

  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;
  engine.prepare(sr);

  auto p = makeFlatParams(0.0f);
  p.osc[0].volume = 0.5f;
  p.osc[0].amRateHz = 5.0f;
  p.osc[0].amDepth = 1.0f;

  engine.noteOn(57, 1.0f, p);
  std::vector<float> l((size_t)N), r((size_t)N);
  engine.render(l.data(), r.data(), N, p);

  // A 5 Hz tremolo puts sidebands 5 Hz either side of the carrier.
  const double carrier = binMagnitude(l, 220.0, sr);
  const double sideband = binMagnitude(l, 225.0, sr);
  check(sideband > 0.1 * carrier, "tremolo produces sidebands");

  // Pitch modulation should smear the carrier bin.
  auto p2 = makeFlatParams(0.0f);
  p2.osc[0].volume = 0.5f;
  p2.osc[0].pmRateHz = 5.0f;
  p2.osc[0].pmDepthCents = 100.0f;

  const auto engine2Owner = std::make_unique<SynthEngine>();
  auto &engine2 = *engine2Owner;
  engine2.prepare(sr);
  engine2.noteOn(57, 1.0f, p2);
  std::vector<float> l2((size_t)N), r2((size_t)N);
  engine2.render(l2.data(), r2.data(), N, p2);

  const double clean = binMagnitude(l, 220.0, sr);
  const double vibed = binMagnitude(l2, 220.0, sr);
  check(vibed < clean, "vibrato spreads energy out of the carrier bin");

  bool finite = true;
  for (int n = 0; n < N; ++n)
    finite &= std::isfinite(l2[(size_t)n]);
  check(finite, "modulated output is finite");
}

/// Another partial's wave as the amplitude modulator: multiplied in sample by
/// sample, so two partials make their sum and their difference. Everything
/// that sets the source's level counts but its fader and its mute.
void testPartialAsAmpSource() {
  section("A partial as the amplitude source");

  constexpr double sr = 48000.0;
  constexpr int N = 48000;

  const auto play = [&](const SynthParams &p, int note = 57,
                        float velocity = 1.0f) {
    const auto owner = std::make_unique<SynthEngine>();
    auto &engine = *owner;
    engine.prepare(sr);
    engine.noteOn(note, velocity, p);

    std::vector<float> l((size_t)N), r((size_t)N);
    engine.render(l.data(), r.data(), N, p);
    return l;
  };

  // Partial 2 alone, 440 Hz on A3, against partial 2 times partial 1, whose
  // fader is down, so all of partial 1 that is heard is what it does to 2.
  auto plain = makeFlatParams(0.0f);
  plain.osc[1].volume = 0.5f;

  auto ringed = plain;
  ringed.osc[1].amSource = 0;
  ringed.osc[1].amDepth = 1.0f;

  const auto alone = play(plain);
  const auto product = play(ringed);

  const auto tone = binMagnitude(alone, 440.0, sr);
  const auto below = binMagnitude(product, 220.0, sr);
  const auto above = binMagnitude(product, 660.0, sr);
  const auto left = binMagnitude(product, 440.0, sr);

  check(std::abs(below / tone - 0.5) < 0.05 &&
            std::abs(above / tone - 0.5) < 0.05,
        "at full depth 440 Hz times 220 Hz is 220 Hz and 660 Hz, each half "
        "the tone (" +
            std::to_string(below / tone) + ", " + std::to_string(above / tone) +
            ")");
  check(left < 0.01 * tone, "and none of 440 Hz itself is left");

  // Half depth keeps half the tone and adds half the sidebands.
  auto half = ringed;
  half.osc[1].amDepth = 0.5f;
  const auto mixed = play(half);
  check(std::abs(binMagnitude(mixed, 440.0, sr) / tone - 0.5) < 0.05 &&
            std::abs(binMagnitude(mixed, 660.0, sr) / tone - 0.25) < 0.05,
        "at half depth half the tone is left, with a quarter in each sideband");

  // A muted source modulates as strongly as one that is heard.
  auto muted = ringed;
  muted.osc[0].volume = 0.5f;
  muted.osc[0].audible = false;
  check(std::abs(binMagnitude(play(muted), 660.0, sr) - above) < 0.01 * tone,
        "a muted partial still modulates");

  // Its envelope does count: a source that has decayed to zero silences the
  // one it multiplies at full depth.
  auto decayed = ringed;
  decayed.osc[0].sustain = 0.0f;
  decayed.osc[0].decay = 0.01f;
  const auto gone = play(decayed);
  check(binMagnitude(gone, 660.0, sr) < 0.05 * tone,
        "a source that has decayed takes the partial it multiplies with it");

  // What sets the source's level other than its fader scales what it passes
  // on, so the sidebands follow it while the partial they ring holds its own.
  // Velocity first, on the source only, struck at half.
  auto byVelocity = ringed;
  byVelocity.osc[0].velAmount = 1.0f;
  const auto velGain = velocityGain(1.0f, 0.5f, VelocityCurve::Classic);
  const auto softer = binMagnitude(play(byVelocity, 57, 0.5f), 660.0, sr);
  check(std::abs(softer / above - (double)velGain) < 0.03,
        "the source's velocity scales the sidebands (" +
            std::to_string(softer / above) + " against " +
            std::to_string(velGain) + ")");

  // Aftertouch, held at full before the note, turning the source down by half.
  auto byPressure = ringed;
  byPressure.osc[0].atAmount = -0.5f;
  byPressure.global.aftertouch = 1.0f;
  const auto pressed = binMagnitude(play(byPressure), 660.0, sr);
  check(std::abs(pressed / above - 0.5) < 0.03,
        "its aftertouch does too (" + std::to_string(pressed / above) + ")");

  // The KEYBOARD row, on A3, below the middle of the keyboard.
  auto byKey = ringed;
  byKey.osc[0].keyAmount = 1.0f;
  const auto keyGain = keyboardGain(1.0f, 57.0);
  const auto keyed = binMagnitude(play(byKey), 660.0, sr);
  check(keyGain < 0.95f && std::abs(keyed / above - (double)keyGain) < 0.03,
        "and so does its KEYBOARD row (" + std::to_string(keyed / above) +
            " against " + std::to_string(keyGain) + ")");

  // Its own tremolo, a 5 Hz sine at full depth, which halves the source on
  // average and puts sidebands 5 Hz either side of each new tone.
  auto byTremolo = ringed;
  byTremolo.osc[0].amRateHz = 5.0f;
  byTremolo.osc[0].amDepth = 1.0f;
  const auto trembling = play(byTremolo);
  check(std::abs(binMagnitude(trembling, 660.0, sr) / above - 0.5) < 0.05 &&
            binMagnitude(trembling, 665.0, sr) > 0.2 * above,
        "and its own tremolo moves the sidebands");

  // The partial being modulated keeps its own: its tone at zero depth is the
  // same whatever the source's velocity.
  auto quietSource = byVelocity;
  quietSource.osc[1].amDepth = 0.0f;
  check(std::abs(binMagnitude(play(quietSource, 57, 0.5f), 440.0, sr) / tone -
                 1.0) < 0.01,
        "while the partial it modulates keeps its own level");

  // At depth zero, a partial as the source leaves the sound as it is, sample
  // for sample, since the multiply is by exactly one.
  auto none = ringed;
  none.osc[1].amDepth = 0.0f;
  const auto untouched = play(none);
  bool same = true;
  for (int n = 0; n < N; ++n)
    same = same && !(untouched[(size_t)n] < alone[(size_t)n]) &&
           !(alone[(size_t)n] < untouched[(size_t)n]);
  check(same, "at no depth, a partial as the source changes nothing");

  // A partial that names itself, which only a host could ask for, plays
  // unmodulated.
  auto itself = plain;
  itself.osc[1].amSource = 1;
  itself.osc[1].amDepth = 1.0f;
  const auto self = play(itself);
  same = true;
  for (int n = 0; n < N; ++n)
    same = same && !(self[(size_t)n] < alone[(size_t)n]) &&
           !(alone[(size_t)n] < self[(size_t)n]);
  check(same, "a partial that names itself is not modulated");

  // Played before its source, as in a loop of two, it still rings, a block
  // late, and the pair stays finite and bounded.
  auto loop = plain;
  loop.osc[0].volume = 0.5f;
  loop.osc[0].amSource = 1;
  loop.osc[0].amDepth = 1.0f;
  loop.osc[1].amSource = 0;
  loop.osc[1].amDepth = 1.0f;
  const auto looped = play(loop);
  bool bounded = true;
  for (const auto v : looped)
    bounded = bounded && std::isfinite(v) && std::abs(v) < 2.0f;
  check(bounded, "two partials that modulate each other stay bounded");
  check(binMagnitude(looped, 660.0, sr) > 0.3 * tone,
        "and each rings the other");

  // Along a chain the product is passed on: partial 3 following partial 2,
  // which follows partial 1, is all three multiplied. 659 Hz times 440 Hz
  // alone has a tone at 1099 Hz, which partial 1 splits again either side.
  auto pair = plain;
  pair.osc[1].volume = 0.0f;
  pair.osc[2].volume = 0.5f;
  pair.osc[2].amSource = 1;
  pair.osc[2].amDepth = 1.0f;
  auto chain = pair;
  chain.osc[1].amSource = 0;
  chain.osc[1].amDepth = 1.0f;
  const auto third = 440.0 * std::pow(2.0, 7.0 / 12.0);
  const auto paired = binMagnitude(play(pair), third + 440.0, sr);
  const auto chained = play(chain);
  check(paired > 0.3 * tone &&
            binMagnitude(chained, third + 440.0, sr) < 0.05 * paired &&
            binMagnitude(chained, third + 660.0, sr) > 0.3 * paired,
        "a chain passes each partial's product on to the next");

  // Partials 12 and 16 on A5, at 10.56 kHz and 14.08 kHz. Their sum is past
  // Nyquist, so the depth fades out, which keeps the sum from folding back
  // down, and the difference goes with it.
  auto high = makeFlatParams(0.0f);
  high.osc[11].volume = 0.5f;
  auto highRinged = high;
  highRinged.osc[11].amSource = 15;
  highRinged.osc[11].amDepth = 1.0f;
  const auto highAlone = play(high, 81);
  const auto highProduct = play(highRinged, 81);
  const auto highTone = binMagnitude(highAlone, 10560.0, sr);
  check(binMagnitude(highProduct, 48000.0 - 24640.0, sr) < 0.01 * highTone &&
            binMagnitude(highProduct, 3520.0, sr) < 0.01 * highTone &&
            binMagnitude(highProduct, 10560.0, sr) > 0.95 * highTone,
        "a sum past Nyquist fades the modulation out instead of folding");
}

/// Another partial's wave moving a partial's phase, as FM synthesizers do. A
/// sine moved by a sine has its tones at the partial's frequency plus and
/// minus whole multiples of the source's, each as strong as the Bessel
/// function of that order at the index says.
void testPartialAsPitchSource() {
  section("A partial as the pitch source");

  constexpr double sr = 48000.0;
  constexpr int N = 48000;

  const auto play = [&](const SynthParams &p, int note = 57) {
    const auto owner = std::make_unique<SynthEngine>();
    auto &engine = *owner;
    engine.prepare(sr);
    engine.noteOn(note, 1.0f, p);

    std::vector<float> l((size_t)N), r((size_t)N);
    engine.render(l.data(), r.data(), N, p);
    return l;
  };

  const auto sameSamples = [](const std::vector<float> &a,
                              const std::vector<float> &b) {
    bool same = a.size() == b.size();
    for (size_t n = 0; same && n < a.size(); ++n)
      same = !(a[n] < b[n]) && !(b[n] < a[n]);
    return same;
  };

  // Partial 2 alone, 440 Hz on A3, and moved by partial 1 at 220 Hz, whose
  // fader is down. Index 1 is 100 on the knob.
  auto plain = makeFlatParams(0.0f);
  plain.osc[1].volume = 0.5f;

  auto moved = plain;
  moved.osc[1].pmSource = 0;
  moved.osc[1].pmDepthCents = 100.0f;

  const auto alone = play(plain);
  const auto fm = play(moved);
  const auto tone = binMagnitude(alone, 440.0, sr);

  // J0, J1 and J2 at an index of 1.
  constexpr double kJ0 = 0.7651976866, kJ1 = 0.4400505857, kJ2 = 0.1149034849;
  const auto at440 = binMagnitude(fm, 440.0, sr) / tone;
  const auto at660 = binMagnitude(fm, 660.0, sr) / tone;
  const auto at880 = binMagnitude(fm, 880.0, sr) / tone;

  check(std::abs(at440 - kJ0) < 0.02 && std::abs(at660 - kJ1) < 0.02 &&
            std::abs(at880 - kJ2) < 0.02,
        "at index 1 the tones at 440, 660 and 880 Hz are J0, J1 and J2 (" +
            std::to_string(at440) + ", " + std::to_string(at660) + ", " +
            std::to_string(at880) + ")");

  check(binMagnitude(fm, 450.0, sr) < 0.01 * tone &&
            binMagnitude(fm, 1100.0, sr) / tone < 0.03,
        "and nothing falls between them or far above, so it stays in tune");

  // A muted source moves the phase as much as one that is heard.
  auto muted = moved;
  muted.osc[0].volume = 0.5f;
  muted.osc[0].audible = false;
  check(std::abs(binMagnitude(play(muted), 660.0, sr) / tone - kJ1) < 0.02,
        "a muted partial still moves the phase");

  // At index zero, a partial as the source leaves the sound as it is, sample
  // for sample.
  auto none = moved;
  none.osc[1].pmDepthCents = 0.0f;
  check(sameSamples(play(none), alone),
        "at index nothing, a partial as the source changes nothing");

  // What a partial passes on has its own phase movement in it: partial 3
  // ringed by partial 2 rings with partial 2's new tones as well.
  auto ringedByPlain = plain;
  ringedByPlain.osc[1].volume = 0.0f;
  ringedByPlain.osc[2].volume = 0.5f;
  ringedByPlain.osc[2].amSource = 1;
  ringedByPlain.osc[2].amDepth = 1.0f;
  auto ringedByFm = ringedByPlain;
  ringedByFm.osc[1].pmSource = 0;
  ringedByFm.osc[1].pmDepthCents = 100.0f;

  const auto third = 440.0 * std::pow(2.0, 7.0 / 12.0);
  check(binMagnitude(play(ringedByPlain), third + 660.0, sr) < 0.01 * tone &&
            binMagnitude(play(ringedByFm), third + 660.0, sr) > 0.1 * tone,
        "a moved partial passes its new tones on");

  // Partial 12 on A5 at 10.56 kHz, moved by partial 16 at 14.08 kHz. Even one
  // pair of tones would pass the top of the band, so the index falls to zero
  // and the partial plays as it does alone.
  auto high = makeFlatParams(0.0f);
  high.osc[11].volume = 0.5f;
  auto highMoved = high;
  highMoved.osc[11].pmSource = 15;
  highMoved.osc[11].pmDepthCents = 1200.0f;
  const auto highAlone = play(high, 81);
  const auto highFm = play(highMoved, 81);
  check(std::abs(binMagnitude(highFm, 10560.0, sr) /
                     binMagnitude(highAlone, 10560.0, sr) -
                 1.0) < 0.01 &&
            binMagnitude(highFm, 48000.0 - 24640.0, sr) <
                0.01 * binMagnitude(highAlone, 10560.0, sr),
        "past the top of the band the index falls to nothing");

  // The deepest index on a low note, and two partials moving each other,
  // stay finite and bounded.
  auto deep = plain;
  deep.osc[0].volume = 0.5f;
  deep.osc[0].pmSource = 1;
  deep.osc[0].pmDepthCents = 1200.0f;
  deep.osc[1].pmSource = 0;
  deep.osc[1].pmDepthCents = 1200.0f;
  bool bounded = true;
  for (const auto v : play(deep, 36))
    bounded = bounded && std::isfinite(v) && std::abs(v) < 2.0f;
  check(bounded, "the deepest index, two partials moving each other, stays "
                 "finite and bounded");
}

/// A partial that moves its own phase by its own last two samples, as the
/// DX7's feedback operator does. A sine fed back into its own phase,
/// sin(t + b sin(...)), has its n-th harmonic at 2 J_n(n b) / (n b), so it
/// stays in tune and turns towards a sawtooth as the index rises, and from
/// about 2 turns to noise.
void testPartialFeedback() {
  section("A partial moving its own phase");

  constexpr double sr = 48000.0;
  constexpr int N = 48000;

  const auto play = [&](const SynthParams &p, int note = 57) {
    const auto owner = std::make_unique<SynthEngine>();
    auto &engine = *owner;
    engine.prepare(sr);
    engine.noteOn(note, 1.0f, p);

    std::vector<float> l((size_t)N), r((size_t)N);
    engine.render(l.data(), r.data(), N, p);
    return l;
  };

  // Partial 2 alone, 440 Hz on A3, and feeding itself back at index 0.5,
  // which is 50 on the knob.
  auto plain = makeFlatParams(0.0f);
  plain.osc[1].volume = 0.5f;

  auto fedBack = plain;
  fedBack.osc[1].pmSource = 1;
  fedBack.osc[1].pmDepthCents = 50.0f;

  const auto alone = play(plain);
  const auto fb = play(fedBack);
  const auto tone = binMagnitude(alone, 440.0, sr);

  // 2 J1(0.5) / 0.5, 2 J2(1) / 1 and 2 J3(1.5) / 1.5.
  constexpr double kH1 = 0.9690470, kH2 = 0.2298070, kH3 = 0.0812757;
  const auto h1 = binMagnitude(fb, 440.0, sr) / tone;
  const auto h2 = binMagnitude(fb, 880.0, sr) / tone;
  const auto h3 = binMagnitude(fb, 1320.0, sr) / tone;

  check(std::abs(h1 - kH1) < 0.02 && std::abs(h2 - kH2) < 0.02 &&
            std::abs(h3 - kH3) < 0.02,
        "at index 0.5 its harmonics are 2 J_n(n b) / (n b) (" +
            std::to_string(h1) + ", " + std::to_string(h2) + ", " +
            std::to_string(h3) + ")");

  check(binMagnitude(fb, 660.0, sr) < 0.01 * tone &&
            binMagnitude(fb, 450.0, sr) < 0.01 * tone,
        "and nothing falls between them, so it stays in tune");

  // At index zero it plays sample for sample as it does alone.
  auto none = fedBack;
  none.osc[1].pmDepthCents = 0.0f;
  const auto still = play(none);
  bool same = true;
  for (int n = 0; n < N; ++n)
    same = same && !(still[(size_t)n] < alone[(size_t)n]) &&
           !(alone[(size_t)n] < still[(size_t)n]);
  check(same, "at index nothing, feeding itself back changes nothing");

  // Index 1.5 on A1, below where it is held, is nearly a sawtooth: the
  // second harmonic over a third of the first, where a sawtooth has a half,
  // and the tenth still there. Finite and bounded.
  auto low = makeFlatParams(0.0f);
  low.osc[0].volume = 0.5f;
  low.osc[0].pmSource = 0;
  low.osc[0].pmDepthCents = 150.0f;
  const auto deep = play(low, 33);
  bool bounded = true;
  for (const auto v : deep)
    bounded = bounded && std::isfinite(v) && std::abs(v) < 2.0f;
  const auto first = binMagnitude(deep, 55.0, sr);
  check(bounded && binMagnitude(deep, 110.0, sr) > 0.3 * first &&
            binMagnitude(deep, 550.0, sr) > 0.03 * first &&
            binMagnitude(deep, 82.5, sr) < 0.01 * first,
        "index 1.5 on a low note is nearly a sawtooth, in tune");

  // The wave leans to one side, which would put in an offset. It is taken out.
  // Averaged over the last 19200 samples, 22 cycles of 55 Hz and 704 of
  // 1760 Hz, so only whole cycles are read.
  constexpr size_t kWhole = 19200;
  double sum = 0.0, peak = 0.0;
  for (size_t n = (size_t)N - kWhole; n < (size_t)N; ++n) {
    sum += deep[n];
    peak = std::max(peak, (double)std::abs(deep[n]));
  }
  const auto offset = std::abs(sum / (double)kWhole);

  auto highNote = fedBack;
  highNote.osc[1].pmDepthCents = 100.0f;
  const auto lean = play(highNote, 81); // 1760 Hz, at index 1
  double leanSum = 0.0, leanPeak = 0.0;
  for (size_t n = (size_t)N - kWhole; n < (size_t)N; ++n) {
    leanSum += lean[n];
    leanPeak = std::max(leanPeak, (double)std::abs(lean[n]));
  }
  const auto leanOffset = std::abs(leanSum / (double)kWhole);
  check(offset < 0.001 * peak && leanOffset < 0.001 * leanPeak,
        "it leaves no offset, low or high (" + std::to_string(offset / peak) +
            ", " + std::to_string(leanOffset / leanPeak) + " of the peak)");

  // Partial 12 on A5 at 10.56 kHz. Its third harmonic would fold down to
  // 16.32 kHz. The index is held at about 0.165 there, so 0.15 keeps that far
  // down. Above it the index climbs to meet the noise at 2, so the knob
  // keeps changing the sound, and what folds back grows with it.
  auto high = makeFlatParams(0.0f);
  high.osc[11].volume = 0.5f;
  const auto highTone = binMagnitude(play(high, 81), 10560.0, sr);
  const auto foldAt = [&](float index) {
    auto at = high;
    at.osc[11].pmSource = 11;
    at.osc[11].pmDepthCents = 100.0f * index;
    return binMagnitude(play(at, 81), 16320.0, sr) / highTone;
  };
  const double held = foldAt(0.15f);
  const double halfway = foldAt(1.0f);
  const double higher = foldAt(1.5f);
  const double nearly = foldAt(1.9f);
  check(held < 0.002,
        "near the top of the band, below the held index nothing folds (" +
            std::to_string(held) + ")");
  check(held < halfway && halfway < higher && higher < nearly,
        "above it the index climbs towards the noise (" +
            std::to_string(halfway) + ", " + std::to_string(higher) + ", " +
            std::to_string(nearly) + ")");

  // On A3 partial 2 is held at about 1.44. From there to 2 every step of the
  // knob changes the second harmonic, a little at a time, through to 2,
  // where the noise starts.
  {
    std::vector<double> second;

    for (int k = 0; k <= 12; ++k) {
      auto at = fedBack;
      at.osc[1].pmDepthCents = 140.0f + 5.0f * (float)k;
      second.push_back(20.0 *
                       std::log10(binMagnitude(play(at), 880.0, sr) / tone));
    }

    double least = 1.0e9, most = 0.0;
    std::string steps;

    for (size_t k = 1; k < second.size(); ++k) {
      const double step = std::abs(second[k] - second[k - 1]);
      least = std::min(least, step);
      most = std::max(most, step);
      steps += " " + std::to_string(second[k]);
    }

    check(least > 0.01 && most < 1.0,
          "from the held index to 2 every step of the knob moves the second "
          "harmonic a little (" +
              std::to_string(least) + " to " + std::to_string(most) +
              " dB:" + steps + ")");
  }

  // Past index 2 it is noise, which the knob reaches at every pitch, still
  // finite and bounded. Noise lands between the harmonics.
  auto noisy = fedBack;
  noisy.osc[1].pmDepthCents = 600.0f;
  const auto hiss = play(noisy);
  bounded = true;
  for (const auto v : hiss)
    bounded = bounded && std::isfinite(v) && std::abs(v) < 2.0f;
  check(bounded && binMagnitude(hiss, 660.0, sr) > 0.01 * tone,
        "past index 2 it turns to noise, finite and bounded");

  // On the lo-fi rate every index plays as set, and the deepest stays finite
  // and bounded.
  auto lofi = low;
  lofi.osc[0].pmDepthCents = 1200.0f;
  lofi.lofi.rateHz = 8000.0;
  bounded = true;
  for (const auto v : play(lofi, 33))
    bounded = bounded && std::isfinite(v) && std::abs(v) < 2.0f;
  check(bounded, "on the lo-fi rate the deepest index stays finite and "
                 "bounded");

  // Muted, it still feeds itself back for a partial that follows it: partial
  // 3 ringed by partial 2 rings with partial 2's second harmonic too.
  const auto third = 440.0 * std::pow(2.0, 7.0 / 12.0);
  auto ringed = plain;
  ringed.osc[1].audible = false;
  ringed.osc[2].volume = 0.5f;
  ringed.osc[2].amSource = 1;
  ringed.osc[2].amDepth = 1.0f;
  auto ringedFed = ringed;
  ringedFed.osc[1].pmSource = 1;
  ringedFed.osc[1].pmDepthCents = 50.0f;
  check(binMagnitude(play(ringed), third + 880.0, sr) < 0.01 * tone &&
            binMagnitude(play(ringedFed), third + 880.0, sr) > 0.05 * tone,
        "muted, it still passes its harmonics on");
}

/// The noise channel as the source of a partial's amplitude or phase, and as
/// a partial's target. Noise multiplying a partial spreads it into a band of
/// noise around its pitch. The string, pitched at the fundamental, moves a
/// partial in tune as a partial would.
void testModulationLoops() {
  section("Links at no depth, and loops");

  constexpr double sr = 48000.0;
  constexpr int N = 48000;

  const auto play = [&](const SynthParams &p, int note = 57) {
    const auto owner = std::make_unique<SynthEngine>();
    auto &engine = *owner;
    engine.prepare(sr);
    engine.noteOn(note, 1.0f, p);

    std::vector<float> l((size_t)N), r((size_t)N);
    engine.render(l.data(), r.data(), N, p);
    return l;
  };

  const auto sameSamples = [](const std::vector<float> &a,
                              const std::vector<float> &b) {
    bool same = a.size() == b.size();
    for (size_t n = 0; same && n < a.size(); ++n)
      same = !(a[n] < b[n]) && !(b[n] < a[n]);
    return same;
  };

  const auto rmsOf = [](const std::vector<float> &x, size_t from, size_t to) {
    double sum = 0.0;
    for (size_t n = from; n < to; ++n)
      sum += (double)x[n] * x[n];
    return std::sqrt(sum / (double)std::max<size_t>(1, to - from));
  };

  // The patch this was found on: partial 1 feeding back into itself and
  // taking its amplitude from partial 2, and partial 2 taking its pitch from
  // partial 1, with some drift. Partial 2's amplitude link is at zero, so
  // pointing it at partial 1 must sound the same as leaving it unset.
  auto patch = makeFlatParams(0.0f);
  patch.osc[0].volume = 0.5f;
  patch.osc[1].volume = 0.5f;
  patch.osc[0].pmSource = 0;
  patch.osc[0].pmDepthCents = 202.0f;
  patch.osc[0].amSource = 1;
  patch.osc[0].amDepth = 1.0f;
  patch.osc[1].pmSource = 0;
  patch.osc[1].pmDepthCents = 235.0f;
  patch.osc[1].driftCents = 4.6f;

  const auto unlinked = play(patch);

  auto linked = patch;
  linked.osc[1].amSource = 0;
  const auto atNothing = play(linked);

  check(sameSamples(unlinked, atNothing),
        "an amplitude link at no depth that closes a loop changes nothing, "
        "sample for sample");

  // Just above zero it sounds just above zero, the same sound barely moved.
  // Before, any depth at all closed the loop and partial 1 stopped passing on
  // its ring, which changed both partials at once. Measured on a tamer form
  // of the same patch, since feedback past index 2 is noise, and noise moved
  // by any amount at all is different noise.
  auto tame = linked;
  tame.osc[0].pmDepthCents = 80.0f;
  tame.osc[1].pmDepthCents = 150.0f;
  tame.osc[1].driftCents = 0.0f;
  const auto tameAtNothing = play(tame);

  auto barely = tame;
  barely.osc[1].amDepth = 0.01f;
  const auto slight = play(barely);

  std::vector<float> apart((size_t)N);
  for (size_t n = 0; n < (size_t)N; ++n)
    apart[n] = slight[n] - tameAtNothing[n];

  const auto change =
      rmsOf(apart, 0, (size_t)N) / rmsOf(tameAtNothing, 0, (size_t)N);
  check(change < 0.05, "at 1% depth the sound moves by a little (" +
                           std::to_string(change) + " of its level)");

  // A link at zero leaves the order to the other links. Partial 1 ringed by
  // partial 2 plays after it and hears it in the same block. A link back at
  // zero counted as a loop would play partial 1 first and hear partial 2 a
  // sample late.
  auto chain = makeFlatParams(0.0f);
  chain.osc[0].volume = 0.5f;
  chain.osc[0].amSource = 1;
  chain.osc[0].amDepth = 1.0f;
  chain.osc[1].volume = 0.5f;

  auto chainBack = chain;
  chainBack.osc[1].amSource = 0;

  check(sameSamples(play(chain), play(chainBack)),
        "a link back at no depth keeps the order of a chain");

  // The same between a partial and the noise channel, both ways.
  auto noisy = makeFlatParams(0.0f);
  noisy.osc[1].volume = 0.5f;
  noisy.osc[1].amSource = kNoiseSource;
  noisy.osc[1].amDepth = 1.0f;
  noisy.noise.volume = 0.3f;

  auto noisyBack = noisy;
  noisyBack.noise.amSource = 1;

  check(sameSamples(play(noisy), play(noisyBack)),
        "the noise channel's link at no depth changes nothing");

  auto pitchAtNothing = noisy;
  pitchAtNothing.osc[1].pmSource = kNoiseSource;

  check(sameSamples(play(noisy), play(pitchAtNothing)),
        "nor does a pitch link at no depth");

  // Round a loop the first to play hears the other one sample late, as a
  // DX7's feedback does. A block late would be far more. Partial 1 ringed by
  // partial 2, whose fader is down, against the same with a link back from
  // partial 2 at next to zero, which makes a loop: partial 1 then plays first
  // each sample and reads partial 2's last one. Shifting partial 2 by one
  // sample at 440 Hz changes the product by 2 sin(pi 440 / 48000) of its
  // level, two samples by twice that, and a block by more than all of it.
  auto chained = makeFlatParams(0.0f);
  chained.osc[0].volume = 0.5f;
  chained.osc[0].amSource = 1;
  chained.osc[0].amDepth = 1.0f;

  auto looped = chained;
  looped.osc[1].amSource = 0;
  looped.osc[1].amDepth = 1.0e-5f;

  const auto inChain = play(chained);
  const auto inLoop = play(looped);

  std::vector<float> late((size_t)N);
  for (size_t n = 0; n < (size_t)N; ++n)
    late[n] = inLoop[n] - inChain[n];

  const auto oneSample = 2.0 * std::sin(3.141592653589793 * 440.0 / sr);
  const auto shifted =
      rmsOf(late, 4800, (size_t)N) / rmsOf(inChain, 4800, (size_t)N);

  check(std::abs(shifted / oneSample - 1.0) < 0.1,
        "round a loop, the first to play hears the other one sample late (" +
            std::to_string(shifted) + " against " + std::to_string(oneSample) +
            " for one sample)");

  // A loop of two at full depth still sounds to the end, and so does one at
  // half depth, which now passes on part of its ring.
  for (const float depth : {1.0f, 0.5f}) {
    auto loop = makeFlatParams(0.0f);
    loop.osc[0].volume = 0.5f;
    loop.osc[1].volume = 0.5f;
    loop.osc[0].amSource = 1;
    loop.osc[1].amSource = 0;
    loop.osc[0].amDepth = depth;
    loop.osc[1].amDepth = depth;

    const auto out = play(loop);
    const auto early = rmsOf(out, 2400, 12000);
    const auto late = rmsOf(out, 36000, (size_t)N);

    bool finite = true;
    for (const auto v : out)
      finite = finite && std::isfinite(v) && std::abs(v) < 2.0f;

    check(finite && early > 0.01 && late > 0.5 * early,
          "a loop of two at " + std::to_string((int)(depth * 100.0f)) +
              "% keeps sounding (" + std::to_string(late / early) + ")");
  }
}

void testNoiseAsSource() {
  section("The noise channel as a source and a target");

  constexpr double sr = 48000.0;
  constexpr int N = 24000;

  const auto play = [&](const SynthParams &p, int note = 57) {
    const auto owner = std::make_unique<SynthEngine>();
    auto &engine = *owner;
    engine.prepare(sr);
    engine.noteOn(note, 1.0f, p);

    std::vector<float> l((size_t)N), r((size_t)N);
    engine.render(l.data(), r.data(), N, p);
    return l;
  };

  const auto sameSamples = [](const std::vector<float> &a,
                              const std::vector<float> &b) {
    bool same = a.size() == b.size();
    for (size_t n = 0; same && n < a.size(); ++n)
      same = !(a[n] < b[n]) && !(b[n] < a[n]);
    return same;
  };

  const auto bounded = [](const std::vector<float> &x) {
    bool ok = true;
    for (const auto v : x)
      ok = ok && std::isfinite(v) && std::abs(v) < 2.0f;
    return ok;
  };

  // The power in a band, read every 10 Hz across it.
  const auto band = [&](const std::vector<float> &x, double lo, double hi) {
    double sum = 0.0;
    for (double f = lo; f <= hi; f += 10.0) {
      const auto m = binMagnitude(x, f, sr);
      sum += m * m;
    }
    return sum;
  };

  // Partial 2 alone, 440 Hz on A3. The noise channel's fader is down and its
  // colour dark, so it is heard only through what it does to the partial.
  auto plain = makeFlatParams(0.0f);
  plain.osc[1].volume = 0.5f;
  plain.noise.colour = 0.0f;

  const auto alone = play(plain);
  const auto tone = binMagnitude(alone, 440.0, sr);

  // At full depth, the partial is the noise moved up to its pitch: the tone
  // itself is gone, and what is left lies around 440 Hz, close to it.
  auto ringed = plain;
  ringed.osc[1].amSource = kNoiseSource;
  ringed.osc[1].amDepth = 1.0f;
  const auto breath = play(ringed);
  check(bounded(breath) && binMagnitude(breath, 440.0, sr) < 0.1 * tone &&
            band(breath, 400.0, 480.0) > 10.0 * band(breath, 4000.0, 4080.0),
        "noise as the amplitude source spreads a partial into a band around "
        "its pitch");

  // Muted, it does the same, since a source is taken before its fader and
  // mute.
  auto muted = ringed;
  muted.noise.audible = false;
  check(binMagnitude(play(muted), 440.0, sr) < 0.1 * tone,
        "a muted noise channel still modulates");

  // At zero depth it plays as before, sample for sample.
  auto none = ringed;
  none.osc[1].amDepth = 0.0f;
  check(sameSamples(play(none), alone),
        "at no depth, noise as the source changes nothing");

  // Moving the phase by flat noise blurs the tone, and stays bounded. Noise
  // peaks at random, so the index is read against its level, which dark
  // noise keeps lower.
  auto rough = plain;
  rough.noise.colour = 0.5f;
  rough.osc[1].pmSource = kNoiseSource;
  rough.osc[1].pmDepthCents = 300.0f;
  const auto blurred = play(rough);
  check(bounded(blurred) && binMagnitude(blurred, 440.0, sr) < 0.7 * tone,
        "noise as the pitch source blurs the partial, bounded");

  // The string rings at the fundamental, 220 Hz, so moving partial 2 by it
  // gives tones at whole multiples of the note alone.
  auto strung = plain;
  strung.noise.stringAmount = 1.0f;
  strung.osc[1].pmSource = kNoiseSource;
  strung.osc[1].pmDepthCents = 100.0f;
  const auto plucked = play(strung);
  check(bounded(plucked) && binMagnitude(plucked, 660.0, sr) > 0.05 * tone &&
            binMagnitude(plucked, 550.0, sr) < 0.01 * tone,
        "the string as the pitch source moves a partial in tune");

  // The noise channel as the target: dark noise multiplied by partial 8,
  // 1760 Hz, whose fader is down, moves up to 1760 Hz. The noise alone has
  // more low than high, and moved up it has more high than low.
  auto target = makeFlatParams(0.0f);
  target.noise.colour = 0.0f;
  target.noise.volume = 0.5f;
  const auto hiss = play(target);
  auto pitched = target;
  pitched.noise.amSource = 7;
  pitched.noise.amDepth = 1.0f;
  const auto voiced = play(pitched);
  check(band(hiss, 1720.0, 1800.0) < 0.5 * band(hiss, 100.0, 180.0) &&
            band(voiced, 1720.0, 1800.0) > 1.5 * band(voiced, 100.0, 180.0),
        "a partial as the noise channel's source moves the noise to its "
        "pitch");

  // The noise channel and a partial following each other stay bounded.
  auto loop = pitched;
  loop.noise.amSource = 0;
  loop.osc[0].volume = 0.5f;
  loop.osc[0].amSource = kNoiseSource;
  loop.osc[0].amDepth = 1.0f;
  check(bounded(play(loop)), "noise and a partial following each other stay "
                             "bounded");

  // A partial follows the noise, which follows another partial: the noise
  // plays between them, so the last hears the product in the same block.
  auto chain = plain;
  chain.osc[1].amSource = kNoiseSource;
  chain.osc[1].amDepth = 1.0f;
  chain.noise.amSource = 0;
  chain.noise.amDepth = 1.0f;
  check(bounded(play(chain)), "a chain through the noise channel stays "
                              "bounded");
}

/// A modulator the whole keyboard shares: a note arriving late joins it
/// wherever it has got to. On, the note opens where the circuit had got to,
/// and off, at the start of its own. The shared one runs through silence for
/// a quarter turn first, where a sine's two answers are furthest apart.
void testModulatorsInPhase() {
  section("Modulators in phase across the keyboard");

  constexpr double sr = 48000.0;
  constexpr double rate = 2.0;
  constexpr int quarter = (int)(sr / rate / 4.0); // a quarter of a turn

  {
    SynthParams fresh;
    check(!fresh.global.pitchModInPhase && !fresh.global.ampModInPhase,
          "both switches start off, so nothing written before them moves");
  }

  // ---- the vibrato ---------------------------------------------------------
  const auto openingFrequency = [sr, rate, quarter](bool inPhase) {
    auto p = makeFlatParams(0.0f);

    p.osc[0].volume = 0.8f;
    p.osc[0].tuneBlend = 1.0f;
    p.osc[0].decay = 30.0f;
    p.osc[0].sustain = 1.0f;
    p.osc[0].attack = 0.001f;
    p.osc[0].pmRateHz = (float)rate;
    p.osc[0].pmDepthCents = 400.0f; // wide, so counting crossings can see it
    p.osc[0].pmShape = LfoShape::Sine;
    p.global.pitchModInPhase = inPhase;
    p.global.safetyClip = false;

    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(4);

    const int total = quarter * 2;
    std::vector<float> l((size_t)total), r((size_t)total);

    // Silence first, which the shared modulator runs through and a note's own
    // starts after.
    engine.render(l.data(), r.data(), quarter, p);

    engine.noteOn(57, 1.0f, p); // A3, 220 Hz
    engine.render(l.data() + quarter, r.data() + quarter, quarter, p);

    // Over the first fiftieth of a second of the note. The modulator moves
    // during it, which is why what follows asks which end of the travel the
    // note opened at. A single figure would depend on the motion.
    int crossings = 0;
    size_t first = 0, last = 0;
    const size_t from = (size_t)quarter;
    const size_t to = from + (size_t)(sr * 0.02);

    for (size_t n = from + 1; n < to; ++n) {
      if (l[n - 1] > 0.0f || l[n] <= 0.0f)
        continue;

      if (crossings++ == 0)
        first = n;

      last = n;
    }

    return crossings < 2
               ? 0.0
               : (double)(crossings - 1) * sr / (double)(last - first);
  };

  const auto own = openingFrequency(false);
  const auto shared = openingFrequency(true);

  // 400 cents up from 220 Hz is 277 Hz, and the modulator is a quarter turn in
  // when the note arrives, which is the top of its travel.
  const auto wanted = 220.0 * std::pow(2.0, 400.0 / 1200.0);

  std::printf("  the note opens at %.1f Hz with its own vibrato and %.1f Hz "
              "on the keyboard's, against %.1f nominal and %.1f a full turn "
              "up\n",
              own, shared, 220.0, wanted);

  check(own < 220.0 + (wanted - 220.0) * 0.35,
        "a note carrying its own vibrato opens near the pitch it was asked "
        "for, since its own modulator starts where every modulator starts");

  check(shared > wanted - (wanted - 220.0) * 0.25,
        "and one joining the keyboard's opens near the top of the travel, "
        "which is where the keyboard's had got to");

  // ---- the tremolo ---------------------------------------------------------
  //
  // The same experiment on the level. The amplitude reads its shape a quarter
  // turn ahead, so a note with its own modulator opens at full level and one
  // joining a modulator already a quarter turn in opens at the middle of the
  // travel. See kAmpShapeOffset.
  const auto openingLevel = [sr, rate, quarter](bool inPhase) {
    auto p = makeFlatParams(0.0f);

    p.osc[0].volume = 0.8f;
    p.osc[0].tuneBlend = 1.0f;
    p.osc[0].decay = 30.0f;
    p.osc[0].sustain = 1.0f;
    p.osc[0].attack = 0.001f;
    p.osc[0].amRateHz = (float)rate;
    p.osc[0].amDepth = 1.0f;
    p.osc[0].amShape = LfoShape::Sine;
    p.global.ampModInPhase = inPhase;
    p.global.safetyClip = false;

    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(4);

    const int total = quarter * 2;
    std::vector<float> l((size_t)total), r((size_t)total);

    engine.render(l.data(), r.data(), quarter, p);

    engine.noteOn(57, 1.0f, p);
    engine.render(l.data() + quarter, r.data() + quarter, quarter, p);

    // Peak over the first fiftieth of a second, past the attack and before the
    // modulator has moved anywhere.
    double peak = 0.0;
    for (size_t n = (size_t)quarter + (size_t)(sr * 0.005);
         n < (size_t)quarter + (size_t)(sr * 0.02); ++n)
      peak = std::max(peak, (double)std::abs(l[n]));

    return peak;
  };

  const auto ownLevel = openingLevel(false);
  const auto sharedLevel = openingLevel(true);

  std::printf("  and at %.3f with its own tremolo against %.3f on the "
              "keyboard's\n",
              ownLevel, sharedLevel);

  check(ownLevel > 0.1,
        "a note carrying its own tremolo opens at the top of the travel");

  check(sharedLevel < ownLevel * 0.7,
        "and one joining the keyboard's opens partway down it (" +
            std::to_string(sharedLevel / std::max(1.0e-9, ownLevel)) +
            " of it)");
}

// -----------------------------------------------------------------------------
// 10. The master effects.
// -----------------------------------------------------------------------------
namespace {

struct Stereo {
  std::vector<float> l, r;

  explicit Stereo(size_t n) : l(n, 0.0f), r(n, 0.0f) {}
  size_t size() const { return l.size(); }
};

/// Runs an effect over a whole signal in blocks, the way a host would.
template <typename Fx, typename P>
void runBlocks(Fx &fx, Stereo &s, const P &p, int block = 256) {
  for (size_t start = 0; start < s.size(); start += (size_t)block) {
    const auto n = (int)std::min((size_t)block, s.size() - start);
    fx.process(s.l.data() + start, s.r.data() + start, n, p);
  }
}

/// RMS of a span of a signal.
double rms(const std::vector<float> &x, size_t from, size_t to) {
  to = std::min(to, x.size());
  if (to <= from)
    return 0.0;

  double sum = 0.0;
  for (size_t n = from; n < to; ++n)
    sum += (double)x[n] * (double)x[n];

  return std::sqrt(sum / (double)(to - from));
}

/// Peak magnitude of a span of a signal.
double peak(const std::vector<float> &x, size_t from, size_t to) {
  to = std::min(to, x.size());
  double m = 0.0;

  for (size_t n = from; n < to; ++n)
    m = std::max(m, (double)std::abs(x[n]));

  return m;
}

/// Whether every sample of both channels is finite.
bool allFinite(const Stereo &s) {
  for (size_t n = 0; n < s.size(); ++n)
    if (!std::isfinite(s.l[n]) || !std::isfinite(s.r[n]))
      return false;

  return true;
}

/// Frequency from zero crossings. Coarse, but enough for a delay line wandering
/// by a percent.
double crossingFrequency(const std::vector<float> &x, size_t from, size_t to,
                         double sampleRate) {
  to = std::min(to, x.size());
  int crossings = 0;
  size_t first = 0, last = 0;

  for (size_t n = from + 1; n < to; ++n) {
    if (x[n - 1] <= 0.0f && x[n] > 0.0f) {
      if (crossings == 0)
        first = n;

      last = n;
      ++crossings;
    }
  }

  if (crossings < 2)
    return 0.0;

  return (double)(crossings - 1) * sampleRate / (double)(last - first);
}

/// A single click at the start of an otherwise silent signal, for feeding an
/// effect.
Stereo impulse(size_t length, float amplitude = 1.0f) {
  Stereo s(length);
  s.l[0] = amplitude;
  s.r[0] = amplitude;
  return s;
}

Stereo tone(size_t length, double freq, double sampleRate,
            float amplitude = 0.25f) {
  Stereo s(length);

  for (size_t n = 0; n < length; ++n) {
    const auto v = (float)(amplitude * std::sin(6.283185307179586 * freq *
                                                (double)n / sampleRate));
    s.l[n] = v;
    s.r[n] = v;
  }

  return s;
}

} // namespace

/// The digital delay: what goes in comes back later and quieter and otherwise
/// unchanged. It differs from the other two machines in its topology, which
/// crosses every repeat to the other side, and in AGE, which is the converter
/// on the bar pointed at the loop.
void testDigitalEcho() {
  section("Digital echo");

  constexpr double sr = 48000.0;
  constexpr double kTwoPi = 6.283185307179586;

  const auto burst = [kTwoPi, sr](size_t length, double freq, size_t on) {
    Stereo s(length);

    for (size_t n = 0; n < on && n < length; ++n) {
      const auto ramp = std::min(1.0, (double)std::min(n, on - n) / 480.0);
      const auto v =
          (float)(0.5 * ramp * std::sin(kTwoPi * freq * (double)n / sr));
      s.l[n] = v;
      s.r[n] = v;
    }

    return s;
  };

  const auto levelAt = [sr](const std::vector<float> &x, size_t from, size_t to,
                            double hz) {
    return levelBetween(x, from, to, hz, sr);
  };

  const auto through = [&](float age, float time, float feedback) {
    DigitalEcho echo;
    echo.prepare(sr);

    EchoParams p;
    p.enabled = true;
    p.type = EchoType::Digital;
    p.mix = 1.0f;
    p.feedback = feedback;
    p.timeSeconds = time;
    p.age = age;

    auto s = burst((size_t)(2.2 * sr), 400.0, (size_t)(0.15 * sr));
    echo.process(s.l.data(), s.r.data(), (int)s.size(), p);

    return s;
  };

  // ---- a repeat is a copy --------------------------------------------------
  //
  // At zero wear, what comes back is the samples that went in, quieter by the
  // feedback and otherwise exact.
  {
    const auto s = through(0.0f, 0.3f, 0.5f);
    const auto delay = (size_t)(0.3 * sr);

    // The whole of it: the input is summed to the middle on the way in and the
    // feedback only applies to what crosses afterwards, so the first repeat is
    // as loud as what was played.
    double worst = 0.0;
    for (size_t n = 0; n < (size_t)(0.15 * sr); ++n) {
      const auto on = (size_t)(0.15 * sr);
      const auto went = 0.5 * std::sin(kTwoPi * 400.0 * (double)n / sr) *
                        std::min(1.0, (double)std::min(n, on - n) / 480.0);

      worst = std::max(worst, std::abs((double)s.l[n + delay] - went));
    }

    std::printf("  a repeat at no wear differs from what went in by %.7f at "
                "worst\n",
                worst);

    check(worst < 1.0e-6,
          "with nothing asked of AGE, a repeat is the samples that went in (" +
              std::to_string(worst) + ")");
  }

  // ---- and it crosses ------------------------------------------------------
  //
  // The input arrives in the middle and every repeat lands on the other side
  // from the one before it.
  {
    const auto s = through(0.0f, 0.3f, 0.7f);

    const auto energyIn = [&](const std::vector<float> &x, double at) {
      return rms(x, (size_t)(at * sr), (size_t)((at + 0.12) * sr));
    };

    const auto firstL = energyIn(s.l, 0.31), firstR = energyIn(s.r, 0.31);
    const auto secondL = energyIn(s.l, 0.61), secondR = energyIn(s.r, 0.61);

    std::printf("  the first repeat is %.4f left against %.4f right, the "
                "second %.4f against %.4f\n",
                firstL, firstR, secondL, secondR);

    check(firstL > firstR * 20.0,
          "the first repeat comes back on one side only (" +
              std::to_string(firstL / std::max(firstR, 1.0e-9)) + " times)");

    check(secondR > secondL * 20.0,
          "and the next one on the other (" +
              std::to_string(secondR / std::max(secondL, 1.0e-9)) + " times)");
  }

  // ---- and a tail has to reach silence -------------------------------------
  //
  // A quantiser inside a feedback loop has a fixed point: one step times a
  // feedback of a half rounds back up to one step, so the tail would sit at the
  // bottom bit. The wear is on the way out of the loop for that reason.
  {
    for (const auto feedback : {0.5f, 0.6f, 0.75f}) {
      DigitalEcho echo;
      echo.prepare(sr);

      EchoParams p;
      p.enabled = true;
      p.type = EchoType::Digital;
      p.mix = 1.0f;
      p.feedback = feedback;
      p.timeSeconds = 0.3f;
      p.age = 0.9f; // worn, which is where the fixed point was

      auto s = burst((size_t)(26.0 * sr), 400.0, (size_t)(0.15 * sr));
      echo.process(s.l.data(), s.r.data(), (int)s.size(), p);

      const auto late = rms(s.l, (size_t)(25.0 * sr), (size_t)(25.3 * sr));

      check(late < 1.0e-7,
            "at " + std::to_string((int)(feedback * 100.0f)) +
                "% feedback a worn tail reaches silence and stays there (" +
                std::to_string(late) + ")");
    }
  }

  // ---- what AGE does, which only this type can -----------------------------
  //
  // Bits and a rate, taken off the repeats and taken off again on every pass,
  // so a tail starts as the signal and ends as a memory of it.
  {
    const auto clean = through(0.0f, 0.3f, 0.7f);
    const auto rough = through(0.9f, 0.3f, 0.7f);

    // Everything apart from the note, which for a quantised and held copy is
    // a great deal and for a clean one is zero.
    const auto junkIn = [&](const Stereo &s, double at) {
      const auto from = (size_t)(at * sr), to = (size_t)((at + 0.12) * sr);
      const auto fundamental = levelAt(s.l, from, to, 400.0);

      double worst = 0.0;
      for (double hz = 700.0; hz < 9000.0; hz += 300.0)
        worst = std::max(worst, levelAt(s.l, from, to, hz));

      return worst / std::max(fundamental, 1.0e-9);
    };

    // Both on the left, which is where the first and third repeats land: the
    // second is on the other side and measuring it here would be measuring
    // silence.
    const auto cleanFirst = junkIn(clean, 0.31);
    const auto roughFirst = junkIn(rough, 0.31);
    const auto roughThird = junkIn(rough, 0.91);

    std::printf("  beside the note, a repeat carries %.5f of it clean and "
                "%.5f worn, and %.5f by the third pass\n",
                cleanFirst, roughFirst, roughThird);

    check(cleanFirst < 1.0e-4,
          "a clean repeat carries nothing beside the note (" +
              std::to_string(cleanFirst) + ")");

    check(roughFirst > cleanFirst * 100.0,
          "a worn one is unmistakably a worse copy (" +
              std::to_string(roughFirst) + ")");

    check(roughThird > roughFirst,
          "and every pass takes more off again (" + std::to_string(roughThird) +
              " against " + std::to_string(roughFirst) + ")");
  }
}

/// The bucket brigade, a delay type of its own beside tape.
///
/// A line of capacitors handing a charge along one clock tick at a time. What
/// makes it itself is that the clock has to slow down for a longer delay, so
/// the part is darker the further it is set, and that AGE brings three things
/// with it at once: more darkness, a line driven harder on every pass, and the
/// hiss its compander only partly hides.
void testBucketEcho() {
  section("Bucket brigade echo");

  constexpr double sr = 48000.0;
  constexpr double kTwoPi = 6.283185307179586;

  /// A short burst and then silence, which is what a delay is for.
  const auto burst = [kTwoPi, sr](size_t length, double freq, size_t on) {
    Stereo s(length);

    for (size_t n = 0; n < on && n < length; ++n) {
      const auto ramp = std::min(1.0, (double)std::min(n, on - n) / 480.0);
      const auto v =
          (float)(0.5 * ramp * std::sin(kTwoPi * freq * (double)n / sr));
      s.l[n] = v;
      s.r[n] = v;
    }

    return s;
  };

  const auto levelAt = [sr](const std::vector<float> &x, size_t from, size_t to,
                            double hz) {
    return levelBetween(x, from, to, hz, sr);
  };

  const auto through = [&](float age, float time, double freq) {
    BucketEcho bbd;
    bbd.prepare(sr);

    EchoParams p;
    p.enabled = true;
    p.type = EchoType::Bucket;
    p.mix = 1.0f;
    p.feedback = 0.45f;
    p.timeSeconds = time;
    p.age = age;

    auto s = burst((size_t)(2.5 * sr), freq, (size_t)(0.2 * sr));
    runBlocks(bbd, s, p);

    return s;
  };

  // ---- off, and another type, both leave the signal as it is ---------------
  {
    BucketEcho bbd;
    bbd.prepare(sr);

    EchoParams p;
    p.enabled = true;
    p.type = EchoType::Tape;
    p.mix = 1.0f;

    auto s = tone(4800, 440.0, sr);
    const auto before = s.l;
    runBlocks(bbd, s, p);

    bool identical = true;
    for (size_t n = 0; n < s.size(); ++n)
      identical &= exactly(s.l[n], before[n]);

    check(identical,
          "a patch asking for tape passes this one by without touching it");
  }

  // ---- the clock: further is darker ---------------------------------------
  //
  // The line holds what it holds, so a longer delay needs a slower clock, and
  // the filter has to come down with the clock.
  {
    const auto shortSet = through(0.0f, 0.12f, 2500.0);
    const auto longSet = through(0.0f, 0.9f, 2500.0);

    const auto shortRepeat =
        levelAt(shortSet.l, (size_t)(0.35 * sr), (size_t)(0.55 * sr), 2500.0);
    const auto longRepeat =
        levelAt(longSet.l, (size_t)(1.15 * sr), (size_t)(1.35 * sr), 2500.0);

    std::printf("  a 2.5 kHz repeat comes back at %.4f set to 120 ms and "
                "%.4f set to 900\n",
                shortRepeat, longRepeat);

    check(longRepeat < shortRepeat * 0.5,
          "a longer setting clocks slower and comes back darker (" +
              std::to_string(longRepeat / std::max(shortRepeat, 1.0e-9)) +
              " of it)");
  }

  // ---- what AGE does, which is three things -------------------------------
  {
    const auto neww = through(0.0f, 0.25f, 400.0);
    const auto old = through(1.0f, 0.25f, 400.0);

    const auto from = (size_t)(0.6 * sr), to = (size_t)(0.8 * sr);

    const auto newFundamental = levelAt(neww.l, from, to, 400.0);
    const auto oldFundamental = levelAt(old.l, from, to, 400.0);

    // Dirtier: the line clips inside the loop, so the repeat comes back with
    // a twelfth on it that the input lacks.
    const auto newThird = levelAt(neww.l, from, to, 1200.0) / newFundamental;
    const auto oldThird = levelAt(old.l, from, to, 1200.0) / oldFundamental;

    std::printf("  a repeat's twelfth: %.5f of it new, %.5f of it old\n",
                newThird, oldThird);

    check(oldThird > newThird * 3.0,
          "an old line drives the repeats into itself on every pass (" +
              std::to_string(oldThird / std::max(newThird, 1.0e-9)) +
              " times as much)");

    // Darker: on top of whatever the clock already costs.
    const auto bright = through(0.0f, 0.25f, 3000.0);
    const auto dull = through(1.0f, 0.25f, 3000.0);

    const auto brightRepeat = levelAt(bright.l, from, to, 3000.0);
    const auto dullRepeat = levelAt(dull.l, from, to, 3000.0);

    check(dullRepeat < brightRepeat * 0.6,
          "and takes more of the top off as well (" +
              std::to_string(dullRepeat / std::max(brightRepeat, 1.0e-9)) +
              " of it)");
  }

  // ---- and the first repeat matches the rest -------------------------------
  //
  // What comes out has to be what the line made of it, so the first repeat is
  // coloured like the rest. A clean first repeat followed by a dirty tail
  // would be a step.
  {
    const auto old = through(0.85f, 0.4f, 400.0);

    double previous = 0.0, worstStep = 0.0;

    for (int k = 1; k <= 4; ++k) {
      const auto from = (size_t)((0.4 * k + 0.02) * sr);
      const auto to = from + (size_t)(0.2 * sr);

      const auto fundamental = levelAt(old.l, from, to, 400.0);
      const auto twelfth = levelAt(old.l, from, to, 1200.0) / fundamental;
      const auto dB = 20.0 * std::log10(std::max(twelfth, 1.0e-9));

      if (k > 1)
        worstStep = std::max(worstStep, std::abs(dB - previous));

      previous = dB;
    }

    std::printf("  across four repeats the worst step in how driven they are "
                "is %.1f dB\n",
                worstStep);

    check(worstStep < 12.0,
          "every repeat has been through the line, including the first (" +
              std::to_string(worstStep) + " dB between neighbours)");
  }

  // ---- the hiss, which has to breathe with the signal ---------------------
  {
    const auto old = through(1.0f, 0.25f, 400.0);

    // Under the repeats, where the compander is open.
    const auto under = rms(old.l, (size_t)(0.6 * sr), (size_t)(0.8 * sr));

    // And long after they have gone, where it should have closed.
    const auto after = rms(old.l, (size_t)(2.2 * sr), (size_t)(2.5 * sr));

    std::printf("  the floor of an old line: %.6f under the repeats and "
                "%.6f once they are gone\n",
                under, after);

    check(after < under * 0.05,
          "the hiss goes when the repeats do (" +
              std::to_string(after / std::max(under, 1.0e-12)) + " of it)");

    // And silence on an idle patch, since the hiss is keyed to the signal.
    BucketEcho idle;
    idle.prepare(sr);

    EchoParams p;
    p.enabled = true;
    p.type = EchoType::Bucket;
    p.mix = 1.0f;
    p.age = 1.0f;

    Stereo silence((size_t)(1.0 * sr));
    runBlocks(idle, silence, p);

    check(rms(silence.l, 0, silence.size()) < 1.0e-9,
          "and a patch nobody is playing stays silent");
  }

  // ---- and the clock drifts, which is the pitch of the repeats breathing ---
  //
  // Most of the movement is shared between the sides, a vibrato a mono sum
  // keeps all of, so it is looked for in the pitch.
  {
    BucketEcho bbd;
    bbd.prepare(sr);

    EchoParams p;
    p.enabled = true;
    p.type = EchoType::Bucket;
    p.mix = 1.0f;
    p.feedback = 0.75f;
    p.timeSeconds = 0.3f;
    p.age = 0.2f;

    // Held long enough for the slowest of the three sweeps to go round twice.
    auto s = burst((size_t)(11.0 * sr), 400.0, (size_t)(0.25 * sr));
    runBlocks(bbd, s, p);

    /// The strongest frequency near 400 Hz in one window, to a fifth of a Hz.
    const auto pitchIn = [&](size_t from) {
      const auto to = from + (size_t)(0.35 * sr);
      double best = 400.0, most = 0.0;

      for (double hz = 396.0; hz <= 404.0; hz += 0.2) {
        const auto level = levelAt(s.l, from, to, hz);

        if (level > most) {
          most = level;
          best = hz;
        }
      }

      return best;
    };

    double lowest = 1.0e9, highest = 0.0;

    for (double at = 1.0; at < 9.0; at += 0.4) {
      const auto hz = pitchIn((size_t)(at * sr));
      lowest = std::min(lowest, hz);
      highest = std::max(highest, hz);
    }

    const auto cents = 1200.0 * std::log2(highest / lowest);

    std::printf("  the pitch of the repeats wanders across %.1f cents\n",
                cents);

    check(cents > 1.0, "the clock drifts enough to hear (" +
                           std::to_string(cents) + " cents)");

    check(cents < 25.0, "and not so much that it reads as a chorus (" +
                            std::to_string(cents) + " cents)");
  }

  // ---- two clocks, so the repeats spread apart -----------------------------
  {
    const auto s = through(0.3f, 0.25f, 400.0);

    double dot = 0.0, energyL = 0.0, energyR = 0.0;
    for (size_t n = (size_t)(0.6 * sr); n < (size_t)(1.6 * sr); ++n) {
      dot += (double)s.l[n] * (double)s.r[n];
      energyL += (double)s.l[n] * (double)s.l[n];
      energyR += (double)s.r[n] * (double)s.r[n];
    }

    const auto correlation =
        dot / std::sqrt(std::max(energyL * energyR, 1e-24));

    std::printf("  the two clocks leave the repeats at a correlation of "
                "%.2f\n",
                correlation);

    check(correlation < 0.97,
          "each side runs off its own clock, so the repeats have width (" +
              std::to_string(correlation) + ")");
  }
}

/// The tape echo: where the repeats land, a loop that stays bounded, what AGE
/// does to the top end, the motor and the saturation, and two tape paths that
/// each keep to their own side.
void testTapeEcho() {
  section("Tape echo");

  constexpr double sr = 48000.0;

  TapeEcho echo;
  echo.prepare(sr);

  EchoParams p;
  p.enabled = false;
  p.mix = 1.0f;

  {
    auto s = tone(4800, 440.0, sr);
    const auto before = s.l;
    runBlocks(echo, s, p);

    bool identical = true;
    for (size_t n = 0; n < s.size(); ++n)
      identical &= s.l[n] == before[n];

    check(identical, "switched off, the echo passes the signal untouched");
  }

  // ---- where the repeats land ----------------------------------------------
  p.enabled = true;
  p.timeSeconds = 0.25f;
  p.feedback = 0.6f;
  p.age = 0.0f;

  echo.reset();

  {
    auto s = impulse((size_t)(sr * 1.2));
    runBlocks(echo, s, p);

    const auto expected = (size_t)(0.25 * sr);
    size_t found = 0;
    double best = 0.0;

    for (size_t n = 10; n < (size_t)(0.4 * sr); ++n) {
      if (std::abs(s.l[n]) > best) {
        best = std::abs(s.l[n]);
        found = n;
      }
    }

    const auto errorMs =
        std::abs((double)found - (double)expected) * 1000.0 / sr;

    std::printf("  first repeat at %.1f ms, wanted %.1f ms\n",
                (double)found * 1000.0 / sr, 250.0);

    check(errorMs < 2.0, "the first repeat lands at the head distance");
    check(best > 0.5, "the first repeat carries the signal at full level");

    const auto first = peak(s.l, (size_t)(0.2 * sr), (size_t)(0.3 * sr));
    const auto second = peak(s.l, (size_t)(0.45 * sr), (size_t)(0.55 * sr));
    const auto third = peak(s.l, (size_t)(0.7 * sr), (size_t)(0.8 * sr));

    check(second < first && third < second, "the repeats fall away");
    check(second > 0.2 * first, "feedback at 60% is still clearly audible");
  }

  // ---- the loop must stay bounded, however new the machine is --------------
  {
    echo.reset();

    p.feedback = 0.95f;
    p.mix = 1.0f;
    p.timeSeconds = 0.12f;
    p.age = 0.0f; // zero character compression, so only the backstop is left

    auto s = tone((size_t)(sr * 20.0), 220.0, sr, 0.7f);
    runBlocks(echo, s, p);

    check(allFinite(s), "the loop stays finite at maximum feedback");
    check(peak(s.l, 0, s.size()) < 2.0,
          "the loop stays bounded at maximum feedback (peak " +
              std::to_string(peak(s.l, 0, s.size())) + ")");
  }

  // ---- age: the top end it hands back --------------------------------------
  {
    const auto measure = [&](float age) {
      echo.reset();

      EchoParams e;
      e.enabled = true;
      e.mix = 1.0f;
      e.timeSeconds = 0.1f;
      e.feedback = 0.8f;
      e.age = age;

      // A click carries every frequency, so what comes back says what the loop
      // did to the top end.
      auto s = impulse((size_t)(sr * 2.0));
      runBlocks(echo, s, e);

      std::vector<float> tail(s.l.begin() + (size_t)(sr * 0.9), s.l.end());

      return bandMagnitude(tail, 4000.0, 9000.0, sr) /
             std::max(1.0e-9, bandMagnitude(tail, 200.0, 600.0, sr));
    };

    const auto worn = measure(1.0f);
    const auto fresh = measure(0.0f);

    std::printf("  high to low after ~10 passes: worn %.4f, new %.4f\n", worn,
                fresh);

    check(fresh > worn * 4.0,
          "a worn machine loses the top end and a new one keeps it");
  }

  // ---- age: how steady the motor is ----------------------------------------
  {
    const auto wander = [&](float age) {
      echo.reset();

      EchoParams e;
      e.enabled = true;
      e.mix = 1.0f;
      e.timeSeconds = 0.5f;
      e.feedback = 0.0f;
      e.age = age;

      auto s = tone((size_t)(sr * 4.0), 1000.0, sr);
      runBlocks(echo, s, e);

      double lowest = 1.0e9, highest = 0.0;

      for (int w = 0; w < 12; ++w) {
        const auto from = (size_t)(sr * (1.0 + 0.2 * w));
        const auto f =
            crossingFrequency(s.l, from, from + (size_t)(sr * 0.2), sr);

        lowest = std::min(lowest, f);
        highest = std::max(highest, f);
      }

      return (highest - lowest) / 1000.0;
    };

    const auto fresh = wander(0.0f);
    const auto worn = wander(1.0f);

    std::printf("  pitch swing of the repeats: new %.4f%%, worn %.2f%%\n",
                fresh * 100.0, worn * 100.0);

    check(fresh < 0.002, "a new machine holds the pitch of its repeats");
    check(worn > 0.004, "a worn one wanders audibly");
  }

  // ---- age: how hard the tape leans over -----------------------------------
  {
    const auto compression = [&](float age) {
      echo.reset();

      EchoParams e;
      e.enabled = true;
      e.mix = 1.0f;
      e.timeSeconds = 0.15f;
      e.feedback = 0.85f;
      e.age = age;

      // Loud enough that a worn machine has something to lean on.
      auto s = impulse((size_t)(sr * 1.2), 0.95f);
      runBlocks(echo, s, e);

      const auto first = peak(s.l, (size_t)(0.1 * sr), (size_t)(0.2 * sr));
      const auto second = peak(s.l, (size_t)(0.25 * sr), (size_t)(0.35 * sr));

      return second / std::max(1.0e-9, first);
    };

    const auto fresh = compression(0.0f);
    const auto worn = compression(1.0f);

    std::printf("  second repeat against the first: new %.3f, worn %.3f\n",
                fresh, worn);

    check(fresh > worn * 1.05,
          "a worn machine compresses what goes round and a new one does not");
  }

  // ---- two tape paths, each with its own motor -----------------------------
  //
  // A centred source is the case that matters, since almost everything this
  // thing is fed will be. Two independent motors have to pull the two repeats
  // apart even though the same signal went into both.
  {
    EchoParams e;
    e.enabled = true;
    e.mix = 1.0f;
    e.timeSeconds = 0.2f;
    e.feedback = 0.7f;

    // A worn machine: the wander follows AGE, so this is where the doubling
    // lives.
    e.age = 0.8f;

    echo.reset();
    auto worn = impulse((size_t)(sr * 2.0));
    runBlocks(echo, worn, e);

    // How far apart the two sides have drifted, against how loud they are.
    const auto from = (size_t)(0.15 * sr), to = worn.l.size();

    double difference = 0.0, loudest = 0.0;
    for (auto n = from; n < to; ++n) {
      difference =
          std::max(difference, std::abs((double)worn.l[n] - worn.r[n]));
      loudest = std::max(loudest, std::abs((double)worn.l[n]));
    }

    std::printf("  worn, centred source: sides differ by %.3f against a %.3f "
                "signal\n",
                difference, loudest);

    check(difference > 0.3 * loudest,
          "two motors pull the repeats apart on a centred source (" +
              std::to_string(difference / std::max(1.0e-9, loudest)) + ")");

    // How far apart the two sides have come, on a sustained tone where the
    // repeats overlap. With an impulse any timing difference makes two sharp
    // repeats miss each other completely, so it would read the same at every
    // wear.
    const auto correlationAt = [&](float wear) {
      echo.reset();

      EchoParams tone = e;
      tone.age = wear;

      Stereo s((size_t)(sr * 3.0));
      for (size_t n = 0; n < s.l.size(); ++n)
        s.l[n] = s.r[n] = 0.4f * std::sin(6.2831853 * 440.0 * (double)n / sr);

      runBlocks(echo, s, tone);

      double ll = 0.0, rr = 0.0, lr = 0.0;
      for (auto n = (size_t)(2.0 * sr); n < s.l.size(); ++n) {
        ll += (double)s.l[n] * s.l[n];
        rr += (double)s.r[n] * s.r[n];
        lr += (double)s.l[n] * s.r[n];
      }

      return lr / std::max(1.0e-12, std::sqrt(ll * rr));
    };

    // Zero wear holds speed exactly, so the two paths wander by the same zero
    // and the repeat is mono. The panel's floor keeps the knob above that.
    check(std::abs(correlationAt(0.0f) - 1.0) < 1.0e-6,
          "a perfect transport would put the repeat back in mono");

    const auto atFloor = correlationAt(TapeEcho::kMinAge);

    // The floor is where the knob reads 0, so these are the two ends of the
    // travel plus a point part way up. The readme quotes them.
    const auto partWayUp =
        TapeEcho::kMinAge + 0.13f * (1.0f - TapeEcho::kMinAge);

    std::printf("  channel correlation: %.3f at the bottom of the AGE knob, "
                "%.3f at 13 %%, %.3f at the top\n",
                atFloor, correlationAt(partWayUp), correlationAt(1.0f));

    // Which is the reason for the floor: the least worn setting available has
    // to be doubled already.
    check(atFloor < 0.9,
          "the lowest AGE the panel allows is already doubled (" +
              std::to_string(atFloor) + ")");

    check(atFloor > 0.4, "but not so far that the floor is a chorus (" +
                             std::to_string(atFloor) + ")");
  }

  // ---- each side stays on its side ------------------------------------------
  //
  // Each side runs on its own, so a repeat comes back where it went out and
  // the panning the mixer dialled in survives into the echo.
  {
    EchoParams e;
    e.enabled = true;
    e.mix = 1.0f;
    e.timeSeconds = 0.2f;
    e.feedback = 0.7f;
    e.age = 0.6f;

    echo.reset();

    Stereo s((size_t)(sr * 1.2));
    s.l[100] = 1.0f; // left only, right silent

    runBlocks(echo, s, e);

    const auto from = (size_t)(0.15 * sr);
    const auto leftEcho = peak(s.l, from, s.l.size());
    const auto rightEcho = peak(s.r, from, s.r.size());

    std::printf("  left-only source: repeats L %.3f R %.3f\n", leftEcho,
                rightEcho);

    check(leftEcho > 0.1, "a repeat comes back on the side it went out on");

    check(rightEcho < 1.0e-6, "and nothing crosses to the other (" +
                                  std::to_string(rightEcho) + ")");
  }
}

/// The VCO's mixer, which clips its negative half 2.44 times sooner than its
/// positive half.
///
/// Read through the bus at a level far past both rails, where the swing from
/// top to bottom has to be the two rails together. The bus is AC-coupled, so a
/// lopsided clip moves the whole wave by what it rectifies, and keeps its
/// swing. Then at a level between the two rails, where only the negative half
/// is clipped, so the wave has to come out taller than it is deep, and with an
/// octave on it that only an uneven clip gives.
void testVcoMixer() {
  section("VCO mixer");

  constexpr double kTwoPi = 6.283185307179586;
  constexpr double sr = 48000.0, f = 200.0;
  constexpr int n = 48000;

  const auto amount = (float)BusDrive::amountFor(Character::Vco);
  const double drive = (double)amount * 2.0;
  const double up = (2.0 / 3.0) / drive;
  const double down = up / kVcoMixerMismatch;

  const auto through = [&](double amplitude) {
    std::vector<float> l((size_t)n), r((size_t)n);

    for (int i = 0; i < n; ++i)
      l[(size_t)i] = r[(size_t)i] =
          (float)(amplitude * std::sin(kTwoPi * f * (double)i / sr));

    BusDrive bus;
    bus.prepare(sr);
    bus.process(l.data(), r.data(), n, Character::Vco, amount);

    // The second half, once the coupling has settled.
    return std::vector<float>(l.begin() + n / 2, l.end());
  };

  const auto far = through(20.0 * up);
  const auto [lo, hi] = std::minmax_element(far.begin(), far.end());
  const double swing = (double)*hi - (double)*lo;

  std::printf("  far past both rails: swing %.4f, the rails %.4f and %.4f add "
              "to %.4f\n",
              swing, up, down, up + down);

  // The half-band filters ring a little on the corners of a wave clipped this
  // hard, which comes to about 3% on top of the rails.
  check(std::abs(swing / (up + down) - 1.0) < 0.05,
        "driven far past both rails, the swing is the two rails together");

  const auto between = through(0.5 * (up + down));
  const auto [low, high] = std::minmax_element(between.begin(), between.end());

  double re1 = 0.0, im1 = 0.0, re2 = 0.0, im2 = 0.0;

  for (size_t i = 0; i < between.size(); ++i) {
    const double t = (double)(i + n / 2) / sr;
    re1 += (double)between[i] * std::cos(kTwoPi * f * t);
    im1 += (double)between[i] * std::sin(kTwoPi * f * t);
    re2 += (double)between[i] * std::cos(2.0 * kTwoPi * f * t);
    im2 += (double)between[i] * std::sin(2.0 * kTwoPi * f * t);
  }

  const double octave =
      20.0 * std::log10(std::hypot(re2, im2) / std::hypot(re1, im1));

  std::printf("  between the rails: %.4f up, %.4f down, octave %.1f dB\n",
              (double)*high, -(double)*low, octave);

  check(*high > -*low,
        "between the rails, the negative half is the one that clips");
  check(octave > -30.0, "and the lopsided clip puts an octave on the note");
}

/// The 6581's bus bow runs out of room and flattens past what the chip was
/// measured over. A 50 Hz swing far past both edges is read against the same
/// swing at the edges: the crest must hold where the top was reached, and the
/// trough must stop at the rail. Read within a cycle, since the AC-coupled bus
/// moves the whole wave by what an uneven curve rectifies.
void testSidBusRunsOutOfRoom() {
  section("6581 bus, out of room past the measured range");

  constexpr double kTwoPi = 6.283185307179586;
  constexpr double sr = 48000.0, f = 50.0, amplitude = 24.0;
  constexpr int n = 48000;

  const auto amount = (float)BusDrive::amountFor(Character::Sid);
  const double d =
      (double)amount * 2.0 * kSidMixQuadratic / kBusReferenceAmplitude;

  std::vector<float> l((size_t)n), r((size_t)n);

  const auto input = [&](int i) {
    return amplitude * std::sin(kTwoPi * f * (double)i / sr);
  };

  for (int i = 0; i < n; ++i)
    l[(size_t)i] = r[(size_t)i] = (float)input(i);

  BusDrive bus;
  bus.prepare(sr);
  bus.process(l.data(), r.data(), n, Character::Sid, amount);

  // Each quarter cycle the input rises from where the top is reached, u = 1,
  // to the crest, and each falls from where the negative rail is reached,
  // u = -2, to the trough. How far the output moves the wrong way over that
  // stretch, from where it was when the stretch began, is the whole question.
  double crestDrop = 0.0, troughDrop = 0.0;
  bool inCrest = false, inTrough = false;
  double crestFrom = 0.0, troughFrom = 0.0;

  for (int i = n / 2; i < n - BusDrive::kLatency; ++i) {
    const double x = input(i), before = input(i - 1);
    const double out = (double)l[(size_t)(i + BusDrive::kLatency)];

    const bool crest = x > 1.0 / d && x > before;
    const bool trough = x < -2.0 / d && x < before;

    if (crest && !inCrest)
      crestFrom = out;
    if (trough && !inTrough)
      troughFrom = out;

    inCrest = crest;
    inTrough = trough;

    if (crest)
      crestDrop = std::max(crestDrop, crestFrom - out);
    if (trough)
      troughDrop = std::max(troughDrop, troughFrom - out);
  }

  std::printf("  past the edges: the crest falls back by %.3f, the trough "
              "goes on by %.3f, against a top of %.3f\n",
              crestDrop, troughDrop, 0.5 / d);

  // A held top still sags about half a unit over the 4 ms it is held, since the
  // AC coupling lets a flat stretch drift. A parabola left to itself falls back
  // by 27 here and runs on by 45, so the bounds tell the two apart.
  check(crestDrop < 1.0,
        "pushed past the top of the bow, the positive half holds instead "
        "of turning back");
  check(troughDrop < 1.0,
        "and past the rail the negative half holds instead of bending on");
}

/// The bus keeps the brightness of what passes through it. The curve's
/// antialiasing is a low pass of its own, and the filter that brings the rate
/// back down lifts the top to undo it. Read as rms over whole seconds, since a
/// sine's sample peaks can miss its real peak by 3 dB.
void testBusDriveIsFlat() {
  section("Bus drive, flat to the top");

  constexpr double kTwoPi = 6.283185307179586;

  double worst = 0.0;

  for (double sr : {44100.0, 48000.0, 96000.0}) {
    const int n = (int)(2.0 * sr);

    for (double f : {1000.0, 5000.0, 9000.0, 12000.0, 15000.0}) {
      std::vector<float> l((size_t)n), r((size_t)n);

      for (int i = 0; i < n; ++i)
        l[(size_t)i] = r[(size_t)i] =
            (float)(0.001 * std::sin(kTwoPi * f * (double)i / sr));

      BusDrive bus;
      bus.prepare(sr);
      bus.process(l.data(), r.data(), n, Character::Valve, 1.0f);

      double in = 0.0, out = 0.0;

      for (int i = n / 2; i < n; ++i) {
        const double x = 0.001 * std::sin(kTwoPi * f * (double)i / sr);
        in += x * x;
        out += (double)l[(size_t)i] * (double)l[(size_t)i];
      }

      worst = std::max(worst, std::abs(10.0 * std::log10(out / in)));
    }
  }

  check(worst < 0.3, "a quiet signal comes through within 0.3 dB from 1 to "
                     "15 kHz at 44.1, 48 and 96 kHz (" +
                         std::to_string(worst) + " dB out at the worst)");

  // The lift also lifts what the curve makes above the old Nyquist before the
  // filter takes it out, so what folds back is checked as well: a 3.1 kHz
  // partial at 80% through the hardest knee, and the loudest thing below
  // 20 kHz apart from its harmonics.
  {
    constexpr double sr = 48000.0, f0 = 3100.0;
    constexpr int kN = 96000, kW = 48000;

    std::vector<float> l((size_t)kN), r((size_t)kN);

    for (int i = 0; i < kN; ++i)
      l[(size_t)i] = r[(size_t)i] =
          (float)(0.8 * std::sin(kTwoPi * f0 * (double)i / sr));

    BusDrive bus;
    bus.prepare(sr);
    bus.process(l.data(), r.data(), kN, Character::Opamp, 1.0f);

    const auto at = [&l, kTwoPi, sr, kN, kW](double f) {
      std::complex<double> c{};

      for (int i = 0; i < kW; ++i)
        c += (double)l[(size_t)(kN - kW + i)] *
             std::polar(1.0, -kTwoPi * f * (double)i / sr);

      return std::abs(c) * 2.0 / (double)kW;
    };

    const double partial = at(f0);
    double folded = 0.0;

    for (int k = 20; k < 20000; k += 10) {
      const double nearest = std::round((double)k / f0) * f0;

      if (std::abs((double)k - nearest) < 50.0)
        continue;

      folded = std::max(folded, at((double)k));
    }

    const double db = 20.0 * std::log10(folded / partial);

    std::printf("  the hardest knee folds nothing below 20 kHz louder than "
                "%.1f dB\n",
                db);

    check(db < -85.0,
          "and nothing it folds back below 20 kHz comes near hearing (" +
              std::to_string(db) + " dB)");
  }
}

/// Every sample stays on the wave the bus is shaping. The antialiasing divides
/// a change in the curve's antiderivative by the change in the input, so any
/// jump in the antiderivative becomes a spike on the sample that crosses it,
/// largest near the top of a wave.
///
/// Each sample is checked against the one its four neighbours predict, which
/// for a smooth wave is close to exact and for a one-sample dip is the depth of
/// the dip. Loud enough to drive every curve deep into its bend, at a low note
/// so that the samples near each peak are close together.
void testBusDriveIsSmooth() {
  section("Bus drive, sample by sample");

  constexpr double sr = 48000.0;
  constexpr double kTwoPi = 6.283185307179586;
  constexpr size_t kSettle = 4800;
  constexpr size_t kLength = 48000;

  double worstOverall = 0.0;

  for (auto c :
       {Character::Rail, Character::Diode, Character::Valve, Character::Opamp,
        Character::Wheel, Character::Pd, Character::Sid}) {
    double worst = 0.0, worstLevel = 0.0;

    // In fine steps, since a fault can sit at one level with every level either
    // side of it clean.
    for (double level = 0.25; level <= 6.0; level += 0.05) {
      std::vector<float> l(kLength), r(kLength);

      for (size_t n = 0; n < kLength; ++n)
        l[n] = r[n] = (float)(level * std::sin(kTwoPi * 65.4 * (double)n / sr));

      BusDrive bus;
      bus.prepare(sr);
      bus.process(l.data(), r.data(), (int)kLength, c,
                  (float)BusDrive::amountFor(c));

      for (size_t n = kSettle; n + 2 < kLength; ++n) {
        const double predicted = (-(double)l[n - 2] + 4.0 * (double)l[n - 1] +
                                  4.0 * (double)l[n + 1] - (double)l[n + 2]) /
                                 6.0;
        const double off = std::abs((double)l[n] - predicted);

        if (off > worst) {
          worst = off;
          worstLevel = level;
        }
      }
    }

    std::printf("  %-7s worst sample %.1e off its neighbours, at level %.2f\n",
                characterName(c), worst, worstLevel);

    worstOverall = std::max(worstOverall, worst);
  }

  // Above zero, since Op-amp's curve meets its rail at a sharp bend, which
  // comes to about 3e-5, and the measured valve's knee is sharper still, about
  // 1.1e-4 at the top of this range. Both grow steadily with level, where a
  // fault would stand out at one level.
  check(worstOverall < 1.5e-4,
        "no sample stands off the wave at any level the bus is driven to (" +
            std::to_string(worstOverall) + " at the worst)");

  // ---- switching into a curve ----------------------------------------------
  //
  // A character with a straight line for a curve, or the lamp, passes the
  // samples through. The first block on a curve after it must carry on from
  // them, with its filters already holding them.
  constexpr int kBlock = 512;
  constexpr size_t kSwitch = 8 * kBlock;

  for (auto from : {Character::Pure, Character::Bulb}) {
    std::vector<float> l(kLength), r(kLength);

    for (size_t n = 0; n < kLength; ++n)
      l[n] = r[n] = (float)(0.5 * std::sin(kTwoPi * 220.0 * (double)n / sr));

    BusDrive bus;
    bus.prepare(sr);

    for (size_t at = 0; at < kLength; at += kBlock) {
      const auto c = at < kSwitch ? from : Character::Rail;
      bus.process(l.data() + at, r.data() + at,
                  (int)std::min((size_t)kBlock, kLength - at), c,
                  (float)BusDrive::amountFor(c));
    }

    double worst = 0.0;

    for (size_t n = kSwitch - 64; n < kSwitch + 256; ++n) {
      const double predicted = (-(double)l[n - 2] + 4.0 * (double)l[n - 1] +
                                4.0 * (double)l[n + 1] - (double)l[n + 2]) /
                               6.0;
      worst = std::max(worst, std::abs((double)l[n] - predicted));
    }

    std::printf("  from %s into Rail: worst sample %.1e off its neighbours\n",
                characterName(from), worst);

    check(worst < 0.01, std::string("switching from ") + characterName(from) +
                            " into a curve does not drop out (" +
                            std::to_string(worst) + ")");
  }
}

/// The bus the whole series is summed onto, the one place two partials meet.
/// Off means off, it costs the same latency either way, a quiet signal passes
/// straight, a loud one bends in each circuit's own way, and two partials make
/// sum and difference tones that only the bus makes in the instrument.
void testBusDrive() {
  section("Bus drive");

  constexpr double sr = 48000.0;
  constexpr double kTwoPi = 6.283185307179586;
  constexpr size_t kSettle = 24000; ///< past the DC blocker's own transient
  constexpr size_t kWindow = 16384;

  /// Amplitude at one frequency, windowed, since the question is always whether
  /// a partial is present and how loud.
  const auto levelAt = [sr](const std::vector<float> &x, double hz) {
    return levelBetween(x, 0, x.size(), hz, sr);
  };

  const auto through = [kTwoPi, sr, kSettle,
                        kWindow](const std::vector<double> &hz, double each,
                                 Character c, float amount) {
    std::vector<float> l(kSettle + kWindow), r(l.size());

    for (size_t n = 0; n < l.size(); ++n) {
      double s = 0.0;
      for (const auto f : hz)
        s += each * std::sin(kTwoPi * f * (double)n / sr);

      l[n] = r[n] = (float)s;
    }

    BusDrive bus;
    bus.prepare(sr);
    bus.process(l.data(), r.data(), (int)l.size(), c, amount);

    return std::vector<float>(l.begin() + (long)kSettle, l.end());
  };

  const auto dB = [](double x, double against) {
    return 20.0 * std::log10(std::max(x, 1.0e-12) / against);
  };

  // ---- the bottom of the knob ----------------------------------------------
  //
  // The curve is normalised by dividing by the drive, so at little drive the
  // arithmetic is the difference of two nearly equal numbers. It still has to
  // come through at unity.
  {
    for (const auto amount : {0.001f, 0.01f, 0.1f}) {
      const auto x = through({1000.0}, 0.8, Character::Valve, amount);
      const auto level = dB(levelAt(x, 1000.0), 0.8);

      check(std::abs(level) < 0.1,
            "at an amount of " + std::to_string(amount) +
                " a partial still comes through at the level it went in (" +
                std::to_string(level) + " dB)");
    }
  }

  // ---- and turning it while it is playing ----------------------------------
  //
  // The antiderivative belongs to a curve. Carried across a block boundary
  // while the drive moves, it would divide the difference of two different
  // functions by the step between two samples, one spike per block for as long
  // as the knob moves.
  {
    constexpr int kBlock = 64;
    constexpr int kBlocks = 300;

    std::vector<float> l(kBlock * kBlocks), r(l.size());

    for (size_t n = 0; n < l.size(); ++n)
      l[n] = r[n] = (float)(0.8 * std::sin(kTwoPi * 1000.0 * (double)n / sr));

    double cleanStep = 0.0;
    for (size_t n = 1; n < l.size(); ++n)
      cleanStep =
          std::max(cleanStep, std::abs((double)l[n] - (double)l[n - 1]));

    BusDrive bus;
    bus.prepare(sr);

    // A drag from a third of the way up down to almost zero, with the lane
    // jumping between two distant values every few blocks on the way. A host
    // sends both: a lane being written is smooth and a lane being read back is
    // steps.
    for (int b = 0; b < kBlocks; ++b) {
      auto amount = 0.3f - 0.299f * ((float)b / (float)(kBlocks - 1));

      if (b % 7 == 0)
        amount = 0.001f;
      else if (b % 11 == 0)
        amount = 0.3f;

      bus.process(l.data() + b * kBlock, r.data() + b * kBlock, kBlock,
                  Character::Valve, amount);
    }

    double peak = 0.0, step = 0.0;
    bool finite = true;

    for (size_t n = 0; n < l.size(); ++n) {
      finite &= std::isfinite(l[n]);
      peak = std::max(peak, std::abs((double)l[n]));

      if (n > 0)
        step = std::max(step, std::abs((double)l[n] - (double)l[n - 1]));
    }

    std::printf("  dragged from 30%% to nothing while sounding: peak %.4f, "
                "biggest sample step %.5f against %.5f in the signal\n",
                peak, step, cleanStep);

    check(finite, "a moving amount produces nothing but numbers");

    check(peak < 0.85, "and nothing louder than what went in (" +
                           std::to_string(peak) + ")");

    check(step < cleanStep * 1.5,
          "with no step between samples the waveform did not already have (" +
              std::to_string(step) + " against " + std::to_string(cleanStep) +
              ")");
  }

  // ---- off means off -------------------------------------------------------
  {
    const auto slewOff = through({1000.0}, 0.5, Character::Opamp, 0.0f);
    const auto quiet = through({1000.0}, 0.5, Character::Valve, 0.0f);
    const auto pure = through({1000.0}, 0.5, Character::Pure, 1.0f);
    const auto raw = through({1000.0}, 0.5, Character::Pure, 0.0f);

    bool sameOff = quiet.size() == raw.size(), samePure = sameOff;
    for (size_t i = 0; i < raw.size(); ++i) {
      sameOff &= exactly(quiet[i], raw[i]);
      samePure &= exactly(pure[i], raw[i]);
    }

    bool sameSlew = slewOff.size() == raw.size();
    for (size_t i = 0; i < raw.size(); ++i)
      sameSlew &= exactly(slewOff[i], raw[i]);

    check(sameOff, "an amount of zero leaves every sample exactly as it was");

    check(sameSlew, "for the rate limit as much as for the curves");

    check(samePure,
          "and so does Pure at any amount, which is the oscillator that is not "
          "a circuit");
  }

  // ---- and it is late by exactly as much either way ------------------------
  //
  // The stage runs at twice the rate, through a half-band filter on the way up
  // and another on the way down. A bypassed stage costs the same through a
  // plain delay, so the plugin's latency is the same for every character.
  {
    constexpr size_t kN = 2048;

    std::vector<float> in(kN);
    for (size_t n = 0; n < kN; ++n)
      in[n] = (float)(0.7 * std::sin(kTwoPi * 300.0 * (double)n / sr) +
                      0.2 * std::sin(kTwoPi * 1100.0 * (double)n / sr));

    const auto after = [&in, sr](Character c, float amount) {
      auto l = in;
      auto r = in;

      BusDrive bus;
      bus.prepare(sr);
      bus.process(l.data(), r.data(), (int)l.size(), c, amount);

      return l;
    };

    // Bypassed, where it can be exact: the samples that arrived, handed back
    // untouched and merely late.
    const auto idle = after(Character::Pure, 1.0f);

    bool exactlyLate = true;
    for (size_t n = BusDrive::kLatency; n < kN; ++n)
      exactlyLate &= exactly(idle[n], in[n - BusDrive::kLatency]);

    check(exactlyLate,
          "a stage with nothing to do hands every sample back unchanged, " +
              std::to_string(BusDrive::kLatency) + " samples later");

    // And working, where it is close and in the same place. A tenth of the
    // way up leaves the curve within a whisker of a straight line, so what is
    // left to see is the filters and where they put things.
    const auto working = after(Character::Valve, 0.1f);

    // Asked as "which lag fits best", because a working curve is meant to
    // change the wave and would muddy "how close is it at this lag" with its
    // own answer. Half a sample out and the neighbouring lag would win.
    const auto misfitAt = [&](int lag) {
      double sum = 0.0;

      for (size_t n = (size_t)lag + Halfband::kTaps; n < kN; ++n) {
        const auto d = (double)working[n] - (double)in[n - (size_t)lag];
        sum += d * d;
      }

      return std::sqrt(sum);
    };

    const auto early = misfitAt(BusDrive::kLatency - 1);
    const auto onTime = misfitAt(BusDrive::kLatency);
    const auto late = misfitAt(BusDrive::kLatency + 1);

    std::printf("  against the wave that went in, a sample early fits %.2f, "
                "on time %.2f, a sample late %.2f\n",
                early, onTime, late);

    check(onTime < early && onTime < late,
          "and one with work to do comes back at the same latency rather "
          "than near it");
  }

  // ---- a quiet signal passes as if the stage were absent -------------------
  //
  // The curve is a straight line through the origin and only bends where a
  // sample is big. That is what makes this reactive to the mix with the
  // samples themselves as the only measure.
  {
    const auto soft = through({1000.0}, 0.02, Character::Valve, 1.0f);
    const auto level = levelAt(soft, 1000.0);

    std::printf("  at 2%% of full scale: level %+.3f dB, second harmonic "
                "%.1f dB\n",
                dB(level, 0.02), dB(levelAt(soft, 2000.0), level));

    check(std::abs(dB(level, 0.02)) < 0.1,
          "a quiet partial comes through at the level it went in (" +
              std::to_string(dB(level, 0.02)) + " dB)");

    check(dB(levelAt(soft, 2000.0), level) < -35.0,
          "with next to nothing on it (" +
              std::to_string(dB(levelAt(soft, 2000.0), level)) + " dB)");
  }

  // ---- a loud one does ------------------------------------------------------
  //
  // A quarter of full scale at the full amount, loud enough to bend and still
  // below the measured valve's knee, past which a twelfth leads.
  {
    const auto loud = through({1000.0}, 0.25, Character::Valve, 1.0f);
    const auto level = levelAt(loud, 1000.0);
    const auto second = dB(levelAt(loud, 2000.0), level);
    const auto third = dB(levelAt(loud, 3000.0), level);

    std::printf("  at 25%% of full scale: second harmonic %.1f dB, third "
                "%.1f dB\n",
                second, third);

    check(second > -30.0, "a loud partial arrives with an octave on it (" +
                              std::to_string(second) + " dB)");

    check(second > third,
          "and more of that than of the twelfth, which is what a triode does "
          "rather than what a rail does");
  }

  // ---- and each circuit bends it its own way -------------------------------
  //
  // A limit that treats both halves of the wave alike gives odd harmonics
  // alone, and an uneven one gives the octave as well. That is the difference
  // between a rail and the other two.
  {
    struct Reading {
      const char *name;
      Character c;
      double second, third, asymmetry;
    };

    std::vector<Reading> readings;

    for (const auto c : {Character::Rail, Character::Diode, Character::Valve}) {
      const auto x = through({1000.0}, 0.8, c, 1.0f);
      const auto level = levelAt(x, 1000.0);

      double high = 0.0, low = 0.0;
      for (const auto s : x) {
        high = std::max(high, (double)s);
        low = std::min(low, (double)s);
      }

      readings.push_back({characterName(c), c, dB(levelAt(x, 2000.0), level),
                          dB(levelAt(x, 3000.0), level),
                          std::abs(high + low) / high});
    }

    for (const auto &r : readings)
      std::printf("  %-7s octave %6.1f dB, twelfth %6.1f dB, halves differ by "
                  "%.1f%%\n",
                  r.name, r.second, r.third, 100.0 * r.asymmetry);

    check(readings[0].second < readings[0].third - 30.0,
          "a rail gives a twelfth and no octave worth the name (" +
              std::to_string(readings[0].second) + " against " +
              std::to_string(readings[0].third) + " dB)");

    check(readings[0].asymmetry < 0.01,
          "and leaves the two halves of the wave as it found them (" +
              std::to_string(100.0 * readings[0].asymmetry) + "%)");

    check(readings[1].second < readings[1].third - 15.0,
          "the measured diode pair is nearly matched, so it gives a twelfth "
          "with the octave far under it (" +
              std::to_string(readings[1].second) + " against " +
              std::to_string(readings[1].third) + " dB)");

    check(readings[1].asymmetry > 0.02,
          "because it rounds one half of the wave more than the other (" +
              std::to_string(100.0 * readings[1].asymmetry) + "%)");

    // Below its knee the valve is a square law, which leans one half of the
    // wave rather than rounding both.
    const auto quiet = through({1000.0}, 0.1, Character::Valve, 1.0f);
    const auto quietLevel = levelAt(quiet, 1000.0);
    const auto quietSecond = dB(levelAt(quiet, 2000.0), quietLevel);
    const auto quietThird = dB(levelAt(quiet, 3000.0), quietLevel);

    check(quietSecond > quietThird + 20.0,
          "and a valve below its knee leads with the octave, which is the one "
          "that leans rather than rounding (" +
              std::to_string(quietSecond) + " against " +
              std::to_string(quietThird) + " dB)");
  }

  // ---- and the op-amp gives way at a corner --------------------------------
  //
  // An amplifier with feedback around it holds a straight line until it reaches
  // the rail and then stops, so it has a harder knee than the others and a
  // spectrum that reaches further up. Like the other three it is a curve, so it
  // does the same thing wherever on the keyboard it is played. The figures are
  // in BusDrive.cpp.
  {
    const auto readingOf = [&](Character c, double hz, float amount) {
      const auto x = through({hz}, 0.8, c, amount);
      const auto level = levelAt(x, hz);

      return std::array<double, 3>{dB(levelAt(x, 2.0 * hz), level),
                                   dB(levelAt(x, 3.0 * hz), level),
                                   dB(levelAt(x, 5.0 * hz), level)};
    };

    const auto rail = readingOf(Character::Rail, 1000.0, 1.0f);
    const auto opamp = readingOf(Character::Opamp, 1000.0, 1.0f);

    std::printf("  at the same amount, a rail reaches %.1f dB at its fifth "
                "harmonic and an op-amp %.1f\n",
                rail[2], opamp[2]);

    check(opamp[0] < opamp[1] - 30.0,
          "an op-amp clips both halves alike, so it has no octave either (" +
              std::to_string(opamp[0]) + " dB)");

    check(opamp[2] - opamp[1] > rail[2] - rail[1] + 3.0,
          "and carries more of its spectrum further up than a rail does, "
          "which is what a corner sounds like against a bend (" +
              std::to_string(opamp[2] - opamp[1]) + " against " +
              std::to_string(rail[2] - rail[1]) + " dB below the twelfth)");

    // A hand moving up the keyboard finds the same circuit all the way, along
    // one smooth curve.
    const auto low = readingOf(Character::Opamp, 500.0, 0.3f);
    const auto high = readingOf(Character::Opamp, 6000.0, 0.3f);

    std::printf("  and at 500 Hz against 6 kHz its twelfth reads %.1f and "
                "%.1f dB\n",
                low[1], high[1]);

    check(std::abs(low[1] - high[1]) < 5.0,
          "an op-amp now does the same thing at both ends of the keyboard (" +
              std::to_string(low[1]) + " against " + std::to_string(high[1]) +
              " dB)");
  }

  // ---- and the lamp, which works another way -------------------------------
  //
  // A Wien bridge answers playing harder by taking something away: the lamp in
  // its feedback divider warms, its resistance rises, and the gain comes down.
  // The waveform itself keeps its shape.
  {
    constexpr double kSeconds = 3.0;
    const auto n = (size_t)(kSeconds * sr);

    const auto lamp = [&](double amplitude, float amount) {
      std::vector<float> l(n), r(n);

      for (size_t i = 0; i < n; ++i)
        l[i] = r[i] =
            (float)(amplitude * std::sin(kTwoPi * 1000.0 * (double)i / sr));

      BusDrive bus;
      bus.prepare(sr);
      bus.process(l.data(), r.data(), (int)n, Character::Bulb, amount);

      return l;
    };

    /// The peak over a tenth of a second, starting where asked.
    const auto levelAround = [&](const std::vector<float> &x, double at) {
      double peak = 0.0;

      for (size_t i = (size_t)(at * sr);
           i < (size_t)((at + 0.1) * sr) && i < x.size(); ++i)
        peak = std::max(peak, (double)std::abs(x[i]));

      return peak;
    };

    const auto loud = lamp(0.8, 1.0f);

    const auto struck = levelAround(loud, 0.02);
    const auto settled = levelAround(loud, 2.5);

    std::printf("  a lamp meeting a full mix: %.2f dB as it arrives, %.2f dB "
                "once the filament is warm\n",
                dB(struck, 0.8), dB(settled, 0.8));

    check(std::abs(dB(struck, 0.8)) < 0.3,
          "the first moment of a passage goes through at the level it was "
          "played (" +
              std::to_string(dB(struck, 0.8)) + " dB)");

    check(dB(settled, 0.8) < -3.0, "and a held one leans back (" +
                                       std::to_string(dB(settled, 0.8)) +
                                       " dB)");

    // How long the filament takes, read a cycle at a time as the top of the
    // wave coming down, since a sine passes below any level twice a cycle.
    const auto target = struck + 0.63 * (settled - struck);
    constexpr size_t cycle = 48;
    double crossed = kSeconds;

    for (size_t i = 0; i + cycle < n; i += cycle) {
      double peak = 0.0;

      for (size_t j = i; j < i + cycle; ++j)
        peak = std::max(peak, (double)std::abs(loud[j]));

      if (peak < target) {
        crossed = (double)i / sr;
        break;
      }
    }

    std::printf("  and takes %.2f s to give up two thirds of what it gives "
                "up\n",
                crossed);

    check(crossed > 0.25 && crossed < 0.9,
          "over about half a second, which is a filament and not a choice (" +
              std::to_string(crossed) + " s)");

    // A gain that moves this slowly leaves a waveform's shape as it is.
    const std::vector<float> tail(loud.begin() + (long)(2.0 * sr), loud.end());
    const auto ref = levelAt(tail, 1000.0);

    std::printf("  its second harmonic sits at %.1f dB and its third at "
                "%.1f\n",
                dB(levelAt(tail, 2000.0), ref), dB(levelAt(tail, 3000.0), ref));

    check(dB(levelAt(tail, 2000.0), ref) < -100.0,
          "and adds no octave whatever, which no other character here can "
          "say (" +
              std::to_string(dB(levelAt(tail, 2000.0), ref)) + " dB)");

    // A faint trace: a filament is heated by power, whose ripple at twice the
    // pitch survives the half second of thermal lag faintly and puts a twelfth
    // on the partial about ninety decibels down.
    check(dB(levelAt(tail, 3000.0), ref) < -80.0,
          "leaving only what the filament's own ripple puts there (" +
              std::to_string(dB(levelAt(tail, 3000.0), ref)) + " dB)");

    // Quiet enough and the filament stays cold.
    const auto soft = lamp(0.02, 1.0f);

    check(std::abs(dB(levelAround(soft, 2.5), 0.02)) < 0.05,
          "a quiet passage never warms it (" +
              std::to_string(dB(levelAround(soft, 2.5), 0.02)) + " dB)");
  }

  // ---- sum and difference tones --------------------------------------------
  //
  // Two partials at an inharmonic ratio, so the difference between them lies
  // apart from everything either of them produces on its own.
  {
    const auto both = through({1000.0, 1400.0}, 0.45, Character::Valve, 1.0f);
    const auto clean = through({1000.0, 1400.0}, 0.45, Character::Valve, 0.0f);

    const auto ref = levelAt(both, 1000.0);
    const auto difference = dB(levelAt(both, 400.0), ref);
    const auto sum = dB(levelAt(both, 2400.0), ref);

    std::printf("  1000 and 1400 Hz together: difference tone at 400 Hz "
                "%.1f dB, sum at 2400 Hz %.1f dB\n",
                difference, sum);

    check(dB(levelAt(clean, 400.0), levelAt(clean, 1000.0)) < -90.0,
          "two partials on their own produce nothing at the difference "
          "between them");

    check(difference > -40.0, "and through the bus they do (" +
                                  std::to_string(difference) + " dB)");

    check(sum > -40.0,
          "along with the sum of them (" + std::to_string(sum) + " dB)");
  }

  // ---- what it costs, the aliasing this stage buries -----------------------
  //
  // A partial at 18 kHz has its octave at 36 kHz, and at this rate that lands
  // at 12 kHz. Antialiasing buries it far down, so what matters is how far
  // down it is.
  {
    const auto foldedAt = [&](float amount) {
      const auto high = through({18000.0}, 0.8, Character::Valve, amount);
      return dB(levelAt(high, 12000.0), levelAt(high, 18000.0));
    };

    const auto wide = foldedAt(1.0f);
    const auto quarter = foldedAt(0.25f);

    std::printf("  an 18 kHz partial at 80%%: its octave folds back to 12 kHz "
                "at %.1f dB wide open, %.1f dB a quarter in\n",
                wide, quarter);

    check(wide < -24.0,
          "wide open the folded octave is well under the partial that made it "
          "(" +
              std::to_string(wide) + " dB)");

    check(quarter < -40.0, "and anywhere near a usable amount it is buried (" +
                               std::to_string(quarter) + " dB)");
  }

  // ---- a curve that leans to one side rectifies ----------------------------
  {
    const auto loud = through({1000.0}, 0.8, Character::Valve, 1.0f);

    // Whole cycles of the partial, 340 of them, since a window cut mid-cycle
    // carries a mean of its own, unrelated to the curve.
    constexpr size_t whole = 340 * 48;

    double mean = 0.0;
    for (size_t n = 0; n < whole; ++n)
      mean += (double)loud[n];

    mean /= (double)whole;

    check(std::abs(mean) < 1.0e-4,
          "and the offset that leaves is taken back out (" +
              std::to_string(mean) + ")");
  }
}

/// The first repeat has already been through the machine: record head, tape and
/// playback head. Colouring only the feedback path would hand it back exactly
/// as it arrived and wear every later one.
void testFirstRepeatIsAlreadyWorn() {
  section("The first repeat");

  constexpr double sr = 48000.0;
  constexpr double kTwoPi = 6.283185307179586;

  const auto levelAt = [sr](const std::vector<float> &x, size_t from, size_t to,
                            double hz) {
    return levelBetween(x, from, to, hz, sr);
  };

  TapeEcho echo;
  echo.prepare(sr);

  EchoParams p;
  p.enabled = true;
  p.type = EchoType::Tape;
  p.mix = 1.0f;
  p.feedback = 0.6f;
  p.timeSeconds = 0.4f;
  p.age = 0.9f; // worn, so what it takes off is unmistakable

  // A burst carrying something low and something high, so what the machine
  // takes off the top can be seen against what it leaves alone.
  Stereo s((size_t)(1.6 * sr));
  const auto on = (size_t)(0.25 * sr);

  for (size_t n = 0; n < on; ++n) {
    const auto ramp = std::min(1.0, (double)std::min(n, on - n) / 480.0);
    const auto v = (float)(0.35 * ramp *
                           (std::sin(kTwoPi * 300.0 * (double)n / sr) +
                            std::sin(kTwoPi * 7000.0 * (double)n / sr)));
    s.l[n] = v;
    s.r[n] = v;
  }

  // Kept, because the output is fully wet: during the burst what comes out is
  // the echo's own silence, so what went in has to be measured from what went
  // in.
  const auto went = s.l;

  runBlocks(echo, s, p);

  const auto tiltIn = [&](const std::vector<float> &x, size_t from) {
    const auto to = from + (size_t)(0.2 * sr);

    return levelAt(x, from, to, 7000.0) /
           std::max(levelAt(x, from, to, 300.0), 1.0e-9);
  };

  const auto tiltOf = [&](size_t from) { return tiltIn(s.l, from); };

  const auto dry = tiltIn(went, (size_t)(0.02 * sr));
  const auto first = tiltOf((size_t)(0.42 * sr));
  const auto second = tiltOf((size_t)(0.82 * sr));

  std::printf("  7 kHz against 300: %.4f dry, %.4f on the first repeat, "
              "%.4f on the second\n",
              dry, first, second);

  check(first < dry * 0.5,
        "the first repeat has already lost its top to the tape (" +
            std::to_string(first / dry) + " of what went in)");

  // And the step from the first to the second is at most the step from the
  // second to the third. On a machine the feedback path and the output both
  // colour the repeats.
  check(second < first, "and the next one has lost more again (" +
                            std::to_string(second / std::max(first, 1.0e-9)) +
                            ")");
}

/// The warped record under the whole instrument: exact at zero, bending
/// further as it is turned up, slips at the top much larger than the wander,
/// both channels bending together, and smooth as it comes up from zero.
void testWobble() {
  section("Wobble");

  constexpr double sr = 48000.0;
  constexpr double f0 = 440.0;

  // Cycle-by-cycle pitch of a steady tone put through it, which is the thing
  // the control is for.
  struct Bend {
    double worst = 0.0, typical = 0.0;
  };

  const auto bendAt = [&](float amount) {
    Wobble w;
    w.prepare(sr);

    const auto n = (size_t)(sr * 12.0);
    std::vector<float> l(n), r(n);

    for (size_t i = 0; i < n; ++i)
      l[i] = r[i] = (float)std::sin(6.283185307179586 * f0 * (double)i / sr);

    for (size_t at = 0; at < n; at += 256)
      w.process(l.data() + at, r.data() + at,
                (int)std::min<size_t>(256, n - at), amount);

    std::vector<double> crossings;
    for (size_t i = (size_t)sr + 1; i < n; ++i)
      if (l[i - 1] <= 0.0f && l[i] > 0.0f) {
        const auto frac = -l[i - 1] / (l[i] - l[i - 1]);
        crossings.push_back(((double)(i - 1) + frac) / sr);
      }

    Bend b;
    double sum = 0.0;

    for (size_t k = 1; k < crossings.size(); ++k) {
      const auto cents =
          1200.0 * std::log2(1.0 / (crossings[k] - crossings[k - 1]) / f0);

      b.worst = std::max(b.worst, std::abs(cents));
      sum += std::abs(cents);
    }

    b.typical =
        crossings.size() > 1 ? sum / (double)(crossings.size() - 1) : 0.0;
    return b;
  };

  // Bit for bit. Reading a sampled sine's period back has a jitter of its own,
  // around a thousandth of a cent, which would be the only thing a pitch
  // measurement saw.
  {
    Wobble w;
    w.prepare(sr);

    std::vector<float> l(4096), r(4096), wasL(4096);
    for (size_t i = 0; i < l.size(); ++i)
      l[i] = r[i] = wasL[i] =
          (float)std::sin(6.283185307179586 * f0 * (double)i / sr);

    w.process(l.data(), r.data(), (int)l.size(), 0.0f);

    bool untouched = true;
    for (size_t i = 0; i < l.size(); ++i)
      untouched &= l[i] == wasL[i];

    check(untouched, "at zero it passes the signal through untouched");
  }

  const auto low = bendAt(0.25f);
  const auto high = bendAt(1.0f);

  std::printf("  pitch bend: %.0f ct worst and %.0f ct typical at a quarter, "
              "%.0f and %.0f at full\n",
              low.worst, low.typical, high.worst, high.typical);

  check(low.typical > 1.0 && low.typical < 15.0,
        "a quarter turn is a wander rather than a warble (" +
            std::to_string(low.typical) + " cents)");

  check(high.typical > 2.0 * low.typical,
        "and turning it up bends further (" + std::to_string(high.typical) +
            " against " + std::to_string(low.typical) + ")");

  // The slips are the point of the top of the knob: the worst moment has to be
  // far worse than the average one, or it is only a vibrato.
  check(high.worst > 4.0 * high.typical,
        "the slips are much larger than the wander they sit on (" +
            std::to_string(high.worst / std::max(1.0e-9, high.typical)) +
            " times)");

  // One platter, so a centred source stays centred. This is what separates it
  // from the echo, where the two sides are meant to disagree.
  {
    Wobble w;
    w.prepare(sr);

    const auto n = (size_t)(sr * 4.0);
    std::vector<float> l(n), r(n);

    for (size_t i = 0; i < n; ++i)
      l[i] = r[i] = (float)std::sin(6.283185307179586 * 220.0 * (double)i / sr);

    for (size_t at = 0; at < n; at += 256)
      w.process(l.data() + at, r.data() + at,
                (int)std::min<size_t>(256, n - at), 1.0f);

    double apart = 0.0;
    for (size_t i = 0; i < n; ++i)
      apart = std::max(apart, std::abs((double)l[i] - r[i]));

    check(apart < 1.0e-6,
          "both channels bend together, since it is one platter (" +
              std::to_string(apart) + ")");
  }

  // Turning it up from zero must be smooth, since the delay it introduces
  // grows with the control from zero.
  {
    Wobble w;
    w.prepare(sr);

    const auto n = (size_t)(sr * 2.0);
    std::vector<float> l(n), r(n);

    for (size_t i = 0; i < n; ++i)
      l[i] = r[i] = (float)std::sin(6.283185307179586 * 110.0 * (double)i / sr);

    // Ramped on over a second, the way a hand moves a knob.
    for (size_t at = 0; at < n; at += 64) {
      const auto len = (int)std::min<size_t>(64, n - at);
      const auto amount = std::min(1.0f, (float)at / (float)(sr * 1.0));

      w.process(l.data() + at, r.data() + at, len, amount);
    }

    double step = 0.0;
    for (size_t i = 1; i < n; ++i)
      step = std::max(step, std::abs((double)l[i] - l[i - 1]));

    // The waveform's own steepest slope, for comparison.
    const auto perSample = 6.283185307179586 * 110.0 / sr;

    std::printf("  ramping it on: biggest sample step %.5f against %.5f for "
                "the waveform\n",
                step, perSample);

    check(step < 3.0 * perSample,
          "and coming up from zero puts no step in the output");
  }
}

/// The spring: a helix carries the top of the band faster than the bottom, so a
/// hit comes back as a chirp that starts high and falls. That dispersion is
/// what these checks look for, since it belongs to the spring alone.
void testSpringReverb() {
  section("Spring reverb");

  constexpr double sr = 48000.0;

  const auto clicked = [](auto &fx, const ReverbParams &p, size_t length) {
    Stereo s(length);
    s.l[100] = 0.7f;
    s.r[100] = 0.7f;

    runBlocks(fx, s, p);

    return s;
  };

  /// One pole, forward only, which is all that is wanted to split a band.
  const auto lowPass = [sr](const std::vector<float> &x, double hz) {
    std::vector<float> y(x.size());
    const auto c = (float)std::exp(-6.283185307179586 * hz / sr);
    auto state = 0.0f;

    for (size_t n = 0; n < x.size(); ++n) {
      state = x[n] + (state - x[n]) * c;
      y[n] = state;
    }

    return y;
  };

  const auto highPass = [&](const std::vector<float> &x, double hz) {
    const auto low = lowPass(x, hz);
    std::vector<float> y(x.size());

    for (size_t n = 0; n < x.size(); ++n)
      y[n] = x[n] - low[n];

    return y;
  };

  /// When a band gets going, in milliseconds after the click.
  ///
  /// The envelope, read as a share of its own peak, so the two bands are asked
  /// the same question despite arriving at different levels.
  const auto arrivalMs = [&](const std::vector<float> &band) {
    std::vector<float> rectified(band.size());
    for (size_t n = 0; n < band.size(); ++n)
      rectified[n] = std::abs(band[n]);

    const auto envelope = lowPass(rectified, 60.0);

    auto peak = 0.0f;
    for (const auto v : envelope)
      peak = std::max(peak, v);

    for (size_t n = 100; n < envelope.size(); ++n)
      if (envelope[n] >= 0.3f * peak)
        return 1000.0 * (double)(n - 100) / sr;

    return 1000.0 * (double)band.size() / sr;
  };

  ReverbParams p;
  p.enabled = true;
  p.type = ReverbType::Spring;
  p.mix = 1.0f;
  p.decaySeconds = 2.5f;
  p.damping = 0.0f;
  p.preDelaySeconds = 0.0f;

  // ---- off, and another type, both leave the signal as it is ---------------
  {
    SpringReverb spring;
    spring.prepare(sr);

    auto room = p;
    room.type = ReverbType::Room;

    auto s = tone(4800, 440.0, sr);
    const auto before = s.l;
    runBlocks(spring, s, room);

    bool identical = true;
    for (size_t n = 0; n < s.size(); ++n)
      identical &= exactly(s.l[n], before[n]);

    check(identical,
          "a patch asking for the room passes the spring by without touching "
          "it");
  }

  // ---- the boing -----------------------------------------------------------
  //
  // The top of a click's band should come back before the bottom of it does, by
  // enough to hear. The plate is asked as well, but only printed, since it
  // answers at minus nine milliseconds. The spring reads 7.3 ms and 0.1 with
  // every allpass coefficient flattened, so four milliseconds is a bar the
  // dispersion has to clear on its own.
  {
    SpringReverb spring;
    spring.prepare(sr);

    PlateReverb plate;
    plate.prepare(sr);

    auto plateParams = p;
    plateParams.type = ReverbType::Plate;

    const auto sprung = clicked(spring, p, (size_t)(1.0 * sr));
    const auto plated = clicked(plate, plateParams, (size_t)(1.0 * sr));

    const auto lag = [&](const Stereo &s) {
      return arrivalMs(lowPass(s.l, 250.0)) - arrivalMs(highPass(s.l, 2500.0));
    };

    const auto sprungLag = lag(sprung);
    const auto platedLag = lag(plated);

    std::printf("  the bottom of the band arrives %.1f ms after the top in a "
                "spring, against %.1f ms in a plate\n",
                sprungLag, platedLag);

    check(sprungLag > 4.0,
          "a spring lands its top end first and drags its bottom behind (" +
              std::to_string(sprungLag) + " ms, against the plate's " +
              std::to_string(platedLag) + ")");
  }

  // ---- and it only works over the band a transducer works over -------------
  {
    SpringReverb spring;
    spring.prepare(sr);

    PlateReverb plate;
    plate.prepare(sr);

    auto plateParams = p;
    plateParams.type = ReverbType::Plate;

    const auto through = [&](auto &fx, const ReverbParams &q, double hz) {
      auto s = tone((size_t)(2.0 * sr), hz, sr);
      runBlocks(fx, s, q);

      return rms(s.l, (size_t)(1.0 * sr), (size_t)(2.0 * sr));
    };

    const auto atTop = through(spring, p, 12000.0);
    const auto atMiddle = through(spring, p, 1000.0);
    const auto plateTop = through(plate, plateParams, 12000.0);
    const auto plateMiddle = through(plate, plateParams, 1000.0);

    const auto dB = [](double a, double b) {
      return 20.0 * std::log10(std::max(a, 1.0e-12) / std::max(b, 1.0e-12));
    };

    std::printf("  twelve kilohertz sits %.1f dB below a thousand in a spring, "
                "and %.1f dB below it in a plate\n",
                dB(atTop, atMiddle), dB(plateTop, plateMiddle));

    std::printf("  a thousand comes back at %.4f, where a plate gives %.4f\n",
                atMiddle, plateMiddle);

    check(dB(atTop, atMiddle) < dB(plateTop, plateMiddle) - 15.0,
          "a spring has no top end to speak of, where a plate has some");
  }

  // ---- two pickups, each its own -------------------------------------------
  {
    SpringReverb spring;
    spring.prepare(sr);

    const auto s = clicked(spring, p, (size_t)(2.0 * sr));

    double dot = 0.0, left = 0.0, right = 0.0;

    for (size_t n = (size_t)(0.1 * sr); n < s.size(); ++n) {
      dot += (double)s.l[n] * (double)s.r[n];
      left += (double)s.l[n] * (double)s.l[n];
      right += (double)s.r[n] * (double)s.r[n];
    }

    const auto correlation = dot / std::sqrt(std::max(left * right, 1.0e-20));

    std::printf("  its two pickups sit at a correlation of %.2f\n",
                correlation);

    check(std::abs(correlation) < 0.6,
          "the two channels are different points on the tray (" +
              std::to_string(correlation) + ")");
  }

  // ---- and it keeps its top end when the damping is off --------------------
  //
  // The spring's own loss is inside the loop and the pickup is outside it, so a
  // long tail meets the filter once per crossing. With DAMP at zero six
  // kilohertz sits about six and a half decibels under a thousand, which
  // leaves DAMP somewhere to go.
  {
    SpringReverb spring;
    spring.prepare(sr);

    const auto held = [&](double hz, float damp) {
      auto q = p;
      q.damping = damp;

      auto s = tone((size_t)(2.0 * sr), hz, sr);
      runBlocks(spring, s, q);

      return rms(s.l, (size_t)(1.0 * sr), (size_t)(2.0 * sr));
    };

    const auto dB = [](double a, double b) {
      return 20.0 * std::log10(std::max(a, 1.0e-12) / std::max(b, 1.0e-12));
    };

    const auto openTop = dB(held(6000.0, 0.0f), held(1000.0, 0.0f));
    const auto shutTop = dB(held(6000.0, 1.0f), held(1000.0, 1.0f));

    std::printf("  six kilohertz sits %+.1f dB on a thousand with the damping "
                "off and %+.1f dB with it full on\n",
                openTop, shutTop);

    check(openTop > -8.0,
          "the damping off leaves the top of the band in the tail (" +
              std::to_string(openTop) + " dB)");

    check(shutTop < openTop - 8.0,
          "and the knob still has somewhere to take it (" +
              std::to_string(shutTop) + " dB)");
  }

  // ---- and the decay knob still means what it means ------------------------
  {
    const auto rt60Of = [&](auto &fx, ReverbType type) {
      ReverbParams q = p;
      q.type = type;
      q.decaySeconds = 2.5f;
      q.damping = 0.0f;

      const auto s = clicked(fx, q, (size_t)(6.0 * sr));

      const auto early = rms(s.l, (size_t)(0.5 * sr), (size_t)(0.7 * sr));
      const auto later = rms(s.l, (size_t)(1.5 * sr), (size_t)(1.7 * sr));

      const auto perSecond = 20.0 * std::log10(std::max(later, 1.0e-12) /
                                               std::max(early, 1.0e-12));

      return perSecond < -0.01 ? -60.0 / perSecond : 99.0;
    };

    SpringReverb spring;
    spring.prepare(sr);

    Reverb room;
    room.prepare(sr);

    const auto sprung = rt60Of(spring, ReverbType::Spring);
    const auto roomed = rt60Of(room, ReverbType::Room);

    std::printf("  asked for two and a half seconds, the spring takes %.2f and "
                "the room %.2f\n",
                sprung, roomed);

    check(sprung > roomed * 0.7 && sprung < roomed * 1.4,
          "the spring and the room agree about what the decay knob means (" +
              std::to_string(sprung) + " against " + std::to_string(roomed) +
              ")");
  }
}

/// The plate, a reverb of its own next to the small room. A sheet of steel has
/// a geometry that stays inaudible, so the tail is dense from its first
/// instant, where a feedback delay network arrives in stages.
/// The two are asked the same questions here, with the same decay, and they
/// answer differently.
void testPlateReverb() {
  section("Plate reverb");

  constexpr double sr = 48000.0;

  /// A single click, which is the only input that shows what a reverb does to
  /// the shape of time. A spectrum shows its colour alone.
  const auto clicked = [](auto &fx, const ReverbParams &p, size_t length) {
    Stereo s(length);
    s.l[100] = 0.7f;
    s.r[100] = 0.7f;

    runBlocks(fx, s, p);

    return s;
  };

  ReverbParams p;
  p.enabled = true;
  p.type = ReverbType::Plate;
  p.mix = 1.0f;
  p.decaySeconds = 2.5f;
  p.damping = 0.4f;
  p.preDelaySeconds = 0.0f;

  // ---- off, and another type, both leave the signal as it is ---------------
  {
    PlateReverb plate;
    plate.prepare(sr);

    auto room = p;
    room.type = ReverbType::Room;

    auto s = tone(4800, 440.0, sr);
    const auto before = s.l;
    runBlocks(plate, s, room);

    bool identical = true;
    for (size_t n = 0; n < s.size(); ++n)
      identical &= exactly(s.l[n], before[n]);

    check(identical,
          "a patch asking for the room passes the plate by without touching "
          "it");
  }

  // ---- dense from the first instant ----------------------------------------
  //
  // How much of a click has arrived in the first fiftieth of a second, against
  // how much arrives over the whole tail. A plate is already there, and a
  // network of eight lines is still filling up.
  {
    PlateReverb plate;
    plate.prepare(sr);

    Reverb room;
    room.prepare(sr);

    auto roomParams = p;
    roomParams.type = ReverbType::Room;

    const auto plated = clicked(plate, p, (size_t)(3.0 * sr));
    const auto roomed = clicked(room, roomParams, (size_t)(3.0 * sr));

    const auto early = [&](const Stereo &s) {
      const auto whole = rms(s.l, 100, (size_t)(2.0 * sr));
      const auto first = rms(s.l, 100, 100 + (size_t)(0.02 * sr));

      return whole > 0.0 ? first / whole : 0.0;
    };

    std::printf("  of a click's tail, the first fiftieth carries %.2f times "
                "the average in a plate and %.2f in the room\n",
                early(plated), early(roomed));

    check(early(plated) > early(roomed) * 1.3,
          "a plate is dense from its first instant where a network of lines "
          "is still filling (" +
              std::to_string(early(plated)) + " against " +
              std::to_string(early(roomed)) + ")");
  }

  // ---- and the two sides differ ---------------------------------------------
  {
    PlateReverb plate;
    plate.prepare(sr);

    const auto s = clicked(plate, p, (size_t)(2.0 * sr));

    double dot = 0.0, energyL = 0.0, energyR = 0.0;
    for (size_t n = 200; n < (size_t)(1.5 * sr); ++n) {
      dot += (double)s.l[n] * (double)s.r[n];
      energyL += (double)s.l[n] * (double)s.l[n];
      energyR += (double)s.r[n] * (double)s.r[n];
    }

    const auto correlation =
        dot / std::sqrt(std::max(energyL * energyR, 1e-24));

    std::printf("  its two pickups sit at a correlation of %.2f\n",
                correlation);

    check(std::abs(correlation) < 0.5,
          "each channel is taken from its own places on the plate (" +
              std::to_string(correlation) + ")");

    check(energyL > 0.0 && energyR > 0.0, "and both of them hear something");
  }

  // ---- decay does what it says ---------------------------------------------
  {
    PlateReverb plate;
    plate.prepare(sr);

    auto shorter = p;
    shorter.decaySeconds = 0.8f;

    const auto quick = clicked(plate, shorter, (size_t)(3.0 * sr));

    PlateReverb other;
    other.prepare(sr);

    auto longer = p;
    longer.decaySeconds = 6.0f;

    const auto slow = clicked(other, longer, (size_t)(3.0 * sr));

    const auto at2s = [sr](const Stereo &s) {
      return rms(s.l, (size_t)(2.0 * sr), (size_t)(2.2 * sr));
    };

    std::printf("  two seconds in, a short decay is at %.6f and a long one at "
                "%.6f\n",
                at2s(quick), at2s(slow));

    check(at2s(slow) > at2s(quick) * 10.0,
          "a longer decay is still going when a shorter one has gone (" +
              std::to_string(at2s(slow) / std::max(at2s(quick), 1.0e-12)) +
              " times)");
  }

  // ---- and the tail is a wash ----------------------------------------------
  //
  // The tank's circuit is nearly three quarters of a second long, so at a long
  // decay whatever comes out of it comes out again a circuit later in the same
  // shape, heard as a delay. The tail's envelope, flattened so only its shape
  // is left, is held against itself at every lag from fifty milliseconds to a
  // second and a half. The tank reads 0.10 here, and with Dattorro's
  // eight-sample modulation 0.23, so the bar is set at 0.18.
  {
    PlateReverb plate;
    plate.prepare(sr);

    auto longDecay = p;
    longDecay.decaySeconds = 6.0f;
    longDecay.damping = 0.0f;

    const auto s = clicked(plate, longDecay, (size_t)(6.0 * sr));

    // In five millisecond windows, from where the click itself has gone.
    const auto window = (size_t)(0.005 * sr);
    std::vector<double> envelope;

    for (size_t n = (size_t)(0.2 * sr); n + window < (size_t)(5.0 * sr);
         n += window) {
      double sum = 0.0;
      for (size_t k = 0; k < window; ++k)
        sum += (double)s.l[n + k] * (double)s.l[n + k];

      envelope.push_back(std::sqrt(sum / (double)window));
    }

    // Divided by a wide average of itself, so the decay drops out and what is
    // left is the lumps either side of it.
    constexpr int kSpan = 40;
    std::vector<double> flattened;

    for (int i = kSpan; i + kSpan < (int)envelope.size(); ++i) {
      double local = 0.0;
      for (int k = i - kSpan; k <= i + kSpan; ++k)
        local += envelope[(size_t)k];

      flattened.push_back(envelope[(size_t)i] /
                              std::max(local / (2 * kSpan + 1), 1.0e-12) -
                          1.0);
    }

    double power = 0.0;
    for (const auto v : flattened)
      power += v * v;

    double strongest = 0.0;
    double atLag = 0.0;

    for (int lag = 10; lag < 300; ++lag) {
      double dot = 0.0;
      for (size_t i = 0; i + (size_t)lag < flattened.size(); ++i)
        dot += flattened[i] * flattened[i + (size_t)lag];

      const auto scored = dot / std::max(power, 1.0e-20);

      if (scored > strongest) {
        strongest = scored;
        atLag = (double)lag * 5.0;
      }
    }

    std::printf("  its tail repeats itself at %.2f, worst at %.0f ms\n",
                strongest, atLag);

    check(strongest < 0.18,
          "a long decay is a wash and not a line of repeats (" +
              std::to_string(strongest) + ")");
  }

  // ---- and it agrees with the room about what DECAY means ------------------
  //
  // One knob serves all three machines, so switching between them at the same
  // setting has to give a comparable tail. Its character differs and its
  // length matches.
  {
    const auto rt60Of = [&](auto &fx, ReverbType type) {
      ReverbParams q = p;
      q.type = type;
      q.decaySeconds = 2.5f;
      q.damping = 0.0f;

      const auto s = clicked(fx, q, (size_t)(6.0 * sr));

      const auto early = rms(s.l, (size_t)(0.5 * sr), (size_t)(0.7 * sr));
      const auto later = rms(s.l, (size_t)(1.5 * sr), (size_t)(1.7 * sr));

      const auto perSecond = 20.0 * std::log10(std::max(later, 1.0e-12) /
                                               std::max(early, 1.0e-12));

      return perSecond < -0.01 ? -60.0 / perSecond : 99.0;
    };

    PlateReverb plate;
    plate.prepare(sr);

    Reverb room;
    room.prepare(sr);

    const auto plated = rt60Of(plate, ReverbType::Plate);
    const auto roomed = rt60Of(room, ReverbType::Room);

    std::printf("  asked for two and a half seconds, the plate takes %.2f and "
                "the room %.2f\n",
                plated, roomed);

    check(plated > roomed * 0.7 && plated < roomed * 1.4,
          "the plate and the room agree about what the decay knob means (" +
              std::to_string(plated) + " against " + std::to_string(roomed) +
              ")");
  }
}

void testReverb() {
  section("Reverb");

  constexpr double sr = 48000.0;

  Reverb reverb;
  reverb.prepare(sr);

  ReverbParams p;
  p.enabled = false;

  {
    auto s = tone(4800, 440.0, sr);
    const auto before = s.l;
    runBlocks(reverb, s, p);

    bool identical = true;
    for (size_t n = 0; n < s.size(); ++n)
      identical &= s.l[n] == before[n];

    check(identical, "switched off, the reverb passes the signal untouched");
  }

  // ---- decay time -----------------------------------------------------------
  const auto measureDecay = [&](float decaySeconds) {
    reverb.reset();

    ReverbParams r;
    r.enabled = true;
    r.mix = 1.0f;
    r.decaySeconds = decaySeconds;
    r.damping = 0.0f;
    r.preDelaySeconds = 0.0f;

    auto s = impulse((size_t)(sr * 25.0));
    runBlocks(reverb, s, r);

    if (!allFinite(s))
      return -1.0;

    // Reference taken just after the input has scattered, then the point where
    // the tail has fallen 60 dB below it.
    const auto reference = rms(s.l, (size_t)(sr * 0.05), (size_t)(sr * 0.15));
    const auto floorLevel = reference * 0.001;

    for (double t = 0.15; t < 24.0; t += 0.05) {
      const auto from = (size_t)(sr * t);
      if (rms(s.l, from, from + (size_t)(sr * 0.05)) < floorLevel)
        return t;
    }

    return 24.0;
  };

  const auto short_ = measureDecay(1.0f);
  const auto long_ = measureDecay(5.0f);

  std::printf("  measured decay: %.2f s at RT60 1 s, %.2f s at RT60 5 s\n",
              short_, long_);

  check(short_ > 0.5 && short_ < 2.0, "a 1 s decay falls silent in about 1 s");
  check(long_ > 3.0 && long_ < 9.0, "a 5 s decay falls silent in about 5 s");
  check(long_ > short_ * 2.5, "the decay control does what it says");

  // ---- the tail has to be dense, spread across the spectrum -----------------
  {
    reverb.reset();

    ReverbParams r;
    r.enabled = true;
    r.mix = 1.0f;
    r.decaySeconds = 3.0f;
    r.damping = 0.2f;

    auto s = impulse((size_t)(sr * 3.0));
    runBlocks(reverb, s, r);

    std::vector<float> tail(s.l.begin() + (size_t)(sr * 0.5),
                            s.l.begin() + (size_t)(sr * 1.5));

    // A network that has settled onto a resonance puts everything into one
    // place in the spectrum. A dense one spreads it.
    double loudest = 0.0, total = 0.0;
    constexpr int bins = 60;

    for (int k = 0; k < bins; ++k) {
      const auto f = 200.0 + 100.0 * k;
      const auto m = binMagnitude(tail, f, sr);

      loudest = std::max(loudest, m);
      total += m;
    }

    const auto ratio = loudest / (total / bins);
    std::printf("  loudest bin is %.2fx the average of the tail spectrum\n",
                ratio);

    check(ratio < 6.0, "the tail is broadband rather than a ringing pitch");
  }

  // ---- pre-delay ------------------------------------------------------------
  {
    reverb.reset();

    ReverbParams r;
    r.enabled = true;
    r.mix = 1.0f;
    r.decaySeconds = 2.0f;
    r.damping = 0.3f;
    r.preDelaySeconds = 0.1f;

    auto s = impulse((size_t)(sr * 1.0));
    runBlocks(reverb, s, r);

    check(peak(s.l, 2, (size_t)(sr * 0.09)) < 1.0e-6,
          "nothing comes back before the pre-delay is up");
    check(peak(s.l, (size_t)(sr * 0.1), (size_t)(sr * 0.3)) > 1.0e-4,
          "the tail arrives after it");
  }

  // ---- damping and low cut --------------------------------------------------
  {
    const auto tailBand = [&](float damping, double lo, double hi) {
      reverb.reset();

      ReverbParams r;
      r.enabled = true;
      r.mix = 1.0f;
      r.decaySeconds = 3.0f;
      r.damping = damping;

      auto s = impulse((size_t)(sr * 2.0));
      runBlocks(reverb, s, r);

      std::vector<float> tail(s.l.begin() + (size_t)(sr * 0.5), s.l.end());
      return bandMagnitude(tail, lo, hi, sr);
    };

    const auto open = tailBand(0.0f, 5000.0, 10000.0);
    const auto damped = tailBand(1.0f, 5000.0, 10000.0);

    std::printf("  top end in the tail: open %.2e, damped %.2e\n", open,
                damped);
    check(damped < open * 0.5, "damping takes the top off the tail");

    // The low cut is fixed at 175 Hz, so what reaches the tail below it has to
    // be well down on what reaches it above.
    const auto below = tailBand(0.3f, 60.0, 110.0);
    const auto above = tailBand(0.3f, 400.0, 800.0);

    std::printf("  tail below the cut %.2e, above it %.2e\n", below, above);
    check(below < above * 0.5,
          "the fixed low cut keeps the fundamental out of the tail");
  }

  // ---- spread ---------------------------------------------------------------
  //
  // The spread is fixed. The two sides are drawn from different lines in
  // different polarities, so the tail is wide by construction. A mono input
  // is the hard case: a symmetric network would give it back perfectly
  // correlated.
  {
    reverb.reset();

    ReverbParams r;
    r.enabled = true;
    r.mix = 1.0f;
    r.decaySeconds = 2.0f;
    r.damping = 0.3f;

    auto s = impulse((size_t)(sr * 1.5));
    runBlocks(reverb, s, r);

    double ll = 0.0, rr = 0.0, lr = 0.0;
    for (size_t n = (size_t)(sr * 0.1); n < s.size(); ++n) {
      ll += (double)s.l[n] * s.l[n];
      rr += (double)s.r[n] * s.r[n];
      lr += (double)s.l[n] * s.r[n];
    }

    const auto correlation = lr / std::sqrt(std::max(1.0e-12, ll * rr));

    std::printf("  channel correlation %.3f\n", correlation);

    check(correlation < 0.6, "the two sides of the tail are largely "
                             "independent from a mono input");
  }

  // ---- level ----------------------------------------------------------------
  {
    reverb.reset();

    ReverbParams r;
    r.enabled = true;
    r.mix = 1.0f;
    r.decaySeconds = 2.0f;
    r.damping = 0.4f;

    // Broadband input, so this is a fair comparison. One frequency could land
    // on a mode.
    Xorshift rng(7u);
    Stereo s((size_t)(sr * 4.0));
    for (size_t n = 0; n < s.size(); ++n) {
      s.l[n] = 0.2f * rng.bipolar();
      s.r[n] = 0.2f * rng.bipolar();
    }

    const auto dry = rms(s.l, (size_t)(sr * 1.0), (size_t)(sr * 3.0));
    runBlocks(reverb, s, r);
    const auto wet = rms(s.l, (size_t)(sr * 1.0), (size_t)(sr * 3.0));

    std::printf("  fully wet is %.2fx the dry level it replaced\n", wet / dry);

    check(wet / dry > 0.4 && wet / dry < 2.0,
          "turning the mix up does not change how loud the thing is");
  }

  // ---- stability -----------------------------------------------------------
  // A 30 s reverb fed a continuous tone builds up, as a long tail should, and
  // must level off. So the test is a direction: feed it, stop, and watch it
  // fall.
  {
    reverb.reset();

    ReverbParams r;
    r.enabled = true;
    r.mix = 1.0f;
    r.decaySeconds = 30.0f;
    r.damping = 0.0f;

    Stereo s((size_t)(sr * 60.0));

    for (size_t n = 0; n < (size_t)(sr * 30.0); ++n) {
      const auto v =
          (float)(0.5 * std::sin(6.283185307179586 * 300.0 * (double)n / sr));
      s.l[n] = v;
      s.r[n] = v;
    }

    runBlocks(reverb, s, r);

    const auto driven = rms(s.l, (size_t)(sr * 28.0), (size_t)(sr * 30.0));
    const auto justAfter = rms(s.l, (size_t)(sr * 31.0), (size_t)(sr * 33.0));
    const auto muchLater = rms(s.l, (size_t)(sr * 55.0), (size_t)(sr * 57.0));

    std::printf("  driven %.3f, a second later %.3f, half a minute later "
                "%.4f\n",
                driven, justAfter, muchLater);

    check(allFinite(s), "the network stays finite at the longest decay");
    check(peak(s.l, 0, s.size()) < 20.0,
          "and bounded (peak " + std::to_string(peak(s.l, 0, s.size())) + ")");

    check(justAfter < driven, "it starts falling the moment the input stops");
    check(muchLater < justAfter * 0.03,
          "and is 30 dB further down half a minute after that");
  }
}

// -----------------------------------------------------------------------------
// 11. CPU.
// -----------------------------------------------------------------------------
void benchmark() {
  section("CPU benchmark");

  constexpr double sr = 48000.0;
  constexpr int block = 128;
  constexpr double secs = 10.0;

  for (int poly : {1, 8, 16}) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(poly);

    auto p = makeFlatParams(0.02f);
    for (auto &o : p.osc) {
      o.sustain = 1.0f;
      o.amDepth = 0.3f; // worst case: every modulator running
      o.pmDepthCents = 5.0f;
      o.driftCents = 8.0f;
      o.velAmount = 0.5f;
      o.atAmount = 0.5f;
      o.tuneBlend = 0.5f;
    }

    // The noise channel is part of the worst case, so it runs too.
    p.noise.volume = 0.3f;
    p.noise.colour = 0.35f;
    p.noise.amDepth = 0.2f;
    p.noise.sustain = 1.0f;
    p.noise.audible = true;

    for (int v = 0; v < poly; ++v)
      engine.noteOn(48 + v, 1.0f, p);

    std::vector<float> l((size_t)block), r((size_t)block);
    const int blocks = (int)(secs * sr / block);

    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < blocks; ++i)
      engine.render(l.data(), r.data(), block, p);
    const auto t1 = std::chrono::steady_clock::now();

    const double elapsed = std::chrono::duration<double>(t1 - t0).count();
    const double load = 100.0 * elapsed / secs;

    std::printf("  %2d voices (%3d partials): %.3f s for %.0f s of audio  ->  "
                "%.2f%% of one core\n",
                poly, poly * kNumHarmonics, elapsed, secs, load);

    check(engine.getActiveVoiceCount() == poly,
          "all benchmark voices sounding");
  }

  // What the master effects cost on top, measured against the same patch with
  // them switched off.
  for (int withEffects = 0; withEffects < 2; ++withEffects) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(8);

    auto p = makeFlatParams(0.02f);
    for (auto &o : p.osc)
      o.sustain = 1.0f;

    p.echo.enabled = withEffects != 0;
    p.echo.mix = 0.3f;
    p.echo.feedback = 0.6f;
    p.echo.age = 0.5f;

    p.reverb.enabled = withEffects != 0;
    p.reverb.mix = 0.3f;
    p.reverb.decaySeconds = 4.0f;

    for (int v = 0; v < 8; ++v)
      engine.noteOn(48 + v, 1.0f, p);

    std::vector<float> l((size_t)block), r((size_t)block);
    const int blocks = (int)(secs * sr / block);

    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < blocks; ++i)
      engine.render(l.data(), r.data(), block, p);
    const auto t1 = std::chrono::steady_clock::now();

    const double elapsed = std::chrono::duration<double>(t1 - t0).count();

    std::printf("   8 voices, effects %s: %.2f%% of one core\n",
                withEffects ? "on " : "off", 100.0 * elapsed / secs);
  }

  // What a character costs. The inner loop reads a different table and is
  // otherwise the same instructions, so anything beyond the noise of the
  // machine would mean the tables are fighting over the cache.
  double pureLoad = 0.0;

  for (int c = 0; c < (int)Character::NumCharacters; ++c) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(8);

    auto p = makeFlatParams(0.02f);
    for (auto &o : p.osc) {
      o.sustain = 1.0f;
      o.pmDepthCents = 5.0f; // the pitch moving is what the lamp answers to
      o.driftCents = 8.0f;
    }

    p.global.character = (Character)c;

    for (int v = 0; v < 8; ++v)
      engine.noteOn(48 + v, 1.0f, p);

    std::vector<float> l((size_t)block), r((size_t)block);
    const int blocks = (int)(secs * sr / block);

    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < blocks; ++i)
      engine.render(l.data(), r.data(), block, p);
    const auto t1 = std::chrono::steady_clock::now();

    const double load =
        100.0 * std::chrono::duration<double>(t1 - t0).count() / secs;

    if (c == 0)
      pureLoad = load;

    std::printf("   8 voices, %-8s: %.2f%% of one core  (%+.0f%% against "
                "Pure)\n",
                characterName((Character)c), load,
                100.0 * (load / std::max(0.001, pureLoad) - 1.0));
  }

  // What a modulator the whole keyboard shares costs. Thirty-three of them are
  // stepped per control block whatever the polyphony is, and every voice then
  // reads one, where it would otherwise step its own, so the more notes are
  // down the better the trade should be. Eight is what the instrument
  // defaults to.
  double perNote = 0.0;

  for (int shared = 0; shared < 2; ++shared) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(8);

    auto p = makeFlatParams(0.02f);
    for (auto &o : p.osc) {
      o.sustain = 1.0f;
      o.pmDepthCents = 5.0f;
      o.amDepth = 0.3f;
    }

    p.global.pitchModInPhase = shared != 0;
    p.global.ampModInPhase = shared != 0;

    for (int v = 0; v < 8; ++v)
      engine.noteOn(48 + v, 1.0f, p);

    std::vector<float> l((size_t)block), r((size_t)block);
    const int blocks = (int)(secs * sr / block);

    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < blocks; ++i)
      engine.render(l.data(), r.data(), block, p);
    const auto t1 = std::chrono::steady_clock::now();

    const double load =
        100.0 * std::chrono::duration<double>(t1 - t0).count() / secs;

    if (shared == 0)
      perNote = load;

    std::printf("   8 voices, modulators %-8s: %.2f%% of one core  (%+.0f%% "
                "against one per note)\n",
                shared ? "shared" : "per note", load,
                100.0 * (load / std::max(0.001, perNote) - 1.0));
  }
}

// -----------------------------------------------------------------------------
// The lo-fi converter: a rate that genuinely reduces work, and a quantiser.
// -----------------------------------------------------------------------------
void testLofi() {
  section("Lo-fi converter");

  constexpr double sr = 48000.0;
  constexpr int N = 12000;

  // sr is captured explicitly, since MSVC asks for a capture of a constexpr
  // used as a plain value where GCC and Clang compile it uncaptured.
  const auto renderNote = [sr](const SynthParams &p, int samples,
                               std::vector<float> &l, std::vector<float> &r) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(8);

    auto sounding = p;
    engine.noteOn(57, 1.0f, sounding); // A3

    l.assign((size_t)samples, 0.0f);
    r.assign((size_t)samples, 0.0f);
    engine.render(l.data(), r.data(), samples, sounding);
  };

  auto base = makeFlatParams(0.02f);
  for (auto &o : base.osc)
    o.sustain = 1.0f;

  // ---- off by default -------------------------------------------------------
  std::vector<float> plainL, plainR;
  renderNote(base, N, plainL, plainR);

  int plainRuns = 0;
  for (int n = 1; n < N; ++n)
    if (plainL[(size_t)n] == plainL[(size_t)n - 1])
      ++plainRuns;

  check(base.lofi.rateHz == 0.0 && base.lofi.bits == 0,
        "the converter defaults to the host's own rate and depth");

  check(plainRuns * 100 < N,
        "and leaves the output as a continuous signal rather than a staircase");

  // ---- rate reduction holds samples ----------------------------------------
  auto reduced = base;
  reduced.lofi.rateHz = 8000.0;

  std::vector<float> heldL, heldR;
  renderNote(reduced, N, heldL, heldR);

  // 8 kHz into 48 kHz is one fresh sample in six, so five in six repeat.
  int repeats = 0;
  for (int n = 1; n < N; ++n)
    if (heldL[(size_t)n] == heldL[(size_t)n - 1])
      ++repeats;

  const double heldFraction = (double)repeats / (double)(N - 1);

  check(heldFraction > 0.79 && heldFraction < 0.87,
        "8 kHz into a 48 kHz host holds five samples in six (" +
            std::to_string(heldFraction) + ")");

  // Runs must be the same length throughout, where a resampler phase that
  // restarted every block would make them drift. Counted past the latency of
  // the bus and output stages, whose leading silence would count as the
  // longest hold of all.
  const int late =
      BusDrive::kLatency +
      dm::OutputStage::latencySamples(sr, true, SynthEngine::kAliasFreeCurves);

  int longest = 1, run = 1;
  for (int n = late + 1; n < N; ++n) {
    run = heldL[(size_t)n] == heldL[(size_t)n - 1] ? run + 1 : 1;
    longest = std::max(longest, run);
  }

  check(longest <= 6, "and never holds longer than the ratio calls for (" +
                          std::to_string(longest) + ")");

  bool finite = true;
  float peak = 0.0f;
  for (int n = 0; n < N; ++n) {
    finite &= std::isfinite(heldL[(size_t)n]);
    peak = std::max(peak, std::abs(heldL[(size_t)n]));
  }

  check(finite && peak > 0.05f,
        "the reduced-rate output is finite and audible (peak " +
            std::to_string(peak) + ")");

  // ---- partials fold back down and keep sounding ----------------------------
  //
  // The 32nd partial of A3 sits at 7040 Hz, well above the 4 kHz ceiling an
  // 8 kHz converter has. A Nyquist guard would silence it. A converter wraps
  // it back down to 960 Hz, and that is the sound being asked for.
  auto single = makeFlatParams(0.0f);
  for (auto &o : single.osc)
    o.sustain = 1.0f;

  single.osc[31].volume = 0.5f;
  single.osc[31].tuneBlend = 1.0f; // exactly 32 * f0

  std::vector<float> cleanL, cleanR, foldedL, foldedR;
  renderNote(single, N, cleanL, cleanR);

  single.lofi.rateHz = 8000.0;
  renderNote(single, N, foldedL, foldedR);

  constexpr double partial = 7040.0;       // 32 * 220
  constexpr double fold = 8000.0 - 7040.0; // 960, where it lands

  const auto cleanAtFold = binMagnitude(cleanL, fold, sr);
  const auto foldedAtFold = binMagnitude(foldedL, fold, sr);

  check(foldedAtFold > 20.0 * cleanAtFold,
        "a partial above the reduced Nyquist folds down instead of being muted "
        "(" +
            std::to_string(foldedAtFold) + " against " +
            std::to_string(cleanAtFold) + " at the host rate)");

  // The original frequency is still faintly there, because holding a sample
  // puts an image either side of the rate. It is the fold that is loud: the
  // hold's own response falls as sin(pi f / rate) / (pi f / rate), which is
  // 0.98 down at 960 Hz and 0.13 at 7040, so about seven to one.
  const auto foldedAtOriginal = binMagnitude(foldedL, partial, sr);

  check(foldedAtFold > 4.0 * foldedAtOriginal,
        "and the fold is what you hear rather than the image above it (" +
            std::to_string(foldedAtFold / foldedAtOriginal) + " to one)");

  // ---- quantiser ------------------------------------------------------------
  for (int bits : {8, 4, 2}) {
    auto crushed = base;
    crushed.lofi.bits = bits;

    std::vector<float> qL, qR;
    renderNote(crushed, N, qL, qR);

    const double step = 1.0 / (double)(1 << (bits - 1));

    bool onGrid = true;
    for (int n = 0; n < N; ++n) {
      const double v = (double)qL[(size_t)n] / step;
      onGrid &= std::abs(v - std::round(v)) < 1.0e-4;
    }

    check(onGrid, "at " + std::to_string(bits) +
                      " bits every sample lands on the quantiser grid");
  }

  // Fewer bits has to mean more error against the same signal, which is what
  // the setting says it does.
  double previous = 0.0;
  bool monotonic = true;

  for (int bits : {12, 8, 6, 4}) {
    auto crushed = base;
    crushed.lofi.bits = bits;

    std::vector<float> qL, qR;
    renderNote(crushed, N, qL, qR);

    double error = 0.0;
    for (int n = 0; n < N; ++n)
      error += std::abs((double)qL[(size_t)n] - (double)plainL[(size_t)n]);

    monotonic &= error > previous;
    previous = error;
  }

  check(monotonic,
        "and each step down the list quantises harder than the last");

  // ---- the two settings compose --------------------------------------------
  auto both = base;
  both.lofi.rateHz = 11025.0;
  both.lofi.bits = 6;

  std::vector<float> bothL, bothR;
  renderNote(both, N, bothL, bothR);

  const double bothStep = 1.0 / 32.0;
  bool composed = true;
  int bothRepeats = 0;

  for (int n = 0; n < N; ++n) {
    const double v = (double)bothL[(size_t)n] / bothStep;
    composed &= std::abs(v - std::round(v)) < 1.0e-4;

    if (n > 0 && bothL[(size_t)n] == bothL[(size_t)n - 1])
      ++bothRepeats;
  }

  check(composed && bothRepeats > N / 2,
        "rate and depth together give a held, quantised output");

  // ---- the two lowest rates -------------------------------------------------
  for (int hz : {2000, 1000}) {
    auto slow = base;
    slow.lofi.rateHz = (double)hz;

    std::vector<float> slowL, slowR;
    renderNote(slow, N, slowL, slowR);

    const int ratio = (int)sr / hz;
    int slowRepeats = 0, slowLongest = 1, slowRun = 1;

    for (int n = late + 1; n < N; ++n) {
      const bool same = slowL[(size_t)n] == slowL[(size_t)n - 1];
      slowRepeats += same ? 1 : 0;
      slowRun = same ? slowRun + 1 : 1;
      slowLongest = std::max(slowLongest, slowRun);
    }

    const double slowFraction = (double)slowRepeats / (double)(N - late - 1);
    const double expected = 1.0 - 1.0 / (double)ratio;

    check(std::abs(slowFraction - expected) < 0.02 && slowLongest <= ratio,
          std::to_string(hz) + " Hz holds each sample for " +
              std::to_string(ratio) + " (" + std::to_string(slowFraction) +
              " repeat, longest run " + std::to_string(slowLongest) + ")");
  }

  // ---- 1 bit ----------------------------------------------------------------
  //
  // The sign alone, at a fixed level, and nothing for silence.
  {
    constexpr float level = SynthEngine::kOneBitLevel;

    auto oneBit = base;
    oneBit.lofi.bits = 1;

    std::vector<float> bitL, bitR;
    renderNote(oneBit, N, bitL, bitR);

    bool threeLevels = true;
    int plus = 0, minus = 0;

    for (int n = 0; n < N; ++n) {
      const auto v = bitL[(size_t)n];
      threeLevels &= v == 0.0f || v == level || v == -level;
      plus += v == level ? 1 : 0;
      minus += v == -level ? 1 : 0;
    }

    check(threeLevels && plus > N / 4 && minus > N / 4,
          "at 1 bit every sample is the level either side of zero, or zero");

    // A square wave is as loud as its level, so a held note plays at the level
    // whatever its own volume. Two notes ten times apart, both loud enough that
    // next to none of their samples fall under the silence threshold.
    const auto heldLevel = [&](float volume) {
      auto held = makeFlatParams(volume);
      held.lofi.bits = 1;

      std::vector<float> hl, hr;
      renderNote(held, N, hl, hr);

      double sq = 0.0;
      for (int n = N / 2; n < N; ++n)
        sq += (double)hl[(size_t)n] * (double)hl[(size_t)n];

      return std::sqrt(sq / (double)(N - N / 2));
    };

    const double softer = heldLevel(0.1f), louder = heldLevel(1.0f);

    check(std::abs(softer / level - 1.0) < 0.02 &&
              std::abs(louder / level - 1.0) < 0.02,
          "and a held note plays at that level, however loud it is (" +
              std::to_string(softer) + " and " + std::to_string(louder) + ")");

    // Quieter than the threshold has no sign and is silent, where without the
    // converter it still sounds.
    auto quiet = makeFlatParams(0.0f);
    quiet.osc[0].volume = 0.2f * SynthEngine::kOneBitGate;
    quiet.osc[0].sustain = 1.0f;

    std::vector<float> faintL, faintR;
    renderNote(quiet, N, faintL, faintR);

    quiet.lofi.bits = 1;
    std::vector<float> goneL, goneR;
    renderNote(quiet, N, goneL, goneR);

    float faintPeak = 0.0f;
    bool silent = true;

    for (int n = 0; n < N; ++n) {
      faintPeak = std::max(faintPeak, std::abs(faintL[(size_t)n]));
      silent &= goneL[(size_t)n] == 0.0f && goneR[(size_t)n] == 0.0f;
    }

    check(faintPeak > 0.0f && silent,
          "a signal under the threshold is silent at 1 bit (peak " +
              std::to_string(faintPeak) + " without it)");

    // A released note thins out and stops, rather than playing at the full
    // level until its tail is gone.
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(8);

    auto released = oneBit;
    engine.noteOn(57, 1.0f, released);

    std::vector<float> l((size_t)N), r((size_t)N);
    engine.render(l.data(), r.data(), N, released);
    engine.noteOff(57);

    bool endsSilent = true;
    for (int b = 0; b < 4; ++b)
      engine.render(l.data(), r.data(), N, released);

    for (int n = 0; n < N; ++n)
      endsSilent &= l[(size_t)n] == 0.0f && r[(size_t)n] == 0.0f;

    check(endsSilent, "and a released note's tail ends in silence");
  }

  // ---- a rate above the host's reads as off ---------------------------------
  auto tooFast = base;
  tooFast.lofi.rateHz = 96000.0;

  std::vector<float> fastL, fastR;
  renderNote(tooFast, N, fastL, fastR);

  int fastRepeats = 0;
  for (int n = 1; n < N; ++n)
    if (fastL[(size_t)n] == fastL[(size_t)n - 1])
      ++fastRepeats;

  check(fastRepeats == plainRuns,
        "a rate above the host's reads as off rather than as an upsample");
}

/// What doing the reduction at the source saves, against doing it on the
/// output.
void benchmarkLofi() {
  section("Lo-fi cost");

  constexpr double sr = 48000.0;
  constexpr int block = 512;
  constexpr double secs = 4.0;

  double fullRate = 0.0;

  for (int hz : {0, 22050, 11025, 8000}) {
    const auto engineOwner = std::make_unique<SynthEngine>();
    auto &engine = *engineOwner;
    engine.prepare(sr);
    engine.setPolyphony(8);

    auto p = makeFlatParams(0.02f);
    for (auto &o : p.osc)
      o.sustain = 1.0f;

    p.lofi.rateHz = (double)hz;

    for (int v = 0; v < 8; ++v)
      engine.noteOn(48 + v, 1.0f, p);

    std::vector<float> l((size_t)block), r((size_t)block);
    const int blocks = (int)(secs * sr / block);

    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < blocks; ++i)
      engine.render(l.data(), r.data(), block, p);
    const auto t1 = std::chrono::steady_clock::now();

    const double elapsed = std::chrono::duration<double>(t1 - t0).count();
    const double load = 100.0 * elapsed / secs;

    if (hz == 0)
      fullRate = load;

    std::printf(
        "  8 voices at %-10s %.2f%% of one core%s\n",
        hz == 0 ? "host rate:" : (std::to_string(hz) + " Hz:").c_str(), load,
        hz == 0 ? ""
                : ("   (" +
                   std::to_string((int)std::lround(100.0 * load / fullRate)) +
                   "% of full rate)")
                      .c_str());

    if (hz == 8000)
      check(load < fullRate * 0.6,
            "8 kHz costs well under half of what the host rate costs");
  }
}

/// Two renders of the same thing, with a reset between them, come out the same
/// sample for sample. Every random stream and every running modulator starts
/// again from where it started after prepare, so a bounce depends only on
/// itself.
void testRendersRepeatAfterReset() {
  section("Renders repeat after a reset");

  constexpr double sr = 48000.0;

  const auto twice = [sr](const SynthParams &p) {
    const auto owner = std::make_unique<SynthEngine>();
    auto &engine = *owner;
    engine.prepare(sr);

    const auto once = [&]() {
      std::vector<float> l((size_t)(0.5 * sr)), r((size_t)(0.5 * sr));
      engine.noteOn(60, 1.0f, p);

      for (size_t at = 0; at < l.size(); at += 512)
        engine.render(l.data() + at, r.data() + at,
                      (int)std::min((size_t)512, l.size() - at), p);

      engine.allSoundOff();
      return l;
    };

    const auto first = once();
    engine.reset();
    const auto second = once();

    int differed = 0;
    for (size_t n = 0; n < first.size(); ++n)
      if (!exactly(first[n], second[n]))
        ++differed;

    return differed;
  };

  auto base = makeFlatParams(0.2f);

  {
    auto p = base;
    p.global.character = Character::Fm;
    p.global.ampModInPhase = true;

    for (auto &o : p.osc) {
      o.amShape = LfoShape::Random;
      o.amDepth = 0.8f;
    }

    const auto differed = twice(p);
    check(differed == 0, "FM's hiss and a shared random tremolo repeat (" +
                             std::to_string(differed) + " samples differed)");
  }

  {
    auto p = base;
    p.echo.enabled = true;
    p.echo.type = EchoType::Bucket;
    p.echo.age = 1.0f;
    p.echo.timeSeconds = 0.05f;

    const auto differed = twice(p);
    check(differed == 0, "the bucket brigade's hiss repeats (" +
                             std::to_string(differed) + " samples differed)");
  }

  {
    auto p = base;
    p.global.safetyClip = true;
    p.global.clipType = dm::ClipType::Cassette;

    const auto differed = twice(p);
    check(differed == 0, "the cassette's hiss and flutter repeat (" +
                             std::to_string(differed) + " samples differed)");
  }

  // Each voice's own streams and turns: the drift, the noise channel, the
  // wheels' shafts and leaks, the VCO's wander and the motor and coil.
  {
    auto p = base;
    for (auto &o : p.osc)
      o.driftCents = 20.0f;
    p.noise.volume = 0.5f;

    for (const auto character :
         {Character::Pure, Character::Wheel, Character::Vco, Character::Motor,
          Character::Coil}) {
      p.global.character = character;

      const auto differed = twice(p);
      check(differed == 0, std::string("the drift and the noise repeat on ") +
                               characterName(character) + " (" +
                               std::to_string(differed) + " samples differed)");
    }
  }
}

// -----------------------------------------------------------------------------
// Making a preset from a recording of one note. Each case renders a note from
// known settings, reads it back and checks the settings come out again, and
// the last renders what was read and holds it against the original over time.
// -----------------------------------------------------------------------------
namespace {

/// Every channel off and plain, the noise off, nothing between the voices
/// and the output, so a render is the channels alone.
SynthParams resynthesisBase() {
  SynthParams p;
  resynthesis::Result nothing;
  nothing.outcome = resynthesis::Outcome::Made;
  resynthesis::applyTo(nothing, p);
  p.global.masterGain = 0.25f;
  p.global.safetyClip = false;
  return p;
}

/// One note, held for `holdSeconds` and let go, `totalSeconds` in all. The
/// left channel, which with every channel centred is the note.
std::vector<float> renderNote(const SynthParams &p, int note, double sr,
                              double holdSeconds, double totalSeconds,
                              std::vector<float> *right = nullptr) {
  const auto engineOwner = std::make_unique<SynthEngine>();
  auto &engine = *engineOwner;
  engine.prepare(sr);
  engine.setPolyphony(4);

  const int total = (int)(totalSeconds * sr);
  const int hold = (int)(holdSeconds * sr);
  std::vector<float> l((size_t)total), r((size_t)total);

  engine.noteOn(note, 1.0f, p);

  for (int done = 0; done < total;) {
    int len = std::min(512, total - done);

    if (done < hold && done + len > hold)
      len = hold - done;

    if (done == hold)
      engine.noteOff(note);

    engine.render(l.data() + done, r.data() + done, len, p);
    done += len;
  }

  if (right != nullptr)
    *right = r;

  return l;
}

double decibels(double gain) { return 20.0 * std::log10(std::max(gain, 1e-9)); }

bool within(double got, double want, double tolerance) {
  return std::abs(got - want) <= tolerance;
}

std::string channelName(int h) { return "partial " + std::to_string(h + 1); }

} // namespace

void testResynthesisHeldNote() {
  section("Resynthesis: a held note, let go");

  constexpr double sr = 48000.0;
  auto p = resynthesisBase();

  // Twelve partials falling as 1/n. Every third holds at full level, the rest
  // decay to a quarter, each a little more slowly than the one below, and
  // each takes longer to arrive. The fifth waits 50 ms.
  for (int h = 0; h < 12; ++h) {
    auto &o = p.osc[(size_t)h];
    o.volume = 1.0f / (float)(h + 1);
    o.attack = 0.002f + 0.004f * (float)h;
    o.decay = 0.2f + 0.1f * (float)h;
    o.sustain = h % 3 == 0 ? 1.0f : 0.25f;
    o.release = 0.3f;
  }

  p.osc[4].delay = 0.05f;

  const auto x = renderNote(p, 57, sr, 1.5, 2.5);
  const auto r = resynthesis::analyse(x, sr);

  check(r.outcome == resynthesis::Outcome::Made, "a note is read");
  check(within(1200.0 * std::log2(r.fundamentalHz / 220.0), 0.0, 0.1),
        "the pitch is A3 (" + std::to_string(r.fundamentalHz) + " Hz)");
  check(r.stretchCents == 0.0f, "the series is harmonic");
  check(r.keyOffFound && within(r.keyOffSeconds, 1.5, 0.01),
        "the key-off is found at 1.5 s (" + std::to_string(r.keyOffSeconds) +
            ")");
  check(r.noise.level == 0.0f, "no noise is read into a clean note");

  for (int h = 0; h < 12; ++h) {
    const auto &c = r.partials[(size_t)h];
    const auto &o = p.osc[(size_t)h];
    const auto name = channelName(h);

    check(within(decibels(c.level), decibels(o.volume), 0.5),
          name + " level (" + std::to_string(decibels(c.level)) + " dB)");
    check(within(decibels(c.sustain), decibels(o.sustain), 0.5),
          name + " sustain (" + std::to_string(decibels(c.sustain)) + " dB)");

    if (o.sustain < 1.0f)
      check(within(c.decay, o.decay, 0.1 * o.decay),
            name + " decay (" + std::to_string(c.decay) + " s)");

    check(within(c.release, o.release, 0.03),
          name + " release (" + std::to_string(c.release) + " s)");
    check(within(c.delay, o.delay, 0.003),
          name + " delay (" + std::to_string(c.delay * 1000.0f) + " ms)");

    // Partial 2 sits beside the louder, faster fundamental, whose onset
    // leaks into it inside the window, so its attack is left out.
    if (h != 1)
      check(within(c.attack, o.attack, std::max(0.003, 0.15 * o.attack)),
            name + " attack (" + std::to_string(c.attack * 1000.0f) + " ms)");
  }

  for (int h = 12; h < kNumHarmonics; ++h)
    check(r.partials[(size_t)h].level == 0.0f, channelName(h) + " is left off");
}

void testResynthesisPluckedStretched() {
  section("Resynthesis: a plucked, stretched note");

  constexpr double sr = 48000.0;
  auto p = resynthesisBase();
  p.global.stretchCents = 30.0f;

  // Twenty-four partials dying away, the higher ones sooner, as a string's
  // do.
  for (int h = 0; h < 24; ++h) {
    auto &o = p.osc[(size_t)h];
    o.volume = 1.0f / (float)(h + 1);
    o.attack = 0.001f;
    o.decay = 1.0f / (1.0f + 0.2f * (float)h);
    o.sustain = 0.0f;
  }

  const auto x = renderNote(p, 45, sr, 3.0, 3.0);
  const auto r = resynthesis::analyse(x, sr);

  check(r.outcome == resynthesis::Outcome::Made, "a note is read");
  check(within(r.stretchCents, 30.0, 0.5),
        "STRETCH is 30 cents (" + std::to_string(r.stretchCents) + ")");
  check(within(1200.0 * std::log2(r.fundamentalHz / 110.0), 0.0, 0.2),
        "the pitch is A2 (" + std::to_string(r.fundamentalHz) + " Hz)");
  check(!r.keyOffFound, "a note that dies away by itself has no key-off");
  check(r.noise.level == 0.0f, "no noise is read into a clean note");

  for (int h = 0; h < 24; ++h) {
    const auto &c = r.partials[(size_t)h];
    const auto &o = p.osc[(size_t)h];
    const auto name = channelName(h);

    // The fastest falls lose a little to the window, at most about a
    // decibel on the top partial.
    check(within(decibels(c.level), decibels(o.volume), 1.2),
          name + " level (" + std::to_string(decibels(c.level)) + " dB)");
    check(within(c.decay, o.decay, 0.1 * o.decay),
          name + " decay (" + std::to_string(c.decay) + " s)");
    check(decibels(c.sustain) < -60.0, name + " sustains nothing");

    // A 1 ms attack is far inside a window of three periods at 110 Hz, so it
    // only has to come out short, and the start of the note.
    check(c.attack <= 0.015f, name + " attack is short (" +
                                  std::to_string(c.attack * 1000.0f) + " ms)");
    check(c.delay == 0.0f, name + " starts with the note");
  }
}

void testResynthesisNoise() {
  section("Resynthesis: noise under a note");

  constexpr double sr = 48000.0;

  for (const float colour : {0.0f, 0.3f, 0.5f, 0.8f, 1.0f}) {
    auto p = resynthesisBase();

    for (int h = 0; h < 8; ++h)
      p.osc[(size_t)h].volume = 0.5f / (float)(h + 1);

    p.noise.volume = 0.1f;
    p.noise.colour = colour;
    p.noise.decay = 0.3f;
    p.noise.sustain = 0.3f;

    const auto x = renderNote(p, 60, sr, 1.0, 1.6);
    const auto r = resynthesis::analyse(x, sr);
    const auto name = "colour " + std::to_string(colour).substr(0, 3);

    // The partials come out against the loudest at full level, so the noise
    // does too: 0.1 against 0.5. The noise is read once the partials' onsets
    // have passed, about 45 ms in at middle C, so a 5 ms attack's peak and
    // the start of its fall are traced back from what follows, which comes
    // within about 2 dB.
    check(within(decibels(r.noise.level), decibels(0.2), 2.5),
          name + ": noise level (" + std::to_string(decibels(r.noise.level)) +
              " dB)");
    // Below 1 kHz, where the colours differ most, middle C leaves only a
    // few gaps between its partials to read.
    check(within(r.noiseColour, colour, 0.15),
          name + ": colour (" + std::to_string(r.noiseColour) + ")");
    check(within(decibels(r.noise.sustain), decibels(0.3), 2.5),
          name + ": noise sustain (" +
              std::to_string(decibels(r.noise.sustain)) + " dB)");
    check(within(r.noise.decay, 0.3, 0.15),
          name + ": noise decay (" + std::to_string(r.noise.decay) + " s)");
    check(within(decibels(r.partials[0].level), 0.0, 0.3),
          name + ": the fundamental stays the loudest");
  }
}

// A hiss that falls faster than the darkest colour: each colour falls at
// most 6 dB an octave above 1 kHz, and this one falls 12.
void testResynthesisSteepHiss() {
  section("Resynthesis: a hiss steeper than the darkest colour");

  constexpr double sr = 48000.0;
  auto p = resynthesisBase();

  for (int h = 0; h < 8; ++h)
    p.osc[(size_t)h].volume = 0.5f / (float)(h + 1);

  p.noise.volume = 0.1f;
  p.noise.colour = 0.0f;
  auto x = renderNote(p, 60, sr, 1.0, 1.6);

  // Only the noise is lowpassed a second time, rendered on its own, so the
  // partials keep their levels.
  auto partialsOnly = p;
  partialsOnly.noise.volume = 0.0f;
  const auto partials = renderNote(partialsOnly, 60, sr, 1.0, 1.6);
  const double a = 1.0 - std::exp(-6.283185307179586 * 1000.0 / sr);
  double state = 0.0;

  for (size_t i = 0; i < x.size(); ++i) {
    const double noise = (double)x[i] - (double)partials[i];
    state += a * (noise - state);
    x[i] = (float)((double)partials[i] + state);
  }

  const auto r = resynthesis::analyse(x, sr);

  // The noise against the fundamental at 0.5 is 0.2 below 1 kHz and falls
  // 20 dB further than colour 0 does by 10 kHz. Its level is the mean in
  // decibels over the points between the partials, most of which lie high,
  // so it sits about 14 dB under 0.2. The mean as power sat 9 dB under,
  // which left the hiss at the top that much louder.
  check(decibels(r.noise.level) <= decibels(0.2) - 12.0 &&
            decibels(r.noise.level) >= decibels(0.2) - 20.0,
        "the noise level sits near the hiss at the top (" +
            std::to_string(decibels(r.noise.level)) + " dB)");
  check(r.noiseColour <= 0.05f,
        "the colour is the darkest (" + std::to_string(r.noiseColour) + ")");
}

// A hiss of the darkest colour in a recording whose band stops at 9 kHz, as
// a sampler's does. Above it the points between the partials read next to
// nothing, which is no hiss to fit.
void testResynthesisBandEdge() {
  section("Resynthesis: a hiss in a recording whose band stops");

  constexpr double sr = 48000.0;
  auto p = resynthesisBase();

  for (int h = 0; h < 8; ++h)
    p.osc[(size_t)h].volume = 0.5f / (float)(h + 1);

  p.noise.volume = 0.1f;
  p.noise.colour = 0.0f;
  auto x = renderNote(p, 60, sr, 1.0, 1.6);

  // The whole recording through twelve Butterworth lowpasses at 9 kHz,
  // which take 36 dB off there and 58 dB a quarter of an octave above it,
  // far above the partials of middle C.
  const double w = std::tan(3.141592653589793 * 9000.0 / sr);
  const double norm = 1.0 / (1.0 + std::sqrt(2.0) * w + w * w);
  const double b0 = w * w * norm, b1 = 2.0 * b0, b2 = b0;
  const double a1 = 2.0 * (w * w - 1.0) * norm;
  const double a2 = (1.0 - std::sqrt(2.0) * w + w * w) * norm;

  for (int pass = 0; pass < 12; ++pass) {
    double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;

    for (auto &v : x) {
      const double in = (double)v;
      const double out = b0 * in + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
      x2 = x1;
      x1 = in;
      y2 = y1;
      y1 = out;
      v = (float)out;
    }
  }

  const auto r = resynthesis::analyse(x, sr);

  // 0.1 against the fundamental at 0.5, as in testResynthesisNoise, less
  // what the band's edge takes from the points just under it.
  check(within(decibels(r.noise.level), decibels(0.2), 4.0),
        "the noise level is read from the band that holds it (" +
            std::to_string(decibels(r.noise.level)) + " dB, colour " +
            std::to_string(r.noiseColour) + ")");
}

void testResynthesisRefusals() {
  section("Resynthesis: what gives no settings");

  constexpr double sr = 48000.0;

  check(resynthesis::analyse(std::vector<float>(100, 0.1f), sr).outcome ==
            resynthesis::Outcome::TooShort,
        "a recording under 50 ms is too short");
  check(resynthesis::analyse(std::vector<float>(48000, 0.0f), sr).outcome ==
            resynthesis::Outcome::Silent,
        "silence gives nothing");
  check(resynthesis::analyse({}, sr).outcome == resynthesis::Outcome::TooShort,
        "an empty recording is too short");
}

// Notes rendered on a character carry its harmonics above the 32nd partial,
// where only it reaches, so each is read back as that character. One whose
// harmonics the partials can make alone stays Pure.
void testResynthesisCharacter() {
  section("Resynthesis: the character");

  constexpr double sr = 48000.0;

  struct Case {
    Character character;
    int note;
    bool odd;
    Character expected;
  };

  const Case cases[] = {
      {Character::Pure, 45, false, Character::Pure},
      {Character::Pd, 45, false, Character::Pure},
      {Character::Combo, 45, false, Character::Combo},
      {Character::Combo, 69, false, Character::Combo},
      {Character::Motor, 45, false, Character::Motor},
      {Character::Vco, 45, false, Character::Vco},
      {Character::Sid, 45, true, Character::Sid},
      {Character::Diode, 57, false, Character::Diode},
  };

  for (const auto &c : cases) {
    auto p = resynthesisBase();
    p.global.character = c.character;
    p.global.busDrive = (float)BusDrive::amountFor(c.character);

    // All 32 partials falling as 1/n, or the odd ones alone.
    for (int h = 0; h < kNumHarmonics; ++h) {
      auto &o = p.osc[(size_t)h];
      o.volume = c.odd && h % 2 == 1 ? 0.0f : 1.0f / (float)(h + 1);
      o.decay = 2.0f;
      o.sustain = 0.6f;
    }

    const auto x = renderNote(p, c.note, sr, 1.2, 1.7);
    const auto r = resynthesis::analyse(x, sr);
    const std::string name = std::string(characterName(c.character)) +
                             " at note " + std::to_string(c.note);

    check(r.outcome == resynthesis::Outcome::Made && r.character == c.expected,
          name + " reads as " + characterName(c.expected) + " (read as " +
              characterName(r.character) + ")");

    // The levels are moved by what the character adds, so the fundamental
    // stays the loudest and the others stay near where they were made.
    double worst = 0.0;

    for (int h = 0; h < 8; ++h)
      if (p.osc[(size_t)h].volume > 0.0f)
        worst = std::max(worst, std::abs(decibels(r.partials[(size_t)h].level) -
                                         decibels(p.osc[(size_t)h].volume)));

    check(worst < 3.0, name + " keeps the first eight levels within 3 dB (" +
                           std::to_string(worst) + " dB)");

    SynthParams applied = resynthesisBase();
    resynthesis::applyTo(r, applied);
    check(applied.global.character == r.character,
          name + " applies the character it read");
  }
}

// A bright note of 64 harmonics with nothing between them, as a stylophone
// is, may take a character for what 32 partials cannot reach, but not Motor,
// which sounds between the harmonics where this note is silent.
void testResynthesisCleanGaps() {
  section("Resynthesis: a character that sounds between the harmonics");

  constexpr double sr = 48000.0, twoPi = 6.283185307179586, f0 = 261.63;
  std::vector<float> x((size_t)(1.5 * sr));

  for (size_t i = 0; i < x.size(); ++i) {
    const double t = (double)i / sr;
    const double envelope = std::clamp(t / 0.01, 0.0, 1.0) *
                            (t < 1.2 ? 1.0 : std::exp(-(t - 1.2) * 60.0));
    double sum = 0.0;

    for (int h = 1; h <= 64; ++h)
      sum += std::sin(twoPi * f0 * h * t) / h;

    x[i] = (float)(0.15 * envelope * sum);
  }

  const auto r = resynthesis::analyse(x, sr);
  check(r.outcome == resynthesis::Outcome::Made &&
            r.character != Character::Motor,
        std::string("a clean bright series is not read as Motor (read as ") +
            characterName(r.character) + ")");
}

// A held note whose key goes up with a click louder than the note, as a
// damper or a key does, read from a real recording's shape: the pitch comes
// from the note, not from the click, and the click is not taken for noise.
void testResynthesisReleaseClick() {
  section("Resynthesis: a click at the key-off");

  constexpr double sr = 48000.0;
  auto p = resynthesisBase();

  for (int h = 0; h < 8; ++h) {
    auto &o = p.osc[(size_t)h];
    o.volume = 0.5f / (float)(h + 1);
    o.release = 0.05f;
  }

  auto x = renderNote(p, 64, sr, 2.0, 2.4);

  // Ten milliseconds of a decaying broadband burst, three times the note's
  // peak, just as the key goes up.
  float peak = 0.0f;

  for (const float v : x)
    peak = std::max(peak, std::abs(v));

  Xorshift noise(7);
  const int at = (int)(2.0 * sr);

  for (int i = 0; i < (int)(0.01 * sr); ++i)
    x[(size_t)(at + i)] += 3.0f * peak * noise.bipolar() *
                           std::exp(-(float)i / (float)(0.002 * sr));

  // A key that sounds only as it comes up would have the noise channel sound
  // at the onset too, so the click alone is left out.
  const auto alone = resynthesis::analyse(x, sr);
  check(alone.noise.level <= 0.0f && alone.noise.offLevel <= 0.0f,
        "a click with nothing at the onset is left out (level " +
            std::to_string(alone.noise.level) + ", key-off level " +
            std::to_string(alone.noise.offLevel) + ")");

  // With a bright burst as the key goes down, as loud as the note's peak,
  // the click is kept.
  int start = 0;

  while (start < (int)x.size() && std::abs(x[(size_t)start]) < 1.0e-4f)
    ++start;

  float last = 0.0f;

  for (int i = 0; i < (int)(0.04 * sr); ++i) {
    const float white = noise.bipolar();
    x[(size_t)(start + i)] +=
        peak * (white - last) * std::exp(-(float)i / (float)(0.006 * sr));
    last = white;
  }

  const auto r = resynthesis::analyse(x, sr);
  const double e4 = 440.0 * std::exp2(-5.0 / 12.0);

  check(r.outcome == resynthesis::Outcome::Made &&
            within(1200.0 * std::log2(r.fundamentalHz / e4), 0.0, 1.0),
        "the pitch is the note's (" + std::to_string(r.fundamentalHz) + " Hz)");
  check(std::abs(r.stretchCents) < 1.0f, "the series stays harmonic (" +
                                             std::to_string(r.stretchCents) +
                                             " cents)");
  check(r.noise.offLevel > 0.0f && r.noise.sustain < 0.01f,
        "the click is the key-off sound, with nothing held (key-off level " +
            std::to_string(r.noise.offLevel) + ", sustain " +
            std::to_string(r.noise.sustain) + ")");
  check(r.noise.swell < 0.01f && r.noise.release < 0.05f,
        "it is as short as the click (swell " + std::to_string(r.noise.swell) +
            " s, release " + std::to_string(r.noise.release) + " s)");
  check(r.noise.delay < 0.01f,
        "the key-down burst sounds at the onset (delay " +
            std::to_string(r.noise.delay) + " s)");
  check(
      within(decibels(r.partials[1].level / r.partials[0].level), decibels(0.5),
             0.5),
      "the balance is the note's (" +
          std::to_string(decibels(r.partials[1].level / r.partials[0].level)) +
          " dB)");
}

void testResynthesisThumpAndClack() {
  section("Resynthesis: a thump at the onset and a clack at the key-off");

  constexpr double sr = 48000.0;
  auto p = resynthesisBase();

  for (int h = 0; h < 8; ++h) {
    auto &o = p.osc[(size_t)h];
    o.volume = 0.5f / (float)(h + 1);
    o.decay = 3.0f;
    o.sustain = 0.0f;
    o.release = 0.02f;
  }

  // Held 2 s, by when the note has faded by about 27 dB, then let go.
  auto x = renderNote(p, 52, sr, 2.0, 2.5);
  float peak = 0.0f;

  for (const float v : x)
    peak = std::max(peak, std::abs(v));

  // As the key goes down, a bright burst louder than the note that falls
  // away within 30 ms, mostly above the partials, which take in a burst
  // within their own bands. As it comes up, a burst 17 dB over what is left.
  int start = 0;

  while (start < (int)x.size() && std::abs(x[(size_t)start]) < 1.0e-4f)
    ++start;

  Xorshift noise(11);
  float last = 0.0f;

  for (int i = 0; i < (int)(0.04 * sr); ++i) {
    const auto fall = std::exp(-(float)i / (float)(0.006 * sr));
    const float white = noise.bipolar();
    x[(size_t)(start + i)] += 1.5f * peak * (white - last) * fall;
    last = white;
    x[(size_t)(start + (int)(2.0 * sr) + i)] +=
        0.3f * peak * noise.bipolar() * fall;
  }

  const auto r = resynthesis::analyse(x, sr);
  const auto &n = r.noise;

  check(r.outcome == resynthesis::Outcome::Made && n.level > 0.0f,
        "the noise channel is on");
  check(n.attack < 0.01f && n.decay < 0.06f && n.sustain < 0.01f,
        "the thump is a short burst at the start (attack " +
            std::to_string(n.attack) + " s, decay " + std::to_string(n.decay) +
            " s, sustain " + std::to_string(n.sustain) + ")");
  check(r.keyOffFound && within(r.keyOffSeconds, 2.0, 0.02),
        "the key-off is where the clack starts (" +
            std::to_string(r.keyOffSeconds) + " s)");
  check(n.offLevel > 0.0f && n.offLevel < 1.0f && n.swell < 0.02f &&
            n.release < 0.06f,
        "the clack is the key-off stage (key-off level " +
            std::to_string(decibels(n.offLevel)) + " dB, swell " +
            std::to_string(n.swell) + " s, release " +
            std::to_string(n.release) + " s)");

  auto again = resynthesisBase();
  resynthesis::applyTo(r, again);
  check(exactly(again.noise.offLevel, n.offLevel) &&
            exactly(again.noise.swell, n.swell),
        "applyTo sets the key-off stage");
}

void testResynthesisMovingPartial() {
  section("Resynthesis: a held note whose tone moves");

  // Eight partials of A3 that start and stop within 5 ms, held 3 s. The
  // fourth dips 12 dB at 1.2 s and is back a little louder by 2.4 s, as a
  // pulse width sweep moves it, so its loudest moment is seconds in.
  constexpr double sr = 48000.0, twoPi = 6.283185307179586;
  constexpr double hz = 220.0, held = 3.0, ramp = 0.005, lead = 0.1;
  std::vector<float> x((size_t)((lead + held + 0.5) * sr), 0.0f);

  for (size_t i = 0; i < x.size(); ++i) {
    const double t = (double)i / sr - lead;

    if (t < 0.0 || t > held + ramp)
      continue;

    const double edge =
        std::min({1.0, t / ramp, std::max(0.0, (held + ramp - t) / ramp)});
    double v = 0.0;

    for (int h = 1; h <= 8; ++h) {
      double a = 0.3 / (double)h;

      if (h == 4)
        a *= (0.625 + 0.375 * std::cos(twoPi * t / 2.4)) * (1.0 + 0.04 * t);

      v += a * std::sin(twoPi * hz * (double)h * t);
    }

    x[i] = (float)(edge * v);
  }

  const auto r = resynthesis::analyse(x, sr);
  const auto &fourth = r.partials[3];

  check(r.outcome == resynthesis::Outcome::Made, "a preset is made");
  check(fourth.delay < 0.005f && fourth.attack < 0.01f,
        "the moving partial starts with the note (delay " +
            std::to_string(fourth.delay) + " s, attack " +
            std::to_string(fourth.attack) + " s)");
  check(
      within(decibels(fourth.level / r.partials[0].level), decibels(0.25), 1.5),
      "it is read at the level it starts at (" +
          std::to_string(decibels(fourth.level / r.partials[0].level)) +
          " dB)");
  check(r.keyOffFound && within(r.keyOffSeconds, held, 0.01),
        "the key-off is where the fall starts (" +
            std::to_string(r.keyOffSeconds) + " s)");
  check(r.partials[0].release < 0.03f,
        "the release is as quick as the fall (" +
            std::to_string(r.partials[0].release) + " s)");
}

void testResynthesisVibratoTremolo() {
  section("Resynthesis: vibrato and tremolo");

  constexpr double sr = 48000.0;

  // A plain held note reads neither.
  {
    auto p = resynthesisBase();

    for (int h = 0; h < 8; ++h)
      p.osc[(size_t)h].volume = 0.5f / (float)(h + 1);

    const auto r = resynthesis::analyse(renderNote(p, 60, sr, 2.0, 2.4), sr);

    check(r.vibratoCents == 0.0f && r.tremoloDepth == 0.0f,
          "a still note reads no vibrato or tremolo (" +
              std::to_string(r.vibratoCents) + " cents, " +
              std::to_string(r.tremoloDepth) + ")");
  }

  // Sixteen partials with a 5.5 Hz vibrato of 25 cents, and separately a
  // 4 Hz tremolo of 40%, as the engine plays them.
  for (const bool vibrato : {true, false}) {
    auto p = resynthesisBase();

    for (int h = 0; h < 16; ++h) {
      auto &o = p.osc[(size_t)h];
      o.volume = 0.5f / (float)(h + 1);

      if (vibrato) {
        o.pmRateHz = 5.5f;
        o.pmDepthCents = 25.0f;
      } else {
        o.amRateHz = 4.0f;
        o.amDepth = 0.4f;
      }
    }

    const auto r = resynthesis::analyse(renderNote(p, 57, sr, 2.5, 2.9), sr);
    const std::string what = vibrato ? "vibrato" : "tremolo";

    check(r.outcome == resynthesis::Outcome::Made &&
              within(1200.0 * std::log2(r.fundamentalHz / 220.0), 0.0, 1.0),
          what + ": the pitch is the note's (" +
              std::to_string(r.fundamentalHz) + " Hz)");
    check(std::abs(r.stretchCents) < 2.0f,
          what + ": the series stays harmonic (" +
              std::to_string(r.stretchCents) + " cents)");
    check(r.noise.level == 0.0f, what + ": nothing is read as noise (" +
                                     std::to_string(decibels(r.noise.level)) +
                                     " dB)");

    if (vibrato) {
      check(within(r.vibratoHz, 5.5, 0.05) && within(r.vibratoCents, 25.0, 2.0),
            "the vibrato is read (" + std::to_string(r.vibratoHz) + " Hz, " +
                std::to_string(r.vibratoCents) + " cents)");
      check(r.tremoloDepth == 0.0f,
            "and no tremolo with it (" + std::to_string(r.tremoloDepth) + ")");
    } else {
      check(within(r.tremoloHz, 4.0, 0.05) && within(r.tremoloDepth, 0.4, 0.04),
            "the tremolo is read (" + std::to_string(r.tremoloHz) + " Hz, " +
                std::to_string(r.tremoloDepth) + ")");
      check(r.vibratoCents == 0.0f, "and no vibrato with it (" +
                                        std::to_string(r.vibratoCents) +
                                        " cents)");
    }

    check(within(decibels(r.partials[1].level), decibels(0.5), 1.0),
          what + ": the levels are the note's (" +
              std::to_string(decibels(r.partials[1].level)) + " dB)");

    auto again = resynthesisBase();
    resynthesis::applyTo(r, again);
    check(vibrato ? exactly(again.osc[5].pmRateHz, r.vibratoHz) &&
                        exactly(again.osc[5].pmDepthCents, r.vibratoCents)
                  : exactly(again.osc[5].amRateHz, r.tremoloHz) &&
                        exactly(again.osc[5].amDepth, r.tremoloDepth) &&
                        exactly(again.noise.amDepth, r.tremoloDepth),
          what + ": applyTo sets it on the channels");
  }
}

// -----------------------------------------------------------------------------
// A held note that swells until it is let go, loudest just before its end,
// still holds and has its key-off found.
// -----------------------------------------------------------------------------
void testResynthesisSwellingHold() {
  section("Resynthesis: a held note loudest just before its key-off");

  // Four partials held level for three seconds and let go fast, with a
  // quiet tail after, as a reed organ in a room is. The second swells by
  // 9 dB over the hold, so the note is loudest as it is let go and the fall
  // from there looks like a decay into a tail.
  constexpr double sr = 48000.0;
  constexpr double twoPi = 6.283185307179586;
  constexpr double start = 0.05, keyOff = 3.05, f0 = 220.0;
  std::vector<float> x((size_t)(3.6 * sr));
  std::array<double, 4> phases{};

  for (size_t i = 0; i < x.size(); ++i) {
    const double t = (double)i / sr;
    const double on = std::clamp((t - start) / 0.02, 0.0, 1.0);
    const double since = std::max(0.0, t - keyOff);
    const double off =
        std::max(std::exp(-since * 115.0), 0.002 * std::exp(-since * 8.0));
    const double rise = std::clamp((t - start) / (keyOff - start), 0.0, 1.0);
    double sum = 0.0;

    for (int h = 0; h < 4; ++h) {
      const double level = h == 1
                               ? 0.2 * std::pow(10.0, 9.0 * (rise - 1.0) / 20.0)
                               : 0.12 / (h + 1);
      phases[(size_t)h] += twoPi * f0 * (h + 1) / sr;
      sum += level * on * off * std::sin(phases[(size_t)h]);
    }

    x[i] = (float)sum;
  }

  const auto r = resynthesis::analyse(x, sr);
  check(r.outcome == resynthesis::Outcome::Made, "it makes settings");

  for (const int h : {0, 2}) {
    const auto &c = r.partials[(size_t)h];
    check(c.sustain > 0.7f && c.release < 0.3f,
          channelName(h) + " holds and stops at the key-off (sustain " +
              std::to_string(decibels(c.sustain)) + " dB, release " +
              std::to_string(c.release) + " s)");
  }
}

// -----------------------------------------------------------------------------
// A held note whose partials rise slowly while their levels flutter, as an
// ensemble's do, starts every partial with the note and rises slowly, and a
// partial that lets go before the key-off still holds until then.
// -----------------------------------------------------------------------------
void testResynthesisEnsembleRise() {
  section("Resynthesis: slow rises through a fluttering level");

  // Six partials rising over a second and held to 3.6 s, each fluttering
  // 9 dB at its own rate. The second lets go 0.5 s before the rest.
  constexpr double sr = 48000.0;
  constexpr double twoPi = 6.283185307179586;
  constexpr double start = 0.05, rise = 1.0, keyOff = 3.6, f0 = 220.0;
  std::vector<float> x((size_t)(4.2 * sr));
  std::array<double, 6> phases{};

  for (size_t i = 0; i < x.size(); ++i) {
    const double t = (double)i / sr;
    const double up = std::clamp((t - start) / rise, 0.0, 1.0);
    double sum = 0.0;

    for (int h = 0; h < 6; ++h) {
      const double end = h == 1 ? keyOff - 0.5 : keyOff;
      const double off = std::exp(-std::max(0.0, t - end) * 60.0);
      const double flutter =
          1.0 + 0.5 * std::sin(twoPi * (5.0 + 2.0 * h) * t + h);
      phases[(size_t)h] += twoPi * f0 * (h + 1) / sr;
      sum += 0.15 / (h + 1) * up * off * flutter * std::sin(phases[(size_t)h]);
    }

    x[i] = (float)sum;
  }

  const auto r = resynthesis::analyse(x, sr);
  check(r.outcome == resynthesis::Outcome::Made, "it makes settings");

  for (int h = 0; h < 6; ++h) {
    const auto &c = r.partials[(size_t)h];
    // The level the envelope holds 2 s after the attack, against its peak.
    const double k = std::log(100.0) / (double)c.decay;
    const double held = c.sustain + (1.0 - c.sustain) * std::exp(-2.0 * k);

    check(c.delay < 0.15f && c.attack > 0.5f && c.attack < 1.6f,
          channelName(h) + " starts with the note and rises slowly (delay " +
              std::to_string(c.delay) + " s, attack " +
              std::to_string(c.attack) + " s)");
    check(held > 0.5, channelName(h) + " holds (" +
                          std::to_string(decibels(held)) +
                          " dB 2 s after its attack)");
  }
}

// -----------------------------------------------------------------------------
// Resynthesis reads each partial's own level movement back as the Random
// tremolo, partial by partial, and leaves the partials that hold still.
// -----------------------------------------------------------------------------
void testResynthesisFlutter() {
  section("Resynthesis: each partial's own level movement");

  constexpr double sr = 48000.0;
  auto p = resynthesisBase();

  for (int h = 0; h < 8; ++h) {
    p.osc[(size_t)h].volume = 0.5f / (float)(h + 1);
    p.osc[(size_t)h].sustain = 1.0f;
  }

  // Two partials moving deep, the rest still. Faster than a few swings over
  // the note, since a slow Random shape can swing like a steady sine for
  // that long, and is then read as one. See testResynthesisOwnTremolo.
  for (const auto &[h, hz] : {std::pair{3, 6.0f}, std::pair{7, 10.0f}}) {
    auto &o = p.osc[(size_t)h];
    o.amShape = LfoShape::Random;
    o.amRateHz = hz;
    o.amDepth = 0.8f;
  }

  const auto r = resynthesis::analyse(renderNote(p, 57, sr, 3.5, 3.9), sr);
  check(r.outcome == resynthesis::Outcome::Made, "it makes settings");

  for (const int h : {0, 2, 4, 6})
    check(exactly(r.partials[(size_t)h].flutter, 0.0f),
          channelName(h) + " holds still (" +
              std::to_string(r.partials[(size_t)h].flutter) + ")");

  for (const auto &[h, hz] : {std::pair{3, 6.0f}, std::pair{7, 10.0f}}) {
    const auto &c = r.partials[(size_t)h];
    const double level =
        decibels(c.level / r.partials[0].level) - decibels(1.0 / (h + 1));

    check(within(c.flutter, 0.8, 0.25) && c.flutterHz > hz / 2.5f &&
              c.flutterHz < hz * 2.5f,
          channelName(h) + " moves as it was made (" +
              std::to_string(c.flutter) + " deep at " +
              std::to_string(c.flutterHz) + " Hz)");
    check(std::abs(level) < 2.0, channelName(h) + " keeps its level (" +
                                     std::to_string(level) + " dB)");
  }

  auto again = resynthesisBase();
  resynthesis::applyTo(r, again);
  check(again.osc[3].amShape == LfoShape::Random &&
            exactly(again.osc[3].amDepth, r.partials[3].flutter) &&
            exactly(again.osc[3].amRateHz, r.partials[3].flutterHz) &&
            exactly(again.osc[0].amDepth, 0.0f),
        "applyTo sets the Random tremolo on the partials that move");
}

// -----------------------------------------------------------------------------
// A decay that falls slowly at first and then faster, as a level faded out
// does, reads back as the decay with a slow sine tremolo fading it, and a
// plain decay reads none.
// -----------------------------------------------------------------------------
void testResynthesisFade() {
  section("Resynthesis: a decay that falls in a curve");

  // Four partials decaying 20 dB a second, faded out over 2.5 s by half a
  // raised cosine, as the tremolo's sine at full depth does, or not.
  constexpr double sr = 48000.0;
  constexpr double twoPi = 6.283185307179586;
  constexpr double start = 0.05, fade = 2.5, f0 = 330.0;

  for (const bool faded : {true, false}) {
    std::vector<float> x((size_t)(3.2 * sr));
    std::array<double, 4> phases{};

    for (size_t i = 0; i < x.size(); ++i) {
      const double t = (double)i / sr - start;
      const double on = std::clamp(t / 0.003, 0.0, 1.0);
      const double fall = std::pow(10.0, -20.0 * std::max(0.0, t) / 20.0);
      const double shape =
          faded ? 0.5 * (1.0 + std::cos(3.141592653589793 *
                                        std::clamp(t / fade, 0.0, 1.0)))
                : 1.0;
      double sum = 0.0;

      for (int h = 0; h < 4; ++h) {
        phases[(size_t)h] += twoPi * f0 * (h + 1) / sr;
        sum += 0.2 / (h + 1) * on * fall * shape * std::sin(phases[(size_t)h]);
      }

      x[i] = (float)sum;
    }

    const auto r = resynthesis::analyse(x, sr);
    check(r.outcome == resynthesis::Outcome::Made, "it makes settings");

    if (!faded) {
      check(exactly(r.partials[0].fadeSeconds, 0.0f) &&
                exactly(r.partials[1].fadeSeconds, 0.0f),
            "a plain decay reads no fade (" +
                std::to_string(r.partials[0].fadeSeconds) + " s)");
      continue;
    }

    for (const int h : {0, 1}) {
      const auto &c = r.partials[(size_t)h];
      check(within(c.fadeSeconds, fade, 0.4) && within(c.decay, 2.0, 0.5) &&
                c.sustain <= 0.0f,
            channelName(h) + " fades as it was made (over " +
                std::to_string(c.fadeSeconds) + " s, decay " +
                std::to_string(c.decay) + " s)");
    }

    auto again = resynthesisBase();
    resynthesis::applyTo(r, again);
    check(again.osc[0].amShape == LfoShape::Sine &&
              exactly(again.osc[0].amDepth, 1.0f) &&
              exactly(again.osc[0].amRateHz, 0.5f / r.partials[0].fadeSeconds),
          "applyTo fades it with half a turn of the sine tremolo");
  }
}

// -----------------------------------------------------------------------------
// Resynthesis reads a partial that strikes in a short spike over a slower
// ring, as a music box's upper partials do, by the ring, and leaves a partial
// with one plain decay as it was made.
// -----------------------------------------------------------------------------
void testResynthesisSpikeOverRing() {
  section("Resynthesis: a short spike over a slower ring");

  // Partials 1 and 2 fall 20 dB a second. Partials 3 and 4 fall 400 dB a
  // second from the strike, over a ring 30 dB under it that falls 25 dB a
  // second, so 1.6 s to -40 dB.
  constexpr double sr = 48000.0;
  constexpr double twoPi = 6.283185307179586;
  constexpr double start = 0.05, f0 = 330.0, ringDb = -30.0;
  std::vector<float> x((size_t)(3.0 * sr));
  std::array<double, 4> phases{};

  for (size_t i = 0; i < x.size(); ++i) {
    const double t = (double)i / sr - start;
    const double on = std::clamp(t / 0.002, 0.0, 1.0);
    const double held = std::max(0.0, t);
    double sum = 0.0;

    for (int h = 0; h < 4; ++h) {
      phases[(size_t)h] += twoPi * f0 * (h + 1) / sr;
      const double shape =
          h < 2 ? std::pow(10.0, -20.0 * held / 20.0)
                : std::pow(10.0, -400.0 * held / 20.0) +
                      std::pow(10.0, (ringDb - 25.0 * held) / 20.0);
      sum += 0.2 / (h + 1) * on * shape * std::sin(phases[(size_t)h]);
    }

    x[i] = (float)sum;
  }

  const auto r = resynthesis::analyse(x, sr);
  check(r.outcome == resynthesis::Outcome::Made, "it makes settings");

  for (const int h : {0, 1}) {
    const auto &c = r.partials[(size_t)h];
    check(within(c.decay, 2.0, 0.4) &&
              within(20.0 * std::log10(c.level / r.partials[0].level),
                     20.0 * std::log10(1.0 / (h + 1)), 1.5),
          channelName(h) + " keeps its plain decay (" +
              std::to_string(c.decay) + " s)");
  }

  for (const int h : {2, 3}) {
    const auto &c = r.partials[(size_t)h];
    const double db = 20.0 * std::log10(c.level / r.partials[0].level);
    const double made = 20.0 * std::log10(1.0 / (h + 1)) + ringDb;
    check(within(c.decay, 1.6, 0.4) && within(db, made, 4.0),
          channelName(h) + " follows the ring (decay " +
              std::to_string(c.decay) + " s, level " + std::to_string(db) +
              " dB, made " + std::to_string(made) + " dB)");
  }
}

// -----------------------------------------------------------------------------
// Resynthesis puts the pitch of a struck bar, whose tones sit between the
// harmonics, on partial 4, so the channels sit a quarter of the pitch apart
// and catch them, and leaves a plain harmonic note on partial 1.
// -----------------------------------------------------------------------------
void testResynthesisRoot() {
  section("Resynthesis: a bar's tones between the harmonics");

  // The pitch, and tones at 2.75 and 4.5 times it, each falling at its own
  // rate, as a glockenspiel bar's are, and one at 5.25 times gone within a
  // tenth of a second, or the pitch with its 3rd, 5th and 7th harmonics.
  constexpr double sr = 48000.0;
  constexpr double twoPi = 6.283185307179586;
  constexpr double start = 0.05, f0 = 880.0;

  for (const bool bar : {true, false}) {
    const std::array<double, 4> ratios =
        bar ? std::array<double, 4>{1.0, 2.75, 4.5, 5.25}
            : std::array<double, 4>{1.0, 3.0, 5.0, 7.0};
    const std::array<double, 4> amps{0.3, 0.2, 0.05, 0.1};
    const std::array<double, 4> dbPerSecond{25.0, 80.0, 30.0, 400.0};
    std::vector<float> x((size_t)(2.0 * sr));
    std::array<double, 4> phases{};

    for (size_t i = 0; i < x.size(); ++i) {
      const double t = (double)i / sr - start;
      const double on = std::clamp(t / 0.001, 0.0, 1.0);
      double sum = 0.0;

      for (size_t k = 0; k < ratios.size(); ++k) {
        phases[k] += twoPi * f0 * ratios[k] / sr;
        sum += amps[k] * on *
               std::pow(10.0, -dbPerSecond[k] * std::max(0.0, t) / 20.0) *
               std::sin(phases[k]);
      }

      x[i] = (float)sum;
    }

    const auto r = resynthesis::analyse(x, sr);
    check(r.outcome == resynthesis::Outcome::Made, "it makes settings");

    if (!bar) {
      check(r.rootPartial == 1 && within(r.fundamentalHz, f0, 2.0),
            "a harmonic note stays on partial 1 (root " +
                std::to_string(r.rootPartial) + ")");
      continue;
    }

    check(r.rootPartial == 4 && within(r.fundamentalHz, f0 / 4.0, 1.0),
          "the bar's pitch goes on partial 4 (root " +
              std::to_string(r.rootPartial) + ", first partial " +
              std::to_string(r.fundamentalHz) + " Hz)");

    const auto relative = [&r](int partial) {
      return 20.0 * std::log10(std::max(1.0e-9f,
                                        r.partials[(size_t)partial - 1].level) /
                               r.partials[3].level);
    };

    check(within(relative(11), 20.0 * std::log10(0.2 / 0.3), 3.0) &&
              within(relative(18), 20.0 * std::log10(0.05 / 0.3), 4.0),
          "partials 11 and 18 carry the tones at 2.75 and 4.5 times (" +
              std::to_string(relative(11)) + " and " +
              std::to_string(relative(18)) + " dB)");

    check(r.partials[20].level > 0.0f &&
              within(relative(21), 20.0 * std::log10(0.1 / 0.3), 4.0),
          "partial 21 carries the tone gone within a tenth of a second (" +
              std::to_string(relative(21)) + " dB)");

    bool quiet = true;

    for (const int partial : {1, 2, 3, 5, 6, 12, 17, 19})
      quiet = quiet && exactly(r.partials[(size_t)partial - 1].level, 0.0f);

    check(quiet, "the partials with nothing of their own stay off");
  }
}

// -----------------------------------------------------------------------------
// Resynthesis leaves a click at the strike, which every partial's window
// reads, to the thump, and reads a quiet partial under it by what rings on.
// -----------------------------------------------------------------------------
void testResynthesisStrikeClick() {
  section("Resynthesis: a click at the strike over a quiet partial");

  constexpr double sr = 48000.0;
  constexpr double twoPi = 6.283185307179586;
  constexpr double start = 0.05, f0 = 220.0;
  constexpr std::array<double, 4> amps{0.3, 0.15, 0.003, 0.1};
  std::vector<float> x((size_t)(1.5 * sr));
  std::array<double, 4> phases{};

  for (size_t i = 0; i < x.size(); ++i) {
    const double t = (double)i / sr - start;
    const double on = std::clamp(t / 0.002, 0.0, 1.0);
    const double fall = std::pow(10.0, -20.0 * std::max(0.0, t) / 20.0);
    double sum = 0.0;

    for (size_t k = 0; k < amps.size(); ++k) {
      phases[k] += twoPi * f0 * (double)(k + 1) / sr;
      sum += amps[k] * on * fall * std::sin(phases[k]);
    }

    // A click a millisecond long, as loud as the note.
    if (t >= 0.0 && t < 0.001)
      sum += 0.5 * std::sin(twoPi * t / 0.001);

    x[i] = (float)sum;
  }

  const auto r = resynthesis::analyse(x, sr);
  check(r.outcome == resynthesis::Outcome::Made, "it makes settings");
  const double db = 20.0 * std::log10(std::max(1.0e-9f, r.partials[2].level) /
                                      r.partials[0].level);
  const double made = 20.0 * std::log10(0.003 / 0.3);
  check(within(db, made, 4.0), "partial 3 is read by what rings on (" +
                                   std::to_string(db) + " dB, made " +
                                   std::to_string(made) + " dB)");
}

// -----------------------------------------------------------------------------
// Resynthesis puts a thud under the pitch on the channel under it, on a root
// on partial 2, and leaves a note without one on partial 1.
// -----------------------------------------------------------------------------
// A low thud that rings on after it peaks, as a soundboard gives under a
// hard hammer.
void testResynthesisRingingThud() {
  section("Resynthesis: a thud that rings on");

  // A note at 330 Hz with 16 partials, or 32 with the ones above the 16th at
  // -21 dB together, and a thud at 45 Hz as loud as the loudest partial that
  // rises in 20 ms and falls 40 dB over 300 ms. Its power over a period of
  // the pitch drops to nothing at each of the thud's crossings.
  constexpr double sr = 48000.0;
  constexpr double twoPi = 6.283185307179586;
  constexpr double start = 0.05, f0 = 330.0;

  const auto make = [&](double upper) {
    std::vector<float> x((size_t)(2.5 * sr));

    for (size_t i = 0; i < x.size(); ++i) {
      const double t = (double)i / sr - start;
      const double on = std::clamp(t / 0.002, 0.0, 1.0);
      const double fall = std::pow(10.0, -12.0 * std::max(0.0, t) / 20.0);
      double sum = 0.0;

      for (int k = 1; k <= 32; ++k) {
        const double amp = k <= 16 ? 0.3 / k : upper;

        if (k * f0 < 0.45 * sr)
          sum += amp * on * fall * std::sin(twoPi * f0 * k * (double)i / sr);
      }

      const double swell =
          t < 0.0    ? 0.0
          : t < 0.02 ? t / 0.02
                     : std::pow(10.0, -40.0 * (t - 0.02) / 0.3 / 20.0);
      sum += 0.3 * swell * std::sin(twoPi * 45.0 * (double)i / sr);
      x[i] = (float)sum;
    }

    return resynthesis::analyse(x, sr);
  };

  const auto r = make(0.0);
  const auto &c = r.partials[0];

  check(r.rootPartial == 2, "the thud takes channel 1 (root " +
                                std::to_string(r.rootPartial) + ")");
  check(c.level > 0.0f && c.decay >= 0.15f && c.decay <= 0.6f,
        "the thud rings on (decay " + std::to_string(c.decay) + " s)");
  check(c.delay + c.attack <= 0.035f,
        "the thud peaks near where it does (delay " + std::to_string(c.delay) +
            ", attack " + std::to_string(c.attack) + " s)");
  // Its channel sits at 165 Hz, well over an octave above it, so it
  // sounds as low as the Rise shape takes it.
  check(within(c.shiftCents, -1200.0f, 1.0f),
        "the thud sounds an octave under its channel (" +
            std::to_string(c.shiftCents) + " cents)");

  // The partials above the 16th are part of the note's tone, which keeps
  // their channels.
  const auto bright = make(0.006);
  check(bright.rootPartial == 1 && bright.partials[16].level > 0.0f,
        "the partials above the 16th keep their channels (root " +
            std::to_string(bright.rootPartial) + ")");
}

void testResynthesisThud() {
  section("Resynthesis: a thud under the pitch");

  // A plucked note at 220 Hz, and a thud at 100 Hz that rises for 20 ms
  // and dies away within 60 ms of that, as a hammer and soundboard make.
  constexpr double sr = 48000.0;
  constexpr double twoPi = 6.283185307179586;
  constexpr double start = 0.05, f0 = 220.0;
  constexpr std::array<double, 6> amps{0.3, 0.2, 0.12, 0.08, 0.05, 0.03};

  const auto make = [&](double thud) {
    std::vector<float> x((size_t)(2.5 * sr));
    std::array<double, 6> phases{};
    double thudPhase = 0.0;

    for (size_t i = 0; i < x.size(); ++i) {
      const double t = (double)i / sr - start;
      const double on = std::clamp(t / 0.002, 0.0, 1.0);
      const double fall = std::pow(10.0, -12.0 * std::max(0.0, t) / 20.0);
      double sum = 0.0;

      for (size_t k = 0; k < amps.size(); ++k) {
        phases[k] += twoPi * f0 * (double)(k + 1) / sr;
        sum += amps[k] * on * fall * std::sin(phases[k]);
      }

      thudPhase += twoPi * 100.0 / sr;
      const double swell =
          t < 0.0    ? 0.0
          : t < 0.02 ? t / 0.02
                     : std::pow(10.0, -40.0 * (t - 0.02) / 0.06 / 20.0);
      sum += thud * swell * std::sin(thudPhase);
      x[i] = (float)sum;
    }

    return resynthesis::analyse(x, sr);
  };

  const auto with = make(0.2);
  check(with.outcome == resynthesis::Outcome::Made, "it makes settings");
  check(with.rootPartial == 2 && within(with.fundamentalHz, 110.0, 2.0),
        "the thud puts the root on partial 2 (root " +
            std::to_string(with.rootPartial) + ", channel 1 at " +
            std::to_string(with.fundamentalHz) + " Hz)");
  const auto &c = with.partials[0];
  const double db =
      20.0 * std::log10(std::max(1.0e-9f, c.level) / with.partials[1].level);
  const double made = 20.0 * std::log10(0.2 / 0.3);
  check(within(db, made, 4.0), "the thud is as loud as it was made (" +
                                   std::to_string(db) + " dB, made " +
                                   std::to_string(made) + " dB)");
  check(c.sustain == 0.0f && within(c.delay + c.attack, 0.02, 0.01) &&
            c.decay < 0.2f,
        "the thud rises and dies away (delay " + std::to_string(c.delay) +
            ", attack " + std::to_string(c.attack) + ", decay " +
            std::to_string(c.decay) + " s)");
  check(with.partials[1].level > 0.0f && with.partials[3].level > 0.0f &&
            with.partials[2].level == 0.0f,
        "the partials move to the even channels");
  // Its channel sits at 110 Hz, 165 cents above the thud.
  check(within(c.shiftCents, -165.0f, 50.0f),
        "the thud sounds at its own pitch (" + std::to_string(c.shiftCents) +
            " cents from its channel)");

  const auto without = make(0.0);
  check(without.rootPartial == 1 && within(without.fundamentalHz, 220.0, 2.0),
        "without a thud the root stays on partial 1 (root " +
            std::to_string(without.rootPartial) + ")");
}

// Resynthesis places a short thud where it was, at its own speed, however
// the low-pass it is read through delays and spreads it.
void testResynthesisFastThud() {
  section("Resynthesis: a short thud keeps its timing");

  // The plucked note at 220 Hz, and a thud at 100 Hz that rises in 2 ms and
  // falls 40 dB in 60 ms, as a drum's head does.
  constexpr double sr = 48000.0;
  constexpr double twoPi = 6.283185307179586;
  constexpr double start = 0.05, f0 = 220.0;
  constexpr std::array<double, 6> amps{0.3, 0.2, 0.12, 0.08, 0.05, 0.03};

  std::vector<float> x((size_t)(2.5 * sr));
  std::array<double, 6> phases{};
  double thudPhase = 0.0;

  for (size_t i = 0; i < x.size(); ++i) {
    const double t = (double)i / sr - start;
    const double on = std::clamp(t / 0.002, 0.0, 1.0);
    const double fall = std::pow(10.0, -12.0 * std::max(0.0, t) / 20.0);
    double sum = 0.0;

    for (size_t k = 0; k < amps.size(); ++k) {
      phases[k] += twoPi * f0 * (double)(k + 1) / sr;
      sum += amps[k] * on * fall * std::sin(phases[k]);
    }

    thudPhase += twoPi * 100.0 / sr;
    const double swell =
        t < 0.0     ? 0.0
        : t < 0.002 ? t / 0.002
                    : std::pow(10.0, -40.0 * (t - 0.002) / 0.06 / 20.0);
    sum += 0.2 * swell * std::sin(thudPhase);
    x[i] = (float)sum;
  }

  const auto r = resynthesis::analyse(x, sr);
  check(r.rootPartial == 2, "the thud takes channel 1 (root " +
                                std::to_string(r.rootPartial) + ")");

  const auto &c = r.partials[0];
  check(c.delay + c.attack < 0.007f,
        "it peaks within a few milliseconds of the note's start, as it was "
        "made (delay " +
            std::to_string(c.delay * 1000.0f) + " ms, attack " +
            std::to_string(c.attack * 1000.0f) + " ms)");

  const double db =
      20.0 * std::log10(std::max(1.0e-9f, c.level) / r.partials[1].level);
  const double made = 20.0 * std::log10(0.2 / 0.3);
  check(within(db, made, 3.0), "and is as loud as it was made (" +
                                   std::to_string(db) + " dB, made " +
                                   std::to_string(made) + " dB)");

  // The envelope's level 60 ms after its peak, with no sustain.
  Envelope e;
  e.setSampleRate(sr);
  e.configure(0.0f, c.attack, c.decay, 0.0f, 0.001f, 0.0f, c.decay);
  e.noteOn(true);
  float later = 0.0f;

  for (int i = 0; i < (int)std::lround((c.attack + 0.06) * sr); ++i)
    later = e.tick();

  const double fallDb = 20.0 * std::log10(std::max(1.0e-9f, later));
  check(within(fallDb, -40.0, 8.0),
        "and falls 40 dB in 60 ms, as it was made (" + std::to_string(fallDb) +
            " dB)");
}

// -----------------------------------------------------------------------------
// Resynthesis plays a tone between the partials on a free channel, moved to
// it by its pitch shape, and leaves a noisy strike's peaks alone.
// -----------------------------------------------------------------------------
void testResynthesisToneBetween() {
  section("Resynthesis: a tone between the partials takes a free channel");

  // A struck tine at 700 Hz with its second and third harmonics, a tone at
  // 1.42 times its pitch 23.5 dB under it that rings nearly as long, and a
  // ping at 11.3 times its pitch that dies in 80 ms, over a 3 ms click. Or
  // the harmonics alone under a loud burst of noise.
  constexpr double sr = 48000.0;
  constexpr double twoPi = 6.283185307179586;
  constexpr double start = 0.05, f0 = 700.0;
  const auto make = [&](bool tones) {
    std::vector<float> x((size_t)(2.5 * sr));
    std::array<double, 5> phases{};
    const std::array<double, 5> ratios{1.0, 2.0, 3.0, 1.42, 11.3};
    const std::array<double, 5> amps{0.3, 0.03, 0.01, 0.02, 0.05};
    const std::array<double, 5> fallDbPerSecond{18.0, 27.0, 17.0, 22.0, 500.0};
    uint32_t seed = 12345u;
    double last = 0.0;

    for (size_t i = 0; i < x.size(); ++i) {
      const double t = (double)i / sr - start;
      const double on = std::clamp(t / 0.001, 0.0, 1.0);
      double sum = 0.0;

      for (size_t k = 0; k < phases.size(); ++k) {
        phases[k] += twoPi * f0 * ratios[k] / sr;

        if (k < 3 || tones)
          sum += amps[k] * on *
                 std::pow(10.0, -fallDbPerSecond[k] * std::max(0.0, t) / 20.0) *
                 std::sin(phases[k]);
      }

      // Noise with its low end taken out, so it brings no thud.
      seed = seed * 1664525u + 1013904223u;
      const double white = (double)(seed >> 8) / 8388608.0 - 1.0;
      const double high = white - last;
      last = white;
      const double burst = tones ? (t >= 0.0 && t < 0.003 ? 0.05 : 0.0)
                                 : (t >= 0.0 ? 0.5 * std::exp(-t / 0.05) : 0.0);
      x[i] = (float)(sum + burst * high);
    }

    return resynthesis::analyse(x, sr);
  };

  // Where a channel sounds, its place moved by its pitch shape.
  const auto soundsAt = [](const resynthesis::Result &r, size_t h) {
    const auto n = (double)(h + 1);
    const double b = stiffnessFor((double)r.stretchCents);
    return n * r.fundamentalHz * std::sqrt(1.0 + b * n * n) *
           std::exp2((double)r.partials[h].shiftCents / 1200.0);
  };
  const auto channelNear = [&soundsAt](const resynthesis::Result &r,
                                       double hz) {
    for (size_t h = 0; h < kNumHarmonics; ++h)
      if (r.partials[h].level > 0.0f &&
          std::abs(1200.0 * std::log2(soundsAt(r, h) / hz)) <= 10.0)
        return (int)h;
    return -1;
  };

  const auto r = make(true);
  check(r.rootPartial == 2, "the pitch moves to partial 2, which leaves a "
                            "channel free near the tone (root " +
                                std::to_string(r.rootPartial) + ")");

  const int pitch = channelNear(r, f0);
  const int between = channelNear(r, 1.42 * f0);
  check(pitch >= 0 && between >= 0 &&
            r.partials[(size_t)between].shiftCents < 0.0f,
        "the tone sounds on a channel moved down to it (channel " +
            std::to_string(between + 1) + ")");

  if (pitch >= 0 && between >= 0) {
    const double db = 20.0 * std::log10(r.partials[(size_t)between].level /
                                        r.partials[(size_t)pitch].level);
    const double made = 20.0 * std::log10(0.02 / 0.3);
    check(within(db, made, 6.0), "and as loud as it was made (" +
                                     std::to_string(db) + " dB, made " +
                                     std::to_string(made) + " dB)");
    check(within(r.partials[(size_t)between].decay, 40.0 / 22.0, 0.6),
          "and rings as long (decay " +
              std::to_string(r.partials[(size_t)between].decay) + " s)");
  }

  const int ping = channelNear(r, 11.3 * f0);
  check(ping >= 0 && r.partials[(size_t)ping].decay < 0.2f,
        "the ping sounds and dies away (decay " +
            std::to_string(ping >= 0 ? r.partials[(size_t)ping].decay : 0.0f) +
            " s)");

  const auto noisy = make(false);
  bool held = true;

  for (const auto &c : noisy.partials)
    held = held && std::abs(c.shiftCents) <= 0.0f;

  check(held, "the peaks of a noisy strike take no channel");
}

// -----------------------------------------------------------------------------
// Resynthesis plays a key-off sound under the pitch on channel 1, and one
// between two partials on the channel between them.
// -----------------------------------------------------------------------------
void testResynthesisKeyOffUnderAndBetween() {
  section("Resynthesis: key-off sounds under and between the partials");

  // The plucked note at 220 Hz with its thud at 100 Hz, held for 1.5 s as
  // it falls 12 dB a second, and let go with a release of 60 ms. At the
  // key-off come a burst at 100 Hz, under the pitch, and one at 330 Hz,
  // halfway between partials 1 and 2, each rising for 5 ms and falling 40 dB
  // in 60 ms. Each stands more than 10 dB over what the note leaks into its
  // band before the key-off.
  constexpr double sr = 48000.0;
  constexpr double twoPi = 6.283185307179586;
  constexpr double start = 0.05, keyOff = 1.55, f0 = 220.0;
  constexpr std::array<double, 6> amps{0.3, 0.2, 0.12, 0.08, 0.05, 0.03};

  const auto make = [&](double burst) {
    std::vector<float> x((size_t)(2.5 * sr));
    std::array<double, 6> phases{};
    double lowPhase = 0.0, gapPhase = 0.0;

    const auto shape = [](double t, double rise, double fall) {
      return t < 0.0    ? 0.0
             : t < rise ? t / rise
                        : std::pow(10.0, -40.0 * (t - rise) / fall / 20.0);
    };

    for (size_t i = 0; i < x.size(); ++i) {
      const double t = (double)i / sr - start;
      const double on = std::clamp(t / 0.002, 0.0, 1.0);
      const double fall =
          std::pow(10.0, -12.0 * std::max(0.0, t) / 20.0) *
          std::pow(10.0,
                   -60.0 * std::max(0.0, t + start - keyOff) / 0.06 / 20.0);
      double sum = 0.0;

      for (size_t k = 0; k < amps.size(); ++k) {
        phases[k] += twoPi * f0 * (double)(k + 1) / sr;
        sum += amps[k] * on * fall * std::sin(phases[k]);
      }

      lowPhase += twoPi * 100.0 / sr;
      gapPhase += twoPi * 330.0 / sr;
      const double off = t + start - keyOff;
      sum += (0.2 * shape(t, 0.02, 0.06) + burst * shape(off, 0.005, 0.06)) *
             std::sin(lowPhase);
      sum += burst * shape(off, 0.005, 0.06) * std::sin(gapPhase);
      x[i] = (float)sum;
    }

    return resynthesis::analyse(x, sr);
  };

  const auto with = make(0.1);
  check(with.outcome == resynthesis::Outcome::Made && with.keyOffFound &&
            with.rootPartial == 2,
        "it makes settings with the root on partial 2 and a key-off");
  const auto &under = with.partials[0];
  check(under.offLevel > 0.0f && under.swell < 0.05f,
        "channel 1 swells at the key-off (to " +
            std::to_string(under.offLevel) + " in " +
            std::to_string(under.swell) + " s)");
  const auto &between = with.partials[2];
  check(between.level > 0.0f && between.offLevel == 1.0f &&
            between.swell < 0.05f && between.sustain == 0.0f,
        "channel 3, between partials 1 and 2, sounds at the key-off (level " +
            std::to_string(between.level) + ", swell " +
            std::to_string(between.swell) + " s)");

  const auto without = make(0.0);
  check(without.rootPartial == 2 && without.partials[0].offLevel == 0.0f &&
            without.partials[2].level == 0.0f,
        "without them channel 1 has no key-off and channel 3 stays off");
}

// -----------------------------------------------------------------------------
// Resynthesis reads a held partial's attack from where it grows in, past a
// click at the onset.
// -----------------------------------------------------------------------------
void testResynthesisClickBeforeRise() {
  section("Resynthesis: a click before a held partial grows in");

  // A held note at 330 Hz whose partials come in within 20 ms, except
  // partial 5: a 6 ms click at the onset at twice what it holds, silence,
  // then a rise from 40 to 100 ms to the level it holds, as a reed's upper
  // partials do after the key goes down. Read from the click, it starts at
  // once and falls 14 dB within 7 ms.
  constexpr double sr = 48000.0;
  constexpr double twoPi = 6.283185307179586;
  constexpr double start = 0.05, keyOff = 1.55, f0 = 330.0;
  constexpr std::array<double, 6> amps{0.3, 0.2, 0.12, 0.08, 0.05, 0.03};

  std::vector<float> x((size_t)(2.0 * sr));
  std::array<double, 6> phases{};

  for (size_t i = 0; i < x.size(); ++i) {
    const double t = (double)i / sr - start;
    const double on = std::clamp(t / 0.02, 0.0, 1.0);
    const double off =
        std::pow(10.0, -60.0 * std::max(0.0, t + start - keyOff) / 0.06 / 20.0);
    const double click = t >= 0.0 && t < 0.006 ? 2.0 : 0.0;
    const double rise = std::clamp((t - 0.04) / 0.06, 0.0, 1.0);
    double sum = 0.0;

    for (size_t k = 0; k < amps.size(); ++k) {
      phases[k] += twoPi * f0 * (double)(k + 1) / sr;
      const double shape = k == 4 ? std::max(click, rise) : on;
      sum += amps[k] * shape * off * std::sin(phases[k]);
    }

    x[i] = (float)sum;
  }

  const auto r = resynthesis::analyse(x, sr);
  check(r.outcome == resynthesis::Outcome::Made, "it makes settings");
  const int channel = 5 * r.rootPartial - 1;
  const auto &c = r.partials[(size_t)channel];
  check(c.delay + c.attack > 0.04f && c.sustain > 0.5f,
        "partial 5 grows in rather than starting at its click (delay " +
            std::to_string(c.delay) + ", attack " + std::to_string(c.attack) +
            " s, sustain " + std::to_string(c.sustain) + ")");
  const auto &first = r.partials[(size_t)r.rootPartial - 1];
  check(first.delay + first.attack < 0.03f,
        "partial 1 keeps its own fast rise (delay " +
            std::to_string(first.delay) + ", attack " +
            std::to_string(first.attack) + " s)");
}

// -----------------------------------------------------------------------------
// Resynthesis reads a fall onto the note, or a rise, as the Fall or Rise
// pitch shape, and a noise that starts at once with a short attack.
// -----------------------------------------------------------------------------
void testResynthesisFall() {
  section("Resynthesis: a fall onto the note");

  // Eight partials of note 50 that ring down over a second, every one on
  // the plugin's own Fall or Rise shape, 600 cents deep at 5 Hz.
  constexpr double sr = 48000.0;

  const auto make = [&](LfoShape shape, float cents) {
    auto p = resynthesisBase();

    for (int h = 0; h < 8; ++h) {
      auto &o = p.osc[(size_t)h];
      o.volume = 0.5f / (float)(h + 1);
      o.attack = 0.001f;
      o.decay = 1.0f;
      o.sustain = 0.0f;
      o.pmShape = shape;
      o.pmRateHz = 5.0f;
      o.pmDepthCents = cents;
    }

    return resynthesis::analyse(renderNote(p, 50, sr, 1.5, 2.0), sr);
  };

  const auto fall = make(LfoShape::Fall, 600.0f);
  check(within(fall.fallCents, 600.0, 100.0) && within(fall.fallHz, 5.0, 1.5),
        "a fall reads as one (" + std::to_string(fall.fallCents) +
            " cents at " + std::to_string(fall.fallHz) + " Hz)");
  // Read at a fixed pitch, partial 2 reads a 29 ms attack and partial 4 is
  // 3 dB loud, as each slides into its window.
  for (int h = 0; h < 4; ++h) {
    const auto &c = fall.partials[(size_t)h];
    const double db = decibels(c.level / fall.partials[0].level);
    const double made = decibels(1.0 / (double)(h + 1));
    check(c.delay + c.attack < 0.01f && within(db, made, 2.0),
          "partial " + std::to_string(h + 1) +
              " is read along the fall (attack " + std::to_string(c.attack) +
              " s, " + std::to_string(db) + " dB, made " +
              std::to_string(made) + " dB)");
  }

  const auto rise = make(LfoShape::Rise, 600.0f);
  check(within(rise.fallCents, -600.0, 100.0),
        "a rise reads as a negative fall (" + std::to_string(rise.fallCents) +
            " cents)");

  const auto steady = make(LfoShape::Sine, 0.0f);
  check(steady.fallCents == 0.0f, "a note on its pitch has no fall (" +
                                      std::to_string(steady.fallCents) +
                                      " cents)");

  // Noise that starts at once and dies away over a second, over partials
  // that die away within 0.15 s, as a snare's does. The hiss is read in
  // steps of about 20 ms here, which reads it rising over 16 ms, and its
  // attack is read again above the partials.
  auto p = resynthesisBase();

  for (int h = 0; h < 4; ++h) {
    auto &o = p.osc[(size_t)h];
    o.volume = 0.5f / (float)(h + 1);
    o.attack = 0.001f;
    o.decay = 0.15f;
    o.sustain = 0.0f;
  }

  p.noise.volume = 0.2f;
  p.noise.attack = 0.001f;
  p.noise.decay = 1.0f;
  p.noise.sustain = 0.0f;
  const auto hiss = resynthesis::analyse(renderNote(p, 50, sr, 1.5, 2.0), sr);
  check(hiss.noise.attack < 0.008f,
        "a noise that starts at once reads a short attack (" +
            std::to_string(hiss.noise.attack) + " s)");
}

// -----------------------------------------------------------------------------
// Resynthesis reads a vibrato whose upper partials swing far at its full
// depth, and leaves nothing of it to read as noise.

void testResynthesisFullVibrato() {
  section("Resynthesis: a wide vibrato read in full");

  // Thirty-two partials of middle C at one level, on one 34-cent vibrato at
  // 6 Hz. Read once, the vibrato came out at 11 cents, and the upper
  // partials it left swinging read as noise at full level.
  constexpr double sr = 48000.0;
  auto p = resynthesisBase();

  for (int h = 0; h < kNumHarmonics; ++h) {
    auto &o = p.osc[(size_t)h];
    o.volume = 0.3f;
    o.pmRateHz = 6.0f;
    o.pmDepthCents = 34.0f;
  }

  p.global.pitchModInPhase = true;
  const auto r = resynthesis::analyse(renderNote(p, 60, sr, 2.5, 2.9), sr);

  check(within(r.vibratoHz, 6.0, 0.05) && within(r.vibratoCents, 34.0, 2.0),
        "the vibrato is read at its depth (" + std::to_string(r.vibratoHz) +
            " Hz, " + std::to_string(r.vibratoCents) + " cents)");
  check(r.noise.level < 0.05f, "the partials are not read as noise (" +
                                   std::to_string(decibels(r.noise.level)) +
                                   " dB)");
}

// -----------------------------------------------------------------------------
// Resynthesis reads no wander from partials that beat without bending.

void testResynthesisBeatNotBend() {
  section("Resynthesis: a beat is not a bend");

  // Two partials of note 57 with nothing bending, each beside a second tone
  // that dies away faster: 2 Hz off the first and 3.4 Hz off the second,
  // with a little hiss. The phase turns at each dip, which read as a wander
  // of 7 to 8 cents before the dips were left out.
  constexpr double sr = 48000.0;
  constexpr double f0 = 220.0;
  constexpr double twoPi = 6.283185307179586;
  std::vector<float> x((size_t)(2.5 * sr));
  std::mt19937 gen(7);
  std::normal_distribution<double> hiss(0.0, 1.0);

  for (size_t i = 0; i < x.size(); ++i) {
    const double t = (double)i / sr;
    const double on = std::min(1.0, t / 0.002);
    double sum = 0.0;

    for (int k = 1; k <= 2; ++k) {
      const double a = 0.25 / k * on * std::exp(-t / 1.5);
      const double offHz = k == 1 ? 2.0 : 3.4;
      sum += a * std::sin(twoPi * k * f0 * t);
      sum +=
          0.9 * a * std::exp(-t / 0.6) * std::sin(twoPi * (k * f0 + offHz) * t);
    }

    x[i] = (float)(sum + 0.002 * hiss(gen));
  }

  const auto r = resynthesis::analyse(x, sr);

  check(r.wanderCents <= 0.0f,
        "no wander is read (" + std::to_string(r.wanderCents) + " cents)");
}

// -----------------------------------------------------------------------------
// Resynthesis gives a partial whose window reads its rise as instant the rise
// of the whole note.

void testResynthesisHiddenRise() {
  section("Resynthesis: a rise too short for a partial's window");

  // Six partials of note 45 that come up over 6 ms and fall back to about
  // half within 20 ms. Each partial's window is 27 ms long, which reads the
  // rise as instant, and every partial took the shortest attack.
  constexpr double sr = 48000.0;
  constexpr double f0 = 110.0;
  constexpr double twoPi = 6.283185307179586;
  std::vector<float> x((size_t)(2.0 * sr));

  for (size_t i = 0; i < x.size(); ++i) {
    const double t = (double)i / sr;
    const double on = std::min(1.0, t / 0.006) *
                      (0.55 + 0.45 * std::exp(-t / 0.012)) * std::exp(-t / 2.0);
    double sum = 0.0;

    for (int k = 1; k <= 6; ++k)
      sum += 0.2 / k * on * std::sin(twoPi * k * f0 * t);

    x[i] = (float)sum;
  }

  const auto r = resynthesis::analyse(x, sr);

  for (int h = 0; h < 6; ++h) {
    const auto &c = r.partials[(size_t)h];
    check(c.attack >= 0.0015f && c.delay + c.attack <= 0.008f,
          "partial " + std::to_string(h + 1) + " rises over " +
              std::to_string(1000.0f * c.attack) + " ms from " +
              std::to_string(1000.0f * c.delay) + " ms");
  }
}

// -----------------------------------------------------------------------------
// Resynthesis reads the attack of a partial that comes up at once and then
// ripples from where it first comes up.

void testResynthesisRippleAttack() {
  section("Resynthesis: an attack read through a ripple");

  // Six partials of note 57 that come up in 3 ms. The third ripples 16 times
  // a second from its top, dipping to half and coming back a little higher.
  // Read back from the higher top, it took 36 ms to come up.
  constexpr double sr = 48000.0;
  constexpr double f0 = 220.0;
  constexpr double twoPi = 6.283185307179586;
  std::vector<float> x((size_t)(2.5 * sr));

  for (size_t i = 0; i < x.size(); ++i) {
    const double t = (double)i / sr;
    const double on = std::min(1.0, t / 0.003);
    double sum = 0.0;

    for (int k = 1; k <= 6; ++k) {
      double a = 0.2 / k * on;

      if (k == 3)
        a *= 1.0 +
             0.25 * std::cos(twoPi * 16.0 * t) * std::min(1.3, 1.0 + t / 0.1);

      sum += a * std::sin(twoPi * k * f0 * t);
    }

    x[i] = (float)sum;
  }

  const auto r = resynthesis::analyse(x, sr);

  check(r.partials[2].attack < 0.01f,
        "the rippling partial comes up at once (" +
            std::to_string(r.partials[2].attack * 1000.0f) + " ms)");
}

// -----------------------------------------------------------------------------
// Resynthesis reads a hit at the start of a noise over its hiss into the Fall
// shape on the noise's level.

void testResynthesisNoiseHit() {
  section("Resynthesis: a hit at the start of the hiss");

  // Four partials of note 50 that ring down over a second, over a quiet
  // hiss that dies away as slowly. The hit is the plugin's own Fall shape on
  // the noise's level, half deep, which leaves half the hiss after it.
  constexpr double sr = 48000.0;

  const auto make = [&](float hitDepth) {
    auto p = resynthesisBase();

    for (int h = 0; h < 4; ++h) {
      auto &o = p.osc[(size_t)h];
      o.volume = 0.5f / (float)(h + 1);
      o.attack = 0.001f;
      o.decay = 1.0f;
      o.sustain = 0.0f;
    }

    p.noise.volume = 0.05f;
    p.noise.attack = 0.001f;
    p.noise.decay = 1.0f;
    p.noise.sustain = 0.0f;
    p.noise.amShape = LfoShape::Fall;
    p.noise.amRateHz = 20.0f;
    p.noise.amDepth = hitDepth;
    return resynthesis::analyse(renderNote(p, 50, sr, 1.5, 2.0), sr);
  };

  // The hiss's level against the loudest partial, in decibels, with what
  // the Fall leaves after the hit.
  const auto held = [](const resynthesis::Result &r) {
    float loudest = 0.0f;

    for (const auto &c : r.partials)
      loudest = std::max(loudest, c.level);

    return decibels((double)r.noise.level * (1.0 - (double)r.noiseHitDepth) /
                    (double)loudest);
  };

  const auto hit = make(0.5f);
  check(within(hit.noiseHitDepth, 0.5, 0.2) &&
            within(hit.noiseHitHz, 20.0, 10.0),
        "a hit on the hiss reads as the Fall shape (" +
            std::to_string(hit.noiseHitDepth) + " deep at " +
            std::to_string(hit.noiseHitHz) + " Hz)");

  const auto plain = make(0.0f);
  check(plain.noiseHitDepth <= 0.0f, "a plain hiss has no hit (" +
                                         std::to_string(plain.noiseHitDepth) +
                                         ")");

  // The plain hiss is twice what the Fall leaves of the hit's.
  check(within(held(hit), held(plain) - 6.0, 3.0),
        "the hiss after the hit holds its level (" + std::to_string(held(hit)) +
            " dB against " + std::to_string(held(plain) - 6.0) + " dB)");
}

// -----------------------------------------------------------------------------
// Resynthesis reads a struck partial's attack from its jump halfway up, and
// leaves a held partial's slow creep in its attack.
// -----------------------------------------------------------------------------
void testResynthesisJumpAttack() {
  section("Resynthesis: a partial that jumps halfway up and creeps on");

  // Partial 1 jumps to half its peak within a millisecond and creeps to the
  // peak over 40 ms. Struck, the note then falls 20 dB a second, held, it
  // stays.
  constexpr double sr = 48000.0;
  constexpr double twoPi = 6.283185307179586;
  constexpr double start = 0.05, f0 = 220.0;
  constexpr std::array<double, 4> amps{0.3, 0.15, 0.1, 0.05};

  const auto attackOf = [&](double dbPerSecond) {
    std::vector<float> x((size_t)(3.0 * sr));
    std::array<double, 4> phases{};

    for (size_t i = 0; i < x.size(); ++i) {
      const double t = (double)i / sr - start;
      const double on = std::clamp(t / 0.001, 0.0, 1.0);
      const double creep = 0.5 + 0.5 * std::clamp(t / 0.04, 0.0, 1.0);
      const double fall =
          std::pow(10.0, -dbPerSecond * std::max(0.0, t - 0.04) / 20.0);
      double sum = 0.0;

      for (size_t k = 0; k < amps.size(); ++k) {
        phases[k] += twoPi * f0 * (double)(k + 1) / sr;
        sum +=
            amps[k] * on * (k == 0 ? creep : 1.0) * fall * std::sin(phases[k]);
      }

      x[i] = (float)sum;
    }

    const auto r = resynthesis::analyse(x, sr);
    check(r.outcome == resynthesis::Outcome::Made, "it makes settings");
    return (double)r.partials[0].attack;
  };

  const double struck = attackOf(20.0);
  check(struck < 0.015, "a struck partial rises with its jump (" +
                            std::to_string(struck * 1000.0) + " ms)");

  const double held = attackOf(0.0);
  check(held > 0.02, "a held partial keeps its creep (" +
                         std::to_string(held * 1000.0) + " ms)");
}

// -----------------------------------------------------------------------------
// Resynthesis makes a strike's click a burst as short as the click, and
// leaves a tone over the highest channel, which no channel plays, out of it.
// -----------------------------------------------------------------------------
void testResynthesisShortStrike() {
  section("Resynthesis: a click at the strike over a tone no channel plays");

  // A bar, as in testResynthesisRoot, struck with a click a millisecond
  // long, and with a tone at 8.65 times the pitch gone within a tenth of a
  // second, past the 32nd partial of a series on partial 4.
  constexpr double sr = 48000.0;
  constexpr double twoPi = 6.283185307179586;
  constexpr double start = 0.05, f0 = 880.0;
  constexpr std::array<double, 5> ratios{1.0, 2.75, 4.5, 5.25, 8.65};
  constexpr std::array<double, 5> amps{0.3, 0.2, 0.05, 0.1, 0.1};
  constexpr std::array<double, 5> dbPerSecond{25.0, 80.0, 30.0, 400.0, 300.0};
  std::vector<float> x((size_t)(2.0 * sr));
  std::array<double, 5> phases{};

  for (size_t i = 0; i < x.size(); ++i) {
    const double t = (double)i / sr - start;
    const double on = std::clamp(t / 0.001, 0.0, 1.0);
    double sum = 0.0;

    for (size_t k = 0; k < ratios.size(); ++k) {
      phases[k] += twoPi * f0 * ratios[k] / sr;
      sum += amps[k] * on *
             std::pow(10.0, -dbPerSecond[k] * std::max(0.0, t) / 20.0) *
             std::sin(phases[k]);
    }

    if (t >= 0.0 && t < 0.001)
      sum += 0.5 * std::sin(twoPi * t / 0.001);

    x[i] = (float)sum;
  }

  const auto r = resynthesis::analyse(x, sr);
  check(r.outcome == resynthesis::Outcome::Made && r.rootPartial == 4,
        "it makes settings on partial 4");
  check(r.noise.level > 0.0f && r.noise.decay <= 0.006f,
        "the burst is as short as the click (decay " +
            std::to_string(r.noise.decay * 1000.0f) + " ms)");
}

// -----------------------------------------------------------------------------
// Resynthesis makes a key's noise that holds for a while at the strike and
// then stops a burst that arrives at once and lasts as long, not one that
// swells all through it and is cut off.
// -----------------------------------------------------------------------------
void testResynthesisHeldStrike() {
  section("Resynthesis: a key's noise that holds and stops at the strike");

  // Partials rising over 0.3 s, under 20 ms of noise whose last 2 ms are
  // louder, so its loudest point is at its end.
  constexpr double sr = 48000.0;
  constexpr double twoPi = 6.283185307179586;
  constexpr double start = 0.05, f0 = 330.0, held = 0.02;
  std::vector<float> x((size_t)(2.0 * sr));
  std::array<double, 8> phases{};
  uint32_t seed = 12345u;

  for (size_t i = 0; i < x.size(); ++i) {
    const double t = (double)i / sr - start;
    const double on = std::clamp(t / 0.3, 0.0, 1.0);
    double sum = 0.0;

    for (size_t k = 0; k < phases.size(); ++k) {
      phases[k] += twoPi * f0 * (double)(k + 1) / sr;
      sum += 0.3 / (double)(k + 1) * on * std::sin(phases[k]);
    }

    seed = seed * 1664525u + 1013904223u;

    if (t >= 0.0 && t < held)
      sum += 0.1 * (t > held - 0.002 ? 1.4 : 1.0) *
             ((double)(seed >> 8) / 8388608.0 - 1.0);

    x[i] = (float)sum;
  }

  const auto r = resynthesis::analyse(x, sr);
  check(r.outcome == resynthesis::Outcome::Made, "it makes settings");
  check(r.noise.level > 0.0f && r.noise.delay <= 0.005f &&
            r.noise.attack <= 0.005f && r.noise.decay >= 0.015f,
        "the burst arrives at once and lasts (delay " +
            std::to_string(r.noise.delay * 1000.0f) + " ms, attack " +
            std::to_string(r.noise.attack * 1000.0f) + " ms, decay " +
            std::to_string(r.noise.decay * 1000.0f) + " ms)");
}

// -----------------------------------------------------------------------------
// Resynthesis reads a partial that swells and dips steadily on its own, as two
// reeds a little apart beat, back as that partial's own sine tremolo, at the
// top of its swing, and leaves the steady ones steady.
// -----------------------------------------------------------------------------
void testResynthesisOwnTremolo() {
  section("Resynthesis: a partial's own steady tremolo");

  constexpr double sr = 48000.0;
  auto p = resynthesisBase();

  for (int h = 0; h < 8; ++h) {
    p.osc[(size_t)h].volume = 0.5f / (float)(h + 1);
    p.osc[(size_t)h].sustain = 1.0f;
  }

  auto &o = p.osc[2];
  o.amShape = LfoShape::Sine;
  o.amRateHz = 0.8f;
  o.amDepth = 0.9f;

  const auto r = resynthesis::analyse(renderNote(p, 57, sr, 4.0, 4.4), sr);
  check(r.outcome == resynthesis::Outcome::Made, "it makes settings");
  check(exactly(r.tremoloDepth, 0.0f), "the note has no tremolo of its own");

  for (const int h : {0, 1, 3, 4})
    check(exactly(r.partials[(size_t)h].tremoloDepth, 0.0f),
          channelName(h) + " holds steady (" +
              std::to_string(r.partials[(size_t)h].tremoloDepth) + ")");

  const auto &c = r.partials[2];
  const double top =
      decibels(c.level * c.sustain / r.partials[0].level) - decibels(1.0 / 3.0);
  check(within(c.tremoloHz, 0.8, 0.1) && within(c.tremoloDepth, 0.9, 0.12),
        "partial 3 swells as it was made (" + std::to_string(c.tremoloDepth) +
            " deep at " + std::to_string(c.tremoloHz) + " Hz)");
  check(std::abs(top) < 2.0, "partial 3 holds at the top of its swing (" +
                                 std::to_string(top) + " dB)");

  auto again = resynthesisBase();
  resynthesis::applyTo(r, again);
  check(again.osc[2].amShape == LfoShape::Sine &&
            exactly(again.osc[2].amDepth, c.tremoloDepth) &&
            exactly(again.osc[2].amRateHz, c.tremoloHz) &&
            exactly(again.osc[0].amDepth, 0.0f),
        "applyTo sets the sine tremolo on the partial that swells");
}

// -----------------------------------------------------------------------------
// Resynthesis reads a partial whose pitch bends fast on its own, as a chorus
// bends it, back as that partial's Random pitch shape, and leaves the still
// ones still.
// -----------------------------------------------------------------------------
void testResynthesisChorus() {
  section("Resynthesis: each partial's own fast pitch movement");

  constexpr double sr = 48000.0;
  auto p = resynthesisBase();

  for (int h = 0; h < 8; ++h) {
    p.osc[(size_t)h].volume = 0.5f / (float)(h + 1);
    p.osc[(size_t)h].sustain = 1.0f;
  }

  for (const int h : {3, 7}) {
    auto &o = p.osc[(size_t)h];
    o.pmShape = LfoShape::Random;
    o.pmRateHz = 30.0f;
    o.pmDepthCents = 12.0f;
  }

  const auto r = resynthesis::analyse(renderNote(p, 57, sr, 3.5, 3.9), sr);
  check(r.outcome == resynthesis::Outcome::Made, "it makes settings");

  for (const int h : {0, 2, 4, 6})
    check(exactly(r.partials[(size_t)h].chorusCents, 0.0f),
          channelName(h) + " holds its pitch (" +
              std::to_string(r.partials[(size_t)h].chorusCents) + " cents)");

  for (const int h : {3, 7}) {
    const auto &c = r.partials[(size_t)h];
    check(within(c.chorusCents, 12.0, 4.0) && c.chorusHz >= 15.0f,
          channelName(h) + " bends as it was made (" +
              std::to_string(c.chorusCents) + " cents at " +
              std::to_string(c.chorusHz) + " Hz)");
  }

  auto again = resynthesisBase();
  resynthesis::applyTo(r, again);
  check(again.osc[3].pmShape == LfoShape::Random &&
            exactly(again.osc[3].pmDepthCents, r.partials[3].chorusCents) &&
            exactly(again.osc[3].pmRateHz, r.partials[3].chorusHz),
        "applyTo sets the Random pitch shape on the partials that bend");
}

// -----------------------------------------------------------------------------
// Resynthesis reads the partials' own pitch wander back as the Random pitch
// shape, and a note whose partials hold still reads none.
// -----------------------------------------------------------------------------
void testResynthesisWander() {
  section("Resynthesis: the partials' own pitch wander");

  constexpr double sr = 48000.0;
  auto p = resynthesisBase();

  for (int h = 0; h < 8; ++h)
    p.osc[(size_t)h].volume = 0.5f / (float)(h + 1);

  const auto still = resynthesis::analyse(renderNote(p, 57, sr, 2.5, 2.9), sr);
  check(exactly(still.wanderCents, 0.0f) && exactly(still.vibratoCents, 0.0f),
        "partials that hold still read no wander (" +
            std::to_string(still.wanderCents) + " cents)");

  for (const auto &[hz, cents] :
       {std::pair{1.5f, 6.0f}, std::pair{4.0f, 4.0f}, std::pair{4.0f, 12.0f}}) {
    for (int h = 0; h < 8; ++h) {
      p.osc[(size_t)h].pmShape = LfoShape::Random;
      p.osc[(size_t)h].pmRateHz = hz;
      p.osc[(size_t)h].pmDepthCents = cents;
    }

    const auto r = resynthesis::analyse(renderNote(p, 57, sr, 2.5, 2.9), sr);
    const auto what =
        std::to_string(cents) + " cents at " + std::to_string(hz) + " Hz";

    check(within(r.wanderCents, cents, 0.4 * cents),
          what + ": the depth reads back (" + std::to_string(r.wanderCents) +
              " cents)");
    check(within(r.wanderHz, hz, 0.5 * hz), what + ": the rate reads back (" +
                                                std::to_string(r.wanderHz) +
                                                " Hz)");
    check(exactly(r.vibratoCents, 0.0f), what + ": it is no vibrato");

    auto again = resynthesisBase();
    resynthesis::applyTo(r, again);
    check(again.osc[1].pmShape == LfoShape::Random &&
              exactly(again.osc[1].pmRateHz, r.wanderHz) &&
              exactly(again.osc[1].pmDepthCents, r.wanderCents),
          what + ": applyTo sets the Random pitch shape");
  }
}

void testResynthesisWidth() {
  section("Resynthesis: where each partial sits in a stereo recording");

  constexpr double sr = 48000.0;
  auto p = resynthesisBase();
  const std::array<float, 6> pans{0.0f, -0.6f, 0.6f, -1.0f, 0.3f, 0.0f};

  for (int h = 0; h < 6; ++h) {
    p.osc[(size_t)h].volume = 0.5f / (float)(h + 1);
    p.osc[(size_t)h].pan = pans[(size_t)h];
  }

  std::vector<float> right;
  const auto left = renderNote(p, 52, sr, 1.0, 1.4, &right);
  std::vector<float> middle(left.size()), side(left.size());

  for (size_t i = 0; i < left.size(); ++i) {
    middle[i] = 0.5f * (left[i] + right[i]);
    side[i] = 0.5f * (left[i] - right[i]);
  }

  const auto r = resynthesis::analyse(middle, sr, side);

  for (int h = 0; h < 6; ++h)
    check(within(r.partials[(size_t)h].pan, pans[(size_t)h], 0.05),
          channelName(h) + " sits where it was panned (" +
              std::to_string(r.partials[(size_t)h].pan) + " for " +
              std::to_string(pans[(size_t)h]) + ")");

  check(
      within(decibels(r.partials[1].level / r.partials[0].level), decibels(0.5),
             0.5),
      "the balance is the note's, from the middle (" +
          std::to_string(decibels(r.partials[1].level / r.partials[0].level)) +
          " dB)");

  auto again = resynthesisBase();
  resynthesis::applyTo(r, again);
  check(exactly(again.osc[1].pan, r.partials[1].pan), "applyTo sets the pan");

  // The same level on both sides, but the third partial a quarter of a
  // cycle apart on them, as two microphones apart or a chorus leave it. It
  // is heard on both sides, so it stays in the middle with the rest.
  constexpr double twoPi = 6.283185307179586;
  const int length = (int)(1.0 * sr);
  const double f0 = 220.0;
  std::vector<float> l((size_t)length), rr((size_t)length);

  for (int i = 0; i < length; ++i) {
    const double t = (double)i / sr;
    const double fade = std::min(1.0, t / 0.01);
    double a = 0.0, b = 0.0;

    for (int h = 1; h <= 4; ++h) {
      const double w = twoPi * f0 * h * t;
      const double level = 0.4 / h;
      a += level * std::sin(w);
      b += level * std::sin(w + (h == 3 ? 0.25 * twoPi : 0.0));
    }

    l[(size_t)i] = (float)(a * fade);
    rr[(size_t)i] = (float)(b * fade);
  }

  for (int i = 0; i < length; ++i) {
    middle[(size_t)i] = 0.5f * (l[(size_t)i] + rr[(size_t)i]);
    side[(size_t)i] = 0.5f * (l[(size_t)i] - rr[(size_t)i]);
  }

  middle.resize((size_t)length);
  side.resize((size_t)length);
  const auto wide = resynthesis::analyse(middle, sr, side);

  check(
      std::abs(wide.partials[2].pan) < 0.05f &&
          std::abs(wide.partials[0].pan) < 0.05f,
      "a partial as loud on both sides stays in the middle, in step or not (" +
          std::to_string(wide.partials[2].pan) + ", " +
          std::to_string(wide.partials[0].pan) + ")");

  // A recording with no side leaves every partial in the middle.
  const auto mono = resynthesis::analyse(middle, sr);
  check(exactly(mono.partials[2].pan, 0.0f), "one channel stays in the middle");
}

void testResynthesisKeyClick() {
  section("Resynthesis: a key click above the partials");

  // A held organ note with a short bright click 15 ms in, once the partials
  // are up, too quiet and too short to show against them across the whole
  // band.
  constexpr double sr = 48000.0;
  auto p = resynthesisBase();

  for (int h = 0; h < 8; ++h)
    p.osc[(size_t)h].volume = 0.5f / (float)(h + 1);

  auto x = renderNote(p, 48, sr, 1.0, 1.2);
  float peak = 0.0f;

  for (const float v : x)
    peak = std::max(peak, std::abs(v));

  int start = 0;

  while (start < (int)x.size() && std::abs(x[(size_t)start]) < 1.0e-4f)
    ++start;

  Xorshift noise(5);
  float last = 0.0f;

  for (int i = 0; i < (int)(0.02 * sr); ++i) {
    const float white = noise.bipolar();
    x[(size_t)(start + (int)(0.015 * sr) + i)] +=
        0.3f * peak * (white - last) *
        std::exp(-(float)i / (float)(0.003 * sr));
    last = white;
  }

  const auto r = resynthesis::analyse(x, sr);

  check(r.noise.level > 0.0f && within(r.noise.delay, 0.015, 0.005) &&
            r.noise.decay < 0.03f && r.noise.sustain < 0.01f,
        "the click is the noise channel's onset (level " +
            std::to_string(r.noise.level) + ", delay " +
            std::to_string(r.noise.delay) + " s, decay " +
            std::to_string(r.noise.decay) + " s, sustain " +
            std::to_string(r.noise.sustain) + ")");
  check(
      within(decibels(r.partials[1].level / r.partials[0].level), decibels(0.5),
             0.5),
      "the balance is the note's (" +
          std::to_string(decibels(r.partials[1].level / r.partials[0].level)) +
          " dB)");
}

void testResynthesisPartialKeyOff() {
  section("Resynthesis: a key-off sound in the partials");

  // A fading note whose lower partials jump back up as the key comes up, as
  // a damper meeting a string makes them, as the engine plays it.
  constexpr double sr = 48000.0;
  auto p = resynthesisBase();

  for (int h = 0; h < 8; ++h) {
    auto &o = p.osc[(size_t)h];
    o.volume = 0.5f / (float)(h + 1);
    o.decay = 3.0f;
    o.sustain = 0.0f;
    o.release = 0.05f;

    if (h < 4) {
      o.offLevel = 0.3f;
      o.swell = 0.01f;
      o.release = 0.25f;
    }
  }

  const auto r = resynthesis::analyse(renderNote(p, 52, sr, 2.0, 2.5), sr);

  check(r.keyOffFound && within(r.keyOffSeconds, 2.0, 0.02),
        "the key-off is found (" + std::to_string(r.keyOffSeconds) + " s)");

  for (int h = 0; h < 4; ++h) {
    const auto &c = r.partials[(size_t)h];
    check(c.offLevel > 0.0f &&
              within(decibels(c.offLevel), decibels(0.3), 6.0) &&
              c.swell < 0.05f,
          "partial " + std::to_string(h + 1) +
              " swells at the key-off (key-off level " +
              std::to_string(decibels(c.offLevel)) + " dB, swell " +
              std::to_string(c.swell) + " s)");
  }

  check(r.partials[5].offLevel <= 0.0f,
        "a partial that only fades has none (" +
            std::to_string(r.partials[5].offLevel) + ")");
  check(r.noise.offLevel <= 0.0f,
        "the noise takes nothing the partials make (key-off level " +
            std::to_string(r.noise.offLevel) + ")");

  auto again = resynthesisBase();
  resynthesis::applyTo(r, again);
  check(exactly(again.osc[0].offLevel, r.partials[0].offLevel) &&
            exactly(again.osc[0].swell, r.partials[0].swell),
        "applyTo sets the key-off stage");
}

void testResynthesisRendersBack() {
  section("Resynthesis: what is read sounds like what was played");

  constexpr double sr = 48000.0;
  auto p = resynthesisBase();
  p.global.stretchCents = 12.0f;

  for (int h = 0; h < 16; ++h) {
    auto &o = p.osc[(size_t)h];
    o.volume = 1.0f / std::sqrt((float)(h + 1));
    o.attack = 0.01f + 0.002f * (float)h;
    o.decay = 0.8f / (1.0f + 0.15f * (float)h);
    o.sustain = h < 4 ? 0.5f : 0.1f;
    o.release = 0.25f;
  }

  p.noise.volume = 0.05f;
  p.noise.colour = 0.7f;
  p.noise.sustain = 0.5f;

  const auto original = renderNote(p, 52, sr, 1.0, 1.6);
  const auto read = resynthesis::analyse(original, sr);

  auto again = p;
  resynthesis::applyTo(read, again);
  const auto remade = renderNote(again, 52, sr, 1.0, 1.6);

  // Each partial's level in 40 ms windows across the note, in each render,
  // against each render's own loudest fundamental, so the overall level
  // drops out. The levels are compared in dB wherever the original is within
  // 50 dB of its loudest partial.
  const double f0 = 440.0 * std::exp2((52.0 - 69.0) / 12.0);
  const int window = (int)(0.04 * sr);
  double worst = 0.0, sum = 0.0;
  int counted = 0;

  std::vector<std::vector<double>> a, b;

  for (int from = 0; from + window <= (int)original.size(); from += window) {
    const std::vector<float> wa(original.begin() + from,
                                original.begin() + from + window);
    const std::vector<float> wb(remade.begin() + from,
                                remade.begin() + from + window);
    a.emplace_back();
    b.emplace_back();

    for (int h = 0; h < 16; ++h) {
      const double hz =
          (h + 1) * f0 * std::exp2(inharmonicCents(h, 12.0) / 1200.0);
      a.back().push_back(binMagnitude(wa, hz, sr));
      b.back().push_back(binMagnitude(wb, hz, sr));
    }
  }

  double topA = 0.0, topB = 0.0;

  for (size_t f = 0; f < a.size(); ++f) {
    topA = std::max(topA, *std::max_element(a[f].begin(), a[f].end()));
    topB = std::max(topB, *std::max_element(b[f].begin(), b[f].end()));
  }

  for (size_t f = 0; f < a.size(); ++f)
    for (size_t h = 0; h < a[f].size(); ++h) {
      const double da = decibels(a[f][h] / topA);

      if (da < -50.0)
        continue;

      const double diff = std::abs(da - decibels(b[f][h] / topB));
      worst = std::max(worst, diff);
      sum += diff;
      ++counted;
    }

  const double mean = counted > 0 ? sum / counted : 99.0;

  check(read.outcome == resynthesis::Outcome::Made, "a note is read");
  check(mean < 1.0, "partials over time differ by under 1 dB on average (" +
                        std::to_string(mean) + " dB)");
  check(worst < 6.0, "and by under 6 dB at worst, the onset included (" +
                         std::to_string(worst) + " dB)");
}

int main() {
  // Unbuffered, so a crash leaves behind everything printed up to it. ctest
  // reads the output through a pipe, which buffers it. _IOLBF would be full
  // buffering on the Windows CRT.
  std::setvbuf(stdout, nullptr, _IONBF, 0);

  testTuningTable();
  testTemperaments();
  testAdaptiveTuning();
  testKeyTable();
  testAdaptiveChordTypes();
  testBlendEndpoints();
  testStretch();
  testStartPhase();
  testAttackFollowsTheKnob();
  testTracking();
  testSineTable();
  testCharacterTablesShared();
  testCharacter();
  testPedalFollowsKey();
  testPedalFeedbackSweep();
  testDriveVariants();
  testMeasuredCharacters();
  testWheelWobble();
  testWheelLeaks();
  testSynthesizerNoise();
  testHissOverKeys();
  testPdSumming();
  testSid6581();
  testUnitSpread();
  testRenderedSpectrum();
  testAliasing();
  testEnvelopeAndMuteSolo();
  testNoClickOnMute();
  testVoiceAllocation();
  testLegato();
  testGlide();
  testTempo();
  testAllSoundOffSilencesTheEffects();
  testMpeLegatoFallsBackToTheHeldFinger();
  testTopLineLegato();
  testOneVoicePerKey();
  testPerNoteChannels();
  testKarplusString();
  testStiffStrings();
  testSympatheticStrings();
  testSostenutoPedal();
  testHalfPedal();
  testStereoResonator();
  testFifthsAndChord();
  testHeldExpression();
  testActivity();
  testLampsFollowNewestNote();
  testPoolExhaustion();
  testLfoShapes();
  testFallAndRise();
  testAmpFallAndRise();
  testSyncToTheNote();
  testEveryAmpShapeIsClickFree();
  testModulation();
  testPartialAsAmpSource();
  testPartialAsPitchSource();
  testPartialFeedback();
  testNoiseAsSource();
  testModulationLoops();
  testModulatorsInPhase();
  testPerPartialVelocity();
  testVelocityCurve();
  testKeyboardRow();
  testPanning();
  testAftertouch();
  testDrift();
  testPartialMetering();
  testEnvelopeDelay();
  testKeyOffEnvelope();
  testLift();
  testKeyOffAfterSilentDecay();
  testStrikeVelocity();
  testSlideDisplacement();
  testNoiseChannel();
  testTapeEcho();
  testFirstRepeatIsAlreadyWorn();
  testBucketEcho();
  testDigitalEcho();
  testBusDrive();
  testBusDriveIsSmooth();
  testBusDriveIsFlat();
  testSidBusRunsOutOfRoom();
  testVcoMixer();
  testVcoWander();
  testWobble();
  testReverb();
  testPlateReverb();
  testSpringReverb();
  testLofi();
  testRendersRepeatAfterReset();
  testResynthesisHeldNote();
  testResynthesisPluckedStretched();
  testResynthesisNoise();
  testResynthesisRefusals();
  testResynthesisRendersBack();
  testResynthesisCharacter();
  testResynthesisCleanGaps();
  testResynthesisReleaseClick();
  testResynthesisMovingPartial();
  testResynthesisVibratoTremolo();
  testResynthesisThumpAndClack();
  testResynthesisKeyClick();
  testResynthesisWidth();
  testResynthesisPartialKeyOff();
  testResynthesisWander();
  testResynthesisSwellingHold();
  testResynthesisEnsembleRise();
  testResynthesisFlutter();
  testResynthesisChorus();
  testResynthesisOwnTremolo();
  testResynthesisFade();
  testResynthesisSpikeOverRing();
  testResynthesisRoot();
  testResynthesisStrikeClick();
  testResynthesisShortStrike();
  testResynthesisHeldStrike();
  testResynthesisJumpAttack();
  testResynthesisThud();
  testResynthesisFastThud();
  testResynthesisToneBetween();
  testResynthesisKeyOffUnderAndBetween();
  testResynthesisClickBeforeRise();
  testResynthesisFall();
  testResynthesisNoiseHit();
  testResynthesisFullVibrato();
  testResynthesisRippleAttack();
  testResynthesisBeatNotBend();
  testResynthesisHiddenRise();
  testResynthesisSteepHiss();
  testResynthesisBandEdge();
  testResynthesisRingingThud();
  benchmark();
  benchmarkLofi();

  std::printf("\n%d checks, %d failures\n", checks, failures);
  return failures == 0 ? 0 : 1;
}
