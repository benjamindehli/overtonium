#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include <atomic>

#include "AdaptiveSnapshot.h"
#include "BucketEcho.h"
#include "BusDrive.h"
#include "DigitalEcho.h"
#include "PlateReverb.h"
#include "Reverb.h"
#include "SpringReverb.h"
#include "SympatheticStrings.h"
#include "TapeEcho.h"
#include "Voice.h"
#include "Wobble.h"
#include "dm/dsp/OutputStage.h"

namespace ovt {

/// What the speed of a key coming up does to the tail it leaves behind.
///
/// A release velocity of 64 is neutral, 127 leaves twice the level and 1 half
/// of it, geometrically. Zero is neutral too, since many keyboards send zero
/// or a note-on of velocity zero when their keys sense only the press.
inline float liftFromVelocity(int velocity) noexcept {
  if (velocity <= 0)
    return 1.0f;

  const auto v = std::clamp(velocity, 1, 127);

  return (float)std::exp2((double)(v - 64) / 63.0);
}

/// Polyphonic voice pool.
///
/// The pool is larger than the maximum user-selectable polyphony, so a
/// stolen voice can finish its 4 ms fade from the surplus and stealing
/// stays click-free.
class SynthEngine {
public:
  /// The most voices a player can ask for, and the pool behind them with
  /// room for stolen voices to fade.
  static constexpr int kMaxPolyphony = 16;
  static constexpr int kPoolSize = kMaxPolyphony + 8;

  void prepare(double sampleRate);
  void reset() noexcept;

  /// The held chord as Adaptive last settled it, for the Tuning bar. Copies it
  /// into @p out and returns true if it has been settled again since the last
  /// call, or returns false and leaves @p out alone. Call from one thread
  /// only, other than the audio thread, which writes it.
  bool readAdaptiveSnapshot(AdaptiveSnapshot &out) noexcept {
    return adaptiveSnapshots.read(out);
  }

  /// The output stage runs Soft, Hard, Asymmetric and Fold alias-free, which
  /// costs every type dm::Curves::kLatency samples.
  static constexpr bool kAliasFreeCurves = true;

  /// The level a 1-bit converter plays at, either side of zero. A 1-bit
  /// converter keeps the sign alone, so every note comes out at the same
  /// level whatever its volume, and this sets how loud that is. It is the
  /// median loudness (RMS) of the summed channels across the factory presets
  /// on a held chord with the converter off, so 1 bit sounds about as loud as
  /// a typical patch without it. See SynthEngine::renderVoices.
  static constexpr float kOneBitLevel = 0.43f;

  /// Quieter than this, 40 dB under kOneBitLevel, a sample reads as silence
  /// at 1 bit. Silence has no sign, and without this a fading tail would play
  /// at the full level until it stopped. With it, a tail thins out over its
  /// last few dB and ends.
  static constexpr float kOneBitGate = kOneBitLevel * 0.01f;

  /// What the output stage costs, in samples, its lookahead and its curves,
  /// for the host to be told along with the bus stage's. Valid once prepare
  /// has run.
  int outputLatency() const noexcept { return outputStage.latency(); }

  /// Where the host's song is at the start of the next block, in quarter
  /// notes, and whether it is playing. While it plays, a shared modulator
  /// that follows the tempo lines its phase up with the song, so a note value
  /// lands on the beat. Call before each block. See advanceSharedModulators.
  void setTransport(double songBeats, bool playing) noexcept {
    transportBeats = songBeats;
    transportPlaying = playing;
  }

  /// How many voices may sound at once, up to kMaxPolyphony.
  void setPolyphony(int n) noexcept;

  /// Legato. With one voice the instrument is monophonic and the envelope
  /// carries on while any key is still down. With more it plays a top line: a
  /// key landing above everything held but the highest note carries that
  /// note's phrase on. See noteOnImpl.
  void setLegato(bool on) noexcept;

