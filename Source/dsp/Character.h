#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "Drift.h"
#include "Harmonics.h"
#include "Measured.h"
#include "MeasuredCurveData.h"
#include "MeasuredCurves.h"
#include "SineTable.h"

namespace ovt {

/// Which oscillator each partial is, described as a circuit.
///
/// Every one is a sine oscillator, and they differ in how each falls short of
/// a perfect sine. Wheel and everything after it are measured from recordings.
/// See Measured.h and "Character" in DESIGN.md.
///
/// The index is saved, so a new one goes on the end. Declared here, away from
/// its parameter, because the DSP core is JUCE-free.
enum class Character {
  Pure = 0, ///< the table as sampled, cleaner than any circuit.
  Bulb,     ///< a Wien bridge held steady by a lamp, which lags
  Rail,     ///< a phase-shift oscillator grown into its own supply rail
  Diode,    ///< a triangle bent into a sine by two mismatched diodes
  Valve,    ///< a triode leaning over on one side before the other
  Opamp,    ///< an amplifier slower than the note asks
  Wheel,    ///< a tonewheel organ's generator, a wheel for every pitch
  Fm,       ///< a frequency modulation synthesizer's operator, alone
  Pd,       ///< a phase distortion synthesizer's oscillator, undistorted
  Sid,      ///< a sine through a 6581's measured converter
  Vco,      ///< an analogue oscillator's sine, through a mixer that clips
  Combo,    ///< a transistor combo organ's filtered square, on its 8' lever
  Motor,    ///< a spinning motor's coils, picked up by an inductor
  Coil,     ///< the same coils driven to sing while standing still
  NumCharacters
};

/// Whether a character comes from a recording. A recording is built at one
/// drive where the circuits are built at three.
inline bool isMeasured(Character c) noexcept {
  return c == Character::Wheel || c == Character::Fm || c == Character::Pd ||
         c == Character::Sid || c == Character::Vco || c == Character::Combo ||
         c == Character::Motor || c == Character::Coil;
}

/// What each one is called on the panel: named for the part that does it, or
/// for the method of synthesis for FM and PD.
inline const char *characterName(Character c) {
  switch (c) {
  case Character::Wheel:
    return "Wheel";
  case Character::Fm:
    return "FM";
  case Character::Pd:
    return "PD";
  case Character::Sid:
    return "6581";
  case Character::Vco:
    return "VCO";
  case Character::Combo:
    return "Combo";
  case Character::Motor:
    return "Motor";
  case Character::Coil:
    return "Coil";
  case Character::Bulb:
    return "Bulb";
  case Character::Rail:
    return "Rail";
  case Character::Diode:
    return "Diode";
  case Character::Valve:
    return "Valve";
  case Character::Opamp:
    return "Op-amp";

  // Listed case by case, so adding a character is a compiler error here until
  // it has been given a name.
  case Character::Pure:
  case Character::NumCharacters:
    break;
  }

  return "Pure";
}

/// Whether a character carries the hiss of the synthesizer it was recorded
/// from, which the engine adds from every note's power at once. See
/// SynthEngine::renderHiss.
inline bool hasSynthHiss(Character c) noexcept {
  switch (c) {
  case Character::Fm:
  case Character::Pd:
  case Character::Sid:
  case Character::Vco:
  case Character::Combo:
  case Character::Motor:
  case Character::Coil:
    return true;

  // Listed case by case, so adding a character is a compiler error here until
  // it has been decided.
  case Character::Pure:
  case Character::Bulb:
  case Character::Rail:
  case Character::Diode:
  case Character::Valve:
  case Character::Opamp:
  case Character::Wheel:
  case Character::NumCharacters:
    break;
  }

  return false;
}

/// How hard each unit's circuit is driven, as a multiple of the nominal.
///
/// Three variants. A variant per channel would mean a table per channel,
/// since the drive is baked into a table, and one table shared by every
/// oscillator is what keeps a character cheap. The middle one is the nominal
/// drive.
inline constexpr std::array<double, 3> kDriveVariants{0.85, 1.0, 1.15};

/// Which of those a unit uses by default.
inline constexpr int kNominalDrive = 1;

/// How much of that spread each circuit takes. The rate limit takes a third,
/// since its harmonics appear all at once as the wave starts to be limited and
/// the full spread would sound like different circuits.
inline double driveDepthFor(Character c) noexcept {
  return c == Character::Opamp ? 0.33 : 1.0;
}

/// What a unit's drive comes to for this circuit, as a multiple of nominal.
inline double driveFor(Character c, int variant) noexcept {
  const auto which = std::clamp(variant, 0, (int)kDriveVariants.size() - 1);

  return 1.0 + (kDriveVariants[(size_t)which] - 1.0) * driveDepthFor(c);
}

/// How many of those a character is built at: one for a recording, which has
/// a single fixed level of distortion.
inline int driveCountFor(Character c) noexcept {
  return isMeasured(c) ? 1 : (int)kDriveVariants.size();
}

/// How far apart thirty-two units built to the same spec end up, after tuning.
///
/// This is the fixed spread of a rack, separate from DRIFT, which wanders. It
/// makes the partials beat against each other and against the character's own
/// harmonics. See "Character" in DESIGN.md for the figures.
struct UnitTolerance {
  float cents = 0.0f;    ///< the most one unit is out by, after tuning
  float decibels = 0.0f; ///< and the most its level is out by
};

/// What each circuit holds to.
inline UnitTolerance unitToleranceFor(Character c) noexcept {
  switch (c) {
  // The lamp holds the level, and heats the bridge it regulates.
  case Character::Bulb:
    return {1.5f, 0.1f};

  // Three RC stages set the frequency and their errors stack. The rail sets
  // the level.
  case Character::Rail:
    return {2.5f, 0.5f};

  // An accurate integrator sets the frequency, two mismatched diodes the level.
  case Character::Diode:
    return {2.0f, 0.4f};

  // A heater in every unit, unregulated at either end.
  case Character::Valve:
    return {3.0f, 0.35f};

  // An ordinary amplifier around an ordinary core.
  case Character::Opamp:
    return {2.0f, 0.3f};

  // Every wheel is geared to one motor, so the pitch spread is zero. About half
  // the recorded level spread is used, since part of it is the keyboard wiring.
  case Character::Wheel:
    return {0.0f, 1.0f};

  // A clock and digital levels, so every unit is identical.
  case Character::Fm:
  case Character::Pd:
  case Character::Sid:
    return {};

  // A divider organ makes every octave of a note from one oscillator, and its
  // levels follow a smooth curve, so its spread is zero.
  case Character::Combo:
    return {};

  // Only one was recorded, so it takes the op-amp's spread.
  case Character::Vco:
    return {2.0f, 0.3f};

  // One pedal, set by a clock: every note came out within half a cent, and
  // its level follows the pitch alone.
  case Character::Motor:
  case Character::Coil:
    return {};

  // A mathematical oscillator, so its spread is zero. That also keeps older
  // patches as they were.
  case Character::Pure:
  case Character::NumCharacters:
    break;
  }

  return {};
}

/// One rack of thirty-two units per character, built once and then only read.
///
/// Drawn from fixed seeds, so every preset, session, bounce and machine gets
/// the same rack.
class UnitSpread {
public:
  /// What thirty-two units of one character came out at.
  struct Rack {
    std::array<float, kNumHarmonics> cents{}; ///< added to the partial's pitch
    std::array<float, kNumHarmonics> gain{};  ///< linear, 1 being on spec
    /// Which of kDriveVariants this unit's circuit was built to, so
    /// neighbours distort by slightly different amounts.
    std::array<int, kNumHarmonics> drive{};

