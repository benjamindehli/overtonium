#pragma once

#include "Drift.h"
#include "SineTable.h"

namespace ovt {

/// What shape a modulator traces.
///
/// The index is stored in presets and sessions, so entries are only ever
/// appended. Each destination's own list is kPitchShapes and kAmpShapes in
/// PluginParameters.h.
enum class LfoShape {
  Sine = 0,
  Triangle,
  Sawtooth,
  ReverseSawtooth,
  BipolarSquare,
  UnipolarSquare,
  SampleAndHold,
  Random,
  /// One-shot shapes, a pitch envelope: from the depth above the note, or
  /// below it, onto the note over one period of the rate. They play once per
  /// note. See Lfo::oneShotLevel.
  Fall,
  Rise,
  NumShapes
};

/// Whether a shape plays once per note.
inline constexpr bool isOneShot(LfoShape shape) noexcept {
  return shape == LfoShape::Fall || shape == LfoShape::Rise;
}

inline constexpr int kNumLfoShapes = (int)LfoShape::NumShapes;

/// One low-frequency modulator: a phase, and the points the random shapes
/// wander between.
///
/// Stepped once per control block. The amplitude gain ramps across a block,
/// which is what keeps the square shapes from clicking.
class Lfo {
public:
  void reset() noexcept {
    phase = 0.0;
    sinceNote = 0.0;
    for (auto &p : points)
      p = 0.0f;
  }

  /// At note-on. Fresh random points per note per partial, so the partials
  /// wander independently.
  void restart(Xorshift &rng) noexcept {
    phase = 0.0;
    sinceNote = 0.0;
    for (auto &p : points)
      p = rng.bipolar();
  }

  /// Starts the one-shot shapes again. Called on every note, whether or not
  /// the cycling shapes start again with it.
  void restartOneShot() noexcept { sinceNote = 0.0; }

  /// How far a one-shot shape still is from the note, 1 when the note starts
  /// and 0 after one turn, which is one period of the rate. The curve is
  /// exponential, like the envelope's decay, fast at first and slowing as it
  /// arrives. It is scaled to land on 0 exactly, so it arrives with no step.
  static float oneShotLevel(double turns) noexcept {
    if (turns >= 1.0)
      return 0.0f;

    if (turns <= 0.0)
      return 1.0f;

    // ln 1200: the plain exponential would still be a cent away at full
    // depth after one turn.
    constexpr double kSteep = 7.090076835776092;
    const double end = std::exp(-kSteep);

    return (float)((std::exp(-kSteep * turns) - end) / (1.0 - end));
  }

  /// Moves on by `increment` turns and returns where that lands. The random
  /// shapes draw a new point each time the phase wraps. All shapes share the
  /// phase, so changing shape mid-note carries on from the same phase.
  float advance(Xorshift &rng, double increment, LfoShape shape,
                double offsetTurns = 0.0) noexcept {
    phase += increment;

    // Held once it has arrived, so it never grows without end.
    sinceNote = std::min(sinceNote + increment, 2.0);

    while (phase >= 1.0) {
      phase -= 1.0;

      points[0] = points[1];
      points[1] = points[2];
      points[2] = points[3];
      points[3] = rng.bipolar();
    }

    return value(shape, offsetTurns);
  }

  /// Puts the phase at @p turns, 0 to 1, for a modulator lined up with the
  /// host's beat. A move forward wraps as advance does, drawing the random
  /// shapes' new points. A move back, which a host jumping back in the song
  /// asks for, sets the phase and keeps the points.
  void moveTo(Xorshift &rng, double turns) noexcept {
    auto ahead = turns - phase;
    ahead -= std::floor(ahead);

    if (ahead >= 0.5) {
      phase = turns - std::floor(turns);
      return;
    }

    phase += ahead;

    while (phase >= 1.0) {
      phase -= 1.0;

      points[0] = points[1];
      points[1] = points[2];
      points[2] = points[3];
      points[3] = rng.bipolar();
    }
  }

  /// Where it is sitting. The phase stays where it is.
  ///
  /// @param offsetTurns  added to the phase before the shape is read. The
  ///                     amplitude destination passes a quarter turn so a note
  ///                     starts at full level and dips.
  float value(LfoShape shape, double offsetTurns = 0.0) const noexcept {
    // The one-shot shapes read the time since the note and ignore the offset.
    if (shape == LfoShape::Fall)
      return oneShotLevel(sinceNote);

    if (shape == LfoShape::Rise)
      return -oneShotLevel(sinceNote);

    // The random shapes ignore the offset.
    if (shape == LfoShape::Random)
      return catmullRom(points, (float)phase);

    if (shape == LfoShape::SampleAndHold)
      return points[1];

    auto p = phase + offsetTurns;
    p -= std::floor(p);

    switch (shape) {
    case LfoShape::Sine:
      return SineTable::instance()((double)p);

    case LfoShape::Triangle:
      // Up from zero, over at a quarter, down through zero at a half.
      return p < 0.5 ? (float)(1.0 - 4.0 * std::abs(p - 0.25))
                     : (float)(4.0 * std::abs(p - 0.75) - 1.0);

    case LfoShape::Sawtooth:
      return (float)(2.0 * p - 1.0);

    case LfoShape::ReverseSawtooth:
      return (float)(1.0 - 2.0 * p);

    case LfoShape::BipolarSquare:
      return p < 0.5 ? 1.0f : -1.0f;

    case LfoShape::UnipolarSquare:
      return p < 0.5 ? 1.0f : 0.0f;

    case LfoShape::SampleAndHold:
    case LfoShape::Random:
    case LfoShape::Fall:
    case LfoShape::Rise:
    case LfoShape::NumShapes:
      break;
    }

    return 0.0f;
  }

private:
  double phase = 0.0;

  /// Turns since the note started, for the one-shot shapes. See restartOneShot.
  double sinceNote = 0.0;

  float points[4]{};
};

} // namespace ovt
