// Renders every clip the project pages play, from the shipped presets through
// the plugin itself: the tuning pairs and sweeps first, then one clip per
// factory preset on a gesture they all share. Mono wherever a patch sits
// in the centre. Ogg first and FLAC behind it, the pair JUCE can write that
// covers every browser.
//
//   cmake --build build --target overtonium_render_docs_audio
//   ./build/overtonium_render_docs_audio_artefacts/
//       overtonium_render_docs_audio docs/audio
//
// CONTRIBUTING.md has the rest.

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <juce_audio_formats/juce_audio_formats.h>
#include <vector>

#include "PluginProcessor.h"
#include "Presets.h"

namespace {
constexpr double kRate = 44100.0;
constexpr int kBlock = 512;

/// An unknown preset name stops the render. Carrying on would write whatever
/// patch was loaded before under that name.
int indexOf(const juce::String &name) {
  const auto at = ovt::presets::names().indexOf(name);

  if (at < 0) {
    std::printf("no preset called %s\n", name.toRawUTF8());
    std::exit(1);
  }

  return at;
}

/// A preset's name as the file it is written to and the page links it by:
/// lowercased, spaces to hyphens, and only letters, digits and hyphens kept,
/// so "2-bit Fuzz Organ" becomes "2-bit-fuzz-organ".
/// The presets page spells them the same way.
juce::String slugOf(const juce::String &name) {
  juce::String out;

  for (auto c : name.toLowerCase())
    if (juce::CharacterFunctions::isLetterOrDigit(c) || c == '-')
      out += juce::String::charToString(c);
    else if (c == ' ' && !out.endsWith("-"))
      // One hyphen per gap, so a dropped character between two spaces, as in
      // Rise & Fall, leaves a single one.
      out += "-";

  return out;
}

/// What to do to the controls as a clip runs, called once per block with how
/// far through the held section it is, 0 to 1. Empty for a clip that holds
/// still.
using Move = std::function<void(OvertoniumProcessor &, double)>;

void setPlain(OvertoniumProcessor &p, const juce::String &id, float plain) {
  if (auto *param = p.apvts.getParameter(id))
    param->setValueNotifyingHost(param->convertTo0to1(plain));
}

/// Loads the preset into a freshly prepared processor and sets the controls
/// where the clip starts them.
void prepare(OvertoniumProcessor &p, const juce::String &preset,
             const Move &move) {
  ovt::presets::apply(p.apvts, indexOf(preset));

  p.setRateAndBufferSizeDetails(kRate, kBlock);
  p.prepareToPlay(kRate, kBlock);
  p.reset();

  if (move)
    move(p, 0.0);
}

/// A short fade at each end so every file begins and ends on a ramp, and one
/// channel when both carry the same samples, which is every patch here.
juce::AudioBuffer<float> finish(juce::AudioBuffer<float> &out) {
  const int fade = (int)(0.03 * kRate);
  out.applyGainRamp(out.getNumSamples() - fade, fade, 1.0f, 0.0f);
  out.applyGainRamp(0, (int)(0.005 * kRate), 0.0f, 1.0f);

  for (int n = 0; n < out.getNumSamples(); ++n)
    if (!juce::exactlyEqual(out.getSample(0, n), out.getSample(1, n)))
      return out;

  juce::AudioBuffer<float> mono(1, out.getNumSamples());
  mono.copyFrom(0, 0, out, 0, 0, out.getNumSamples());

  return mono;
}

/// Notes held together, then let go.
juce::AudioBuffer<float> render(OvertoniumProcessor &p,
                                const juce::String &preset,
                                const std::vector<int> &notes,
                                double heldSeconds, double tailSeconds,
                                const Move &move = {}) {
  prepare(p, preset, move);

  const int held = (int)(heldSeconds * kRate);
  const int tail = (int)(tailSeconds * kRate);

  juce::AudioBuffer<float> out(2, held + tail);
  out.clear();

  juce::AudioBuffer<float> chunk(2, kBlock);
  juce::MidiBuffer midi;

  for (auto note : notes)
    midi.addEvent(juce::MidiMessage::noteOn(1, note, 0.85f), 0);

  int done = 0;
  bool releasedYet = false;

  while (done < out.getNumSamples()) {
    const int n = juce::jmin(kBlock, out.getNumSamples() - done);

    if (!releasedYet && done >= held) {
      for (auto note : notes)
        midi.addEvent(juce::MidiMessage::noteOff(1, note), 0);

      releasedYet = true;
    }

    if (move && !releasedYet)
      move(p, juce::jlimit(0.0, 1.0, (double)done / (double)held));

    chunk.setSize(2, n, false, false, true);
    chunk.clear();
    p.processBlock(chunk, midi);
    midi.clear();

    for (int c = 0; c < 2; ++c)
      out.copyFrom(c, done, chunk, c, 0, n);

    done += n;
  }

  return finish(out);
}

/// One note in a run: which, when it goes down, how long it is held, and how
/// hard it is struck.
struct Step {
  int note;
  double at;
  double hold;
  float velocity = 0.85f;
};

/// A run of notes one after another, for the things that only show up as you
/// play across the keyboard.
juce::AudioBuffer<float> renderRun(OvertoniumProcessor &p,
                                   const juce::String &preset,
                                   const std::vector<Step> &steps,
                                   double totalSeconds, const Move &move = {}) {
  prepare(p, preset, move);

  juce::AudioBuffer<float> out(2, (int)(totalSeconds * kRate));
  out.clear();

  juce::AudioBuffer<float> chunk(2, kBlock);

  int done = 0;

  while (done < out.getNumSamples()) {
    const int n = juce::jmin(kBlock, out.getNumSamples() - done);

    // Whatever falls inside this block, placed at the exact sample it belongs
    // on within the block.
    juce::MidiBuffer midi;

    for (const auto &step : steps) {
      const auto on = (int)(step.at * kRate);
      const auto off = (int)((step.at + step.hold) * kRate);

      if (on >= done && on < done + n)
        midi.addEvent(juce::MidiMessage::noteOn(1, step.note, step.velocity),
                      on - done);

      if (off >= done && off < done + n)
        midi.addEvent(juce::MidiMessage::noteOff(1, step.note), off - done);
    }

    if (move)
      move(p,
           juce::jlimit(0.0, 1.0, (double)done / (double)out.getNumSamples()));

    chunk.setSize(2, n, false, false, true);
    chunk.clear();
    p.processBlock(chunk, midi);

    for (int c = 0; c < 2; ++c)
      out.copyFrom(c, done, chunk, c, 0, n);

    done += n;
  }

  return finish(out);
}

bool write(const juce::AudioBuffer<float> &buffer, const juce::File &file,
           juce::AudioFormat &format, int quality) {
  file.deleteFile();

  std::unique_ptr<juce::OutputStream> stream(file.createOutputStream());
  if (stream == nullptr)
    return false;

  const auto options = juce::AudioFormatWriterOptions()
                           .withSampleRate(kRate)
                           .withNumChannels(buffer.getNumChannels())
                           .withBitsPerSample(16)
                           .withQualityOptionIndex(quality);

  const auto writer = format.createWriterFor(stream, options);

  if (writer == nullptr)
    return false;

  return writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
}
} // namespace