  /// How far apart two key presses can be and still count as one chord, in
  /// seconds. A key struck with others and landing under the top note is always
  /// a chord note.
  static constexpr double kChordWindowSeconds = 0.04;

  /// How far below the top note a key can land and still be read as the
  /// melody stepping down, when nothing held under it says otherwise, in
  /// semitones.
  static constexpr int kStepDown = 4;

  /// How quickly a note that has handed its phrase on goes once its key is up,
  /// in seconds. Short enough to stay clean, long enough to stay click-free.
  static constexpr double kHandoffFadeSeconds = 0.02;

  /// Ordinary keyboard notes, which use channel 0. A lift is the
  /// release velocity as a gain. See liftFromVelocity.
  void noteOn(int note, float velocity, const SynthParams &p) noexcept;
  void noteOff(int note, float lift = 1.0f) noexcept;
  void setSustainPedal(bool down) noexcept {
    setSustainDepth(down ? 1.0f : 0.0f);
  }

  /// How far down the sustain pedal is, nought to one, for half-pedalling.
  /// Anything above nought holds a note whose key comes up, and below one it
  /// fades at a share of its release rate, faster the less the pedal is down.
  /// Nought lets go of everything it held.
  void setSustainDepth(float depth) noexcept;

  /// Under MPE, where the parser holds the sustain pedal one zone at a time:
  /// how far down a zone's pedal is, for these channels, one bit per MIDI
  /// channel, and which notes it is holding, as the parser marks them.
  void setZoneSustainDepth(uint32_t channels, float depth) noexcept;
  void holdByPedal(int channel, int note, float lift) noexcept;

  /// How far down a sustain pedal sending this CC 64 value is. Nought up to
  /// kPedalUpTo and one from kPedalDownFrom, evenly between. An on/off pedal
  /// sends 0 and 127, which are up and down exactly as before half-pedalling,
  /// and a continuous one has an eighth of its travel at each end to rest a
  /// little off 0 or fall a little short of 127.
  static constexpr int kPedalUpTo = 16;
  static constexpr int kPedalDownFrom = 112;
  static float sustainDepthFor(int value) noexcept {
    return std::clamp((float)(value - kPedalUpTo) /
                          (float)(kPedalDownFrom - kPedalUpTo),
                      0.0f, 1.0f);
  }

  /// How fast a note the pedal holds fades at a depth, as a share of its
  /// release rate. Squared, so the pedal's top half keeps a note long and
  /// the fade only nears the release at the bottom of its travel.
  static float pedalFadeRate(float depth) noexcept {
    const auto up = 1.0f - std::clamp(depth, 0.0f, 1.0f);
    return up * up;
  }

  /// The middle pedal of a piano. Going down, it catches the keys that are down
  /// at that moment, leaving out the ones only the sustain pedal is holding,
  /// and holds those notes once their keys come up, until it comes up
  /// itself. Keys pressed after it went down play as usual.
  ///
  /// When it comes up, a note it was holding passes to the sustain pedal if
  /// that is down. Under MPE the parser keeps the sustain pedal, one for each
  /// zone, so `sustainedChannels` says which channels' zones have theirs down,
  /// one bit per MIDI channel, and releaseHeldBySustain lets go of them later.
  void setSostenutoPedal(bool down, uint32_t sustainedChannels = 0) noexcept;

  /// Lets go of the notes on these channels that the sustain pedal took over
  /// from the sostenuto pedal, as their zone's sustain pedal comes up under
  /// MPE. One bit per MIDI channel.
  void releaseHeldBySustain(uint32_t channels) noexcept;
  bool isSostenutoDown() const noexcept { return sostenutoDown; }

  /// Routes polyphonic aftertouch to whichever voices are holding that note.
  void setPolyPressure(int note, float pressure) noexcept;

  // ---- notes that own a channel each ---------------------------------------
  //
  // For MPE, where every note has its own MIDI channel. The channel is part of
  // the note's identity, so the same key can sound twice on two channels.
  // These sit alongside the ordinary entry points, and each kind finds only the
  // voices it started.