    /// How much each tonewheel moves as its shaft turns (zero on every other
    /// character): pitch in cents and level as a fraction once a turn, pitch in
    /// Hz and level twice a turn, and the phase of each level change against
    /// the pitch change, in turns. See Measured.h.
    std::array<float, kNumHarmonics> shaftCents{};
    std::array<float, kNumHarmonics> shaftLevel{};
    std::array<float, kNumHarmonics> twiceHz{};
    std::array<float, kNumHarmonics> twiceLevel{};
    std::array<float, kNumHarmonics> shaftLevelTurns{};
    std::array<float, kNumHarmonics> twiceTurns{};
  };

  static const UnitSpread &instance() noexcept {
    static const UnitSpread s;
    return s;
  }

  const Rack &rack(Character c) const noexcept {
    const auto which = (size_t)c;

    return racks[which < (size_t)Character::NumCharacters ? which : 0];
  }

private:
  UnitSpread() noexcept {
    for (int c = 0; c < (int)Character::NumCharacters; ++c) {
      const auto tolerance = unitToleranceFor((Character)c);
      auto &rack = racks[(size_t)c];

      rack.gain.fill(1.0f);
      rack.drive.fill(kNominalDrive);

      // The first unit is left exactly on spec, so a note lands on its key and
      // changing character keeps the level.
      Xorshift rng((uint32_t)c + 1u);

      // Separate streams, so the drive draws leave each unit's pitch and level
      // as they were.
      Xorshift driveRng((uint32_t)c + 0x9e3779b9u);

      for (int i = 1; i < kNumHarmonics; ++i) {
        rack.cents[(size_t)i] = rng.bipolar() * tolerance.cents;

        rack.gain[(size_t)i] =
            std::pow(10.0f, rng.bipolar() * tolerance.decibels / 20.0f);

        // Spread evenly across the three, the nominal as likely as either
        // other.
        rack.drive[(size_t)i] =
            std::min((int)(driveRng.unipolar() * (float)kDriveVariants.size()),
                     (int)kDriveVariants.size() - 1);
      }

      // The wheels' wobble, on its own stream. Every unit gets it, the first
      // included, since it comes from how a wheel turns.
      if ((Character)c == Character::Wheel) {
        Xorshift wobbleRng((uint32_t)c + 0x632be5abu);

        const auto between = [&wobbleRng](const std::array<double, 2> &range) {
          return range[0] *
                 std::pow(range[1] / range[0], (double)wobbleRng.unipolar());
        };

        const auto fraction = [](double db) {
          return (float)(std::pow(10.0, db / 20.0) - 1.0);
        };

        for (size_t i = 0; i < (size_t)kNumHarmonics; ++i) {
          rack.shaftCents[i] = (float)between(kWheelShaftCents);
          rack.shaftLevel[i] = fraction(between(kWheelShaftDb));
          rack.twiceHz[i] = (float)between(kWheelTwiceHz);
          rack.twiceLevel[i] = fraction(between(kWheelTwiceDb));
          rack.shaftLevelTurns[i] = wobbleRng.unipolar();
          rack.twiceTurns[i] = wobbleRng.unipolar();
        }
      }
    }
  }