int main(int argc, char **argv) {
  juce::ScopedJuceInitialiser_GUI init;

  const juce::File dir{juce::String(argc > 1 ? argv[1] : ".")};

  // Made when missing, so a fresh folder can be named. A file that fails to
  // write fails the run, so every file in the folder comes from this run.
  if (!dir.createDirectory()) {
    std::printf("cannot create %s\n", dir.getFullPathName().toRawUTF8());
    return 1;
  }

  int failed = 0;

  juce::OggVorbisAudioFormat ogg;
  juce::FlacAudioFormat flac;

  const auto save = [&](const juce::String &slug,
                        const juce::AudioBuffer<float> &buffer) {
    const auto peak = buffer.getMagnitude(0, 0, buffer.getNumSamples());

    double sum = 0.0;
    for (int n = 0; n < buffer.getNumSamples(); ++n)
      sum += (double)buffer.getSample(0, n) * buffer.getSample(0, n);

    const auto rms = std::sqrt(sum / (double)buffer.getNumSamples());

    std::printf("  %-22s %d ch  peak %.3f  rms %6.1f dBFS  %5.1f s\n",
                slug.toRawUTF8(), buffer.getNumChannels(), peak,
                20.0 * std::log10(juce::jmax(1.0e-9, rms)),
                buffer.getNumSamples() / kRate);

    if (!write(buffer, dir.getChildFile(slug + ".ogg"), ogg, 5)) {
      std::printf("    ogg FAILED\n");
      ++failed;
    }

    // The fallback is lossless, since it is the file the page links to for
    // a browser where both sources fail to play. Level 8 is the slowest encoder
    // setting, and the extra time is small for files rendered once.
    if (!write(buffer, dir.getChildFile(slug + ".flac"), flac, 8)) {
      std::printf("    flac FAILED\n");
      ++failed;
    }
  };

  // ---- TUNE, at each end and then across the whole of it --------------------
  for (const auto *name : {"Just Saw", "Equal Saw"}) {
    OvertoniumProcessor p;
    save(juce::String(name).toLowerCase().replace(" ", "-"),
         render(p, name, {48}, 3.2, 0.6));
  }

  // The middle of the sweep, which is what the page claims: that it sweeps
  // smoothly from one tuning to the other. Equal first and just last.
  {
    OvertoniumProcessor p;
    save("tune-sweep",
         render(p, "Just Saw", {48}, 7.0, 0.6, [](auto &proc, double t) {
           for (int i = 0; i < ovt::kNumHarmonics; ++i)
             setPlain(proc, ovt::params::oscParamId(ovt::params::tuneSuffix, i),
                      (float)t);
         }));
  }

  // ---- STRETCH, from a harmonic series out past a piano ---------------------
  //
  // Through +150, which the page calls a real piano, and on to where the
  // partials stop agreeing on a fundamental at all.
  {
    OvertoniumProcessor p;
    save("stretch-sweep",
         render(p, "Just Saw", {48}, 7.0, 0.6, [](auto &proc, double t) {
           setPlain(proc, ovt::params::stretchId, (float)(t * 500.0));
         }));
  }

  // ---- a keyboard temperament, on one chord --------------------------------
  //
  // C major on a temperament built on C, so this is the home key a well
  // temperament is meant to flatter. A remote key would sound rougher.
  for (const auto temperament :
       {ovt::Temperament::Equal, ovt::Temperament::Werckmeister3}) {
    OvertoniumProcessor p;
    const auto slug = temperament == ovt::Temperament::Equal
                          ? "chord-equal"
                          : "chord-werckmeister";

    save(slug, render(p, "Just Saw", {48, 52, 55}, 4.0, 0.6,
                      [temperament](auto &proc, double) {
                        setPlain(proc, ovt::params::temperamentId,
                                 (float)(int)temperament);
                        setPlain(proc, ovt::params::tuningRootId, 0.0f);
                      }));
  }

  // ---- TRACK, heard by playing up the keyboard -----------------------------
  //
  // The rolloff sits at a fixed 1 kHz while the partials climb through it, so
  // it shows across a run: a bass note keeps nearly all of its series and a
  // treble note has walked most of its into the rolloff.
  {
    const std::vector<Step> run{{36, 0.0, 1.0},
                                {48, 1.2, 1.0},
                                {60, 2.4, 1.0},
                                {72, 3.6, 1.0},
                                {84, 4.8, 1.4}};

    for (const auto track : {0.0f, 6.0f}) {
      OvertoniumProcessor p;
      save(track > 0.0f ? "track-on" : "track-off",
           renderRun(p, "Just Saw", run, 6.6, [track](auto &proc, double) {
             setPlain(proc, ovt::params::trackId, track);
           }));
    }
  }

  // ---- one clip per factory preset ------------------------------------------
  //
  // The same gesture on every one of them, so the clips can be compared: a
  // spread C major arriving a note at a time, held together, then let go with
  // room for whatever rings on. Levels are left where the presets put them, so
  // the quiet patches sound quiet.
  {
    const std::vector<Step> chord{
        {48, 0.00, 3.0}, {55, 0.30, 2.7}, {60, 0.60, 2.4}, {64, 0.90, 2.1}};

    for (const auto &name : ovt::presets::names()) {
      OvertoniumProcessor p;
      save("preset-" + slugOf(name), renderRun(p, name, chord, 4.4));
    }
  }

  // ---- glide, the series arriving a partial at a time ----------------------
  //
  // The Glide preset, whose times rise from zero on the fundamental to two
  // and a half seconds on the thirty-second, against the same phrase with every
  // time at zero. Up a fifth, up a fourth and down the octave, held long enough
  // to hear the upper partials still on their way after the pitch has landed.
  {
    const std::vector<Step> phrase{
        {48, 0.0, 2.0}, {55, 2.2, 2.0}, {60, 4.4, 2.0}, {48, 6.6, 2.0}};

    for (const auto glide : {false, true}) {
      OvertoniumProcessor p;
      save(glide ? "glide-on" : "glide-off",
           renderRun(p, "Glide", phrase, 9.4, [glide](auto &proc, double t) {
             if (glide || t > 0.0)
               return;

             for (int i = 0; i < ovt::kNumHarmonics; ++i)
               setPlain(proc,
                        ovt::params::oscParamId(ovt::params::glideSuffix, i),
                        0.0f);
           }));
    }
  }

  // ---- legato, a melody over chords ----------------------------------------
  //
  // A line held from note to note over a chord struck once a bar, on Synth
  // Ensemble played softly, where STRIKE stretches the attack to about half a
  // second. With Legato off the line swells in on every note. With it on and
  // eight voices the line carries on at its level while the chords swell in
  // underneath.
  //
  // Two notes of the line to a bar: one landing with the chord as its highest
  // key, and one over the chord still held, the two ways the top line reads a
  // key as the melody. See SynthEngine::noteOnImpl.
  {
    constexpr float kSoft = 0.3f;
    constexpr double kBar = 1.2;
    constexpr double kOverlap = 0.05;

    std::vector<Step> phrase;
    const int line[][2] = {{76, 77}, {74, 76}, {72, 74}, {71, 72}};
    const std::vector<std::vector<int>> chords{
        {48, 55, 64}, {47, 55, 62}, {45, 52, 60}, {47, 55, 62}, {48, 55, 64}};

    for (int bar = 0; bar < 5; ++bar) {
      const double at = bar * kBar;
      const bool last = bar == 4;

      if (last)
        phrase.push_back({76, at, 1.6, kSoft});
      else
        for (int half = 0; half < 2; ++half)
          phrase.push_back({line[bar][half], at + half * kBar / 2.0,
                            kBar / 2.0 + kOverlap, kSoft});

      for (const auto note : chords[(size_t)bar])
        phrase.push_back({note, at, last ? 1.6 : kBar - 0.2, kSoft});
    }

    for (const auto legato : {false, true}) {
      OvertoniumProcessor p;
      save(legato ? "legato-on" : "legato-off",
           renderRun(
               p, "Synth Ensemble", phrase, 7.4, [legato](auto &proc, double) {
                 setPlain(proc, ovt::params::legatoId, legato ? 1.0f : 0.0f);
               }));
    }
  }

  // ---- DRIFT, a texture that keeps moving ----------------------------------
  //
  // A held chord, which is where the page says it shows: every partial walks
  // its own way, so the stack keeps moving.
  for (const auto drift : {0.0f, 18.0f}) {
    OvertoniumProcessor p;
    save(drift > 0.0f ? "drift-on" : "drift-off",
         render(p, "Just Saw", {48, 55, 60}, 5.0, 0.6,
                [drift](auto &proc, double) {
                  for (int i = 0; i < ovt::kNumHarmonics; ++i)
                    setPlain(
                        proc,
                        ovt::params::oscParamId(ovt::params::driftSuffix, i),
                        drift);
                }));
  }

  if (failed > 0) {
    std::printf("%d files could not be written\n", failed);
    return 1;
  }

  return 0;
}
