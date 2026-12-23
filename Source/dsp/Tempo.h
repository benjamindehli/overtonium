#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

#include "Echo.h"
#include "Params.h"

/// Note values for the rates and the echo time that follow the host's tempo.
///
/// The RATE and TIME knobs keep their own parameters. While a row follows the
/// tempo, the knob's travel picks a note value from these tables in equal
/// steps, so automation, LINK, macros and MIDI Learn move it as they always
/// have.
namespace ovt::tempo {

/// One note value: how long it lasts in quarter notes, and its name.
struct NoteValue {
  double beats;
  const char *name;
};

/// The modulators' note values, longest first, so a RATE knob turned to the
/// right gets faster, as it does in hertz. A bar is four quarter notes. Sorted
/// by length, so a dotted value comes before the triplet of the note above it.
inline constexpr std::array<NoteValue, 16> kRateValues{{
    {16.0, "4 bars"},
    {8.0, "2 bars"},
    {4.0, "1/1"},
    {3.0, "1/2 dotted"},
    {2.0, "1/2"},
    {1.5, "1/4 dotted"},
    {4.0 / 3.0, "1/2 triplet"},
    {1.0, "1/4"},
    {0.75, "1/8 dotted"},
    {2.0 / 3.0, "1/4 triplet"},
    {0.5, "1/8"},
    {0.375, "1/16 dotted"},
    {1.0 / 3.0, "1/8 triplet"},
    {0.25, "1/16"},
    {1.0 / 6.0, "1/16 triplet"},
    {0.125, "1/32"},
}};

/// The echo's note values, shortest first, so a TIME knob turned to the right
/// gets longer, as it does in seconds. The bars are left out, since at most
/// tempos they are longer than the echo can hold.
inline constexpr std::array<NoteValue, 14> kEchoValues{{
    {0.125, "1/32"},
    {1.0 / 6.0, "1/16 triplet"},
    {0.25, "1/16"},
    {1.0 / 3.0, "1/8 triplet"},
    {0.375, "1/16 dotted"},
    {0.5, "1/8"},
    {2.0 / 3.0, "1/4 triplet"},
    {0.75, "1/8 dotted"},
    {1.0, "1/4"},
    {4.0 / 3.0, "1/2 triplet"},
    {1.5, "1/4 dotted"},
    {2.0, "1/2"},
    {3.0, "1/2 dotted"},
    {4.0, "1/1"},
}};

/// The tempo a host that sends none is taken to be at.
inline constexpr double kDefaultBpm = 120.0;

/// The host's transport, as the engine is told it.
struct Transport {
  double bpm = kDefaultBpm;
  double beats = 0.0;
  bool playing = false;
};

/// Reads what the host says about its transport. Any of it may be missing. A
/// tempo out of range or not a number is held to one that plays. A host that
/// plays without a song position counts as stopped, since a note-value
/// modulator is put where the song is on every block and would start again on
/// every block.
inline Transport transportFrom(std::optional<double> bpm,
                               std::optional<double> beats,
                               bool playing) noexcept {
  Transport out;

  if (bpm.has_value() && std::isfinite(*bpm))
    out.bpm = std::clamp(*bpm, 20.0, 999.0);

  if (beats.has_value() && std::isfinite(*beats)) {
    out.beats = *beats;
    out.playing = playing;
  }

  return out;
}

/// The note value a knob at @p travel picks, 0 to 1 of its travel, in equal
/// steps across the table.
template <size_t N>
const NoteValue &at(const std::array<NoteValue, N> &values,
                    double travel) noexcept {
  const auto step = (int)std::floor(std::clamp(travel, 0.0, 1.0) * (double)N);
  return values[(size_t)std::clamp(step, 0, (int)N - 1)];
}

/// The rate in hertz of @p beats quarter notes at @p bpm.
inline double hertz(double beats, double bpm) noexcept {
  return bpm / (60.0 * beats);
}

/// The length in seconds of @p beats quarter notes at @p bpm.
inline double seconds(double beats, double bpm) noexcept {
  return beats * 60.0 / bpm;
}

/// Turns every note value in @p p into a rate or a time at @p bpm. A channel
/// or the echo with no note value, at 0 beats, keeps the hertz or seconds it
/// has. Called on every block, after the snapshot.
inline void follow(SynthParams &p, double bpm) noexcept {
  p.global.tempoBpm = bpm;

  for (auto &osc : p.osc) {
    if (osc.pmBeats > 0.0f)
      osc.pmRateHz = (float)hertz((double)osc.pmBeats, bpm);

    if (osc.amBeats > 0.0f)
      osc.amRateHz = (float)hertz((double)osc.amBeats, bpm);
  }

  if (p.noise.amBeats > 0.0f)
    p.noise.amRateHz = (float)hertz((double)p.noise.amBeats, bpm);

  // A slow tempo can ask for more than the echo holds.
  if (p.echo.beats > 0.0f)
    p.echo.timeSeconds = std::clamp((float)seconds((double)p.echo.beats, bpm),
                                    0.02f, echo::kMaxTimeSeconds);
}

} // namespace ovt::tempo