  /// @param channel  1 to 16. 0 is what an ordinary note uses.
  void noteOnPerNote(int channel, int note, float velocity,
                     const SynthParams &p) noexcept;
  void noteOffPerNote(int channel, int note, float lift = 1.0f) noexcept;
  void setNotePressure(int channel, int note, float pressure) noexcept;

  /// Per-note slide, routed like per-note pressure.
  void setNoteSlide(int channel, int note, float slide) noexcept;

  /// Bend belonging to one note, in semitones, on top of the wheel.
  void setNoteBend(int channel, int note, float semitones) noexcept;

  void allNotesOff() noexcept; ///< graceful release (MIDI CC 123)
  void
  allSoundOff() noexcept; ///< immediate silence (MIDI CC 120 / transport stop)

  /// Overwrites both channels with the rendered mix.
  void render(float *left, float *right, int numSamples,
              const SynthParams &p) noexcept;

  int getActiveVoiceCount() const noexcept;

  /// The widest bend and the strongest pressure on any key still down, the
  /// pedal's included, for the Playing bar's meters. Released keys are left
  /// out. The wheel and channel pressure are tracked by the processor.
  struct HeldExpression {
    /// Signed, in semitones, whichever way the widest one goes.
    float bendSemitones = 0.0f;
    float pressure = 0.0f;
  };

  HeldExpression heldExpression() const noexcept;

  /// Where a key that is down is sounding, before any bend or glide, or zero
  /// if no voice is holding it. The only place the adaptive temperament's
  /// choice can be read.
  double frequencyOfNote(int note) const noexcept;

  /// Where a key would sound if it were struck now into silence: the
  /// temperament's pitch for it, or under Adaptive the version its pitch class
  /// was last given. Used for the sympathetic strings of unheld keys.
  double restingFrequency(int note, const SynthParams &) const noexcept;

  /// Which sympathetic strings sound this block, tuned to what, and whose
  /// dampers are up. Public for the tests.
  SympatheticStrings::Plan planStrings(const SynthParams &) const noexcept;

  /// Which side each string should ring back on, after what is driving it.
  /// Every partial sounding is matched against the string modes it could be
  /// feeding, and each string takes the side of what feeds it, weighted by
  /// how much each feeds it and how near it lands. Public for the tests.
  void panStrings(SympatheticStrings::Plan &,
                  const SynthParams &) const noexcept;

  /// How close in cents a partial has to come to a string's mode to count
  /// as feeding it at half weight. Wider than a mode is at a long DECAY, so
  /// the side stays steady under drift and vibrato.
  static constexpr double kPanWidthCents = 5.0;

  /// The string modes a partial is matched against, from the fundamental up.
  static constexpr int kPanModes = 32;

  /// How often the strings' sides are worked out again.
  static constexpr double kPanSeconds = 0.02;

  /// How many octaves of root and fifth the resonator's Fifths mode rings,
  /// from the root's second octave up.
  static constexpr int kFifthsOctaves = 4;

  /// Loudest instance of each partial across the sounding voices, 0..1. The
  /// loudest, so a chord keeps the display in range. A sum would pin it.
  float getPartialLevel(int index0) const noexcept {
    return partialLevels[(size_t)index0].load(std::memory_order_relaxed);
  }

  /// Loudest instance of the noise channel across the sounding voices.
  float getNoiseLevel() const noexcept {
    return noiseLevel.load(std::memory_order_relaxed);
  }

  // ---- what the strip lamps show -------------------------------------------
  //
  // All taken from the voice that produced the meter reading for that
  // partial, which is the loudest one.

  /// Envelope position, signed negative once the key-off stage has taken over.
  float getPartialEnvelope(int index0) const noexcept {
    return partialEnvelopes[(size_t)index0].load(std::memory_order_relaxed);
  }

