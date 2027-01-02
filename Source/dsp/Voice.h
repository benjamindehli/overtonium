#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>

#include "Drift.h"
#include "Envelope.h"
#include "Harmonics.h"
#include "KarplusString.h"
#include "Keyboard.h"
#include "Lfo.h"
#include "Params.h"
#include "Velocity.h"

namespace ovt {

/// Fades a partial out as it approaches Nyquist, so high partials of high
/// notes fade smoothly before they can alias.
inline float nyquistGain(double freq, double sampleRate) noexcept {
  const double fadeStart = sampleRate * 0.42;
  const double fadeEnd = sampleRate * 0.49;

  if (freq <= fadeStart)
    return 1.0f;
  if (freq >= fadeEnd)
    return 0.0f;

  const double t = (freq - fadeStart) / (fadeEnd - fadeStart);
  return (float)(0.5 * (1.0 + std::cos(3.14159265358979324 * t)));
}

/// Where the keyboard tracking rolloff sits, in Hz. A fixed corner that
/// higher notes walk their partials up through, like an instrument's body.
inline constexpr double kTrackingCornerHz = 1000.0;

/// How far MPE slide moves the keyboard tracking, in dB per octave. Half the
/// range of the control itself.
inline constexpr float kSlideTrackDb = 6.0f;

/// How much of a partial survives at the pitch it is being played at.
/// Measured against the fundamental, so the keyboard stays even in level and
/// only the spectrum thins.
///
/// @param dbPerOctave  0 switches it off entirely.
inline float trackingGain(double partialHz, double fundamentalHz,
                          double dbPerOctave) noexcept {
  if (dbPerOctave <= 0.0)
    return 1.0f;

  const auto above = [](double hz) {
    return hz > kTrackingCornerHz ? std::log2(hz / kTrackingCornerHz) : 0.0;
  };

  const auto octaves = above(partialHz) - above(fundamentalHz);

  if (octaves <= 0.0)
    return 1.0f;

  // 6.0206 dB is a factor of two in amplitude.
  return (float)std::exp2(-dbPerOctave * octaves / 6.020599913279624);
}

/// Where a slide axis has moved to, against where this note found it, in
/// -1 to 1.
///
/// One scale for both directions, the larger of the two distances from the
/// rest. Scaling each direction on its own would make the short side a
/// hair-trigger when the rest sits near one end of the axis.
inline float slideDisplacement(float rest, float now) noexcept {
  const auto from = std::clamp(rest, -1.0f, 1.0f);
  const auto to = std::clamp(now, -1.0f, 1.0f);

  // Between 1 and 2, so it stays well away from zero and is safe to divide by
  // as it is.
  const auto room = std::max(1.0f - from, from + 1.0f);

  return (to - from) / room;
}

/// How far ahead the amplitude reads its shape, in turns. A quarter turns
/// Sine into a cosine, so a note begins at full level and dips.
///
/// Here, outside the voice, because the engine reads the same shapes
/// when a channel's modulator is shared, and the two have to agree.
inline constexpr double kAmpShapeOffset = 0.25;

/// What the tremolo leaves of the fader. It only takes away: a shape of 1
/// keeps the whole fader and -1 removes the whole depth.
///
/// Clamped because Random is a spline that overshoots its points by a few
/// percent, which would otherwise lift a partial above its own fader.
///
/// Here, outside the voice, because a recording's noise is fitted with the
/// same gain the voice plays. See resynthesis::analyse.
inline float tremoloGain(float shape, float depth) noexcept {
  return std::clamp(1.0f - depth * 0.5f * (1.0f - shape), 0.0f, 1.0f);
}

/// What the amplitude modulator leaves of the fader, for any shape. Fall and
/// Rise are a level envelope rather than a cycle, so depth is how far under
/// the fader the curve reaches: Fall starts at the fader and ends @p depth
/// under it, and Rise starts @p depth under it and ends at it. At full depth
/// each reaches silence. @p shape is Lfo::value, which is the one-shot level
/// for Fall and its negative for Rise.
inline float ampModGain(LfoShape which, float shape, float depth) noexcept {
  if (which == LfoShape::Fall)
    return std::clamp(1.0f - depth * (1.0f - shape), 0.0f, 1.0f);

  if (which == LfoShape::Rise)
    return std::clamp(1.0f + depth * shape, 0.0f, 1.0f);

  return tremoloGain(shape, depth);
}

/// The modulator values every voice on a channel reads, when that channel's
/// modulator is shared by every note.
///
/// Worked out by the engine before any voice runs, since each voice renders
/// a whole buffer, which leaves stepping a shared phase to the engine. One
/// value per control block boundary, so the gain ramp works as it does off a
/// voice's own modulator. A null pointer means sharing is off. See
/// SynthEngine::advanceSharedModulators.
struct SharedModulation {
  const float *pitch = nullptr;
  const float *amp = nullptr;