  std::array<Rack, (size_t)Character::NumCharacters> racks{};
};

/// The most harmonics a circuit character carries. Each table is built once
/// per harmonic count, and the voice reads the highest that fits under Nyquist
/// at the partial's pitch. Past the fifth the circuits are below -50 dB.
inline constexpr int kMaxCharacterHarmonic = 5;

/// The most components any recipe holds, and the size every recipe is held
/// at: Motor's 64 harmonics with the two thirds between each pair.
inline constexpr int kMostCharacterHarmonics = kMotorComponents;

/// The 6581 carries 32, for its odd-harmonic tail.
inline constexpr int kSidHarmonics = 32;

/// How many harmonics this character carries: five for the circuits and
/// Wheel, kMeasuredHarmonics for the other recordings, whose upper harmonics
/// fall away slowly, kSidHarmonics for the 6581 and all of them for the
/// motor pedal.
inline int harmonicsFor(Character c) noexcept {
  if (c == Character::Sid)
    return kSidHarmonics;

  if (c == Character::Motor || c == Character::Coil)
    return kPedalHarmonics;

  return c == Character::Fm || c == Character::Pd || c == Character::Vco ||
                 c == Character::Combo
             ? kMeasuredHarmonics
             : kMaxCharacterHarmonic;
}

/// How many cycles of the note one of a character's tables spans: three for
/// Motor, whose motor turns once for every three cycles and adds a tone at
/// every third of the pitch, and one for every other character. A partial
/// reads a table at its own pitch divided by this.
inline int cyclesFor(Character c) noexcept {
  return c == Character::Motor ? 3 : 1;
}

/// Where a full-scale sine first asks the amplifier to move faster than it
/// can, in Hz.
///
/// Slewing depends on frequency, so Op-amp needs a table per band of it. Set
/// to a kilohertz, below a real part's figure, so the effect falls where
/// its harmonics still fit under Nyquist and can be heard.
inline constexpr double kSlewCornerHz = 1000.0;

/// How far past the corner each slew table stands, as a multiple of it. At the
/// last the wave has become a triangle and stays one, so anything above reads
/// the last table.
inline constexpr std::array<double, 3> kSlewRatios{1.25, 1.6, 2.2};

/// One harmonic of a character's recipe. Characters are held as harmonics
/// so they can be kept under Nyquist and are worked out ahead of the audio
/// thread.
struct Harmonic {
  float sine = 0.0f;   ///< amplitude of sin(2 pi n x)
  float cosine = 0.0f; ///< and of cos(2 pi n x), which carries the phase
};

/// Which slew table a partial at this frequency reads, or -1 for none of them.
inline int slewBandFor(double freq) noexcept {
  const double ratio = freq / kSlewCornerHz;

  // Below the first band the amplifier keeps up, so it is a plain sine.
  if (ratio <= kSlewRatios.front())
    return -1;

  for (int i = 1; i < (int)kSlewRatios.size(); ++i)
    if (ratio < kSlewRatios[(size_t)i])
      return i - 1;

  return (int)kSlewRatios.size() - 1;
}

/// Every table an oscillator can read, built once and then only read.
///
/// About 20 MB in all, in place of a waveshaper with oversampling in the
/// inner loop. A patch only reads its own character's tables.
class CharacterTables {
public:
  /// The tables every voice in the process shares. The first call builds
  /// them, which takes about eight milliseconds, and they are freed when the
  /// last holder lets go, so a host that keeps the plugin loaded after its
  /// last instance closes gets the memory back.
  static std::shared_ptr<const CharacterTables> shared() {
    static std::mutex lock;
    static std::weak_ptr<const CharacterTables> current;

    const std::lock_guard<std::mutex> hold(lock);
    auto tables = current.lock();

    if (tables == nullptr) {
      // A plain new, as the constructor is private to this class.
      tables = std::shared_ptr<const CharacterTables>(new CharacterTables());
      current = tables;
    }

    return tables;
  }