  /// How far the tremolo has pulled this partial down, 0 to 1.
  float getPartialTremolo(int index0) const noexcept {
    return partialTremolos[(size_t)index0].load(std::memory_order_relaxed);
  }

  /// Pitch displacement in cents, modulation and drift together.
  float getPartialPitch(int index0) const noexcept {
    return partialPitches[(size_t)index0].load(std::memory_order_relaxed);
  }

  /// How far velocity has moved this partial from its fader. See
  /// Voice::getPartialVelocities.
  float getPartialVelocity(int index0) const noexcept {
    return partialVelocities[(size_t)index0].load(std::memory_order_relaxed);
  }

  /// See Voice::getPartialPressures.
  float getPartialPressure(int index0) const noexcept {
    return partialPressures[(size_t)index0].load(std::memory_order_relaxed);
  }

  float getNoiseEnvelope() const noexcept {
    return noiseEnvelope.load(std::memory_order_relaxed);
  }

  float getNoiseTremolo() const noexcept {
    return noiseTremolo.load(std::memory_order_relaxed);
  }

  /// The noise channel's own two.
  float getNoiseVelocity() const noexcept {
    return noiseVelocity.load(std::memory_order_relaxed);
  }

  float getNoisePressure() const noexcept {
    return noisePressure.load(std::memory_order_relaxed);
  }

  /// What the KEYBOARD row leaves of this partial on the key being shown. See
  /// Voice::getPartialKeyboards.
  float getPartialKeyboard(int index0) const noexcept {
    return partialKeyboards[(size_t)index0].load(std::memory_order_relaxed);
  }

  float getNoiseKeyboard() const noexcept {
    return noiseKeyboard.load(std::memory_order_relaxed);
  }

  /// Peak of the finished output per channel, after master gain and the
  /// output stage, so it reports what actually leaves the plugin.
  float getOutputLevelLeft() const noexcept {
    return outputLevelL.load(std::memory_order_relaxed);
  }

  float getOutputLevelRight() const noexcept {
    return outputLevelR.load(std::memory_order_relaxed);
  }

  /// How long the sympathetic strings and the master effects would take to
  /// fall silent under the settings they are holding, so the host can pad an
  /// offline bounce correctly. The strings ring into the effects, so their
  /// tails add.
  float effectsTailSeconds(const SynthParams &p) const noexcept {
    return SympatheticStrings::tailSeconds(p.resonator) +
           std::max({echo.tailSeconds(p.echo), bucket.tailSeconds(p.echo),
                     digital.tailSeconds(p.echo), reverb.tailSeconds(p.reverb),
                     plate.tailSeconds(p.reverb),
                     spring.tailSeconds(p.reverb)});
  }

private:
  /// Is this the voice holding that note on that channel? Channel 0 is an
  /// ordinary keyboard note, so the same comparison keeps the two kinds apart.
  static bool matches(const Voice &v, int channel, int note) noexcept;

  /// Where both kinds of note on and off end up, channel 0 for an ordinary
  /// note.
  void noteOnImpl(int channel, int note, float velocity,
                  const SynthParams &p) noexcept;
  void noteOffImpl(int channel, int note, float lift) noexcept;

  Voice *findFreeVoice() noexcept;
  /// The oldest sounding voice other than `spare`, which is the top line when
  /// there is one, since stealing the melody is always heard. `spare` goes
  /// last.
  Voice *findOldestSounding(int spare = -1) noexcept;

  /// The voice it costs least to take outright, for when the pool is
  /// full and the new note needs a voice at once.
  Voice *findQuietestExpendable() noexcept;
  int countSounding() const noexcept;

  /// The voice pool and the lo-fi converter, which are the same stage.
  ///
  /// Overwrites both channels and publishes the partial meters.
  void renderVoices(float *left, float *right, int numSamples,
                    const SynthParams &p) noexcept;

