#pragma once

#include <array>
#include <cmath>
#include <cstddef>

namespace ovt {

/// The harmonics of the characters that come from recordings, as opposed
/// to the circuits simulated at startup. See "Character" in DESIGN.md for how
/// they were recorded and fitted.
///
/// Each harmonic is stored as the tables store it: the amplitude of the sine
/// and of the cosine at n times the fundamental, with the take shifted so the
/// fundamental is a sine of amplitude one. The phases are the instrument's own.
/// Only the steady tone is here. Wobble, leakage and noise are added in the
/// voice.
///
/// Room for ten harmonics. See harmonicsFor for how many each one uses.
inline constexpr int kMeasuredHarmonics = 10;

/// Sine and cosine amplitude of each harmonic, the fundamental first.
using MeasuredRecipe = std::array<std::array<float, 2>, kMeasuredHarmonics>;

/// Where each of the tonewheel bands below starts, in Hz. Each edge is halfway
/// in pitch between the recorded wheels either side, and the outer bands
/// extend to cover everything below and above.
inline constexpr std::array<double, 6> kWheelBandEdges{77.7,  123.4, 239.8,
                                                       439.8, 879.9, 1760.4};

/// The wheels, a band at a time from the bottom, from the 8' and 1' drawbars.
/// Each harmonic is the power mean of the takes in its band, with the phase of
/// their sum. Harmonics above 20 kHz are left out of the mean.
///
///   band  wheels            2nd    3rd    4th    5th, dB on the fundamental
///      0    65 to   73 Hz  -13.5  -31.5  -45.5  -52.0
///      1    82 to  116 Hz  -17.3  -39.8  -47.0  -52.2
///      2   131 to  220 Hz  -24.9  -48.1  -57.0  -55.5
///      3   262 to  370 Hz  -43.1  -45.8  -61.4  -60.6
///      4   523 to  740 Hz  -46.3  -56.3  -50.0  -70.3
///      5  1047 to 1480 Hz  -49.6  -60.8  -82.2  -81.6
///      6  2094 to 5925 Hz  -41.5  -65.9  -87.6 -100.2
inline constexpr std::array<MeasuredRecipe, 7> kWheelRecipes{{
    {{{1.0f, 0.0f},
      {1.5471e-01f, 1.4257e-01f},
      {-1.4595e-02f, 2.2169e-02f},
      {1.3336e-03f, 5.1681e-03f},
      {2.4543e-03f, 4.9221e-04f}}},
    {{{1.0f, 0.0f},
      {2.0118e-02f, 1.3453e-01f},
      {-1.8331e-03f, 1.0098e-02f},
      {-1.3136e-03f, 4.2858e-03f},
      {2.3991e-03f, 5.0946e-04f}}},
    {{{1.0f, 0.0f},
      {-2.1848e-02f, 5.2389e-02f},
      {3.0600e-03f, 2.4933e-03f},
      {-1.4141e-03f, -7.8996e-05f},
      {1.5342e-03f, 6.5850e-04f}}},
    {{{1.0f, 0.0f},
      {6.7780e-03f, -1.7171e-03f},
      {2.7876e-03f, 4.3035e-03f},
      {-3.7961e-04f, 7.6660e-04f},
      {8.1145e-04f, 4.5653e-04f}}},
    {{{1.0f, 0.0f},
      {3.6071e-04f, 4.8536e-03f},
      {1.2361e-03f, 8.9311e-04f},
      {2.7308e-03f, -1.5776e-03f},
      {2.9167e-04f, 9.2888e-05f}}},
    {{{1.0f, 0.0f},
      {-3.7275e-04f, -3.3037e-03f},
      {7.5630e-04f, 5.0125e-04f},
      {7.6901e-05f, 7.5487e-06f},
      {7.6737e-05f, 3.1025e-05f}}},
    {{{1.0f, 0.0f},
      {-4.0483e-04f, -8.3562e-03f},
      {4.8881e-04f, -1.3307e-04f},
      {4.1137e-05f, 5.4205e-06f},
      {7.7867e-06f, 5.9569e-06f}}},
}};

/// One operator of a frequency modulation synthesizer, unmodulated, from the
/// notes between C4 and C6. Ten harmonics because the upper ones stay near
/// -70 dB rather than falling away.
///
///   2nd -57.1, 3rd -66.7, 4th -72.5, 5th -71.1 dB on the fundamental
///   6th -69.5, 7th -74.5, 8th -69.8, 9th -74.5, 10th -70.9
inline constexpr MeasuredRecipe kFmRecipe{{{1.0f, 0.0f},
                                           {-8.2557e-04f, -1.1348e-03f},
                                           {4.4523e-04f, -1.2926e-04f},
                                           {-2.2984e-04f, 5.4516e-05f},
                                           {-2.4276e-04f, 1.3594e-04f},
                                           {-2.9924e-04f, -1.5054e-04f},
                                           {1.3757e-04f, -1.2954e-04f},
                                           {-2.7770e-04f, -1.6513e-04f},
                                           {-1.1735e-04f, 1.4676e-04f},
                                           {-2.7895e-04f, -5.8257e-05f}}};

/// The oscillator of a phase distortion synthesizer with the distortion off,
/// from the notes between C4 and C6.
///
///   2nd -58.0, 3rd -63.7, 4th -67.9, 5th -73.2 dB on the fundamental
///   6th -79.1, 7th -75.3, 8th -73.1, 9th -118.0, 10th -81.4
inline constexpr MeasuredRecipe kPdRecipe{{{1.0f, 0.0f},
                                           {1.3230e-04f, 1.2575e-03f},
                                           {-6.4099e-04f, 1.3650e-04f},
                                           {1.1715e-04f, 3.8723e-04f},
                                           {-2.0258e-04f, 8.0492e-05f},
                                           {-4.9999e-05f, -9.9016e-05f},
                                           {-1.4300e-04f, 9.4750e-05f},
                                           {-1.3438e-04f, -1.7572e-04f},
                                           {1.0274e-06f, 7.4000e-07f},
                                           {-6.5028e-05f, -5.5200e-05f}}};

/// How a tonewheel moves as it turns, from sidebands fitted around each wheel
/// from C3 up. Figures are peak values.
///
/// The motor turns at 25 Hz and moves every wheel together by about 0.9 cent.
inline constexpr double kWheelMotorHz = 25.0;
inline constexpr double kWheelMotorCents = 0.9;

/// The ranges each wheel's own shaft movement is drawn from, evenly in log:
/// once a turn in cents and dB, twice a turn in Hz and dB.
inline constexpr std::array<double, 2> kWheelShaftCents{0.25, 4.0};
inline constexpr std::array<double, 2> kWheelShaftDb{0.025, 0.33};
inline constexpr std::array<double, 2> kWheelTwiceHz{0.05, 0.5};
inline constexpr std::array<double, 2> kWheelTwiceDb{0.01, 0.2};

/// How fast the shaft under a wheel at this frequency turns, in turns a
/// second: the note's frequency folded by octaves into 16 to 32 Hz, since the
/// wheels of one note share a gear ratio and double their teeth each octave.
inline double wheelShaftHz(double freq) noexcept {
  if (!(freq > 0.0))
    return 16.0;

  while (freq >= 32.0)
    freq *= 0.5;

  while (freq < 16.0)
    freq *= 2.0;

  return freq;
}

/// One wheel that leaks into a held note, and how loud it is against it.
struct WheelLeak {
  double ratio; ///< the leaking wheel's frequency against the played one
  double db;    ///< and its level against it
};

/// The four loudest and most common leaks in the recordings, at their median
/// level: two octaves down, a fourth down, an octave down and a fifth down.
inline constexpr std::array<WheelLeak, 4> kWheelLeaks{{
    {0.25, -47.7},
    {0.7491535384383408, -49.6},
    {0.5, -51.9},
    {0.6674199270850172, -55.4},
}};

/// The lowest wheel on the organ, C1. A leak that would fall below it is
/// silent.
inline constexpr double kLowestWheelHz = 32.70;

/// What was changed by ear after playing beside the recordings, in dB, added
/// to the measured figures when the tables and noise are built.
struct ByEar {
  double harmonicsDb; ///< added to every harmonic above the fundamental
  double noiseDb;     ///< added to the measured noise
};

inline constexpr ByEar kFmByEar{3.0, 0.0};
inline constexpr ByEar kPdByEar{6.0, 3.0};

/// PD's second harmonic, in dB, made by a quadratic on the bus rather than in
/// each oscillator, since the recorded chords showed it comes from the mix.
/// Sized so one partial at kBusReferenceAmplitude gets the measured level, and
/// a chord then makes sum and difference tones. See BusDrive.
inline constexpr double kPdSummingH2Db = -58.0;

/// What one partial at full fader and full velocity, panned to the centre,
/// comes to in each channel where the bus sees it.
inline constexpr double kBusReferenceAmplitude = 0.70710678118654752;

/// The noise under each of the two synthesizers' notes, in dB per hertz
/// against the note's fundamental (dBc/Hz), measured between the harmonics
/// over the notes from C4 to C6. White, and follows the notes. See kFmFixedHiss
/// for how it grows with more keys and kFmByEar for what is added.
inline constexpr double kFmNoiseDbPerHz = -105.5;
inline constexpr double kPdNoiseDbPerHz = -114.5;

/// How much of a character's noise is a fixed hiss that does not grow as keys
/// are added, below and above kHissSplitHz, fitted from chords built up one
/// key at a time. The rest follows the signal.
///
/// The fixed part is sized by the loudest note sounding, so there is none when
/// nothing plays. With one note the two parts add up to the measured level.
struct FixedHiss {
  double low; ///< share of a single note's noise that is fixed, below the split
  double high; ///< and above it
};

inline constexpr FixedHiss kFmFixedHiss{0.32, 0.78};
inline constexpr FixedHiss kPdFixedHiss{0.0, 0.0};

/// Where the noise is split into its two bands, in Hz.
inline constexpr double kHissSplitHz = 6400.0;

/// The 6581's 12-bit converter: what each bit of a code adds to the output,
/// bit 0 first, scaled so all twelve add up to one.
///
/// Fitted from the steps of slow sawtooths. Each bit is worth a little less
/// than twice the one below, so the output falls back where many bits change
/// at once, and that uneven staircase is most of the chip's sound.
inline constexpr std::array<double, 12> kSidBitWeights{
    5.4357173444e-04, 7.6113214830e-04, 1.2904715623e-03, 2.3227781767e-03,
    4.4508006323e-03, 8.6247381393e-03, 1.6803809368e-02, 3.2777685621e-02,
    6.4136530806e-02, 1.2544682802e-01, 2.5281303293e-01, 4.9002862086e-01};

/// The bow after the converter: y = x - a x^2, with x the converter's level on
/// a swing from -1 to 1. Fitted from the even harmonics of the chip's
/// triangle, which the converter alone cannot make, with the filter bypassed.
inline constexpr double kSidQuadratic = 0.146;

/// How much of that bow comes after the chip's voices are mixed, on the same
/// swing. Set from the sum and difference tones of two recorded voices, and
/// the rest of kSidQuadratic is inside each voice.
inline constexpr double kSidMixQuadratic = 0.058;

/// The 6581's noise, in dB per hertz against a full-scale sine's fundamental,
/// below and above kHissSplitHz, from the take with no note. It does not
/// follow the note, so all of it is fixed.
inline constexpr double kSidNoiseLowDbPerHz = -104.4;
inline constexpr double kSidNoiseHighDbPerHz = -115.0;
inline constexpr FixedHiss kSidFixedHiss{1.0, 1.0};

/// A voltage-controlled oscillator's sine, straight from its output, from the
/// takes between C3 and C5. Its shape hardly changes with pitch.
///
///   2nd -24.7, 3rd -25.9, 4th -46.6, 5th -42.0 dB on the fundamental
///   6th -56.1, 7th -53.1, 8th -62.1, 9th -57.2, 10th -64.6
inline constexpr MeasuredRecipe kVcoRecipe{{{1.0f, 0.0f},
                                            {4.6386e-03f, -5.8213e-02f},
                                            {5.0505e-02f, -6.4706e-03f},
                                            {-1.4862e-03f, -4.4627e-03f},
                                            {7.9406e-03f, -2.0611e-04f},
                                            {9.2417e-04f, -1.2586e-03f},
                                            {-2.1810e-03f, -3.2029e-04f},
                                            {-7.4257e-04f, 2.6270e-04f},
                                            {1.3764e-03f, 1.7846e-04f},
                                            {5.8038e-04f, -9.2275e-05f}}};

/// The noise under the VCO's notes, in dB per hertz against the fundamental,
/// measured as for the synthesizers. It follows the note. The skirt near each
/// note is added as pitch wander instead. See kVcoWanderCents.
inline constexpr double kVcoNoiseDbPerHz = -122.0;
inline constexpr FixedHiss kVcoFixedHiss{0.0, 0.0};

/// How the VCO's pitch moves within a held note: about 0.2 cents rms, spread
/// evenly from half a hertz up to kVcoWanderHz, scaling with pitch.
inline constexpr double kVcoWanderCents = 0.2;
inline constexpr double kVcoWanderHz = 60.0;

/// How much sooner the VCO's mixer clips its negative half than its positive
/// one, as a ratio of the distances to its two rails. Each side uses the
/// op-amp bus's cubic knee.
inline constexpr double kVcoMixerMismatch = 2.44;

/// Which tonewheel band a partial at this frequency reads.
inline int wheelBandFor(double freq) noexcept {
  int band = 0;

  for (double edge : kWheelBandEdges)
    band += freq >= edge ? 1 : 0;

  return band;
}

/// Where each of the combo organ's bands below starts, in Hz, halfway in
/// pitch between the bands either side.
///
/// The organ's filter belongs to the key rather than the lever, so a band is
/// chosen by the key played and a partial high in a low note's series keeps
/// the low key's shape.
inline constexpr std::array<double, 7> kComboBandEdges{
    77.8, 220.0, 311.1, 439.9, 622.2, 879.9, 1759.7};

/// The combo organ's bands, from the bottom, from its 8' lever (16' for the
/// lowest band). Each harmonic is the power mean of the takes in its band,
/// with the phase of their sum.
///
///   band  notes              3rd    5th    7th    9th, dB on the fundamental
///      0  C2 (16')          -16.2  -26.1  -33.4  -39.5
///      1  F#2 (16') to F#3  -18.5  -29.4  -37.4  -43.8
///      2  C4                -22.2  -35.0  -44.4  -51.9
///      3  F#4               -24.9  -39.2  -49.5  -57.5
///      4  C5                -27.4  -43.1  -54.4  -62.8
///      5  F#5               -29.8  -46.9  -58.6  -67.1
///      6  C6 and F#6        -33.0  -51.0  -63.6  -68.5
///      7  C7 and above      -35.1  -55.3  -68.9  -71.6
///
/// The top band takes the band below's even harmonics, since at C7 those were
/// leakage from the key's other levers.
inline constexpr std::array<MeasuredRecipe, 8> kComboRecipes{{
    {{{1.0000e+00f, 0.0000e+00f},
      {4.3350e-04f, -1.6374e-03f},
      {-1.4397e-01f, -5.7099e-02f},
      {-3.8345e-04f, 4.0171e-04f},
      {-1.6360e-02f, 4.6995e-02f},
      {1.2239e-04f, 3.2587e-04f},
      {1.8232e-02f, 1.0989e-02f},
      {2.3708e-04f, -3.1959e-04f},
      {8.1102e-03f, -6.8985e-03f},
      {2.5475e-05f, -6.7907e-05f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {1.6760e-03f, -1.8782e-04f},
      {1.0084e-01f, -6.1964e-02f},
      {4.2237e-04f, -3.4460e-04f},
      {2.9089e-02f, -1.7487e-02f},
      {1.8823e-04f, 2.6161e-04f},
      {7.0462e-03f, -1.1509e-02f},
      {-2.0245e-04f, -2.8221e-04f},
      {4.1344e-03f, -4.9122e-03f},
      {6.7831e-05f, -5.4604e-05f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {8.3722e-04f, 4.3105e-04f},
      {3.1623e-02f, 7.1331e-02f},
      {3.2009e-05f, 3.6852e-04f},
      {-1.7663e-02f, 1.0811e-03f},
      {-1.5301e-04f, -1.0677e-04f},
      {2.8460e-03f, -5.3076e-03f},
      {2.8553e-04f, -1.3158e-04f},
      {1.0511e-03f, 2.3104e-03f},
      {-2.3881e-05f, 4.4986e-05f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {6.8508e-04f, 5.7662e-04f},
      {-1.9458e-02f, 5.3717e-02f},
      {-3.1993e-04f, 1.4591e-04f},
      {-4.9861e-04f, -1.0970e-02f},
      {1.1437e-04f, -2.0053e-04f},
      {7.4023e-04f, 3.2814e-03f},
      {-2.2396e-04f, 1.5813e-04f},
      {-3.8204e-04f, -1.2748e-03f},
      {4.9494e-05f, 2.5614e-05f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {4.2192e-04f, 7.7239e-04f},
      {-3.6519e-02f, 2.1655e-02f},
      {-3.0088e-04f, -2.9927e-04f},
      {6.8576e-03f, -1.3758e-03f},
      {-1.0964e-04f, 5.4763e-05f},
      {-1.7936e-03f, -6.7326e-04f},
      {3.8332e-04f, -2.7742e-05f},
      {3.4700e-04f, 6.3771e-04f},
      {-3.4101e-05f, -3.0139e-05f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {6.5109e-05f, 1.3709e-03f},
      {-3.0862e-02f, -9.3330e-03f},
      {3.3316e-04f, -3.6308e-04f},
      {4.2997e-04f, 4.5141e-03f},
      {1.5009e-04f, -1.3410e-04f},
      {1.1158e-03f, -3.4642e-04f},
      {-6.2677e-04f, -5.2486e-05f},
      {-2.7888e-04f, -3.4353e-04f},
      {5.2872e-06f, 5.9567e-05f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-1.4682e-03f, 1.1620e-03f},
      {-7.4154e-03f, -2.1245e-02f},
      {-1.2970e-05f, 2.3279e-03f},
      {-2.8005e-03f, -4.1146e-04f},
      {1.5940e-04f, 2.1635e-04f},
      {-4.0455e-04f, 5.1966e-04f},
      {4.0480e-05f, 4.3361e-05f},
      {4.7693e-05f, 3.7488e-04f},
      {1.2707e-04f, 1.6867e-04f}}},
    // The top band's even harmonics are the band below's. See above.
    {{{1.0000e+00f, 0.0000e+00f},
      {-1.4682e-03f, 1.1620e-03f},
      {9.3192e-03f, -1.4922e-02f},
      {-1.2970e-05f, 2.3279e-03f},
      {2.6157e-04f, -1.6983e-03f},
      {1.5940e-04f, 2.1635e-04f},
      {-1.9236e-04f, -3.0213e-04f},
      {4.0480e-05f, 4.3361e-05f},
      {-1.4385e-04f, -2.1924e-04f},
      {1.2707e-04f, 1.6867e-04f}}},
}};

/// Which combo organ band a key at this frequency reads.
inline int comboBandFor(double freq) noexcept {
  int band = 0;

  for (double edge : kComboBandEdges)
    band += freq >= edge ? 1 : 0;

  return band;
}

/// The combo organ's hiss, in dB per hertz against a single note's
/// fundamental, below and above kHissSplitHz, measured against C4. It is the
/// same with no key down, so all of it is fixed. Played kComboByEar quieter.
inline constexpr double kComboNoiseLowDbPerHz = -87.9;
inline constexpr double kComboNoiseHighDbPerHz = -92.4;
inline constexpr FixedHiss kComboFixedHiss{1.0, 1.0};
inline constexpr ByEar kComboByEar{0.0, -10.0};

/// The highest note, as a MIDI number, each of the motor's recipes below
/// stands for. One per semitone, since its tone changes from one to the next
/// and does so the same way every time.
inline constexpr std::array<int, 38> kMotorBandTops{
    42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60,
    61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79};

/// The motor of a pedal synthesizer that makes its sound by spinning a motor
/// and picking up its turning coils with an inductor, one recipe per semitone
/// from MIDI 42 to 79, the notes it holds steadily. Each is one held note, two
/// seconds of it, after the motor has settled.
///
///   notes      2nd    3rd    4th    5th    6th    7th, dB on the fundamental
///   42          -8.8   -6.2   -9.1  -13.0  -20.4  -24.1
///   43          -9.2   -7.0   -9.7  -15.2  -20.5  -22.6
///   44         -10.2   -6.9  -10.7  -15.2  -19.0  -25.0
///   45         -11.4   -7.0  -12.7  -17.1  -20.2  -28.8
///   46         -12.3   -7.4  -13.3  -18.6  -21.8  -25.7
///   47         -13.0   -7.7  -14.0  -20.3  -18.7  -30.5
///   48         -14.0   -8.4  -15.8  -21.8  -19.5  -30.8
///   49         -14.7   -8.0  -19.1  -23.3  -19.4  -37.4
///   50         -18.6   -8.4  -20.9  -21.1  -21.8  -31.7
///   51         -18.3   -8.9  -22.0  -22.4  -20.1  -33.7
///   52         -17.8   -8.9  -23.4  -22.2  -20.4  -31.2
///   53         -21.1  -10.1  -25.0  -20.9  -21.9  -37.5
///   54         -22.2  -10.1  -24.7  -21.3  -22.7  -29.0
///   55         -19.9  -10.4  -26.7  -21.5  -22.7  -32.5
///   56         -20.1  -10.9  -24.8  -21.4  -22.2  -31.4
///   57         -23.3  -10.9  -30.5  -20.3  -25.4  -28.4
///   58         -19.9  -11.2  -25.5  -20.5  -24.9  -28.3
///   59         -14.7  -10.3  -29.9  -22.2  -19.6  -24.2
///   60         -25.5  -12.0  -26.4  -20.3  -29.1  -30.5
///   61         -15.1  -11.6  -28.7  -20.0  -20.2  -22.7
///   62         -22.3  -13.1  -26.8  -23.4  -28.5  -33.4
///   63         -15.6  -11.3  -25.8  -21.7  -19.8  -26.8
///   64         -21.1  -12.8  -27.0  -20.1  -27.3  -26.8
///   65         -16.0  -11.7  -24.5  -24.9  -20.0  -27.8
///   66         -21.2  -12.9  -24.4  -19.2  -24.6  -29.5
///   67         -16.7  -13.3  -22.4  -23.0  -20.9  -26.3
///   68         -20.8  -13.2  -20.8  -18.4  -22.0  -30.5
///   69         -18.0  -13.8  -21.6  -21.0  -20.6  -25.6
///   70         -18.1  -12.8  -22.0  -19.3  -20.0  -24.8
///   71         -17.6  -15.0  -16.8  -19.6  -18.6  -21.7
///   72         -18.4  -15.2  -18.1  -16.2  -15.3  -21.1
///   73         -17.9  -19.2  -14.0  -19.4  -14.5  -22.6
///   74         -20.1  -17.7  -17.5  -18.7  -20.2  -27.7
///   75         -18.7  -14.2  -16.6  -20.1  -15.7  -23.4
///   76         -21.2  -15.8  -16.2  -17.5  -14.6  -19.7
///   77         -20.7  -18.1  -14.5  -21.9  -14.6  -30.2
///   78         -20.2  -19.4  -13.9  -19.7  -14.4  -28.0
///   79         -13.3  -11.9  -14.8  -16.1  -14.3  -21.4

inline constexpr std::array<MeasuredRecipe, 38> kMotorRecipes{{
    {{{1.0000e+00f, 0.0000e+00f},
      {-3.3391e-01f, -1.3998e-01f},
      {-1.8784e-01f, -4.5034e-01f},
      {-3.4882e-01f, -2.4978e-02f},
      {-1.2178e-01f, -1.8916e-01f},
      {8.8405e-02f, 3.6892e-02f},
      {4.2139e-02f, -4.6445e-02f},
      {1.7127e-01f, 1.0290e-02f},
      {2.2981e-02f, 4.3845e-02f},
      {1.0400e-02f, 2.5567e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-2.9818e-01f, -1.7353e-01f},
      {-1.3788e-01f, -4.2516e-01f},
      {-3.2394e-01f, -4.1321e-02f},
      {-6.7909e-02f, -1.6034e-01f},
      {6.0596e-02f, 7.1998e-02f},
      {6.5252e-02f, -3.6061e-02f},
      {1.3994e-01f, 6.4618e-02f},
      {1.7174e-02f, 3.4859e-02f},
      {4.1440e-03f, 3.3896e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-2.5670e-01f, -1.7292e-01f},
      {-9.9426e-02f, -4.4191e-01f},
      {-2.8494e-01f, -5.6929e-02f},
      {-6.2165e-02f, -1.6185e-01f},
      {4.6461e-02f, 1.0187e-01f},
      {4.9045e-02f, -2.7926e-02f},
      {1.4886e-01f, 1.0351e-01f},
      {-1.0068e-02f, 4.0974e-02f},
      {3.4533e-02f, 9.8172e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-2.0748e-01f, -1.7366e-01f},
      {-6.1266e-02f, -4.4084e-01f},
      {-2.1722e-01f, -8.0597e-02f},
      {-4.3509e-02f, -1.3349e-01f},
      {3.6834e-02f, 9.0715e-02f},
      {3.5656e-02f, 7.6471e-03f},
      {8.7407e-02f, 8.6595e-02f},
      {-1.2684e-02f, 4.1072e-02f},
      {-3.9067e-03f, -6.9811e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-1.6651e-01f, -1.7520e-01f},
      {-3.9455e-02f, -4.2557e-01f},
      {-1.9551e-01f, -9.4793e-02f},
      {-3.6724e-02f, -1.1184e-01f},
      {-1.7021e-02f, 7.9085e-02f},
      {5.1836e-02f, 4.7693e-03f},
      {4.1942e-02f, 1.2496e-01f},
      {-1.0978e-02f, 1.7050e-02f},
      {9.1085e-03f, 3.3767e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-1.2680e-01f, -1.8559e-01f},
      {-1.2313e-02f, -4.1414e-01f},
      {-1.7193e-01f, -1.0307e-01f},
      {-1.6100e-02f, -9.5663e-02f},
      {-4.6973e-02f, 1.0649e-01f},
      {2.8241e-02f, 1.0107e-02f},
      {2.5414e-02f, 1.3529e-01f},
      {-2.8702e-02f, 1.3868e-02f},
      {1.9464e-02f, 6.7364e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-8.6209e-02f, -1.8008e-01f},
      {1.9582e-02f, -3.7942e-01f},
      {-1.4361e-01f, -7.6431e-02f},
      {-3.1173e-02f, -7.5423e-02f},
      {-6.0878e-02f, 8.6167e-02f},
      {2.1880e-02f, 1.8977e-02f},
      {-8.6955e-03f, 1.0823e-01f},
      {-1.1892e-02f, -1.1421e-03f},
      {1.1933e-02f, 7.2070e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-6.1268e-02f, -1.7273e-01f},
      {5.8261e-02f, -3.9481e-01f},
      {-8.9149e-02f, -6.5191e-02f},
      {-3.5104e-02f, -5.8314e-02f},
      {-8.4557e-02f, 6.5286e-02f},
      {4.5056e-04f, 1.3431e-02f},
      {-3.3698e-02f, 9.3772e-02f},
      {-2.2207e-02f, -5.4455e-03f},
      {1.3546e-02f, 1.1877e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-2.4752e-02f, -1.1417e-01f},
      {4.0099e-02f, -3.7837e-01f},
      {-6.1468e-02f, -6.5567e-02f},
      {-4.3084e-02f, -7.7211e-02f},
      {-7.0984e-02f, 3.8925e-02f},
      {-1.2612e-02f, 2.2833e-02f},
      {-4.6461e-02f, 6.3885e-02f},
      {-1.3350e-02f, 5.5871e-04f},
      {1.5218e-02f, 2.1011e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {2.3496e-02f, -1.1908e-01f},
      {8.3320e-02f, -3.4967e-01f},
      {-3.9600e-02f, -6.8519e-02f},
      {-4.7794e-02f, -5.8530e-02f},
      {-9.8500e-02f, -2.0131e-03f},
      {-1.6629e-02f, 1.2049e-02f},
      {-7.4953e-02f, 4.1679e-02f},
      {-4.3716e-03f, -1.4436e-02f},
      {1.1941e-02f, 3.3076e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {3.0980e-02f, -1.2446e-01f},
      {9.4830e-02f, -3.4439e-01f},
      {-4.4346e-02f, -5.1397e-02f},
      {-4.1875e-02f, -6.5640e-02f},
      {-9.4624e-02f, -1.4071e-02f},
      {-1.4215e-02f, 2.3652e-02f},
      {-7.2895e-02f, 3.3447e-02f},
      {-1.1388e-02f, -1.4711e-02f},
      {1.4981e-02f, 3.4430e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {6.4389e-02f, -6.0462e-02f},
      {8.0892e-02f, -3.0345e-01f},
      {-5.8122e-03f, -5.5867e-02f},
      {-4.8254e-02f, -7.6398e-02f},
      {-6.8230e-02f, -4.3220e-02f},
      {-1.3109e-02f, -2.0712e-03f},
      {-6.5689e-02f, 6.3288e-03f},
      {-1.1018e-02f, -9.9148e-04f},
      {-1.6345e-02f, 2.4118e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {5.4937e-02f, -5.4771e-02f},
      {1.0683e-01f, -2.9310e-01f},
      {-1.8926e-02f, -5.4793e-02f},
      {-4.5186e-02f, -7.3704e-02f},
      {-5.2647e-02f, -5.1153e-02f},
      {-3.5397e-02f, 4.4989e-04f},
      {-5.7848e-02f, -6.3554e-03f},
      {1.5081e-03f, 2.7885e-03f},
      {-2.8080e-02f, 3.4287e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {1.0015e-01f, 9.4876e-03f},
      {1.0263e-01f, -2.8229e-01f},
      {3.6803e-02f, -2.8361e-02f},
      {-2.9876e-02f, -7.8514e-02f},
      {-7.9608e-03f, -7.2632e-02f},
      {-2.3530e-02f, -2.7394e-03f},
      {-3.0581e-02f, -4.4018e-02f},
      {6.0939e-04f, -1.0886e-02f},
      {-2.0806e-02f, 6.4439e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {9.8199e-02f, -6.0077e-03f},
      {1.3094e-01f, -2.5196e-01f},
      {1.6135e-02f, -5.5242e-02f},
      {-1.9609e-02f, -8.2429e-02f},
      {-9.6758e-03f, -7.6966e-02f},
      {-2.3499e-02f, -1.2828e-02f},
      {-4.8643e-02f, -4.2084e-02f},
      {3.2611e-03f, -9.6187e-03f},
      {-3.6292e-02f, 3.3539e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {6.8365e-02f, 1.5093e-03f},
      {1.0949e-01f, -2.6150e-01f},
      {1.8458e-02f, -2.3316e-02f},
      {-1.8920e-02f, -9.4215e-02f},
      {-7.6095e-04f, -5.3564e-02f},
      {-3.5126e-02f, -1.4515e-02f},
      {-1.2141e-02f, -3.5304e-02f},
      {-1.6752e-02f, 3.0106e-03f},
      {-2.7689e-02f, -4.8507e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {8.0865e-02f, 5.9926e-02f},
      {1.6912e-01f, -2.1919e-01f},
      {4.5491e-02f, -2.6820e-02f},
      {-4.3165e-03f, -9.4454e-02f},
      {4.8629e-02f, -2.9456e-02f},
      {-6.8123e-03f, -3.7977e-02f},
      {1.0616e-02f, -5.5502e-02f},
      {-5.5260e-03f, 3.6026e-03f},
      {-2.0706e-02f, -2.0076e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {1.4979e-01f, 1.0865e-01f},
      {1.5501e-01f, -2.6201e-01f},
      {3.1708e-02f, 2.9700e-03f},
      {2.8035e-02f, -7.1941e-02f},
      {8.3661e-02f, -6.2907e-02f},
      {-4.8784e-02f, -3.7744e-02f},
      {3.4147e-02f, -3.0121e-02f},
      {1.1212e-02f, -8.9866e-03f},
      {-1.4075e-02f, -4.1830e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {4.8104e-02f, 2.2626e-02f},
      {1.4116e-01f, -2.0647e-01f},
      {4.6653e-02f, -1.0145e-02f},
      {2.1625e-02f, -9.3845e-02f},
      {2.5654e-02f, -2.3735e-02f},
      {-2.3362e-03f, -2.9605e-02f},
      {5.4260e-03f, -3.7409e-02f},
      {-1.1077e-02f, -6.8076e-03f},
      {-6.8293e-03f, -3.0091e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {1.0688e-01f, 1.4009e-01f},
      {2.0437e-01f, -1.6652e-01f},
      {3.4785e-02f, 1.1521e-02f},
      {6.4298e-02f, -7.5897e-02f},
      {8.9257e-02f, 4.0402e-02f},
      {1.3067e-02f, -7.1762e-02f},
      {6.1483e-02f, 1.1074e-02f},
      {-1.7874e-02f, 1.1088e-02f},
      {4.4458e-02f, -2.8088e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {6.1450e-02f, 4.5303e-02f},
      {1.5942e-01f, -1.5359e-01f},
      {4.5173e-02f, 6.7883e-03f},
      {4.0294e-02f, -5.4345e-02f},
      {3.6252e-02f, -1.0345e-02f},
      {1.8483e-03f, -2.1409e-02f},
      {2.7933e-02f, -1.4284e-02f},
      {-4.1587e-04f, -5.5169e-03f},
      {1.1797e-02f, -1.0131e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {5.6908e-02f, 1.5545e-01f},
      {2.1773e-01f, -1.6418e-01f},
      {4.4725e-02f, 2.5407e-02f},
      {7.1530e-02f, -4.0479e-02f},
      {8.5522e-02f, 5.5912e-02f},
      {2.9183e-02f, -3.4972e-02f},
      {2.3656e-02f, 2.2033e-02f},
      {-1.2807e-02f, -3.2327e-03f},
      {4.1528e-02f, 3.5516e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {5.4393e-02f, 6.9697e-02f},
      {1.9223e-01f, -1.2556e-01f},
      {2.8747e-02f, 3.3985e-02f},
      {8.2490e-02f, -5.5267e-02f},
      {3.8940e-02f, 1.8761e-02f},
      {2.7246e-02f, -3.6465e-02f},
      {3.9675e-02f, 1.5250e-02f},
      {8.8263e-03f, -1.7114e-02f},
      {2.6892e-02f, 7.6010e-04f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {1.7734e-02f, 1.5703e-01f},
      {2.4967e-01f, -7.5791e-02f},
      {2.7988e-02f, 5.2566e-02f},
      {5.6267e-02f, -7.4642e-03f},
      {1.7296e-02f, 9.8715e-02f},
      {3.7801e-02f, -1.4722e-02f},
      {2.1106e-02f, 1.5585e-02f},
      {-2.2987e-03f, -1.0802e-02f},
      {1.8943e-03f, 3.0781e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {4.4075e-02f, 7.5526e-02f},
      {2.1241e-01f, -7.9119e-02f},
      {9.1336e-03f, 5.9263e-02f},
      {1.0740e-01f, -2.3203e-02f},
      {3.8673e-02f, 4.4045e-02f},
      {3.0036e-02f, -1.5251e-02f},
      {3.0320e-02f, 2.7175e-02f},
      {1.9979e-02f, 2.7153e-03f},
      {5.2327e-03f, 2.2413e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-7.7505e-03f, 1.4624e-01f},
      {2.1671e-01f, -1.0665e-02f},
      {-4.8379e-03f, 7.5772e-02f},
      {6.9939e-02f, 1.0552e-02f},
      {-1.5200e-02f, 8.9092e-02f},
      {4.7902e-02f, 5.3983e-03f},
      {-4.3943e-03f, 4.0382e-02f},
      {7.7543e-03f, -1.4845e-02f},
      {-1.7587e-02f, 2.8966e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {1.5948e-02f, 8.9300e-02f},
      {2.1778e-01f, 1.4387e-02f},
      {-3.2472e-02f, 8.5600e-02f},
      {1.1555e-01f, 3.2401e-02f},
      {1.2578e-02f, 7.8714e-02f},
      {2.8102e-02f, -9.9009e-03f},
      {1.2082e-03f, 2.1698e-02f},
      {9.2280e-03f, 2.0984e-02f},
      {-3.4589e-02f, 1.5117e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-2.1310e-02f, 1.2356e-01f},
      {1.9982e-01f, 4.6800e-02f},
      {-3.3020e-02f, 7.6125e-02f},
      {7.4855e-02f, 4.8856e-02f},
      {-4.6442e-02f, 8.0858e-02f},
      {4.5391e-02f, 2.6493e-02f},
      {-1.8785e-02f, 3.6404e-02f},
      {8.2632e-03f, -2.8563e-03f},
      {-3.0847e-02f, 4.8139e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-2.7812e-02f, 1.2166e-01f},
      {2.2009e-01f, 6.2407e-02f},
      {-5.5013e-02f, 5.7780e-02f},
      {7.1097e-02f, 8.1201e-02f},
      {-5.3823e-02f, 8.4299e-02f},
      {4.6294e-02f, 3.4361e-02f},
      {-1.4280e-02f, 2.4314e-02f},
      {8.1451e-03f, 7.6958e-03f},
      {-2.2316e-02f, -8.9319e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-7.1788e-02f, 1.1030e-01f},
      {1.6068e-01f, 7.6839e-02f},
      {-1.2734e-01f, 6.9777e-02f},
      {1.9290e-03f, 1.0433e-01f},
      {-9.5231e-02f, 6.7764e-02f},
      {2.5766e-02f, 7.8195e-02f},
      {-4.3699e-02f, 2.1759e-02f},
      {2.3660e-02f, 2.3957e-02f},
      {-5.1170e-03f, -1.3546e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-1.1428e-01f, 3.7638e-02f},
      {1.0395e-01f, 1.3920e-01f},
      {-1.2336e-01f, -1.4282e-02f},
      {-4.9275e-02f, 1.4695e-01f},
      {-1.7187e-01f, -7.7948e-03f},
      {-1.3731e-02f, 8.7434e-02f},
      {-6.3255e-02f, 2.0690e-02f},
      {6.1228e-03f, 1.6066e-02f},
      {2.1093e-02f, 1.3014e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-1.1702e-01f, -5.0127e-02f},
      {2.7287e-02f, 1.0675e-01f},
      {-1.0200e-01f, -1.7134e-01f},
      {-1.0337e-01f, 2.7588e-02f},
      {-1.0682e-01f, -1.5530e-01f},
      {-7.3708e-02f, 4.1517e-03f},
      {-4.3474e-02f, -4.5213e-02f},
      {-3.3366e-02f, -2.3243e-02f},
      {5.2470e-03f, 2.7587e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-9.8254e-02f, 4.7717e-03f},
      {2.5809e-03f, 1.3050e-01f},
      {-1.2527e-01f, -4.7824e-02f},
      {-7.5992e-02f, 8.6965e-02f},
      {-7.8961e-02f, -5.6671e-02f},
      {-2.7103e-02f, 3.0863e-02f},
      {-2.1707e-02f, -1.8926e-02f},
      {6.3897e-05f, 5.0020e-03f},
      {-3.3900e-03f, 8.5797e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-1.1155e-01f, 3.3068e-02f},
      {6.4701e-02f, 1.8420e-01f},
      {-5.1431e-02f, -1.3866e-01f},
      {-9.6471e-02f, 1.9168e-02f},
      {-1.2550e-01f, -1.0489e-01f},
      {-6.6175e-02f, 1.3204e-02f},
      {-4.9241e-02f, 3.2028e-03f},
      {-3.0517e-02f, -1.0478e-02f},
      {4.8846e-03f, 3.9037e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-8.1584e-02f, -3.0634e-02f},
      {6.3025e-02f, 1.4891e-01f},
      {-7.8970e-02f, -1.3389e-01f},
      {-1.3271e-01f, 1.9130e-02f},
      {-3.7092e-02f, -1.8237e-01f},
      {-1.0114e-01f, 2.2116e-02f},
      {-3.4099e-03f, -1.0951e-01f},
      {-1.9978e-02f, 1.6098e-02f},
      {-2.4278e-02f, -1.9690e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {2.6329e-02f, -8.8304e-02f},
      {6.0977e-02f, 1.0799e-01f},
      {1.0591e-01f, -1.5465e-01f},
      {-7.6523e-02f, 2.4792e-02f},
      {1.0018e-01f, -1.5812e-01f},
      {-3.1046e-02f, -1.2680e-03f},
      {5.4574e-02f, -7.4005e-02f},
      {3.1386e-02f, -8.5285e-03f},
      {-1.5213e-02f, -2.0945e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-5.7833e-02f, -7.9278e-02f},
      {-2.0699e-02f, 1.0564e-01f},
      {-6.1742e-02f, -1.9117e-01f},
      {-9.9376e-02f, 2.9084e-02f},
      {-4.3731e-02f, -1.8636e-01f},
      {-3.5459e-02f, -1.7847e-02f},
      {-2.8940e-02f, -7.0449e-02f},
      {-8.8337e-03f, -3.7470e-02f},
      {-1.7335e-02f, 2.0799e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-2.0568e-01f, 6.8438e-02f},
      {-1.5252e-02f, 2.5241e-01f},
      {-4.0984e-02f, -1.7703e-01f},
      {-1.5458e-01f, -2.8349e-02f},
      {-6.5365e-02f, -1.8084e-01f},
      {-8.4851e-02f, 8.6075e-05f},
      {-9.4902e-03f, -4.7298e-02f},
      {2.7126e-03f, -1.1632e-02f},
      {-2.2667e-02f, 2.6384e-02f}}},
}};

/// The highest note, as a MIDI number, each of the coil's bands below stands
/// for. Neighbouring notes share a band while their harmonics up to the 7th
/// stay within 1.5 dB of the band's first note.
inline constexpr std::array<int, 26> kCoilBandTops{
    43, 45, 47, 49, 51, 53, 54, 56, 57, 58, 59, 60,  62,
    63, 64, 65, 67, 85, 88, 90, 92, 95, 96, 99, 100, 103};

/// The same pedal with its coils driven by alternating current, so they sing
/// without turning, from MIDI 42 to 103. A square, which the coils and the
/// pickup round off differently at every pitch. Each band is the power mean of
/// its notes with the phase of their sum.
///
///   notes      2nd    3rd    4th    5th    6th    7th, dB on the fundamental
///   42 to 43   -32.4   -5.8  -32.3  -10.6  -33.0  -16.8
///   44 to 45   -33.3   -6.1  -32.3  -12.1  -34.5  -19.4
///   46 to 47   -33.3   -6.7  -32.9  -14.0  -36.1  -22.0
///   48 to 49   -35.0   -7.6  -34.7  -16.3  -37.0  -24.0
///   50 to 51   -35.2   -8.6  -35.4  -18.8  -38.8  -25.2
///   52 to 53   -32.6  -10.0  -35.7  -21.2  -39.6  -26.8
///   54         -30.3  -11.3  -34.5  -22.4  -39.0  -29.3
///   55 to 56   -27.7  -12.9  -33.7  -23.3  -38.1  -33.6
///   57         -28.0  -14.1  -34.7  -23.5  -39.4  -36.6
///   58         -25.2  -15.9  -32.8  -24.6  -39.2  -37.5
///   59         -23.6  -17.7  -31.9  -26.6  -41.4  -35.4
///   60         -23.3  -19.1  -32.1  -29.1  -45.9  -33.4
///   61 to 62   -23.3  -19.3  -31.2  -37.3  -43.2  -33.5
///   63         -25.3  -17.9  -31.8  -31.2  -39.8  -31.4
///   64         -27.2  -16.4  -33.0  -25.6  -38.8  -29.5
///   65         -29.8  -15.3  -34.8  -22.9  -39.1  -27.3
///   66 to 67   -35.2  -14.3  -40.0  -20.5  -43.8  -24.4
///   68 to 85   -41.1  -12.9  -43.4  -18.7  -44.7  -22.8
///   86 to 88   -37.3  -12.6  -39.1  -19.5  -41.1  -25.4
///   89 to 90   -36.7  -12.8  -38.8  -20.5  -41.5  -27.2
///   91 to 92   -36.1  -13.2  -38.4  -21.6  -41.5  -29.4
///   93 to 95   -35.7  -13.4  -38.3  -22.6  -42.4  -31.3
///   96         -34.8  -13.9  -37.5  -24.1  -42.2  -34.3
///   97 to 99   -33.8  -14.9  -37.0  -26.5  -42.8  -39.2
///   100        -33.6  -15.5  -37.7  -28.2  -45.1  -42.7
///   101 to 103  -31.8  -17.1  -37.5  -32.4  -48.5  -48.4

inline constexpr std::array<MeasuredRecipe, 26> kCoilRecipes{{
    {{{1.0000e+00f, 0.0000e+00f},
      {-8.7946e-03f, -2.2183e-02f},
      {1.2491e-01f, -4.9757e-01f},
      {-2.4141e-02f, 9.6214e-04f},
      {-1.9693e-01f, -2.1990e-01f},
      {-1.3240e-02f, 1.7960e-02f},
      {-1.4510e-01f, -7.6522e-03f},
      {2.0691e-03f, 1.9177e-02f},
      {-4.3150e-02f, 5.2771e-02f},
      {6.9823e-03f, 1.0535e-02f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-5.4137e-03f, -2.0830e-02f},
      {1.5498e-01f, -4.6838e-01f},
      {-2.4028e-02f, -2.4597e-03f},
      {-1.2820e-01f, -2.1147e-01f},
      {-1.5163e-02f, 1.1133e-02f},
      {-1.0399e-01f, -2.6520e-02f},
      {-4.4667e-03f, 1.1052e-02f},
      {-3.8654e-02f, 3.9089e-02f},
      {1.4438e-03f, 5.6068e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-3.8120e-03f, -2.1318e-02f},
      {1.7367e-01f, -4.2679e-01f},
      {-2.0924e-02f, -8.4445e-03f},
      {-7.5619e-02f, -1.8487e-01f},
      {-1.5160e-02f, 3.8513e-03f},
      {-7.4760e-02f, -2.7396e-02f},
      {-6.6471e-03f, 5.5351e-03f},
      {-4.0950e-02f, 2.6352e-02f},
      {8.7635e-04f, 3.3098e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {5.8309e-03f, -1.6830e-02f},
      {1.8552e-01f, -3.7573e-01f},
      {-1.0573e-02f, -1.5152e-02f},
      {-3.6844e-02f, -1.4924e-01f},
      {-1.2841e-02f, -5.6979e-03f},
      {-5.7357e-02f, -2.6205e-02f},
      {-7.0055e-03f, 2.3392e-04f},
      {-3.9510e-02f, 7.5175e-03f},
      {-3.9994e-04f, 4.5194e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {1.3449e-02f, -1.0912e-02f},
      {1.9387e-01f, -3.1623e-01f},
      {-7.0126e-04f, -1.6964e-02f},
      {-1.4507e-02f, -1.1429e-01f},
      {-5.6618e-03f, -1.0025e-02f},
      {-4.4083e-02f, -3.3084e-02f},
      {-4.9557e-03f, -2.0154e-03f},
      {-2.5889e-02f, -8.0525e-03f},
      {-3.4121e-03f, 4.4732e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {2.2560e-02f, -6.5984e-03f},
      {1.9312e-01f, -2.5116e-01f},
      {7.2568e-03f, -1.4647e-02f},
      {-5.5225e-03f, -8.6790e-02f},
      {-7.4155e-04f, -1.0477e-02f},
      {-2.4700e-02f, -3.8556e-02f},
      {-3.9703e-03f, -2.3163e-03f},
      {-1.1278e-02f, -6.9622e-03f},
      {-5.9607e-03f, 1.2057e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {3.0535e-02f, 1.7327e-03f},
      {1.8565e-01f, -1.9870e-01f},
      {1.4492e-02f, -1.1990e-02f},
      {-8.1763e-04f, -7.5604e-02f},
      {2.5423e-03f, -1.0958e-02f},
      {-6.8047e-03f, -3.3679e-02f},
      {-3.8280e-03f, -4.2762e-03f},
      {-1.1161e-02f, -3.5865e-03f},
      {-5.1394e-03f, -2.4478e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {3.8911e-02f, 1.3032e-02f},
      {1.7068e-01f, -1.4837e-01f},
      {1.9510e-02f, -6.9729e-03f},
      {8.0839e-03f, -6.8178e-02f},
      {7.3749e-03f, -1.0098e-02f},
      {3.9892e-03f, -2.0559e-02f},
      {-1.6797e-03f, -5.5616e-03f},
      {-7.9804e-03f, -1.2314e-02f},
      {-7.4391e-04f, -3.8837e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {3.6611e-02f, 1.6182e-02f},
      {1.5312e-01f, -1.2479e-01f},
      {1.7927e-02f, -4.1224e-03f},
      {2.0391e-02f, -6.3616e-02f},
      {8.1641e-03f, -6.9056e-03f},
      {3.0057e-03f, -1.4491e-02f},
      {-7.5181e-04f, -6.3681e-03f},
      {3.3168e-03f, -1.6136e-02f},
      {1.6195e-04f, -1.1989e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {4.6043e-02f, 3.0155e-02f},
      {1.3022e-01f, -9.4002e-02f},
      {2.2931e-02f, -1.2251e-03f},
      {3.2738e-02f, -4.9070e-02f},
      {1.0440e-02f, -3.4797e-03f},
      {-1.6747e-03f, -1.3221e-02f},
      {4.2113e-03f, -5.7353e-03f},
      {1.1276e-02f, -1.7311e-03f},
      {-3.1660e-04f, -4.1094e-04f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {5.1049e-02f, 4.1620e-02f},
      {1.0641e-01f, -7.6349e-02f},
      {2.5465e-02f, 2.5615e-04f},
      {3.7611e-02f, -2.8253e-02f},
      {8.2530e-03f, -1.9925e-03f},
      {3.9159e-03f, -1.6552e-02f},
      {4.4831e-03f, -1.7342e-03f},
      {4.3924e-03f, 5.6084e-03f},
      {-8.9720e-04f, -4.3352e-04f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {4.9070e-02f, 4.7881e-02f},
      {8.6973e-02f, -6.8641e-02f},
      {2.4692e-02f, 2.4595e-03f},
      {3.4238e-02f, -8.1613e-03f},
      {5.0767e-03f, -2.4579e-04f},
      {1.5507e-02f, -1.4814e-02f},
      {3.1382e-03f, 2.9355e-03f},
      {-5.8035e-03f, -2.8691e-04f},
      {1.3521e-03f, -6.2275e-04f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {3.8931e-02f, 5.6299e-02f},
      {7.0369e-02f, -8.2241e-02f},
      {2.5512e-02f, 1.0630e-02f},
      {1.3599e-02f, 9.5735e-04f},
      {6.6967e-03f, -1.6829e-03f},
      {1.7252e-02f, 1.2236e-02f},
      {-3.1879e-03f, 1.6794e-03f},
      {1.1930e-02f, -6.4516e-03f},
      {-9.9293e-04f, 4.2124e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {1.9454e-02f, 5.0829e-02f},
      {7.7605e-02f, -1.0105e-01f},
      {1.7155e-02f, 1.9133e-02f},
      {-1.7429e-02f, -2.1308e-02f},
      {9.6186e-03f, 3.5528e-03f},
      {-1.9603e-02f, 1.8499e-02f},
      {9.4577e-04f, -2.4724e-03f},
      {2.7074e-03f, 2.1790e-02f},
      {-4.0168e-03f, -1.6301e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {1.0427e-02f, 4.2338e-02f},
      {1.0255e-01f, -1.1173e-01f},
      {1.0765e-02f, 1.9774e-02f},
      {-4.5609e-03f, -5.2431e-02f},
      {8.7300e-03f, 7.5497e-03f},
      {-3.0458e-02f, -1.3512e-02f},
      {5.3281e-03f, 1.9558e-04f},
      {-2.3952e-02f, 1.1275e-02f},
      {1.4314e-03f, -2.7459e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {2.7413e-03f, 3.2241e-02f},
      {1.3183e-01f, -1.0956e-01f},
      {3.5711e-03f, 1.7864e-02f},
      {2.4087e-02f, -6.7500e-02f},
      {3.9557e-03f, 1.0329e-02f},
      {-1.4387e-02f, -4.0835e-02f},
      {3.9617e-03f, 5.2466e-03f},
      {-2.6566e-02f, -1.6745e-02f},
      {3.4357e-03f, 1.9666e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-1.7994e-03f, 1.7381e-02f},
      {1.7270e-01f, -8.7980e-02f},
      {-7.7929e-04f, 9.9883e-03f},
      {7.2880e-02f, -6.0241e-02f},
      {-1.8916e-04f, 6.4407e-03f},
      {3.4214e-02f, -4.9517e-02f},
      {3.5672e-04f, 4.2136e-03f},
      {1.3831e-02f, -4.0682e-02f},
      {7.6212e-04f, 2.7267e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-1.7361e-03f, 8.6163e-03f},
      {2.0954e-01f, 8.3686e-02f},
      {-3.5055e-03f, 5.7727e-03f},
      {7.9756e-02f, 8.4835e-02f},
      {-4.6595e-03f, 3.4645e-03f},
      {2.5032e-02f, 6.8050e-02f},
      {-4.8520e-03f, 1.2520e-03f},
      {-1.8332e-03f, 4.9075e-02f},
      {-4.2610e-03f, -5.6304e-04f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-1.8130e-03f, 1.3581e-02f},
      {1.8300e-01f, 1.4716e-01f},
      {-6.5197e-03f, 8.9445e-03f},
      {3.1325e-02f, 1.0122e-01f},
      {-7.8208e-03f, 3.9958e-03f},
      {-1.2915e-02f, 5.2434e-02f},
      {-6.5343e-03f, 2.8133e-04f},
      {-1.9510e-02f, 2.0807e-02f},
      {-4.3443e-03f, -1.6504e-03f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-1.3530e-03f, 1.4563e-02f},
      {1.8073e-01f, 1.4088e-01f},
      {-5.9938e-03f, 9.8695e-03f},
      {3.3226e-02f, 8.8798e-02f},
      {-6.9141e-03f, 4.7916e-03f},
      {-5.7223e-03f, 4.3181e-02f},
      {-5.5299e-03f, 1.4008e-03f},
      {-1.1266e-02f, 1.6578e-02f},
      {-3.6256e-03f, -3.7116e-04f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {-1.6915e-04f, 1.5624e-02f},
      {1.7587e-01f, 1.3153e-01f},
      {-4.7477e-03f, 1.1093e-02f},
      {3.3820e-02f, 7.6167e-02f},
      {-5.7942e-03f, 6.1187e-03f},
      {-1.0978e-03f, 3.3879e-02f},
      {-4.6935e-03f, 2.5861e-03f},
      {-5.9192e-03f, 1.1772e-02f},
      {-2.9887e-03f, 4.9730e-04f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {9.7705e-04f, 1.6291e-02f},
      {1.7713e-01f, 1.1873e-01f},
      {-3.4301e-03f, 1.1625e-02f},
      {3.8365e-02f, 6.3790e-02f},
      {-3.8100e-03f, 6.5385e-03f},
      {4.0853e-03f, 2.6881e-02f},
      {-3.0029e-03f, 3.0989e-03f},
      {-1.8792e-03f, 8.6127e-03f},
      {-1.7551e-03f, 9.7575e-04f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {3.5267e-03f, 1.7757e-02f},
      {1.7201e-01f, 1.0387e-01f},
      {-1.3245e-03f, 1.3330e-02f},
      {3.7850e-02f, 4.9741e-02f},
      {-2.2007e-03f, 7.4531e-03f},
      {6.2154e-03f, 1.8183e-02f},
      {-1.6896e-03f, 3.2594e-03f},
      {2.7303e-04f, 4.5687e-03f},
      {0.0000e+00f, 0.0000e+00f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {6.5543e-03f, 1.9437e-02f},
      {1.5678e-01f, 8.8977e-02f},
      {1.7764e-03f, 1.3973e-02f},
      {3.0627e-02f, 3.6156e-02f},
      {-4.9443e-05f, 7.2704e-03f},
      {3.7788e-03f, 1.0278e-02f},
      {-3.9351e-04f, 2.5228e-03f},
      {4.3071e-04f, 1.3079e-03f},
      {0.0000e+00f, 0.0000e+00f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {1.1826e-02f, 1.7169e-02f},
      {1.4704e-01f, 8.0463e-02f},
      {6.1415e-03f, 1.1461e-02f},
      {2.6288e-02f, 2.8446e-02f},
      {2.0479e-03f, 5.1644e-03f},
      {2.7699e-03f, 6.8237e-03f},
      {0.0000e+00f, 0.0000e+00f},
      {0.0000e+00f, 0.0000e+00f},
      {0.0000e+00f, 0.0000e+00f}}},
    {{{1.0000e+00f, 0.0000e+00f},
      {1.5593e-02f, 2.0619e-02f},
      {1.2655e-01f, 6.0353e-02f},
      {6.9748e-03f, 1.1412e-02f},
      {1.7926e-02f, 1.6059e-02f},
      {1.5112e-03f, 3.4309e-03f},
      {5.7702e-04f, 3.7535e-03f},
      {0.0000e+00f, 0.0000e+00f},
      {0.0000e+00f, 0.0000e+00f},
      {0.0000e+00f, 0.0000e+00f}}},
}};

/// The recipe a partial at this frequency reads, from a list of the highest
/// note each recipe stands for: the nearest semitone's, and the end ones
/// beyond the recorded notes.
template <size_t N>
inline int noteBandFor(const std::array<int, N> &tops, double freq) noexcept {
  if (!(freq > 0.0))
    return 0;

  const double note = 69.0 + 12.0 * std::log2(freq / 440.0);

  for (size_t i = 0; i < N; ++i)
    if (note < (double)tops[i] + 0.5)
      return (int)i;

  return (int)N - 1;
}

/// The highest frequency a recipe on that list is read at, which is half a
/// semitone above its top note, or none for the last.
template <size_t N>
inline double noteBandTopHz(const std::array<int, N> &tops, int band) noexcept {
  if (band < 0 || band >= (int)N - 1)
    return 0.0;

  return 440.0 * std::exp2(((double)tops[(size_t)band] + 0.5 - 69.0) / 12.0);
}

/// The noise under a note, in dB per hertz against its fundamental (dBc/Hz),
/// at 500 Hz and at 2.5 kHz, at one recorded note. Between them it is
/// interpolated by note, and beyond them held. The engine plays the two as its
/// bands below and above kPedalHissSplitHz.
struct NoiseAt {
  double note;   ///< MIDI number
  double lowDb;  ///< at 500 Hz
  double highDb; ///< at 2.5 kHz
};

/// Where the motor pedal's noise is split into its two bands, in Hz. Lower
/// than kHissSplitHz, because its noise starts to fall at a few hundred hertz
/// on the low notes and a few kilohertz on the high ones, so the two bands'
/// levels, each following the notes' pitches, move that corner.
inline constexpr double kPedalHissSplitHz = 1000.0;

/// And the one pole its top band goes through, since every note's noise falls
/// above about this.
inline constexpr double kPedalHissTopHz = 5000.0;

/// The motor's noise, from the residual once every harmonic and every third
/// of the pitch is fitted out of each held note, fitted as one pole in third
/// octaves and read at the two frequencies. Broadband, and growing as the
/// motor spins faster. It follows the note, since the silent takes are 50 dB
/// under it.
inline constexpr std::array<NoiseAt, 7> kMotorNoise{{
    {42.0, -58.4, -67.1},
    {48.0, -62.4, -70.1},
    {54.0, -68.8, -73.4},
    {60.0, -67.5, -71.0},
    {66.0, -68.5, -69.5},
    {72.0, -51.4, -57.3},
    {78.0, -47.2, -51.7},
}};

/// The coil's noise, measured the same way. Its top end opens up between
/// MIDI 60 and 66, where its tone also turns.
inline constexpr std::array<NoiseAt, 11> kCoilNoise{{
    {42.0, -66.4, -78.3},
    {48.0, -69.7, -82.9},
    {54.0, -70.9, -83.8},
    {60.0, -69.4, -80.8},
    {66.0, -69.4, -70.4},
    {72.0, -66.3, -67.1},
    {78.0, -62.9, -64.0},
    {84.0, -60.6, -62.0},
    {90.0, -60.5, -61.5},
    {96.0, -54.9, -56.3},
    {102.0, -53.0, -54.5},
}};

/// The noise at a frequency, as power per hertz against the fundamental's,
/// for the band below the split and the band above it.
template <size_t N>
inline void noiseAt(const std::array<NoiseAt, N> &knots, double freq,
                    double &low, double &high) noexcept {
  const double note =
      freq > 0.0 ? 69.0 + 12.0 * std::log2(freq / 440.0) : knots[0].note;

  size_t i = 0;

  while (i + 1 < N && note > knots[i + 1].note)
    ++i;

  double lowDb = knots[i].lowDb, highDb = knots[i].highDb;

  if (i + 1 < N && note > knots[i].note) {
    const double t =
        (note - knots[i].note) / (knots[i + 1].note - knots[i].note);
    lowDb += t * (knots[i + 1].lowDb - lowDb);
    highDb += t * (knots[i + 1].highDb - highDb);
  }

  low = std::pow(10.0, lowDb / 10.0);
  high = std::pow(10.0, highDb / 10.0);
}

/// Neither noise grows with more keys in any way that could be measured, as
/// the pedal plays one note at a time, so all of it follows the notes.
inline constexpr FixedHiss kMotorFixedHiss{0.0, 0.0};
inline constexpr FixedHiss kCoilFixedHiss{0.0, 0.0};

} // namespace ovt