  /// The table to read for this character, at this pitch.
  ///
  /// @param freq  the partial's current frequency, which picks the slew band
  /// for Op-amp and the band for Wheel, Combo, Motor and Coil.
  /// @param highestHarmonic  the highest multiple of that frequency which
  /// still fits below Nyquist. Below fewestHarmonics it is a plain sine.
  /// @param drive  which of kDriveVariants this unit was built to. See
  /// UnitSpread.
  const Wave &table(Character c, double freq, int highestHarmonic,
                    int drive = kNominalDrive) const noexcept {
    const auto which = (size_t)c;

    // No harmonics, or no room for them: read the shared plain sine.
    if (which >= (size_t)Character::NumCharacters ||
        highestHarmonic < fewestHarmonics(c) || !shaped[which])
      return SineTable::instance();

    const int shape = c == Character::Opamp   ? slewBandFor(freq)
                      : c == Character::Wheel ? wheelBandFor(freq)
                      : c == Character::Combo ? comboBandFor(freq)
                      : c == Character::Motor
                          ? noteBandFor(kMotorBandTops, freq)
                      : c == Character::Coil ? noteBandFor(kCoilBandTops, freq)
                                             : 0;

    if (shape < 0)
      return SineTable::instance();

    return tableForShape(c, shape, highestHarmonic, drive);
  }

  /// The table to read for one of a character's shapes, for a caller that
  /// has already chosen it. See shapeCount.
  const Wave &tableForShape(Character c, int shape, int highestHarmonic,
                            int drive = kNominalDrive) const noexcept {
    const auto which = (size_t)c;

    if (which >= (size_t)Character::NumCharacters ||
        highestHarmonic < fewestHarmonics(c) || !shaped[which])
      return SineTable::instance();

    const auto slot = slotFor(c, std::min(highestHarmonic, harmonicsFor(c)));
    const auto at = index(c, drive, shape);

    return tables[(size_t)(start[which][(size_t)at] + slot)];
  }

  /// A character's recipe, for the tests.
  ///
  /// @param shapeBand  which of a character's shapes to report.
  /// @param drive  which of kDriveVariants, the nominal one by default.
  const std::array<Harmonic, kMostCharacterHarmonics> &
  harmonics(Character c, int shapeBand = 0,
            int drive = kNominalDrive) const noexcept {
    const auto shape = std::clamp(shapeBand, 0, shapeCount(c) - 1);

    return recipes[(size_t)(recipeBase[(size_t)c] + index(c, drive, shape))];
  }

  /// How many shapes a character has: one per slew ratio for Op-amp, one per
  /// band of recorded wheels or keys for Wheel and Combo, otherwise one.
  static int shapeCount(Character c) noexcept {
    if (c == Character::Opamp)
      return (int)kSlewRatios.size();

    if (c == Character::Wheel)
      return (int)kWheelRecipes.size();

    if (c == Character::Combo)
      return (int)kComboRecipes.size();

    if (c == Character::Motor)
      return (int)kMotorRecipes.size();

    if (c == Character::Coil)
      return (int)kCoilRecipes.size();

    return 1;
  }