  /// How many boundaries each channel holds, so channel i starts at i * stride.
  /// The noise channel comes after the 32 partials.
  int stride = 0;

  /// Where the tonewheel organ's motor is in its turn at the start of this
  /// chunk, and how far it turns each sample. One motor drives every wheel, so
  /// every voice reads the same one. Only Wheel listens. See kWheelMotorHz.
  double motorTurns = 0.0;
  double motorStep = 0.0;
};

/// What a voice needs to know to glide. The engine keeps a copy so a
/// note-off can start one too, from these stored values.
struct GlideSettings {
  /// Each partial's time, then the noise channel's at kNumHarmonics.
  std::array<float, kNumHarmonics + 1> seconds{};
  GlideMode mode = GlideMode::Rate;

  static GlideSettings of(const SynthParams &p) noexcept {
    GlideSettings g;

    for (int i = 0; i < kNumHarmonics; ++i)
      g.seconds[(size_t)i] = p.osc[(size_t)i].glideSeconds;

    g.seconds[(size_t)kNumHarmonics] = p.noise.glideSeconds;

    g.mode = p.global.glideMode;
    return g;
  }
};

/// One polyphonic voice: 32 independently tuned, enveloped and modulated sine
/// partials.
class Voice {
public:
  /// Where each partial's note sounds, in semitones above 1 Hz, then the noise
  /// channel's at kNumHarmonics, which its string and its KEYBOARD row follow.
  /// Absolute, so a glide can start from a voice playing a different one.
  using Pitches = std::array<double, kNumHarmonics + 1>;
  /// LFOs, envelope-driven gain interpolation and the Nyquist guard update once
  /// per control block. 32 frames is ~0.7 ms at
  /// 44.1 kHz.
  static constexpr int kControlBlock = 32;

  /// @param seed  distinguishes this voice's random stream from its siblings.
  void prepare(double newSampleRate, uint32_t seed);

  /// Silences the voice and clears what it was playing. Its random streams
  /// carry on, so the next note drifts its own way.
  void reset() noexcept;

  /// Starts every random stream again from the seed prepare was given, and
  /// the motor's, wheels' and ring modulators' turns from zero, so two renders
  /// of the same thing after a reset match.
  void restartStreams() noexcept;

  /// Moves the voice to a different render rate and keeps it sounding. Every
  /// rate-dependent value is a coefficient recomputed from the stored rate, so
  /// this can happen under a sounding note. Used by the lo-fi rate setting.
  void setRenderRate(double newSampleRate) noexcept;

  /// @param channel  the MIDI channel the note arrived on, so the engine can
  ///                  tell voices apart under MPE.
  ///
  /// @param frequency  where the engine has tuned this key, or zero to tune it
  ///                   from the temperament in the parameters. Adaptive
  ///                   depends on what else is sounding, which only the
  ///                   engine can see.
  void noteOn(int channel, int note, float velocity, const SynthParams &p,
              double frequency = 0.0) noexcept;
  /// @param lift  see Envelope::noteOff.
  void noteOff(float lift = 1.0f) noexcept;

  /// Moves a sounding note to a different key and keeps it going, for
  /// legato. Envelopes, phases and drift carry on. The phrase's first velocity
  /// is kept, so a legato run keeps its timbre.
  void retune(int channel, int note, double frequency) noexcept;

