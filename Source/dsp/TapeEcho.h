#pragma once

#include <cstdint>
#include <vector>

#include "Drift.h"
#include "Echo.h"
#include "Params.h"

namespace ovt {

/// A tape echo across the master output.
///
/// The head distance is reached by winding, every pass
/// loses top end and a little bottom, the motor wanders, and the tape
/// saturates when driven.
///
/// Stereo is two tape paths side by side. Each takes its own channel, feeds
/// only itself and comes back on the side it went out on, so a partial's
/// repeats stay where the mixer put it. The two motors run at slightly
/// different speeds and depths from different random streams, so the paths
/// stay out of step. How far they disagree follows AGE.
class TapeEcho {
public:
  /// Longest head distance the buffer has to allow for, plus room for the
  /// motor to wander past it.
  static constexpr float kMaxTimeSeconds = echo::kMaxTimeSeconds;

  /// The least worn the machine is allowed to be. At zero both paths stand
  /// still and the repeat collapses to mono, so a floor keeps some width.
  static constexpr float kMinAge = 0.08f;

  void prepare(double sampleRate);
  void reset() noexcept;

  /// Processes in place. Runs on silent input too, since the tail keeps
  /// sounding.
  void process(float *outL, float *outR, int numSamples,
               const EchoParams &p) noexcept;

  /// Longest tail the current settings can produce, for the host's benefit.
  float tailSeconds(const EchoParams &) const noexcept;

private:
  /// One tape path: its loop, its tone, and its own motor.
  struct Head {
    std::vector<float> buffer;
    int write = 0;

    float damp = 0.0f; ///< one-pole lowpass state, the tape losing its top
    float dc = 0.0f;   ///< one-pole highpass state, the tape losing its bottom

    // The motor. Its own random stream as well as its own rate, since two
    // decks running at the same nominal speed still wander independently, and
    // sharing a stream would have them wander in step.
    Xorshift rng{1u};
    SmoothRandom wow;
    float flutterPhase = 0.0f;

    double wowRateHz = 0.7;
    float flutterRateHz = 6.3f;
    float wowDepth = 0.006f;
    float flutterDepth = 0.0012f;

    void resize(int length);
    void clear() noexcept;

    /// Restarts the motor from a known place.
    void restartMotor(double sr, uint32_t seed, float startPhase) noexcept;

    /// How far off the nominal head distance the motor has wandered.
    float wander(float delaySamples, float age, double sr) noexcept;

    /// Reads `delaySamples` back from the write head, interpolated so the
    /// motor can wander between samples.
    float read(float delaySamples) const noexcept;
  };

  double sampleRate = 44100.0;
  int bufferLength = 0;

  Head left, right;

  /// The head distance is smoothed, so turning the knob winds the tape to its
  /// new speed.
  float smoothedDelay = -1.0f;

  bool wasEnabled = false;
};

} // namespace ovt