  /// The counts of harmonics the motor pedal's tables are built at. A table
  /// for every count up to 64 would take about 30 MB, so a partial reads the
  /// largest of these that fits under Nyquist. Every other character has a
  /// table for every count. Only Motor has the first, see fewestHarmonics.
  static constexpr std::array<int, 16> kPedalCounts{
      1, 2, 3, 4, 5, 6, 8, 10, 12, 16, 20, 24, 32, 40, 48, 64};

  /// The fewest harmonics a character's tables hold. With room for fewer a
  /// partial reads the plain sine. Motor's one-harmonic table keeps the two
  /// thirds under the fundamental, which fit wherever the fundamental does.
  static int fewestHarmonics(Character c) noexcept {
    return c == Character::Motor ? 1 : 2;
  }

  /// Where a count of harmonics sits among the tables a character builds:
  /// the largest built count at or below it.
  static int slotFor(Character c, int count) noexcept {
    if (c != Character::Motor && c != Character::Coil)
      return count - 2;

    const int first = pedalFirst(c);
    int at = first;

    while (at + 1 < (int)kPedalCounts.size() &&
           kPedalCounts[(size_t)at + 1] <= count)
      ++at;

    return at - first;
  }

  /// And the count a slot holds.
  static int countAt(Character c, int slot) noexcept {
    return c == Character::Motor || c == Character::Coil
               ? kPedalCounts[(size_t)(slot + pedalFirst(c))]
               : slot + 2;
  }

  /// Two of a character's tables and how far a partial is from the first to
  /// the second, 0 to 1. The first is null when it reads the second alone.
  struct Blend {
    const Wave *lower = nullptr;
    const Wave *upper = nullptr;
    float mix = 1.0f;
  };

  /// For a Motor or Coil partial whose phase is moved, by feedback or by
  /// another partial, the two tables either side of `room`, the highest
  /// multiple of its frequency that fits under Nyquist, with its fraction.
  ///
  /// The pedal's tables come at few counts, so as the room shrinks the
  /// partial fades each count's top harmonics out gradually, across the room
  /// between that count and the next one up.
  /// It reads the table for a count in full only with room for the next
  /// count, so every harmonic it reads fits. Past 64 the next count is taken
  /// as 80, the same step again.
  Blend pedalBlend(Character c, int shape, double room,
                   int drive = kNominalDrive) const noexcept {
    const Wave &sine = SineTable::instance();
    const int fewest = fewestHarmonics(c);

    if (!(room >= (double)fewest))
      return {nullptr, &sine, 1.0f};

    const int count = (int)std::min(room, 1000.0);
    const int slot = slotFor(c, count);
    const int at = countAt(c, slot);
    const int top = (int)kPedalCounts.size() - pedalFirst(c) - 1;
    const int next =
        slot < top ? countAt(c, slot + 1) : 2 * at - countAt(c, slot - 1);
    const auto mix = (float)((room - (double)at) / (double)(next - at));
    const Wave &upper = tableForShape(c, shape, at, drive);

    if (mix >= 1.0f)
      return {nullptr, &upper, 1.0f};

    return {slot == 0 ? &sine
                      : &tableForShape(c, shape, countAt(c, slot - 1), drive),
            &upper, mix};
  }

private:
  /// Where a character's counts start in kPedalCounts.
  static int pedalFirst(Character c) noexcept {
    return fewestHarmonics(c) == kPedalCounts[0] ? 0 : 1;
  }

  /// Which of a character's shapes this is, counting drives outermost.
  static int index(Character c, int drive, int shape) noexcept {
    const auto which = std::clamp(drive, 0, driveCountFor(c) - 1);

    return which * shapeCount(c) + shape;
  }

  CharacterTables() {
    for (int c = 0; c < (int)Character::NumCharacters; ++c) {
      const auto base = tables.size();
      recipeBase[(size_t)c] = (int)recipes.size();

      bool anything = false;

      // Bulb and Pure make a plain sine at every drive, so their table count
      // stays at zero.
      for (int drive = 0; drive < driveCountFor((Character)c); ++drive)
        for (int shape = 0; shape < shapeCount((Character)c); ++shape) {
          const auto recipe =
              isMeasured((Character)c)
                  ? measured((Character)c, shape)
                  : analyse(renderCycle((Character)c, shape,
                                        driveFor((Character)c, drive)));
          recipes.push_back(recipe);

          // Below this a harmonic is quieter than the table's own
          // interpolation error, so it is left out.
          constexpr float kAudible = 1.0e-4f;

          bool worthIt = false;

          for (int n = 2; n <= harmonicsFor((Character)c); ++n)
            worthIt |= std::hypot(recipe[(size_t)(n - 1)].sine,
                                  recipe[(size_t)(n - 1)].cosine) > kAudible;

          anything |= worthIt;

          // Built for every shape once any is worth it, so every shape can
          // be found. Every shape is built at every count, so a partial whose
          // phase is moved far above its pitch keeps its own shape.
          start[(size_t)c].push_back((int)tables.size());
          build(recipe, (Character)c);
        }

      shaped[(size_t)c] = anything;

      // Every harmonic was dropped, so the space this character took is given
      // back.
      if (!anything) {
        tables.resize(base);
        start[(size_t)c].clear();
      }
    }
  }