  /// What one render pass found worth showing, before it is published.
  /// Gathered first because the lo-fi path calls sumVoices several times per
  /// block, and the lamps should show where the block ended.
  struct Activity {
    std::array<float, kNumHarmonics> peaks{};
    std::array<float, kNumHarmonics> envelopes{};
    std::array<float, kNumHarmonics> tremolos{};
    std::array<float, kNumHarmonics> pitches{};
    std::array<float, kNumHarmonics> velocities{};
    std::array<float, kNumHarmonics> pressures{};
    std::array<float, kNumHarmonics> keyboards{};

    /// Whether any voice has reported this partial yet in this pass. A partial
    /// can sound at a peak of zero, so this flag is needed alongside the
    /// peak.
    std::array<bool, kNumHarmonics> claimed{};
    bool noiseClaimed = false;

    /// The age of the note each partial's lamps are showing, so a tie on the
    /// peak, such as a fader at zero, goes to the newest note.
    std::array<uint64_t, kNumHarmonics> ages{};
    uint64_t noiseAge = 0;

    float noisePeak = 0.0f;
    float noiseEnvelope = 0.0f;
    float noiseTremolo = 0.0f;
    float noiseVelocity = 0.0f;
    float noisePressure = 0.0f;
    float noiseKeyboard = 0.0f;
  };

  /// Sums every sounding voice into the buffers and takes the meter peaks.
  void sumVoices(float *left, float *right, int numFrames, const SynthParams &p,
                 Activity &into) noexcept;

  /// One pass of that, over as much as the shared modulators hold at once.
  void sumChunk(float *left, float *right, int numFrames, const SynthParams &p,
                Activity &into, const SharedModulation &shared) noexcept;

  /// The noise under the synthesizer characters' notes (FM, PD, 6581, VCO and
  /// Combo), one source for the whole
  /// instrument and sized from every voice rendered in this chunk at once.
  /// Part of it follows the sum of the notes' powers, and a fixed share
  /// follows only the loudest note, so that share stays the same as keys are
  /// added. See kFmFixedHiss.
  void renderHiss(float *left, float *right, int numFrames,
                  const SynthParams &p,
                  const std::array<bool, kPoolSize> &rendered) noexcept;

  /// Steps the modulators a whole keyboard shares and hands back what it read.
  ///
  /// One value per control block boundary per channel, worked out before any
  /// voice runs, since a shared phase stepped inside each voice's loop would
  /// be stepped once per voice. Either half is left out when its switch is
  /// off. See SharedModulation.
  ///
  /// @param numFrames  at most kModChunk, which is what the table holds.
  SharedModulation advanceSharedModulators(int numFrames,
                                           const SynthParams &p) noexcept;

  /// The song position at the start of the frames about to be rendered, and
  /// whether the host is playing, as setTransport left them. sumVoices moves
  /// the position on as it renders.
  double transportBeats = 0.0;
  bool transportPlaying = false;

  /// Stores what a render pass gathered into the atomics the editor reads.
  void publish(const Activity &) noexcept;

  /// Moves the whole pool to a new render rate, when it differs from the
  /// current one.
  void setRenderRate(double rate) noexcept;

  /// The render rate the settings ask for, clamped to something the host can
  /// actually carry. Equal to the host rate when the setting is off.
  double lofiRenderRate(const SynthParams &p) const noexcept;

  std::array<Voice, kPoolSize> voices{};
  std::array<bool, kPoolSize> heldBySustain{};

  /// Caught by the sostenuto pedal when it went down, and of those, the ones
  /// whose keys have since come up, so only the pedal is holding them.
  std::array<bool, kPoolSize> caughtBySostenuto{};
  std::array<bool, kPoolSize> heldBySostenuto{};

  /// Held by either pedal, with its key up. For a glide or the top line, such
  /// a note counts as a key that is up.
  bool heldByPedal(size_t i) const noexcept {
    return heldBySustain[i] || heldBySostenuto[i];
  }