  /// Moves a sounding note to another version of the same key, sliding there
  /// over the time given, or at once for a time of zero. For the adaptive
  /// temperament. The slide starts where the note is, and the frequency the
  /// engine reads back is the target. See SynthEngine::settleAdaptive.
  void retuneTo(double frequency, double seconds) noexcept;
  void steal() noexcept; ///< fast fade-out so the voice can be reused

  /// The same fade over a time of the caller's choosing, for a note that has
  /// handed its phrase on and should go quietly.
  void fade(float seconds) noexcept;

  /// How fast the note fades while a sustain pedal part way down holds it, as
  /// a share of each channel's own release rate. Nought holds it. See
  /// Envelope::setPedalFade.
  void setPedalFade(float rate) noexcept;

  /// Carries on where another voice is: every envelope at its stage and level,
  /// the modulators and drift mid-cycle, and the phrase's velocity. Called on
  /// a voice that has just been given a note. The pitch is left to
  /// startGlide.
  void takeOver(const Voice &from) noexcept;

  /// Where every partial's note is sounding right now, glide included, so a
  /// note taking over from this one can start from exactly here.
  Pitches notePitches() const noexcept;

  /// The same pitch for all of them, for a note gliding from one that has
  /// finished and left only its frequency behind.
  static Pitches uniformPitches(double frequency) noexcept;

  /// Sets every partial and the noise channel gliding from where it was to this
  /// voice's note, each over its own channel's time. Call after the note has
  /// been set. A channel with a glide time of zero sounds at the note at once.
  void startGlide(const Pitches &from, const GlideSettings &glide) noexcept;

  double getFrequency() const noexcept { return baseFreq; }

  /// Polyphonic aftertouch for this voice. Channel pressure arrives separately
  /// through SynthParams, and whichever is higher wins.
  void setPolyPressure(float v) noexcept { polyPressure = v; }
  float getPolyPressure() const noexcept { return polyPressure; }

  /// MPE slide for this note, as a displacement from where this note's slide
  /// began.
  ///
  /// Relative because controllers disagree about the rest position. Some rest
  /// at the centre and others at one end, and read absolutely the second kind
  /// would jump to the far end of the slide as soon as the axis engages. The
  /// first value a note is given becomes its zero. See slideDisplacement.
  void setSlide(float v) noexcept {
    if (!slideRested) {
      slideRest = std::clamp(v, -1.0f, 1.0f);
      slideRested = true;
    }

    slide = slideDisplacement(slideRest, v);
  }

  /// Pitch bend belonging to this note alone, in semitones. Added to the
  /// wheel, so an ordinary keyboard and a per-note controller both work.
  void setNoteBend(float semitones) noexcept { noteBendSemitones = semitones; }
  float getNoteBend() const noexcept { return noteBendSemitones; }

  bool isActive() const noexcept { return active; }
  bool isReleasing() const noexcept { return released; }
  int getNote() const noexcept { return midiNote; }
  int getChannel() const noexcept { return midiChannel; }

  /// The order the note started in, which the engine counts up, for finding
  /// the oldest and newest voices.
  uint64_t getAge() const noexcept { return startOrder; }
  void setAge(uint64_t v) noexcept { startOrder = v; }

  /// Peak output amplitude of each partial during the last render call, for
  /// metering. Sampled once per control block.
  const std::array<float, kNumHarmonics> &getPartialPeaks() const noexcept {
    return partialPeaks;
  }

  /// The noise channel's envelope against its gain, which is what reaches
  /// the resonator. See getNoiseMeterPeak for what is heard.
  float getNoisePeak() const noexcept { return noisePeak; }

  /// The louder of that and the Karplus-Strong string as heard, which rings
  /// on long after the burst that strikes it. For the meter.
  float getNoiseMeterPeak() const noexcept { return noiseMeterPeak; }

  /// The pitch of the noise channel's string in the last block, its glide
  /// included, or zero while the string is off. See Noise::lastFreq.
  double getStringFrequency() const noexcept { return noise.lastFreq; }

  /// Where each partial's envelope stands, signed by which half of it is
  /// running: positive on the way in, negative once the key is up.
  const std::array<float, kNumHarmonics> &getPartialEnvelopes() const noexcept {
    return partialEnvelopes;
  }

