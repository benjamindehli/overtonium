#pragma once

#include <cstdint>

namespace ovt {

/// xorshift32. Deterministic, allocation free and safe on the audio thread.
/// Meant for modulation only.
class Xorshift {
public:
  explicit Xorshift(uint32_t seed = 1u) noexcept { reseed(seed); }

  /// Avalanches the seed and warms the state up, since plain xorshift
  /// correlates between nearby seeds at first. The low bit is forced because a
  /// zero state would lock the generator.
  void reseed(uint32_t seed) noexcept {
    seed ^= 0x9e3779b9u;
    seed ^= seed >> 16;
    seed *= 0x21f0aaadu;
    seed ^= seed >> 15;
    seed *= 0x735a2d97u;
    seed ^= seed >> 15;

    state = seed | 1u;

    for (int i = 0; i < 16; ++i)
      next();
  }

  uint32_t next() noexcept {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
  }

  /// Uniform in [-1, 1).
  float bipolar() noexcept {
    return (float)next() * (2.0f / 4294967296.0f) - 1.0f;
  }

  /// Uniform in [0, 1).
  float unipolar() noexcept { return (float)next() * (1.0f / 4294967296.0f); }

private:
  uint32_t state = 1u;
};

/// Catmull-Rom through four points, at `t` between the middle two. Shared by
/// the per-partial drift and the LFO's Random shape.
inline float catmullRom(const float (&p)[4], float t) noexcept {
  const float a = p[1];
  const float b = 0.5f * (p[2] - p[0]);
  const float c = p[0] - 2.5f * p[1] + 2.0f * p[2] - 0.5f * p[3];
  const float d = 0.5f * (p[3] - p[0]) + 1.5f * (p[1] - p[2]);

  return ((d * t + c) * t + b) * t + a;
}

/// A smooth random contour: random points drawn at a fixed rate and joined
/// with a Catmull-Rom spline. Continuous, and stays inside roughly +-1
/// whatever the rate.
class SmoothRandom {
public:
  /// @param rateHz          how often a new point is drawn
  /// @param stepsPerSecond  how often advance() will be called
  void restart(Xorshift &rng, double rateHz, double stepsPerSecond) noexcept {
    increment = stepsPerSecond > 0.0 ? rateHz / stepsPerSecond : 0.0;
    phase = 0.0;

    // Seeding all four points starts each voice part way into a wander of its
    // own, so the voices start apart from each other.
    for (auto &p : points)
      p = rng.bipolar();
  }

  void reset() noexcept {
    phase = 0.0;
    increment = 0.0;
    for (auto &p : points)
      p = 0.0f;
  }

  /// Moves on by `steps` calls' worth, so a short block can take part of a
  /// step.
  float advance(Xorshift &rng, double steps = 1.0) noexcept {
    phase += increment * steps;

    while (phase >= 1.0) {
      phase -= 1.0;
      points[0] = points[1];
      points[1] = points[2];
      points[2] = points[3];
      points[3] = rng.bipolar();
    }

    return interpolate((float)phase);
  }

  float current() const noexcept { return interpolate((float)phase); }

private:
  float interpolate(float t) const noexcept { return catmullRom(points, t); }

  float points[4]{};
  double phase = 0.0;
  double increment = 0.0;
};

} // namespace ovt