  /// Forgets what the pedals hold on one voice, as it is taken for a new note.
  void clearPedals(size_t i) noexcept {
    heldBySustain[i] = false;
    caughtBySostenuto[i] = false;
    heldBySostenuto[i] = false;
  }

  // ---- the top line ---------------------------------------------------------
  //
  // When each voice's key went down, on the engine's own sample clock, and
  // whether another key went down within kChordWindowSeconds of it either
  // side, marked from both ends as presses arrive.
  std::array<uint64_t, kPoolSize> pressedAt{};
  std::array<bool, kPoolSize> pressedWithOthers{};

  /// Whether a key above has taken this voice's phrase on, and which voice
  /// this one took its phrase from. A note that handed on fades when its key
  /// comes up, and so does the upper note of a trill lifted back onto the key
  /// below.
  std::array<bool, kPoolSize> handedOff{};
  std::array<int, kPoolSize> takenFrom{};

  /// Samples rendered since prepare, which is what a press is timed against.
  uint64_t clock = 0;

  /// Lets a voice go when its key comes up: a short fade for a note that
  /// handed its phrase on, or for the upper note of a trill whose lower key is
  /// still down, and its own release otherwise.
  void letGo(size_t index, float lift) noexcept;

  bool topLine() const noexcept { return legato && polyphony > 1; }
  void forgetLine() noexcept;

  /// The lift each of those was released at, kept until the pedal comes up.
  std::array<float, kPoolSize> heldLift{};

  /// How much of a block the reduced-rate path takes at a time. Fixed, so the
  /// scratch is a member and the audio thread stays allocation free.
  static constexpr int kLofiChunk = 512;

  /// Where the pool is rendered when the converter is running, before the
  /// result is stretched back out to the host rate.
  std::array<float, kLofiChunk> lofiScratchL{};
  std::array<float, kLofiChunk> lofiScratchR{};

  /// How much of a block the shared modulators are worked out at a time.
  /// Fixed so the table is a member and the audio thread stays allocation free,
  /// and large enough that a usual host buffer takes one pass.
  static constexpr int kModChunk = 2048;
  static constexpr int kModBoundaries = kModChunk / Voice::kControlBlock + 1;
  static_assert(Voice::kMaxPowerBlocks >= kModBoundaries,
                "a voice keeps a power for every block of the longest chunk");

  /// One channel's worth after another, the noise channel last, which is why
  /// there are 33 of them.
  std::array<float, (kNumHarmonics + 1) * kModBoundaries> sharedPitch{};
  std::array<float, (kNumHarmonics + 1) * kModBoundaries> sharedAmp{};

  /// The modulators themselves, one per channel, so they carry on between
  /// notes and across silence.
  std::array<Lfo, kNumHarmonics + 1> pitchModulators{};
  std::array<Lfo, kNumHarmonics + 1> ampModulators{};

  /// One stream for the shared modulators. Only the random shapes draw from
  /// it.
  static constexpr std::uint32_t kSharedSeed = 0x51ed270fu;
  Xorshift sharedRandom{kSharedSeed};

  /// Where the tonewheel organ's motor is in its turn. One for the whole
  /// instrument, because one motor drives every wheel. See SharedModulation.
  double motorTurns = 0.0;

  /// The synthesizers' noise: its own stream, the gain each band reached at
  /// the end of the last block, the low band's two filter stages, and the
  /// pole that rounds off the motor pedal's top band.
  static constexpr std::uint32_t kHissSeed = 0x7f4a7c15u;
  Xorshift hissRandom{kHissSeed};
  float hissLowGain = 0.0f;
  float hissHighGain = 0.0f;
  float hissFirst = 0.0f;
  float hissLowState = 0.0f;
  float hissTopState = 0.0f;

  /// Where the reduced rate has got to between host samples, carried across
  /// blocks so the hold pattern runs on across buffers.
  double resamplePhase = 1.0;
  float heldL = 0.0f, heldR = 0.0f;