  /// How far the tremolo has pulled each partial down, 0 to 1.
  const std::array<float, kNumHarmonics> &getPartialTremolos() const noexcept {
    return partialTremolos;
  }

  /// Where each partial is sounding in the last render call, as octaves above
  /// 1 Hz, so log2 of its frequency, with every bend and wander in it. For the
  /// resonator, which pans each string after what drives it.
  const std::array<double, kNumHarmonics> &getPartialOctaves() const noexcept {
    return partialOctaves;
  }

  /// Where pitch modulation and drift have this partial now, in cents.
  const std::array<float, kNumHarmonics> &getPartialPitches() const noexcept {
    return partialPitches;
  }

  /// What the VELOCITY row has left of each partial, 0 to 1. Full leaves a
  /// partial at its own level. Latched at note-on.
  const std::array<float, kNumHarmonics> &
  getPartialVelocities() const noexcept {
    return partialVelocities;
  }

  /// Room for one power per control block of the longest call the engine
  /// makes, SynthEngine::kModChunk samples. The engine checks the two agree.
  static constexpr int kMaxPowerBlocks = 2048 / kControlBlock + 1;

  /// How loud this note's partials were together in each control block of
  /// the last call, as the sum of their squared amplitudes. Filled only on the
  /// characters with hiss, whose noise the engine sizes from every note at
  /// once. See
  /// SynthEngine::renderHiss.
  const std::array<float, kMaxPowerBlocks> &getBlockPowers() const noexcept {
    return blockPowers;
  }

  /// The same for the noise above the split. The two differ only on Motor and
  /// Coil, whose noise is weighted by each partial's own pitch, below and
  /// above the split apart, and then carries the measured level itself.
  const std::array<float, kMaxPowerBlocks> &
  getBlockPowersHigh() const noexcept {
    return blockPowersHigh;
  }

  /// What the AFTERTOUCH row is putting into each partial, 0 to 1, from the
  /// row's amount against the pressure. Unsigned.
  const std::array<float, kNumHarmonics> &getPartialPressures() const noexcept {
    return partialPressures;
  }

  float getNoiseEnvelope() const noexcept { return noiseEnvelope; }
  float getNoiseTremolo() const noexcept { return noiseTremolo; }

  /// The same two for the noise channel, which has a velocity and an
  /// aftertouch amount of its own.
  float getNoiseVelocity() const noexcept { return noiseVelocity; }
  float getNoisePressure() const noexcept { return noisePressure; }

  /// What the KEYBOARD row has left of each partial on this note's key, 0 to
  /// 1, following the key while a glide carries the note to a new one. Full
  /// leaves a partial at its own level.
  const std::array<float, kNumHarmonics> &getPartialKeyboards() const noexcept {
    return partialKeyboards;
  }

  float getNoiseKeyboard() const noexcept { return noiseKeyboard; }

  /// Roughly how loud this voice was during the last render, for choosing
  /// which one to steal. The loudest partial, as the channel meters use.
  float lastLevel() const noexcept {
    auto loudest = noisePeak;

    for (auto peak : partialPeaks)
      loudest = std::max(loudest, peak);

    return loudest;
  }

  /// Adds this voice into the (already-sized) stereo buffers. Master gain is
  /// applied downstream by the engine.
  /// @param shared  the modulator values this channel's whole keyboard is
  /// reading, where it is reading any. See SharedModulation.
  void render(float *left, float *right, int numSamples, const SynthParams &p,
              const SharedModulation &shared = {}) noexcept;

private:
  /// See renderNoise.
  struct NoiseRun;

  /// Adds the noise channel and its string into the buffers.
  ///
  /// @param source  whether a partial follows it, so it writes its ring even
  ///                while unheard
  /// @param ringFrom  the partial whose wave multiplies it, or -1 for none or
  ///                for a link at zero depth. See NoiseParams::amSource.
  /// @param backEnd  how much of that ring a loop keeps out of what it passes
  ///                on, by the end of the block. See Voice::render.
  /// @param foldAliases  on the lo-fi rate, where folding is wanted
  /// @param defer  where to set the block up, when the noise channel is in a
  ///                loop, which then plays it a sample at a time with
  ///                tickNoise and finishNoise. Says whether it did.
  bool renderNoise(float *left, float *right, int len, const SynthParams &,
                   float pressure, const SharedModulation &shared, int block,
                   bool source, int ringFrom, float backEnd, bool foldAliases,
                   NoiseRun *defer) noexcept;