  /// The measured harmonics of a recorded character.
  static std::array<Harmonic, kMostCharacterHarmonics> measured(Character c,
                                                                int shape) {
    if (c == Character::Sid)
      return sid();

    // The motor pedal's recipes hold all their components, as measured.
    if (c == Character::Motor || c == Character::Coil) {
      std::array<Harmonic, kMostCharacterHarmonics> out{};

      const auto copy = [&out](const auto &from) {
        for (size_t n = 0; n < from.size(); ++n)
          out[n] = {from[n][0], from[n][1]};
      };

      if (c == Character::Motor)
        copy(kMotorRecipes[(size_t)std::clamp(shape, 0,
                                              (int)kMotorRecipes.size() - 1)]);
      else
        copy(kCoilRecipes[(size_t)std::clamp(shape, 0,
                                             (int)kCoilRecipes.size() - 1)]);

      return out;
    }

    const auto &from =
        c == Character::Wheel   ? kWheelRecipes[(size_t)std::clamp(
                                      shape, 0, (int)kWheelRecipes.size() - 1)]
        : c == Character::Combo ? kComboRecipes[(size_t)std::clamp(
                                      shape, 0, (int)kComboRecipes.size() - 1)]
        : c == Character::Fm    ? kFmRecipe
        : c == Character::Vco   ? kVcoRecipe
                                : kPdRecipe;

    // The by-ear lift on the synthesizers' harmonics. The fundamental stays at
    // one, so it changes the tone and keeps the level.
    const auto lift =
        c == Character::Wheel || c == Character::Vco || c == Character::Combo
            ? 1.0f
            : (float)std::pow(
                  10.0, (c == Character::Fm ? kFmByEar : kPdByEar).harmonicsDb /
                            20.0);

    std::array<Harmonic, kMostCharacterHarmonics> out{};

    for (size_t n = 0; n < from.size(); ++n) {
      const auto gain = n == 0 ? 1.0f : lift;
      out[n] = {from[n][0] * gain, from[n][1] * gain};
    }

    // PD's second harmonic comes from its mix, so the bus makes it rather
    // than the table. See kPdSummingH2Db.
    if (c == Character::Pd)
      out[1] = {};

    return out;
  }

  /// What the 6581 makes of a sine, from its measured converter.
  ///
  /// A full-scale sine is rounded to the chip's 12-bit codes, each code turned
  /// into the level its bit weights give, and the bow applied. Worked out over
  /// many more points than a table holds so the converter's steps stay out of
  /// the kept harmonics. Fundamental normalised to one, DC removed.
  static std::array<Harmonic, kMostCharacterHarmonics> sid() {
    constexpr int kFine = 1 << 16;

    std::vector<double> level(4096);

    for (int code = 0; code < 4096; ++code) {
      double sum = 0.0;

      for (int b = 0; b < 12; ++b)
        sum += ((code >> b) & 1) * kSidBitWeights[(size_t)b];

      // From the swing of 0 to 1 the weights add up to, to -1 to 1.
      level[(size_t)code] = 2.0 * sum - 1.0;
    }

    std::vector<double> turn(kFine), cycle(kFine);

    for (int i = 0; i < kFine; ++i)
      turn[(size_t)i] = std::sin(kTwoPi * (double)i / (double)kFine);

    for (int i = 0; i < kFine; ++i) {
      const auto code = (int)std::lround(2047.5 + 2047.5 * turn[(size_t)i]);
      const auto x = level[(size_t)std::clamp(code, 0, 4095)];
      // Only the part of the bow inside each voice. The part on the mix is
      // the bus's, so it reaches every note at once. See kSidMixQuadratic.
      cycle[(size_t)i] = x - (kSidQuadratic - kSidMixQuadratic) * x * x;
    }

    std::array<Harmonic, kMostCharacterHarmonics> out{};

    for (int n = 1; n <= kSidHarmonics; ++n) {
      double sn = 0.0, cs = 0.0;

      for (int i = 0; i < kFine; ++i) {
        const auto at = (size_t)(((int64_t)n * i) % kFine);
        sn += cycle[(size_t)i] * turn[at];
        cs += cycle[(size_t)i] * turn[(at + kFine / 4) % kFine];
      }

      out[(size_t)(n - 1)] = {(float)(2.0 * sn / kFine),
                              (float)(2.0 * cs / kFine)};
    }

    const double first = std::hypot((double)out[0].sine, (double)out[0].cosine);

    for (auto &h : out)
      h = {(float)((double)h.sine / first), (float)((double)h.cosine / first)};

    return out;
  }