  /// What the pool is currently rendering at, which is the host rate unless
  /// the lo-fi setting says otherwise.
  double renderRate = 44100.0;

  double sampleRate = 44100.0;
  int polyphony = 8;
  bool legato = false;

  /// A key that is down in legato, with its channel and the latest bend,
  /// pressure and slide its finger sent. Under MPE each finger has its own
  /// channel, and a note that falls back to a key still held takes that
  /// finger's channel and expression with it.
  struct HeldKey {
    int channel = 0;
    int note = 0;
    float bend = 0.0f;
    float pressure = 0.0f;

    /// The first and the latest slide, so the voice can work out the same
    /// displacement the key had. See Voice::setSlide.
    float firstSlide = 0.0f;
    float slide = 0.0f;
    bool slid = false;
  };

  /// The keys that are down in legato, oldest first, so releasing the one
  /// sounding can fall back to whichever is still held. A fixed array so the
  /// audio thread stays allocation free.
  std::array<HeldKey, 128> legatoHeld{};
  int legatoDepth = 0;

  /// The tuning the phrase started under, since a note-off carries only the
  /// note and its lift.
  Temperament legatoTemperament = Temperament::Equal;
  int legatoRoot = 0;
  ScaleTable legatoScale;
  KeyTable legatoKeys;
  double legatoReferenceHz = 440.0;

  /// Where a key is tuned. An MTS-ESP master's table, when active, decides it.
  /// Otherwise a fixed temperament is a table, and Adaptive settles it with
  /// the held chord. See settleAdaptive.
  ///
  /// @param self  the voice this key is going to, left out of what it is tuned
  ///              against, since it may still be sounding its old note.
  double frequencyFor(int note, Temperament temperament, int root,
                      double referenceHz, const ScaleTable &scale,
                      const KeyTable &keys, const Voice *self) noexcept;

  /// Which of its five versions each pitch class took last, -2 to 2 commas
  /// from its place in just major on the root. A key with nothing to tune
  /// against takes this, which stops a progression drifting a comma at
  /// a time. Cleared on reset.
  std::array<int, 12> adaptiveVersion{};

  /// Settles every held key, and the one going down if there is one, on the
  /// version that keeps the held chord as pure as it can be, moving as few of
  /// them as it has to.
  ///
  /// With the schisma tempered out every pure interval is a fixed number of
  /// steps on one chain of fifths, a fifth one up and a major third eight
  /// down, so keeping a pair pure fixes how many commas apart their versions
  /// are. The chord is then a set of fixed differences, solved by taking the
  /// strongest intervals first, octaves, then fifths and fourths, then thirds
  /// and sixths, and keeping each one that agrees with those already taken.
  /// What is left free is where each connected group sits, chosen to move the
  /// fewest held keys, then to agree with what is still ringing, then to keep
  /// to where each pitch class was last.
  ///
  /// Run on every key that goes down and every one that comes up. A held key
  /// that is wrong under the new chord slides to its new version over
  /// adaptiveRetune, or at once if it went down within the chord window.
  ///
  /// @param note  the key going down, or -1 when one has come up.
  /// @param self  that key's voice, left out of what is already held.
  /// @return the frequency for the key going down, or zero for none.
  double settleAdaptive(int note, int root, double referenceHz,
                        const Voice *self) noexcept;

  /// What the last settle came to, for the Tuning bar.
  TripleBuffer<AdaptiveSnapshot> adaptiveSnapshots;
  static_assert(AdaptiveSnapshot::kMaxNotes >= kPoolSize + 1,
                "room for every voice and the key going down");

  /// The tuning the held chord was last settled under and how fast it moves,
  /// kept for a key coming up, which carries only the note and its lift.
  bool adaptiveOn = false;
  double adaptiveRetune = 0.03;
  bool harmonicSevenths = true;
  bool adaptiveHome = false;

  /// Drops a key from the stack, if it is there.
  void legatoRelease(int channel, int note) noexcept;

