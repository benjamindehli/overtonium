#pragma once

#include <algorithm>
#include <array>
#include <cstddef>

namespace ovt {

/// One point of a measured curve.
///
/// Diode and Valve bend their waves through curves measured from real
/// circuits, a diode clipper and a valve stage, recorded one sine level at a
/// time and fitted. A curve is stored as knots where its slope is given, and
/// the slope runs in a straight line from one knot to the next. On every span
/// the curve is then a quadratic and its integral a cubic, so both are read
/// exactly. The bus needs the integral for its antialiasing, and an
/// approximate one would buzz. Past the last knot on either side the slope
/// holds.
///
/// Every curve passes through zero with a slope of one there, so it adds
/// overtones and keeps the level. Its input is scaled so that a sine is
/// compressed by 1 dB at the same amplitude as on tanh, which keeps the bus
/// amounts meaning about what they meant on the curves before. The knots
/// themselves are in MeasuredCurveData.h.
struct CurveKnot {
  double input;
  double slope;
  double value; ///< the curve at this input
  double area;  ///< the curve's integral from zero to this input
};

/// The span a value falls in: the index of the knot at or below it, kept so
/// that it and the next one exist.
template <std::size_t N>
std::size_t curveSpan(const std::array<CurveKnot, N> &knots,
                      double x) noexcept {
  static_assert(N >= 2, "a curve needs two knots");

  const auto above = std::upper_bound(
      knots.begin(), knots.end(), x,
      [](double v, const CurveKnot &k) { return v < k.input; });
  const auto index = (std::size_t)(above - knots.begin());

  return std::clamp<std::size_t>(index, 1, N - 1) - 1;
}

/// The curve at x.
template <std::size_t N>
double curveValue(const std::array<CurveKnot, N> &knots, double x) noexcept {
  const auto &first = knots.front();
  const auto &last = knots.back();

  if (x <= first.input)
    return first.value + first.slope * (x - first.input);
  if (x >= last.input)
    return last.value + last.slope * (x - last.input);

  const auto j = curveSpan(knots, x);
  const auto &a = knots[j];
  const auto &b = knots[j + 1];
  const auto t = x - a.input;
  const auto bend = (b.slope - a.slope) / (b.input - a.input);

  return a.value + t * (a.slope + 0.5 * bend * t);
}

/// The curve's integral from zero to x.
template <std::size_t N>
double curveArea(const std::array<CurveKnot, N> &knots, double x) noexcept {
  const auto &first = knots.front();
  const auto &last = knots.back();

  if (x <= first.input) {
    const auto t = x - first.input;
    return first.area + t * (first.value + 0.5 * first.slope * t);
  }

  if (x >= last.input) {
    const auto t = x - last.input;
    return last.area + t * (last.value + 0.5 * last.slope * t);
  }

  const auto j = curveSpan(knots, x);
  const auto &a = knots[j];
  const auto &b = knots[j + 1];
  const auto t = x - a.input;
  const auto bend = (b.slope - a.slope) / (b.input - a.input);

  return a.area + t * (a.value + t * (0.5 * a.slope + bend * t / 6.0));
}

/// The triangle a Diode partial starts as, in the diode curve's units: the
/// peak at which the diodes round it closest to a sine.
inline constexpr double kDiodeTrianglePeak = 0.8486;

/// The sine a Valve partial starts as, in the valve curve's units, chosen by
/// ear against the tables the measured valve replaced. The second harmonic
/// comes out at -26 dB and the third at -24, about where the old third was,
/// which keeps the brightness. The measured valve's octave tops out near
/// -26 dB, so a table as bright as the old one has the twelfth just ahead.
inline constexpr double kValveSinePeak = 0.8;

} // namespace ovt