  /// One turn of what a circuit makes of a sine. A whole cycle at once, since
  /// a slew limit has a memory.
  static std::vector<double> renderCycle(Character c, int shape, double drive) {
    std::vector<double> out((size_t)kPoints, 0.0);

    const auto sine = [](int i) {
      return std::sin(kTwoPi * (double)i / (double)kPoints);
    };

    switch (c) {
    case Character::Rail: {
      // A phase-shift oscillator grows until the amplifier runs out of rail,
      // so it is a sine on a soft limit. Tuned for a third harmonic at -23 dB.
      // The drive is how far into the rail this unit runs.
      const double kDrive = 1.0 * drive;

      for (int i = 0; i < kPoints; ++i)
        out[(size_t)i] = std::tanh(kDrive * sine(i)) / std::tanh(kDrive);

      return out;
    }

    case Character::Diode: {
      // A triangle rounded into a sine by the measured diode pair, the way a
      // function generator makes its sine. The nominal drive is the level
      // that comes out closest to a sine, and the shaper is so sensitive to
      // level that each unit's drive gives it a different shade. The two
      // diodes are slightly mismatched, which makes even harmonics.
      const double peak = kDiodeTrianglePeak * drive;

      for (int i = 0; i < kPoints; ++i) {
        const double turns = (double)i / (double)kPoints;
        const double tri = 1.0 - 4.0 * std::abs(turns - 0.5);

        out[(size_t)i] = curveValue(kDiodeCurveKnots, peak * tri);
      }

      return out;
    }

    case Character::Valve: {
      // A sine through the measured valve: its square law at rest makes the
      // second harmonic and its knee the third. The drive is where on the
      // curve the wave reaches, trading the second against the third.
      const double peak = kValveSinePeak * drive;

      for (int i = 0; i < kPoints; ++i)
        out[(size_t)i] = curveValue(kValveCurveKnots, peak * sine(i));

      return out;
    }

    case Character::Opamp: {
      // An amplifier with a slew rate, which past the corner turns the wave
      // towards a triangle. Simulated for several turns to reach the steady
      // state. The drive is how far past its corner this unit is asked to go.
      const double ratio = kSlewRatios[(size_t)std::clamp(
                               shape, 0, (int)kSlewRatios.size() - 1)] *
                           drive;

      // The most it can move between two table points. At a ratio of one this
      // equals a full-scale sine's steepest slope.
      const double step = kTwoPi / ((double)kPoints * ratio);
      double y = 0.0;

      for (int pass = 0; pass < 8; ++pass)
        for (int i = 0; i < kPoints; ++i) {
          y += std::clamp(sine(i) - y, -step, step);
          out[(size_t)i] = y;
        }

      return out;
    }

    // Recorded characters come from measurements. See measured().
    case Character::Wheel:
    case Character::Fm:
    case Character::Pd:
    case Character::Sid:
    case Character::Vco:
    case Character::Combo:
    case Character::Motor:
    case Character::Coil:
    case Character::Pure:
    case Character::Bulb:
    case Character::NumCharacters:
      break;
    }

    (void)drive;

    // Bulb is a clean sine here. Its lamp lag is behaviour over time and
    // lives in the voice. See Voice::render.
    for (int i = 0; i < kPoints; ++i)
      out[(size_t)i] = sine(i);

    return out;
  }