  /// The held key on this channel and note, or nullptr.
  HeldKey *legatoKey(int channel, int note) noexcept;

  /// The glide settings as of the last render or note, for a legato phrase
  /// falling back to a held key, which happens on a note-off carrying only the
  /// note and its lift.
  GlideSettings glide;

  /// The last note started, for a glide whose voice has already finished and
  /// left only where it was to start from. Zero before the first note.
  double lastNoteFrequency = 0.0;
  uint64_t ageCounter = 0;
  bool sustainDown = false;
  bool sostenutoDown = false;

  /// Samples since the strings' sides were last worked out, and what they
  /// came to, handed on until the next time. See kPanSeconds.
  int panClock = 1 << 30;
  std::array<float, SympatheticStrings::kStrings> lastPan{};
  std::array<bool, SympatheticStrings::kStrings> lastDriven{};

  /// The chord the resonator's Chord mode holds: which voices' keys belong to
  /// it, and for each string in it, where its key last sounded, nought until
  /// a block has seen it. Kept in every mode, so switching to Chord rings the
  /// last chord played. See rememberChord.
  std::array<bool, kPoolSize> inChord{};
  std::array<bool, SympatheticStrings::kStrings> chordStrings{};
  std::array<double, SympatheticStrings::kStrings> chordHz{};

  /// Whether a key going down now joins the chord, and if it starts a new
  /// one, puts the keys struck with it in. Called before a voice is chosen.
  bool joinChord() noexcept;

  /// Puts a voice's key in the chord.
  void addToChord(size_t voice, int note) noexcept;

  /// Follows the chord's held keys where Adaptive moves them. Once a block.
  void followChord() noexcept;

  /// Forgets the chord.
  void forgetChord() noexcept {
    inChord.fill(false);
    chordStrings.fill(false);
    chordHz.fill(0.0);
  }

  /// How far down the sustain pedal is for each MIDI channel's notes: nought
  /// for an ordinary keyboard's, on channel 0, and one to
  /// sixteen for MPE notes, set from their zone's pedal.
  std::array<float, 17> sustainDepth{};
  float depthFor(const Voice &v) const noexcept {
    return sustainDepth[(size_t)std::clamp(v.getChannel(), 0, 16)];
  }

  std::array<std::atomic<float>, kNumHarmonics> partialLevels{};
  std::array<std::atomic<float>, kNumHarmonics> partialEnvelopes{};
  std::array<std::atomic<float>, kNumHarmonics> partialTremolos{};
  std::array<std::atomic<float>, kNumHarmonics> partialPitches{};
  std::array<std::atomic<float>, kNumHarmonics> partialVelocities{};
  std::array<std::atomic<float>, kNumHarmonics> partialPressures{};
  std::array<std::atomic<float>, kNumHarmonics> partialKeyboards{};
  std::atomic<float> noiseLevel{0.0f};
  std::atomic<float> noiseEnvelope{0.0f};
  std::atomic<float> noiseTremolo{0.0f};
  std::atomic<float> noiseVelocity{0.0f};
  std::atomic<float> noiseKeyboard{0.0f};
  std::atomic<float> noisePressure{0.0f};
  std::atomic<float> outputLevelL{0.0f};
  std::atomic<float> outputLevelR{0.0f};

  float smoothedMasterGain = -1.0f;

  // The master effects. They sit after the voices and before the master fader,
  // so moving the fader keeps the wet to dry balance.
  //
  // Wobble is first, so the echo repeats what the wobble did.
  Wobble wobble;
  BusDrive busDrive;

  /// What the mix runs into on its way out. See OutputStage.
  dm::OutputStage outputStage;
  TapeEcho echo;
  BucketEcho bucket;
  DigitalEcho digital;
  PlateReverb plate;
  SpringReverb spring;

  /// The resonator's strings, between the summed channels and the bus drive.
  SympatheticStrings sympathetic;
  Reverb reverb;
};

} // namespace ovt