  /// One sample of a block renderNoise set up, at n in the block, and what
  /// is left to do once the block is played.
  void tickNoise(NoiseRun &, int n) noexcept;
  void finishNoise(const NoiseRun &) noexcept;

  /// Adds the leaking wheels on Wheel. foldAliases is true on the lo-fi rate,
  /// where the Nyquist fade is skipped.
  void renderLeaks(float *left, float *right, int len, double keyFreq,
                   double power, bool foldAliases) noexcept;

  /// Everything one partial of this note carries from block to block.
  struct Partial {
    double phase = 0.0;
    Lfo pitchLfo;
    Lfo ampLfo;
    Envelope env;
    SmoothRandom drift;
    /// Carried across control blocks so gain ramps smoothly.
    float lastGain = 0.0f;
    /// Latched at note-on from this strip's own velocity sensitivity.
    float velGain = 1.0f;
    /// What the strike amount made of that same velocity, as multipliers on
    /// the delay and the attack. Latched at note-on like the gain.
    float delayScale = 1.0f;
    float attackScale = 1.0f;

    /// What the KEYBOARD row leaves of the level, and the amount and key it
    /// was worked out for, so it is worked out again only when one of them
    /// moves: when the knob turns or a glide carries the note to a new key.
    KeyboardCache keyboard;

    /// The attack time the knob and that velocity come to, and the knob value
    /// it was worked out for, so it is recomputed only when the knob moves.
    float onsetFor = 0.0f;
    float onsetSeconds = 0.0f;
    bool onsetStale = true;
    bool gainPrimed = false;

    /// The pitch the lamp has settled at, in semitones off the note, which is
    /// where the Bulb character measures its amplitude error from. Primed on
    /// the first block of a note so a note begins at its settled pitch. See
    /// Voice::render.
    double bulbSettled = 0.0;
    bool semisPrimed = false;

    /// The table this partial was reading last block, so a block that changes
    /// tables can cross-fade. Null until it has read one.
    const Wave *lastWave = nullptr;

    /// How far this partial still is from its note, in semitones, and how much
    /// of that it closes each control block. Straight lines in pitch, stepped
    /// per block like the modulators.
    double glideSemis = 0.0;
    double glideStep = 0.0;

    /// Where the shaft under this partial's tonewheel is in its turn. Drawn
    /// when a note starts, and only read on Wheel. See wheelShaftHz.
    double shaftTurns = 0.0;

    /// Where this partial's motor is in its turn, three cycles of its note,
    /// which Motor's tables are read at. Stepped on every character, so it is
    /// in step whenever Motor is chosen. See cyclesFor.
    double motorTurn = 0.0;

    /// Where each of its ring modulators is in its cycle, the two that make
    /// sidebands and the slow one, on Motor and Coil. See PedalRing.
    std::array<double, 3> ringTurns{};

    /// Where its note is in its cycle: the key's pitch with bend, glide and
    /// the temperament, before this partial's place in the series, TUNE,
    /// STRETCH, drift and pitch modulation move it. Stepped whether or not
    /// SYNC is on, so switching it on mid-note restarts on the note's cycle.
    /// See OscParams::sync.
    std::uint64_t notePhase = 0;

    /// Where a synced partial starts each cycle of its note: its phase and
    /// its motor turn when the note began, so at pure harmonic tuning every
    /// restart lands where it already was. Motor's tables span three cycles,
    /// so its turn restarts on every third, which `noteCycles` counts.
    std::uint64_t syncPhase = 0;
    std::uint64_t syncTurn = 0;
    int noteCycles = 0;

    /// The second half of the band-limited step a restart at the end of the
    /// last block left for the first sample of this one.
    float syncPending = 0.0f;