  /// Reads the harmonics off a cycle a circuit has been run over.
  ///
  /// The fundamental is normalised to a plain sine's amplitude, so a character
  /// keeps the level. DC is dropped, since 512 oscillators each
  /// carrying an offset would eat headroom.
  static std::array<Harmonic, kMostCharacterHarmonics>
  analyse(const std::vector<double> &cycle) noexcept {
    std::array<Harmonic, kMostCharacterHarmonics> out{};

    for (int n = 1; n <= kMaxCharacterHarmonic; ++n) {
      double sn = 0.0, cs = 0.0;

      for (int i = 0; i < kPoints; ++i) {
        const double turns = (double)i / (double)kPoints;

        sn += cycle[(size_t)i] * std::sin(kTwoPi * (double)n * turns);
        cs += cycle[(size_t)i] * std::cos(kTwoPi * (double)n * turns);
      }

      out[(size_t)(n - 1)].sine = (float)(2.0 * sn / (double)kPoints);
      out[(size_t)(n - 1)].cosine = (float)(2.0 * cs / (double)kPoints);
    }

    const double first = std::hypot((double)out[0].sine, (double)out[0].cosine);
    const double scale = first > 1.0e-9 ? 1.0 / first : 1.0;

    for (auto &h : out) {
      h.sine = (float)((double)h.sine * scale);
      h.cosine = (float)((double)h.cosine * scale);
    }

    return out;
  }

  /// Builds every band of one shape and appends them in order, adding one
  /// component at a time to a running sum and taking a copy at each count of
  /// harmonics the character keeps. A table spanning three cycles takes a copy
  /// every third component.
  void build(const std::array<Harmonic, kMostCharacterHarmonics> &recipe,
             Character c) {
    std::vector<double> sum((size_t)kPoints, 0.0);

    // The motor pedal's 64 harmonics read one sine through every multiple of
    // the turn, which is exact and keeps its many tables quick to build.
    const bool pedal = c == Character::Motor || c == Character::Coil;

    if (pedal && turn.empty()) {
      turn.resize((size_t)kPoints);

      for (int i = 0; i < kPoints; ++i)
        turn[(size_t)i] = std::sin(kTwoPi * (double)i / (double)kPoints);
    }

    int slot = 0;
    const int cycles = cyclesFor(c);

    for (int n = 1; n <= cycles * harmonicsFor(c); ++n) {
      const auto &h = recipe[(size_t)(n - 1)];

      if (pedal) {
        for (int i = 0; i < kPoints; ++i) {
          const auto at = (size_t)((n * i) % kPoints);

          sum[(size_t)i] +=
              (double)h.sine * turn[at] +
              (double)h.cosine * turn[(at + (size_t)kPoints / 4) % kPoints];
        }
      } else {
        for (int i = 0; i < kPoints; ++i) {
          const double turns = (double)i / (double)kPoints;

          sum[(size_t)i] +=
              (double)h.sine * std::sin(kTwoPi * (double)n * turns) +
              (double)h.cosine * std::cos(kTwoPi * (double)n * turns);
        }
      }

      if (n < cycles * fewestHarmonics(c) || n != cycles * countAt(c, slot))
        continue;

      ++slot;

      tables.emplace_back();
      tables.back().fill([&sum](double turns) {
        const auto i =
            (size_t)(turns * (double)kPoints + 0.5) % (size_t)kPoints;

        return sum[i];
      });
    }
  }

  /// One turn, at the resolution the tables themselves hold.
  static constexpr int kPoints = Wave::kSize;

  /// A class member, because MSVC reads a function-local constexpr inside a
  /// lambda only once it is captured.
  static constexpr double kTwoPi = 6.283185307179586476;

  std::vector<Wave> tables;
  std::vector<std::array<Harmonic, kMostCharacterHarmonics>> recipes;

  /// One turn of a sine, which the motor pedal's tables are summed from.
  std::vector<double> turn;

  /// Where each of a character's shapes starts in the tables, where its
  /// recipes start, and whether it has any tables at all.
  std::array<std::vector<int>, (size_t)Character::NumCharacters> start{};
  std::array<int, (size_t)Character::NumCharacters> recipeBase{};
  std::array<bool, (size_t)Character::NumCharacters> shaped{};
};

/// The highest multiple of this frequency that still fits below Nyquist.
/// Taken from the current pitch, so a partial bent upwards drops its top
/// harmonic before it can fold back.
inline int highestHarmonicUnder(double freq, double sampleRate) noexcept {
  if (freq <= 0.0 || sampleRate <= 0.0)
    return kMostCharacterHarmonics;

  // 0.49, matching the fundamental's own fade, so a harmonic
  // exactly on Nyquist is dropped.
  return (int)(0.49 * sampleRate / freq);
}

} // namespace ovt