    /// Whether the table it read last block spans three cycles, so a block
    /// that cross-fades reads the old table at its own phase.
    bool lastWaveTurned = false;

    /// On Motor and Coil, the table a change of table is still fading from,
    /// or a partial whose phase is moved blends from, whether it spans three
    /// cycles, and how far it has come towards lastWave, 0 to 1. Null when it
    /// reads lastWave alone. See kPedalFadeSeconds.
    const Wave *fadeWave = nullptr;
    bool fadeTurned = false;
    float fadeMix = 1.0f;

    /// How far this partial's oscillator has wandered from its pitch, in
    /// cents, on VCO. Kept from note to note, since the wander belongs to the
    /// oscillator. See kVcoWanderCents.
    double wanderCents = 0.0;

    /// Its frequency in the last block it played, which a partial it
    /// modulates reads for the Nyquist guard. See OscParams::amSource.
    double lastFreq = 0.0;

    /// How deep another partial's wave was multiplying this one at the end of
    /// the last block, so the depth ramps.
    float lastRingDepth = 0.0f;

    /// How much of that ring a loop was keeping out of what this partial
    /// passes on at the end of the last block, so it ramps.
    /// See Voice::render.
    float lastLoopBack = 0.0f;

    /// How far another partial's wave was moving this one's phase at the end
    /// of the last block, in 2^-32 of a turn per unit of the wave, so the
    /// index ramps.
    float lastPhaseDepth = 0.0f;

    /// Its last two samples as a modulator, for a partial that moves its own
    /// phase. The average of the two is what moves it, as on the DX7, which
    /// keeps a deep index from hunting between two values every sample.
    std::array<float, 2> fedBack{};

    /// The offset feeding its own phase back puts in the wave, followed so it
    /// can be taken out. See Voice::render.
    float fedMean = 0.0f;

    /// What this partial passed on as a modulator was scaled by at the end of
    /// the last block: its velocity, aftertouch, KEYBOARD row, tremolo and
    /// half-pedal, everything its level has but the fader and the mute.
    /// Below zero until a note's first block sets it.
    float lastSourceGain = -1.0f;
  };

  /// The noise channel, with its own envelope and random stream, so each note
  /// gets its own noise. A shared stream would layer the same signal in every
  /// voice.
  struct Noise {
    Envelope env;
    KarplusString string;

    /// Whether the string is still sounding. It rings on after the noise that
    /// struck it has gone idle, and the voice stays alive while this is true.
    bool stringAlive = false;

    /// A damper brought down on the string by a steal or a fade, in seconds,
    /// or zero for none.
    float damperSeconds = 0.0f;
    Xorshift rng;
    Lfo ampLfo;
    float lowpassState = 0.0f;
    float velGain = 1.0f;
    float delayScale = 1.0f;
    float attackScale = 1.0f;
    KeyboardCache keyboard;
    float lastGain = 0.0f;
    bool gainPrimed = false;

    /// The pitch of its string in the last block, which a partial it
    /// modulates reads for the Nyquist guard, or zero while the string is
    /// off, since unpitched noise stays in tune when it folds. See
    /// Partial::lastFreq.
    double lastFreq = 0.0;

    /// What is left of its glide and how far it moves a block, as a partial's.
    /// Its string and its KEYBOARD row follow it. See Voice::startGlide.
    double glideSemis = 0.0;
    double glideStep = 0.0;

    /// The same two as a partial's. See Partial::lastRingDepth and
    /// Partial::lastSourceGain.
    float lastRingDepth = 0.0f;
    float lastLoopBack = 0.0f;
    float lastSourceGain = -1.0f;
  };

  std::array<Partial, kNumHarmonics> partials{};
  std::array<float, kNumHarmonics> partialPeaks{};

  /// What each partial that modulates another one gave over the last
  /// kControlBlock samples: its wave through its envelope and everything else
  /// that sets its level but the fader and the mute, so a muted or faded
  /// partial can still modulate. One ring per partial,
  /// all read and written at ringAt plus the sample's place in the block. A
  /// partial plays after the ones it follows, so it reads their samples from
  /// the same block. The partials of a loop play together a sample at a
  /// time, and one that reads a partial playing after it in the loop reads
  /// that partial's last sample. See Voice::render.
  ///
  /// The noise channel has the last ring, at kNoiseSource.
  std::array<std::array<float, kControlBlock>, kNumHarmonics + 1> ringSource{};
  int ringAt = 0;

  static_assert((kControlBlock & (kControlBlock - 1)) == 0,
                "the rings wrap with a mask");

  /// Read only by the strip lamps, outside the sound path. Each is a
  /// value the render loop already has, so capturing it is only a store.
  std::array<float, kNumHarmonics> partialEnvelopes{};
  std::array<float, kNumHarmonics> partialTremolos{};
  std::array<float, kNumHarmonics> partialPitches{};
  std::array<double, kNumHarmonics> partialOctaves{};
  std::array<float, kNumHarmonics> partialVelocities{};
  std::array<float, kNumHarmonics> partialPressures{};
  std::array<float, kNumHarmonics> partialKeyboards{};

  Noise noise;

  /// The wheels leaking into this note on Wheel, one per entry of
  /// kWheelLeaks. Each has its own phase, and its level slides across a block
  /// like a partial's does.
  struct Leak {
    double phase = 0.0;
    float lastGain = 0.0f;
  };

  std::array<Leak, kWheelLeaks.size()> leaks{};

  std::array<float, kMaxPowerBlocks> blockPowers{};
  std::array<float, kMaxPowerBlocks> blockPowersHigh{};

  /// The motor pedal's noise at every MIDI note, below and above the split,
  /// worked out once from kMotorNoise and kCoilNoise, so a partial looks its
  /// note up, which saves raising powers every block.
  std::array<std::array<float, 2>, 128> motorNoise{};
  std::array<std::array<float, 2>, 128> coilNoise{};

  float noisePeak = 0.0f;
  float noiseMeterPeak = 0.0f;
  float noiseEnvelope = 0.0f;
  float noiseTremolo = 0.0f;
  float noiseVelocity = 0.0f;
  float noisePressure = 0.0f;
  float noiseKeyboard = 0.0f;
  float lowpassCoef = 0.1f;

  double sampleRate = 44100.0;
  double baseFreq = 440.0;

  /// How far a retune by the adaptive temperament still has to slide, in
  /// semitones, and how far it goes in a sample. The same for every partial.
  /// See retuneTo.
  double retuneSemis = 0.0;
  double retuneStep = 0.0;
  int midiNote = -1;
  int midiChannel = 0;

  /// The seed prepare was given. reset starts every stream below from it.
  uint32_t randomSeed = 1u;

  /// The oscillator tables, shared with every other voice and taken in
  /// prepare, so they are built before the first note and freed with the
  /// last voice.
  std::shared_ptr<const CharacterTables> tables;

  Xorshift rng;

  /// Where each note's tonewheel shafts start, on a stream of their own so
  /// that every other character's draws from rng stay the same.
  Xorshift wheelRng;

  /// The VCO's wander, on a stream of its own for the same reason, and only
  /// drawn on VCO.
  Xorshift vcoRng;

  /// Where each note's ring modulators start on Motor and Coil, on a stream
  /// of its own for the same reason.
  Xorshift ringRng;

  float noteBendSemitones = 0.0f;
  float polyPressure = 0.0f;
  float slide = 0.0f;

  /// Where this note's slide axis started, and whether it has been set yet.
  /// See setSlide.
  float slideRest = 0.0f;
  bool slideRested = false;

  /// A partial's tuning blend, with this note's slide folded in when slide is
  /// aimed there. Clamped to 0 to 1.
  float blendOf(const SynthParams &p, int i) const noexcept {
    const auto base = p.osc[(size_t)i].tuneBlend;

    if (p.global.slideDest != SlideDestination::Tuning)
      return base;

    return std::clamp(base + slide, 0.0f, 1.0f);
  }
  /// Aftertouch drives gain directly, so it needs its own smoothing, or
  /// 7-bit MIDI values would step audibly.
  float pressureSmoothed = 0.0f;
  float pressureCoef = 1.0f;

  bool active = false;
  bool released = false;
  uint64_t startOrder = 0;
};

} // namespace ovt
