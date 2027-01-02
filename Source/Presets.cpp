#include "Presets.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <iterator>
#include <map>
#include <vector>

#include "PluginParameters.h"
#include "dsp/Harmonics.h"

namespace ovt::presets {

namespace {

using APVTS = juce::AudioProcessorValueTreeState;

struct Applier {
  APVTS &apvts;

  /// What the patch asks for, collected first so a parameter set twice (by
  /// the neutral base and then the preset) reaches the host once.
  mutable std::map<juce::String, float> pending{};

  void set(const juce::String &id, float plainValue) const {
    pending[id] = plainValue;
  }

  /// Sends only the values that actually differ, once each, so a host hears
  /// only of real changes.
  void flush() const {
    for (const auto &wanted : pending) {
      auto *p = apvts.getParameter(wanted.first);

      if (p == nullptr)
        continue;

      const auto target = p->convertTo0to1(wanted.second);

      // Normalised, so one tolerance suits every range and is far below the
      // smallest step of a choice parameter.
      if (std::abs(p->getValue() - target) <= 1.0e-6f)
        continue;

      p->setValueNotifyingHost(target);
    }

    pending.clear();
  }

  void osc(const char *suffix, int index0, float plainValue) const {
    set(params::oscParamId(suffix, index0), plainValue);
  }

  /// Applies fn(harmonicNumber) to every strip.
  template <typename Fn> void allOsc(const char *suffix, Fn &&fn) const {
    for (int i = 0; i < kNumHarmonics; ++i)
      osc(suffix, i, (float)fn(i + 1));
  }

  /// One value per strip, in order, for a row that was dialled by hand rather
  /// than derived from a formula.
  void oscTable(const char *suffix, std::initializer_list<float> values) const {
    int i = 0;

    for (auto v : values) {
      if (i >= kNumHarmonics)
        break;

      osc(suffix, i++, v);
    }
  }

  /// The state every factory preset starts from. See presets::neutralBase.
  void neutralBase() const {
    allOsc(params::tuneSuffix, [](int) { return 1.0; });
    allOsc(params::glideSuffix, [](int) { return 0.0; });
    allOsc(params::pmRateSuffix, [](int) { return 4.0; });
    allOsc(params::pmShapeSuffix, [](int) { return 0.0; });
    allOsc(params::pmDepthSuffix, [](int) { return 0.0; });
    allOsc(params::driftSuffix, [](int) { return 0.0; });
    allOsc(params::strikeSuffix, [](int) { return 0.0; });
    allOsc(params::delaySuffix, [](int) { return 0.0; });
    allOsc(params::attackSuffix, [](int) { return 0.005; });
    allOsc(params::decaySuffix, [](int) { return 0.6; });
    allOsc(params::sustainSuffix, [](int) { return 1.0; });
    allOsc(params::swellSuffix, [](int) { return 0.005; });
    allOsc(params::offLevelSuffix, [](int) { return 0.0; });
    allOsc(params::releaseSuffix, [](int) { return 0.4; });
    allOsc(params::amRateSuffix, [](int) { return 4.0; });
    allOsc(params::amShapeSuffix, [](int) { return 0.0; });
    allOsc(params::amDepthSuffix, [](int) { return 0.0; });
    allOsc(params::velSuffix, [](int) { return 0.5; });
    allOsc(params::atSuffix, [](int) { return 0.0; });
    allOsc(params::keySuffix, [](int) { return 0.0; });
    allOsc(params::muteSuffix, [](int) { return 0.0; });
    allOsc(params::soloSuffix, [](int) { return 0.0; });
    allOsc(params::volumeSuffix, [](int) { return 0.0; });

    allOsc(params::panSuffix, [](int) { return 0.0; });
    allOsc(params::syncSuffix, [](int) { return 0.0; });

    // Noise is off unless a preset asks for it.
    set(params::noiseParamId(params::volumeSuffix), 0.0f);
    set(params::noiseParamId(params::colourSuffix), 0.5f);
    set(params::noiseParamId(params::strikeSuffix), 0.0f);
    set(params::noiseParamId(params::delaySuffix), 0.0f);
    set(params::noiseParamId(params::attackSuffix), 0.005f);
    set(params::noiseParamId(params::decaySuffix), 0.6f);
    set(params::noiseParamId(params::sustainSuffix), 1.0f);
    set(params::noiseParamId(params::swellSuffix), 0.005f);
    set(params::noiseParamId(params::offLevelSuffix), 0.0f);
    set(params::noiseParamId(params::releaseSuffix), 0.4f);
    set(params::noiseParamId(params::amRateSuffix), 4.0f);
    set(params::noiseParamId(params::amShapeSuffix), 0.0f);
    set(params::noiseParamId(params::amDepthSuffix), 0.0f);
    set(params::noiseParamId(params::velSuffix), 0.5f);
    set(params::noiseParamId(params::atSuffix), 0.0f);
    set(params::noiseParamId(params::keySuffix), 0.0f);
    set(params::noiseParamId(params::muteSuffix), 0.0f);
    set(params::noiseParamId(params::soloSuffix), 0.0f);
    set(params::noiseParamId(params::panSuffix), 0.0f);
    set(params::noiseParamId(params::stringSuffix), 0.0f);
    set(params::noiseParamId(params::stringDecaySuffix),
        params::kStringDecayDefault);
    set(params::noiseParamId(params::stringDampSuffix), 0.4f);
    set(params::noiseParamId(params::stringPointSuffix), 0.25f);
    set(params::noiseParamId(params::glideSuffix), 0.0f);

    // Every factory preset is voiced on the dB velocity curve.
    set(params::velocityCurveId, (float)VelocityCurve::Decibels);

    // Everything global that belongs to the sound. Session parameters belong to
    // the setup and stay out of this, see kSessionParamIds.
    set(params::stretchId, 0.0f);
    set(params::trackId, 0.0f);

    // The oscillator character. A patch that leaves it unset gets the plain
    // sine.
    set(params::characterId, (float)(int)Character::Pure);

    // Each modulator runs per note unless a patch shares it.
    set(params::pmInPhaseId, 0.0f);
    set(params::amInPhaseId, 0.0f);

    // The rates and the echo time are in hertz and seconds unless a patch
    // follows the tempo.
    set(params::pmTempoId, 0.0f);
    set(params::amTempoId, 0.0f);
    set(params::echoTempoId, 0.0f);

    set(params::glideTriggerId, (float)(int)GlideTrigger::Always);
    set(params::glideModeId, (float)(int)GlideMode::Rate);
    set(params::syncGlideId, 0.0f);

    set(params::wobbleId, 0.0f);
    set(params::lofiRateId, 0.0f);
    set(params::lofiBitsId, 0.0f);

    // The output stage and the master level driving it, part of the sound.
    // -12 dB is the panel default.
    set(params::masterGainId, -12.0f);
    set(params::safetyClipId, 1.0f);
    set(params::clipTypeId, (float)(int)dm::ClipType::Soft);

    // Every macro at rest, pointing at None.
    for (int m = 0; m < params::kNumMacros; ++m) {
      set(params::macroAmountId(m), 0.0f);
      set(params::macroRowId(m), 0.0f);
      set(params::macroScopeId(m), 0.0f);
      set(params::macroCurveId(m), 0.0f);
      set(params::macroAnchorId(m), 1.0f);

      // Each one a different colour, matching the default.
      set(params::macroColourId(m),
          (float)(1 + m % (params::kNumMacroColours - 1)));
    }

    // The master effects are off unless a preset switches them on, and their
    // settings go back to the panel defaults either way.
    set(params::echoOnId, 0.0f);

    // The echo machine, set even when the echo is off so every setting comes
    // from the preset and the session's are replaced. Tape by default.
    set(params::echoTypeId, (float)(int)EchoType::Tape);
    set(params::reverbTypeId, (float)(int)ReverbType::Room);
    set(params::echoMixId, 0.25f);
    set(params::echoTimeId, 0.35f);
    set(params::echoFeedbackId, 0.35f);
    set(params::echoAgeId, 0.35f);

    set(params::reverbOnId, 0.0f);
    set(params::reverbMixId, 0.25f);
    set(params::reverbDecayId, 2.0f);
    set(params::reverbDampId, 0.5f);
    set(params::reverbPreDelayId, 0.0f);

    // The resonator off until a preset asks for it, settings back to defaults.
    set(params::resonatorModeId, (float)(int)ResonatorMode::Off);
    set(params::resonatorMixId, 0.5f);
    set(params::resonatorDecayId, params::kResonatorDecayDefault);
    set(params::resonatorDampId, 0.4f);
  }

  /// A stereo spread written out as pan positions: mirrored pairs from the
  /// centre (1 and 2) to the edges (31 and 32), sides alternating per pair.
  void fanOut(double width) const {
    constexpr int lastPair = kNumHarmonics / 2 - 1;

    for (int i = 0; i < kNumHarmonics; ++i) {
      const int pairIndex = i / 2;
      const bool second = (i % 2) != 0;
      const bool flip = (pairIndex % 2) != 0;

      const auto magnitude =
          std::sqrt((double)pairIndex / (double)lastPair) * width;

      osc(params::panSuffix, i,
          (float)((second != flip ? 1.0 : -1.0) * magnitude));
    }
  }

  /// Switches the reverb on. The machine is named, so the case says what it
  /// sounds like. Room by default.
  void reverb(float mix, float decay, float damping,
              ReverbType type = ReverbType::Room) const {
    set(params::reverbOnId, 1.0f);
    set(params::reverbTypeId, (float)(int)type);
    set(params::reverbMixId, mix);
    set(params::reverbDecayId, decay);
    set(params::reverbDampId, damping);
  }

  /// Which oscillator the partials are, by name. The generator writes the
  /// number, which a test checks is equivalent.
  void character(Character c) const { set(params::characterId, (float)(int)c); }

  /// What the series is made of, before anything is done to it.
  ///
  /// @param stretchCents  how far off harmonic the top partial sits.
  /// @param trackDbPerOctave  how fast the top of it goes as you play up.
  void series(float stretchCents, float trackDbPerOctave) const {
    set(params::stretchId, stretchCents);
    set(params::trackId, trackDbPerOctave);
  }

  /// Switches the echo on. Tape by default.
  void echo(float mix, float time, float feedback, float age,
            EchoType type = EchoType::Tape) const {
    set(params::echoOnId, 1.0f);
    set(params::echoTypeId, (float)(int)type);
    set(params::echoMixId, mix);
    set(params::echoTimeId, time);
    set(params::echoFeedbackId, feedback);
    set(params::echoAgeId, age);
  }
};

// clang-format off
//
// One name per line, since the docs check counts the presets by reading
// this list line by line.
const char *const kNames[] = {
    "1-bit Sync",
    "2-bit Fuzz Organ",
    "2MuchModulation",
    "60s Organ",
    "6581 Pulse",
    "6581 Sawtooth",
    "6581 Triangle",
    "8-bit Choir",
    "Big Saw",
    "Cathedral",
    "Chapel",
    "Coil Piano",
    "Combo Organ",
    "DigiLog",
    "Digital Bass",
    "Dire Dire EP",
    "Distorted Reality",
    "Drawbar Organ",
    "Dream Phase",
    "EP Chimes",
    "Equal Saw",
    "FM KarplusStrong",
    "FM Perc Piano",
    "FM Piano",
    "FM Space Choir",
    "FM String Machine",
    "Glass Armonica",
    "Glide",
    "Glockenspiel",
    "Init",
    "Just Saw",
    "KarplusStrong",
    "Lo-fi",
    "Metallic Piano",
    "Motorium",
    "Music Box",
    "Nylon EP",
    "Odd Harmonics",
    "Omni-84",
    "Pendulum",
    "Rise & Fall",
    "Shimmer",
    "Slow Pad",
    "Soft Trio",
    "Space Cowboy",
    "Space Flute",
    "Space Koto",
    "Sparkle Pad",
    "Stepped",
    "Struck Bell",
    "StyloPoly",
    "SyncMod",
    "Synth Ensemble",
    "Tape Choir",
    "Tape Pluck",
    "Vibraphone",
    "Warmed Up",
    "Wurli",
};
// clang-format on

} // namespace

juce::StringArray names() {
  juce::StringArray a;
  for (auto *n : kNames)
    a.add(n);

  return a;
}

// -----------------------------------------------------------------------------
// User presets
// -----------------------------------------------------------------------------

namespace {
const juce::Identifier kPresetTag{"OVERTONIUM_PRESET"};
const juce::Identifier kParamTag{"PARAM"};
const juce::Identifier kMacroChannelsTag{"MACRO_CHANNELS"};
constexpr const char *kExtension = ".ovtpreset";
} // namespace

juce::File userDirectory() {
  auto dir =
      juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
          .getChildFile("Dehli Musikk")
          .getChildFile("Overtonium")
          .getChildFile("Presets");

  dir.createDirectory();
  return dir;
}

juce::Array<juce::File> userPresets() {
  // Recursive, since a folder in the preset directory is a group in the menu.
  // The search stays out of symlinked folders, so a symlink loop leaves it
  // finite.
  auto found = userDirectory().findChildFiles(juce::File::findFiles, true,
                                              juce::String("*") + kExtension,
                                              juce::File::FollowSymlinks::no);

  // Sorted on the whole path, so the menu order is stable and each folder's
  // presets stay together.
  found.sort();
  return found;
}

juce::String sanitiseName(const juce::String &raw) {
  // Every character some platform refuses in a filename, plus leading and
  // trailing whitespace.
  auto name = raw.removeCharacters("\\/:*?\"<>|").trim();

  return name.substring(0, 64).trim();
}

std::unique_ptr<juce::XmlElement>
capture(APVTS &apvts, const juce::String &name,
        const params::MacroChannels *channels) {
  auto doc = std::make_unique<juce::XmlElement>(kPresetTag);
  doc->setAttribute("name", name);
  doc->setAttribute("version", 1);

  for (auto *p : apvts.processor.getParameters()) {
    auto *ranged = dynamic_cast<juce::RangedAudioParameter *>(p);
    if (ranged == nullptr)
      continue;

    // Session parameters are left out, as for factory presets.
    if (params::isSessionParam(ranged->paramID))
      continue;

    auto *entry = doc->createNewChildElement(kParamTag);
    entry->setAttribute("id", ranged->paramID);

    // Plain values, so saved presets keep their sound when a range widens
    // later.
    entry->setAttribute("value",
                        (double)ranged->convertFrom0to1(ranged->getValue()));
  }

  // The one thing in a preset outside the parameters. Numbered from one, as
  // on the panel and in the parameter ids.
  if (channels != nullptr) {
    for (int m = 0; m < params::kNumMacros; ++m) {
      const auto mask = (*channels)[(size_t)m].load();

      if (mask == 0)
        continue;

      auto *entry = doc->createNewChildElement(kMacroChannelsTag);
      entry->setAttribute("macro", m + 1);
      entry->setAttribute("channels", params::channelListText(mask));
    }
  }

  return doc;
}

int restore(APVTS &apvts, const juce::XmlElement &doc,
            params::MacroChannels *channels) {
  if (!doc.hasTagName(kPresetTag))
    return -1;

  if (channels != nullptr) {
    std::array<std::uint32_t, params::kNumMacros> read{};

    for (auto *entry : doc.getChildWithTagNameIterator(kMacroChannelsTag)) {
      const auto m = entry->getIntAttribute("macro") - 1;

      if (m >= 0 && m < params::kNumMacros)
        read[(size_t)m] =
            params::channelListMask(entry->getStringAttribute("channels"));
    }

    for (int m = 0; m < params::kNumMacros; ++m)
      (*channels)[(size_t)m].store(read[(size_t)m]);
  }

  int applied = 0;
  juce::StringArray named;

  for (auto *entry : doc.getChildWithTagNameIterator(kParamTag)) {
    const auto id = entry->getStringAttribute("id");
    named.add(id);

    // Session parameters are skipped even when an older file names them.
    if (params::isSessionParam(id))
      continue;

    if (auto *p = apvts.getParameter(id)) {
      const auto plain = (float)entry->getDoubleAttribute("value");

      // A range clamps anything else, but a NaN passes through it and would
      // make every sample NaN, so a file that holds one is skipped there.
      if (!std::isfinite(plain))
        continue;

      p->setValueNotifyingHost(p->convertTo0to1(plain));
      ++applied;
    }
  }

  // A file saved before a parameter existed leaves it out, and the
  // parameter would otherwise keep whatever the last patch left. See
  // params::valueInOlderFiles.
  for (auto *p : apvts.processor.getParameters()) {
    auto *ranged = dynamic_cast<juce::RangedAudioParameter *>(p);

    if (ranged == nullptr || named.contains(ranged->paramID))
      continue;

    if (const auto older = params::valueInOlderFiles(ranged->paramID))
      ranged->setValueNotifyingHost(ranged->convertTo0to1(*older));

    // One that used to follow another takes that one's value from this file,
    // which has been applied above. See params::sourceInOlderFiles.
    if (const auto source = params::sourceInOlderFiles(ranged->paramID);
        source.isNotEmpty())
      if (auto *from = dynamic_cast<juce::RangedAudioParameter *>(
              apvts.getParameter(source)))
        ranged->setValueNotifyingHost(
            ranged->convertTo0to1(from->convertFrom0to1(from->getValue())));
  }

  return applied;
}

bool save(APVTS &apvts, const juce::String &name, juce::String &error,
          const params::MacroChannels *channels) {
  const auto clean = sanitiseName(name);

  if (clean.isEmpty()) {
    error = "That name has no characters that can be used in a file name.";
    return false;
  }

  const auto file = userDirectory().getChildFile(clean + kExtension);
  const auto doc = capture(apvts, clean, channels);

  if (!doc->writeTo(file)) {
    error = "Could not write to " + file.getFullPathName();
    return false;
  }

  return true;
}

bool load(APVTS &apvts, const juce::File &file, juce::String &error,
          params::MacroChannels *channels) {
  const auto doc = juce::XmlDocument::parse(file);

  if (doc == nullptr) {
    error = file.getFileName() + " cannot be read.";
    return false;
  }

  if (restore(apvts, *doc, channels) < 0) {
    error = file.getFileName() + " is not an Overtonium preset.";
    return false;
  }

  return true;
}

void neutralBase(APVTS &apvts) {
  const Applier ap{apvts};
  ap.neutralBase();
  ap.flush();
}

void fromRecording(APVTS &apvts, const resynthesis::Result &result) {
  const Applier ap{apvts};

  // The vibrato and tremolo, a sine on every channel when the recording has
  // one, and off otherwise. A wander takes the pitch modulator's Random shape
  // when there is no vibrato.
  const bool vibrato = result.vibratoCents > 0.0f;
  const bool wander = !vibrato && result.wanderCents > 0.0f;
  const bool tremolo = result.tremoloDepth > 0.0f;
  const float pmRate = vibrato  ? result.vibratoHz
                       : wander ? result.wanderHz
                                : 4.0f;
  const float pmDepth = vibrato  ? result.vibratoCents
                        : wander ? result.wanderCents
                                 : 0.0f;
  const auto random = std::find(params::kPitchShapes.begin(),
                                params::kPitchShapes.end(), LfoShape::Random) -
                      params::kPitchShapes.begin();
  const auto oneShot = [](LfoShape shape) {
    return (float)params::pitchOneShotIndex(
        (int)(std::find(params::kPitchOneShots.begin(),
                        params::kPitchOneShots.end(), shape) -
              params::kPitchOneShots.begin()));
  };
  const auto pmShape = wander ? (float)random : 0.0f;
  const auto ampRandom = std::find(params::kAmpShapes.begin(),
                                   params::kAmpShapes.end(), LfoShape::Random) -
                         params::kAmpShapes.begin();
  const float amRate = tremolo ? result.tremoloHz : 4.0f;
  const float amDepth = tremolo ? result.tremoloDepth : 0.0f;

  for (int i = 0; i < kNumHarmonics; ++i) {
    const auto &c = result.partials[(size_t)i];

    ap.osc(params::tuneSuffix, i, 1.0f);
    ap.osc(params::glideSuffix, i, 0.0f);
    // The pitch modulator plays, from the first that applies: the Rise or
    // Fall shape at its slowest for a channel that sounds off its place, the
    // vibrato, a fall or rise onto the note, the partial's own Random pitch
    // movement, then the wander. As resynthesis::applyTo.
    const bool shift = std::abs(c.shiftCents) > 0.0f;
    const bool fall = !shift && !vibrato && std::abs(result.fallCents) > 0.0f;
    const bool chorus = !shift && !vibrato && !fall && c.chorusCents > 0.0f;
    ap.osc(params::pmRateSuffix, i,
           shift    ? resynthesis::kSlowestPitchModHz
           : fall   ? result.fallHz
           : chorus ? c.chorusHz
                    : pmRate);
    const auto shiftShape =
        c.shiftCents < 0.0f ? LfoShape::Rise : LfoShape::Fall;
    const auto fallShape =
        result.fallCents > 0.0f ? LfoShape::Fall : LfoShape::Rise;
    ap.osc(params::pmShapeSuffix, i,
           shift    ? oneShot(shiftShape)
           : fall   ? oneShot(fallShape)
           : chorus ? (float)random
                    : pmShape);
    ap.osc(params::pmDepthSuffix, i,
           shift    ? std::abs(c.shiftCents)
           : fall   ? std::abs(result.fallCents)
           : chorus ? c.chorusCents
                    : pmDepth);
    ap.osc(params::driftSuffix, i, 0.0f);
    ap.osc(params::strikeSuffix, i, 0.0f);
    ap.osc(params::delaySuffix, i, c.delay);
    ap.osc(params::attackSuffix, i, c.attack);
    ap.osc(params::decaySuffix, i, c.decay);
    ap.osc(params::sustainSuffix, i, c.sustain);
    ap.osc(params::swellSuffix, i, c.swell);
    ap.osc(params::offLevelSuffix, i, c.offLevel);
    ap.osc(params::releaseSuffix, i, c.release);
    // With no tremolo on the note, a partial that swells steadily on its
    // own takes its own sine tremolo, one that fades out in a curve half a
    // turn of a slow one at full depth, and one whose level moves unsteadily
    // the Random shape.
    const bool own = !tremolo && c.tremoloDepth > 0.0f;
    const bool fade = !tremolo && !own && c.fadeSeconds > 0.0f;
    const bool flutter = !tremolo && !own && !fade && c.flutter > 0.0f;
    ap.osc(params::amRateSuffix, i,
           own       ? c.tremoloHz
           : fade    ? 0.5f / c.fadeSeconds
           : flutter ? c.flutterHz
                     : amRate);
    ap.osc(params::amShapeSuffix, i, flutter ? (float)ampRandom : 0.0f);
    ap.osc(params::amDepthSuffix, i,
           own       ? c.tremoloDepth
           : fade    ? 1.0f
           : flutter ? c.flutter
                     : amDepth);
    ap.osc(params::velSuffix, i, 0.0f);
    ap.osc(params::atSuffix, i, 0.0f);
    ap.osc(params::keySuffix, i, 0.0f);
    ap.osc(params::muteSuffix, i, 0.0f);
    ap.osc(params::soloSuffix, i, 0.0f);
    ap.osc(params::panSuffix, i, c.pan);
    ap.osc(params::syncSuffix, i, 0.0f);
    ap.osc(params::volumeSuffix, i, c.level);
  }

  const auto &n = result.noise;
  const auto noise = [&ap](const char *suffix, float value) {
    ap.set(params::noiseParamId(suffix), value);
  };

  noise(params::volumeSuffix, n.level);
  noise(params::colourSuffix, result.noiseColour);
  noise(params::strikeSuffix, 0.0f);
  noise(params::delaySuffix, n.delay);
  noise(params::attackSuffix, n.attack);
  noise(params::decaySuffix, n.decay);
  noise(params::sustainSuffix, n.sustain);
  noise(params::swellSuffix, n.swell);
  noise(params::offLevelSuffix, n.offLevel);
  noise(params::releaseSuffix, n.release);
  // The noise takes the tremolo, or with none the hit at its onset, the Fall
  // shape on its level. As resynthesis::applyTo.
  const bool hit = !tremolo && result.noiseHitDepth > 0.0f;
  const auto fallIndex = std::find(params::kAmpOneShots.begin(),
                                   params::kAmpOneShots.end(), LfoShape::Fall) -
                         params::kAmpOneShots.begin();
  noise(params::amRateSuffix, hit ? result.noiseHitHz : amRate);
  noise(params::amShapeSuffix,
        hit ? (float)params::noiseAmpOneShotIndex((int)fallIndex) : 0.0f);
  noise(params::amDepthSuffix, hit ? result.noiseHitDepth : amDepth);
  noise(params::velSuffix, 0.0f);
  noise(params::atSuffix, 0.0f);
  noise(params::keySuffix, 0.0f);
  noise(params::muteSuffix, 0.0f);
  noise(params::soloSuffix, 0.0f);
  noise(params::panSuffix, 0.0f);
  noise(params::stringSuffix, 0.0f);
  noise(params::glideSuffix, 0.0f);

  ap.set(params::stretchId, result.stretchCents);
  ap.character(result.character);

  ap.flush();
}

juce::String factoryCode(APVTS &apvts, const juce::String &name) {
  const Applier ap{apvts};

  juce::StringArray lines;

  lines.add("  if (name == \"" + name + "\") {");
  lines.add("    ap.neutralBase();");
  lines.add("");

  const auto number = [](float v) {
    auto text = juce::String(v, 4).trimCharactersAtEnd("0");

    // A float literal needs a digit after the point: 5.0f compiles and 5f
    // fails.
    if (text.endsWithChar('.'))
      text += "0";

    return text + "f";
  };

  const auto plainOf = [](juce::RangedAudioParameter *r) {
    return r->convertFrom0to1(r->getValue());
  };

  // The baseline is what neutralBase leaves. It differs from the parameter
  // defaults in the per-partial levels. So the patch is put aside, neutralBase
  // is run and read, and the patch is put back.
  const auto patch = capture(apvts, name);

  ap.neutralBase();
  ap.flush();

  std::map<juce::String, float> baseline;
  for (auto *p : apvts.processor.getParameters())
    if (auto *ranged = dynamic_cast<juce::RangedAudioParameter *>(p))
      baseline[ranged->paramID] = plainOf(ranged);

  if (patch != nullptr)
    restore(apvts, *patch);

  // Only what differs from the baseline.
  std::map<juce::String, float> changed;

  for (auto *p : apvts.processor.getParameters()) {
    auto *ranged = dynamic_cast<juce::RangedAudioParameter *>(p);
    if (ranged == nullptr)
      continue;

    // A preset leaves the session parameters alone.
    if (params::isSessionParam(ranged->paramID))
      continue;

    const auto found = baseline.find(ranged->paramID);
    const auto from = found == baseline.end() ? plainOf(ranged) : found->second;

    if (std::abs(plainOf(ranged) - from) >= 1.0e-6f)
      changed[ranged->paramID] = plainOf(ranged);
  }

  // A row the whole series shares becomes one line and a row that varies
  // becomes a table, in panel order as neutralBase sets them.
  struct Row {
    const char *suffix;
    const char *constant;
  };

  static const Row rows[] = {
      {params::tuneSuffix, "tuneSuffix"},
      {params::glideSuffix, "glideSuffix"},
      {params::pmShapeSuffix, "pmShapeSuffix"},
      {params::pmRateSuffix, "pmRateSuffix"},
      {params::pmDepthSuffix, "pmDepthSuffix"},
      {params::driftSuffix, "driftSuffix"},
      {params::strikeSuffix, "strikeSuffix"},
      {params::delaySuffix, "delaySuffix"},
      {params::attackSuffix, "attackSuffix"},
      {params::decaySuffix, "decaySuffix"},
      {params::sustainSuffix, "sustainSuffix"},
      {params::swellSuffix, "swellSuffix"},
      {params::offLevelSuffix, "offLevelSuffix"},
      {params::releaseSuffix, "releaseSuffix"},
      {params::amShapeSuffix, "amShapeSuffix"},
      {params::amRateSuffix, "amRateSuffix"},
      {params::amDepthSuffix, "amDepthSuffix"},
      {params::velSuffix, "velSuffix"},
      {params::atSuffix, "atSuffix"},
      {params::keySuffix, "keySuffix"},
      {params::muteSuffix, "muteSuffix"},
      {params::soloSuffix, "soloSuffix"},
      {params::volumeSuffix, "volumeSuffix"},
      {params::panSuffix, "panSuffix"},
  };

  for (const auto &row : rows) {
    std::vector<float> values;

    for (int i = 0; i < kNumHarmonics; ++i) {
      const auto found = changed.find(params::oscParamId(row.suffix, i));

      if (found == changed.end())
        break;

      values.push_back(found->second);
    }

    // Only when every strip moved, so every value written is one the preset
    // chose.
    if ((int)values.size() != kNumHarmonics)
      continue;

    for (int i = 0; i < kNumHarmonics; ++i)
      changed.erase(params::oscParamId(row.suffix, i));

    const auto uniform =
        std::adjacent_find(values.begin(), values.end(), [](float a, float b) {
          return std::abs(a - b) >= 1.0e-6f;
        }) == values.end();

    const juce::String constant = juce::String("params::") + row.constant;

    if (uniform) {
      // A double literal, since allOsc takes a double and narrows it once.
      lines.add("    ap.allOsc(" + constant + ", [](int) { return " +
                number(values.front()).dropLastCharacters(1) + "; });");
      continue;
    }

    juce::StringArray written;
    for (auto v : values)
      written.add(number(v));

    // Wrapped to the column limit, filling each line as clang-format would.
    const juce::String open = "    ap.oscTable(" + constant + ",";
    lines.add(open);

    const juce::String indent = "                ";
    juce::String line = indent + "{";

    for (int i = 0; i < written.size(); ++i) {
      const auto piece = written[i] + (i + 1 < written.size() ? "," : "});");

      if (line.length() + 1 + piece.length() > 80) {
        lines.add(line);
        line = indent + " " + piece;
      } else {
        line += (line.endsWithChar('{') ? "" : " ") + piece;
      }
    }

    lines.add(line);
  }

  // Whatever the rows above left, strips first and globals after.
  for (bool strips : {true, false})
    for (const auto &entry : changed)
      if (entry.first.startsWithChar('h') == strips)
        lines.add("    ap.set(\"" + entry.first + "\", " +
                  number(entry.second) + ");");

  lines.add("    return true;");
  lines.add("  }");

  return lines.joinIntoString("\n") + "\n";
}

namespace {
/// Queues the factory preset of that name on `ap`.
///
/// @return false for an unknown name.
bool build(const Applier &ap, const juce::String &name) {
  // clang-format off
  //
  // Everything to the closing marker is written by factoryCode and pasted in
  // whole. Formatting it would stop a regenerated preset matching the file.
  // See Tools/preset_to_code.cpp. Each block is found by its name, so adding a
  // preset leaves the others where they are.
  if (name == "1-bit Sync") {
    ap.neutralBase();

    // A lead through the 1-bit converter, the first, third and sixth partials
    // synced to the note. Two of them fall slowly in pitch while a note is
    // held, which sync turns into a squealing sweep through the harmonics.
    ap.oscTable(params::attackSuffix,
                {0.0002f, 5.0f, 2.8534f, 0.0008f, 0.0008f, 4.1497f, 0.0008f,
                 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f,
                 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f,
                 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f,
                 0.0008f, 0.0008f, 0.0008f, 0.0008f});
    ap.oscTable(params::releaseSuffix,
                {0.0415f, 0.0211f, 0.0148f, 0.008f, 0.008f, 0.008f, 0.008f,
                 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f,
                 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f,
                 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f,
                 0.008f});
    ap.set("h01_aftertouch", -0.4305f);
    ap.set("h01_decay", 1.6238f);
    ap.set("h01_drift", 25.0f);
    ap.set("h01_offLevel", 1.0f);
    ap.set("h01_pmDepth", 1200.0f);
    ap.set("h01_pmRate", 0.0785f);
    ap.set("h01_pmShape", 41.0f);
    ap.set("h01_sustain", 0.0133f);
    ap.set("h01_swell", 0.0042f);
    ap.set("h01_sync", 1.0f);
    ap.set("h01_vel", 0.1149f);
    ap.set("h01_volume", 1.0f);
    ap.set("h02_aftertouch", 0.6923f);
    ap.set("h02_decay", 4.3289f);
    ap.set("h02_drift", 9.1197f);
    ap.set("h02_offLevel", 1.0f);
    ap.set("h02_pmDepth", 18.1496f);
    ap.set("h02_pmRate", 3.4476f);
    ap.set("h02_sustain", 0.0898f);
    ap.set("h02_swell", 0.0046f);
    ap.set("h02_vel", 0.4977f);
    ap.set("h02_volume", 0.0166f);
    ap.set("h03_aftertouch", 0.692f);
    ap.set("h03_decay", 1.1673f);
    ap.set("h03_drift", 25.0f);
    ap.set("h03_offLevel", 1.0f);
    ap.set("h03_pan", -1.0f);
    ap.set("h03_pmDepth", 274.2175f);
    ap.set("h03_pmRate", 0.0395f);
    ap.set("h03_pmShape", 41.0f);
    ap.set("h03_sustain", 0.0f);
    ap.set("h03_sync", 1.0f);
    ap.set("h03_vel", 0.8023f);
    ap.set("h03_volume", 0.2501f);
    ap.set("h04_mute", 1.0f);
    ap.set("h05_mute", 1.0f);
    ap.set("h06_aftertouch", 0.5953f);
    ap.set("h06_decay", 2.3871f);
    ap.set("h06_drift", 25.0f);
    ap.set("h06_offLevel", 0.865f);
    ap.set("h06_pan", 1.0f);
    ap.set("h06_pmDepth", 121.0341f);
    ap.set("h06_pmRate", 0.4158f);
    ap.set("h06_sustain", 0.0f);
    ap.set("h06_sync", 1.0f);
    ap.set("h06_vel", 1.0f);
    ap.set("h06_volume", 0.0631f);
    ap.set("h07_mute", 1.0f);
    ap.set("h07_volume", 0.0f);
    ap.set("h08_mute", 1.0f);
    ap.set("h08_volume", 0.0f);
    ap.set("h09_mute", 1.0f);
    ap.set("h09_volume", 0.0f);
    ap.set("h10_mute", 1.0f);
    ap.set("h10_volume", 0.0f);
    ap.set("h11_mute", 1.0f);
    ap.set("h11_volume", 0.0f);
    ap.set("h12_mute", 1.0f);
    ap.set("h12_volume", 0.0f);
    ap.set("h13_mute", 1.0f);
    ap.set("h13_volume", 0.0f);
    ap.set("h14_mute", 1.0f);
    ap.set("h14_volume", 0.0f);
    ap.set("h15_mute", 1.0f);
    ap.set("h15_volume", 0.0f);
    ap.set("h16_mute", 1.0f);
    ap.set("h16_volume", 0.0f);
    ap.set("h17_mute", 1.0f);
    ap.set("h17_volume", 0.0f);
    ap.set("h18_mute", 1.0f);
    ap.set("h18_volume", 0.0f);
    ap.set("h19_mute", 1.0f);
    ap.set("h19_volume", 0.0f);
    ap.set("h20_mute", 1.0f);
    ap.set("h20_volume", 0.0f);
    ap.set("h21_mute", 1.0f);
    ap.set("h21_volume", 0.0f);
    ap.set("h22_mute", 1.0f);
    ap.set("h22_volume", 0.0f);
    ap.set("h23_mute", 1.0f);
    ap.set("h23_volume", 0.0f);
    ap.set("h24_mute", 1.0f);
    ap.set("h24_volume", 0.0f);
    ap.set("h25_mute", 1.0f);
    ap.set("h25_volume", 0.0f);
    ap.set("h26_mute", 1.0f);
    ap.set("h26_volume", 0.0f);
    ap.set("h27_mute", 1.0f);
    ap.set("h27_volume", 0.0f);
    ap.set("h28_mute", 1.0f);
    ap.set("h28_volume", 0.0f);
    ap.set("h29_mute", 1.0f);
    ap.set("h29_volume", 0.0f);
    ap.set("h30_mute", 1.0f);
    ap.set("h30_volume", 0.0f);
    ap.set("h31_mute", 1.0f);
    ap.set("h31_volume", 0.0f);
    ap.set("h32_mute", 1.0f);
    ap.set("h32_volume", 0.0f);
    ap.set("character", 13.0f);
    ap.set("clipType", 8.0f);
    ap.set("echoAge", 1.0f);
    ap.set("echoFeedback", 0.8063f);
    ap.set("echoMix", 0.2826f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.1582f);
    ap.set("echoType", 1.0f);
    ap.set("lofiBits", 9.0f);
    ap.set("masterGain", -3.0f);
    ap.set("noise_attack", 0.0002f);
    ap.set("noise_colour", 0.2503f);
    ap.set("noise_decay", 0.0446f);
    ap.set("noise_keyboard", 0.4082f);
    ap.set("noise_offLevel", 1.0f);
    ap.set("noise_release", 0.0367f);
    ap.set("noise_sustain", 0.0f);
    ap.set("noise_swell", 0.0018f);
    ap.set("noise_vel", 0.7742f);
    ap.set("noise_volume", 0.0944f);
    ap.set("reverbDamp", 0.2275f);
    ap.set("reverbDecay", 3.968f);
    ap.set("reverbMix", 0.1994f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0084f);
    ap.set("track", 2.5f);
    ap.set("wobble", 0.1674f);
    return true;
  }

  if (name == "2-bit Fuzz Organ") {
    ap.neutralBase();

    // An organ at 8 kHz and 2 bits, where the converter is the sound.
    // Aftertouch blends the root note towards a fifth.
    ap.oscTable(params::attackSuffix,
                {0.0002f, 0.0002f, 0.0002f, 0.0008f, 0.0008f, 0.0008f, 0.0008f,
                 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f,
                 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f,
                 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f,
                 0.0008f, 0.0008f, 0.0008f, 0.0008f});
    ap.allOsc(params::releaseSuffix, [](int) { return 0.008; });
    ap.set("h01_aftertouch", -1.0f);
    ap.set("h01_drift", 1.911f);
    ap.set("h01_pan", -0.7987f);
    ap.set("h01_sustain", 0.5087f);
    ap.set("h01_vel", 0.0001f);
    ap.set("h01_volume", 0.9967f);
    ap.set("h02_pan", 0.7985f);
    ap.set("h02_vel", 0.0004f);
    ap.set("h02_volume", 0.4468f);
    ap.set("h03_aftertouch", 1.0f);
    ap.set("h03_drift", 1.1388f);
    ap.set("h03_pan", -0.7971f);
    ap.set("h03_sustain", 0.5084f);
    ap.set("h03_vel", 0.0005f);
    ap.set("clipType", 4.0f); // Fold
    ap.set("echoAge", 0.3247f);
    ap.set("echoFeedback", 0.057f);
    ap.set("echoMix", 0.1557f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.0616f);
    ap.set("lofiBits", 8.0f);
    ap.set("lofiRate", 5.0f);
    ap.set("noise_attack", 0.0002f);
    ap.set("noise_colour", 0.063f);
    ap.set("noise_decay", 0.0478f);
    ap.set("noise_offLevel", 1.0f);
    ap.set("noise_release", 0.1781f);
    ap.set("noise_sustain", 0.0f);
    ap.set("noise_swell", 0.0f);
    ap.set("noise_volume", 0.0846f);
    ap.set("reverbDamp", 0.3249f);
    ap.set("reverbDecay", 0.3399f);
    ap.set("reverbMix", 0.1221f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0031f);
    ap.set("stretch", 6.9869f);
    ap.set("track", 1.6f);
    ap.character(Character::Valve);
    ap.set("wobble", 0.0762f);
    return true;
  }
  if (name == "2MuchModulation") {
    ap.neutralBase();

    // Every partial on VCO moves the next one's phase at an index of 3 and has
    // its level moved by the one before it, both round the whole series, so
    // all 32 modulate each other at once. Each is struck and dies away over
    // nearly three seconds with nothing held. The outer partials come in
    // first and the middle ones last, up to 2.4 s late, and the middle ones
    // glide the longest. Panned hard left and right in turn, through 10 bits,
    // the resonator on Open, the echo and the modulated plate. The mod wheel
    // brings in the noise channel and its string.

    ap.oscTable(params::glideSuffix,
                {0.0643f, 0.0709f, 0.0778f, 0.0852f, 0.0931f, 0.1014f, 0.1103f,
                 0.1198f, 0.1298f, 0.1406f, 0.1519f, 0.1641f, 0.1769f, 0.1907f,
                 0.2052f, 0.2208f, 0.2052f, 0.1907f, 0.1769f, 0.1641f, 0.1519f,
                 0.1406f, 0.1298f, 0.1198f, 0.1103f, 0.1014f, 0.0931f, 0.0852f,
                 0.0778f, 0.0709f, 0.0643f, 0.0582f});
    ap.oscTable(params::pmShapeSuffix,
                {9.0f, 10.0f, 11.0f, 12.0f, 13.0f, 14.0f, 15.0f, 16.0f, 17.0f,
                 18.0f, 19.0f, 20.0f, 21.0f, 22.0f, 23.0f, 24.0f, 25.0f, 26.0f,
                 27.0f, 28.0f, 29.0f, 30.0f, 31.0f, 32.0f, 33.0f, 34.0f, 35.0f,
                 36.0f, 37.0f, 38.0f, 39.0f, 8.0f});
    ap.allOsc(params::pmDepthSuffix, [](int) { return 299.7088; });
    ap.allOsc(params::driftSuffix, [](int) { return 2.0522; });
    ap.allOsc(params::strikeSuffix, [](int) { return 1.0; });
    ap.allOsc(params::attackSuffix, [](int) { return 0.005; });
    ap.allOsc(params::decaySuffix, [](int) { return 2.7844; });
    ap.allOsc(params::sustainSuffix, [](int) { return 0.0; });
    ap.oscTable(params::releaseSuffix,
                {0.5595f, 0.3864f, 0.2669f, 0.1843f, 0.1273f, 0.0879f, 0.0607f,
                 0.0419f, 0.029f, 0.02f, 0.0138f, 0.0095f, 0.0066f, 0.0045f,
                 0.0031f, 0.0022f, 0.0031f, 0.0045f, 0.0066f, 0.0095f, 0.0138f,
                 0.02f, 0.029f, 0.0419f, 0.0607f, 0.0879f, 0.1273f, 0.1843f,
                 0.2669f, 0.3864f, 0.5595f, 0.8102f});
    ap.oscTable(params::amShapeSuffix,
                {38.0f, 7.0f, 8.0f, 9.0f, 10.0f, 11.0f, 12.0f, 13.0f, 14.0f,
                 15.0f, 16.0f, 17.0f, 18.0f, 19.0f, 20.0f, 21.0f, 22.0f, 23.0f,
                 24.0f, 25.0f, 26.0f, 27.0f, 28.0f, 29.0f, 30.0f, 31.0f, 32.0f,
                 33.0f, 34.0f, 35.0f, 36.0f, 37.0f});
    ap.allOsc(params::amRateSuffix, [](int) { return 0.01; });
    ap.allOsc(params::amDepthSuffix, [](int) { return 0.4987; });
    ap.allOsc(params::velSuffix, [](int) { return 0.265; });
    ap.allOsc(params::volumeSuffix, [](int) { return 1.0; });
    ap.oscTable(params::panSuffix,
                {-1.0f, 1.0f, -1.0f, 1.0f, -1.0f, 1.0f, -1.0f, 1.0f, -1.0f,
                 1.0f, -1.0f, 1.0f, -1.0f, 1.0f, -1.0f, 1.0f, -1.0f, 1.0f,
                 -1.0f, 0.9369f, -1.0f, 1.0f, -1.0f, 1.0f, -1.0f, 1.0f, -1.0f,
                 1.0f, -1.0f, 0.9244f, -1.0f, 1.0f});
    ap.set("h01_delay", 0.0037f);
    ap.set("h02_delay", 0.0089f);
    ap.set("h03_delay", 0.0163f);
    ap.set("h04_delay", 0.0269f);
    ap.set("h05_delay", 0.0419f);
    ap.set("h06_delay", 0.0633f);
    ap.set("h07_delay", 0.0937f);
    ap.set("h08_delay", 0.1369f);
    ap.set("h09_delay", 0.1983f);
    ap.set("h10_delay", 0.2857f);
    ap.set("h11_delay", 0.4101f);
    ap.set("h12_delay", 0.5869f);
    ap.set("h13_delay", 0.8383f);
    ap.set("h14_delay", 1.196f);
    ap.set("h15_delay", 1.7046f);
    ap.set("h16_delay", 2.428f);
    ap.set("h17_delay", 1.7046f);
    ap.set("h18_delay", 1.196f);
    ap.set("h19_delay", 0.8383f);
    ap.set("h20_delay", 0.5869f);
    ap.set("h21_delay", 0.4101f);
    ap.set("h22_delay", 0.2857f);
    ap.set("h23_delay", 0.1983f);
    ap.set("h24_delay", 0.1369f);
    ap.set("h25_delay", 0.0937f);
    ap.set("h26_delay", 0.0633f);
    ap.set("h27_delay", 0.0419f);
    ap.set("h28_delay", 0.0269f);
    ap.set("h29_delay", 0.0163f);
    ap.set("h30_delay", 0.0089f);
    ap.set("h31_delay", 0.0037f);
    ap.set("character", 10.0f);
    ap.set("echoAge", 0.3878f);
    ap.set("echoFeedback", 0.7661f);
    ap.set("echoMix", 0.2977f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.2415f);
    ap.set("glideTrigger", 1.0f);
    ap.set("lofiBits", 3.0f); // 10 bits
    ap.set("masterGain", -13.0f);
    ap.set("noise_aftertouch", 1.0f);
    ap.set("noise_amDepth", 1.0f);
    ap.set("noise_amRate", 21.401f);
    ap.set("noise_amShape", 5.0f);
    ap.set("noise_attack", 0.1511f);
    ap.set("noise_colour", 0.2092f);
    ap.set("noise_glide", 0.0643f);
    ap.set("noise_string", 0.069f);
    ap.set("noise_stringDamp", 0.7154f);
    ap.set("noise_stringDecay", 5.5012f);
    ap.set("noise_stringPoint", 0.1948f);
    ap.set("noise_vel", 0.0f);
    ap.set("resonatorDamp", 0.017f);
    ap.set("resonatorDecay", 1.1993f);
    ap.set("resonatorMix", 0.4038f);
    ap.set("resonatorMode", 2.0f); // Open
    ap.set("reverbDamp", 0.2047f);
    ap.set("reverbDecay", 4.0121f);
    ap.set("reverbMix", 0.1979f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0162f);
    ap.set("reverbType", 1.0f); // Modulated Plate
    ap.set("track", 3.8f);
    ap.set("wobble", 0.0595f);
    return true;
  }
  if (name == "60s Organ") {
    ap.neutralBase();

    // A combo organ overdue for a service: detuned partials that beat, a
    // noise key click, Diode, and a driven bucket brigade echo into a spring.

    ap.oscTable(params::releaseSuffix,
                {0.0015f, 0.0096f, 0.0082f, 0.008f, 0.008f, 0.008f, 0.008f,
                 0.009f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f,
                 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f,
                 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f,
                 0.008f});
    ap.set("h01_amDepth", 0.1472f);
    ap.set("h01_amRate", 2.6846f);
    ap.set("h01_amShape", 6.0f);
    ap.set("h01_attack", 0.0003f);
    ap.set("h01_decay", 0.0096f);
    ap.set("h01_delay", 0.0011f);
    ap.set("h01_drift", 0.4848f);
    ap.set("h01_offLevel", 1.0f);
    ap.set("h01_pmDepth", 0.3806f);
    ap.set("h01_pmRate", 3.277f);
    ap.set("h01_pmShape", 7.0f);
    ap.set("h01_swell", 0.0009f);
    ap.set("h01_tune", 0.0f);
    ap.set("h01_vel", -0.0004f);
    ap.set("h01_volume", 1.0f);
    ap.set("h02_amDepth", 0.3962f);
    ap.set("h02_amRate", 4.1725f);
    ap.set("h02_amShape", 6.0f);
    ap.set("h02_attack", 0.0004f);
    ap.set("h02_decay", 0.004f);
    ap.set("h02_delay", 0.0052f);
    ap.set("h02_drift", 1.8757f);
    ap.set("h02_offLevel", 1.0f);
    ap.set("h02_pan", 0.1974f);
    ap.set("h02_pmDepth", 5.548f);
    ap.set("h02_pmRate", 4.5499f);
    ap.set("h02_pmShape", 7.0f);
    ap.set("h02_sustain", 0.6886f);
    ap.set("h02_swell", 0.0023f);
    ap.set("h02_tune", 0.0f);
    ap.set("h02_vel", -0.0009f);
    ap.set("h02_volume", 1.0f);
    ap.set("h03_amDepth", 0.399f);
    ap.set("h03_amRate", 5.0219f);
    ap.set("h03_amShape", 6.0f);
    ap.set("h03_attack", 0.0002f);
    ap.set("h03_decay", 0.0038f);
    ap.set("h03_delay", 0.0046f);
    ap.set("h03_drift", 2.3676f);
    ap.set("h03_offLevel", 1.0f);
    ap.set("h03_pan", -0.195f);
    ap.set("h03_pmDepth", 5.7837f);
    ap.set("h03_pmRate", 4.7427f);
    ap.set("h03_pmShape", 7.0f);
    ap.set("h03_sustain", 0.3976f);
    ap.set("h03_swell", 0.0026f);
    ap.set("h03_tune", 0.0f);
    ap.set("h03_vel", 0.0007f);
    ap.set("h03_volume", 1.0f);
    ap.set("h08_amDepth", 0.5999f);
    ap.set("h08_amRate", 4.8256f);
    ap.set("h08_amShape", 6.0f);
    ap.set("h08_attack", 0.0008f);
    ap.set("h08_decay", 0.0024f);
    ap.set("h08_delay", 0.0022f);
    ap.set("h08_drift", 3.0311f);
    ap.set("h08_offLevel", 1.0f);
    ap.set("h08_pan", 0.2729f);
    ap.set("h08_pmDepth", 6.0425f);
    ap.set("h08_pmRate", 6.3378f);
    ap.set("h08_pmShape", 7.0f);
    ap.set("h08_sustain", 0.1115f);
    ap.set("h08_swell", 0.0004f);
    ap.set("h08_tune", 0.0f);
    ap.set("h08_vel", 0.0007f);
    ap.set("h08_volume", 0.5468f);
    ap.set("h16_amDepth", 0.7821f);
    ap.set("h16_amRate", 7.6294f);
    ap.set("h16_amShape", 6.0f);
    ap.set("h16_attack", 0.0003f);
    ap.set("h16_decay", 0.0016f);
    ap.set("h16_delay", 0.0047f);
    ap.set("h16_drift", 1.0783f);
    ap.set("h16_pan", -0.3895f);
    ap.set("h16_pmDepth", 6.2297f);
    ap.set("h16_pmRate", 6.9391f);
    ap.set("h16_pmShape", 7.0f);
    ap.set("h16_sustain", 0.1611f);
    ap.set("h16_vel", -0.0001f);
    ap.set("h16_volume", 0.2081f);
    ap.character(Character::Diode);
    ap.set("clipType", 2.0f); // Asymmetric
    ap.set("noise_amDepth", 0.7546f);
    ap.set("noise_amRate", 1.0769f);
    ap.set("noise_amShape", 6.0f);
    ap.set("noise_attack", 0.0011f);
    ap.set("noise_colour", 0.2336f);
    ap.set("noise_decay", 0.0085f);
    ap.set("noise_delay", 0.0005f);
    ap.set("noise_offLevel", 0.6322f);
    ap.set("noise_release", 0.0152f);
    ap.set("noise_sustain", 0.0425f);
    ap.set("noise_swell", 0.0003f);
    ap.set("noise_vel", 0.3867f);
    ap.set("noise_volume", 0.2012f);
    ap.set("track", 6.0f);
    ap.set("wobble", 0.0757f);

    // A line of buckets driven hard, and a tray of springs it falls into.
    ap.echo(0.2109f, 0.2015f, 0.7962f, 0.63f, EchoType::Bucket);
    ap.reverb(0.1981f, 5.4535f, 0.1714f, ReverbType::Spring);
    return true;
  }
  if (name == "6581 Pulse") {
    ap.neutralBase();

    // The 6581's pulse at half width, a square, on Op-amp, which hardens the
    // top of the series.
    ap.allOsc(params::attackSuffix, [](int) { return 0.003; });
    ap.allOsc(params::decaySuffix, [](int) { return 0.0539; });
    ap.allOsc(params::sustainSuffix, [](int) { return 0.8222; });
    ap.allOsc(params::releaseSuffix, [](int) { return 0.003; });
    ap.allOsc(params::velSuffix, [](int) { return -0.0002; });
    ap.set("h01_volume", 1.0f);
    ap.set("h03_volume", 0.3395f);
    ap.set("h05_volume", 0.1961f);
    ap.set("h07_volume", 0.1394f);
    ap.set("h09_volume", 0.1002f);
    ap.set("h11_volume", 0.0874f);
    ap.set("h13_volume", 0.0736f);
    ap.set("h15_volume", 0.0666f);
    ap.set("h17_volume", 0.0541f);
    ap.set("h19_volume", 0.05f);
    ap.set("h21_volume", 0.0468f);
    ap.set("h23_volume", 0.0402f);
    ap.set("h25_volume", 0.0382f);
    ap.set("h27_volume", 0.0355f);
    ap.set("h29_volume", 0.0333f);
    ap.set("h31_volume", 0.0293f);
    ap.set("character", 5.0f);
    ap.set("clipType", 4.0f);
    ap.set("lofiBits", 4.0f);
    ap.set("masterGain", -11.0f);
    ap.set("noise_attack", 0.003f);
    ap.set("noise_colour", 0.1509f);
    ap.set("noise_release", 0.003f);
    ap.set("noise_vel", 0.0f);
    ap.set("noise_volume", 0.0087f);
    ap.set("reverbType", 1.0f);
    return true;
  }
  if (name == "6581 Sawtooth") {
    ap.neutralBase();

    // The 6581's sawtooth, on the 6581 character.
    ap.allOsc(params::attackSuffix, [](int) { return 0.003; });
    ap.allOsc(params::decaySuffix, [](int) { return 0.0539; });
    ap.allOsc(params::sustainSuffix, [](int) { return 0.8222; });
    ap.allOsc(params::releaseSuffix, [](int) { return 0.003; });
    ap.allOsc(params::velSuffix, [](int) { return -0.0002; });
    ap.oscTable(params::volumeSuffix,
                {1.0f, 0.4992f, 0.3283f, 0.2423f, 0.1961f, 0.1661f, 0.1394f,
                 0.1231f, 0.1107f, 0.0983f, 0.0874f, 0.0799f, 0.0736f, 0.0693f,
                 0.0666f, 0.0605f, 0.0541f, 0.0533f, 0.05f, 0.0464f, 0.0481f,
                 0.0434f, 0.0402f, 0.0402f, 0.0382f, 0.0357f, 0.0355f, 0.0353f,
                 0.0333f, 0.0321f, 0.0293f, 0.0295f});
    ap.set("character", 9.0f);
    ap.set("clipType", 4.0f);
    ap.set("lofiBits", 4.0f);
    ap.set("masterGain", -11.5f);
    ap.set("noise_attack", 0.003f);
    ap.set("noise_colour", 0.1509f);
    ap.set("noise_release", 0.003f);
    ap.set("noise_vel", 0.0f);
    ap.set("noise_volume", 0.0087f);
    ap.set("reverbType", 1.0f);
    return true;
  }
  if (name == "6581 Triangle") {
    ap.neutralBase();

    // The 6581's triangle, on the 6581 character, with partial 2 low since
    // the character adds a second harmonic. Clipper on Fold.
    ap.allOsc(params::attackSuffix, [](int) { return 0.003; });
    ap.allOsc(params::decaySuffix, [](int) { return 0.0539; });
    ap.allOsc(params::sustainSuffix, [](int) { return 0.8222; });
    ap.allOsc(params::releaseSuffix, [](int) { return 0.003; });
    ap.allOsc(params::velSuffix, [](int) { return -0.0002; });
    ap.set("h01_volume", 1.0f);
    ap.set("h02_volume", 0.0271f);
    ap.set("h03_volume", 0.1218f);
    ap.set("h04_volume", 0.0162f);
    ap.set("h05_volume", 0.0351f);
    ap.set("h06_volume", 0.0035f);
    ap.set("h07_volume", 0.0253f);
    ap.set("h08_volume", 0.0039f);
    ap.set("h09_volume", 0.012f);
    ap.set("h10_volume", 0.0025f);
    ap.set("h11_volume", 0.0112f);
    ap.set("h12_volume", 0.0016f);
    ap.set("h13_volume", 0.005f);
    ap.set("h15_volume", 0.0087f);
    ap.set("h16_volume", 0.0005f);
    ap.set("h17_volume", 0.0018f);
    ap.set("h19_volume", 0.0037f);
    ap.set("h21_volume", 0.0023f);
    ap.set("h23_volume", 0.0036f);
    ap.set("h25_volume", 0.0007f);
    ap.set("h27_volume", 0.0029f);
    ap.set("h29_volume", 0.0011f);
    ap.set("h31_volume", 0.0032f);
    ap.set("character", 9.0f);
    ap.set("clipType", 4.0f);
    ap.set("lofiBits", 4.0f);
    ap.set("masterGain", -11.0f);
    ap.set("noise_attack", 0.003f);
    ap.set("noise_colour", 0.1509f);
    ap.set("noise_release", 0.003f);
    ap.set("noise_vel", 0.0f);
    ap.set("noise_volume", 0.0087f);
    ap.set("reverbType", 1.0f);
    return true;
  }
  if (name == "8-bit Choir") {
    ap.neutralBase();

    // A breathy choir on 6581 through a 16 kHz 8-bit converter, with slow
    // swells, a blown Karplus-Strong string and glide between the notes.
    ap.oscTable(params::glideSuffix,
                {0.0272f, 0.1677f, 0.1932f, 0.2344f, 0.2797f, 0.3451f, 0.4457f,
                 0.2361f, 0.3031f, 0.3974f, 0.4093f, 0.2467f, 0.5533f, 0.332f,
                 0.2765f, 0.8203f, 0.5827f, 0.2874f, 0.2646f, 0.2889f, 0.2188f,
                 0.2894f, 0.2241f, 0.3704f, 0.2808f, 0.3309f, 0.3234f, 0.3469f,
                 0.2332f, 0.2505f, 0.2288f, 0.4772f});
    ap.oscTable(params::pmRateSuffix,
                {0.4269f, 0.5378f, 1.3475f, 2.586f, 1.2658f, 1.3237f, 1.3843f,
                 1.4476f, 1.5138f, 1.583f, 1.6554f, 1.7311f, 1.8103f, 1.8931f,
                 1.9796f, 2.0702f, 2.1649f, 2.2638f, 2.3674f, 2.4756f, 2.5889f,
                 2.7073f, 2.8311f, 2.9605f, 3.0959f, 3.2375f, 3.3856f, 3.5404f,
                 3.7023f, 3.8717f, 4.0487f, 4.2339f});
    ap.oscTable(params::pmDepthSuffix,
                {3.4642f, 8.0854f, 9.359f, 17.3032f, 2.877f, 3.6127f, 4.5066f,
                 3.8195f, 6.9126f, 8.5162f, 10.4648f, 12.8325f, 15.7095f,
                 19.2052f, 23.4528f, 10.0142f, 34.8852f, 42.5054f, 51.7645f,
                 63.0148f, 76.6851f, 93.2955f, 113.4787f, 138.0024f, 167.8016f,
                 204.0089f, 248.006f, 301.4647f, 366.4217f, 445.3479f,
                 541.2526f, 657.7817f});
    ap.oscTable(params::driftSuffix,
                {0.4807f, 2.0945f, 0.5003f, 0.0605f, 1.3557f, 1.3557f, 1.3557f,
                 1.3059f, 1.3557f, 1.3557f, 1.3557f, 1.3557f, 1.3557f, 1.3557f,
                 1.3557f, 1.0863f, 1.3557f, 1.3557f, 1.3557f, 1.3557f, 1.3557f,
                 1.3557f, 1.3557f, 1.3557f, 1.3557f, 1.3557f, 1.3557f, 1.3557f,
                 1.3557f, 1.3557f, 1.3557f, 1.3557f});
    ap.allOsc(params::strikeSuffix, [](int) { return 0.5391; });
    ap.oscTable(params::delaySuffix,
                {0.0598f, 0.0399f, 0.1898f, 1.4104f, 0.125f, 0.0873f, 0.082f,
                 0.0537f, 0.4311f, 0.1238f, 0.0434f, 0.1062f, 0.0399f, 0.1474f,
                 0.0562f, 0.3733f, 0.1922f, 0.1149f, 0.3172f, 0.0455f, 0.7021f,
                 0.2115f, 0.609f, 0.7804f, 0.2355f, 0.2086f, 0.6494f, 0.0399f,
                 0.1832f, 0.0995f, 0.082f, 0.0455f});
    ap.oscTable(params::attackSuffix,
                {0.0719f, 0.0975f, 0.1186f, 0.0347f, 0.065f, 0.0469f, 0.0439f,
                 0.0441f, 0.0445f, 0.0443f, 0.046f, 0.0428f, 0.0466f, 0.045f,
                 0.0448f, 0.0424f, 0.0437f, 0.0492f, 0.0454f, 0.0476f, 0.046f,
                 0.0449f, 0.0489f, 0.0431f, 0.0496f, 0.0458f, 0.0455f, 0.0402f,
                 0.0472f, 0.0485f, 0.0475f, 0.0473f});
    ap.oscTable(params::releaseSuffix,
                {0.3531f, 1.1069f, 0.4051f, 0.4216f, 1.1467f, 1.1467f, 1.1467f,
                 1.1467f, 1.1467f, 1.1467f, 1.1467f, 1.1467f, 1.1467f, 1.1467f,
                 1.1467f, 1.1467f, 1.1467f, 1.1467f, 1.1467f, 1.1467f, 1.1467f,
                 1.1467f, 1.1467f, 1.1467f, 1.1467f, 1.1467f, 1.1467f, 1.1467f,
                 1.1467f, 1.1467f, 1.1467f, 1.1467f});
    ap.allOsc(params::amShapeSuffix, [](int) { return 6.0; });
    ap.oscTable(params::amRateSuffix,
                {3.3103f, 2.565f, 3.4188f, 3.4757f, 3.5335f, 3.6431f, 3.7562f,
                 3.8728f, 3.993f, 4.117f, 4.2448f, 4.3766f, 4.5124f, 4.6525f,
                 4.7969f, 4.9458f, 5.0993f, 5.2576f, 5.4208f, 5.5891f, 5.7625f,
                 5.9414f, 6.1258f, 6.316f, 6.512f, 6.7142f, 6.9226f, 7.1375f,
                 7.359f, 7.5875f, 7.823f, 8.0658f});
    ap.oscTable(params::amDepthSuffix,
                {0.7548f, 0.7925f, 0.896f, 0.8576f, 0.3434f, 0.3434f, 0.3434f,
                 0.3434f, 0.3434f, 0.3434f, 0.3434f, 0.3434f, 0.3434f, 0.3434f,
                 0.3434f, 0.3434f, 0.3434f, 0.3434f, 0.3434f, 0.3434f, 0.3434f,
                 0.3434f, 0.3434f, 0.3434f, 0.3434f, 0.3434f, 0.3434f, 0.3434f,
                 0.3434f, 0.3434f, 0.3434f, 0.3434f});
    ap.oscTable(params::velSuffix,
                {0.3341f, 0.4128f, 0.4984f, 0.5346f, 0.7633f, 0.768f, 0.7809f,
                 0.7616f, 0.7856f, 0.7979f, 0.8108f, 0.8225f, 0.8295f, 0.8418f,
                 0.8547f, 0.8307f, 0.8623f, 0.8723f, 0.8787f, 0.8881f, 0.8987f,
                 0.9086f, 0.915f, 0.9297f, 0.942f, 0.9491f, 0.9608f, 0.9666f,
                 0.9842f, 0.9912f, 1.0f, 0.9883f});
    ap.oscTable(params::atSuffix,
                {-1.0f, 0.3388f, 0.3418f, 0.0199f, 0.0009f, 0.0288f, 0.0009f,
                 0.0017f, 0.0009f, 0.0009f, 0.0009f, 0.0034f, 0.0009f, 0.0009f,
                 0.0009f, 0.001f, 0.0009f, 0.0009f, 0.0009f, 0.0009f, 0.0009f,
                 0.0009f, 0.0009f, 0.0009f, 0.0009f, 0.0009f, 0.0009f, 0.0009f,
                 0.0009f, 0.0009f, 0.0009f, -0.0009f});
    ap.oscTable(params::volumeSuffix,
                {0.8757f, 0.6204f, 0.381f, 0.1657f, 0.0128f, 0.0675f, 0.008f,
                 0.0381f, 0.005f, 0.004f, 0.0032f, 0.0057f, 0.002f, 0.0016f,
                 0.0013f, 0.0302f, 0.0008f, 0.0007f, 0.0005f, 0.0004f, 0.0003f,
                 0.0002f, 0.0002f, 0.0003f, 0.0001f, 0.0001f, 0.0001f, 0.0001f,
                 0.0f, 0.0f, 0.0f, 0.0005f});
    ap.set("h01_decay", 2.0073f);
    ap.set("h01_keyboard", -0.5f);
    ap.set("h01_sustain", 0.5025f);
    ap.set("h01_swell", 0.0f);
    ap.set("h02_decay", 2.6541f);
    ap.set("h02_keyboard", -0.4553f);
    ap.set("h02_pan", -0.8016f);
    ap.set("h02_sustain", 0.5399f);
    ap.set("h02_swell", 0.0f);
    ap.set("h03_decay", 3.1453f);
    ap.set("h03_keyboard", -0.4815f);
    ap.set("h03_pan", 0.8044f);
    ap.set("h03_sustain", 0.574f);
    ap.set("h04_keyboard", -0.3531f);
    ap.set("h04_pan", 0.8041f);
    ap.set("h04_sustain", 0.5195f);
    ap.set("h05_keyboard", -0.2883f);
    ap.set("h05_pan", -1.0f);
    ap.set("h06_keyboard", -0.3562f);
    ap.set("h06_pan", -1.0f);
    ap.set("h07_keyboard", -0.2039f);
    ap.set("h07_pan", 1.0f);
    ap.set("h08_keyboard", -0.2227f);
    ap.set("h08_pan", 1.0f);
    ap.set("h09_pan", -1.0f);
    ap.set("h10_pan", -1.0f);
    ap.set("h11_pan", 1.0f);
    ap.set("h12_pan", 1.0f);
    ap.set("h13_pan", -1.0f);
    ap.set("h14_pan", -1.0f);
    ap.set("h15_pan", 1.0f);
    ap.set("h16_keyboard", 0.2496f);
    ap.set("h16_pan", 1.0f);
    ap.set("h17_pan", -1.0f);
    ap.set("h18_pan", -1.0f);
    ap.set("h19_pan", 1.0f);
    ap.set("h20_pan", 1.0f);
    ap.set("h21_pan", -1.0f);
    ap.set("h22_pan", -1.0f);
    ap.set("h23_pan", 1.0f);
    ap.set("h24_pan", 1.0f);
    ap.set("h25_pan", -1.0f);
    ap.set("h26_pan", -1.0f);
    ap.set("h27_pan", 1.0f);
    ap.set("h28_pan", 1.0f);
    ap.set("h29_pan", -1.0f);
    ap.set("h30_pan", -1.0f);
    ap.set("h31_pan", 1.0f);
    ap.set("character", 9.0f);
    ap.set("clipType", 5.0f); // Console
    ap.set("echoAge", 0.3465f);
    ap.set("echoFeedback", 0.8346f);
    ap.set("echoMix", 0.4373f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.0955f);
    ap.set("echoType", 2.0f);
    ap.set("glideMode", 1.0f);
    ap.set("glideTrigger", 1.0f);
    ap.set("lofiBits", 4.0f);
    ap.set("lofiRate", 3.0f);
    ap.set("masterGain", -12.8f);
    ap.set("noise_amDepth", 0.3464f);
    ap.set("noise_amShape", 6.0f);
    ap.set("noise_attack", 0.3199f);
    ap.set("noise_colour", 0.4559f);
    ap.set("noise_decay", 2.8207f);
    ap.set("noise_delay", 0.0004f);
    ap.set("noise_glide", 0.0272f);
    ap.set("noise_keyboard", 0.5297f);
    ap.set("noise_release", 0.8588f);
    ap.set("noise_strike", 0.0029f);
    ap.set("noise_string", 0.9684f);
    ap.set("noise_stringDamp", 1.0f);
    ap.set("noise_stringDecay", 10.0f);
    ap.set("noise_stringPoint", 0.3944f);
    ap.set("noise_sustain", 0.172f);
    ap.set("noise_vel", 0.6095f);
    ap.set("noise_volume", 0.1079f);
    ap.set("resonatorDamp", 0.1319f);
    ap.set("resonatorDecay", 2.714f);
    ap.set("resonatorMix", 0.3012f);
    ap.set("resonatorMode", 3.0f);
    ap.set("reverbDamp", 0.0526f);
    ap.set("reverbDecay", 3.4173f);
    ap.set("reverbMix", 0.236f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.01f);
    ap.set("stretch", 3.2932f);
    ap.set("track", 2.5f);
    ap.set("wobble", 0.1924f);
    return true;
  }
  if (name == "Big Saw") {
    ap.neutralBase();

    // A sawtooth with a little randomness, so it drifts and beats.
    ap.oscTable(params::tuneSuffix,
                {0.9873f, 0.9868f, 0.9863f, 0.9858f, 0.9853f, 0.9848f, 0.9842f,
                 0.9837f, 0.9831f, 0.9825f, 0.9818f, 0.9812f, 0.9805f, 0.9798f,
                 0.9791f, 0.9783f, 0.9775f, 0.9767f, 0.9759f, 0.975f, 0.9741f,
                 0.9732f, 0.9722f, 0.9712f, 0.9702f, 0.9691f, 0.968f, 0.9668f,
                 0.9656f, 0.9644f, 0.9631f, 0.9618f});
    ap.oscTable(params::pmRateSuffix,
                {1.7915f, 0.9317f, 1.071f, 1.0881f, 3.0699f, 1.0402f, 1.597f,
                 0.9564f, 0.5954f, 0.6407f, 1.0824f, 2.0914f, 0.7898f, 1.3132f,
                 3.0113f, 1.5697f, 1.9827f, 2.6223f, 0.8398f, 1.4885f, 1.3851f,
                 2.9402f, 0.7304f, 0.8508f, 1.0324f, 1.8328f, 2.6676f, 0.8274f,
                 1.2262f, 0.7063f, 2.1673f, 2.4451f});
    ap.oscTable(params::pmDepthSuffix,
                {5.3178f, 6.938f, 6.7333f, 6.7724f, 6.9951f, 5.4263f, 5.3793f,
                 5.9278f, 5.4725f, 6.0772f, 5.6127f, 6.6078f, 6.9192f, 6.9737f,
                 6.9843f, 5.338f, 4.9724f, 6.2468f, 6.3841f, 6.1523f, 6.8957f,
                 5.8485f, 5.1044f, 4.9621f, 6.8055f, 5.113f, 6.0504f, 5.1587f,
                 5.7398f, 5.5542f, 6.0119f, 5.415f});
    ap.allOsc(params::driftSuffix, [](int) { return 2.3012; });
    ap.allOsc(params::attackSuffix, [](int) { return 0.0005; });
    ap.allOsc(params::swellSuffix, [](int) { return 0.0001; });
    ap.allOsc(params::releaseSuffix, [](int) { return 0.0091; });
    ap.oscTable(params::amRateSuffix,
                {0.4542f, 0.5054f, 1.1596f, 0.5264f, 1.1346f, 0.8222f, 1.1718f,
                 1.1098f, 1.124f, 0.2293f, 1.0871f, 0.7674f, 0.3457f, 0.3881f,
                 0.4234f, 0.4125f, 0.3606f, 0.3815f, 0.311f, 0.7699f, 0.2498f,
                 0.2824f, 0.8247f, 0.8086f, 0.231f, 0.9646f, 0.3289f, 1.1644f,
                 0.3794f, 0.4768f, 1.1093f, 0.4142f});
    ap.allOsc(params::amDepthSuffix, [](int) { return 0.3399; });
  ap.oscTable(params::velSuffix,
              {-0.003f, 0.3173f, 0.3249f, 0.3326f, 0.3406f, 0.3487f, 0.3572f,
               0.3658f, 0.3748f, 0.3841f, 0.3937f, 0.3949f, 0.3964f, 0.4049f,
               0.4138f, 0.423f,  0.4326f, 0.4425f, 0.4529f, 0.4637f, 0.4751f,
               0.487f,  0.4996f, 0.5128f, 0.5267f, 0.5415f, 0.5572f, 0.5739f,
               0.5918f, 0.6109f, 0.6139f, 0.6139f});
    ap.allOsc(params::volumeSuffix, [](int n) { return 1.0 / n; });
    ap.oscTable(params::panSuffix,
                {-0.1097f, 0.3008f, 0.6037f, -0.5251f, 0.0844f, 0.8891f, -1.0f,
                 0.2821f, 0.0925f, -0.873f, -0.3979f, -0.907f, -0.7676f,
                 0.5129f, -0.9594f, -0.3613f, 0.2443f, -0.9202f, -0.9353f,
                 -0.7972f, 0.2833f, -0.8729f, 0.5899f, -0.0412f, 0.4507f,
                 0.7306f, -0.955f, 0.1488f, -0.9092f, 0.5894f, -0.1532f,
                 -0.4559f});
    ap.set("stretch", 2.0447f);
    ap.set("track", 1.3f);
    ap.character(Character::Opamp);
    ap.set("wobble", 0.1038f);
    ap.set("lofiBits", 4.0f);
    ap.set("echoOn", 1.0f);
    ap.set("echoMix", 0.3853f);
    ap.set("echoTime", 0.061f);
    ap.set("echoFeedback", 0.1319f);
    ap.set("echoAge", 0.2864f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbMix", 0.1834f);
    ap.set("reverbDecay", 2.7018f);
    ap.set("reverbDamp", 0.1522f);
    ap.set("reverbPreDelay", 0.0051f);
    ap.set("noise_colour", 1.0f);
    ap.set("noise_attack", 0.0005f);
    ap.set("noise_decay", 0.4818f);
    ap.set("noise_sustain", 0.5519f);
    ap.set("noise_swell", 0.0f);
    ap.set("noise_release", 0.009f);
    ap.set("noise_amDepth", 0.6765f);
    ap.set("noise_volume", 0.0337f);
    return true;
  }
  if (name == "Cathedral") {
    ap.neutralBase();

    // Principal chorus: octaves and fifths only, arriving slowly.
    static const float levels[kNumHarmonics] = {
        1.00f, 0.80f, 0.55f, 0.60f, 0.00f, 0.40f, 0.00f, 0.45f,
        0.00f, 0.00f, 0.00f, 0.28f, 0.00f, 0.00f, 0.00f, 0.30f,
        0.00f, 0.00f, 0.00f, 0.00f, 0.00f, 0.00f, 0.00f, 0.18f,
        0.00f, 0.00f, 0.00f, 0.00f, 0.00f, 0.00f, 0.00f, 0.12f};

    // Scaled so a chord stays off the clipper.
    for (int i = 0; i < kNumHarmonics; ++i)
      ap.osc(params::volumeSuffix, i, 0.62f * levels[i]);

    ap.allOsc(params::attackSuffix, [](int n) { return 0.04 + 0.004 * n; });
    ap.allOsc(params::delaySuffix, [](int n) { return 0.004 * (n - 1); });
    ap.allOsc(params::releaseSuffix, [](int) { return 0.25; });
    ap.allOsc(params::driftSuffix, [](int) { return 3.0; });

    // The pipes stop speaking before the room stops answering.
    ap.allOsc(params::swellSuffix, [](int) { return 0.05; });
    ap.allOsc(params::offLevelSuffix,
              [](int n) { return n >= 12 ? 0.2 : 0.0; });

    ap.fanOut(0.6);

    // Rail, for the odd harmonics of a principal rank.
    ap.character(Character::Rail);

    ap.reverb(0.5f, 9.0f, 0.35f);
    ap.set("clipType", 3.0f); // Limiter
    return true;
  }
  if (name == "Chapel") {
    ap.neutralBase();

    // A small pipe organ in a chapel, on the PD character. The fundamental
    // carries it, with a quiet principal chorus of octaves and fifths that
    // holds under it. The rest of the series falls back quickly to a low
    // sustain and drifts, so it mostly colours the start of a note. Every note
    // plays at the same level whatever the velocity, as on an organ, and
    // aftertouch brings the chorus up. Every partial above the fundamental
    // wavers on a slow random tremolo, as the wind into small pipes does, and
    // is panned hard to one side, as pipes stand across a case. The noise
    // channel gives each note a breath and a short chiff through its string. A
    // short digital echo, the room and the resonator's open strings make the
    // small stone room around it.

    ap.allOsc(params::strikeSuffix, [](int) { return 0.0943; });
    ap.oscTable(params::attackSuffix,
                {0.0157f, 0.0173f, 0.0191f, 0.0196f, 0.0076f, 0.0199f, 0.0068f,
                 0.0171f, 0.0033f, 0.0029f, 0.0026f, 0.0235f, 0.0021f, 0.0019f,
                 0.0017f, 0.0235f, 0.0013f, 0.0012f, 0.0011f, 0.001f, 0.0009f,
                 0.0008f, 0.0007f, 0.0006f, 0.0005f, 0.0005f, 0.0004f, 0.0004f,
                 0.0004f, 0.0003f, 0.0003f, 0.0003f});
    ap.oscTable(params::decaySuffix,
                {0.6897f, 0.71f, 0.733f, 0.6322f, 0.3508f, 0.6303f, 0.3477f,
                 0.522f, 0.0109f, 0.0104f, 0.0099f, 0.62f, 0.009f, 0.0086f,
                 0.0082f, 0.6546f, 0.0075f, 0.0071f, 0.0068f, 0.0065f, 0.0062f,
                 0.0059f, 0.0057f, 0.0054f, 0.0052f, 0.0049f, 0.0047f, 0.0045f,
                 0.0043f, 0.0041f, 0.0039f, 0.0037f});
    ap.oscTable(params::sustainSuffix,
                {0.7638f, 0.4986f, 0.4963f, 0.5004f, 0.3013f, 0.502f, 0.3018f,
                 0.5045f, 0.1383f, 0.1389f, 0.1395f, 0.4987f, 0.1407f, 0.1413f,
                 0.1419f, 0.4999f, 0.143f, 0.1436f, 0.1442f, 0.1448f, 0.1454f,
                 0.146f, 0.1466f, 0.1472f, 0.1478f, 0.1484f, 0.149f, 0.1496f,
                 0.1502f, 0.1508f, 0.1514f, 0.152f});
    ap.oscTable(params::swellSuffix,
                {0.0028f, 0.0022f, 0.0019f, 0.0018f, 0.0017f, 0.0017f, 0.0017f,
                 0.0017f, 0.0004f, 0.0004f, 0.0004f, 0.0022f, 0.0004f, 0.0004f,
                 0.0004f, 0.0018f, 0.0004f, 0.0004f, 0.0004f, 0.0004f, 0.0004f,
                 0.0004f, 0.0004f, 0.0004f, 0.0004f, 0.0004f, 0.0004f, 0.0004f,
                 0.0004f, 0.0004f, 0.0004f, 0.0004f});
    ap.oscTable(params::offLevelSuffix,
                {1.0f, 0.7976f, 0.8034f, 0.7987f, 1.0f, 0.8811f, 1.0f, 0.8638f,
                 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                 1.0f, 1.0f, 1.0f, 1.0f});
    ap.oscTable(params::releaseSuffix,
                {0.0617f, 0.0617f, 0.0617f, 0.0617f, 0.0578f, 0.0617f, 0.0559f,
                 0.0617f, 0.0148f, 0.0148f, 0.0148f, 0.0714f, 0.0148f, 0.0148f,
                 0.0148f, 0.0658f, 0.0148f, 0.0148f, 0.0148f, 0.0148f, 0.0148f,
                 0.0148f, 0.0148f, 0.0148f, 0.0148f, 0.0148f, 0.0148f, 0.0148f,
                 0.0148f, 0.0148f, 0.0148f, 0.0148f});
    ap.allOsc(params::amShapeSuffix, [](int) { return 6.0; });
    ap.oscTable(params::amRateSuffix,
                {1.7921f, 2.2614f, 1.8788f, 3.8385f, 3.7919f, 2.062f, 4.2696f,
                 3.0844f, 1.2021f, 1.2977f, 1.401f, 1.5125f, 1.6329f, 1.7628f,
                 1.9031f, 2.0546f, 2.2181f, 2.3946f, 2.5852f, 2.7909f, 3.013f,
                 3.2528f, 3.5116f, 3.7911f, 4.0928f, 4.4185f, 4.7701f, 5.1497f,
                 5.5595f, 6.002f, 6.4796f, 6.9952f});
    ap.oscTable(params::amDepthSuffix,
                {0.0388f, 0.171f, 0.273f, 0.368f, 0.8986f, 0.5013f, 0.9002f,
                 0.5018f, 1.0f, 1.0f, 1.0f, 0.4984f, 1.0f, 1.0f, 1.0f, 0.5037f,
                 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f});
    ap.allOsc(params::velSuffix, [](int) { return 0.0; });
    ap.oscTable(params::volumeSuffix,
                {1.0f, 0.1398f, 0.0474f, 0.0324f, 0.0056f, 0.013f, 0.004f,
                 0.0097f, 0.02f, 0.018f, 0.0161f, 0.0032f, 0.0131f, 0.0117f,
                 0.0106f, 0.0032f, 0.0085f, 0.0077f, 0.0069f, 0.0062f, 0.0056f,
                 0.005f, 0.0045f, 0.0041f, 0.0036f, 0.0033f, 0.003f, 0.0027f,
                 0.0024f, 0.0021f, 0.0019f, 0.0017f});
    ap.oscTable(params::panSuffix,
                {0.0299f, -0.816f, 0.9584f, 0.9162f, -1.0f, -1.0f, 1.0f, 1.0f,
                 -1.0f, -1.0f, 1.0f, 1.0f, -1.0f, -1.0f, 1.0f, -1.0f, 1.0f,
                 -1.0f, 1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, -1.0f, -1.0f,
                 1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f});
    ap.set("h01_delay", 0.0002f);
    ap.set("h01_keyboard", -0.3832f);
    ap.set("h01_tune", 0.0f);
    ap.set("h02_aftertouch", 0.577f);
    ap.set("h02_delay", 0.0006f);
    ap.set("h02_keyboard", -0.1547f);
    ap.set("h02_tune", 0.0f);
    ap.set("h03_aftertouch", 0.2766f);
    ap.set("h03_delay", 0.0012f);
    ap.set("h03_tune", 0.0f);
    ap.set("h04_aftertouch", 0.4148f);
    ap.set("h04_delay", 0.0018f);
    ap.set("h04_tune", 0.0f);
    ap.set("h05_delay", 0.0025f);
    ap.set("h06_aftertouch", 0.3697f);
    ap.set("h06_delay", 0.0031f);
    ap.set("h06_keyboard", 0.2906f);
    ap.set("h06_tune", 0.0f);
    ap.set("h07_delay", 0.0041f);
    ap.set("h07_drift", 0.5094f);
    ap.set("h08_aftertouch", 0.4166f);
    ap.set("h08_delay", 0.004f);
    ap.set("h08_keyboard", 0.2859f);
    ap.set("h08_tune", 0.0f);
    ap.set("h09_drift", 8.0302f);
    ap.set("h10_drift", 8.0302f);
    ap.set("h11_drift", 8.0302f);
    ap.set("h12_aftertouch", 0.3959f);
    ap.set("h12_delay", 0.0032f);
    ap.set("h12_drift", 8.0302f);
    ap.set("h12_keyboard", 0.6117f);
    ap.set("h12_tune", 0.0f);
    ap.set("h13_drift", 8.0302f);
    ap.set("h14_drift", 8.0302f);
    ap.set("h15_drift", 8.0302f);
    ap.set("h16_aftertouch", 0.3996f);
    ap.set("h16_delay", 0.0096f);
    ap.set("h16_drift", 8.0302f);
    ap.set("h16_keyboard", 0.6129f);
    ap.set("h16_tune", 0.0f);
    ap.set("h17_drift", 8.0302f);
    ap.set("h18_drift", 8.0302f);
    ap.set("h19_drift", 8.0302f);
    ap.set("h20_drift", 8.0302f);
    ap.set("h21_drift", 8.0302f);
    ap.set("h22_drift", 8.0302f);
    ap.set("h23_drift", 8.0302f);
    ap.set("h24_drift", 8.0302f);
    ap.set("h25_drift", 8.0302f);
    ap.set("h26_drift", 8.0302f);
    ap.set("h27_drift", 8.0302f);
    ap.set("h28_drift", 8.0302f);
    ap.set("h29_drift", 8.0302f);
    ap.set("h30_drift", 8.0302f);
    ap.set("h31_drift", 8.0302f);
    ap.set("h32_drift", 8.0302f);
    ap.set("character", 8.0f);
    ap.set("echoAge", 0.08f);
    ap.set("echoFeedback", 0.7094f);
    ap.set("echoMix", 0.1041f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.043f);
    ap.set("echoType", 2.0f);
    ap.set("masterGain", -9.0f);
    ap.set("noise_aftertouch", 0.1277f);
    ap.set("noise_amDepth", 0.4556f);
    ap.set("noise_amRate", 5.7517f);
    ap.set("noise_amShape", 6.0f);
    ap.set("noise_attack", 0.0085f);
    ap.set("noise_colour", 0.092f);
    ap.set("noise_decay", 0.0353f);
    ap.set("noise_keyboard", 0.3527f);
    ap.set("noise_offLevel", 1.0f);
    ap.set("noise_release", 0.0168f);
    ap.set("noise_strike", 0.2885f);
    ap.set("noise_string", 0.4087f);
    ap.set("noise_stringDamp", 1.0f);
    ap.set("noise_stringDecay", 0.0577f);
    ap.set("noise_stringPoint", 0.9891f);
    ap.set("noise_sustain", 0.1506f);
    ap.set("noise_swell", 0.0081f);
    ap.set("noise_vel", 0.0f);
    ap.set("noise_volume", 0.0769f);
    ap.set("resonatorDamp", 0.1257f);
    ap.set("resonatorDecay", 0.2868f);
    ap.set("resonatorMix", 0.2194f);
    ap.set("resonatorMode", 2.0f);
    ap.set("reverbDamp", 0.0731f);
    ap.set("reverbDecay", 1.2976f);
    ap.set("reverbMix", 0.2593f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0402f);
    ap.set("track", 3.5f);
    return true;
  }
  if (name == "Coil Piano") {
    ap.neutralBase();

    // An electric piano on Coil. The fundamental leads, with the other
    // partials a quarter of its level and panned left and right in pairs.
    // Each is struck and dies away with nothing held, the higher ones sooner.
    // The higher ones follow velocity more, so hard notes are brighter. The vibrato and the
    // drift grow up the series, the series is stretched a little, and every
    // partial wavers in level together. The mod wheel brightens it and
    // brings in the noise channel's struck string as an attack. Through the
    // resonator on Piano, the echo, the room and the cassette.

    ap.oscTable(params::pmRateSuffix,
                {4.934f, 5.1067f, 5.291f, 5.4822f, 5.6802f, 5.8854f, 6.098f,
                 6.3184f, 6.5465f, 6.7831f, 7.028f, 7.2819f, 7.5451f, 7.8175f,
                 8.1f, 8.3924f, 8.6959f, 9.0098f, 9.3354f, 9.6725f, 10.022f,
                 10.3841f, 10.7591f, 11.1479f, 11.5503f, 11.9677f, 12.4001f,
                 12.8481f, 13.312f, 13.7931f, 14.291f, 14.8075f});
    ap.oscTable(params::pmDepthSuffix,
                {0.0015f, 0.0504f, 0.1055f, 0.1657f, 0.2315f, 0.3034f, 0.3819f,
                 0.4678f, 0.5616f, 0.6641f, 0.7761f, 0.8985f, 1.0323f, 1.1785f,
                 1.3382f, 1.5128f, 1.7035f, 1.9119f, 2.1397f, 2.3886f, 2.6606f,
                 2.9578f, 3.2826f, 3.6375f, 4.0254f, 4.4492f, 4.9124f, 5.4185f,
                 5.9715f, 6.5759f, 7.2363f, 7.9579f});
    ap.oscTable(params::driftSuffix,
                {1.0192f, 1.1499f, 1.2851f, 1.425f, 1.5698f, 1.7195f, 1.8743f,
                 2.0346f, 2.2003f, 2.3718f, 2.5492f, 2.7327f, 2.9225f, 3.1189f,
                 3.3221f, 3.5323f, 3.7497f, 3.9746f, 4.2073f, 4.448f, 4.6971f,
                 4.9547f, 5.2212f, 5.4969f, 5.7821f, 6.0772f, 6.3824f, 6.6982f,
                 7.0248f, 7.3628f, 7.7123f, 8.0626f});
    ap.allOsc(params::strikeSuffix, [](int) { return 0.5672; });
    ap.allOsc(params::attackSuffix, [](int) { return 0.0002; });
    ap.oscTable(params::decaySuffix,
                {3.0288f, 2.606f, 2.2424f, 1.9294f, 1.6602f, 1.4285f, 1.2291f,
                 1.0575f, 0.91f, 0.783f, 0.6737f, 0.5797f, 0.4988f, 0.4292f,
                 0.3693f, 0.3178f, 0.2734f, 0.2352f, 0.2024f, 0.1742f, 0.1499f,
                 0.1289f, 0.111f, 0.0955f, 0.0821f, 0.0707f, 0.0608f, 0.0523f,
                 0.045f, 0.0387f, 0.0333f, 0.0288f});
    ap.allOsc(params::sustainSuffix, [](int) { return 0.0; });
    ap.oscTable(params::releaseSuffix,
                {0.5174f, 0.4523f, 0.3954f, 0.3456f, 0.3021f, 0.2641f, 0.2309f,
                 0.2018f, 0.1764f, 0.1542f, 0.1348f, 0.1178f, 0.103f, 0.09f,
                 0.0787f, 0.0688f, 0.0602f, 0.0526f, 0.046f, 0.0402f, 0.0351f,
                 0.0307f, 0.0268f, 0.0235f, 0.0205f, 0.0179f, 0.0157f, 0.0137f,
                 0.012f, 0.0105f, 0.0092f, 0.008f});
    ap.allOsc(params::amRateSuffix, [](int) { return 5.4516; });
    ap.allOsc(params::amDepthSuffix, [](int) { return 0.4811; });
    ap.oscTable(params::velSuffix,
                {0.0474f, 0.2947f, 0.3255f, 0.3563f, 0.3871f, 0.4179f, 0.4487f,
                 0.4795f, 0.5103f, 0.5411f, 0.5719f, 0.6027f, 0.6336f, 0.6644f,
                 0.6952f, 0.726f, 0.7568f, 0.7876f, 0.8184f, 0.8492f, 0.88f,
                 0.9109f, 0.9416f, 0.9725f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                 1.0f, 1.0f});
    ap.oscTable(params::atSuffix,
                {0.1126f, 0.119f, 0.1256f, 0.1321f, 0.1386f, 0.1451f, 0.1516f,
                 0.1581f, 0.1646f, 0.1712f, 0.1777f, 0.1842f, 0.1907f, 0.1972f,
                 0.2037f, 0.2103f, 0.2168f, 0.2233f, 0.2298f, 0.2363f, 0.2428f,
                 0.2494f, 0.2559f, 0.2624f, 0.2689f, 0.2754f, 0.2819f, 0.2884f,
                 0.295f, 0.3015f, 0.308f, 0.3145f});
    ap.oscTable(params::keySuffix,
                {0.0006f, 0.0205f, 0.041f, 0.0615f, 0.0819f, 0.1024f, 0.1229f,
                 0.1434f, 0.1639f, 0.1844f, 0.2049f, 0.2254f, 0.2459f, 0.2663f,
                 0.2868f, 0.3073f, 0.3278f, 0.3483f, 0.3688f, 0.3893f, 0.4098f,
                 0.4303f, 0.4507f, 0.4712f, 0.4917f, 0.5122f, 0.5327f, 0.5532f,
                 0.5737f, 0.5942f, 0.6146f, 0.6351f});
    ap.oscTable(params::volumeSuffix,
                {1.0f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f,
                 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f,
                 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f,
                 0.25f, 0.25f, 0.25f, 0.25f, 0.25f});
    ap.set("h02_pan", -1.0f);
    ap.set("h03_pan", 1.0f);
    ap.set("h04_pan", 1.0f);
    ap.set("h05_pan", -1.0f);
    ap.set("h06_pan", -1.0f);
    ap.set("h07_pan", 1.0f);
    ap.set("h08_pan", 0.9158f);
    ap.set("h09_pan", -1.0f);
    ap.set("h10_pan", -1.0f);
    ap.set("h11_pan", 1.0f);
    ap.set("h12_pan", 1.0f);
    ap.set("h13_pan", -1.0f);
    ap.set("h14_pan", -1.0f);
    ap.set("h15_pan", 1.0f);
    ap.set("h16_pan", 1.0f);
    ap.set("h17_pan", -1.0f);
    ap.set("h18_pan", -1.0f);
    ap.set("h19_pan", 1.0f);
    ap.set("h20_pan", 1.0f);
    ap.set("h21_pan", -1.0f);
    ap.set("h22_pan", -1.0f);
    ap.set("h23_pan", 1.0f);
    ap.set("h24_pan", 1.0f);
    ap.set("h25_pan", -1.0f);
    ap.set("h26_pan", -1.0f);
    ap.set("h27_pan", 1.0f);
    ap.set("h28_pan", 1.0f);
    ap.set("h29_pan", -1.0f);
    ap.set("h30_pan", -1.0f);
    ap.set("h31_pan", 1.0f);
    ap.set("amInPhase", 1.0f);
    ap.set("character", 13.0f);
    ap.set("clipType", 6.0f); // Cassette
    ap.set("echoAge", 0.552f);
    ap.set("echoFeedback", 0.7157f);
    ap.set("echoMix", 0.1178f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.1338f);
    ap.set("macro1_row", 15.0f);
    ap.set("macro1_scope", 16.0f);
    ap.set("macro2_colour", 6.0f);
    ap.set("macro2_row", 4.0f);
    ap.set("macro3_row", 5.0f);
    ap.set("masterGain", -6.0f);
    ap.set("noise_aftertouch", 0.5154f);
    ap.set("noise_amDepth", 0.6426f);
    ap.set("noise_amRate", 5.4455f);
    ap.set("noise_attack", 0.0002f);
    ap.set("noise_colour", 0.338f);
    ap.set("noise_decay", 0.0281f);
    ap.set("noise_keyboard", 0.7031f);
    ap.set("noise_strike", 0.6855f);
    ap.set("noise_string", 1.0f);
    ap.set("noise_stringDamp", 0.2561f);
    ap.set("noise_stringDecay", 4.9042f);
    ap.set("noise_stringPoint", 1.0f);
    ap.set("noise_sustain", 0.0f);
    ap.set("noise_vel", 1.0f);
    ap.set("resonatorDamp", 0.0908f);
    ap.set("resonatorDecay", 6.514f);
    ap.set("resonatorMix", 0.449f);
    ap.set("resonatorMode", 1.0f); // Piano
    ap.set("reverbDamp", 0.0898f);
    ap.set("reverbDecay", 1.7382f);
    ap.set("reverbMix", 0.1626f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.009f);
    ap.set("stretch", 9.3951f);
    ap.set("track", 1.7f);
    ap.set("wobble", 0.085f);
    return true;
  }
  if (name == "Combo Organ") {
    ap.neutralBase();

    // A transistor combo organ on Combo, with one vibrato for the whole
    // keyboard, the wheel or aftertouch bringing in the upper partials, and a
    // key click from the envelopes and the noise channel.
    ap.allOsc(params::tuneSuffix, [](int) { return 0.0; });
    ap.allOsc(params::pmRateSuffix, [](int) { return 6.6369; });
    ap.allOsc(params::pmDepthSuffix, [](int) { return 28.1435; });
    ap.allOsc(params::driftSuffix, [](int) { return 0.3285; });
    ap.oscTable(params::strikeSuffix,
                {0.003f, 0.003f, -0.0003f, 0.003f, 0.003f, 0.003f, 0.003f,
                 0.003f, 0.003f, 0.003f, 0.003f, 0.003f, 0.003f, 0.003f, 0.003f,
                 0.003f, 0.003f, 0.003f, 0.003f, 0.003f, 0.003f, 0.003f, 0.003f,
                 0.003f, 0.003f, 0.003f, 0.003f, 0.003f, 0.003f, 0.003f, 0.003f,
                 0.003f});
    ap.oscTable(params::attackSuffix,
                {0.0005f, 0.0004f, 0.0003f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 -1.0f, -0.1703f, -0.1703f, -0.1703f, -0.1703f, -0.1703f,
                 -0.1703f, -0.1703f, -0.1703f, -0.1703f, -0.1703f, -0.1703f,
                 -0.1703f, -0.1703f, -0.1703f, -0.1703f, -0.1703f, -0.1703f,
                 -0.1703f, -0.1703f, -0.1703f, -0.1703f, -0.1703f, -0.1703f,
                 -0.1703f});
    ap.oscTable(params::decaySuffix,
                {0.0091f, 0.0083f, 0.0076f, 0.0064f, 0.0056f, 0.0041f, 0.0033f,
                 0.0024f, 0.0091f, 0.0091f, 0.0091f, 0.0091f, 0.0091f, 0.0091f,
                 0.0091f, 0.0091f, 0.0091f, 0.0091f, 0.0091f, 0.0091f, 0.0091f,
                 0.0091f, 0.0091f, 0.0091f, 0.0091f, 0.0091f, 0.0091f, 0.0091f,
                 0.0091f, 0.0091f, 0.0091f, 0.0091f});
    ap.oscTable(params::sustainSuffix,
                {0.8512f, 0.8435f, 0.8435f, 0.8512f, 0.8449f, 0.8521f, 0.8463f,
                 0.8456f, 0.9962f, 0.9962f, 0.9962f, 0.9962f, 0.9962f, 0.9962f,
                 0.9962f, 0.9962f, 0.9962f, 0.9962f, 0.9962f, 0.9962f, 0.9962f,
                 0.9962f, 0.9962f, 0.9962f, 0.9962f, 0.9962f, 0.9962f, 0.9962f,
                 0.9962f, 0.9962f, 0.9962f, 0.9962f});
    ap.oscTable(params::offLevelSuffix,
                {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.2512f,
                 0.2512f, 0.2512f, 0.2512f, 0.2512f, 0.2512f, 0.2512f, 0.2512f,
                 0.2512f, 0.2512f, 0.2512f, 0.2512f, 0.2512f, 0.2512f, 0.2512f,
                 0.2512f, 0.2512f, 0.2512f, 0.2512f, 0.2512f, 0.2512f, 0.2512f,
                 0.2512f, 0.2512f});
    ap.oscTable(params::releaseSuffix,
                {0.0154f, 0.0099f, 0.0085f, 0.0077f, 0.0075f, 0.0075f, 0.003f,
                 0.0026f, 0.002f, 0.002f, 0.002f, 0.002f, 0.002f, 0.002f,
                 0.002f, 0.002f, 0.002f, 0.002f, 0.002f, 0.002f, 0.002f, 0.002f,
                 0.002f, 0.002f, 0.002f, 0.002f, 0.002f, 0.002f, 0.002f, 0.002f,
                 0.002f, 0.002f});
    ap.allOsc(params::amShapeSuffix, [](int) { return 6.0; });
    ap.oscTable(params::amDepthSuffix,
                {0.0222f, 0.0324f, 0.0354f, 0.0324f, 0.0292f, 0.0354f, 0.0354f,
                 0.0304f, 0.0354f, 0.0354f, 0.0354f, 0.0354f, 0.0354f, 0.0354f,
                 0.0354f, 0.0354f, 0.0354f, 0.0354f, 0.0354f, 0.0354f, 0.0354f,
                 0.0354f, 0.0354f, 0.0354f, 0.0354f, 0.0354f, 0.0354f, 0.0354f,
                 0.0354f, 0.0354f, 0.0354f, 0.0354f});
    ap.allOsc(params::velSuffix, [](int) { return 0.0005; });
    ap.oscTable(params::atSuffix,
                {-0.0033f, 0.6455f, 0.5988f, 0.498f, 0.0996f, 0.3967f, 0.0979f,
                 0.2953f, -0.0029f, -0.0029f, -0.0029f, -0.0029f, -0.0029f,
                 -0.0029f, -0.0029f, -0.0029f, -0.0029f, -0.0029f, -0.0029f,
                 -0.0029f, -0.0029f, -0.0029f, -0.0029f, -0.0029f, -0.0029f,
                 -0.0029f, -0.0029f, -0.0029f, -0.0029f, -0.0029f, -0.0029f,
                 -0.0029f});
    ap.set("h01_amRate", 3.1489f);
    ap.set("h01_swell", 0.0041f);
    ap.set("h01_volume", 1.0f);
    ap.set("h02_amRate", 5.2755f);
    ap.set("h02_delay", 0.0071f);
    ap.set("h02_swell", 0.0062f);
    ap.set("h02_volume", 0.126f);
    ap.set("h03_amRate", 3.4263f);
    ap.set("h03_delay", 0.0121f);
    ap.set("h03_swell", 0.0047f);
    ap.set("h03_volume", 0.0251f);
    ap.set("h04_amRate", 4.6588f);
    ap.set("h04_swell", 0.0053f);
    ap.set("h04_volume", 0.0071f);
    ap.set("h05_amRate", 2.9626f);
    ap.set("h05_delay", 0.0018f);
    ap.set("h05_swell", 0.0055f);
    ap.set("h06_amRate", 4.6479f);
    ap.set("h06_delay", 0.0107f);
    ap.set("h06_swell", 0.0035f);
    ap.set("h07_amRate", 3.7195f);
    ap.set("h07_delay", 0.0142f);
    ap.set("h07_swell", 0.0061f);
    ap.set("h08_amRate", 4.1823f);
    ap.set("h08_delay", 0.0122f);
    ap.set("h08_swell", 0.0047f);
    ap.set("h08_volume", 0.005f);
    ap.set("character", 11.0f);
    ap.set("clipType", 2.0f); // Asymmetric
    ap.set("echoAge", 0.2867f);
    ap.set("echoFeedback", 0.5046f);
    ap.set("echoMix", 0.2133f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.1117f);
    ap.set("echoType", 1.0f);
    ap.set("masterGain", -13.1f);
    ap.set("noise_aftertouch", 0.2232f);
    ap.set("noise_amDepth", 0.484f);
    ap.set("noise_amRate", 1.0974f);
    ap.set("noise_amShape", 6.0f);
    ap.set("noise_attack", 0.0009f);
    ap.set("noise_colour", 0.1122f);
    ap.set("noise_decay", 0.0202f);
    ap.set("noise_offLevel", 0.4763f);
    ap.set("noise_release", 0.0095f);
    ap.set("noise_strike", 0.382f);
    ap.set("noise_string", 0.0248f);
    ap.set("noise_stringDamp", 1.0f);
    ap.set("noise_stringDecay", 0.05f);
    ap.set("noise_stringPoint", 0.0f);
    ap.set("noise_sustain", 0.0f);
    ap.set("noise_swell", 0.0064f);
    ap.set("noise_vel", -0.0661f);
    ap.set("noise_volume", 0.2221f);
    ap.set("pmInPhase", 1.0f);
    ap.set("reverbDamp", 0.0694f);
    ap.set("reverbDecay", 3.0239f);
    ap.set("reverbMix", 0.0491f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0011f);
    ap.set("reverbType", 2.0f);
    ap.set("wobble", 0.0507f);
    return true;
  }
  if (name == "DigiLog") {
    ap.neutralBase();

    // A digital instrument through worn analogue gear. Envelope delays climb
    // up the series, so it opens in steps like a filter, through a 16 kHz
    // 8-bit converter and a high-feedback echo.

    ap.oscTable(params::pmRateSuffix,
                {1.2239f, 1.3432f, 1.4753f, 1.6203f, 1.6266f, 1.6328f, 1.6391f,
                 1.6454f, 1.6517f, 1.6581f, 1.6644f, 1.6708f, 1.6772f, 1.6837f,
                 1.6901f, 1.6966f, 1.7032f, 1.7097f, 1.7163f, 1.7229f, 1.7295f,
                 1.7361f, 1.7428f, 1.7495f, 1.7562f, 1.7629f, 1.7697f, 1.7765f,
                 1.7833f, 1.7902f, 1.7971f, 1.8027f});
    ap.oscTable(params::pmDepthSuffix,
                {2.2198f, 2.5433f, 2.8887f, 3.252f, 3.6339f, 4.0354f, 4.4577f,
                 4.9017f, 5.3685f, 5.8594f, 6.3755f, 6.9182f, 7.4888f, 8.0889f,
                 8.7198f, 9.3831f, 10.0808f, 10.8142f, 11.5855f, 12.3963f,
                 13.2491f, 14.1456f, 15.0882f, 16.0794f, 17.1217f, 18.2177f,
                 19.3701f, 20.5819f, 21.8559f, 23.1956f, 24.6042f, 26.0618f});
    ap.oscTable(params::driftSuffix,
                {0.8449f, 0.8787f, 0.9131f, 0.9478f, 0.9828f, 1.0182f, 1.0538f,
                 1.0899f, 1.1262f, 1.1629f, 1.2f, 1.2374f, 1.2751f, 1.3132f,
                 1.3517f, 1.3905f, 1.4297f, 1.4693f, 1.5092f, 1.5495f, 1.5902f,
                 1.6313f, 1.6728f, 1.7146f, 1.7569f, 1.7995f, 1.8426f, 1.886f,
                 1.9299f, 1.9741f, 2.0188f, 2.0459f});
    ap.oscTable(params::delaySuffix,
                {0.0001f, 0.002f, 0.0044f, 0.0074f, 0.0111f, 0.0155f, 0.0211f,
                 0.0278f, 0.0361f, 0.0463f, 0.0589f, 0.0743f, 0.0931f, 0.1163f,
                 0.1447f, 0.1797f, 0.2225f, 0.2751f, 0.3397f, 0.419f, 0.5164f,
                 0.6359f, 0.7825f, 0.9626f, 1.1836f, 1.455f, 1.7881f, 2.197f,
                 2.6989f, 3.3151f, 4.0715f, 5.0f});
    ap.oscTable(params::attackSuffix,
                {0.0228f, 0.0199f, 0.0173f, 0.0151f, 0.0132f, 0.0115f, 0.01f,
                 0.0087f, 0.0076f, 0.0066f, 0.0057f, 0.005f, 0.0044f, 0.0038f,
                 0.0033f, 0.0029f, 0.0025f, 0.0022f, 0.0019f, 0.0017f, 0.0014f,
                 0.0013f, 0.0011f, 0.001f, 0.0008f, 0.0007f, 0.0006f, 0.0006f,
                 0.0005f, 0.0004f, 0.0004f, 0.0003f});
    ap.allOsc(params::decaySuffix, [](int) { return 0.278; });
    ap.oscTable(params::sustainSuffix,
                {0.7177f, 0.6958f, 0.6739f, 0.652f, 0.6301f, 0.6082f, 0.5863f,
                 0.5644f, 0.5425f, 0.5207f, 0.4988f, 0.4769f, 0.455f, 0.4331f,
                 0.4112f, 0.3893f, 0.3674f, 0.3455f, 0.3236f, 0.3017f, 0.2798f,
                 0.2579f, 0.236f, 0.2141f, 0.1922f, 0.1703f, 0.1484f, 0.1265f,
                 0.1047f, 0.0828f, 0.0609f, 0.0396f});
    ap.oscTable(params::swellSuffix,
                {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0004f,
                 0.0009f, 0.0015f});
    ap.oscTable(params::releaseSuffix,
                {0.681f, 0.5768f, 0.4885f, 0.4138f, 0.3504f, 0.2968f, 0.2514f,
                 0.2129f, 0.1803f, 0.1527f, 0.1294f, 0.1096f, 0.0928f, 0.0786f,
                 0.0666f, 0.0564f, 0.0477f, 0.0404f, 0.0343f, 0.029f, 0.0246f,
                 0.0208f, 0.0176f, 0.0149f, 0.0126f, 0.0107f, 0.0091f, 0.0077f,
                 0.0065f, 0.0055f, 0.0047f, 0.004f});
    ap.oscTable(params::amRateSuffix,
                {0.455f, 0.4903f, 0.5284f, 0.5694f, 0.6136f, 0.6613f, 0.7126f,
                 0.768f, 0.8276f, 0.8919f, 0.9611f, 1.0358f, 1.1162f, 1.2029f,
                 1.2963f, 1.397f, 1.5055f, 1.6224f, 1.7484f, 1.8842f, 2.0305f,
                 2.1882f, 2.3582f, 2.5413f, 2.7387f, 2.9514f, 3.1806f, 3.4276f,
                 3.6938f, 3.9806f, 4.2898f, 4.6129f});
    ap.oscTable(params::amDepthSuffix,
                {0.5523f, 0.5572f, 0.5623f, 0.5673f, 0.5723f, 0.5774f, 0.5824f,
                 0.5875f, 0.5925f, 0.5976f, 0.6026f, 0.6077f, 0.6127f, 0.6178f,
                 0.6228f, 0.6279f, 0.6329f, 0.638f, 0.643f, 0.6481f, 0.6531f,
                 0.6581f, 0.6632f, 0.6682f, 0.6733f, 0.6783f, 0.6834f, 0.6884f,
                 0.6935f, 0.6985f, 0.7036f, 0.7086f});
  ap.oscTable(params::velSuffix,
              {0.3366f, 0.3491f, 0.3622f, 0.3756f, 0.3895f, 0.4039f, 0.4187f,
               0.4341f, 0.4501f, 0.4666f, 0.4838f, 0.5017f, 0.5204f, 0.5399f,
               0.5604f, 0.5705f, 0.5731f, 0.5757f, 0.5784f, 0.581f,  0.5836f,
               0.5863f, 0.589f,  0.5917f, 0.5944f, 0.5972f, 0.5999f, 0.6027f,
               0.6055f, 0.6083f, 0.6111f, 0.6139f});
    ap.allOsc(params::volumeSuffix, [](int) { return 1.0; });
    ap.set("h02_pan", 0.2531f);
    ap.set("h03_pan", -0.5048f);
    ap.set("h04_pan", 0.7488f);
    ap.set("h05_pan", -1.0f);
    ap.set("h06_pan", 1.0f);
    ap.set("h07_pan", -1.0f);
    ap.set("h08_pan", 1.0f);
    ap.set("h09_pan", -1.0f);
    ap.set("h10_pan", 1.0f);
    ap.set("h11_pan", -1.0f);
    ap.set("h12_pan", 1.0f);
    ap.set("h13_pan", -1.0f);
    ap.set("h14_pan", 1.0f);
    ap.set("h15_pan", -1.0f);
    ap.set("h16_pan", 1.0f);
    ap.set("h17_pan", -1.0f);
    ap.set("h18_pan", 1.0f);
    ap.set("h19_pan", -1.0f);
    ap.set("h20_pan", 1.0f);
    ap.set("h21_pan", -1.0f);
    ap.set("h22_pan", 1.0f);
    ap.set("h23_pan", -1.0f);
    ap.set("h24_pan", 1.0f);
    ap.set("h25_pan", -1.0f);
    ap.set("h26_pan", 1.0f);
    ap.set("h27_pan", -1.0f);
    ap.set("h28_pan", 1.0f);
    ap.set("h29_pan", -1.0f);
    ap.set("h30_pan", 1.0f);
    ap.set("h31_pan", -1.0f);
    ap.set("h32_pan", 1.0f);
    ap.set("echoAge", 0.6872f);
    ap.set("echoFeedback", 0.95f);
    ap.set("echoMix", 0.2348f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.1882f);
    ap.set("lofiBits", 4.0f);
    ap.set("lofiRate", 3.0f);
    ap.set("masterGain", -16.0f);
    ap.set("noise_amDepth", 1.0f);
    ap.set("noise_amRate", 11.6296f);
    ap.set("noise_attack", 2.5622f);
    ap.set("noise_colour", 0.4131f);
    ap.set("noise_decay", 4.1039f);
    ap.set("noise_release", 3.5761f);
    ap.set("noise_sustain", 0.0388f);
    ap.set("noise_swell", 0.0045f);
    ap.set("noise_vel", 0.4374f);
    ap.set("noise_volume", 0.3251f);
    ap.set("reverbDamp", 0.0214f);
    ap.set("reverbDecay", 3.9958f);
    ap.set("reverbMix", 0.3029f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0528f);
    ap.set("stretch", 29.8091f);
    ap.set("track", 3.0f);
    ap.character(Character::Opamp);
    ap.set("wobble", 0.1476f);
    return true;
  }
  if (name == "Digital Bass") {
    ap.neutralBase();

    // A bass between an FM bass and a bass guitar in an old sampler: the
    // root modulating itself, the converter at 8 kHz and 10 bits, and a
    // plucked string on the noise channel.
    ap.oscTable(params::driftSuffix,
                {0.3849f, 3.1019f, 0.5105f, 0.5612f, 0.6128f, 0.6651f, 0.7183f,
                 0.7723f, 0.8271f, 0.8827f, 0.9393f, 0.9967f, 1.0549f, 1.1141f,
                 1.1743f, 1.2353f, 1.2973f, 1.3602f, 1.4241f, 1.489f, 1.555f,
                 1.6219f, 1.6899f, 1.7589f, 1.829f, 1.9001f, 1.9724f, 2.0458f,
                 2.1203f, 2.196f, 2.2729f, 2.3509f});
    ap.oscTable(params::strikeSuffix,
                {0.7202f, 0.7776f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                 1.0f, 1.0f, 1.0f});
    ap.oscTable(params::attackSuffix,
                {0.0002f, 0.0004f, 0.0008f, 0.0009f, 0.0006f, 0.0006f, 0.0006f,
                 0.0006f, 0.0007f, 0.0007f, 0.0007f, 0.0007f, 0.0007f, 0.0007f,
                 0.0007f, 0.0007f, 0.0007f, 0.0007f, 0.0007f, 0.0007f, 0.0007f,
                 0.0007f, 0.0007f, 0.0006f, 0.0006f, 0.0006f, 0.0006f, 0.0006f,
                 0.0006f, 0.0006f, 0.0006f, 0.0006f});
    ap.oscTable(params::decaySuffix,
                {9.2461f, 1.3653f, 0.8383f, 0.7516f, 0.6739f, 0.6042f, 0.5417f,
                 0.4857f, 0.4355f, 0.3905f, 0.3501f, 0.3139f, 0.2815f, 0.2524f,
                 0.2263f, 0.2029f, 0.1819f, 0.1631f, 0.1462f, 0.1311f, 0.1176f,
                 0.1054f, 0.0945f, 0.0847f, 0.076f, 0.0681f, 0.0611f, 0.0548f,
                 0.0491f, 0.044f, 0.0395f, 0.0354f});
    ap.oscTable(params::sustainSuffix,
                {0.0519f, 0.0111f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f});
    ap.oscTable(params::swellSuffix,
                {0.0041f, 0.0042f, 0.0117f, 0.011f, 0.0103f, 0.0097f, 0.0091f,
                 0.0085f, 0.008f, 0.0075f, 0.007f, 0.0066f, 0.0061f, 0.0057f,
                 0.0053f, 0.005f, 0.0046f, 0.0043f, 0.004f, 0.0037f, 0.0034f,
                 0.0031f, 0.0028f, 0.0026f, 0.0024f, 0.0021f, 0.0019f, 0.0017f,
                 0.0015f, 0.0014f, 0.0012f, 0.001f});
    ap.oscTable(params::offLevelSuffix,
                {0.3002f, 0.2434f, 0.5143f, 0.5167f, 0.5191f, 0.5215f, 0.5238f,
                 0.5262f, 0.5286f, 0.531f, 0.5334f, 0.5357f, 0.5381f, 0.5405f,
                 0.5429f, 0.5453f, 0.5477f, 0.55f, 0.5524f, 0.5548f, 0.5572f,
                 0.5596f, 0.5619f, 0.5643f, 0.5667f, 0.5691f, 0.5715f, 0.5739f,
                 0.5762f, 0.5786f, 0.581f, 0.5835f});
    ap.oscTable(params::releaseSuffix,
                {0.0511f, 0.0218f, 0.0042f, 0.0044f, 0.0046f, 0.0048f, 0.0051f,
                 0.0053f, 0.0055f, 0.0058f, 0.0061f, 0.0063f, 0.0066f, 0.0069f,
                 0.0073f, 0.0076f, 0.008f, 0.0083f, 0.0087f, 0.0091f, 0.0095f,
                 0.01f, 0.0104f, 0.0109f, 0.0114f, 0.0119f, 0.0125f, 0.0131f,
                 0.0137f, 0.0143f, 0.015f, 0.0157f});
    ap.allOsc(params::amShapeSuffix, [](int) { return 6.0; });
    ap.oscTable(params::amRateSuffix,
                {6.686f, 6.016f, 4.5584f, 4.6377f, 4.7184f, 4.8005f, 4.884f,
                 4.969f, 5.0555f, 5.1435f, 5.233f, 5.324f, 5.4167f, 5.5109f,
                 5.6068f, 5.7044f, 5.8037f, 5.9047f, 6.0074f, 6.112f, 6.2183f,
                 6.3265f, 6.4366f, 6.5486f, 6.6626f, 6.7785f, 6.8965f, 7.0165f,
                 7.1385f, 7.2628f, 7.3892f, 7.5177f});
    ap.oscTable(params::amDepthSuffix,
                {0.0688f, 0.5052f, 0.9009f, 0.9386f, 0.9117f, 0.9009f, 0.9009f,
                 0.9009f, 0.9009f, 0.9009f, 0.9009f, 0.9009f, 0.9009f, 0.9009f,
                 0.9009f, 0.9009f, 0.9009f, 0.9009f, 0.9009f, 0.9009f, 0.9009f,
                 0.9009f, 0.9009f, 0.9009f, 0.9009f, 0.9009f, 0.9009f, 0.9009f,
                 0.9009f, 0.9009f, 0.9009f, 0.9009f});
    ap.oscTable(params::velSuffix,
                {0.2516f, 0.5656f, 0.734f, 0.7431f, 0.7523f, 0.7615f, 0.7707f,
                 0.7798f, 0.789f, 0.7982f, 0.8074f, 0.8165f, 0.8257f, 0.8349f,
                 0.8441f, 0.8532f, 0.8624f, 0.8716f, 0.8807f, 0.8899f, 0.8991f,
                 0.9083f, 0.9174f, 0.9266f, 0.9358f, 0.945f, 0.9541f, 0.9633f,
                 0.9725f, 0.9817f, 0.9908f, 1.0f});
    ap.oscTable(params::keySuffix,
                {-0.7816f, -0.7606f, -0.7422f, -0.7175f, -0.6928f, -0.6681f,
                 -0.6434f, -0.6188f, -0.5941f, -0.5694f, -0.5447f, -0.52f,
                 -0.4953f, -0.4707f, -0.446f, -0.4213f, -0.3966f, -0.3719f,
                 -0.3472f, -0.3225f, -0.2979f, -0.2732f, -0.2485f, -0.2238f,
                 -0.1991f, -0.1744f, -0.1498f, -0.1251f, -0.1004f, -0.0757f,
                 -0.051f, -0.0263f});
    ap.oscTable(params::volumeSuffix,
                {1.0f, 0.8462f, 0.2835f, 0.2052f, 0.1486f, 0.1076f, 0.0779f,
                 0.0564f, 0.0408f, 0.0296f, 0.0214f, 0.0155f, 0.0112f, 0.0081f,
                 0.0059f, 0.0043f, 0.0031f, 0.0022f, 0.0016f, 0.0012f, 0.0008f,
                 0.0006f, 0.0004f, 0.0003f, 0.0002f, 0.0002f, 0.0001f, 0.0001f,
                 0.0001f, 0.0f, 0.0f, 0.0f});
    ap.set("h01_pmDepth", 146.1021f);
    ap.set("h01_pmShape", 8.0f);
    ap.set("h02_pmDepth", 10.2335f);
    ap.set("h02_pmRate", 1.5462f);
    ap.set("h03_delay", 0.0051f);
    ap.set("h04_delay", 0.0049f);
    ap.set("h05_delay", 0.0047f);
    ap.set("h06_delay", 0.0045f);
    ap.set("h07_delay", 0.0043f);
    ap.set("h08_delay", 0.0041f);
    ap.set("h09_delay", 0.0039f);
    ap.set("h10_delay", 0.0038f);
    ap.set("h11_delay", 0.0036f);
    ap.set("h12_delay", 0.0034f);
    ap.set("h13_delay", 0.0032f);
    ap.set("h14_delay", 0.003f);
    ap.set("h15_delay", 0.0029f);
    ap.set("h16_delay", 0.0027f);
    ap.set("h17_delay", 0.0025f);
    ap.set("h18_delay", 0.0024f);
    ap.set("h19_delay", 0.0022f);
    ap.set("h20_delay", 0.002f);
    ap.set("h21_delay", 0.0019f);
    ap.set("h22_delay", 0.0017f);
    ap.set("h23_delay", 0.0016f);
    ap.set("h24_delay", 0.0014f);
    ap.set("h25_delay", 0.0013f);
    ap.set("h26_delay", 0.0011f);
    ap.set("h27_delay", 0.001f);
    ap.set("h28_delay", 0.0008f);
    ap.set("h29_delay", 0.0007f);
    ap.set("h30_delay", 0.0005f);
    ap.set("h31_delay", 0.0004f);
    ap.set("h32_delay", 0.0003f);
    ap.set("character", 3.0f);
    ap.set("clipType", 8.0f);
    ap.set("echoAge", 0.7656f);
    ap.set("echoFeedback", 0.0966f);
    ap.set("echoMix", 0.0824f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.0919f);
    ap.set("lofiBits", 3.0f);
    ap.set("lofiRate", 5.0f);
    ap.set("masterGain", -3.0f);
    ap.set("noise_amDepth", 0.0363f);
    ap.set("noise_amShape", 6.0f);
    ap.set("noise_attack", 0.0002f);
    ap.set("noise_colour", 0.5023f);
    ap.set("noise_decay", 0.1481f);
    ap.set("noise_keyboard", 0.525f);
    ap.set("noise_offLevel", 0.2454f);
    ap.set("noise_release", 0.0201f);
    ap.set("noise_string", 0.5026f);
    ap.set("noise_stringDamp", 1.0f);
    ap.set("noise_stringDecay", 10.0f);
    ap.set("noise_stringPoint", 0.3661f);
    ap.set("noise_sustain", 0.0085f);
    ap.set("noise_swell", 0.0074f);
    ap.set("noise_vel", 1.0f);
    ap.set("noise_volume", 0.844f);
    ap.set("reverbDamp", 0.5818f);
    ap.set("reverbDecay", 0.2f);
    ap.set("reverbMix", 0.1318f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0064f);
    ap.set("stretch", 3.6926f);
    ap.set("track", 4.0f);
    ap.set("wobble", 0.0865f);
    return true;
  }

  if (name == "Dire Dire EP") {
    ap.neutralBase();

    // A soft, round electric piano, with the 13th and 15th partials standing
    // out as the tine. Tracking keeps the top from turning glassy.

    ap.allOsc(params::tuneSuffix, [](int) { return 0.9655; });
    ap.oscTable(params::pmRateSuffix,
                {1.4995f, 2.0553f, 1.1046f, 3.5403f, 1.7097f, 1.75f, 0.7069f,
                 1.0506f, 1.0513f, 1.9392f, 0.9656f, 0.7603f, 1.6567f, 1.4603f,
                 1.8324f, 1.1882f, 1.6998f, 2.3397f, 1.7239f, 1.833f, 0.8004f,
                 2.6916f, 1.5028f, 1.9406f, 1.8941f, 0.6804f, 1.5446f, 1.7461f,
                 2.2189f, 2.3081f, 0.6875f, 1.1212f});
    ap.allOsc(params::pmDepthSuffix, [](int) { return 2.8852; });
    ap.allOsc(params::driftSuffix, [](int) { return 1.4501; });
    ap.oscTable(params::attackSuffix,
                {0.0338f, 0.0293f, 0.251f, 0.2223f, 0.0244f, 0.0158f, 0.0138f,
                 0.0161f, 0.0152f, 0.0139f, 0.0146f, 0.0154f, 0.0328f, 0.0136f,
                 0.0205f, 0.008f, 0.0145f, 0.0136f, 0.0136f, 0.0136f, 0.0136f,
                 0.0136f, 0.0136f, 0.0136f, 0.0136f, 0.0136f, 0.0163f, 0.0136f,
                 0.0136f, 0.0136f, 0.0136f, 0.0119f});
    ap.oscTable(params::decaySuffix,
                {1.587f, 1.4717f, 2.1773f, 1.349f, 2.0845f, 1.587f, 1.5019f,
                 1.251f, 1.2012f, 1.6055f, 1.6102f, 1.6148f, 1.0181f, 1.4717f,
                 0.9171f, 1.2223f, 1.1236f, 1.1074f, 1.648f, 1.6528f, 1.6576f,
                 1.6624f, 1.6672f, 1.6721f, 1.6769f, 1.6818f, 1.6867f, 1.6916f,
                 1.6965f, 1.7014f, 1.7064f, 1.3765f});
    ap.allOsc(params::sustainSuffix, [](int) { return 0.0; });
    ap.oscTable(params::releaseSuffix,
                {0.4193f, 0.4015f, 0.3664f, 0.367f, 0.3357f, 0.3213f, 0.3075f,
                 0.3067f, 0.2817f, 0.2696f, 0.258f, 0.247f, 0.2364f, 0.2262f,
                 0.2165f, 0.2142f, 0.1983f, 0.1898f, 0.1817f, 0.1739f, 0.1664f,
                 0.1593f, 0.1525f, 0.1459f, 0.1397f, 0.1337f, 0.1279f, 0.1225f,
                 0.1172f, 0.1122f, 0.1074f, 0.1045f});
    ap.oscTable(params::amRateSuffix,
                {2.0505f, 0.0739f, 1.6377f, 0.2203f, 0.112f, 5.9227f, 4.7012f,
                 1.6992f, 0.7001f, 3.5127f, 1.4771f, 0.0739f, 0.1476f, 1.5035f,
                 0.9039f, 0.1121f, 0.0739f, 0.4694f, 2.1529f, 0.0739f, 0.0739f,
                 0.3548f, 0.0923f, 2.7419f, 10.3041f, 1.0737f, 3.5348f, 0.0739f,
                 1.3994f, 0.0739f, 0.1197f, 0.1328f});
    ap.oscTable(params::amDepthSuffix,
                {0.5319f, 0.5319f, 0.5827f, 0.5319f, 0.5319f, 0.5827f, 0.5319f,
                 0.5319f, 0.5319f, 0.5319f, 0.5319f, 0.5827f, 0.5319f, 0.5319f,
                 0.5319f, 0.5319f, 0.5319f, 0.5319f, 0.5319f, 0.5319f, 0.5319f,
                 0.5319f, 0.5319f, 0.5827f, 0.5319f, 0.5319f, 0.5319f, 0.5319f,
                 0.5319f, 0.5319f, 0.5319f, 0.5319f});
  ap.oscTable(params::velSuffix,
              {0.3217f, 0.3475f, 0.3821f, 0.3722f, 0.4007f, 0.4133f, 0.4282f,
               0.4349f, 0.4613f, 0.4739f, 0.493f,  0.513f,  0.5339f, 0.552f,
               0.57f,   0.5568f, 0.5764f, 0.578f,  0.579f,  0.5794f, 0.5825f,
               0.5832f, 0.5877f, 0.5907f, 0.5914f, 0.5963f, 0.595f,  0.6012f,
               0.6051f, 0.6081f, 0.6139f, 0.5978f});
    ap.oscTable(params::volumeSuffix,
                {0.9995f, 0.1429f, 0.3142f, 0.2962f, 0.1049f, 0.0767f, 0.0283f,
                 0.0102f, 0.0042f, 0.0039f, 0.0041f, 0.0033f, 0.321f, 0.0066f,
                 0.2578f, 0.0144f, 0.0128f, 0.0114f, 0.0096f, 0.0088f, 0.007f,
                 0.006f, 0.0071f, 0.0116f, 0.0117f, 0.0135f, 0.0148f, 0.011f,
                 0.0098f, 0.0091f, 0.0097f, 0.0228f});
    ap.set("h01_aftertouch", 0.0016f);
    ap.set("h02_pan", 0.2552f);
    ap.set("h03_aftertouch", 0.0016f);
    ap.set("h03_pan", -0.5046f);
    ap.set("h04_pan", 0.7443f);
    ap.set("h05_aftertouch", 0.0015f);
    ap.set("h05_pan", -1.0f);
    ap.set("h06_aftertouch", 0.0014f);
    ap.set("h06_pan", 1.0f);
    ap.set("h07_aftertouch", 0.0014f);
    ap.set("h07_pan", -1.0f);
    ap.set("h08_aftertouch", 0.0013f);
    ap.set("h08_pan", 1.0f);
    ap.set("h09_aftertouch", 0.0013f);
    ap.set("h09_pan", -1.0f);
    ap.set("h10_aftertouch", 0.0012f);
    ap.set("h10_pan", 1.0f);
    ap.set("h11_aftertouch", 0.0012f);
    ap.set("h11_pan", -1.0f);
    ap.set("h12_aftertouch", 0.0011f);
    ap.set("h12_pan", 1.0f);
    ap.set("h13_aftertouch", 0.0011f);
    ap.set("h13_pan", -1.0f);
    ap.set("h14_aftertouch", 0.001f);
    ap.set("h14_pan", -1.0f);
    ap.set("h15_aftertouch", 0.0009f);
    ap.set("h15_pan", 1.0f);
    ap.set("h16_aftertouch", 0.0009f);
    ap.set("h16_pan", 1.0f);
    ap.set("h17_aftertouch", 0.0008f);
    ap.set("h17_pan", -1.0f);
    ap.set("h18_aftertouch", 0.0008f);
    ap.set("h18_pan", 1.0f);
    ap.set("h19_aftertouch", 0.0007f);
    ap.set("h19_pan", -1.0f);
    ap.set("h20_aftertouch", 0.0007f);
    ap.set("h20_pan", 1.0f);
    ap.set("h21_aftertouch", 0.0006f);
    ap.set("h21_pan", -1.0f);
    ap.set("h22_aftertouch", 0.0006f);
    ap.set("h22_pan", 1.0f);
    ap.set("h23_aftertouch", 0.0005f);
    ap.set("h23_pan", -1.0f);
    ap.set("h24_aftertouch", 0.0005f);
    ap.set("h24_pan", 1.0f);
    ap.set("h25_aftertouch", 0.0004f);
    ap.set("h25_pan", -1.0f);
    ap.set("h26_aftertouch", 0.0004f);
    ap.set("h26_pan", 1.0f);
    ap.set("h27_aftertouch", 0.0003f);
    ap.set("h27_pan", -1.0f);
    ap.set("h28_aftertouch", 0.0003f);
    ap.set("h28_pan", 1.0f);
    ap.set("h29_aftertouch", 0.0002f);
    ap.set("h29_pan", -1.0f);
    ap.set("h30_aftertouch", 0.0002f);
    ap.set("h30_pan", 1.0f);
    ap.set("h31_aftertouch", 0.0001f);
    ap.set("h31_pan", -1.0f);
    ap.set("h32_aftertouch", 0.0001f);
    ap.set("h32_pan", -1.0f);
    ap.set("echoAge", 0.3847f);
    ap.set("echoFeedback", 0.1458f);
    ap.set("echoMix", 0.2236f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.0882f);
    ap.set("lofiBits", 1.0f);
    ap.set("masterGain", -4.0f);
    ap.set("noise_attack", 0.0088f);
    ap.set("noise_colour", 0.0f);
    ap.set("noise_decay", 1.6672f);
    ap.set("noise_release", 0.3174f);
    ap.set("noise_sustain", 0.0165f);
    ap.set("noise_vel", 0.5397f);
    ap.set("noise_volume", 0.055f);
    ap.set("reverbDamp", 0.186f);
    ap.set("reverbDecay", 0.473f);
    ap.set("reverbMix", 0.2511f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0132f);
    ap.set("stretch", 7.9525f);
    ap.set("track", 6.0f);
    ap.character(Character::Valve);
    return true;
  }
  if (name == "Distorted Reality") {
    ap.neutralBase();

    // A gritty pad. The upper partials wander in pitch, further the higher
    // they go, through an octave of resonator strings, the converter and an
    // echo held near the point of running away.
    ap.oscTable(params::pmShapeSuffix,
                {8.0f, 40.0f, 40.0f, 7.0f, 7.0f, 7.0f, 7.0f, 7.0f, 7.0f, 7.0f,
                 7.0f, 7.0f, 7.0f, 7.0f, 7.0f, 7.0f, 7.0f, 7.0f, 7.0f, 7.0f,
                 7.0f, 7.0f, 7.0f, 7.0f, 7.0f, 7.0f, 7.0f, 7.0f, 7.0f, 7.0f,
                 7.0f, 7.0f});
    ap.oscTable(params::pmRateSuffix,
                {4.0031f, 3.6945f, 4.2057f, 4.3125f, 4.422f, 4.5342f, 4.6494f,
                 4.7674f, 4.8884f, 5.0126f, 5.1398f, 5.2703f, 5.4041f, 5.5413f,
                 5.682f, 5.8263f, 5.9742f, 6.1259f, 6.2814f, 6.4409f, 6.6045f,
                 6.7721f, 6.9441f, 7.1204f, 7.3012f, 7.4865f, 7.6766f, 7.8715f,
                 8.0714f, 8.2763f, 8.4864f, 8.7019f});
    ap.oscTable(params::pmDepthSuffix,
                {159.4125f, 159.9855f, 158.1871f, 1.5715f, 2.1678f, 2.9324f,
                 3.9124f, 5.1689f, 6.7796f, 8.8444f, 11.4915f, 14.885f,
                 19.2353f, 24.8123f, 31.9619f, 41.1274f, 52.8772f, 67.9401f,
                 87.2503f, 112.0054f, 143.7406f, 184.4242f, 236.5792f,
                 303.4402f, 389.1538f, 499.0365f, 639.9015f, 820.4872f,
                 1051.9921f, 1189.2161f, 1189.2161f, 1189.2161f});
    ap.oscTable(params::driftSuffix,
                {0.6747f, 2.2123f, 2.4711f, 1.1047f, 1.2613f, 1.4242f, 1.5938f,
                 1.7701f, 1.9536f, 2.1446f, 2.3432f, 2.5499f, 2.7649f, 2.9887f,
                 3.2214f, 3.4636f, 3.7156f, 3.9777f, 4.2505f, 4.5343f, 4.8295f,
                 5.1367f, 5.4563f, 5.7889f, 6.1348f, 6.4948f, 6.8693f, 7.2589f,
                 7.6643f, 8.0861f, 8.525f, 8.9816f});
    ap.allOsc(params::strikeSuffix, [](int) { return 0.3844; });
    ap.oscTable(params::delaySuffix,
                {0.0f, 0.0002f, 0.0004f, 0.0006f, 0.0008f, 0.001f, 0.0012f,
                 0.0014f, 0.0017f, 0.0019f, 0.0021f, 0.0024f, 0.0026f, 0.0028f,
                 0.0031f, 0.0034f, 0.0036f, 0.0039f, 0.0042f, 0.0045f, 0.0048f,
                 0.0051f, 0.0054f, 0.0057f, 0.006f, 0.0063f, 0.0066f, 0.007f,
                 0.0073f, 0.0077f, 0.008f, 0.0084f});
    ap.oscTable(params::attackSuffix,
                {0.1507f, 0.9176f, 0.9281f, 0.3696f, 0.3738f, 0.3781f, 0.3824f,
                 0.3867f, 0.3911f, 0.3956f, 0.4001f, 0.4046f, 0.4092f, 0.4139f,
                 0.4186f, 0.4233f, 0.4282f, 0.433f, 0.438f, 0.443f, 0.448f,
                 0.4531f, 0.4582f, 0.4635f, 0.4687f, 0.4741f, 0.4795f, 0.4849f,
                 0.4904f, 0.496f, 0.5017f, 0.5074f});
    ap.oscTable(params::decaySuffix,
                {4.5862f, 8.313f, 8.297f, 3.5f, 3.2894f, 3.0915f, 2.9055f,
                 2.7307f, 2.5664f, 2.412f, 2.2669f, 2.1305f, 2.0023f, 1.8818f,
                 1.7686f, 1.6622f, 1.5622f, 1.4682f, 1.3798f, 1.2968f, 1.2188f,
                 1.1455f, 1.0766f, 1.0118f, 0.9509f, 0.8937f, 0.8399f, 0.7894f,
                 0.7419f, 0.6973f, 0.6553f, 0.6171f});
    ap.oscTable(params::sustainSuffix,
                {0.4028f, 0.3898f, 0.3768f, 0.3638f, 0.3509f, 0.3379f, 0.3249f,
                 0.3119f, 0.2989f, 0.2859f, 0.2729f, 0.2599f, 0.2469f, 0.2339f,
                 0.2209f, 0.2079f, 0.1949f, 0.1819f, 0.1689f, 0.1559f, 0.1429f,
                 0.1299f, 0.117f, 0.104f, 0.091f, 0.078f, 0.065f, 0.052f,
                 0.039f, 0.026f, 0.013f, 0.0004f});
    ap.allOsc(params::releaseSuffix, [](int) { return 0.008; });
    ap.allOsc(params::amShapeSuffix, [](int) { return 6.0; });
    ap.oscTable(params::amRateSuffix,
                {4.0034f, 2.82f, 4.2222f, 4.3379f, 4.4567f, 4.5788f, 4.7043f,
                 4.8332f, 4.9656f, 5.1016f, 5.2414f, 5.385f, 5.5326f, 5.6841f,
                 5.8399f, 5.9999f, 6.1643f, 6.3331f, 6.5067f, 6.6849f, 6.8681f,
                 7.0563f, 7.2496f, 7.4482f, 7.6523f, 7.8619f, 8.0773f, 8.2987f,
                 8.526f, 8.7596f, 8.9996f, 9.2462f});
    ap.oscTable(params::amDepthSuffix,
                {0.001f, 0.5035f, 0.5031f, 0.0968f, 0.129f, 0.1613f, 0.1935f,
                 0.2258f, 0.2581f, 0.2903f, 0.3226f, 0.3548f, 0.3871f, 0.4194f,
                 0.4516f, 0.4839f, 0.5161f, 0.5484f, 0.5806f, 0.6129f, 0.6452f,
                 0.6774f, 0.7097f, 0.7419f, 0.7742f, 0.8065f, 0.8387f, 0.871f,
                 0.9032f, 0.9355f, 0.9677f, 1.0f});
    ap.oscTable(params::velSuffix,
                {0.1223f, 0.1701f, 0.2189f, 0.2678f, 0.3166f, 0.3654f, 0.4142f,
                 0.463f, 0.5118f, 0.5607f, 0.6095f, 0.6583f, 0.7071f, 0.7559f,
                 0.8047f, 0.8536f, 0.9024f, 0.9512f, 1.0f, 1.0f, 1.0f, 1.0f,
                 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f});
    ap.oscTable(params::keySuffix,
                {-0.4107f, 0.409f, 0.409f, 0.3516f, 0.3516f, 0.3516f, 0.3516f,
                 0.3516f, 0.3516f, 0.3516f, 0.3516f, 0.3516f, 0.3516f, 0.3516f,
                 0.3516f, 0.3516f, 0.3516f, 0.3516f, 0.3516f, 0.3516f, 0.3516f,
                 0.3516f, 0.3516f, 0.3516f, 0.3516f, 0.3516f, 0.3516f, 0.3516f,
                 0.3516f, 0.3516f, 0.3516f, 0.3516f});
    ap.oscTable(params::volumeSuffix,
                {1.0f, 0.978f, 0.9873f, 0.766f, 0.7009f, 0.6413f, 0.5868f,
                 0.5369f, 0.4912f, 0.4495f, 0.4113f, 0.3763f, 0.3443f, 0.315f,
                 0.2883f, 0.2637f, 0.2413f, 0.2208f, 0.202f, 0.1849f, 0.1691f,
                 0.1548f, 0.1416f, 0.1296f, 0.1185f, 0.1085f, 0.0992f, 0.0908f,
                 0.0831f, 0.076f, 0.0696f, 0.0737f});
    ap.set("h02_pan", -1.0f);
    ap.set("h03_pan", 1.0f);
    ap.set("h04_pan", -1.0f);
    ap.set("h05_pan", 1.0f);
    ap.set("h06_pan", 1.0f);
    ap.set("h07_pan", -1.0f);
    ap.set("h08_pan", 1.0f);
    ap.set("h09_pan", -1.0f);
    ap.set("h10_pan", -1.0f);
    ap.set("h11_pan", 1.0f);
    ap.set("h12_pan", 1.0f);
    ap.set("h13_pan", -1.0f);
    ap.set("h14_pan", -1.0f);
    ap.set("h15_pan", 1.0f);
    ap.set("h16_pan", 1.0f);
    ap.set("h17_pan", -1.0f);
    ap.set("h18_pan", -1.0f);
    ap.set("h19_pan", 1.0f);
    ap.set("h20_pan", 1.0f);
    ap.set("h21_pan", -1.0f);
    ap.set("h22_pan", -1.0f);
    ap.set("h23_pan", 1.0f);
    ap.set("h24_pan", 1.0f);
    ap.set("h25_pan", -1.0f);
    ap.set("h26_pan", -1.0f);
    ap.set("h27_pan", 1.0f);
    ap.set("h28_pan", 1.0f);
    ap.set("h29_pan", -1.0f);
    ap.set("h30_pan", -1.0f);
    ap.set("h31_pan", 1.0f);
    ap.set("h32_pan", 1.0f);
    ap.set("character", 11.0f);
    ap.set("clipType", 8.0f);
    ap.set("echoAge", 1.0f);
    ap.set("echoFeedback", 0.95f);
    ap.set("echoMix", 0.5484f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.2067f);
    ap.set("echoType", 1.0f);
    ap.set("lofiBits", 4.0f);
    ap.set("lofiRate", 3.0f);
    ap.set("masterGain", -2.1f);
    ap.set("noise_amDepth", 0.4871f);
    ap.set("noise_amRate", 9.4754f);
    ap.set("noise_amShape", 6.0f);
    ap.set("noise_attack", 0.0005f);
    ap.set("noise_colour", 0.3802f);
    ap.set("noise_decay", 1.9402f);
    ap.set("noise_keyboard", 0.5203f);
    ap.set("noise_string", 0.8984f);
    ap.set("noise_stringDamp", 1.0f);
    ap.set("noise_stringDecay", 0.7363f);
    ap.set("noise_stringPoint", 0.4683f);
    ap.set("noise_sustain", 0.4899f);
    ap.set("noise_volume", 0.2214f);
    ap.set("resonatorDamp", 0.1044f);
    ap.set("resonatorDecay", 0.8428f);
    ap.set("resonatorMix", 0.5538f);
    ap.set("resonatorMode", 3.0f);
    ap.set("reverbDamp", 0.0652f);
    ap.set("reverbDecay", 3.4404f);
    ap.set("reverbMix", 0.326f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0114f);
    ap.set("reverbType", 1.0f);
    ap.set("stretch", 10.6824f);
    ap.set("track", 5.7f);
    ap.set("wobble", 0.1425f);
    return true;
  }

  if (name == "Drawbar Organ") {
    ap.neutralBase();

    // Nine drawbars on Wheel, with the key-off stage as a release click.
    ap.oscTable(params::tuneSuffix,
                {0.051f, 0.051f, 0.051f, 0.051f, 0.051f, 0.051f, 0.051f,
                 0.051f, 0.0504f, 0.051f, 0.051f, 0.051f, 0.051f, 0.051f,
                 0.051f, 0.051f, 0.051f, 0.051f, 0.051f, 0.051f, 0.051f,
                 0.051f, 0.051f, 0.051f, 0.051f, 0.051f, 0.051f, 0.051f,
                 0.051f, 0.051f, 0.051f, 0.051f});
    ap.oscTable(params::pmRateSuffix,
                {0.1924f, 0.6835f, 0.1908f, 2.0106f, 1.2654f, 0.2465f, 2.4615f,
                 0.2566f, 0.8773f, 2.3143f, 1.2027f, 0.1709f, 0.7525f, 0.4563f,
                 0.3095f, 1.271f, 0.8649f, 1.3264f, 0.5464f, 0.856f, 0.3618f,
                 0.1528f, 0.2403f, 0.2119f, 0.9838f, 1.6601f, 0.6853f, 1.4073f,
                 0.8813f, 0.1804f, 0.1609f, 0.5087f});
    ap.oscTable(params::pmDepthSuffix,
                {1.2698f, 1.0871f, 1.4779f, 1.303f, 1.1223f, 1.5308f, 1.6078f,
                 1.2847f, 1.0221f, 1.2079f, 1.3563f, 0.9006f, 1.0719f, 0.9118f,
                 1.0206f, 1.0137f, 1.0572f, 1.2578f, 1.3106f, 1.2526f, 1.2849f,
                 1.1053f, 0.9204f, 1.0831f, 1.0635f, 1.2268f, 1.0749f, 1.0997f,
                 1.2473f, 1.3392f, 1.3917f, 1.3788f});
    ap.allOsc(params::driftSuffix, [](int) { return 1.053; });
    ap.oscTable(params::delaySuffix,
                {0.0f, 0.0008f, 0.0027f, 0.0017f, 0.0035f, 0.0054f, 0.0f,
                 0.0045f, 0.0f, 0.0067f, 0.0f, 0.0083f, 0.0f, 0.0f, 0.0f,
                 0.0076f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f});
    ap.oscTable(params::attackSuffix,
                {0.0005f, 0.0004f, 0.0003f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 0.0002f, 0.0002f, 0.0002f, 0.0002f});
    ap.allOsc(params::swellSuffix, [](int) { return 0.002; });
    ap.oscTable(params::offLevelSuffix,
                {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.55f, 0.55f, 0.55f,
                 0.55f, 0.55f, 0.55f, 0.55f, 0.55f, 0.55f, 0.55f, 0.55f, 0.55f,
                 0.55f, 0.55f, 0.55f, 0.55f, 0.55f, 0.55f, 0.55f, 0.55f, 0.55f,
                 0.55f, 0.55f, 0.55f, 0.55f});
    ap.allOsc(params::releaseSuffix, [](int) { return 0.0072; });
    ap.oscTable(params::amRateSuffix,
                {0.2714f, 0.2149f, 0.0408f, 0.4443f, 0.8287f, 0.3727f, 0.0204f,
                 0.0322f, 0.0369f, 0.0464f, 0.0522f, 0.0198f, 0.3181f, 0.2727f,
                 0.0732f, 0.7501f, 0.5429f, 0.0418f, 0.0741f, 0.038f, 0.471f,
                 0.2192f, 0.0653f, 0.031f, 0.1977f, 0.0185f, 0.6338f, 0.7105f,
                 0.0366f, 0.2238f, 0.7394f, 0.6442f});
    ap.allOsc(params::amDepthSuffix, [](int) { return 0.0563; });
    ap.allOsc(params::velSuffix, [](int) { return -0.0; });
    ap.oscTable(params::volumeSuffix,
                {0.7117f, 0.708f, 0.4097f, 0.5913f, 0.0f, 0.1717f, 0.0f,
                 0.2271f, 0.0f, 0.0892f, 0.0f, 0.0492f, 0.0f, 0.0f, 0.0f,
                 0.109f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f});
    ap.set("clipType", 2.0f); // Asymmetric
    ap.set("stretch", -0.2168f);
    ap.set("track", 3.2f);
    ap.character(Character::Wheel);
    ap.set("wobble", 0.0211f);
    ap.set("echoOn", 1.0f);
    ap.set("echoMix", 0.1203f);
    ap.set("echoTime", 0.0423f);
    ap.set("echoFeedback", 0.2253f);
    ap.set("echoAge", 0.5121f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbMix", 0.138f);
    ap.set("reverbDecay", 0.3142f);
    ap.set("reverbDamp", 0.2588f);
    ap.set("reverbPreDelay", 0.0031f);
    ap.set("noise_colour", 0.0563f);
    ap.set("noise_attack", 0.0007f);
    ap.set("noise_decay", 0.0154f);
    ap.set("noise_sustain", 0.0456f);
    ap.set("noise_offLevel", 0.3948f);
    ap.set("noise_release", 0.0029f);
    ap.set("noise_volume", 0.5171f);
    return true;
  }
  if (name == "Dream Phase") {
    ap.neutralBase();

    // A strike that becomes a pad: attacks from the fastest to the slowest
    // and long decays, two stepping partials, a high-feedback echo, a 6-bit
    // converter and wobble.

    ap.oscTable(params::strikeSuffix,
                {0.1225f, 0.2148f, -0.0029f, 0.3443f, -0.0029f, 0.3443f,
                 -0.0029f, 0.3443f, -0.0029f, 0.3443f, -0.0029f, 0.3443f,
                 -0.0029f, 0.3443f, -0.0029f, 0.3443f, -0.0029f, 0.3443f,
                 -0.0029f, 0.3443f, -0.0029f, 0.3443f, -0.0029f, 0.3443f,
                 -0.0029f, 0.3443f, -0.0029f, 0.3443f, -0.0029f, 0.3443f,
                 -0.0029f, 0.3443f});
    ap.set("h01_aftertouch", -0.0045f);
    ap.set("h01_amDepth", 1.0f);
    ap.set("h01_amRate", 5.5841f);
    ap.set("h01_amShape", 6.0f);
    ap.set("h01_attack", 0.001f);
    ap.set("h01_decay", 4.6853f);
    ap.set("h01_drift", 0.4655f);
    ap.set("h01_pmDepth", 2.8051f);
    ap.set("h01_pmRate", 1.6165f);
    ap.set("h01_pmShape", 7.0f);
    ap.set("h01_release", 0.0471f);
    ap.set("h01_vel", 0.3989f);
    ap.set("h01_volume", 1.0f);
    ap.set("h02_aftertouch", -0.0045f);
    ap.set("h02_amDepth", 1.0f);
    ap.set("h02_amRate", 6.0545f);
    ap.set("h02_amShape", 6.0f);
    ap.set("h02_attack", 0.0007f);
    ap.set("h02_decay", 4.1623f);
    ap.set("h02_delay", 0.0311f);
    ap.set("h02_drift", 1.8128f);
    ap.set("h02_pmDepth", 7.5463f);
    ap.set("h02_pmRate", 1.7552f);
    ap.set("h02_pmShape", 7.0f);
    ap.set("h02_release", 0.0521f);
    ap.set("h02_sustain", 0.1021f);
    ap.set("h02_swell", 0.0018f);
    ap.set("h02_vel", 0.4159f);
    ap.set("h02_volume", 1.0f);
    ap.set("h03_aftertouch", -0.0045f);
    ap.set("h03_amDepth", 0.4f);
    ap.set("h03_amRate", 0.3416f);
    ap.set("h03_attack", 5.0f);
    ap.set("h03_decay", 20.0f);
    ap.set("h03_delay", 0.0115f);
    ap.set("h03_drift", 2.0522f);
    ap.set("h03_pan", -1.0f);
    ap.set("h03_pmDepth", 701.2496f);
    ap.set("h03_pmRate", 0.3203f);
    ap.set("h03_pmShape", 5.0f);
    ap.set("h03_release", 0.0067f);
    ap.set("h03_sustain", 0.0082f);
    ap.set("h03_vel", 0.4674f);
    ap.set("h03_volume", 0.3548f);
    ap.set("h04_aftertouch", -0.0045f);
    ap.set("h04_amDepth", 1.0f);
    ap.set("h04_amRate", 6.288f);
    ap.set("h04_amShape", 6.0f);
    ap.set("h04_attack", 0.0004f);
    ap.set("h04_decay", 3.2248f);
    ap.set("h04_delay", 0.0349f);
    ap.set("h04_drift", 1.9073f);
    ap.set("h04_pan", -0.202f);
    ap.set("h04_pmDepth", 7.5463f);
    ap.set("h04_pmRate", 2.2513f);
    ap.set("h04_pmShape", 7.0f);
    ap.set("h04_release", 0.0746f);
    ap.set("h04_sustain", 0.0f);
    ap.set("h04_vel", 0.4522f);
    ap.set("h04_volume", 0.9513f);
    ap.set("h05_aftertouch", -0.0045f);
    ap.set("h05_amDepth", 0.3994f);
    ap.set("h05_amRate", 0.4034f);
    ap.set("h05_attack", 5.0f);
    ap.set("h05_decay", 20.0f);
    ap.set("h05_delay", 0.0118f);
    ap.set("h05_drift", 1.8828f);
    ap.set("h05_pan", 1.0f);
    ap.set("h05_pmDepth", 702.8356f);
    ap.set("h05_pmRate", 0.1262f);
    ap.set("h05_pmShape", 4.0f);
    ap.set("h05_release", 0.0067f);
    ap.set("h05_sustain", 0.0067f);
    ap.set("h05_vel", 0.4681f);
    ap.set("h05_volume", 0.3536f);
    ap.set("h06_aftertouch", -0.0045f);
    ap.set("h06_amDepth", 1.0f);
    ap.set("h06_amRate", 6.328f);
    ap.set("h06_amShape", 6.0f);
    ap.set("h06_attack", 0.0002f);
    ap.set("h06_decay", 2.5108f);
    ap.set("h06_delay", 0.0422f);
    ap.set("h06_drift", 1.8359f);
    ap.set("h06_pan", 0.4047f);
    ap.set("h06_pmDepth", 7.5463f);
    ap.set("h06_pmRate", 1.3643f);
    ap.set("h06_pmShape", 7.0f);
    ap.set("h06_release", 0.0867f);
    ap.set("h06_sustain", 0.0f);
    ap.set("h06_vel", 0.4919f);
    ap.set("h06_volume", 0.8196f);
    ap.set("h07_aftertouch", -0.0045f);
    ap.set("h07_sustain", 0.0f);
    ap.set("h08_aftertouch", -0.0045f);
    ap.set("h08_amDepth", 1.0f);
    ap.set("h08_amRate", 6.2632f);
    ap.set("h08_amShape", 6.0f);
    ap.set("h08_attack", 0.0002f);
    ap.set("h08_decay", 1.9548f);
    ap.set("h08_delay", 0.0308f);
    ap.set("h08_drift", 1.7656f);
    ap.set("h08_pan", -0.5988f);
    ap.set("h08_pmDepth", 7.5463f);
    ap.set("h08_pmRate", 2.3283f);
    ap.set("h08_pmShape", 7.0f);
    ap.set("h08_release", 0.1152f);
    ap.set("h08_sustain", 0.0f);
    ap.set("h08_vel", 0.5355f);
    ap.set("h08_volume", 0.6395f);
    ap.set("h09_aftertouch", -0.0045f);
    ap.set("h09_sustain", 0.0f);
    ap.set("h10_aftertouch", -0.0045f);
    ap.set("h10_amDepth", 1.0f);
    ap.set("h10_amRate", 5.8034f);
    ap.set("h10_amShape", 6.0f);
    ap.set("h10_attack", 0.0002f);
    ap.set("h10_decay", 1.522f);
    ap.set("h10_delay", 0.0379f);
    ap.set("h10_drift", 1.6964f);
    ap.set("h10_pan", 0.8021f);
    ap.set("h10_pmDepth", 7.5463f);
    ap.set("h10_pmRate", 1.6168f);
    ap.set("h10_pmShape", 7.0f);
    ap.set("h10_release", 0.1229f);
    ap.set("h10_sustain", 0.0f);
    ap.set("h10_vel", 0.584f);
    ap.set("h10_volume", 0.4519f);
    ap.set("h11_aftertouch", -0.0045f);
    ap.set("h11_sustain", 0.0f);
    ap.set("h12_aftertouch", -0.0045f);
    ap.set("h12_amDepth", 1.0f);
    ap.set("h12_amRate", 5.8385f);
    ap.set("h12_amShape", 6.0f);
    ap.set("h12_attack", 0.0002f);
    ap.set("h12_decay", 1.1851f);
    ap.set("h12_delay", 0.0321f);
    ap.set("h12_drift", 1.6282f);
    ap.set("h12_pan", -1.0f);
    ap.set("h12_pmDepth", 7.5463f);
    ap.set("h12_pmRate", 1.5724f);
    ap.set("h12_pmShape", 7.0f);
    ap.set("h12_release", 0.1976f);
    ap.set("h12_sustain", 0.0f);
    ap.set("h12_vel", 0.5903f);
    ap.set("h12_volume", 0.2892f);
    ap.set("h13_aftertouch", -0.0045f);
    ap.set("h13_sustain", 0.0f);
    ap.set("h14_aftertouch", -0.0045f);
    ap.set("h14_amDepth", 1.0f);
    ap.set("h14_amRate", 5.846f);
    ap.set("h14_amShape", 6.0f);
    ap.set("h14_attack", 0.0002f);
    ap.set("h14_decay", 0.9227f);
    ap.set("h14_delay", 0.0322f);
    ap.set("h14_drift", 1.5611f);
    ap.set("h14_pan", 1.0f);
    ap.set("h14_pmDepth", 7.5463f);
    ap.set("h14_pmRate", 1.3897f);
    ap.set("h14_pmShape", 7.0f);
    ap.set("h14_release", 0.2743f);
    ap.set("h14_sustain", 0.0f);
    ap.set("h14_vel", 0.5926f);
    ap.set("h14_volume", 0.1676f);
    ap.set("h15_aftertouch", -0.0045f);
    ap.set("h15_sustain", 0.0f);
    ap.set("h16_aftertouch", -0.0045f);
    ap.set("h16_amDepth", 1.0f);
    ap.set("h16_amRate", 4.9791f);
    ap.set("h16_amShape", 6.0f);
    ap.set("h16_attack", 0.0002f);
    ap.set("h16_decay", 0.7184f);
    ap.set("h16_delay", 0.0319f);
    ap.set("h16_drift", 1.495f);
    ap.set("h16_pan", -1.0f);
    ap.set("h16_pmDepth", 7.5463f);
    ap.set("h16_pmRate", 1.4453f);
    ap.set("h16_pmShape", 7.0f);
    ap.set("h16_release", 0.412f);
    ap.set("h16_sustain", 0.0f);
    ap.set("h16_vel", 0.5949f);
    ap.set("h16_volume", 0.088f);
    ap.set("h17_aftertouch", -0.0045f);
    ap.set("h17_sustain", 0.0f);
    ap.set("h18_aftertouch", -0.0045f);
    ap.set("h18_amDepth", 1.0f);
    ap.set("h18_amRate", 4.7516f);
    ap.set("h18_amShape", 6.0f);
    ap.set("h18_attack", 0.0002f);
    ap.set("h18_decay", 0.5593f);
    ap.set("h18_delay", 0.0318f);
    ap.set("h18_drift", 1.4299f);
    ap.set("h18_pan", 1.0f);
    ap.set("h18_pmDepth", 7.5463f);
    ap.set("h18_pmRate", 1.5646f);
    ap.set("h18_pmShape", 7.0f);
    ap.set("h18_release", 0.6609f);
    ap.set("h18_sustain", 0.0f);
    ap.set("h18_vel", 0.5972f);
    ap.set("h18_volume", 0.0418f);
    ap.set("h19_aftertouch", -0.0045f);
    ap.set("h19_sustain", 0.0f);
    ap.set("h20_aftertouch", -0.0045f);
    ap.set("h20_amDepth", 1.0f);
    ap.set("h20_amRate", 4.4301f);
    ap.set("h20_amShape", 6.0f);
    ap.set("h20_attack", 0.0002f);
    ap.set("h20_decay", 0.4355f);
    ap.set("h20_delay", 0.0384f);
    ap.set("h20_drift", 1.3658f);
    ap.set("h20_pan", -1.0f);
    ap.set("h20_pmDepth", 7.5463f);
    ap.set("h20_pmRate", 1.6436f);
    ap.set("h20_pmShape", 7.0f);
    ap.set("h20_release", 0.9506f);
    ap.set("h20_sustain", 0.0f);
    ap.set("h20_vel", 0.5996f);
    ap.set("h20_volume", 0.018f);
    ap.set("h21_aftertouch", -0.0045f);
    ap.set("h21_sustain", 0.0f);
    ap.set("h22_aftertouch", -0.0045f);
    ap.set("h22_amDepth", 1.0f);
    ap.set("h22_amRate", 4.3315f);
    ap.set("h22_amShape", 6.0f);
    ap.set("h22_attack", 0.0002f);
    ap.set("h22_decay", 0.3391f);
    ap.set("h22_delay", 0.0349f);
    ap.set("h22_drift", 1.3027f);
    ap.set("h22_pan", 1.0f);
    ap.set("h22_pmDepth", 7.5463f);
    ap.set("h22_pmRate", 1.8583f);
    ap.set("h22_pmShape", 7.0f);
    ap.set("h22_release", 1.5378f);
    ap.set("h22_sustain", 0.0f);
    ap.set("h22_vel", 0.602f);
    ap.set("h22_volume", 0.007f);
    ap.set("h23_aftertouch", -0.0045f);
    ap.set("h23_sustain", 0.0f);
    ap.set("h24_aftertouch", -0.0045f);
    ap.set("h24_amDepth", 1.0f);
    ap.set("h24_amRate", 4.1116f);
    ap.set("h24_amShape", 6.0f);
    ap.set("h24_attack", 0.0002f);
    ap.set("h24_decay", 0.264f);
    ap.set("h24_delay", 0.0309f);
    ap.set("h24_drift", 1.2405f);
    ap.set("h24_pan", -1.0f);
    ap.set("h24_pmDepth", 7.5463f);
    ap.set("h24_pmRate", 2.2494f);
    ap.set("h24_pmShape", 7.0f);
    ap.set("h24_release", 1.7307f);
    ap.set("h24_sustain", 0.0f);
    ap.set("h24_vel", 0.6043f);
    ap.set("h24_volume", 0.0025f);
    ap.set("h25_aftertouch", -0.0045f);
    ap.set("h25_sustain", 0.0f);
    ap.set("h26_aftertouch", -0.0045f);
    ap.set("h26_amDepth", 1.0f);
    ap.set("h26_amRate", 3.9036f);
    ap.set("h26_amShape", 6.0f);
    ap.set("h26_attack", 0.0002f);
    ap.set("h26_decay", 0.2055f);
    ap.set("h26_delay", 0.0309f);
    ap.set("h26_drift", 1.1793f);
    ap.set("h26_pan", 1.0f);
    ap.set("h26_pmDepth", 7.5463f);
    ap.set("h26_pmRate", 1.2429f);
    ap.set("h26_pmShape", 7.0f);
    ap.set("h26_release", 2.4301f);
    ap.set("h26_sustain", 0.0f);
    ap.set("h26_vel", 0.6067f);
    ap.set("h26_volume", 0.0008f);
    ap.set("h27_aftertouch", -0.0045f);
    ap.set("h27_sustain", 0.0f);
    ap.set("h28_aftertouch", -0.0045f);
    ap.set("h28_amDepth", 1.0f);
    ap.set("h28_amRate", 3.959f);
    ap.set("h28_amShape", 6.0f);
    ap.set("h28_attack", 0.0002f);
    ap.set("h28_decay", 0.16f);
    ap.set("h28_delay", 0.0375f);
    ap.set("h28_drift", 1.1191f);
    ap.set("h28_pan", -1.0f);
    ap.set("h28_pmDepth", 7.5463f);
    ap.set("h28_pmRate", 2.0183f);
    ap.set("h28_pmShape", 7.0f);
    ap.set("h28_release", 4.0194f);
    ap.set("h28_sustain", 0.0f);
    ap.set("h28_vel", 0.6091f);
    ap.set("h28_volume", 0.0002f);
    ap.set("h29_aftertouch", -0.0045f);
    ap.set("h29_sustain", 0.0f);
    ap.set("h30_aftertouch", -0.0045f);
    ap.set("h30_amDepth", 1.0f);
    ap.set("h30_amRate", 3.3591f);
    ap.set("h30_amShape", 6.0f);
    ap.set("h30_attack", 0.0002f);
    ap.set("h30_decay", 0.1246f);
    ap.set("h30_delay", 0.0341f);
    ap.set("h30_drift", 1.0597f);
    ap.set("h30_pan", 1.0f);
    ap.set("h30_pmDepth", 7.5463f);
    ap.set("h30_pmRate", 1.5222f);
    ap.set("h30_pmShape", 7.0f);
    ap.set("h30_release", 6.5957f);
    ap.set("h30_sustain", 0.0f);
    ap.set("h30_vel", 0.6115f);
    ap.set("h30_volume", 0.0001f);
    ap.set("h31_sustain", 0.0f);
    ap.set("h32_aftertouch", -0.0045f);
    ap.set("h32_amDepth", 1.0f);
    ap.set("h32_amRate", 3.3653f);
    ap.set("h32_amShape", 6.0f);
    ap.set("h32_attack", 0.0002f);
    ap.set("h32_decay", 0.0972f);
    ap.set("h32_delay", 0.0341f);
    ap.set("h32_drift", 1.0011f);
    ap.set("h32_pmDepth", 7.5463f);
    ap.set("h32_pmRate", 1.4219f);
    ap.set("h32_pmShape", 7.0f);
    ap.set("h32_release", 8.3862f);
    ap.set("h32_sustain", 0.0f);
    ap.set("h32_vel", 0.6139f);
    ap.set("h32_volume", 0.0f);
    ap.set("echoAge", 0.4733f);
    ap.set("echoFeedback", 0.95f);
    ap.set("echoMix", 0.2877f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.2584f);
    ap.set("lofiBits", 5.0f);
    ap.set("lofiRate", 2.0f);
    ap.set("masterGain", -10.0f);
    ap.set("noise_amDepth", 0.9768f);
    ap.set("noise_amRate", 2.5121f);
    ap.set("noise_amShape", 6.0f);
    ap.set("noise_attack", 0.1436f);
    ap.set("noise_colour", 0.6355f);
    ap.set("noise_decay", 1.5975f);
    ap.set("noise_vel", 0.5539f);
    ap.set("noise_volume", 0.0161f);
    ap.set("reverbDamp", 0.2123f);
    ap.set("reverbDecay", 2.9992f);
    ap.set("reverbMix", 0.152f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.014f);
    ap.set("stretch", 0.0256f);
    ap.set("track", 2.6f);
    ap.character(Character::Bulb);
    ap.set("wobble", 0.1488f);
    return true;
  }
  if (name == "EP Chimes") {
    ap.neutralBase();

    // A round electric piano with bright chimes, through a 16 kHz 8-bit
    // converter.

    ap.oscTable(params::pmRateSuffix,
                {2.0212f, 2.0445f, 2.0681f, 2.092f, 2.1162f, 2.1406f, 2.1653f,
                 2.1406f, 2.1162f, 2.092f, 2.0681f, 2.0445f, 2.0212f, 1.9981f,
                 1.9753f, 1.9527f, 1.9305f, 1.9084f, 1.8866f, 1.8651f, 1.8438f,
                 1.8228f, 1.802f, 1.7814f, 1.7611f, 1.7409f, 1.7211f, 1.7014f,
                 1.682f, 1.6628f, 1.6438f, 1.6251f});
    ap.oscTable(params::pmDepthSuffix,
                {0.0602f, 2.0839f, 2.0839f, 2.0839f, 2.0839f, 2.0839f, 2.0839f,
                 2.0839f, 2.0839f, 2.0839f, 2.0839f, 2.0839f, 2.0839f, 2.0839f,
                 2.0839f, 2.0839f, 2.0839f, 2.0839f, 2.0839f, 2.0839f, 2.0839f,
                 2.0839f, 2.0839f, 2.0839f, 2.0839f, 2.0839f, 2.0839f, 2.0839f,
                 2.0839f, 2.0839f, 2.0839f, 2.0839f});
    ap.oscTable(params::driftSuffix,
                {0.2939f, 1.2828f, 1.9086f, 25.0f, 25.0f, 25.0f, 25.0f, 25.0f,
                 25.0f, 25.0f, 25.0f, 25.0f, 25.0f, 25.0f, 25.0f, 25.0f, 25.0f,
                 25.0f, 25.0f, 25.0f, 25.0f, 25.0f, 25.0f, 25.0f, 25.0f, 25.0f,
                 25.0f, 25.0f, 25.0f, 25.0f, 25.0f, 25.0f});
    ap.oscTable(params::attackSuffix,
                {0.0007f, 0.0005f, 0.0003f, 0.2243f, 0.0002f, 1.3673f, 0.0002f,
                 0.2243f, 0.0002f, 0.0002f, 0.0002f, 1.3673f, 0.0002f, 0.0002f,
                 0.0002f, 0.2243f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 0.0002f, 0.0002f, 1.3673f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 0.0002f, 0.0002f, 0.0002f, 0.2243f});
    ap.oscTable(params::decaySuffix,
                {10.7627f, 4.8774f, 2.2301f, 0.8181f, 0.2377f, 1.5354f, 0.2377f,
                 0.8181f, 0.2377f, 0.2377f, 0.2377f, 1.5354f, 0.2377f, 0.2377f,
                 0.2377f, 0.8181f, 0.2377f, 0.2377f, 0.2377f, 0.2377f, 0.2377f,
                 0.2377f, 0.2377f, 1.5354f, 0.2377f, 0.2377f, 0.2377f, 0.2377f,
                 0.2377f, 0.2377f, 0.2377f, 0.8181f});
    ap.oscTable(params::sustainSuffix,
                {0.2128f, 0.2073f, 0.1966f, 0.1962f, 0.1023f, 0.1799f, 0.0994f,
                 0.1739f, 0.1014f, 0.0745f, 0.0754f, 0.1466f, 0.0766f, 0.0605f,
                 0.0731f, 0.1295f, 0.0834f, 0.0514f, 0.0722f, 0.0189f, 0.0611f,
                 0.0143f, 0.0087f, 0.0799f, 0.0099f, 0.0043f, 0.0278f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0425f});
    ap.oscTable(params::offLevelSuffix,
                {0.675f, 0.558f, 0.4963f, 0.0735f, 0.0735f, 0.0735f, 0.0735f,
                 0.0735f, 0.0735f, 0.0735f, 0.0735f, 0.0735f, 0.0735f, 0.0735f,
                 0.0735f, 0.0735f, 0.0735f, 0.0735f, 0.0735f, 0.0735f, 0.0735f,
                 0.0735f, 0.0735f, 0.0735f, 0.0735f, 0.0735f, 0.0735f, 0.0735f,
                 0.0735f, 0.0735f, 0.0735f, 0.0735f});
    ap.oscTable(params::releaseSuffix,
                {0.0526f, 0.0306f, 0.0288f, 0.1675f, 0.1675f, 0.1675f, 0.1675f,
                 0.1675f, 0.1675f, 0.1675f, 0.1675f, 0.1675f, 0.1675f, 0.1675f,
                 0.1675f, 0.1675f, 0.1675f, 0.1675f, 0.1675f, 0.1675f, 0.1675f,
                 0.1675f, 0.1675f, 0.1675f, 0.1675f, 0.1675f, 0.1675f, 0.1675f,
                 0.1675f, 0.1675f, 0.1675f, 0.1675f});
    ap.allOsc(params::amDepthSuffix, [](int) { return 1.0; });
  ap.oscTable(params::velSuffix,
              {-0.0022f, 0.3713f, 0.4372f, 0.3694f, 0.3775f, 0.3857f, 0.3941f,
               0.4027f,  0.4115f, 0.4205f, 0.4296f, 0.4389f, 0.4485f, 0.4582f,
               0.4682f,  0.4784f, 0.4888f, 0.4995f, 0.5105f, 0.5218f, 0.5334f,
               0.5452f,  0.5575f, 0.57f,   0.583f,  0.5963f, 0.6101f, 0.6139f,
               0.6139f,  0.6139f, 0.6139f, 0.6139f});
    ap.oscTable(params::volumeSuffix,
                {1.0f, 0.8316f, 0.8701f, 0.0001f, 0.0001f, 0.0003f, 0.0005f,
                 0.0009f, 0.0016f, 0.0027f, 0.0046f, 0.0075f, 0.0121f, 0.0191f,
                 0.0293f, 0.0438f, 0.064f, 0.0912f, 0.1268f, 0.1721f, 0.228f,
                 0.2946f, 0.3717f, 0.4575f, 0.5495f, 0.6441f, 0.7368f, 0.8224f,
                 0.8959f, 0.9523f, 0.9879f, 1.0f});
    ap.set("h02_delay", 0.0096f);
    ap.set("h02_pan", -0.2194f);
    ap.set("h03_delay", 0.0048f);
    ap.set("h03_pan", 0.3014f);
    ap.set("h03_swell", 0.0032f);
    ap.set("h04_amRate", 4.9055f);
    ap.set("h04_delay", 0.0265f);
    ap.set("h04_pan", -1.0f);
    ap.set("h05_amRate", 5.1774f);
    ap.set("h05_delay", 0.0852f);
    ap.set("h05_pan", 1.0f);
    ap.set("h06_amRate", 4.2217f);
    ap.set("h06_delay", 0.3104f);
    ap.set("h06_pan", -1.0f);
    ap.set("h07_amRate", 2.514f);
    ap.set("h07_delay", 0.0358f);
    ap.set("h07_pan", 1.0f);
    ap.set("h08_amRate", 5.3881f);
    ap.set("h08_delay", 0.0265f);
    ap.set("h08_pan", -1.0f);
    ap.set("h09_amRate", 2.8136f);
    ap.set("h09_delay", 0.0745f);
    ap.set("h09_pan", 1.0f);
    ap.set("h10_amRate", 6.7805f);
    ap.set("h10_delay", 0.0265f);
    ap.set("h10_pan", -1.0f);
    ap.set("h11_amRate", 2.8268f);
    ap.set("h11_delay", 0.3872f);
    ap.set("h11_pan", 1.0f);
    ap.set("h12_amRate", 5.3252f);
    ap.set("h12_delay", 0.1107f);
    ap.set("h12_pan", -1.0f);
    ap.set("h13_amRate", 3.0543f);
    ap.set("h13_delay", 0.1749f);
    ap.set("h13_pan", 1.0f);
    ap.set("h14_amRate", 5.8628f);
    ap.set("h14_delay", 0.1333f);
    ap.set("h14_pan", -1.0f);
    ap.set("h15_amRate", 1.1757f);
    ap.set("h15_delay", 0.1339f);
    ap.set("h15_pan", 1.0f);
    ap.set("h16_amRate", 5.214f);
    ap.set("h16_delay", 0.0265f);
    ap.set("h16_pan", -1.0f);
    ap.set("h17_amRate", 5.503f);
    ap.set("h17_delay", 0.0265f);
    ap.set("h17_pan", 1.0f);
    ap.set("h18_amRate", 0.7654f);
    ap.set("h18_delay", 0.0265f);
    ap.set("h18_pan", -1.0f);
    ap.set("h19_amRate", 1.5005f);
    ap.set("h19_delay", 0.1248f);
    ap.set("h19_pan", 1.0f);
    ap.set("h20_amRate", 6.5769f);
    ap.set("h20_delay", 0.0265f);
    ap.set("h20_pan", -1.0f);
    ap.set("h21_amRate", 1.8018f);
    ap.set("h21_delay", 0.0453f);
    ap.set("h21_pan", 1.0f);
    ap.set("h22_amRate", 5.1171f);
    ap.set("h22_delay", 0.084f);
    ap.set("h22_pan", -1.0f);
    ap.set("h23_amRate", 1.4487f);
    ap.set("h23_delay", 0.09f);
    ap.set("h23_pan", 1.0f);
    ap.set("h24_amRate", 5.1291f);
    ap.set("h24_delay", 0.0265f);
    ap.set("h24_pan", -0.7346f);
    ap.set("h25_amRate", 2.514f);
    ap.set("h25_delay", 0.0265f);
    ap.set("h25_pan", 1.0f);
    ap.set("h26_amRate", 5.1291f);
    ap.set("h26_delay", 0.1138f);
    ap.set("h26_pan", -1.0f);
    ap.set("h27_amRate", 4.3219f);
    ap.set("h27_delay", 0.087f);
    ap.set("h27_pan", 1.0f);
    ap.set("h28_amRate", 3.254f);
    ap.set("h28_delay", 0.0265f);
    ap.set("h28_pan", -1.0f);
    ap.set("h29_amRate", 3.6503f);
    ap.set("h29_delay", 0.1107f);
    ap.set("h29_pan", 1.0f);
    ap.set("h30_amRate", 4.1725f);
    ap.set("h30_delay", 0.1772f);
    ap.set("h30_pan", -1.0f);
    ap.set("h31_amRate", 3.7545f);
    ap.set("h31_delay", 0.0573f);
    ap.set("h31_pan", 1.0f);
    ap.set("h32_amRate", 6.504f);
    ap.set("h32_delay", 0.0333f);
    ap.set("h32_pan", 0.8254f);
    ap.set("clipType", 6.0f); // Cassette
    ap.set("echoAge", 0.5331f);
    ap.set("echoFeedback", 0.7306f);
    ap.set("echoMix", 0.2036f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.1111f);
    ap.set("lofiBits", 5.0f);
    ap.set("lofiRate", 3.0f);
    ap.set("noise_amDepth", 0.2146f);
    ap.set("noise_attack", 0.4561f);
    ap.set("noise_colour", 0.0f);
    ap.set("noise_decay", 4.5598f);
    ap.set("noise_release", 1.9861f);
    ap.set("noise_sustain", 0.2844f);
    ap.set("noise_volume", 0.2953f);
    ap.set("reverbDamp", 0.0595f);
    ap.set("reverbDecay", 2.5658f);
    ap.set("reverbMix", 0.2589f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0235f);
    ap.set("stretch", -1200.0f);
    ap.set("track", 1.4f);
    ap.character(Character::Opamp);
    ap.set("wobble", 0.1275f);
    return true;
  }
  if (name == "Equal Saw") {
    ap.neutralBase();

    // Just Saw in equal temperament, to compare against it.
    ap.allOsc(params::tuneSuffix, [](int) { return 0.0; });
    ap.allOsc(params::attackSuffix, [](int) { return 0.0002; });
    ap.allOsc(params::swellSuffix, [](int) { return 0.0; });
    ap.allOsc(params::releaseSuffix, [](int) { return 0.001; });
    ap.allOsc(params::velSuffix, [](int) { return 0.0002; });
    ap.allOsc(params::volumeSuffix, [](int n) { return 1.0 / n; });
    ap.set("masterGain", -16.0f);
    ap.set("stretch", -0.0515f);
    ap.set("track", 1.0f);
    return true;
  }
  if (name == "FM Piano") {
    ap.neutralBase();

    // An FM electric piano on FM: a hard metallic attack over a near sine
    // body.
    ap.oscTable(params::pmRateSuffix,
                {1.2435f, 1.0877f, 1.2055f, 1.183f, 1.7273f, 1.2281f, 1.2413f,
                 1.2522f, 1.1691f, 1.2177f, 1.1633f, 1.2417f, 1.1634f, 1.2007f,
                 1.1684f, 1.2354f, 1.2022f, 1.2484f, 1.2646f, 1.1916f, 1.1955f,
                 1.3187f, 1.1851f, 1.2198f, 1.2068f, 1.1997f, 1.2944f, 1.2163f,
                 1.1961f, 1.2879f, 1.1693f, 1.1692f});
    ap.allOsc(params::pmDepthSuffix, [](int) { return 4.12; });
    ap.allOsc(params::driftSuffix, [](int) { return 0.9608; });
    ap.oscTable(params::delaySuffix,
                {0.0028f, 0.0027f, 0.0026f, 0.0026f, 0.0025f, 0.0024f, 0.0024f,
                 0.0023f, 0.0022f, 0.0022f, 0.0021f, 0.002f, 0.002f, 0.0019f,
                 0.0018f, 0.0018f, 0.0017f, 0.0016f, 0.0016f, 0.0015f, 0.0014f,
                 0.0014f, 0.0013f, 0.0013f, 0.0012f, 0.0011f, 0.0011f, 0.001f,
                 0.0009f, 0.0009f, 0.0008f, 0.0008f});
    ap.oscTable(params::attackSuffix,
                {0.0006f, 0.0051f, 0.0003f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 0.0002f, 0.0002f, 0.0002f, 0.0002f});
    ap.oscTable(params::decaySuffix,
                {6.8352f, 10.5209f, 7.0829f, 5.8589f, 4.241f, 2.7255f, 2.146f,
                 1.5489f, 1.2446f, 1.163f, 1.0679f, 0.9978f, 1.1357f, 0.8317f,
                 0.9887f, 0.7325f, 0.717f, 0.668f, 0.637f, 0.5424f, 0.5708f,
                 0.5475f, 0.5057f, 0.4446f, 0.4402f, 0.491f, 0.5167f, 0.3895f,
                 0.4357f, 0.2858f, 0.2905f, 0.3193f});
    ap.allOsc(params::sustainSuffix, [](int) { return 0.0; });
    ap.oscTable(params::offLevelSuffix,
                {0.1171f, 0.1231f, 0.129f, 0.135f, 0.141f, 0.1469f, 0.1529f,
                 0.1589f, 0.1648f, 0.1708f, 0.1767f, 0.1827f, 0.1887f, 0.1781f,
                 0.1676f, 0.1571f, 0.1465f, 0.136f, 0.1254f, 0.1149f, 0.1044f,
                 0.0938f, 0.0833f, 0.0728f, 0.0622f, 0.0517f, 0.0411f, 0.0306f,
                 0.0201f, 0.0095f, 0.0085f, 0.0085f});
    ap.oscTable(params::releaseSuffix,
                {0.0446f, 0.0408f, 0.0373f, 0.0342f, 0.0313f, 0.0286f, 0.0262f,
                 0.024f, 0.022f, 0.0201f, 0.0184f, 0.0169f, 0.0154f, 0.0141f,
                 0.0129f, 0.0118f, 0.0108f, 0.0099f, 0.0091f, 0.0083f, 0.0076f,
                 0.007f, 0.0064f, 0.0058f, 0.0053f, 0.0049f, 0.0045f, 0.0041f,
                 0.0038f, 0.0034f, 0.0031f, 0.0029f});
    ap.oscTable(params::amRateSuffix,
                {2.1275f, 2.1575f, 5.6868f, 2.254f, 1.7752f, 1.996f, 1.8788f,
                 1.6722f, 2.0979f, 2.2037f, 1.6736f, 1.9153f, 2.6665f, 1.9615f,
                 2.1298f, 1.826f, 2.0965f, 2.045f, 2.2632f, 1.593f, 2.2169f,
                 1.9549f, 2.1513f, 1.7142f, 1.6222f, 1.8771f, 1.9052f, 2.006f,
                 1.8367f, 1.9262f, 2.1904f, 1.8642f});
    ap.oscTable(params::amDepthSuffix,
                {0.066f, 0.0902f, 0.1147f, 0.1392f, 0.1637f, 0.1882f, 0.2126f,
                 0.2371f, 0.2616f, 0.2861f, 0.3106f, 0.3351f, 0.3596f, 0.384f,
                 0.4085f, 0.433f, 0.4575f, 0.482f, 0.5065f, 0.531f, 0.5555f,
                 0.5799f, 0.6044f, 0.6289f, 0.6534f, 0.6779f, 0.7024f, 0.7269f,
                 0.7513f, 0.7758f, 0.8003f, 0.8244f});
    ap.oscTable(params::velSuffix,
                {-0.0034f, 0.5898f, 0.5882f, 0.5977f, 0.6128f, 0.6093f, 0.6192f,
                 0.6139f, 0.6309f, 0.6479f, 0.6725f, 0.693f, 0.7082f, 0.7264f,
                 0.7516f, 0.7346f, 0.7575f, 0.7762f, 0.802f, 0.8219f, 0.8395f,
                 0.8565f, 0.8782f, 0.8998f, 0.9192f, 0.9426f, 0.9578f, 0.9678f,
                 0.9789f, 0.9918f, 0.9977f, 0.9614f});
    ap.oscTable(params::keySuffix,
                {-0.1518f, -0.1088f, 0.2613f, 0.409f, 0.4559f, 0.4559f, 0.4559f,
                 0.4559f, 0.4559f, 0.4559f, 0.4559f, 0.4559f, 0.4559f, 0.4559f,
                 0.4559f, 0.4559f, 0.4559f, 0.4559f, 0.4559f, 0.4559f, 0.4559f,
                 0.4559f, 0.4559f, 0.4559f, 0.4559f, 0.4559f, 0.4559f, 0.4559f,
                 0.4559f, 0.4559f, 0.4559f, 0.4559f});
    ap.oscTable(params::volumeSuffix,
                {1.0f, 0.5898f, 0.3532f, 0.394f, 0.3633f, 0.4792f, 0.2375f,
                 0.3199f, 0.2007f, 0.1309f, 0.0884f, 0.0774f, 0.0835f, 0.0472f,
                 0.1112f, 0.0361f, 0.0365f, 0.0324f, 0.0274f, 0.0324f, 0.0203f,
                 0.0169f, 0.0167f, 0.0131f, 0.0116f, 0.0092f, 0.0125f, 0.0124f,
                 0.0179f, 0.0124f, 0.0123f, 0.0099f});
    ap.oscTable(params::panSuffix,
                {-0.0014f, 0.2998f, -0.5673f, 0.618f, -0.7979f, -0.8652f,
                 0.8219f, 0.8318f, -0.8703f, -0.9529f, 0.898f, 1.0f, -1.0f,
                 -1.0f, 1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, -1.0f, -1.0f,
                 1.0f, 1.0f, -1.0f, -0.9084f, 1.0f, 1.0f, -1.0f, -1.0f, 1.0f,
                 -0.0014f});
    ap.set("h02_aftertouch", -0.0029f);
    ap.set("h03_aftertouch", -0.0035f);
    ap.set("character", 7.0f);
    ap.set("echoAge", 0.5969f);
    ap.set("echoFeedback", 0.4577f);
    ap.set("echoMix", 0.2131f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.1318f);
    ap.set("lofiBits", 2.0f);
    ap.set("masterGain", -10.0f);
    ap.set("noise_attack", 0.0009f);
    ap.set("noise_colour", 0.0311f);
    ap.set("noise_decay", 0.0348f);
    ap.set("noise_offLevel", 0.6442f);
    ap.set("noise_release", 0.0182f);
    ap.set("noise_sustain", 0.0f);
    ap.set("noise_volume", 0.1653f);
    ap.set("reverbDamp", 0.5012f);
    ap.set("reverbDecay", 1.6182f);
    ap.set("reverbMix", 0.1683f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0142f);
    ap.set("stretch", -0.3302f);
    ap.set("track", 2.1f);
    ap.set("wobble", 0.0823f);
    return true;
  }
  if (name == "FM KarplusStrong") {
    ap.neutralBase();

    // Two partials on FM, the fundamental and the octave, each modulating the
    // other's pitch and ringing the other's level, panned apart, over the noise
    // channel's Karplus-Strong string.
    ap.oscTable(params::attackSuffix,
                {-1.0f, -1.0f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f,
                 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f,
                 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f,
                 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f,
                 0.0008f, 0.0008f, 0.0008f, 0.0008f});
    ap.oscTable(params::releaseSuffix,
                {0.001f, 0.001f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f,
                 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f,
                 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f,
                 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f,
                 0.008f});
    ap.set("h01_amDepth", 0.3861f);
    ap.set("h01_amRate", 4.153f);
    ap.set("h01_amShape", 8.0f);
    ap.set("h01_decay", 6.274f);
    ap.set("h01_drift", 3.9769f);
    ap.set("h01_keyboard", -0.4559f);
    ap.set("h01_pan", -1.0f);
    ap.set("h01_pmDepth", 159.1074f);
    ap.set("h01_pmShape", 9.0f);
    ap.set("h01_sustain", 0.0f);
    ap.set("h01_vel", 0.0979f);
    ap.set("h01_volume", 0.9553f);
    ap.set("h02_amDepth", 0.7512f);
    ap.set("h02_amShape", 7.0f);
    ap.set("h02_decay", 6.553f);
    ap.set("h02_drift", 5.6139f);
    ap.set("h02_keyboard", -0.457f);
    ap.set("h02_pan", 1.0f);
    ap.set("h02_pmDepth", 156.9583f);
    ap.set("h02_pmShape", 8.0f);
    ap.set("h02_sustain", 0.0f);
    ap.set("h02_vel", 0.102f);
    ap.set("h02_volume", 1.0f);
    ap.set("h03_glide", 0.0039f);
    ap.set("character", 7.0f);
    ap.set("clipType", 7.0f); // Print
    ap.set("echoAge", 0.4578f);
    ap.set("echoFeedback", 0.0f);
    ap.set("echoMix", 0.2556f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.0954f);
    ap.set("echoType", 1.0f); // Bucket brigade
    ap.set("masterGain", -1.5f);
    ap.set("noise_attack", 0.0005f);
    ap.set("noise_colour", 0.5715f);
    ap.set("noise_decay", 0.0195f);
    ap.set("noise_keyboard", 0.408f);
    ap.set("noise_release", 0.0027f);
    ap.set("noise_string", 0.9961f);
    ap.set("noise_stringDamp", 1.0f);
    ap.set("noise_stringDecay", 8.1324f);
    ap.set("noise_stringPoint", 0.2188f);
    ap.set("noise_sustain", 0.0f);
    ap.set("noise_vel", 0.7166f);
    ap.set("noise_volume", 0.5988f);
    ap.set("reverbDamp", 0.1063f);
    ap.set("reverbDecay", 0.4002f);
    ap.set("reverbMix", 0.072f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0066f);
    return true;
  }
  if (name == "FM Perc Piano") {
    ap.neutralBase();

    // Three partials heard on FM, each driven by another: the fundamental by
    // the octave, the octave by a silent tenth partial feeding back on itself,
    // and the twelfth by a silent fourth doing the same. Velocity raises the
    // modulators far more than the fundamental, so a soft note is close to a
    // sine and a hard one is bright and struck. The noise channel's string
    // starts each note with a short strike.
    ap.oscTable(params::velSuffix,
                {0.0483f, 0.4941f, 0.4172f, 0.4234f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.5739f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f});
    ap.set("h01_amDepth", 0.0821f);
    ap.set("h01_attack", -0.4408f);
    ap.set("h01_decay", 7.0816f);
    ap.set("h01_keyboard", 0.0098f);
    ap.set("h01_pmDepth", 152.9908f);
    ap.set("h01_pmShape", 9.0f);
    ap.set("h01_release", 0.1792f);
    ap.set("h01_sustain", 0.0f);
    ap.set("h01_volume", 1.0f);
    ap.set("h02_amDepth", 0.7502f);
    ap.set("h02_attack", 0.0002f);
    ap.set("h02_decay", 4.6198f);
    ap.set("h02_drift", 3.5096f);
    ap.set("h02_keyboard", 0.252f);
    ap.set("h02_offLevel", 0.5457f);
    ap.set("h02_pan", -0.301f);
    ap.set("h02_pmDepth", 201.739f);
    ap.set("h02_pmShape", 17.0f);
    ap.set("h02_release", 0.0345f);
    ap.set("h02_strike", 0.1033f);
    ap.set("h02_sustain", 0.0f);
    ap.set("h02_swell", 0.005f);
    ap.set("h02_volume", 0.4466f);
    ap.set("h03_amDepth", 0.211f);
    ap.set("h03_amRate", 3.9278f);
    ap.set("h03_attack", 0.0002f);
    ap.set("h03_decay", 4.3367f);
    ap.set("h03_delay", 0.0036f);
    ap.set("h03_drift", 12.3506f);
    ap.set("h03_keyboard", 0.3827f);
    ap.set("h03_pan", 0.3004f);
    ap.set("h03_pmDepth", 243.9628f);
    ap.set("h03_pmShape", 11.0f);
    ap.set("h03_release", 0.1287f);
    ap.set("h03_strike", 0.2685f);
    ap.set("h03_sustain", 0.0f);
    ap.set("h03_swell", 0.003f);
    ap.set("h03_volume", 0.1786f);
    ap.set("h04_amDepth", 0.239f);
    ap.set("h04_amRate", 1.1806f);
    ap.set("h04_attack", 0.0002f);
    ap.set("h04_decay", 1.1398f);
    ap.set("h04_delay", 0.0009f);
    ap.set("h04_drift", 2.7859f);
    ap.set("h04_keyboard", 0.3441f);
    ap.set("h04_offLevel", 0.5878f);
    ap.set("h04_pmDepth", 183.9381f);
    ap.set("h04_pmShape", 11.0f);
    ap.set("h04_release", 0.0119f);
    ap.set("h04_strike", 0.2688f);
    ap.set("h04_sustain", 0.2282f);
    ap.set("h04_swell", 0.0039f);
    ap.set("h05_drift", 0.0037f);
    ap.set("h10_amDepth", 0.3643f);
    ap.set("h10_amRate", 5.0543f);
    ap.set("h10_amShape", 6.0f);
    ap.set("h10_attack", 0.0002f);
    ap.set("h10_decay", 0.1607f);
    ap.set("h10_delay", 0.0016f);
    ap.set("h10_drift", 3.4869f);
    ap.set("h10_offLevel", 0.1566f);
    ap.set("h10_pmDepth", 262.7296f);
    ap.set("h10_pmShape", 17.0f);
    ap.set("h10_release", 0.0159f);
    ap.set("h10_strike", 0.1275f);
    ap.set("h10_sustain", 0.0f);
    ap.set("h10_swell", 0.0021f);
    ap.set("h10_tune", 0.553f);
    ap.set("character", 7.0f);
    ap.set("clipType", 5.0f); // Console
    ap.set("echoAge", 0.7495f);
    ap.set("echoFeedback", 0.1172f);
    ap.set("echoMix", 0.1812f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.0906f);
    ap.set("lofiBits", 3.0f); // 10 bits
    ap.set("masterGain", -7.0f);
    ap.set("noise_amDepth", 0.2289f);
    ap.set("noise_amRate", 3.6162f);
    ap.set("noise_amShape", 6.0f);
    ap.set("noise_attack", 0.0002f);
    ap.set("noise_colour", 0.0693f);
    ap.set("noise_decay", 0.0087f);
    ap.set("noise_keyboard", 0.8135f);
    ap.set("noise_offLevel", 0.2125f);
    ap.set("noise_release", 0.0114f);
    ap.set("noise_string", 0.5932f);
    ap.set("noise_stringDamp", 0.997f);
    ap.set("noise_stringDecay", 7.8738f);
    ap.set("noise_stringPoint", 1.0f);
    ap.set("noise_sustain", 0.0f);
    ap.set("noise_swell", 0.0051f);
    ap.set("noise_vel", 0.7942f);
    ap.set("noise_volume", 1.0f);
    ap.set("resonatorDamp", 0.5531f);
    ap.set("resonatorDecay", 0.3056f);
    ap.set("resonatorMix", 0.1484f);
    ap.set("resonatorMode", 3.0f); // Octave
    ap.set("reverbDamp", 0.2559f);
    ap.set("reverbDecay", 0.5333f);
    ap.set("reverbMix", 0.1488f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.016f);
    ap.set("track", 1.7f);
    ap.set("wobble", 0.0838f);
    return true;
  }
  if (name == "FM Space Choir") {
    ap.neutralBase();

    ap.oscTable(params::attackSuffix,
                {0.0007f, 0.3597f, 5.0f, 5.0f, 0.0008f, 0.1251f, 2.15f, 0.1251f,
                 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f,
                 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f,
                 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f,
                 0.0008f, 0.0008f, 0.0008f});
    ap.oscTable(params::releaseSuffix,
                {0.0186f, 7.607f, 2.6625f, 2.6625f, 0.008f, 0.8041f, 0.008f,
                 0.8041f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f,
                 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f,
                 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f,
                 0.008f, 0.008f});
    ap.set("h01_decay", 12.8837f);
    ap.set("h01_drift", 0.4134f);
    ap.set("h01_keyboard", -0.4907f);
    ap.set("h01_pmDepth", 116.1069f);
    ap.set("h01_pmRate", 0.01f);
    ap.set("h01_pmShape", 8.0f);
    ap.set("h01_sustain", 0.0f);
    ap.set("h01_vel", 0.1418f);
    ap.set("h01_volume", 1.0f);
    ap.set("h02_amDepth", 1.0f);
    ap.set("h02_amRate", 1.5017f);
    ap.set("h02_amShape", 2.0f);
    ap.set("h02_decay", 6.2601f);
    ap.set("h02_drift", 10.8509f);
    ap.set("h02_pmDepth", 185.5592f);
    ap.set("h02_pmRate", 3.5198f);
    ap.set("h02_strike", 0.0416f);
    ap.set("h02_sustain", 0.0f);
    ap.set("h02_sync", 1.0f);
    ap.set("h02_vel", 0.8002f);
    ap.set("h02_volume", 1.0f);
    ap.set("h03_amDepth", 0.2988f);
    ap.set("h03_amShape", 10.0f);
    ap.set("h03_decay", 3.8985f);
    ap.set("h03_drift", 6.3198f);
    ap.set("h03_glide", 0.3735f);
    ap.set("h03_keyboard", -0.4907f);
    ap.set("h03_pan", 1.0f);
    ap.set("h03_pmDepth", 714.013f);
    ap.set("h03_pmRate", 0.01f);
    ap.set("h03_pmShape", 9.0f);
    ap.set("h03_strike", 0.1254f);
    ap.set("h03_sustain", 0.0f);
    ap.set("h03_vel", 0.802f);
    ap.set("h03_volume", 0.398f);
    ap.set("h04_amDepth", 0.2988f);
    ap.set("h04_amShape", 9.0f);
    ap.set("h04_decay", 3.8985f);
    ap.set("h04_drift", 6.3142f);
    ap.set("h04_glide", 0.3735f);
    ap.set("h04_keyboard", -0.4907f);
    ap.set("h04_pan", -1.0f);
    ap.set("h04_pmDepth", 714.013f);
    ap.set("h04_pmRate", 0.01f);
    ap.set("h04_pmShape", 9.0f);
    ap.set("h04_strike", 0.1292f);
    ap.set("h04_sustain", 0.0f);
    ap.set("h04_vel", 0.8025f);
    ap.set("h04_volume", 0.3976f);
    ap.set("h05_mute", 1.0f);
    ap.set("h05_pmDepth", 1200.0f);
    ap.set("h05_pmRate", 0.7596f);
    ap.set("h06_aftertouch", 0.4957f);
    ap.set("h06_amDepth", 0.7003f);
    ap.set("h06_amRate", 3.201f);
    ap.set("h06_amShape", 6.0f);
    ap.set("h06_decay", 14.326f);
    ap.set("h06_drift", 3.4967f);
    ap.set("h06_glide", 0.223f);
    ap.set("h06_keyboard", 0.5215f);
    ap.set("h06_pan", -1.0f);
    ap.set("h06_pmDepth", 29.1632f);
    ap.set("h06_pmRate", 5.1531f);
    ap.set("h06_strike", 0.6779f);
    ap.set("h06_sustain", 0.0f);
    ap.set("h06_vel", 1.0f);
    ap.set("h07_amDepth", 0.6972f);
    ap.set("h07_amShape", 8.0f);
    ap.set("h07_decay", 6.1953f);
    ap.set("h07_delay", 0.0406f);
    ap.set("h07_drift", 3.3611f);
    ap.set("h07_pmDepth", 250.8838f);
    ap.set("h07_pmShape", 4.0f);
    ap.set("h07_sustain", 0.0f);
    ap.set("h07_vel", 0.6107f);
    ap.set("h07_volume", 0.8419f);
    ap.set("h08_aftertouch", 0.4998f);
    ap.set("h08_amDepth", 0.7035f);
    ap.set("h08_amRate", 2.2781f);
    ap.set("h08_amShape", 6.0f);
    ap.set("h08_decay", 14.326f);
    ap.set("h08_drift", 3.4967f);
    ap.set("h08_glide", 0.223f);
    ap.set("h08_keyboard", 0.5215f);
    ap.set("h08_pan", 1.0f);
    ap.set("h08_pmDepth", 26.381f);
    ap.set("h08_pmRate", 5.5941f);
    ap.set("h08_strike", 0.6779f);
    ap.set("h08_sustain", 0.0f);
    ap.set("h08_vel", 1.0f);
    ap.set("h09_mute", 1.0f);
    ap.set("h10_mute", 1.0f);
    ap.set("h11_mute", 1.0f);
    ap.set("h12_mute", 1.0f);
    ap.set("h13_mute", 1.0f);
    ap.set("h14_mute", 1.0f);
    ap.set("h15_mute", 1.0f);
    ap.set("h16_mute", 1.0f);
    ap.set("h17_mute", 1.0f);
    ap.set("h18_mute", 1.0f);
    ap.set("h19_mute", 1.0f);
    ap.set("h20_mute", 1.0f);
    ap.set("h21_mute", 1.0f);
    ap.set("h22_mute", 1.0f);
    ap.set("h23_mute", 1.0f);
    ap.set("h24_mute", 1.0f);
    ap.set("h25_mute", 1.0f);
    ap.set("h26_mute", 1.0f);
    ap.set("h27_mute", 1.0f);
    ap.set("h28_mute", 1.0f);
    ap.set("h29_mute", 1.0f);
    ap.set("h30_mute", 1.0f);
    ap.set("h31_mute", 1.0f);
    ap.set("h32_mute", 1.0f);
    ap.set("character", 3.0f);
    ap.set("clipType", 6.0f);
    ap.set("echoAge", 0.5408f);
    ap.set("echoFeedback", 0.638f);
    ap.set("echoMix", 0.203f);
    ap.set("echoOn", 1.0f);
    ap.set("lofiBits", 4.0f);
    ap.set("lofiRate", 2.0f);
    ap.set("masterGain", -6.0f);
    ap.set("noise_amDepth", 1.0f);
    ap.set("noise_amRate", 1.2177f);
    ap.set("noise_amShape", 2.0f);
    ap.set("noise_colour", 0.6409f);
    ap.set("noise_decay", 10.1374f);
    ap.set("noise_keyboard", 0.6134f);
    ap.set("noise_pan", 0.225f);
    ap.set("noise_string", 0.7621f);
    ap.set("noise_stringDamp", 1.0f);
    ap.set("noise_stringDecay", 7.4793f);
    ap.set("noise_stringPoint", 0.9596f);
    ap.set("noise_sustain", 0.0f);
    ap.set("noise_vel", 0.9091f);
    ap.set("noise_volume", 0.0592f);
    ap.set("reverbDamp", 0.1417f);
    ap.set("reverbDecay", 5.3646f);
    ap.set("reverbMix", 0.199f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.016f);
    ap.set("stretch", 0.1165f);
    ap.set("track", 2.0f);
    ap.set("wobble", 0.0902f);
    return true;
  }

  if (name == "FM String Machine") {
    ap.neutralBase();

    // A fundamental on FM feeding back on its own pitch, which leans its sine
    // towards a sawtooth, and modulating the next three partials, with the
    // octave and the twelfth spread apart and slowly wavering like an
    // ensemble's voices.
    ap.oscTable(params::velSuffix,
                {0.228f, 0.8995f, 0.9001f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f});
    ap.set("h01_amDepth", 0.2497f);
    ap.set("h01_amRate", 5.2095f);
    ap.set("h01_amShape", 6.0f);
    ap.set("h01_attack", 0.0056f);
    ap.set("h01_decay", 4.7107f);
    ap.set("h01_keyboard", -0.3788f);
    ap.set("h01_pmDepth", 208.0051f);
    ap.set("h01_pmShape", 8.0f);
    ap.set("h01_release", 0.8149f);
    ap.set("h01_strike", 0.5773f);
    ap.set("h01_sustain", 0.8164f);
    ap.set("h01_volume", 1.0f);
    ap.set("h02_amDepth", 0.1989f);
    ap.set("h02_amRate", 1.1458f);
    ap.set("h02_amShape", 6.0f);
    ap.set("h02_attack", 0.0212f);
    ap.set("h02_decay", 2.0353f);
    ap.set("h02_drift", 6.673f);
    ap.set("h02_pan", 1.0f);
    ap.set("h02_pmDepth", 719.2926f);
    ap.set("h02_pmShape", 8.0f);
    ap.set("h02_strike", 1.0f);
    ap.set("h02_sustain", 0.6595f);
    ap.set("h02_volume", 1.0f);
    ap.set("h03_amDepth", 0.1995f);
    ap.set("h03_amRate", 0.9453f);
    ap.set("h03_amShape", 6.0f);
    ap.set("h03_attack", 0.0213f);
    ap.set("h03_decay", 2.0353f);
    ap.set("h03_drift", 6.6627f);
    ap.set("h03_pan", -1.0f);
    ap.set("h03_pmDepth", 717.6801f);
    ap.set("h03_pmShape", 8.0f);
    ap.set("h03_strike", 1.0f);
    ap.set("h03_sustain", 0.6595f);
    ap.set("h03_volume", 1.0f);
    ap.set("h04_aftertouch", 0.5992f);
    ap.set("h04_amDepth", 0.4107f);
    ap.set("h04_amShape", 6.0f);
    ap.set("h04_attack", 0.0191f);
    ap.set("h04_decay", 0.7634f);
    ap.set("h04_drift", 3.7861f);
    ap.set("h04_keyboard", 0.5012f);
    ap.set("h04_pmDepth", 1200.0f);
    ap.set("h04_pmShape", 8.0f);
    ap.set("h04_strike", 1.0f);
    ap.set("h04_volume", 0.2513f);
    ap.set("character", 7.0f);
    ap.set("clipType", 6.0f); // Cassette
    ap.set("echoAge", 0.6193f);
    ap.set("echoFeedback", 0.38f);
    ap.set("echoMix", 0.2193f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.1205f);
    ap.set("echoType", 1.0f); // Bucket brigade
    ap.set("lofiBits", 3.0f); // 10 bits
    ap.set("masterGain", -6.5f);
    ap.set("noise_amDepth", 0.5013f);
    ap.set("noise_amRate", 3.2099f);
    ap.set("noise_amShape", 6.0f);
    ap.set("noise_attack", 0.0014f);
    ap.set("noise_colour", 0.7131f);
    ap.set("noise_decay", 1.7041f);
    ap.set("noise_keyboard", 0.3797f);
    ap.set("noise_release", 0.5854f);
    ap.set("noise_strike", 0.7704f);
    ap.set("noise_sustain", 0.2057f);
    ap.set("noise_vel", 0.868f);
    ap.set("noise_volume", 0.3563f);
    ap.set("reverbDamp", 0.2464f);
    ap.set("reverbDecay", 4.0341f);
    ap.set("reverbMix", 0.3001f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0238f);
    ap.set("reverbType", 1.0f); // Modulated Plate
    ap.set("track", 0.4f);
    ap.set("wobble", 0.0579f);
    return true;
  }
  if (name == "Glass Armonica") {
    ap.neutralBase();

    // Wet fingers on glass. Each partial arrives later and vibrates faster
    // than the one below it.
    ap.oscTable(params::pmRateSuffix,
                {4.8f, 5.1f, 5.4f, 5.7f, 6.0f, 6.3f, 6.6f, 6.9f, 7.2f, 7.5f,
                 7.8f, 8.1f, 8.4f, 8.7f, 9.0f, 9.3f, 9.6f, 9.9f, 10.2f, 10.5f,
                 10.8f, 11.1f, 11.4f, 11.7f, 12.0f, 12.3f, 12.6f, 12.9f, 13.2f,
                 13.5f, 13.8f, 14.1f});
    ap.allOsc(params::pmDepthSuffix, [](int) { return 3.0; });
    ap.allOsc(params::driftSuffix, [](int) { return 9.0; });
    ap.oscTable(params::attackSuffix,
                {0.59f, 0.68f, 0.77f, 0.86f, 0.95f, 1.04f, 1.13f, 1.22f, 1.31f,
                 1.4f, 1.49f, 1.58f, 1.67f, 1.76f, 1.85f, 1.94f, 2.03f, 2.12f,
                 2.21f, 2.3f, 2.39f, 2.48f, 2.57f, 2.66f, 2.75f, 2.84f, 2.93f,
                 3.02f, 3.11f, 3.2f, 3.29f, 3.38f});
    ap.allOsc(params::decaySuffix, [](int) { return 6.0; });
    ap.allOsc(params::sustainSuffix, [](int) { return 0.75; });
    ap.allOsc(params::swellSuffix, [](int) { return 0.4; });
    ap.allOsc(params::offLevelSuffix, [](int) { return 0.85; });
    ap.allOsc(params::releaseSuffix, [](int) { return 2.5; });
    ap.oscTable(params::volumeSuffix,
                {0.9f, 0.0f, 0.2317f, 0.0f, 0.1621f, 0.0f, 0.1281f, 0.0f,
                 0.1074f, 0.0f, 0.0933f, 0.0f, 0.083f, 0.0f, 0.0751f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f});
    ap.oscTable(params::panSuffix,
                {0.0f, 0.0f, 0.2324f, -0.2324f, -0.3286f, 0.3286f, 0.4025f,
                 -0.4025f, -0.4648f, 0.4648f, 0.5196f, -0.5196f, -0.5692f,
                 0.5692f, 0.6148f, -0.6148f, -0.6573f, 0.6573f, 0.6971f,
                 -0.6971f, -0.7348f, 0.7348f, 0.7707f, -0.7707f, -0.805f,
                 0.805f, 0.8379f, -0.8379f, -0.8695f, 0.8695f, 0.9f, -0.9f});
    ap.set("masterGain", -10.0f);
    ap.set("stretch", 180.0f);
    ap.set("track", 4.0f);
    ap.character(Character::Bulb);
    ap.set("echoOn", 1.0f);
    ap.set("echoMix", 0.2385f);
    ap.set("echoAge", 0.2727f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbMix", 0.45f);
    ap.set("reverbDecay", 6.0f);
    ap.set("reverbDamp", 0.25f);
    return true;
  }
  if (name == "Glide") {
    ap.neutralBase();

    // A pad that arrives from the bottom up: glide times grow up the series,
    // and velocity brings in the top and a noise burst, so it plays round
    // when soft and bright when hard.

    ap.oscTable(params::glideSuffix,
                {0.0002f, 0.0055f, 0.0119f, 0.0191f, 0.0274f, 0.0369f, 0.0478f,
                 0.0603f, 0.0746f, 0.0909f, 0.1096f, 0.1311f, 0.1556f, 0.1838f,
                 0.216f, 0.2528f, 0.2951f, 0.3434f, 0.3988f, 0.4622f, 0.5348f,
                 0.618f, 0.7132f, 0.8222f, 0.9471f, 1.0901f, 1.2538f, 1.4414f,
                 1.6561f, 1.902f, 2.1835f, 2.506f});
    ap.oscTable(params::pmRateSuffix,
                {2.4934f, 2.6246f, 2.7658f, 2.9148f, 3.0716f, 3.237f, 3.4113f,
                 3.595f, 3.7885f, 3.9925f, 4.2073f, 4.4338f, 4.6726f, 4.9241f,
                 5.1892f, 5.4685f, 5.7631f, 6.0733f, 6.4002f, 6.7447f, 7.1079f,
                 7.4905f, 7.8937f, 8.3187f, 8.7664f, 9.2384f, 9.7359f, 10.26f,
                 10.8122f, 11.3944f, 12.0076f, 12.6481f});
    ap.oscTable(params::pmDepthSuffix,
                {0.0023f, 0.079f, 0.1695f, 0.2731f, 0.3918f, 0.5278f, 0.6835f,
                 0.8619f, 1.0661f, 1.3001f, 1.5681f, 1.8751f, 2.2266f, 2.6293f,
                 3.0905f, 3.6187f, 4.2237f, 4.9167f, 5.7104f, 6.6195f, 7.6607f,
                 8.8533f, 10.2192f, 11.7837f, 13.5756f, 15.628f, 17.9789f,
                 20.6712f, 23.755f, 27.2872f, 31.3326f, 35.9661f});
    ap.oscTable(params::driftSuffix,
                {0.6306f, 1.5412f, 1.612f, 1.684f, 1.7572f, 1.8316f, 1.9072f,
                 1.984f, 2.0621f, 2.1415f, 2.2222f, 2.3042f, 2.3875f, 2.4723f,
                 2.5584f, 2.6459f, 2.7349f, 2.8253f, 2.9172f, 3.0107f, 3.1056f,
                 3.2021f, 3.3003f, 3.4f, 3.5013f, 3.6044f, 3.7091f, 3.8155f,
                 3.9237f, 4.0337f, 4.1455f, 4.2591f});
    ap.oscTable(params::strikeSuffix,
                {0.862f, 0.866f, 0.6838f, 0.8743f, 0.6921f, 0.6962f, 0.7003f,
                 0.8908f, 0.7085f, 0.7127f, 0.7168f, 0.7209f, 0.725f, 0.7291f,
                 0.7333f, 0.9237f, 0.7415f, 0.7456f, 0.7498f, 0.7539f, 0.758f,
                 0.7621f, 0.7662f, 0.7704f, 0.7745f, 0.7786f, 0.7827f, 0.7868f,
                 0.791f, 0.7951f, 0.7992f, 0.9896f});
    ap.oscTable(params::attackSuffix,
                {0.0075f, 0.0067f, 0.006f, 0.0054f, 0.0048f, 0.0043f, 0.0039f,
                 0.0034f, 0.0031f, 0.0028f, 0.0025f, 0.0022f, 0.002f, 0.0018f,
                 0.0016f, 0.0014f, 0.0013f, 0.0011f, 0.001f, 0.0009f, 0.0008f,
                 0.0007f, 0.0007f, 0.0006f, 0.0005f, 0.0005f, 0.0004f, 0.0004f,
                 0.0003f, 0.0003f, 0.0003f, 0.0002f});
    ap.oscTable(params::decaySuffix,
                {5.7508f, 5.58f, 5.4145f, 5.2537f, 5.0978f, 4.9465f, 4.7995f,
                 4.657f, 4.5188f, 4.3846f, 4.2545f, 4.1282f, 4.0056f, 3.8868f,
                 3.7714f, 3.6595f, 3.5506f, 3.4453f, 3.343f, 3.2438f, 3.1475f,
                 3.054f, 2.9634f, 2.8754f, 2.7901f, 2.7072f, 2.6268f, 2.5488f,
                 2.4732f, 2.3997f, 2.3286f, 2.2615f});
    ap.oscTable(params::sustainSuffix,
                {0.948f, 0.6038f, 0.0997f, 0.1211f, 0.0f, 0.0142f, 0.0f,
                 0.0228f, 0.0f, 0.0f, 0.0f, 0.0115f, 0.0f, 0.0f, 0.0f, 0.0178f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.006f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0133f});
    ap.allOsc(params::amShapeSuffix, [](int) { return 6.0; });
    ap.oscTable(params::amRateSuffix,
                {2.7644f, 2.8991f, 3.0439f, 3.1959f, 3.3555f, 3.5231f, 3.699f,
                 3.8837f, 4.0776f, 4.2812f, 4.495f, 4.7195f, 4.9552f, 5.2026f,
                 5.4624f, 5.7351f, 6.0216f, 6.3222f, 6.6379f, 6.9693f, 7.3174f,
                 7.6828f, 8.0664f, 8.4692f, 8.8921f, 9.3362f, 9.8024f, 10.2919f,
                 10.8057f, 11.3454f, 11.9119f, 12.502f});
    ap.oscTable(params::amDepthSuffix,
                {0.4852f, 0.4984f, 0.5119f, 0.5253f, 0.5388f, 0.5523f, 0.5658f,
                 0.5793f, 0.5928f, 0.6063f, 0.6198f, 0.6333f, 0.6468f, 0.6603f,
                 0.6738f, 0.6873f, 0.7008f, 0.7143f, 0.7278f, 0.7413f, 0.7548f,
                 0.7683f, 0.7818f, 0.7953f, 0.8088f, 0.8222f, 0.8357f, 0.8492f,
                 0.8627f, 0.8762f, 0.8897f, 0.9032f});
  ap.oscTable(params::velSuffix,
              {0.0006f, 0.3558f, 0.3892f, 0.4253f, 0.4647f, 0.5501f, 0.5843f,
               0.6104f, 0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f,
               0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f,
               0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f,
               0.6139f, 0.6139f, 0.6139f, 0.6139f});
    ap.oscTable(params::volumeSuffix,
                {0.9998f, 0.9412f, 0.886f, 0.8339f, 0.7849f, 0.7388f, 0.6954f,
                 0.6545f, 0.6161f, 0.5799f, 0.5458f, 0.5138f, 0.4836f, 0.4552f,
                 0.4284f, 0.4033f, 0.3796f, 0.3573f, 0.3363f, 0.3165f, 0.2979f,
                 0.2804f, 0.264f, 0.2484f, 0.2339f, 0.2201f, 0.2072f, 0.195f,
                 0.1836f, 0.1728f, 0.1626f, 0.1533f});
    ap.set("h01_aftertouch", -0.2624f);
    ap.set("h02_aftertouch", 1.0f);
    ap.set("h02_pan", 0.3006f);
    ap.set("h03_aftertouch", 1.0f);
    ap.set("h03_pan", -0.4002f);
    ap.set("h04_aftertouch", 1.0f);
    ap.set("h04_pan", -0.6029f);
    ap.set("h05_pan", 1.0f);
    ap.set("h06_aftertouch", 0.8013f);
    ap.set("h06_pan", 1.0f);
    ap.set("h07_pan", -1.0f);
    ap.set("h08_aftertouch", 0.796f);
    ap.set("h08_pan", -1.0f);
    ap.set("h09_pan", 1.0f);
    ap.set("h10_pan", 1.0f);
    ap.set("h11_pan", -1.0f);
    ap.set("h12_aftertouch", 0.5992f);
    ap.set("h12_pan", 1.0f);
    ap.set("h13_pan", -1.0f);
    ap.set("h14_pan", 1.0f);
    ap.set("h15_pan", -1.0f);
    ap.set("h16_aftertouch", 0.599f);
    ap.set("h16_pan", -1.0f);
    ap.set("h17_pan", 1.0f);
    ap.set("h18_pan", 1.0f);
    ap.set("h19_pan", -1.0f);
    ap.set("h20_pan", -1.0f);
    ap.set("h21_pan", 1.0f);
    ap.set("h22_pan", 1.0f);
    ap.set("h23_pan", -1.0f);
    ap.set("h24_aftertouch", 0.3951f);
    ap.set("h24_pan", 1.0f);
    ap.set("h25_pan", -1.0f);
    ap.set("h26_pan", 1.0f);
    ap.set("h27_pan", -1.0f);
    ap.set("h28_pan", -1.0f);
    ap.set("h29_pan", -1.0f);
    ap.set("h30_pan", 1.0f);
    ap.set("h31_pan", 1.0f);
    ap.set("h32_aftertouch", 0.4034f);
    ap.set("h32_pan", -0.5384f);
    ap.set("character", 4.0f);
    ap.set("clipType", 2.0f);
    ap.set("echoAge", 0.1711f);
    ap.set("echoFeedback", 0.95f);
    ap.set("echoMix", 0.2179f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.0263f);
    ap.set("echoType", 2.0f);
    ap.set("glideMode", 1.0f);
    ap.set("lofiBits", 4.0f);
    ap.set("masterGain", -14.0f);
    ap.set("noise_amDepth", 0.5151f);
    ap.set("noise_amRate", 1.0407f);
    ap.set("noise_amShape", 6.0f);
    ap.set("noise_attack", 0.0013f);
    ap.set("noise_colour", 1.0f);
    ap.set("noise_decay", 2.0169f);
    ap.set("noise_strike", 1.0f);
    ap.set("noise_sustain", 0.0f);
    ap.set("noise_vel", 0.6061f);
    ap.set("noise_volume", 0.1951f);
    ap.set("reverbDamp", 0.0f);
    ap.set("reverbDecay", 4.4853f);
    ap.set("reverbMix", 0.2034f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0172f);
    ap.set("stretch", 0.1942f);
    ap.set("track", 2.6f);
    ap.set("wobble", 0.104f);
    return true;
  }
  if (name == "Glockenspiel") {
    ap.neutralBase();

    // A struck bar. Every partial decays, the 4th and 11th partials carry the
    // tone, and STRETCH pulls the series in.

    ap.oscTable(params::driftSuffix,
                {0.9934f, 0.9934f, 0.9934f, 0.2805f, 0.9934f, 0.9934f, 0.9934f,
                 0.9934f, 0.9934f, 0.9934f, 0.9934f, 0.9934f, 0.9934f, 0.9934f,
                 0.9934f, 0.9934f, 0.9934f, 0.9934f, 0.9934f, 0.9934f, 0.9934f,
                 0.9934f, 0.9934f, 0.9934f, 0.9934f, 0.9934f, 0.9934f, 0.9934f,
                 0.9934f, 0.9934f, 0.9934f, 0.9934f});
    ap.oscTable(params::strikeSuffix,
                {0.3363f, 0.3175f, 0.2982f, 0.2753f, 0.2753f, 0.2753f, 0.2753f,
                 0.2753f, 0.2753f, 0.2753f, 0.2753f, 0.2753f, 0.2753f, 0.2753f,
                 0.2753f, 0.2753f, 0.2753f, 0.2753f, 0.2753f, 0.2753f, 0.2753f,
                 0.2753f, 0.2753f, 0.2753f, 0.2753f, 0.2753f, 0.2753f, 0.2753f,
                 0.2753f, 0.2753f, 0.2753f, 0.2753f});
    ap.allOsc(params::attackSuffix, [](int) { return 0.0002; });
    ap.allOsc(params::sustainSuffix, [](int) { return 0.0; });
    ap.allOsc(params::swellSuffix, [](int) { return 0.0; });
    ap.oscTable(params::releaseSuffix,
                {0.6f, 0.6f, 0.6f, 3.0311f, 0.9621f, 0.8747f, 0.7735f, 1.515f,
                 0.6928f, 0.6f, 0.5046f, 2.179f, 0.6f, 0.6f, 0.6f, 0.6f, 0.6f,
                 0.7617f, 1.0844f, 0.5343f, 0.9768f, 0.6f, 0.3576f, 0.6f, 0.6f,
                 0.5357f, 0.3522f, 0.3207f, 0.5424f, 0.6f, 0.455f, 0.6f});
    ap.allOsc(params::amShapeSuffix, [](int) { return 6.0; });
    ap.oscTable(params::amRateSuffix,
                {0.4507f, 0.3367f, 0.3192f, 0.3188f, 1.7937f, 0.3947f, 0.3157f,
                 0.3612f, 0.2803f, 0.3114f, 0.3398f, 0.3309f, 0.2776f, 0.3546f,
                 0.3398f, 0.3641f, 0.3412f, 0.3562f, 0.3752f, 0.3379f, 0.4139f,
                 0.287f, 0.2555f, 0.2554f, 0.3136f, 0.3539f, 0.3425f, 0.3351f,
                 0.3115f, 0.3356f, 0.3883f, 0.3507f});
    ap.allOsc(params::amDepthSuffix, [](int) { return 0.2584; });
  ap.oscTable(params::velSuffix,
              {0.6078f, 0.545f,  0.5432f, 0.4327f, 0.5203f, 0.5256f, 0.531f,
               0.5364f, 0.5419f, 0.5475f, 0.5531f, 0.5588f, 0.5646f, 0.5705f,
               0.5764f, 0.5825f, 0.5886f, 0.5948f, 0.6011f, 0.6075f, 0.6139f,
               0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f,
               0.6139f, 0.6139f, 0.6139f, 0.6139f});
    ap.oscTable(params::volumeSuffix,
                {0.0015f, 0.0026f, 0.0097f, 1.0f, 0.0094f, 0.0059f, 0.0073f,
                 0.0116f, 0.0228f, 0.0099f, 0.999f, 0.0184f, 0.02f, 0.0071f,
                 0.0081f, 0.0069f, 0.0084f, 0.0552f, 0.1701f, 0.0581f, 0.023f,
                 0.0192f, 0.2846f, 0.0075f, 0.0049f, 0.0055f, 0.0214f, 0.0248f,
                 0.0237f, 0.036f, 0.0131f, 0.009f});
    ap.set("h01_delay", 0.0028f);
    ap.set("h01_pan", -0.2625f);
    ap.set("h02_delay", 0.0037f);
    ap.set("h02_pan", -0.8672f);
    ap.set("h03_pan", 0.3516f);
    ap.set("h03_tune", 0.0f);
    ap.set("h04_decay", 3.0326f);
    ap.set("h05_decay", 0.9628f);
    ap.set("h05_delay", 0.0005f);
    ap.set("h05_pan", -1.0f);
    ap.set("h06_decay", 0.8749f);
    ap.set("h06_delay", 0.0001f);
    ap.set("h06_pan", 1.0f);
    ap.set("h07_decay", 0.7723f);
    ap.set("h07_delay", 0.0005f);
    ap.set("h07_pan", -1.0f);
    ap.set("h08_decay", 1.5234f);
    ap.set("h08_delay", 0.0036f);
    ap.set("h08_pan", 1.0f);
    ap.set("h08_tune", 0.0f);
    ap.set("h09_decay", 0.6925f);
    ap.set("h09_delay", 0.0003f);
    ap.set("h09_pan", -0.7041f);
    ap.set("h09_tune", 0.0f);
    ap.set("h10_delay", 0.0011f);
    ap.set("h10_pan", 1.0f);
    ap.set("h11_decay", 0.5041f);
    ap.set("h11_delay", 0.0035f);
    ap.set("h12_decay", 2.1821f);
    ap.set("h12_delay", 0.001f);
    ap.set("h12_pan", 0.6994f);
    ap.set("h13_delay", 0.0001f);
    ap.set("h13_pan", -1.0f);
    ap.set("h13_tune", 0.0f);
    ap.set("h14_delay", 0.0007f);
    ap.set("h14_pan", -1.0f);
    ap.set("h15_pan", 1.0f);
    ap.set("h16_pan", 1.0f);
    ap.set("h17_pan", -1.0f);
    ap.set("h17_tune", 0.0f);
    ap.set("h18_decay", 0.7612f);
    ap.set("h18_delay", 0.0039f);
    ap.set("h18_pan", -1.0f);
    ap.set("h19_decay", 1.075f);
    ap.set("h19_delay", 0.0f);
    ap.set("h20_decay", 0.5343f);
    ap.set("h20_delay", 0.0006f);
    ap.set("h20_pan", 1.0f);
    ap.set("h21_decay", 0.9769f);
    ap.set("h21_delay", 0.0001f);
    ap.set("h21_pan", 1.0f);
    ap.set("h21_tune", 0.3493f);
    ap.set("h22_delay", 0.0007f);
    ap.set("h22_pan", -1.0f);
    ap.set("h23_decay", 0.358f);
    ap.set("h23_delay", 0.0f);
    ap.set("h24_delay", 0.0027f);
    ap.set("h24_pan", -1.0f);
    ap.set("h25_delay", 0.0023f);
    ap.set("h25_pan", 1.0f);
    ap.set("h26_decay", 0.5358f);
    ap.set("h26_delay", 0.0025f);
    ap.set("h26_pan", 1.0f);
    ap.set("h27_decay", 0.3528f);
    ap.set("h27_pan", -1.0f);
    ap.set("h28_decay", 0.3206f);
    ap.set("h28_delay", 0.0029f);
    ap.set("h28_pan", -1.0f);
    ap.set("h29_decay", 0.5421f);
    ap.set("h29_delay", 0.0f);
    ap.set("h29_pan", 1.0f);
    ap.set("h30_delay", 0.0011f);
    ap.set("h30_pan", 0.0025f);
    ap.set("h31_decay", 0.4541f);
    ap.set("h31_pan", 1.0f);
    ap.set("h32_delay", 0.0004f);
    ap.set("echoAge", 0.6191f);
    ap.set("echoFeedback", 0.2139f);
    ap.set("echoMix", 0.0989f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.0726f);
    ap.set("masterGain", -6.0f);
    ap.set("noise_amShape", 6.0f);
    ap.set("noise_attack", 0.0002f);
    ap.set("noise_colour", 0.2254f);
    ap.set("noise_decay", 0.0329f);
    ap.set("noise_release", 0.0325f);
    ap.set("noise_strike", 0.2594f);
    ap.set("noise_sustain", 0.0f);
    ap.set("noise_swell", 0.0f);
    ap.set("noise_vel", 0.5642f);
    ap.set("noise_volume", 0.1686f);
    ap.set("reverbDamp", 0.1863f);
    ap.set("reverbDecay", 1.1888f);
    ap.set("reverbMix", 0.1876f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0201f);
    ap.set("stretch", -293.8754f);
    ap.set("track", 3.9f);
    ap.character(Character::Bulb);
    return true;
  }
  if (name == "Init") {
    ap.neutralBase();

    // The neutral starting point: the first three partials alone.
    ap.allOsc(params::attackSuffix, [](int) { return 0.0008; });
    ap.allOsc(params::releaseSuffix, [](int) { return 0.008; });
    ap.oscTable(params::volumeSuffix,
                {0.7072f, 0.5005f, 0.2509f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f});
    return true;
  }
  if (name == "Just Saw") {
    ap.neutralBase();

    // Equal Saw with every partial at its just interval, to compare against
    // it.
    ap.allOsc(params::attackSuffix, [](int) { return 0.0002; });
    ap.allOsc(params::swellSuffix, [](int) { return 0.0; });
    ap.allOsc(params::releaseSuffix, [](int) { return 0.001; });
    ap.allOsc(params::velSuffix, [](int) { return 0.0002; });
    ap.allOsc(params::volumeSuffix, [](int n) { return 1.0 / n; });
    ap.set("masterGain", -16.0f);
    ap.set("stretch", -0.0515f);
    ap.set("track", 1.0f);
    return true;
  }
  if (name == "KarplusStrong") {
    ap.neutralBase();

    // A struck fundamental on Diode and a Karplus-Strong string from the
    // noise channel, ringing into the resonator in Piano mode.
    ap.oscTable(params::attackSuffix,
                {0.0003f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f,
                 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f,
                 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f,
                 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f,
                 0.0008f, 0.0008f, 0.0008f, 0.0008f});
    ap.oscTable(params::releaseSuffix,
                {0.0176f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f,
                 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f,
                 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f,
                 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.008f,
                 0.008f});
    ap.set("h01_decay", 3.647f);
    ap.set("h01_offLevel", 0.5028f);
    ap.set("h01_strike", 0.5285f);
    ap.set("h01_sustain", 0.0f);
    ap.set("h01_swell", 0.0045f);
    ap.set("h01_vel", 0.4405f);
    ap.set("h01_volume", 1.0f);
    ap.set("character", 3.0f);
    ap.set("clipType", 7.0f); // Print
    ap.set("echoAge", 0.4277f);
    ap.set("echoFeedback", 0.0815f);
    ap.set("echoMix", 0.1876f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.0857f);
    ap.set("masterGain", -6.0f);
    ap.set("noise_attack", 0.0004f);
    ap.set("noise_colour", 0.4056f);
    ap.set("noise_decay", 0.0186f);
    ap.set("noise_offLevel", 0.3956f);
    ap.set("noise_release", 0.0276f);
    ap.set("noise_strike", -0.5863f);
    ap.set("noise_string", 1.0f);
    ap.set("noise_stringDamp", 0.6798f);
    ap.set("noise_stringDecay", 5.8861f);
    ap.set("noise_stringPoint", 0.4773f);
    ap.set("noise_sustain", 0.0f);
    ap.set("noise_swell", 0.0f);
    ap.set("noise_vel", 0.6139f);
    ap.set("noise_volume", 1.0f);
    ap.set("resonatorDamp", 0.4846f);
    ap.set("resonatorDecay", 0.7712f);
    ap.set("resonatorMix", 0.3274f);
    ap.set("resonatorMode", 1.0f);
    ap.set("reverbDamp", 0.3643f);
    ap.set("reverbDecay", 0.3278f);
    ap.set("reverbMix", 0.2494f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0045f);
    return true;
  }
  if (name == "Lo-fi") {
    ap.neutralBase();

    // 8 kHz and 8 bits, soft, with very short partials arriving at different
    // times.
    ap.oscTable(params::pmRateSuffix,
                {3.8834f, 21.2852f, 0.0972f, 4.9283f, 17.7814f, 2.8067f,
                 0.1676f, 0.9272f, 1.6633f, 3.7316f, 0.1116f, 14.545f, 6.5233f,
                 4.7824f, 1.2715f, 0.4711f, 0.0608f, 0.1101f, 0.1461f, 2.0788f,
                 0.043f, 0.6334f, 0.0661f, 0.1739f, 1.3854f, 0.0197f, 4.2228f,
                 0.0672f, 0.3472f, 0.0387f, 0.1428f, 1.2742f});
    ap.allOsc(params::pmDepthSuffix, [](int) { return 2.289; });
    ap.allOsc(params::driftSuffix, [](int) { return 1.924; });
    ap.oscTable(params::delaySuffix,
                {0.0f, 0.0039f, 0.0056f, 0.2881f, 0.5021f, 0.9843f, 0.1565f,
                 2.3765f, 2.6168f, 0.1476f, 0.1542f, 1.4611f, 0.3912f, 0.177f,
                 0.186f, 1.0756f, 1.3428f, 0.2332f, 0.4968f, 0.3882f, 0.5911f,
                 2.008f, 1.0308f, 0.7547f, 0.3369f, 2.8682f, 1.6032f, 0.4201f,
                 0.4545f, 2.0399f, 3.0282f, 0.5853f});
    ap.oscTable(params::attackSuffix,
                {0.0003f, 0.0002f, 0.0002f, 0.0018f, 0.0006f, 0.0005f, 0.0004f,
                 0.0004f, 0.0011f, 0.0003f, 0.0005f, 0.0022f, 0.0011f, 0.0017f,
                 0.0003f, 0.0019f, 0.0012f, 0.0007f, 0.0008f, 0.0003f, 0.0004f,
                 0.0021f, 0.0003f, 0.002f, 0.0013f, 0.0004f, 0.0008f, 0.0003f,
                 0.0004f, 0.0006f, 0.0004f, 0.0007f});
    ap.oscTable(params::decaySuffix,
                {3.1228f, 1.5068f, 0.5113f, 0.2802f, 0.2479f, 0.2147f, 0.3166f,
                 0.224f, 0.2823f, 0.2899f, 0.2739f, 0.3249f, 0.2454f, 0.2596f,
                 0.2843f, 0.3139f, 0.206f, 0.2131f, 0.2841f, 0.2468f, 0.27f,
                 0.2899f, 0.2586f, 0.242f, 0.2999f, 0.2208f, 0.2639f, 0.2074f,
                 0.2711f, 0.2482f, 0.2425f, 0.2892f});
    ap.allOsc(params::sustainSuffix, [](int) { return 0.0; });
    ap.allOsc(params::swellSuffix, [](int) { return 0.0035; });
    ap.allOsc(params::releaseSuffix, [](int) { return 0.008; });
    ap.oscTable(params::amRateSuffix,
                {0.2388f, 0.4069f, 4.9033f, 0.4017f, 0.2053f, 3.028f, 6.2469f,
                 2.5264f, 0.3047f, 0.9233f, 1.2613f, 0.3841f, 0.6482f, 0.8451f,
                 3.0387f, 0.3679f, 0.1329f, 0.1558f, 0.2956f, 0.2195f, 2.5854f,
                 2.3155f, 1.3273f, 0.5301f, 1.9995f, 2.1026f, 0.2337f, 3.4038f,
                 0.896f, 0.7067f, 4.0197f, 0.16f});
    ap.oscTable(params::amDepthSuffix,
                {0.0f, 0.0f, 0.0307f, 0.4538f, 0.4538f, 0.4538f, 0.4538f,
                 0.4538f, 0.4538f, 0.4538f, 0.4538f, 0.4538f, 0.4538f, 0.4538f,
                 0.4538f, 0.4538f, 0.4538f, 0.4538f, 0.4538f, 0.4538f, 0.4538f,
                 0.4538f, 0.4538f, 0.4538f, 0.4538f, 0.4538f, 0.4538f, 0.4538f,
                 0.4538f, 0.4538f, 0.4538f, 0.4538f});
  ap.oscTable(params::velSuffix,
              {0.3539f, 0.4404f, 0.5423f, 0.4124f, 0.4164f, 0.4206f, 0.425f,
               0.4296f, 0.4344f, 0.4395f, 0.4448f, 0.4503f, 0.4562f, 0.4623f,
               0.4687f, 0.4755f, 0.4826f, 0.4902f, 0.4981f, 0.5065f, 0.5153f,
               0.5247f, 0.5346f, 0.5451f, 0.5562f, 0.5682f, 0.5808f, 0.5943f,
               0.6088f, 0.6139f, 0.6139f, 0.6139f});
    ap.oscTable(params::volumeSuffix,
                {1.0f, 0.7056f, 0.3536f, 0.1045f, 0.0426f, 0.0719f, 0.0443f,
                 0.1099f, 0.0462f, 0.0472f, 0.0482f, 0.0794f, 0.0505f, 0.0517f,
                 0.0529f, 0.1238f, 0.0557f, 0.0571f, 0.0587f, 0.0603f, 0.062f,
                 0.0638f, 0.0656f, 0.1023f, 0.0697f, 0.0719f, 0.0742f, 0.0766f,
                 0.0791f, 0.0818f, 0.0846f, 0.172f});
    ap.oscTable(params::panSuffix,
                {0.0f, -0.3032f, 0.4974f, -1.0f, 1.0f, -1.0f, 1.0f, -1.0f,
                 1.0f, -1.0f, 1.0f, -1.0f, 1.0f, -1.0f, 1.0f, -1.0f, 1.0f,
                 -1.0f, 1.0f, -1.0f, 1.0f, -1.0f, 1.0f, -1.0f, 1.0f, -1.0f,
                 1.0f, -1.0f, 1.0f, -1.0f, 1.0f, 0.0f});
    ap.set("clipType", 2.0f); // Asymmetric
    ap.set("masterGain", -8.0f);
    ap.set("track", 4.0f);
    ap.character(Character::Opamp);
    ap.set("wobble", 0.286f);
    ap.set("lofiRate", 5.0f);
    ap.set("lofiBits", 4.0f);
    ap.set("echoOn", 1.0f);
    ap.set("echoMix", 0.2973f);
    ap.set("echoTime", 0.1252f);
    ap.set("echoFeedback", 0.95f);
    ap.set("echoAge", 0.4795f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbMix", 0.2487f);
    ap.set("reverbDecay", 4.7067f);
    ap.set("reverbDamp", 0.1636f);
    ap.set("reverbPreDelay", 0.0098f);
    ap.set("noise_delay", 0.0008f);
    ap.set("noise_attack", 0.0036f);
    ap.set("noise_decay", 0.0582f);
    ap.set("noise_sustain", 0.045f);
    ap.set("noise_amDepth", 0.7308f);
    ap.set("noise_volume", 0.0635f);
    return true;
  }
  if (name == "Metallic Piano") {
    ap.neutralBase();

    // A thin, metallic upright piano.
    ap.allOsc(params::tuneSuffix, [](int) { return 0.9749; });
    ap.allOsc(params::driftSuffix, [](int) { return 2.4495; });
    ap.allOsc(params::strikeSuffix, [](int) { return 0.0914; });
    ap.oscTable(params::attackSuffix,
                {0.0006f, 0.0006f, 0.0006f, 0.0005f, 0.0005f, 0.0005f, 0.0005f,
                 0.0004f, 0.0004f, 0.0004f, 0.0004f, 0.0004f, 0.0004f, 0.0003f,
                 0.0003f, 0.0003f, 0.0003f, 0.0003f, 0.0003f, 0.0003f, 0.0002f,
                 0.0002f, 0.0002f, 0.0002f, 0.0002f, -0.1966f, -0.1966f,
                 -0.1966f, -0.1966f, -0.1966f, -0.1966f, -0.1966f});
    ap.oscTable(params::decaySuffix,
                {15.1891f, 3.3865f, 3.5589f, 1.343f, 2.414f, 2.5004f, 2.286f,
                 1.4501f, 2.146f, 1.4637f, 1.1309f, 0.9986f, 0.8418f, 0.7158f,
                 0.7392f, 0.7373f, 0.7102f, 0.6289f, 0.5348f, 0.6554f, 0.6151f,
                 0.6261f, 0.5308f, 0.4385f, 0.7859f, 0.4069f, 0.6861f, 0.1577f,
                 0.5653f, 0.2591f, 0.5891f, 0.2654f});
    ap.allOsc(params::sustainSuffix, [](int) { return 0.0; });
    ap.oscTable(params::swellSuffix,
                {0.2175f, 0.1886f, 0.1634f, 0.1416f, 0.1227f, 0.1063f, 0.092f,
                 0.0796f, 0.0688f, 0.0595f, 0.0514f, 0.0443f, 0.0382f, 0.0329f,
                 0.0283f, 0.0243f, 0.0208f, 0.0178f, 0.0152f, 0.0129f, 0.0109f,
                 0.0092f, 0.0077f, 0.0064f, 0.0053f, 0.0043f, 0.0035f, 0.0028f,
                 0.0021f, 0.0016f, 0.0011f, 0.0007f});
    ap.oscTable(params::offLevelSuffix,
                {0.0228f, 0.0222f, 0.0216f, 0.0209f, 0.0203f, 0.0196f, 0.019f,
                 0.0183f, 0.0177f, 0.0171f, 0.0164f, 0.0158f, 0.0151f, 0.0145f,
                 0.0138f, 0.0132f, 0.0126f, 0.0119f, 0.0113f, 0.0106f, 0.01f,
                 0.0093f, 0.0087f, 0.008f, 0.0074f, 0.0068f, 0.0061f, 0.0055f,
                 0.0048f, 0.0042f, 0.0035f, 0.0029f});
    ap.oscTable(params::releaseSuffix,
                {1.5044f, 1.1373f, 0.8582f, 0.6476f, 0.4887f, 0.3688f, 0.2783f,
                 0.21f, 0.1585f, 0.1196f, 0.0902f, 0.0681f, 0.0514f, 0.0388f,
                 0.0293f, 0.0221f, 0.0167f, 0.0126f, 0.0095f, 0.0072f, 0.0054f,
                 0.0041f, 0.0031f, 0.0023f, 0.0019f, 0.0018f, 0.0016f, 0.0015f,
                 0.0014f, 0.0013f, 0.0012f, 0.0011f});
    ap.oscTable(params::amRateSuffix,
                {4.2728f, 0.1641f, 1.4611f, 2.2503f, 4.0449f, 1.1424f, 8.2452f,
                 1.0735f, 1.8779f, 3.0976f, 3.4988f, 0.1528f, 0.1587f, 0.3564f,
                 0.101f, 0.6607f, 0.1287f, 1.0774f, 1.622f, 1.5115f, 0.1671f,
                 0.1553f, 0.1489f, 2.7681f, 1.0753f, 0.3813f, 3.6027f, 3.556f,
                 5.3563f, 7.6005f, 0.4627f, 0.1292f});
    ap.allOsc(params::amDepthSuffix, [](int) { return 0.0165; });
    ap.oscTable(params::velSuffix,
                {-0.0365f, 0.4581f, 0.4631f, 0.5242f, 0.5415f, 0.5611f, 0.5754f,
                 0.6016f, 0.6203f, 0.6409f, 0.6619f, 0.6801f, 0.7018f, 0.7188f,
                 0.7434f, 0.7633f, 0.7774f, 0.7955f, 0.8149f, 0.8207f, 0.8301f,
                 0.843f, 0.8489f, 0.8582f, 0.8717f, 0.8787f, 0.8864f, 0.8993f,
                 0.9098f, 0.9192f, 0.9314f, 0.9016f});
    ap.oscTable(params::volumeSuffix,
                {1.0f, 0.9505f, 0.3854f, 0.8446f, 0.5784f, 0.8864f, 0.4661f,
                 0.9818f, 1.0f, 0.2028f, 0.3564f, 0.4916f, 0.4501f, 0.5157f,
                 0.3276f, 0.6199f, 0.1477f, 0.1888f, 0.2845f, 0.1996f, 0.1741f,
                 0.1794f, 0.233f, 0.2092f, 0.0358f, 0.3446f, 0.0708f, 0.1753f,
                 0.0282f, 0.0448f, 0.0216f, 0.0446f});
    ap.oscTable(params::panSuffix,
                {0.0025f, -0.0034f, -0.4226f, 0.7182f, -0.4834f, -0.0918f,
                 -0.4774f, 0.347f, -0.1423f, -0.3079f, 0.1958f, 0.3844f,
                 -0.4706f, 0.7775f, 0.452f, -0.3878f, 0.3212f, 0.0989f, 0.6731f,
                 0.4332f, 0.5056f, 0.4062f, -0.3261f, -0.4446f, 0.5059f,
                 -0.3157f, -0.5079f, 0.7629f, 0.7901f, 0.2312f, -0.3993f,
                 0.0536f});
    ap.set("h05_delay", 0.004f);
    ap.set("h07_delay", 0.0005f);
    ap.set("h09_delay", 0.0067f);
    ap.set("h10_delay", 0.0049f);
    ap.set("h19_delay", 0.0004f);
    ap.set("h21_delay", 0.0013f);
    ap.set("h22_delay", 0.0019f);
    ap.set("h23_delay", 0.0021f);
    ap.set("h25_delay", 0.0036f);
    ap.set("h26_delay", 0.0024f);
    ap.set("h27_delay", 0.0009f);
    ap.set("h28_delay", 0.0029f);
    ap.set("h29_delay", 0.0036f);
    ap.set("h30_delay", 0.0039f);
    ap.set("h31_delay", 0.006f);
    ap.set("h32_delay", 0.0063f);
    ap.set("clipType", 2.0f); // Asymmetric
    ap.set("echoAge", 0.595f);
    ap.set("echoFeedback", 0.2911f);
    ap.set("echoMix", 0.1588f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.0935f);
    ap.set("lofiBits", 4.0f);
    ap.set("masterGain", -13.0f);
    ap.set("noise_attack", 0.0002f);
    ap.set("noise_colour", 0.0f);
    ap.set("noise_decay", 2.7494f);
    ap.set("noise_offLevel", 1.0f);
    ap.set("noise_release", 0.5654f);
    ap.set("noise_sustain", 0.0f);
    ap.set("noise_swell", 0.0018f);
    ap.set("noise_volume", 0.0769f);
    // The resonator as a piano's own strings.
    ap.set("resonatorDamp", 0.0668f);
    ap.set("resonatorDecay", 1.5984f);
    ap.set("resonatorMix", 0.4504f);
    ap.set("resonatorMode", 1.0f);
    ap.set("reverbDamp", 0.2502f);
    ap.set("reverbDecay", 1.394f);
    ap.set("reverbMix", 0.2915f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0115f);
    ap.set("stretch", 23.901f);
    ap.set("track", 9.0f);
    return true;
  }
  if (name == "Motorium") {
    ap.neutralBase();

    // The fundamental on Motor, close to the pedal it was recorded from, with
    // a short glide between notes, a few cents of drift and vibrato, and a
    // quick random waver in every partial's level. The noise channel ticks at
    // the start of a note and again when the key comes up. The mod wheel
    // brings in the second, third, fourth, sixth and eighth partials, each
    // with its own vibrato and panned apart from the fundamental, so the
    // sound grows brighter and fuller. Through the bucket brigade echo, the
    // room and the cassette.

    ap.oscTable(params::glideSuffix,
                {0.0131f, 0.0132f, 0.0203f, 0.0138f, 0.0122f, 0.0127f, 0.0131f,
                 0.0134f, 0.0132f, 0.0129f, 0.0125f, 0.0129f, 0.0122f, 0.0125f,
                 0.013f, 0.0135f, 0.0138f, 0.0112f, 0.0121f, 0.0124f, 0.0131f,
                 0.014f, 0.0122f, 0.0138f, 0.0122f, 0.0126f, 0.0126f, 0.0134f,
                 0.0136f, 0.013f, 0.0122f, 0.0126f});
    ap.allOsc(params::attackSuffix, [](int) { return 0.0002; });
    ap.allOsc(params::decaySuffix, [](int) { return 0.002; });
    ap.allOsc(params::sustainSuffix, [](int) { return 0.8723; });
    ap.allOsc(params::releaseSuffix, [](int) { return 0.001; });
    ap.allOsc(params::amShapeSuffix, [](int) { return 6.0; });
    ap.oscTable(params::amRateSuffix,
                {6.556f, 7.3599f, 15.7196f, 8.8998f, 6.7343f, 10.4298f, 9.9556f,
                 17.4992f, 7.1541f, 7.1513f, 6.7017f, 6.6762f, 6.6864f, 7.684f,
                 7.4912f, 6.7901f, 8.0745f, 6.5992f, 7.4625f, 8.053f, 6.746f,
                 7.0561f, 6.5913f, 6.581f, 6.669f, 6.7197f, 7.9821f, 6.7962f,
                 7.3016f, 6.5775f, 7.673f, 7.0579f});
    ap.oscTable(params::amDepthSuffix,
                {0.1187f, 0.2509f, 0.252f, 0.2499f, 0.2479f, 0.2479f, 0.2479f,
                 0.2499f, 0.2479f, 0.2479f, 0.2479f, 0.2479f, 0.2479f, 0.2479f,
                 0.2479f, 0.2479f, 0.2479f, 0.2479f, 0.2479f, 0.2479f, 0.2479f,
                 0.2479f, 0.2479f, 0.2479f, 0.2479f, 0.2479f, 0.2479f, 0.2479f,
                 0.2479f, 0.2479f, 0.2479f, 0.2479f});
    ap.set("h01_drift", 2.9868f);
    ap.set("h01_pmDepth", 1.1933f);
    ap.set("h01_vel", 0.0f);
    ap.set("h01_volume", 1.0f);
    ap.set("h02_aftertouch", 0.7967f);
    ap.set("h02_drift", 3.038f);
    ap.set("h02_pmDepth", 4.0695f);
    ap.set("h02_pmRate", 4.4349f);
    ap.set("h02_vel", 0.0f);
    ap.set("h03_aftertouch", 0.2525f);
    ap.set("h03_drift", 3.0159f);
    ap.set("h03_pan", 1.0f);
    ap.set("h03_pmDepth", 5.0446f);
    ap.set("h03_pmRate", 5.1171f);
    ap.set("h03_vel", 0.0f);
    ap.set("h04_aftertouch", 0.3996f);
    ap.set("h04_drift", 3.0174f);
    ap.set("h04_pan", -1.0f);
    ap.set("h04_pmDepth", 6.0301f);
    ap.set("h04_pmRate", 6.002f);
    ap.set("h06_aftertouch", 0.0762f);
    ap.set("h06_drift", 2.9927f);
    ap.set("h06_pan", -1.0f);
    ap.set("h06_pmDepth", 6.7654f);
    ap.set("h06_pmRate", 7.5354f);
    ap.set("h08_aftertouch", 0.1822f);
    ap.set("h08_drift", 2.9816f);
    ap.set("h08_pan", 1.0f);
    ap.set("h08_pmDepth", 6.9321f);
    ap.set("h08_pmRate", 10.1504f);
    ap.set("character", 12.0f);
    ap.set("clipType", 6.0f); // Cassette
    ap.set("echoAge", 0.7061f);
    ap.set("echoFeedback", 0.1367f);
    ap.set("echoMix", 0.1412f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.0947f);
    ap.set("echoType", 1.0f); // Bucket brigade
    ap.set("masterGain", -10.5f);
    ap.set("noise_aftertouch", 1.0f);
    ap.set("noise_amDepth", 0.8163f);
    ap.set("noise_amRate", 30.0f);
    ap.set("noise_amShape", 6.0f);
    ap.set("noise_attack", 0.0002f);
    ap.set("noise_colour", 0.075f);
    ap.set("noise_decay", 0.0207f);
    ap.set("noise_offLevel", 0.5711f);
    ap.set("noise_release", 0.0126f);
    ap.set("noise_sustain", 0.0f);
    ap.set("noise_swell", 0.0008f);
    ap.set("noise_vel", -0.0039f);
    ap.set("noise_volume", 1.0f);
    ap.set("reverbDamp", 0.1605f);
    ap.set("reverbDecay", 0.4721f);
    ap.set("reverbMix", 0.1374f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0074f);
    ap.set("track", 1.3f);
    ap.set("wobble", 0.0217f);
    return true;
  }
  if (name == "Music Box") {
    ap.neutralBase();

    // Plucked steel teeth: irregular vibrato per partial, one bent far
    // further than the rest.
    ap.oscTable(params::pmRateSuffix,
                {0.7705f, 1.3255f, 2.0219f, 4.0f, 4.0f, 4.0f, 1.6645f, 4.0f,
                 4.0f, 4.0f, 1.4444f, 4.0f, 1.209f, 1.7045f, 1.3253f, 4.0f,
                 4.0f, 4.0f, 0.7486f, 4.0f, 1.0603f, 0.4441f, 4.0f, 4.0f,
                 0.5363f, 4.0f, 1.016f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f});
    ap.oscTable(params::pmDepthSuffix,
                {11.3437f, 12.4657f, 7.8628f, 0.0f, 13.642f, 7.7758f,
                 176.3964f, 0.0f, 0.0f, 0.0f, 26.4225f, 0.0f, 14.5537f,
                 25.4971f, 29.8053f, 0.0f, 0.0f, 0.0f, 25.9064f, 0.0f, 5.4393f,
                 6.0212f, 0.0f, 0.0f, 8.6211f, 0.0f, 15.5094f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f});
    ap.oscTable(params::driftSuffix,
                {10.0247f, 7.6098f, 8.3018f, 1.048f, 4.4581f, 8.0801f,
                 15.8077f, 1.048f, 1.0794f, 1.048f, 15.2791f, 1.048f, 7.5406f,
                 6.3176f, 17.873f, 1.048f, 1.048f, 1.048f, 11.4169f, 1.048f,
                 9.786f, 5.8201f, 1.048f, 1.048f, 6.0295f, 1.048f, 10.7948f,
                 1.048f, 10.3209f, 12.3294f, 1.048f, 1.113f});
    ap.oscTable(params::delaySuffix,
                {0.0011f, 0.008f, 0.0069f, 0.0018f, 0.0f, 0.0008f, 0.0019f,
                 0.0f, 0.0f, 0.0f, 0.0092f, 0.0f, 0.0505f, 0.0461f, 0.0036f,
                 0.0f, 0.0f, 0.0f, 0.0312f, 0.0f, 0.0012f, 0.0076f, 0.0f, 0.0f,
                 0.0008f, 0.0f, 0.0125f, 0.0f, 0.0011f, 0.0041f, 0.0f, 0.0f});
    ap.oscTable(params::attackSuffix,
                {0.0016f, 0.0008f, 0.0008f, 0.001f, 0.0005f, 0.0003f, 0.0003f,
                 0.0002f, 0.0002f, 0.0002f, 0.001f, 0.005f, 0.0003f, 0.0003f,
                 0.0002f, 0.0002f, 0.0002f, 0.8321f, 0.0009f, 0.0002f, 0.0004f,
                 0.0003f, 0.0002f, 0.0002f, 0.0002f, 0.6796f, 0.0009f, 0.0002f,
                 0.0005f, 0.0002f, 0.0002f, 0.0002f});
    ap.oscTable(params::decaySuffix,
                {0.0076f, 0.008f, 0.0044f, 1.7642f, 0.006f, 0.0065f, 0.0094f,
                 1.0534f, 1.8445f, 1.8801f, 0.011f, 0.6f, 0.0076f, 0.0075f,
                 0.0243f, 1.1764f, 0.8865f, 0.7204f, 0.0185f, 1.1526f, 0.0076f,
                 0.0044f, 1.1667f, 1.0814f, 0.0125f, 1.9489f, 0.0129f, 0.8775f,
                 0.0072f, 0.0059f, 0.6123f, 0.9353f});
    ap.allOsc(params::sustainSuffix, [](int) { return 0.0; });
    ap.oscTable(params::swellSuffix,
                {0.0015f, 0.0015f, 0.0016f, 0.0015f, 0.0007f, 0.0015f, 0.0015f,
                 0.0015f, 0.0015f, 0.0008f, 0.0024f, 0.0015f, 0.0015f, 0.0015f,
                 0.0015f, 0.0015f, 0.0015f, 0.8327f, 0.0015f, 0.0015f, 0.0015f,
                 0.0015f, 0.0015f, 0.0015f, 0.0015f, 0.6246f, 0.0015f, 0.0015f,
                 0.0015f, 0.0015f, 0.0015f, 0.0015f});
    ap.oscTable(params::offLevelSuffix,
                {0.4781f, 0.4005f, 0.4883f, 0.0f, 0.1711f, 0.1122f, 0.192f,
                 0.0f, 0.0f, 0.0f, 0.1079f, 0.0f, 0.3f, 0.3f, 0.2231f, 0.0f,
                 0.0f, 0.3312f, 0.039f, 0.0f, 0.1643f, 0.1496f, 0.0f, 0.0f,
                 0.076f, 0.3927f, 0.0808f, 0.0f, 0.0399f, 0.0664f, 0.0f,
                 0.0f});
    ap.oscTable(params::releaseSuffix,
                {0.0131f, 0.0091f, 0.0121f, 1.7516f, 0.0136f, 0.0151f, 0.0104f,
                 1.0465f, 1.82f, 1.8719f, 0.0021f, 0.6022f, 0.0114f, 0.0128f,
                 0.0472f, 1.1909f, 0.889f, 0.7209f, 0.0171f, 1.1469f, 0.0727f,
                 0.0603f, 1.1667f, 1.0755f, 0.0333f, 2.6027f, 0.0311f, 0.8884f,
                 0.0136f, 0.0108f, 0.6253f, 0.936f});
    ap.oscTable(params::amRateSuffix,
                {0.3329f, 1.06f, 0.7471f, 0.8879f, 0.7664f, 0.4487f, 1.1793f,
                 0.5461f, 0.8566f, 1.0152f, 1.0159f, 0.292f, 0.9547f, 0.7176f,
                 0.5957f, 1.8877f, 1.3195f, 1.964f, 9.3864f, 1.3069f, 0.4234f,
                 0.263f, 0.4009f, 0.3566f, 1.4875f, 1.9641f, 1.0626f, 2.0752f,
                 3.4909f, 0.3071f, 0.276f, 0.8054f});
    ap.oscTable(params::amDepthSuffix,
                {0.6083f, 0.8139f, 0.7177f, 0.0171f, 0.6111f, 0.7783f, 0.7055f,
                 0.1728f, 0.1724f, 0.1715f, 0.7551f, 0.0f, 0.6632f, 0.5876f,
                 0.8705f, 0.0f, 0.0f, 0.0f, 0.8723f, 0.0f, 0.4229f, 0.4873f,
                 0.0f, 0.0f, 0.439f, 0.0f, 0.752f, 0.0f, 0.8888f, 0.9166f,
                 0.0f, 0.0f});
  ap.oscTable(params::velSuffix,
              {0.4127f, 0.4147f, 0.4168f, 0.4197f, 0.4213f, 0.4237f, 0.4988f,
               0.4288f, 0.4315f, 0.4343f, 0.4373f, 0.4403f, 0.4435f, 0.4469f,
               0.4504f, 0.454f,  0.4578f, 0.4618f, 0.466f,  0.4703f, 0.4749f,
               0.4796f, 0.4846f, 0.4899f, 0.4954f, 0.5012f, 0.5072f, 0.5136f,
               0.4542f, 0.4608f, 0.5348f, 0.5427f});
    ap.oscTable(params::volumeSuffix,
                {0.0206f, 0.0246f, 0.0207f, 1.0f, 0.0179f, 0.0173f, 0.0174f,
                 0.0238f, 0.017f, 0.0048f, 0.0111f, 0.1709f, 0.0468f, 0.0452f,
                 0.0478f, 0.011f, 0.0059f, 0.0005f, 0.0086f, 0.0105f, 0.0239f,
                 0.024f, 0.0016f, 0.0073f, 0.036f, 0.0007f, 0.04f, 0.0104f,
                 0.0623f, 0.0601f, 0.004f, 0.0048f});
    ap.oscTable(params::panSuffix,
                {0.002f, 1.0f, -1.0f, 0.0f, 1.0f, -1.0f, -1.0f, -0.4313f,
                 0.7762f, -0.6829f, 1.0f, 0.3037f, 1.0f, -1.0f, -0.3229f,
                 0.1875f, -0.71f, 0.1436f, -0.3988f, 0.4998f, -1.0f, 1.0f,
                 0.85f, -0.5015f, -1.0f, -0.2024f, 1.0f, 0.493f, -1.0f, 1.0f,
                 -0.5536f, 0.0f});
    ap.set("masterGain", -6.0f);
    ap.set("stretch", -22.6682f);
    ap.set("track", 1.5f);
    ap.character(Character::Bulb);
    ap.set("echoOn", 1.0f);
    ap.set("echoMix", 0.1226f);
    ap.set("echoTime", 0.0975f);
    ap.set("echoFeedback", 0.2528f);
    ap.set("echoAge", 0.7626f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbMix", 0.1006f);
    ap.set("reverbDecay", 0.9241f);
    ap.set("reverbDamp", 0.5062f);
    ap.set("reverbPreDelay", 0.0155f);
    ap.set("noise_colour", 1.0f);
    ap.set("noise_delay", 0.0001f);
    ap.set("noise_attack", 0.0029f);
    ap.set("noise_decay", 0.0143f);
    ap.set("noise_sustain", 0.0f);
    ap.set("noise_offLevel", 0.1591f);
    ap.set("noise_release", 0.021f);
    ap.set("noise_amDepth", 0.4371f);
    ap.set("noise_volume", 0.0992f);
    return true;
  }
  if (name == "Nylon EP") {
    ap.neutralBase();

    // A very round electric piano on PD, with the low partials carrying almost
    // all of it.

    ap.oscTable(params::pmRateSuffix,
                {0.1924f, 0.6835f, 0.1908f, 2.0106f, 1.2654f, 0.2465f, 2.4615f,
                 0.2566f, 0.8773f, 2.3143f, 1.2027f, 0.1709f, 0.7525f, 0.4563f,
                 0.3095f, 1.271f, 0.8649f, 1.3264f, 0.5464f, 0.856f, 0.3618f,
                 0.1528f, 0.2403f, 0.2119f, 0.9838f, 1.6601f, 0.6853f, 1.4073f,
                 0.8813f, 0.1804f, 0.1609f, 0.5087f});
    ap.oscTable(params::pmDepthSuffix,
                {4.0594f, 4.0314f, 4.0594f, 4.0594f, 4.0594f, 4.0594f, 4.1706f,
                 4.0594f, 4.0594f, 4.0594f, 4.0594f, 4.0594f, 4.0594f, 4.0594f,
                 4.0594f, 4.0594f, 4.0594f, 4.0594f, 4.0594f, 4.0594f, 4.0594f,
                 4.0594f, 4.0594f, 4.0594f, 4.0594f, 4.0594f, 4.0594f, 4.0594f,
                 4.0594f, 4.0594f, 4.0594f, 4.0594f});
    ap.allOsc(params::driftSuffix, [](int) { return 1.9507; });
    ap.oscTable(params::attackSuffix,
                {0.0015f, 0.0006f, 0.0003f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 0.0002f, 0.0002f, 0.0002f, 0.0002f});
    ap.oscTable(params::decaySuffix,
                {0.0817f, 4.1684f, 1.6022f, 3.1345f, 1.5865f, 2.3494f, 1.5173f,
                 1.7918f, 1.4511f, 1.1786f, 1.3878f, 0.9389f, 1.2415f, 1.1624f,
                 1.0122f, 0.6223f, 0.6283f, 0.4857f, 0.546f, 0.9512f, 0.5598f,
                 0.4681f, 0.474f, 1.0384f, 0.3238f, 0.4524f, 0.507f, 0.4047f,
                 0.4219f, 0.2955f, 0.8883f, 0.5541f});
    ap.allOsc(params::sustainSuffix, [](int) { return 0.0; });
    ap.oscTable(params::swellSuffix,
                {0.002f, 0.0058f, 0.002f, 0.002f, 0.002f, 0.002f, 0.002f,
                 0.002f, 0.002f, 0.002f, 0.002f, 0.002f, 0.002f, 0.002f, 0.002f,
                 0.002f, 0.002f, 0.002f, 0.002f, 0.002f, 0.002f, 0.002f, 0.002f,
                 0.002f, 0.002f, 0.002f, 0.002f, 0.002f, 0.002f, 0.002f, 0.002f,
                 0.002f});
    ap.oscTable(params::offLevelSuffix,
                {0.048f, 0.048f, 0.048f, 0.048f, 0.048f, 0.048f, 0.048f, 0.598f,
                 0.598f, 0.598f, 0.598f, 0.598f, 0.598f, 0.598f, 0.598f, 0.598f,
                 0.598f, 0.598f, 0.598f, 0.598f, 0.598f, 0.598f, 0.598f, 0.598f,
                 0.598f, 0.598f, 0.598f, 0.598f, 0.598f, 0.598f, 0.598f,
                 0.598f});
    ap.allOsc(params::releaseSuffix, [](int) { return 0.0072; });
    ap.oscTable(params::amRateSuffix,
                {1.0589f, 0.8387f, 0.1593f, 1.7338f, 3.2337f, 1.4543f, 0.0796f,
                 0.1256f, 0.1441f, 0.1811f, 0.2038f, 0.0773f, 1.2413f, 1.0639f,
                 0.2857f, 2.9269f, 2.1182f, 0.1632f, 0.2891f, 0.1482f, 1.8377f,
                 0.8554f, 0.2548f, 0.121f, 0.7715f, 0.0723f, 2.473f, 2.7724f,
                 0.1429f, 0.8732f, 2.8851f, 2.5137f});
    ap.oscTable(params::amDepthSuffix,
                {0.3447f, 0.3462f, 0.3447f, 0.3447f, 0.3447f, 0.3447f, 0.3447f,
                 0.3447f, 0.3447f, 0.3447f, 0.3447f, 0.3447f, 0.3447f, 0.3447f,
                 0.3447f, 0.3447f, 0.3447f, 0.3447f, 0.3447f, 0.3447f, 0.3447f,
                 0.3447f, 0.3447f, 0.3447f, 0.3447f, 0.3447f, 0.3447f, 0.3447f,
                 0.3447f, 0.3447f, 0.3447f, 0.3447f});
  ap.oscTable(params::velSuffix,
              {-0.0041f, 0.3314f, 0.3553f, 0.3806f, 0.4075f, 0.4361f, 0.4668f,
               0.4997f,  0.5355f, 0.5743f, 0.6139f, 0.6139f, 0.6139f, 0.6139f,
               0.6139f,  0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f,
               0.6139f,  0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f,
               0.6139f,  0.6139f, 0.6139f, 0.6139f});
    ap.set("h01_volume", 0.096f);
    ap.set("h02_delay", 0.0008f);
    ap.set("h02_volume", 1.0f);
    ap.set("h03_delay", 0.0027f);
    ap.set("h03_pan", -0.252f);
    ap.set("h04_delay", 0.0017f);
    ap.set("h04_pan", 0.2496f);
    ap.set("h04_volume", 0.0663f);
    ap.set("h05_delay", 0.0035f);
    ap.set("h05_pan", 0.5004f);
    ap.set("h06_delay", 0.0054f);
    ap.set("h06_pan", -0.7501f);
    ap.set("h06_volume", 0.0452f);
    ap.set("h07_pan", -1.0f);
    ap.set("h08_delay", 0.0045f);
    ap.set("h08_pan", 0.509f);
    ap.set("h08_volume", 0.0184f);
    ap.set("h09_pan", 1.0f);
    ap.set("h10_delay", 0.0038f);
    ap.set("h10_pan", -1.0f);
    ap.set("h10_volume", 0.0125f);
    ap.set("h11_pan", -1.0f);
    ap.set("h12_delay", 0.0f);
    ap.set("h12_pan", 0.4429f);
    ap.set("h12_volume", 0.0093f);
    ap.set("h13_pan", 0.915f);
    ap.set("h13_volume", 0.002f);
    ap.set("h14_pan", -0.9854f);
    ap.set("h14_volume", 0.0016f);
    ap.set("h15_pan", -0.9801f);
    ap.set("h15_volume", 0.0011f);
    ap.set("h16_delay", 0.0076f);
    ap.set("h16_pan", 0.8506f);
    ap.set("h16_volume", 0.0071f);
    ap.set("h17_pan", 1.0f);
    ap.set("h17_volume", 0.0003f);
    ap.set("h18_pan", -1.0f);
    ap.set("h18_volume", 0.0021f);
    ap.set("h19_pan", -0.9966f);
    ap.set("h19_volume", 0.0007f);
    ap.set("h20_pan", 1.0f);
    ap.set("h20_volume", 0.0032f);
    ap.set("h21_pan", 1.0f);
    ap.set("h21_volume", 0.0008f);
    ap.set("h22_pan", -1.0f);
    ap.set("h22_volume", 0.0023f);
    ap.set("h23_pan", -1.0f);
    ap.set("h23_volume", 0.0006f);
    ap.set("h24_pan", 0.9449f);
    ap.set("h24_volume", 0.003f);
    ap.set("h25_pan", 0.9801f);
    ap.set("h25_volume", 0.0012f);
    ap.set("h26_pan", -1.0f);
    ap.set("h26_volume", 0.0053f);
    ap.set("h27_pan", -1.0f);
    ap.set("h27_volume", 0.0003f);
    ap.set("h28_pan", 1.0f);
    ap.set("h28_volume", 0.0014f);
    ap.set("h29_pan", 1.0f);
    ap.set("h29_volume", 0.0002f);
    ap.set("h30_pan", -1.0f);
    ap.set("h30_volume", 0.0006f);
    ap.set("h31_pan", -1.0f);
    ap.set("h31_volume", 0.0001f);
    ap.set("h32_volume", 0.0003f);
    ap.set("echoAge", 0.5121f);
    ap.set("echoFeedback", 0.2587f);
    ap.set("echoMix", 0.1569f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.0528f);
    ap.set("masterGain", -6.0f);
    ap.set("noise_aftertouch", 0.0f);
    ap.set("noise_amRate", 0.3122f);
    ap.set("noise_attack", 0.0005f);
    ap.set("noise_colour", 0.0322f);
    ap.set("noise_decay", 0.013f);
    ap.set("noise_offLevel", 0.3948f);
    ap.set("noise_release", 0.0029f);
    ap.set("noise_sustain", 0.0f);
    ap.set("noise_vel", 0.4125f);
    ap.set("noise_volume", 0.1882f);
    ap.set("reverbDamp", 0.2438f);
    ap.set("reverbDecay", 0.4754f);
    ap.set("reverbMix", 0.2022f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0073f);
    ap.set("stretch", 7.3773f);
    ap.set("track", 3.2f);
    ap.character(Character::Pd);
    ap.set("wobble", 0.1946f);
    return true;
  }
  if (name == "Odd Harmonics") {
    ap.neutralBase();

    // Every even partial silent, which is the hollow tone of a stopped pipe.
    // Velocity opens the top of the series.
    ap.allOsc(params::attackSuffix, [](int) { return 0.0002; });
    ap.allOsc(params::releaseSuffix, [](int) { return 0.001; });
  ap.oscTable(params::velSuffix,
              {0.3835f, 0.3965f, 0.4098f, 0.4236f, 0.4379f, 0.4526f, 0.4678f,
               0.4836f, 0.5f,    0.517f,  0.5348f, 0.5532f, 0.5726f, 0.5928f,
               0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f,
               0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f,
               0.6139f, 0.6139f, 0.6139f, 0.6139f});
    ap.oscTable(params::volumeSuffix,
                {1.0f, 0.0f, 0.3333f, 0.0f, 0.2f, 0.0f, 0.1429f, 0.0f, 0.1111f,
                 0.0f, 0.0909f, 0.0f, 0.0769f, 0.0f, 0.0667f, 0.0f, 0.0588f,
                 0.0f, 0.0526f, 0.0f, 0.0476f, 0.0f, 0.0435f, 0.0f, 0.04f,
                 0.0f, 0.037f, 0.0f, 0.0345f, 0.0f, 0.0323f, 0.0f});

    // Rail clips both halves alike, so it adds only odd harmonics.
    ap.character(Character::Rail);
    ap.set("masterGain", -10.0f);
    return true;
  }
  if (name == "Omni-84") {
    ap.neutralBase();

    // The SonicStrings Voice 2 from a Suzuki Omnichord OM-84 System Two.
    ap.allOsc(params::driftSuffix, [](int) { return 0.2417; });
    ap.oscTable(params::attackSuffix,
                {0.0005f, 0.0004f, 0.0003f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 0.0002f, 0.0002f, 0.0002f, 0.0002f});
    ap.allOsc(params::decaySuffix, [](int) { return 2.3037; });
    ap.allOsc(params::sustainSuffix, [](int) { return 0.0; });
    ap.allOsc(params::swellSuffix, [](int) { return 0.0; });
    ap.oscTable(params::releaseSuffix,
                {2.3001f, 2.3001f, 2.3001f, 2.3001f, 2.3001f, 2.3001f, 2.3001f,
                 2.3001f, 2.3001f, 2.3001f, 2.3001f, 2.3001f, 2.3001f, 2.3001f,
                 2.3001f, 2.3001f, 2.3001f, 2.3001f, 2.3001f, 2.3001f, 2.3001f,
                 2.3001f, 2.3001f, 2.3001f, 2.3001f, 2.3001f, 2.3001f, 2.3001f,
                 2.3001f, 2.3001f, 2.3001f, 2.3001f});
    ap.oscTable(params::amRateSuffix,
                {0.2619f, 1.774f, 0.3473f, 0.4424f, 0.9838f, 1.1717f, 2.9009f,
                 4.4105f, 4.7935f, 0.8237f, 0.5926f, 5.1681f, 4.9136f, 0.2446f,
                 4.3225f, 1.4464f, 2.5852f, 4.0523f, 0.2432f, 2.0366f, 2.6037f,
                 2.6913f, 0.4514f, 1.4237f, 0.491f, 4.3752f, 0.2557f, 2.579f,
                 1.2267f, 4.5499f, 2.6531f, 1.2223f});
    ap.allOsc(params::amDepthSuffix, [](int) { return 0.0208; });
    ap.allOsc(params::velSuffix, [](int) { return 0.0005; });
    ap.oscTable(params::volumeSuffix,
                {1.0f, 0.3038f, 0.2582f, 0.14f, 0.1476f, 0.1f, 0.1088f, 0.0726f,
                 0.0757f, 0.0657f, 0.0556f, 0.0454f, 0.0491f, 0.0368f, 0.0349f,
                 0.03f, 0.0315f, 0.0246f, 0.026f, 0.0185f, 0.0201f, 0.0154f,
                 0.016f, 0.0124f, 0.0131f, 0.0098f, 0.0111f, 0.0082f, 0.0071f,
                 0.0069f, 0.0065f, 0.0053f});
    ap.set("echoAge", 0.572f);
    ap.set("echoFeedback", 0.3946f);
    ap.set("echoMix", 0.1338f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.0934f);
    ap.set("masterGain", -10.0f);
    ap.set("noise_amDepth", 0.5819f);
    ap.set("noise_attack", 0.0002f);
    ap.set("noise_colour", 0.0012f);
    ap.set("noise_decay", 0.0181f);
    ap.set("noise_release", 0.0188f);
    ap.set("noise_sustain", 0.0f);
    ap.set("noise_swell", 0.0f);
    ap.set("noise_volume", 0.2971f);
    ap.set("reverbDamp", 0.5222f);
    ap.set("reverbDecay", 0.5972f);
    ap.set("reverbMix", 0.1235f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0011f);
    ap.set("track", 7.0f);
    return true;
  }
  if (name == "Pendulum") {
    ap.neutralBase();

    // Every partial's tremolo and pitch modulation run faster the higher it
    // sits, and every one decays sooner, so the fast ones die away first and
    // the movement slows as the note rings, like a pendulum coming to rest.
    ap.oscTable(params::pmRateSuffix,
                {1.8502f, 1.9392f, 2.0338f, 2.1332f, 2.2373f, 2.3465f, 2.4611f,
                 2.5813f, 2.7072f, 2.8394f, 2.978f, 3.1235f, 3.276f, 3.4359f,
                 3.6037f, 3.7796f, 3.9642f, 4.1577f, 4.3607f, 4.5735f, 4.7969f,
                 5.0311f, 5.2767f, 5.5344f, 5.8045f, 6.088f, 6.3852f, 6.697f,
                 7.0238f, 7.3668f, 7.7264f, 8.0974f});
    ap.oscTable(params::pmDepthSuffix,
                {1.4191f, 1.5894f, 1.7807f, 1.9891f, 2.2162f, 2.4636f, 2.7332f,
                 3.0271f, 3.3472f, 3.6961f, 4.0762f, 4.4904f, 4.9418f, 5.4337f,
                 5.9696f, 6.5536f, 7.19f, 7.8834f, 8.639f, 9.4624f, 10.3596f,
                 11.3372f, 12.4025f, 13.5633f, 14.8282f, 16.2066f, 17.7085f,
                 19.345f, 21.1284f, 23.0715f, 25.1891f, 27.4964f});
    ap.oscTable(params::driftSuffix,
                {0.0017f, 0.0558f, 0.1126f, 0.1707f, 0.2299f, 0.2903f, 0.3519f,
                 0.4147f, 0.4788f, 0.5442f, 0.6109f, 0.679f, 0.7484f, 0.8192f,
                 0.8915f, 0.9652f, 1.0404f, 1.1171f, 1.1954f, 1.2752f, 1.3566f,
                 1.4397f, 1.5244f, 1.6109f, 1.6991f, 1.7891f, 1.8808f, 1.9745f,
                 2.07f, 2.1674f, 2.2668f, 2.3682f});
    ap.allOsc(params::attackSuffix, [](int) { return 0.0004; });
    ap.oscTable(params::decaySuffix,
                {20.0f, 18.4217f, 16.9614f, 15.6134f, 14.3755f, 13.2333f,
                 12.1834f, 11.2151f, 10.3261f, 9.5055f, 8.7519f, 8.0565f,
                 7.4162f, 6.8282f, 6.2857f, 5.7873f, 5.3271f, 4.9047f, 4.515f,
                 4.1571f, 3.8267f, 3.5226f, 3.2434f, 2.9856f, 2.7489f, 2.5305f,
                 2.3297f, 2.1446f, 1.9746f, 1.8176f, 1.6736f, 1.5436f});
    ap.allOsc(params::sustainSuffix, [](int) { return 0.0; });
    ap.allOsc(params::releaseSuffix, [](int) { return 0.008; });
    ap.oscTable(params::amShapeSuffix,
                {3.0f, 2.0f, 3.0f, 2.0f, 3.0f, 2.0f, 3.0f, 2.0f, 3.0f, 2.0f,
                 3.0f, 2.0f, 3.0f, 2.0f, 3.0f, 2.0f, 3.0f, 2.0f, 3.0f, 2.0f,
                 3.0f, 2.0f, 3.0f, 2.0f, 3.0f, 2.0f, 3.0f, 2.0f, 3.0f, 2.0f,
                 3.0f, 2.0f});
    ap.oscTable(params::amRateSuffix,
                {0.8733f, 0.9509f, 1.0359f, 1.1286f, 1.2295f, 1.3394f, 1.4592f,
                 1.5898f, 1.7318f, 1.8868f, 2.0554f, 2.2393f, 2.4396f, 2.6577f,
                 2.8954f, 3.1542f, 3.4366f, 3.7437f, 4.0786f, 4.4431f, 4.8407f,
                 5.2737f, 5.745f, 6.259f, 6.8183f, 7.4284f, 8.0927f, 8.8166f,
                 9.6045f, 10.4639f, 11.3989f, 12.3915f});
    ap.oscTable(params::amDepthSuffix,
                {0.8432f, 0.8754f, 0.9077f, 0.9399f, 0.9722f, 1.0f, 1.0f, 1.0f,
                 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                 1.0f, 1.0f, 1.0f, 1.0f});
    ap.oscTable(params::velSuffix,
                {0.001f, 0.0323f, 0.0645f, 0.0968f, 0.129f, 0.1613f, 0.1935f,
                 0.2258f, 0.2581f, 0.2903f, 0.3226f, 0.3548f, 0.3871f, 0.4194f,
                 0.4516f, 0.4839f, 0.5161f, 0.5484f, 0.5806f, 0.6129f, 0.6452f,
                 0.6774f, 0.7097f, 0.7419f, 0.7742f, 0.8065f, 0.8387f, 0.871f,
                 0.9032f, 0.9355f, 0.9677f, 1.0f});
    ap.oscTable(params::atSuffix,
                {0.0003f, 0.0087f, 0.0174f, 0.0261f, 0.0348f, 0.0436f, 0.0523f,
                 0.061f, 0.0697f, 0.0784f, 0.0871f, 0.0958f, 0.1045f, 0.1133f,
                 0.122f, 0.1307f, 0.1394f, 0.1481f, 0.1568f, 0.1655f, 0.1742f,
                 0.1829f, 0.1917f, 0.2004f, 0.2091f, 0.2178f, 0.2265f, 0.2352f,
                 0.2439f, 0.2526f, 0.2614f, 0.2701f});
    ap.oscTable(params::volumeSuffix,
                {0.9979f, 0.9336f, 0.8715f, 0.8136f, 0.7596f, 0.7091f, 0.662f,
                 0.618f, 0.5769f, 0.5386f, 0.5028f, 0.4694f, 0.4382f, 0.4091f,
                 0.3819f, 0.3565f, 0.3329f, 0.3107f, 0.2901f, 0.2708f, 0.2528f,
                 0.236f, 0.2203f, 0.2057f, 0.192f, 0.1793f, 0.1674f, 0.1562f,
                 0.1459f, 0.1362f, 0.1271f, 0.1187f});
    ap.set("h03_pan", -0.4987f);
    ap.set("h04_pan", 0.7426f);
    ap.set("h05_pan", -1.0f);
    ap.set("h06_pan", -1.0f);
    ap.set("h07_pan", 1.0f);
    ap.set("h08_pan", 1.0f);
    ap.set("h09_pan", 1.0f);
    ap.set("h10_pan", -1.0f);
    ap.set("h11_pan", -1.0f);
    ap.set("h12_pan", 1.0f);
    ap.set("h13_pan", 1.0f);
    ap.set("h14_pan", -1.0f);
    ap.set("h15_pan", -1.0f);
    ap.set("h16_pan", 1.0f);
    ap.set("h17_pan", 1.0f);
    ap.set("h18_pan", -1.0f);
    ap.set("h19_pan", 1.0f);
    ap.set("h20_pan", -1.0f);
    ap.set("h21_pan", 1.0f);
    ap.set("h22_pan", -1.0f);
    ap.set("h23_pan", 1.0f);
    ap.set("h24_pan", -1.0f);
    ap.set("h25_pan", 1.0f);
    ap.set("h26_pan", -1.0f);
    ap.set("h27_pan", 1.0f);
    ap.set("h28_pan", -1.0f);
    ap.set("h29_pan", 1.0f);
    ap.set("h30_pan", -1.0f);
    ap.set("h31_pan", 1.0f);
    ap.character(Character::Sid);
    ap.set("clipType", 6.0f); // Cassette
    ap.set("echoAge", 0.1721f);
    ap.set("echoFeedback", 0.8164f);
    ap.set("echoMix", 0.23f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.0893f);
    ap.set("lofiBits", 4.0f);
    ap.set("masterGain", -11.3f);
    ap.set("noise_aftertouch", 0.2997f);
    ap.set("noise_amDepth", 1.0f);
    ap.set("noise_amRate", 13.1515f);
    ap.set("noise_amShape", 3.0f);
    ap.set("noise_attack", 0.004f);
    ap.set("noise_colour", 0.7874f);
    ap.set("noise_decay", 1.4639f);
    ap.set("noise_string", 1.0f);
    ap.set("noise_stringDamp", 1.0f);
    ap.set("noise_stringDecay", 0.1172f);
    ap.set("noise_stringPoint", 0.0112f);
    ap.set("noise_sustain", 0.0f);
    ap.set("noise_vel", 0.301f);
    ap.set("resonatorMix", 0.1724f);
    ap.set("resonatorMode", 3.0f);
    ap.set("reverbDamp", 0.2519f);
    ap.set("reverbDecay", 1.9839f);
    ap.set("reverbMix", 0.2465f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.02f);
    ap.set("reverbType", 1.0f);
    ap.set("stretch", -0.214f);
    ap.set("track", 0.7f);
    ap.set("wobble", 0.1298f);
    return true;
  }
  if (name == "Rise & Fall") {
    ap.neutralBase();

    ap.oscTable(params::pmShapeSuffix,
                {41.0f, 42.0f, 41.0f, 42.0f, 41.0f, 42.0f, 41.0f, 42.0f, 41.0f,
                 42.0f, 41.0f, 42.0f, 41.0f, 42.0f, 41.0f, 42.0f, 41.0f, 42.0f,
                 41.0f, 42.0f, 41.0f, 42.0f, 41.0f, 42.0f, 41.0f, 42.0f, 41.0f,
                 42.0f, 41.0f, 42.0f, 41.0f, 42.0f});
    ap.oscTable(params::pmRateSuffix,
                {11.908f, 10.0414f, 8.4303f, 7.0771f, 5.9415f, 4.9878f, 4.1873f,
                 3.5151f, 2.9512f, 2.4775f, 2.0799f, 1.7461f, 1.4658f, 1.2306f,
                 1.0331f, 0.8673f, 0.7281f, 0.6113f, 0.5131f, 0.4308f, 0.3617f,
                 0.3036f, 0.2549f, 0.214f, 0.1796f, 0.1508f, 0.1266f, 0.1063f,
                 0.0892f, 0.0749f, 0.0629f, 0.0528f});
    ap.allOsc(params::pmDepthSuffix, [](int) { return 704.4057; });
    ap.oscTable(params::driftSuffix,
                {0.5594f, 0.8081f, 1.0843f, 1.3818f, 1.7022f, 2.0474f, 2.4193f,
                 2.8199f, 3.2513f, 3.7161f, 4.2168f, 4.7562f, 5.3371f, 5.9629f,
                 6.6371f, 7.3633f, 8.1455f, 8.9881f, 9.8958f, 10.8736f,
                 11.9268f, 13.0614f, 14.2835f, 15.6f, 17.0182f, 18.5458f,
                 20.1914f, 21.964f, 23.8734f, 24.9625f, 24.9625f, 24.9625f});
    ap.allOsc(params::strikeSuffix, [](int) { return 0.1828; });
    ap.oscTable(params::attackSuffix,
                {0.0619f, 0.0703f, 0.0802f, 0.0914f, 0.1043f, 0.1189f, 0.1356f,
                 0.1547f, 0.1764f, 0.2012f, 0.2294f, 0.2616f, 0.2984f, 0.3403f,
                 0.3881f, 0.4426f, 0.5048f, 0.5757f, 0.6565f, 0.7487f, 0.8539f,
                 0.9739f, 1.1106f, 1.2667f, 1.4446f, 1.6475f, 1.8789f, 2.1429f,
                 2.4438f, 2.7871f, 3.1785f, 3.625f});
    ap.oscTable(params::decaySuffix,
                {1.2728f, 1.4203f, 1.5903f, 1.7808f, 1.994f, 2.2328f, 2.5003f,
                 2.7997f, 3.135f, 3.5105f, 3.9309f, 4.4016f, 4.9288f, 5.519f,
                 6.18f, 6.9201f, 7.749f, 8.677f, 9.7161f, 10.8797f, 12.1826f,
                 13.6417f, 15.2752f, 17.1047f, 19.153f, 20.0f, 20.0f, 20.0f,
                 20.0f, 20.0f, 20.0f, 20.0f});
    ap.oscTable(params::sustainSuffix,
                {0.0331f, 0.0265f, 0.02f, 0.0134f, 0.0068f, 0.0003f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f});
    ap.oscTable(params::swellSuffix,
                {0.0064f, 0.0062f, 0.0059f, 0.0057f, 0.0055f, 0.0053f, 0.0051f,
                 0.0049f, 0.0048f, 0.0046f, 0.0044f, 0.0042f, 0.0041f, 0.0039f,
                 0.0037f, 0.0036f, 0.0034f, 0.0033f, 0.0031f, 0.003f, 0.0029f,
                 0.0027f, 0.0026f, 0.0025f, 0.0024f, 0.0023f, 0.0021f, 0.002f,
                 0.0019f, 0.0018f, 0.0017f, 0.0016f});
    ap.oscTable(params::offLevelSuffix,
                {0.4507f, 0.4323f, 0.4135f, 0.3948f, 0.3761f, 0.3687f, 0.3613f,
                 0.3539f, 0.3466f, 0.3392f, 0.3318f, 0.3244f, 0.317f, 0.3096f,
                 0.3022f, 0.2948f, 0.2874f, 0.28f, 0.2726f, 0.2653f, 0.2579f,
                 0.2505f, 0.2431f, 0.2357f, 0.2283f, 0.2209f, 0.2135f, 0.2061f,
                 0.1987f, 0.1914f, 0.184f, 0.1767f});
    ap.oscTable(params::releaseSuffix,
                {0.0081f, 0.0103f, 0.0133f, 0.0171f, 0.022f, 0.0283f, 0.0364f,
                 0.0468f, 0.0603f, 0.0776f, 0.0998f, 0.1285f, 0.1654f, 0.2128f,
                 0.2739f, 0.3526f, 0.4538f, 0.5841f, 0.7518f, 0.9676f, 1.2454f,
                 1.603f, 2.0631f, 2.6555f, 3.4178f, 4.3991f, 5.6621f, 7.2877f,
                 9.3798f, 12.0728f, 15.5388f, 20.0f});
    ap.allOsc(params::amRateSuffix, [](int) { return 3.9719; });
    ap.oscTable(params::amDepthSuffix,
                {0.5327f, 0.5327f, 0.5327f, 0.5327f, 0.5327f, 0.5327f, 0.5978f,
                 0.5327f, 0.5327f, 0.5327f, 0.5327f, 0.5327f, 0.5327f, 0.5978f,
                 0.5327f, 0.5327f, 0.5327f, 0.5327f, 0.5327f, 0.5327f, 0.5327f,
                 0.5327f, 0.5327f, 0.5327f, 0.5327f, 0.5327f, 0.5327f, 0.5978f,
                 0.5978f, 0.5327f, 0.5327f, 0.5327f});
    ap.oscTable(params::velSuffix,
                {-0.004f, 0.0279f, 0.0603f, 0.0928f, 0.1252f, 0.1576f, 0.19f,
                 0.2225f, 0.2549f, 0.2873f, 0.3197f, 0.3521f, 0.3845f, 0.417f,
                 0.4494f, 0.4818f, 0.5142f, 0.5466f, 0.5791f, 0.6115f, 0.6439f,
                 0.6763f, 0.7087f, 0.7412f, 0.7736f, 0.806f, 0.8384f, 0.8708f,
                 0.9032f, 0.9357f, 0.9681f, 1.0f});
    ap.oscTable(params::atSuffix,
                {0.0181f, 0.0173f, 0.017f, 0.0167f, 0.0173f, 0.0161f, 0.0166f,
                 0.0155f, 0.0159f, 0.0155f, 0.0152f, 0.0106f, 0.0144f, 0.0141f,
                 0.0137f, 0.013f, 0.013f, 0.0126f, 0.0123f, 0.0119f, 0.0116f,
                 0.0112f, 0.0108f, 0.0086f, 0.0101f, 0.0098f, 0.0094f, 0.0091f,
                 0.0087f, 0.0083f, 0.008f, 0.0082f});
    ap.oscTable(params::keySuffix,
                {0.6123f, 0.5733f, 0.5339f, 0.4944f, 0.4549f, 0.4154f, 0.3759f,
                 0.3363f, 0.2969f, 0.2573f, 0.2179f, 0.1784f, 0.1388f, 0.0994f,
                 0.0598f, 0.0204f, -0.0192f, -0.0587f, -0.0982f, -0.1377f,
                 -0.1772f, -0.2167f, -0.2562f, -0.2957f, -0.3352f, -0.3747f,
                 -0.4142f, -0.4537f, -0.4932f, -0.5327f, -0.5722f, -0.6111f});
    ap.oscTable(params::volumeSuffix,
                {1.0f, 0.69f, 0.4761f, 0.3286f, 0.2267f, 0.1564f, 0.108f,
                 0.0745f, 0.0514f, 0.0355f, 0.0245f, 0.0169f, 0.0117f, 0.008f,
                 0.0055f, 0.0038f, 0.0026f, 0.0018f, 0.0013f, 0.0009f, 0.0006f,
                 0.0004f, 0.0003f, 0.0002f, 0.0001f, 0.0001f, 0.0001f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f});
    ap.set("h03_pan", -1.0f);
    ap.set("h04_pan", 1.0f);
    ap.set("h05_pan", -1.0f);
    ap.set("h06_pan", 1.0f);
    ap.set("h07_pan", 1.0f);
    ap.set("h08_pan", -1.0f);
    ap.set("h09_pan", -1.0f);
    ap.set("h10_pan", 1.0f);
    ap.set("h11_pan", 1.0f);
    ap.set("h12_pan", -1.0f);
    ap.set("h13_pan", -1.0f);
    ap.set("h14_pan", 1.0f);
    ap.set("h15_pan", -1.0f);
    ap.set("h16_pan", 1.0f);
    ap.set("h17_pan", 1.0f);
    ap.set("h18_pan", -1.0f);
    ap.set("h19_pan", -1.0f);
    ap.set("h20_pan", 1.0f);
    ap.set("h21_pan", 1.0f);
    ap.set("h22_pan", -1.0f);
    ap.set("h23_pan", -1.0f);
    ap.set("h24_pan", 1.0f);
    ap.set("h25_pan", 1.0f);
    ap.set("h26_pan", -1.0f);
    ap.set("h27_pan", -1.0f);
    ap.set("h28_pan", 1.0f);
    ap.set("h29_pan", 1.0f);
    ap.set("h30_pan", -1.0f);
    ap.set("h31_pan", 1.0f);
    ap.set("h32_pan", -1.0f);
    ap.set("amInPhase", 1.0f);
    ap.set("character", 6.0f);
    ap.set("clipType", 7.0f);
    ap.set("echoAge", 0.8731f);
    ap.set("echoFeedback", 0.1058f);
    ap.set("echoMix", 0.2202f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.1038f);
    ap.set("macro1_row", 15.0f);
    ap.set("masterGain", -4.5f);
    ap.set("noise_aftertouch", 0.6672f);
    ap.set("noise_amDepth", 0.5772f);
    ap.set("noise_amRate", 1.4251f);
    ap.set("noise_amShape", 6.0f);
    ap.set("noise_attack", 0.0172f);
    ap.set("noise_colour", 0.0f);
    ap.set("noise_decay", 0.0659f);
    ap.set("noise_keyboard", 0.3551f);
    ap.set("noise_offLevel", 0.5042f);
    ap.set("noise_release", 0.0492f);
    ap.set("noise_strike", 0.1122f);
    ap.set("noise_string", 0.1096f);
    ap.set("noise_stringDamp", 0.994f);
    ap.set("noise_stringDecay", 0.05f);
    ap.set("noise_stringPoint", 0.1579f);
    ap.set("noise_sustain", 0.0527f);
    ap.set("noise_swell", 0.0044f);
    ap.set("noise_vel", 0.395f);
    ap.set("noise_volume", 0.1979f);
    ap.set("resonatorDamp", 0.4901f);
    ap.set("resonatorDecay", 0.3457f);
    ap.set("resonatorMix", 0.402f);
    ap.set("resonatorMode", 2.0f);
    ap.set("reverbDamp", 0.2737f);
    ap.set("reverbDecay", 0.3311f);
    ap.set("reverbMix", 0.2611f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0258f);
    ap.set("track", 1.5f);
    ap.set("wobble", 0.1307f);
    return true;
  }

  if (name == "Shimmer") {
    ap.neutralBase();

    ap.allOsc(params::volumeSuffix, [](int n) {
      return n == 1 ? 0.6 : (n >= 8 ? 0.5 / std::sqrt((double)n) : 0.0);
    });
    ap.allOsc(params::delaySuffix, [](int n) { return 0.04 * (n - 1); });
    ap.allOsc(params::attackSuffix, [](int) { return 1.5; });
    ap.allOsc(params::releaseSuffix, [](int) { return 4.0; });
    // Every partial breathes at its own rate, so the spectrum keeps changing.
    ap.allOsc(params::amDepthSuffix, [](int) { return 0.5; });
    ap.allOsc(params::amRateSuffix, [](int n) { return 0.15 + 0.05 * n; });
    ap.allOsc(params::pmDepthSuffix, [](int) { return 4.0; });
    ap.allOsc(params::pmRateSuffix, [](int n) { return 0.2 + 0.03 * n; });
    ap.allOsc(params::driftSuffix, [](int) { return 12.0; });

    ap.fanOut(1.0);

    // Bulb adds a pitch-linked breathing to the level's own.
    ap.character(Character::Bulb);

    ap.reverb(0.45f, 8.0f, 0.4f, ReverbType::Plate);
    ap.echo(0.28f, 0.66f, 0.55f, 0.6f);
    ap.set("masterGain", -9.0f);
    return true;
  }
  if (name == "Slow Pad") {
    ap.neutralBase();

    // Staggered envelope delays so the spectrum unfolds, with mirrored pans.
    ap.oscTable(params::pmRateSuffix,
                {1.2542f, 1.6849f, 2.4576f, 0.153f, 0.2013f, 2.5563f, 3.209f,
                 0.5424f, 0.1855f, 3.0829f, 0.4622f, 0.1945f, 1.9676f, 2.1286f,
                 0.5098f, 0.4064f, 0.59f, 0.2945f, 1.1357f, 0.1476f, 2.0863f,
                 0.1762f, 0.9226f, 3.1499f, 0.7736f, 1.3763f, 3.0784f, 0.461f,
                 0.3086f, 1.9705f, 1.5774f, 1.4023f});
    ap.oscTable(params::pmDepthSuffix,
                {0.0518f, 0.8223f, 2.1418f, 2.1418f, 2.1418f, 2.1418f, 2.1418f,
                 2.1418f, 2.1418f, 2.1418f, 2.1418f, 2.1418f, 2.1418f, 2.1418f,
                 2.1418f, 2.1418f, 2.1418f, 2.1418f, 2.1418f, 2.1418f, 2.1418f,
                 2.1418f, 2.1418f, 2.1418f, 2.1418f, 2.1418f, 2.1418f, 2.1418f,
                 2.1418f, 2.1418f, 2.1418f, 2.1418f});
    ap.allOsc(params::driftSuffix, [](int) { return 7.0; });
    ap.oscTable(params::delaySuffix,
                {0.0f, 0.05f, 0.1f, 0.15f, 0.2f, 0.25f, 0.3f, 0.35f, 0.4f,
                 0.45f, 0.5f, 0.55f, 0.6f, 0.65f, 0.7f, 0.75f, 0.8f, 0.85f,
                 0.9f, 0.95f, 1.0f, 1.05f, 1.1f, 1.15f, 1.2f, 1.25f, 1.3f,
                 1.35f, 1.4f, 1.45f, 1.5f, 1.55f});
    ap.allOsc(params::attackSuffix, [](int) { return 0.8; });
    ap.allOsc(params::decaySuffix, [](int) { return 4.0; });
    ap.allOsc(params::sustainSuffix, [](int) { return 0.8; });
    ap.allOsc(params::releaseSuffix, [](int) { return 3.0; });
    ap.oscTable(params::amRateSuffix,
                {0.37f, 0.44f, 0.51f, 0.58f, 0.65f, 0.72f, 0.79f, 0.86f, 0.93f,
                 1.0f, 1.07f, 1.14f, 1.21f, 1.28f, 1.35f, 1.42f, 1.49f, 1.56f,
                 1.63f, 1.7f, 1.77f, 1.84f, 1.91f, 1.98f, 2.05f, 2.12f, 2.19f,
                 2.26f, 2.33f, 2.4f, 2.47f, 2.54f});
    ap.allOsc(params::amDepthSuffix, [](int) { return 0.15; });
    ap.oscTable(params::volumeSuffix,
                {1.0f, 0.5f, 0.3333f, 0.25f, 0.2f, 0.1667f, 0.1429f, 0.125f,
                 0.1111f, 0.1f, 0.0909f, 0.0833f, 0.0769f, 0.0714f, 0.0667f,
                 0.0625f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f});
    ap.oscTable(params::panSuffix,
                {0.0f, 0.0f, 0.1807f, -0.1807f, -0.2556f, 0.2556f, 0.313f,
                 -0.313f, -0.3615f, 0.3615f, 0.4041f, -0.4041f, -0.4427f,
                 0.4427f, 0.4782f, -0.4782f, -0.5112f, 0.5112f, 0.5422f,
                 -0.5422f, -0.5715f, 0.5715f, 0.5994f, -0.5994f, -0.6261f,
                 0.6261f, 0.6517f, -0.6517f, -0.6763f, 0.6763f, 0.7f, -0.7f});
    ap.set("masterGain", -9.0f);
    ap.set("track", 2.5f);
    ap.character(Character::Bulb);
    ap.set("wobble", 0.1463f);
    ap.set("echoOn", 1.0f);
    ap.set("echoMix", 0.3429f);
    ap.set("echoAge", 0.5593f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbMix", 0.35f);
    ap.set("reverbDecay", 5.0f);
    ap.set("reverbDamp", 0.55f);
    ap.set("reverbPreDelay", 0.0262f);
    ap.set("noise_colour", 0.7012f);
    ap.set("noise_delay", 0.0401f);
    ap.set("noise_attack", 1.5788f);
    ap.set("noise_decay", 3.1351f);
    ap.set("noise_sustain", 0.4765f);
    ap.set("noise_amDepth", 0.6246f);
    ap.set("noise_volume", 0.015f);
    return true;
  }
  if (name == "Soft Trio") {
    ap.neutralBase();

    // A Karplus-Strong string on the noise channel over the first two
    // partials, plucked like a clavichord or a guitar. Pressure or the mod
    // wheel brings in a vibraphone on the fourth and eighth partials, with
    // faint partials behind it that swell slowly and wander in pitch. All of
    // it is panned hard right, and the Digital echo, short, loud and with
    // little feedback, answers on the left at the same level, which doubles
    // it into stereo.
    ap.oscTable(params::attackSuffix,
                {0.0002f, 0.0002f, 0.6273f, 0.0002f, 0.6468f, 0.6403f, 0.685f,
                 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 0.0002f, 0.3758f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 0.0002f, 0.0002f, 0.0002f, 0.0002f});
    ap.oscTable(params::decaySuffix,
                {2.2463f, 1.8657f, 3.4212f, 1.541f, 0.9854f, 3.1089f, 0.994f,
                 0.2177f, 2.0177f, 2.0177f, 2.0177f, 2.0177f, 2.0177f, 2.0177f,
                 2.0177f, 2.1758f, 2.0177f, 2.0177f, 2.0177f, 2.0177f, 2.0177f,
                 2.0177f, 2.0177f, 2.0177f, 2.0177f, 2.0177f, 2.0177f, 2.0177f,
                 2.0177f, 2.0177f, 2.0177f, 2.0177f});
    ap.allOsc(params::sustainSuffix, [](int) { return 0.0; });
    ap.oscTable(params::releaseSuffix,
                {0.0045f, 0.0042f, 0.8334f, 1.1497f, 0.6235f, 0.6685f, 0.5346f,
                 0.001f, 0.001f, 0.001f, 0.001f, 0.001f, 0.001f, 0.001f, 0.001f,
                 0.5649f, 0.001f, 0.001f, 0.001f, 0.001f, 0.001f, 0.001f,
                 0.001f, 0.001f, 0.001f, 0.001f, 0.001f, 0.001f, 0.001f, 0.001f,
                 0.001f, 0.001f});
    ap.oscTable(params::velSuffix,
                {0.3562f, 0.6054f, 0.4752f, 0.7495f, 1.0f, 0.8186f, 1.0f, 1.0f,
                 0.0406f, 0.046f, 0.0515f, 0.0571f, 0.0627f, 0.0685f, 0.0743f,
                 0.858f, 0.0861f, 0.0922f, 0.0983f, 0.1045f, 0.1108f, 0.1172f,
                 0.1237f, 0.1303f, 0.137f, 0.1438f, 0.1508f, 0.1578f, 0.1649f,
                 0.1722f, 0.1796f, 0.1869f});
    ap.set("h01_amDepth", 0.405f);
    ap.set("h01_keyboard", -0.5603f);
    ap.set("h01_offLevel", 0.1442f);
    ap.set("h01_pan", 1.0f);
    ap.set("h01_pmDepth", 1.113f);
    ap.set("h01_pmRate", 1.1952f);
    ap.set("h01_strike", 0.3488f);
    ap.set("h01_swell", 0.0079f);
    ap.set("h01_volume", 1.0f);
    ap.set("h02_amDepth", 0.7986f);
    ap.set("h02_delay", 0.0063f);
    ap.set("h02_drift", 0.3327f);
    ap.set("h02_keyboard", -0.4996f);
    ap.set("h02_offLevel", 0.0908f);
    ap.set("h02_pan", 1.0f);
    ap.set("h02_pmDepth", 3.9182f);
    ap.set("h02_pmRate", 1.7699f);
    ap.set("h02_strike", 0.5763f);
    ap.set("h02_swell", 0.0025f);
    ap.set("h02_volume", 0.7108f);
    ap.set("h03_aftertouch", 0.0315f);
    ap.set("h03_amDepth", 0.5016f);
    ap.set("h03_amRate", 2.0787f);
    ap.set("h03_drift", 1.6083f);
    ap.set("h03_glide", 0.1077f);
    ap.set("h03_keyboard", -0.5258f);
    ap.set("h03_pan", 1.0f);
    ap.set("h03_pmDepth", 19.0891f);
    ap.set("h03_pmRate", 1.379f);
    ap.set("h03_pmShape", 7.0f);
    ap.set("h04_aftertouch", 0.655f);
    ap.set("h04_amDepth", 1.0f);
    ap.set("h04_delay", 0.0226f);
    ap.set("h04_drift", 0.2953f);
    ap.set("h04_keyboard", -0.573f);
    ap.set("h04_pan", 1.0f);
    ap.set("h04_pmDepth", 3.302f);
    ap.set("h04_pmRate", 5.3003f);
    ap.set("h04_pmShape", 7.0f);
    ap.set("h04_swell", 0.0483f);
    ap.set("h05_aftertouch", 0.007f);
    ap.set("h05_amDepth", 1.0f);
    ap.set("h05_amRate", 6.1095f);
    ap.set("h05_drift", 3.5519f);
    ap.set("h05_glide", 0.4181f);
    ap.set("h05_keyboard", -0.2682f);
    ap.set("h05_pan", 1.0f);
    ap.set("h05_pmDepth", 16.7982f);
    ap.set("h05_pmRate", 3.1563f);
    ap.set("h05_pmShape", 7.0f);
    ap.set("h06_aftertouch", 0.0205f);
    ap.set("h06_amDepth", 0.8739f);
    ap.set("h06_amRate", 6.3542f);
    ap.set("h06_drift", 1.8858f);
    ap.set("h06_glide", 0.1905f);
    ap.set("h06_keyboard", -0.332f);
    ap.set("h06_pan", 1.0f);
    ap.set("h06_pmDepth", 15.4816f);
    ap.set("h06_pmRate", 1.114f);
    ap.set("h06_pmShape", 7.0f);
    ap.set("h07_aftertouch", 0.0064f);
    ap.set("h07_amDepth", 1.0f);
    ap.set("h07_amRate", 10.6982f);
    ap.set("h07_drift", 2.8284f);
    ap.set("h07_glide", 0.4381f);
    ap.set("h07_keyboard", -0.2255f);
    ap.set("h07_pan", 1.0f);
    ap.set("h07_pmDepth", 13.4214f);
    ap.set("h07_pmRate", 3.3943f);
    ap.set("h07_pmShape", 7.0f);
    ap.set("h08_aftertouch", 0.2967f);
    ap.set("h08_amDepth", 0.4146f);
    ap.set("h08_delay", 0.005f);
    ap.set("h08_keyboard", -0.2625f);
    ap.set("h08_pan", 1.0f);
    ap.set("h08_pmDepth", 6.7819f);
    ap.set("h08_pmShape", 7.0f);
    ap.set("h16_aftertouch", 0.0141f);
    ap.set("h16_amDepth", 1.0f);
    ap.set("h16_amRate", 18.7665f);
    ap.set("h16_drift", 1.0604f);
    ap.set("h16_glide", 0.0261f);
    ap.set("h16_keyboard", -0.0986f);
    ap.set("h16_pan", 1.0f);
    ap.set("h16_pmDepth", 7.3837f);
    ap.set("h16_pmRate", 3.5657f);
    ap.set("amInPhase", 1.0f);
    ap.character(Character::Wheel);
    ap.set("clipType", 6.0f); // Cassette
    ap.set("echoAge", 0.08f);
    ap.set("echoFeedback", 0.1726f);
    ap.set("echoMix", 0.7509f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.0307f);
    ap.set("echoType", 2.0f);
    ap.set("glideMode", 1.0f);
    ap.set("lofiBits", 2.0f);
    ap.set("masterGain", 2.2f);
    ap.set("noise_aftertouch", -0.0983f);
    ap.set("noise_amDepth", 0.2007f);
    ap.set("noise_attack", 0.0002f);
    ap.set("noise_colour", 0.0032f);
    ap.set("noise_decay", 0.0045f);
    ap.set("noise_delay", 0.0021f);
    ap.set("noise_keyboard", 0.5615f);
    ap.set("noise_offLevel", 0.4333f);
    ap.set("noise_pan", 1.0f);
    ap.set("noise_release", 0.0019f);
    ap.set("noise_string", 0.4419f);
    ap.set("noise_stringDamp", 1.0f);
    ap.set("noise_stringDecay", 10.0f);
    ap.set("noise_stringPoint", 0.5401f);
    ap.set("noise_sustain", 0.0f);
    ap.set("noise_swell", 0.0011f);
    ap.set("noise_vel", 0.9121f);
    ap.set("noise_volume", 1.0f);
    ap.set("resonatorDamp", 0.875f);
    ap.set("resonatorDecay", 0.2896f);
    ap.set("resonatorMix", 0.1457f);
    ap.set("resonatorMode", 1.0f);
    ap.set("reverbDamp", 0.2163f);
    ap.set("reverbDecay", 0.3191f);
    ap.set("reverbMix", 0.1369f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0097f);
    ap.set("track", 6.0f);
    ap.set("wobble", 0.1078f);
    return true;
  }
  if (name == "Space Cowboy") {
    ap.neutralBase();

    // A tremolo guitar plucked from the noise string, over a stepping pad and
    // a gliding theremin-like whistle, with the resonator open.

    ap.set("h01_attack", -1.0f);
    ap.set("h01_decay", 1.4003f);
    ap.set("h01_release", 0.6325f);
    ap.set("h01_strike", 0.834f);
    ap.set("h01_sustain", 0.3339f);
    ap.set("h01_vel", 0.001f);
    ap.set("h01_volume", 1.0f);
    ap.set("h02_attack", 0.1151f);
    ap.set("h02_decay", 5.3991f);
    ap.set("h02_drift", 2.0381f);
    ap.set("h02_pmDepth", 5.2739f);
    ap.set("h02_pmRate", 2.26f);
    ap.set("h02_release", 0.2956f);
    ap.set("h02_sustain", 0.4589f);
    ap.set("h02_vel", 0.426f);
    ap.set("h02_volume", 0.5655f);
    ap.set("h03_attack", 0.1907f);
    ap.set("h03_decay", 5.4621f);
    ap.set("h03_drift", 3.5812f);
    ap.set("h03_pmDepth", 6.6182f);
    ap.set("h03_pmRate", 1.7645f);
    ap.set("h03_sustain", 0.277f);
    ap.set("h03_vel", 0.4711f);
    ap.set("h03_volume", 0.2202f);
    ap.set("h04_amDepth", 1.0f);
    ap.set("h04_amRate", 0.5094f);
    ap.set("h04_attack", 0.5988f);
    ap.set("h04_decay", 3.7462f);
    ap.set("h04_delay", 0.0721f);
    ap.set("h04_drift", 3.1871f);
    ap.set("h04_glide", 0.3318f);
    ap.set("h04_pan", -1.0f);
    ap.set("h04_pmDepth", 1200.0f);
    ap.set("h04_pmRate", 1.2572f);
    ap.set("h04_pmShape", 5.0f);
    ap.set("h04_sustain", 0.0f);
    ap.set("h04_vel", 0.6139f);
    ap.set("h04_volume", 0.5426f);
    ap.set("h05_aftertouch", 0.4814f);
    ap.set("h05_amDepth", 1.0f);
    ap.set("h05_amRate", 7.5021f);
    ap.set("h05_attack", 5.0f);
    ap.set("h05_decay", 1.8418f);
    ap.set("h05_drift", 4.7211f);
    ap.set("h05_glide", 0.6155f);
    ap.set("h05_pmDepth", 1200.0f);
    ap.set("h05_pmRate", 30.0f);
    ap.set("h05_pmShape", 7.0f);
    ap.set("h05_sustain", 0.0f);
    ap.set("h05_vel", 0.5173f);
    ap.set("h05_volume", 0.0005f);
    ap.set("h06_amDepth", 1.0f);
    ap.set("h06_amRate", 0.3081f);
    ap.set("h06_attack", 0.5149f);
    ap.set("h06_decay", 3.7214f);
    ap.set("h06_delay", 0.7315f);
    ap.set("h06_glide", 0.4086f);
    ap.set("h06_pan", 1.0f);
    ap.set("h06_pmDepth", 1200.0f);
    ap.set("h06_pmRate", 0.8396f);
    ap.set("h06_pmShape", 4.0f);
    ap.set("h06_sustain", 0.0f);
    ap.set("h06_vel", 0.6139f);
    ap.set("h06_volume", 0.5408f);
    ap.set("h07_amDepth", 0.5934f);
    ap.set("h07_amRate", 2.4788f);
    ap.set("h07_attack", 0.6835f);
    ap.set("h07_decay", 4.4293f);
    ap.set("h07_glide", 0.4856f);
    ap.set("h07_pan", -1.0f);
    ap.set("h07_pmDepth", 5.3895f);
    ap.set("h07_pmRate", 4.3377f);
    ap.set("h07_release", 1.1107f);
    ap.set("h07_sustain", 0.0f);
    ap.set("h07_vel", 0.5317f);
    ap.set("h07_volume", 0.0701f);
    ap.set("h08_aftertouch", 0.4983f);
    ap.set("h08_attack", 0.6802f);
    ap.set("h08_decay", 7.7766f);
    ap.set("h08_glide", 0.7874f);
    ap.set("h08_pmDepth", 18.1683f);
    ap.set("h08_pmRate", 3.5749f);
    ap.set("h08_release", 1.1213f);
    ap.set("h08_sustain", 0.0672f);
    ap.set("h08_vel", 0.5341f);
    ap.set("h08_volume", 0.5506f);
    ap.set("h09_amDepth", 0.5947f);
    ap.set("h09_amRate", 1.6213f);
    ap.set("h09_attack", 0.6881f);
    ap.set("h09_decay", 4.4293f);
    ap.set("h09_glide", 0.5356f);
    ap.set("h09_pan", 1.0f);
    ap.set("h09_pmDepth", 5.8273f);
    ap.set("h09_pmRate", 5.8457f);
    ap.set("h09_release", 1.2474f);
    ap.set("h09_sustain", 0.0f);
    ap.set("h09_vel", 0.534f);
    ap.set("h09_volume", 0.0658f);
    ap.set("h14_volume", 0.0f);
    ap.set("h16_aftertouch", 1.0f);
    ap.set("h16_amDepth", 1.0f);
    ap.set("h16_amRate", 2.604f);
    ap.set("h16_attack", 2.0045f);
    ap.set("h16_decay", 8.2651f);
    ap.set("h16_drift", 0.7227f);
    ap.set("h16_pan", 0.5973f);
    ap.set("h16_pmDepth", 14.341f);
    ap.set("h16_pmRate", 3.8561f);
    ap.set("h16_release", 2.0369f);
    ap.set("h16_sustain", 0.1058f);
    ap.set("h16_vel", 0.5938f);
    ap.set("h16_volume", 0.2191f);
    ap.set("h20_volume", 0.0f);
    ap.set("h24_aftertouch", 1.0f);
    ap.set("h24_amDepth", 1.0f);
    ap.set("h24_amRate", 1.058f);
    ap.set("h24_attack", 2.018f);
    ap.set("h24_decay", 8.289f);
    ap.set("h24_drift", 1.2034f);
    ap.set("h24_pan", -0.5976f);
    ap.set("h24_pmDepth", 6.8842f);
    ap.set("h24_pmRate", 4.8729f);
    ap.set("h24_release", 2.0547f);
    ap.set("h24_sustain", 0.1107f);
    ap.set("h24_vel", 0.6139f);
    ap.set("h24_volume", 0.2187f);
    ap.set("character", 5.0f);
    ap.set("clipType", 5.0f); // Console
    ap.set("echoAge", 0.1818f);
    ap.set("echoFeedback", 0.95f);
    ap.set("echoMix", 0.1992f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.0564f);
    ap.set("echoType", 2.0f);
    ap.set("glideTrigger", 1.0f);
    ap.set("lofiBits", 3.0f);
    ap.set("masterGain", -9.0f);
    ap.set("noise_aftertouch", 0.0914f);
    ap.set("noise_amDepth", 0.8748f);
    ap.set("noise_amRate", 7.626f);
    ap.set("noise_attack", 0.0003f);
    ap.set("noise_colour", 0.5011f);
    ap.set("noise_decay", 0.0024f);
    ap.set("noise_offLevel", 0.2783f);
    ap.set("noise_release", 0.0168f);
    ap.set("noise_strike", -0.5897f);
    ap.set("noise_string", 0.8848f);
    ap.set("noise_stringDamp", 0.0954f);
    ap.set("noise_stringDecay", 4.8938f);
    ap.set("noise_stringPoint", 0.132f);
    ap.set("noise_sustain", 0.0103f);
    ap.set("noise_vel", 0.6139f);
    ap.set("noise_volume", 1.0f);
    ap.set("resonatorDamp", 0.1697f);
    ap.set("resonatorDecay", 4.5139f);
    ap.set("resonatorMix", 0.3021f);
    ap.set("resonatorMode", 2.0f);
    ap.set("reverbDamp", 0.0913f);
    ap.set("reverbDecay", 4.275f);
    ap.set("reverbMix", 0.1643f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0213f);
    ap.set("reverbType", 1.0f);
    ap.set("stretch", 0.0642f);
    ap.set("track", 3.8f);
    ap.set("wobble", 0.1618f);
    return true;
  }
  if (name == "Space Flute") {
    ap.neutralBase();

    // A synthesised pan flute far off. The breath is the held noise channel.

    ap.oscTable(params::pmRateSuffix,
                {1.3544f, 2.1602f, 2.7113f, 3.7712f, 7.7323f, 0.3224f, 2.9698f,
                 4.5685f, 1.4947f, 0.5585f, 2.9589f, 0.6277f, 1.3749f, 4.194f,
                 0.5581f, 1.3022f, 0.9668f, 3.5491f, 1.328f, 1.3924f, 0.4854f,
                 5.1963f, 0.7553f, 3.1087f, 1.4386f, 3.986f, 3.5834f, 5.5584f,
                 4.1209f, 3.085f, 6.2335f, 1.9861f});
    ap.oscTable(params::pmDepthSuffix,
                {5.5184f, 5.8528f, 6.1986f, 6.5565f, 6.9267f, 6.5565f, 6.1986f,
                 5.8528f, 5.5184f, 5.1952f, 4.8828f, 4.5808f, 4.2889f, 4.0067f,
                 3.734f, 3.4703f, 3.2155f, 2.9691f, 2.731f, 2.5008f, 2.2783f,
                 2.0633f, 1.8554f, 1.6544f, 1.4602f, 1.2724f, 1.0909f, 0.9154f,
                 0.7458f, 0.5819f, 0.4235f, 0.2703f});
    ap.allOsc(params::driftSuffix, [](int) { return 1.6123; });
    ap.oscTable(params::attackSuffix,
                {0.0557f, 0.0471f, 0.0392f, 0.0304f, 0.0467f, 0.0342f, 0.0523f,
                 0.0712f, 0.0469f, 0.0672f, 0.0409f, 0.101f, 0.0366f, 0.1181f,
                 0.0694f, 0.1054f, 0.0724f, 0.0513f, 0.0398f, 0.0634f, 0.0398f,
                 0.0406f, 0.0435f, 0.0155f, 0.0286f, 0.0288f, 0.0295f, 0.0165f,
                 0.007f, 0.0051f, 0.0165f, 0.0241f});
    ap.oscTable(params::sustainSuffix,
                {0.7145f, 0.2628f, 0.2763f, 0.053f, 0.2089f, 0.0577f, 0.1523f,
                 0.069f, 0.0214f, 0.0146f, 0.0305f, 0.009f, 0.0193f, 0.0117f,
                 0.0085f, 0.0138f, 0.0094f, 0.0144f, 0.0111f, 0.0214f, 0.0366f,
                 0.0328f, 0.0548f, 0.0932f, 0.1641f, 0.0f, 0.0876f, 0.114f,
                 0.082f, 0.0908f, 0.0858f, 0.0f});
    ap.allOsc(params::releaseSuffix, [](int) { return 0.008; });
    ap.allOsc(params::amDepthSuffix, [](int) { return 0.4792; });
  ap.oscTable(params::velSuffix,
              {-0.0283f, -0.0201f, -0.012f, -0.0039f, 0.3169f, 0.325f,  0.3332f,
               0.3415f,  0.35f,    0.3587f, 0.3676f,  0.3766f, 0.3859f, 0.3953f,
               0.405f,   0.4148f,  0.4249f, 0.4353f,  0.4459f, 0.4567f, 0.4678f,
               0.4793f,  0.491f,   0.5031f, 0.5155f,  0.5283f, 0.5414f, 0.555f,
               0.569f,   0.5835f,  0.5984f, 0.6139f});
    ap.oscTable(params::volumeSuffix,
                {1.0f, 0.0409f, 0.332f, 0.0138f, 0.1832f, 0.0228f, 0.1528f,
                 0.015f, 0.1055f, 0.04f, 0.0774f, 0.0549f, 0.106f, 0.0466f,
                 0.0903f, 0.0634f, 0.0746f, 0.085f, 0.076f, 0.0222f, 0.0121f,
                 0.0143f, 0.0054f, 0.0042f, 0.0024f, 0.0187f, 0.0037f, 0.0028f,
                 0.0031f, 0.002f, 0.0018f, 0.0077f});
    ap.set("h02_decay", 0.2074f);
    ap.set("h02_pan", -1.0f);
    ap.set("h03_pan", 0.2326f);
    ap.set("h04_decay", 0.4813f);
    ap.set("h04_pan", 1.0f);
    ap.set("h05_pan", -0.7375f);
    ap.set("h06_pan", -1.0f);
    ap.set("h07_decay", 0.3087f);
    ap.set("h07_pan", 0.943f);
    ap.set("h08_decay", 0.5518f);
    ap.set("h08_pan", -1.0f);
    ap.set("h09_decay", 0.0399f);
    ap.set("h09_pan", 1.0f);
    ap.set("h10_decay", 0.2134f);
    ap.set("h10_pan", 1.0f);
    ap.set("h11_decay", 0.331f);
    ap.set("h11_pan", 1.0f);
    ap.set("h12_decay", 0.0912f);
    ap.set("h12_pan", -1.0f);
    ap.set("h13_decay", 0.1252f);
    ap.set("h13_pan", -1.0f);
    ap.set("h14_decay", 0.0534f);
    ap.set("h14_pan", 1.0f);
    ap.set("h15_decay", 0.0127f);
    ap.set("h15_pan", -1.0f);
    ap.set("h16_decay", 0.0218f);
    ap.set("h16_pan", 1.0f);
    ap.set("h17_decay", 0.0154f);
    ap.set("h17_pan", -1.0f);
    ap.set("h18_decay", 0.0116f);
    ap.set("h18_pan", 1.0f);
    ap.set("h19_decay", 0.0145f);
    ap.set("h19_pan", -1.0f);
    ap.set("h20_decay", 0.4036f);
    ap.set("h20_pan", 1.0f);
    ap.set("h21_decay", 0.4702f);
    ap.set("h21_pan", -1.0f);
    ap.set("h22_decay", 0.2632f);
    ap.set("h22_pan", 1.0f);
    ap.set("h23_decay", 0.6719f);
    ap.set("h23_pan", -1.0f);
    ap.set("h24_pan", -1.0f);
    ap.set("h25_decay", 0.5645f);
    ap.set("h25_pan", 1.0f);
    ap.set("h26_decay", 0.1013f);
    ap.set("h26_pan", -1.0f);
    ap.set("h27_decay", 0.4502f);
    ap.set("h27_pan", 1.0f);
    ap.set("h28_pan", -1.0f);
    ap.set("h29_decay", 0.558f);
    ap.set("h29_pan", 1.0f);
    ap.set("h30_pan", -1.0f);
    ap.set("h31_pan", 1.0f);
    ap.set("h32_decay", 0.0926f);
    ap.set("h32_pan", -1.0f);
    ap.set("clipType", 2.0f); // Asymmetric
    ap.set("echoAge", 0.4097f);
    ap.set("echoFeedback", 0.7189f);
    ap.set("echoMix", 0.2533f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.3583f);
    ap.set("lofiBits", 4.0f);
    ap.set("masterGain", -6.0f);
    ap.set("noise_attack", 0.0645f);
    ap.set("noise_colour", 0.1192f);
    ap.set("noise_decay", 0.1374f);
    ap.set("noise_sustain", 0.2331f);
    ap.set("noise_vel", 0.5397f);
    ap.set("noise_volume", 0.1882f);
    ap.set("reverbDamp", 0.0716f);
    ap.set("reverbDecay", 3.5185f);
    ap.set("reverbMix", 0.1989f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0233f);
    ap.set("stretch", 154.4952f);
    ap.set("track", 2.0f);
    ap.character(Character::Bulb);
    ap.set("wobble", 0.2795f);
    return true;
  }
  if (name == "Space Koto") {
    ap.neutralBase();

    // A koto-like pluck over a pad. The octaves of the root hold on and jump
    // an octave in square steps at rates of their own, with their levels
    // stepping at random.
    ap.allOsc(params::tuneSuffix, [](int) { return 0.891; });
    ap.oscTable(params::pmShapeSuffix,
                {8.0f, 4.0f, 5.0f, 4.0f, 4.0f, 5.0f, 4.0f, 4.0f, 4.0f, 4.0f,
                 4.0f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f,
                 4.0f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f,
                 4.0f, 4.0f});
    ap.oscTable(params::pmRateSuffix,
                {3.1896f, 0.5808f, 0.6495f, 0.4632f, 0.8383f, 0.997f, 1.1587f,
                 1.6232f, 1.0275f, 1.6361f, 1.5519f, 1.1112f, 1.0761f, 4.4171f,
                 4.5346f, 4.6553f, 4.7791f, 4.9063f, 5.0368f, 5.1708f, 5.3084f,
                 5.4496f, 5.5946f, 5.7434f, 5.8962f, 6.053f, 6.2141f, 6.3794f,
                 6.5491f, 6.7233f, 6.9022f, 7.0858f});
    ap.oscTable(params::pmDepthSuffix,
                {192.9519f, 1200.0f, 1200.0f, 1200.0f, 1200.0f, 1200.0f,
                 1200.0f, 1200.0f, 1200.0f, 1200.0f, 1200.0f, 1200.0f, 1200.0f,
                 1200.0f, 1200.0f, 1200.0f, 1200.0f, 1200.0f, 1200.0f, 1200.0f,
                 1200.0f, 1200.0f, 1200.0f, 1200.0f, 1200.0f, 1200.0f, 1200.0f,
                 1200.0f, 1200.0f, 1200.0f, 1200.0f, 1200.0f});
    ap.allOsc(params::driftSuffix, [](int) { return 2.0751; });
    ap.oscTable(params::strikeSuffix,
                {0.2115f, 0.5248f, 0.5248f, 0.5248f, 0.5248f, 0.5248f, 0.5248f,
                 0.5248f, 0.5248f, 0.5248f, 0.5248f, 0.5248f, 0.5248f, 0.5248f,
                 0.5248f, 0.5248f, 0.5248f, 0.5248f, 0.5248f, 0.5248f, 0.5248f,
                 0.5248f, 0.5248f, 0.5248f, 0.5248f, 0.5248f, 0.5248f, 0.5248f,
                 0.5248f, 0.5248f, 0.5248f, 0.5248f});
    ap.oscTable(params::attackSuffix,
                {0.0267f, 0.0945f, 0.1966f, 0.0945f, 0.4018f, 0.1966f, 0.4018f,
                 0.0945f, 0.4018f, 0.4018f, 0.4018f, 0.1966f, 0.4018f, 0.4018f,
                 0.4018f, 0.0945f, 0.4018f, 0.4018f, 0.4018f, 0.4018f, 0.4018f,
                 0.4018f, 0.4018f, 0.1966f, 0.4018f, 0.4018f, 0.4018f, 0.4018f,
                 0.4018f, 0.4018f, 0.4018f, 0.0945f});
    ap.oscTable(params::decaySuffix,
                {7.3911f, 4.618f, 4.1697f, 3.765f, 3.3995f, 3.0695f, 2.7715f,
                 2.5025f, 2.2596f, 2.0402f, 1.8422f, 1.6634f, 1.5019f, 1.3561f,
                 1.2245f, 1.1056f, 0.9983f, 0.9014f, 0.8139f, 0.7349f, 0.6636f,
                 0.5991f, 0.541f, 0.4885f, 0.4411f, 0.3982f, 0.3596f, 0.3247f,
                 0.2932f, 0.2647f, 0.239f, 0.2158f});
    ap.oscTable(params::sustainSuffix,
                {0.6976f, 0.5069f, 0.2081f, 0.5069f, 0.0417f, 0.2081f, 0.0417f,
                 0.5069f, 0.0417f, 0.0417f, 0.0417f, 0.2081f, 0.0417f, 0.0417f,
                 0.0417f, 0.5069f, 0.0417f, 0.0417f, 0.0417f, 0.0417f, 0.0417f,
                 0.0417f, 0.0417f, 0.2081f, 0.0417f, 0.0417f, 0.0417f, 0.0417f,
                 0.0417f, 0.0417f, 0.0417f, 0.5069f});
    ap.oscTable(params::releaseSuffix,
                {0.8311f, 0.7243f, 0.6312f, 0.5501f, 0.4795f, 0.4179f, 0.3642f,
                 0.3174f, 0.2766f, 0.2411f, 0.2101f, 0.1831f, 0.1596f, 0.1391f,
                 0.1212f, 0.1056f, 0.0921f, 0.0802f, 0.0699f, 0.0609f, 0.0531f,
                 0.0463f, 0.0403f, 0.0352f, 0.0306f, 0.0267f, 0.0233f, 0.0203f,
                 0.0177f, 0.0154f, 0.0134f, 0.0117f});
    ap.oscTable(params::amShapeSuffix,
                {39.0f, 5.0f, 5.0f, 5.0f, 5.0f, 5.0f, 5.0f, 5.0f, 5.0f, 5.0f,
                 5.0f, 5.0f, 5.0f, 5.0f, 5.0f, 5.0f, 5.0f, 5.0f, 5.0f, 5.0f,
                 5.0f, 5.0f, 5.0f, 5.0f, 5.0f, 5.0f, 5.0f, 5.0f, 5.0f, 5.0f,
                 5.0f, 5.0f});
    ap.oscTable(params::amRateSuffix,
                {0.602f, 0.6507f, 0.7044f, 0.7626f, 0.8255f, 0.8936f, 0.9674f,
                 1.0472f, 1.1336f, 1.2272f, 1.3284f, 1.4381f, 1.5568f, 1.6852f,
                 1.8243f, 1.9748f, 2.1378f, 2.3143f, 2.5052f, 2.712f, 2.9358f,
                 3.1781f, 3.4403f, 3.7243f, 4.0316f, 4.3643f, 4.7245f, 5.1144f,
                 5.5364f, 5.9934f, 6.4879f, 7.0165f});
    ap.oscTable(params::amDepthSuffix,
                {0.287f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                 1.0f, 1.0f});
    ap.oscTable(params::velSuffix,
                {0.1455f, 0.4156f, 0.4214f, 0.4271f, 0.4546f, 0.482f, 0.5095f,
                 0.5369f, 0.5643f, 0.5918f, 0.6192f, 0.6467f, 0.6741f, 0.7016f,
                 0.729f, 0.7564f, 0.7839f, 0.8113f, 0.8388f, 0.8662f, 0.8936f,
                 0.9211f, 0.9485f, 0.976f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                 1.0f, 1.0f});
    ap.oscTable(params::atSuffix,
                {0.2014f, 0.1977f, 0.1938f, 0.1899f, 0.1861f, 0.1822f, 0.1783f,
                 0.1744f, 0.1706f, 0.1667f, 0.1628f, 0.1589f, 0.1551f, 0.1512f,
                 0.1473f, 0.1434f, 0.1396f, 0.1357f, 0.1318f, 0.1279f, 0.1241f,
                 0.1202f, 0.1163f, 0.1124f, 0.1086f, 0.1047f, 0.1008f, 0.0969f,
                 0.0931f, 0.0892f, 0.0853f, 0.0814f});
    ap.oscTable(params::keySuffix,
                {-0.5953f, -0.5829f, -0.5704f, -0.558f, -0.5456f, -0.5331f,
                 -0.5207f, -0.5082f, -0.4958f, -0.4834f, -0.4709f, -0.4585f,
                 -0.4461f, -0.4336f, -0.4212f, -0.4088f, -0.3963f, -0.3839f,
                 -0.3714f, -0.359f, -0.3466f, -0.3341f, -0.3217f, -0.3093f,
                 -0.2968f, -0.2844f, -0.2719f, -0.2595f, -0.2471f, -0.2346f,
                 -0.2222f, -0.2101f});
    ap.set("h01_volume", 0.9449f);
    ap.set("h02_pan", -0.4977f);
    ap.set("h02_volume", 0.1496f);
    ap.set("h03_pan", 1.0f);
    ap.set("h03_volume", 0.2168f);
    ap.set("h04_pan", 0.5048f);
    ap.set("h04_volume", 0.3142f);
    ap.set("h05_pan", -1.0f);
    ap.set("h05_volume", 0.2168f);
    ap.set("h06_pan", -1.0f);
    ap.set("h06_volume", 0.1496f);
    ap.set("h07_pan", 0.9999f);
    ap.set("h07_volume", 0.1032f);
    ap.set("h08_pan", 0.9999f);
    ap.set("h08_volume", 0.0712f);
    ap.set("h09_pan", -1.0f);
    ap.set("h09_volume", 0.0492f);
    ap.set("h10_pan", -1.0f);
    ap.set("h10_volume", 0.0339f);
    ap.set("h11_pan", 0.9998f);
    ap.set("h11_volume", 0.0234f);
    ap.set("h12_pan", 0.9998f);
    ap.set("h12_volume", 0.0162f);
    ap.set("h13_pan", -1.0f);
    ap.set("h13_volume", 0.0111f);
    ap.set("h14_pan", -1.0f);
    ap.set("h14_volume", 0.0077f);
    ap.set("h15_pan", 0.9997f);
    ap.set("h15_volume", 0.0053f);
    ap.set("h16_pan", 0.9997f);
    ap.set("h16_volume", 0.0037f);
    ap.set("h17_pan", -1.0f);
    ap.set("h17_volume", 0.0025f);
    ap.set("h18_pan", -1.0f);
    ap.set("h18_volume", 0.0017f);
    ap.set("h19_pan", 0.9997f);
    ap.set("h19_volume", 0.0012f);
    ap.set("h20_pan", 0.9996f);
    ap.set("h20_volume", 0.0008f);
    ap.set("h21_pan", -1.0f);
    ap.set("h21_volume", 0.0006f);
    ap.set("h22_pan", -1.0f);
    ap.set("h22_volume", 0.0004f);
    ap.set("h23_pan", 0.9996f);
    ap.set("h23_volume", 0.0003f);
    ap.set("h24_pan", 0.9996f);
    ap.set("h24_volume", 0.0002f);
    ap.set("h25_pan", -1.0f);
    ap.set("h25_volume", 0.0001f);
    ap.set("h26_pan", -1.0f);
    ap.set("h26_volume", 0.0001f);
    ap.set("h27_pan", 0.9995f);
    ap.set("h27_volume", 0.0001f);
    ap.set("h28_pan", 0.9995f);
    ap.set("h28_volume", 0.0f);
    ap.set("h29_pan", -1.0f);
    ap.set("h29_volume", 0.0f);
    ap.set("h30_pan", -1.0f);
    ap.set("h30_volume", 0.0f);
    ap.set("h31_pan", 0.9994f);
    ap.set("h31_volume", 0.0f);
    ap.set("h32_pan", 0.9994f);
    ap.set("amInPhase", 1.0f);
    ap.set("character", 9.0f);
    ap.set("clipType", 6.0f);
    ap.set("echoAge", 0.2333f);
    ap.set("echoFeedback", 0.6428f);
    ap.set("echoMix", 0.3471f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.1912f);
    ap.set("echoType", 2.0f);
    ap.set("lofiBits", 3.0f);
    ap.set("lofiRate", 3.0f);
    ap.set("masterGain", -3.0f);
    ap.set("noise_amDepth", 0.7684f);
    ap.set("noise_amRate", 13.8907f);
    ap.set("noise_amShape", 6.0f);
    ap.set("noise_attack", 0.0006f);
    ap.set("noise_colour", 0.2071f);
    ap.set("noise_decay", 0.0553f);
    ap.set("noise_keyboard", 0.3637f);
    ap.set("noise_offLevel", 0.3182f);
    ap.set("noise_release", 0.0167f);
    ap.set("noise_string", 0.8726f);
    ap.set("noise_stringDamp", 0.2788f);
    ap.set("noise_stringDecay", 10.0f);
    ap.set("noise_stringPoint", 0.7092f);
    ap.set("noise_sustain", 0.0206f);
    ap.set("noise_swell", 0.0033f);
    ap.set("noise_vel", 0.5471f);
    ap.set("noise_volume", 1.0f);
    ap.set("reverbDamp", 0.1917f);
    ap.set("reverbDecay", 3.3574f);
    ap.set("reverbMix", 0.2288f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0264f);
    ap.set("stretch", 9.7806f);
    ap.set("track", 2.4f);
    ap.set("wobble", 0.1948f);
    return true;
  }

  if (name == "Sparkle Pad") {
    ap.neutralBase();

    // Two instruments split across the series: the bottom three partials are
    // a slow dark pad and the rest a fast sparkle, with delays running the
    // other way so the sparkle rings first.

    ap.allOsc(params::pmShapeSuffix, [](int) { return 7.0; });
    ap.oscTable(params::pmRateSuffix,
                {2.6129f, 2.7394f, 3.6694f, 4.9383f, 3.167f, 3.3239f, 3.4886f,
                 3.6614f, 3.8428f, 4.0331f, 4.2329f, 4.4426f, 4.6627f, 4.8936f,
                 5.1361f, 5.3904f, 5.6576f, 5.9379f, 6.232f, 6.5406f, 6.8647f,
                 7.2048f, 7.5616f, 7.9363f, 8.3293f, 8.742f, 9.1752f, 9.6297f,
                 10.1066f, 10.6074f, 11.1326f, 11.6792f});
    ap.oscTable(params::pmDepthSuffix,
                {0.0032f, 4.9792f, 6.5464f, 9.6572f, 0.6086f, 0.8466f, 1.1338f,
                 1.4804f, 1.8986f, 2.4031f, 3.012f, 3.7466f, 4.6331f, 5.7027f,
                 6.9932f, 8.5505f, 10.4296f, 12.6969f, 15.4325f, 18.7337f,
                 22.7167f, 27.5227f, 33.3218f, 40.3189f, 48.7621f, 58.9506f,
                 71.2437f, 86.0761f, 103.9722f, 125.5704f, 151.6252f,
                 183.0681f});
    ap.oscTable(params::driftSuffix,
                {0.017f, 0.2818f, 0.9809f, 1.2742f, 0.3117f, 0.3907f, 0.4717f,
                 0.5548f, 0.6401f, 0.7275f, 0.8171f, 0.9091f, 1.0034f, 1.1001f,
                 1.1993f, 1.3011f, 1.4054f, 1.5125f, 1.6223f, 1.7349f, 1.8503f,
                 1.9688f, 2.0903f, 2.2149f, 2.3427f, 2.4737f, 2.6082f, 2.746f,
                 2.8874f, 3.0325f, 3.1812f, 3.3335f});
    ap.oscTable(params::strikeSuffix,
                {0.184f, 0.1799f, 0.1799f, 0.1799f, 0.1799f, 0.1799f, 0.1799f,
                 0.1799f, 0.1799f, 0.1799f, 0.1799f, 0.1799f, 0.1799f, 0.1799f,
                 0.1799f, 0.1799f, 0.1799f, 0.1799f, 0.1799f, 0.1799f, 0.1799f,
                 0.1799f, 0.1799f, 0.1799f, 0.1799f, 0.1799f, 0.1799f, 0.1799f,
                 0.1799f, 0.1799f, 0.1799f, 0.1799f});
    ap.oscTable(params::attackSuffix,
                {0.2223f, 0.5027f, 0.707f, 0.0034f, 0.0014f, 0.001f, 0.0008f,
                 0.0008f, 0.0007f, 0.0006f, 0.0005f, 0.0004f, 0.0003f, 0.0003f,
                 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f, 0.0002f,
                 0.0002f, 0.0002f, 0.0002f, 0.0002f});
    ap.oscTable(params::decaySuffix,
                {1.6682f, 1.6788f, 1.6869f, 2.9251f, 1.7034f, 1.9344f, 2.1962f,
                 2.4941f, 2.2728f, 2.0715f, 1.8877f, 1.7206f, 1.5679f, 1.4289f,
                 1.302f, 1.1868f, 1.0815f, 0.9856f, 0.8982f, 0.8185f, 0.746f,
                 0.6798f, 0.6196f, 0.5646f, 0.5146f, 0.4689f, 0.4274f, 0.3895f,
                 0.3549f, 0.3235f, 0.2948f, 0.2687f});
    ap.oscTable(params::releaseSuffix,
                {1.0673f, 0.7518f, 0.6168f, 0.4581f, 0.3597f, 0.3584f, 0.3651f,
                 0.3792f, 0.3617f, 0.3808f, 0.3588f, 0.3662f, 0.3628f, 0.3582f,
                 0.3707f, 0.3521f, 0.3537f, 0.3607f, 0.3401f, 0.3436f, 0.3431f,
                 0.333f, 0.3388f, 0.3315f, 0.3332f, 0.3282f, 0.3235f, 0.3323f,
                 0.3223f, 0.3265f, 0.317f, 0.168f});
    ap.oscTable(params::amRateSuffix,
                {3.4933f, 1.8404f, 2.0027f, 3.7466f, 3.8358f, 3.9271f, 4.0206f,
                 4.1164f, 4.2144f, 4.3147f, 4.4175f, 4.5226f, 4.6304f, 4.7406f,
                 4.8535f, 4.969f, 5.0874f, 5.2085f, 5.3325f, 5.4595f, 5.5895f,
                 5.7226f, 5.8588f, 5.9983f, 6.1411f, 6.2874f, 6.4371f, 6.5904f,
                 6.7473f, 6.908f, 7.0724f, 7.2398f});
    ap.oscTable(params::amDepthSuffix,
                {0.3354f, 1.0f, 1.0f, 0.361f, 0.3696f, 0.3782f, 0.3868f,
                 0.3954f, 0.404f, 0.4126f, 0.4212f, 0.4298f, 0.4384f, 0.447f,
                 0.4556f, 0.4642f, 0.4728f, 0.4814f, 0.49f, 0.4986f, 0.5072f,
                 0.5158f, 0.5244f, 0.533f, 0.5416f, 0.5502f, 0.5588f, 0.5674f,
                 0.576f, 0.5846f, 0.5932f, 0.6017f});
  ap.oscTable(params::velSuffix,
              {-0.0009f, 0.5396f, 0.5373f, 0.489f,  0.6039f, 0.6057f, 0.6137f,
               0.5898f,  0.5996f, 0.6044f, 0.6062f, 0.607f,  0.606f,  0.6078f,
               0.6098f,  0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f,
               0.6139f,  0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f,
               0.6139f,  0.6139f, 0.6139f, 0.6139f});
    // Levels with the fundamental at 0 dB.
    ap.oscTable(params::volumeSuffix,
                {1.0f, 0.5189f, 0.289f, 0.7048f, 0.1465f, 0.0362f, 0.0064f,
                 0.6453f, 0.5716f, 0.5034f, 0.4414f, 0.3805f, 0.3302f, 0.2846f,
                 0.2418f, 0.0735f, 0.2237f, 0.2314f, 0.2413f, 0.2495f, 0.2601f,
                 0.2705f, 0.2788f, 0.2903f, 0.2996f, 0.3115f, 0.3232f, 0.3358f,
                 0.3461f, 0.3589f, 0.3724f, 0.3936f});
    ap.oscTable(params::panSuffix,
                {-0.0032f, -0.9537f, 0.9497f, -0.0017f, 0.4977f, 0.9964f, -1.0f,
                 -0.0014f, -0.5034f, -1.0f, 0.9971f, 0.9972f, -1.0f, -1.0f,
                 0.9976f, 0.9978f, -1.0f, -1.0f, 0.9981f, 0.9983f, -1.0f, -1.0f,
                 0.9987f, 0.9988f, -1.0f, -0.9964f, 0.9992f, 1.0f, -0.998f,
                 -0.9985f, 0.9997f, 0.9999f});
    ap.set("h01_aftertouch", -0.0047f);
    ap.set("h01_amShape", 6.0f);
    ap.set("h02_aftertouch", 0.1506f);
    ap.set("h02_delay", 0.0519f);
    ap.set("h03_aftertouch", 0.1494f);
    ap.set("h03_delay", 0.0518f);
    ap.set("h04_aftertouch", 0.2953f);
    ap.set("h04_amShape", 6.0f);
    ap.set("h04_delay", 0.0292f);
    ap.set("h04_sustain", 0.1031f);
    ap.set("h05_amShape", 6.0f);
    ap.set("h05_delay", 0.0323f);
    ap.set("h05_sustain", 0.0f);
    ap.set("h06_amShape", 6.0f);
    ap.set("h06_delay", 0.0302f);
    ap.set("h06_sustain", 0.0f);
    ap.set("h07_amShape", 6.0f);
    ap.set("h07_delay", 0.0281f);
    ap.set("h07_sustain", 0.0f);
    ap.set("h08_amShape", 6.0f);
    ap.set("h08_delay", 0.0262f);
    ap.set("h08_sustain", 0.0f);
    ap.set("h09_amShape", 6.0f);
    ap.set("h09_delay", 0.0244f);
    ap.set("h09_sustain", 0.0f);
    ap.set("h10_amShape", 6.0f);
    ap.set("h10_delay", 0.0227f);
    ap.set("h10_sustain", 0.0f);
    ap.set("h11_amShape", 6.0f);
    ap.set("h11_delay", 0.021f);
    ap.set("h11_sustain", 0.0f);
    ap.set("h12_amShape", 6.0f);
    ap.set("h12_delay", 0.0195f);
    ap.set("h12_sustain", 0.0f);
    ap.set("h13_amShape", 6.0f);
    ap.set("h13_delay", 0.018f);
    ap.set("h13_sustain", 0.0f);
    ap.set("h14_amShape", 6.0f);
    ap.set("h14_delay", 0.0166f);
    ap.set("h14_sustain", 0.0f);
    ap.set("h15_amShape", 6.0f);
    ap.set("h15_delay", 0.0153f);
    ap.set("h15_sustain", 0.0f);
    ap.set("h16_amShape", 6.0f);
    ap.set("h16_delay", 0.014f);
    ap.set("h16_sustain", 0.0f);
    ap.set("h17_amShape", 6.0f);
    ap.set("h17_delay", 0.0128f);
    ap.set("h17_sustain", 0.0f);
    ap.set("h18_amShape", 6.0f);
    ap.set("h18_delay", 0.0117f);
    ap.set("h18_sustain", 0.0f);
    ap.set("h19_amShape", 6.0f);
    ap.set("h19_delay", 0.0107f);
    ap.set("h19_sustain", 0.0f);
    ap.set("h20_amShape", 6.0f);
    ap.set("h20_delay", 0.0096f);
    ap.set("h20_sustain", 0.0f);
    ap.set("h21_amShape", 6.0f);
    ap.set("h21_delay", 0.0087f);
    ap.set("h21_sustain", 0.0f);
    ap.set("h22_amShape", 6.0f);
    ap.set("h22_delay", 0.0078f);
    ap.set("h22_sustain", 0.0f);
    ap.set("h23_amShape", 6.0f);
    ap.set("h23_delay", 0.0069f);
    ap.set("h23_sustain", 0.0f);
    ap.set("h24_amShape", 6.0f);
    ap.set("h24_delay", 0.0061f);
    ap.set("h24_sustain", 0.0f);
    ap.set("h25_amShape", 6.0f);
    ap.set("h25_delay", 0.0053f);
    ap.set("h25_sustain", 0.0f);
    ap.set("h26_amShape", 6.0f);
    ap.set("h26_delay", 0.0046f);
    ap.set("h26_sustain", 0.0f);
    ap.set("h27_amShape", 6.0f);
    ap.set("h27_delay", 0.0039f);
    ap.set("h27_sustain", 0.0f);
    ap.set("h28_amShape", 6.0f);
    ap.set("h28_delay", 0.0032f);
    ap.set("h28_sustain", 0.0f);
    ap.set("h29_amShape", 6.0f);
    ap.set("h29_delay", 0.0026f);
    ap.set("h29_sustain", 0.0f);
    ap.set("h30_amShape", 6.0f);
    ap.set("h30_delay", 0.002f);
    ap.set("h30_sustain", 0.0f);
    ap.set("h31_amShape", 6.0f);
    ap.set("h31_delay", 0.0015f);
    ap.set("h31_sustain", 0.0f);
    ap.set("h32_amShape", 6.0f);
    ap.set("h32_delay", 0.0009f);
    ap.set("h32_sustain", 0.0f);
    ap.set("clipType", 2.0f); // Asymmetric
    ap.set("echoAge", 0.5285f);
    ap.set("echoFeedback", 0.9475f);
    ap.set("echoMix", 0.2298f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.213f);
    ap.set("lofiBits", 3.0f);
    ap.set("masterGain", -10.0f);
    ap.set("noise_aftertouch", 0.7961f);
    ap.set("noise_amDepth", 0.5977f);
    ap.set("noise_amRate", 4.6261f);
    ap.set("noise_amShape", 6.0f);
    ap.set("noise_attack", 0.0005f);
    ap.set("noise_colour", 0.0894f);
    ap.set("noise_decay", 0.0334f);
    ap.set("noise_delay", 0.0001f);
    ap.set("noise_release", 0.0313f);
    ap.set("noise_strike", 0.1113f);
    ap.set("noise_sustain", 0.0162f);
    ap.set("noise_vel", 0.579f);
    ap.set("noise_volume", 0.6927f);
    ap.set("reverbDamp", 0.0466f);
    ap.set("reverbDecay", 3.9637f);
    ap.set("reverbMix", 0.2485f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0812f);
    ap.set("stretch", 81.3562f);
    ap.set("track", 0.7f);
    ap.character(Character::Opamp);
    ap.set("wobble", 0.1346f);
    return true;
  }
  if (name == "Stepped") {
    ap.neutralBase();

    // A slow pad in constant motion: partials trill on squares set to
    // fifths and octaves, two slide down a fifth, the top three take their
    // level from sample and hold.

    ap.oscTable(params::driftSuffix,
                {0.1189f, 1.4916f, 1.4916f, 1.4916f, 1.4916f, 1.4916f, 1.4916f,
                 1.4916f, 1.4916f, 1.4916f, 1.4916f, 1.4916f, 1.4916f, 1.4916f,
                 1.4916f, 1.4916f, 1.4916f, 1.4916f, 1.4916f, 1.4916f, 1.4916f,
                 1.4916f, 1.4916f, 1.4916f, 1.4916f, 1.4916f, 1.4916f, 1.4916f,
                 1.4916f, 1.4916f, 1.4916f, 1.4916f});
    ap.set("h01_attack", 0.2625f);
    ap.set("h01_pan", 0.0034f);
    ap.set("h01_vel", -0.0004f);
    ap.set("h01_volume", 0.6595f);
    ap.set("h02_amDepth", 1.0f);
    ap.set("h02_amRate", 0.2552f);
    ap.set("h02_attack", 0.7752f);
    ap.set("h02_pan", -0.001f);
    ap.set("h02_pmDepth", 700.2922f);
    ap.set("h02_pmRate", 0.5538f);
    ap.set("h02_pmShape", 5.0f);
    ap.set("h02_vel", 0.534f);
    ap.set("h02_volume", 0.1407f);
    ap.set("h03_amDepth", 1.0f);
    ap.set("h03_amRate", 0.2087f);
    ap.set("h03_attack", 0.6925f);
    ap.set("h03_pan", -1.0f);
    ap.set("h03_pmDepth", 1200.0f);
    ap.set("h03_pmRate", 0.5859f);
    ap.set("h03_pmShape", 5.0f);
    ap.set("h03_vel", 0.5878f);
    ap.set("h03_volume", 0.0972f);
    ap.set("h04_amDepth", 1.0f);
    ap.set("h04_amRate", 0.0749f);
    ap.set("h04_attack", 0.8832f);
    ap.set("h04_pan", 1.0f);
    ap.set("h04_pmDepth", 1200.0f);
    ap.set("h04_pmRate", 1.109f);
    ap.set("h04_pmShape", 5.0f);
    ap.set("h04_vel", 0.5868f);
    ap.set("h04_volume", 0.0976f);
    ap.set("h05_tune", 0.0f);
    ap.set("h06_amDepth", 1.0f);
    ap.set("h06_amRate", 0.4777f);
    ap.set("h06_attack", 0.6077f);
    ap.set("h06_pan", 1.0f);
    ap.set("h06_pmDepth", 1200.0f);
    ap.set("h06_pmRate", 1.8755f);
    ap.set("h06_pmShape", 4.0f);
    ap.set("h06_vel", 0.6139f);
    ap.set("h06_volume", 0.0763f);
    ap.set("h07_pan", 0.0034f);
    ap.set("h07_pmRate", 0.5031f);
    ap.set("h07_volume", 0.0001f);
    ap.set("h08_amDepth", 1.0f);
    ap.set("h08_attack", 0.8008f);
    ap.set("h08_pan", -1.0f);
    ap.set("h08_pmDepth", 700.2922f);
    ap.set("h08_pmRate", 0.6141f);
    ap.set("h08_pmShape", 4.0f);
    ap.set("h08_vel", 0.6139f);
    ap.set("h08_volume", 0.0765f);
    ap.set("h09_attack", 0.0186f);
    ap.set("h09_pan", 0.0034f);
    ap.set("h09_pmRate", 0.5031f);
    ap.set("h10_pan", 0.0034f);
    ap.set("h10_pmRate", 0.5031f);
    ap.set("h11_pan", 0.0034f);
    ap.set("h11_pmRate", 0.5031f);
    ap.set("h12_amDepth", 1.0f);
    ap.set("h12_amRate", 0.7582f);
    ap.set("h12_amShape", 4.0f);
    ap.set("h12_attack", 0.5952f);
    ap.set("h12_pan", 0.0034f);
    ap.set("h12_pmDepth", 1200.0f);
    ap.set("h12_pmRate", 0.6991f);
    ap.set("h12_pmShape", 5.0f);
    ap.set("h12_vel", 0.6041f);
    ap.set("h12_volume", 0.0471f);
    ap.set("h13_pan", 0.0034f);
    ap.set("h13_pmRate", 0.5031f);
    ap.set("h14_pan", 0.0034f);
    ap.set("h14_pmRate", 0.5031f);
    ap.set("h15_pan", 0.0034f);
    ap.set("h15_pmRate", 0.5031f);
    ap.set("h16_amDepth", 1.0f);
    ap.set("h16_amRate", 14.3157f);
    ap.set("h16_amShape", 4.0f);
    ap.set("h16_attack", 4.3908f);
    ap.set("h16_decay", 5.5907f);
    ap.set("h16_pan", -1.0f);
    ap.set("h16_pmRate", 0.5031f);
    ap.set("h16_sustain", 0.0f);
    ap.set("h16_vel", 0.5006f);
    ap.set("h16_volume", 0.1972f);
    ap.set("h17_pan", 0.0034f);
    ap.set("h17_pmRate", 0.5031f);
    ap.set("h18_pan", 0.0034f);
    ap.set("h18_pmRate", 0.5031f);
    ap.set("h19_pan", 0.0034f);
    ap.set("h19_pmRate", 0.5031f);
    ap.set("h20_pan", 0.0034f);
    ap.set("h20_pmRate", 0.5031f);
    ap.set("h21_pan", 0.0034f);
    ap.set("h21_pmRate", 0.5031f);
    ap.set("h22_pan", 0.0034f);
    ap.set("h22_pmRate", 0.5031f);
    ap.set("h23_pan", 0.0034f);
    ap.set("h23_pmRate", 0.5031f);
    ap.set("h24_amDepth", 1.0f);
    ap.set("h24_amRate", 1.2322f);
    ap.set("h24_amShape", 4.0f);
    ap.set("h24_attack", 0.3714f);
    ap.set("h24_pan", -0.0046f);
    ap.set("h24_pmDepth", 1200.0f);
    ap.set("h24_pmRate", 0.9425f);
    ap.set("h24_pmShape", 4.0f);
    ap.set("h24_vel", 0.6034f);
    ap.set("h24_volume", 0.0472f);
    ap.set("h25_pan", 0.0034f);
    ap.set("h25_pmRate", 0.5031f);
    ap.set("h26_pan", 0.0034f);
    ap.set("h26_pmRate", 0.5031f);
    ap.set("h27_pan", 0.0034f);
    ap.set("h27_pmRate", 0.5031f);
    ap.set("h28_pan", 0.0034f);
    ap.set("h28_pmRate", 0.5031f);
    ap.set("h29_pan", 0.0034f);
    ap.set("h29_pmRate", 0.5031f);
    ap.set("h30_amDepth", 1.0f);
    ap.set("h30_amShape", 5.0f);
    ap.set("h30_attack", 5.0f);
    ap.set("h30_decay", 8.8957f);
    ap.set("h30_pan", -1.0f);
    ap.set("h30_pmDepth", 700.2922f);
    ap.set("h30_pmRate", 0.5031f);
    ap.set("h30_pmShape", 3.0f);
    ap.set("h30_sustain", 0.2021f);
    ap.set("h30_tune", 0.1866f);
    ap.set("h30_volume", 0.0767f);
    ap.set("h31_amDepth", 1.0f);
    ap.set("h31_amShape", 5.0f);
    ap.set("h31_attack", 5.0f);
    ap.set("h31_decay", 8.9916f);
    ap.set("h31_pan", 1.0f);
    ap.set("h31_pmDepth", 700.2922f);
    ap.set("h31_pmRate", 0.5031f);
    ap.set("h31_pmShape", 3.0f);
    ap.set("h31_sustain", 0.2022f);
    ap.set("h31_tune", 0.0492f);
    ap.set("h31_volume", 0.0768f);
    ap.set("h32_amDepth", 1.0f);
    ap.set("h32_amRate", 22.1272f);
    ap.set("h32_amShape", 5.0f);
    ap.set("h32_attack", 1.8875f);
    ap.set("h32_decay", 3.7216f);
    ap.set("h32_delay", 0.1151f);
    ap.set("h32_pan", 1.0f);
    ap.set("h32_pmDepth", 0.3157f);
    ap.set("h32_pmRate", 0.6561f);
    ap.set("h32_sustain", 0.0f);
    ap.set("h32_volume", 0.5076f);
    ap.set("echoAge", 0.6984f);
    ap.set("echoFeedback", 0.5293f);
    ap.set("echoMix", 0.3064f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.236f);
    ap.set("masterGain", -6.0f);
    ap.set("noise_amDepth", 1.0f);
    ap.set("noise_amRate", 0.2139f);
    ap.set("noise_colour", 0.0172f);
    ap.set("noise_volume", 0.0723f);
    ap.set("reverbDamp", 0.1766f);
    ap.set("reverbDecay", 1.4466f);
    ap.set("reverbMix", 0.1912f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0235f);
    ap.set("stretch", 0.4895f);
    ap.set("track", 2.0f);
    ap.character(Character::Bulb);
    ap.set("wobble", 0.1661f);
    return true;
  }
  if (name == "Struck Bell") {
    ap.neutralBase();

    ap.allOsc(params::volumeSuffix,
              [](int n) { return 0.9 / std::pow((double)n, 0.8); });
    ap.allOsc(params::attackSuffix, [](int) { return 0.001; });
    ap.allOsc(params::sustainSuffix, [](int) { return 0.0; });
    // Higher partials die away first, which is what makes a struck body sound
    // struck.
    ap.allOsc(params::decaySuffix,
              [](int n) { return 6.0 / (1.0 + 0.35 * (n - 1)); });
    ap.allOsc(params::releaseSuffix,
              [](int n) { return 6.0 / (1.0 + 0.35 * (n - 1)); });
    // Strike it harder and the upper partials arrive, the way a real bar or
    // string brightens with force.
  ap.oscTable(params::velSuffix,
              {0.3587f, 0.3734f, 0.3886f, 0.4044f, 0.4208f, 0.4379f, 0.4556f,
               0.4741f, 0.4934f, 0.5136f, 0.5348f, 0.557f,  0.5805f, 0.6053f,
               0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f,
               0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f, 0.6139f,
               0.6139f, 0.6139f, 0.6139f, 0.6139f});

    // Op-amp hardens the top of the series as the pitch climbs.
    ap.character(Character::Opamp);

    // A small, quick room.
    ap.reverb(0.22f, 1.8f, 0.5f);
    ap.set("clipType", 1.0f); // Hard
    return true;
  }
  if (name == "StyloPoly") {
    ap.neutralBase();

    // Voice 3 of a Dubreq Stylophone S-1 with vibrato on, made polyphonic.
    // Each partial's level wanders a little on its own.

    ap.allOsc(params::pmRateSuffix, [](int) { return 6.002; });
    ap.allOsc(params::pmDepthSuffix, [](int) { return 30.1444; });
    ap.allOsc(params::driftSuffix, [](int) { return 2.1512; });
    ap.allOsc(params::attackSuffix, [](int) { return 0.0002; });
    ap.oscTable(params::decaySuffix,
                {0.0027f, 0.0026f, 0.0025f, 0.0024f, 0.0023f, 0.0022f, 0.0021f,
                 0.002f, 0.0019f, 0.0019f, 0.0018f, 0.0017f, 0.0017f, 0.0016f,
                 0.0015f, 0.0015f, 0.0014f, 0.0013f, 0.0013f, 0.0012f, 0.0012f,
                 0.0011f, 0.0011f, 0.0011f, 0.001f, 0.001f, 0.001f, 0.001f,
                 0.001f, 0.001f, 0.001f, 0.001f});
    ap.allOsc(params::sustainSuffix, [](int) { return 0.7991; });
    ap.allOsc(params::swellSuffix, [](int) { return 0.0011; });
    ap.allOsc(params::offLevelSuffix, [](int) { return 1.0; });
    ap.allOsc(params::releaseSuffix, [](int) { return 0.0249; });
    ap.allOsc(params::amShapeSuffix, [](int) { return 6.0; });
    ap.oscTable(params::amRateSuffix,
                {1.7667f, 1.5616f, 1.8157f, 1.3786f, 2.7784f, 1.8007f, 6.2394f,
                 1.2782f, 1.3791f, 1.679f, 1.4983f, 1.3381f, 1.4857f, 1.4298f,
                 1.6941f, 1.4838f, 1.6384f, 1.4848f, 1.6887f, 1.7927f, 1.5606f,
                 1.4428f, 1.724f, 1.6796f, 1.4274f, 1.6022f, 1.6394f, 1.6795f,
                 1.4798f, 1.8367f, 1.9196f, 1.8068f});
    ap.allOsc(params::amDepthSuffix, [](int) { return 0.1238; });
    ap.oscTable(params::volumeSuffix,
                {0.1983f, 0.9375f, 0.2666f, 0.229f, 0.2245f, 0.3247f, 0.3589f,
                 0.3902f, 0.4767f, 0.7254f, 0.4595f, 0.1583f, 0.1028f, 0.0581f,
                 0.0443f, 0.1287f, 0.0653f, 0.0906f, 0.0541f, 0.1366f, 0.1482f,
                 0.0762f, 0.0833f, 0.0991f, 0.0809f, 0.0906f, 0.1218f, 0.1214f,
                 0.0997f, 0.1145f, 0.1916f, 0.4775f});
    ap.set("clipType", 1.0f); // Hard
    ap.set("echoAge", 0.728f);
    ap.set("echoFeedback", 0.1156f);
    ap.set("echoMix", 0.1424f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.0632f);
    ap.set("masterGain", -10.0f);
    ap.set("noise_amShape", 6.0f);
    ap.set("noise_attack", 0.0002f);
    ap.set("noise_colour", 0.1722f);
    ap.set("noise_decay", 0.0039f);
    ap.set("noise_offLevel", 1.0f);
    ap.set("noise_release", 0.0081f);
    ap.set("noise_sustain", 0.0288f);
    ap.set("noise_swell", 0.0009f);
    ap.set("noise_volume", 0.5019f);
    ap.set("reverbDamp", 0.5339f);
    ap.set("reverbDecay", 0.2018f);
    ap.set("reverbMix", 0.1421f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0063f);
    ap.set("stretch", 0.2714f);
    ap.set("track", 0.4f);
    ap.character(Character::Opamp);
    ap.set("wobble", 0.0408f);
    // One shared vibrato, as a single oscillator would have.
    ap.set("pmInPhase", 1.0f);
    return true;
  }
  if (name == "SyncMod") {
    ap.neutralBase();

    ap.allOsc(params::pmShapeSuffix, [](int) { return 7.0; });
    ap.oscTable(params::pmRateSuffix,
                {0.1268f, 0.1379f, 0.1503f, 0.1638f, 0.1785f, 0.1945f, 0.2119f,
                 0.231f, 0.2517f, 0.2743f, 0.2989f, 0.3257f, 0.355f, 0.3868f,
                 0.4215f, 0.4594f, 0.5006f, 0.5455f, 0.5945f, 0.6479f, 0.706f,
                 0.7694f, 0.8385f, 0.9137f, 0.9957f, 1.0851f, 1.1825f, 1.2886f,
                 1.4043f, 1.5304f, 1.6677f, 1.8167f});
    ap.allOsc(params::pmDepthSuffix, [](int) { return 1200.0; });
    ap.oscTable(params::driftSuffix,
                {25.0f, 24.9625f, 24.9625f, 24.9625f, 24.9625f, 24.9625f,
                 24.9625f, 24.9625f, 24.9625f, 24.9625f, 24.9625f, 24.9625f,
                 24.9625f, 24.9625f, 24.9625f, 24.9625f, 24.9625f, 24.9625f,
                 24.9625f, 24.9625f, 24.9625f, 24.9625f, 24.9625f, 24.9625f,
                 24.9625f, 24.9625f, 24.9625f, 24.9625f, 24.9625f, 24.9625f,
                 24.9625f, 24.9625f});
    ap.allOsc(params::strikeSuffix, [](int) { return 0.6279; });
    ap.allOsc(params::attackSuffix, [](int) { return 0.0002; });
    ap.oscTable(params::decaySuffix,
                {5.8775f, 5.5463f, 5.2264f, 4.9248f, 4.6407f, 4.3729f, 4.1205f,
                 3.8827f, 3.6587f, 3.4476f, 3.2487f, 3.0612f, 2.8846f, 2.7182f,
                 2.5613f, 2.4136f, 2.2742f, 2.143f, 2.0194f, 1.9029f, 1.7931f,
                 1.6896f, 1.5921f, 1.5003f, 1.4137f, 1.3321f, 1.2552f, 1.1828f,
                 1.1146f, 1.0503f, 0.9897f, 0.9329f});
    ap.allOsc(params::sustainSuffix, [](int) { return 0.0; });
    ap.allOsc(params::offLevelSuffix, [](int) { return 0.4081; });
    ap.allOsc(params::releaseSuffix, [](int) { return 0.0071; });
    ap.oscTable(params::velSuffix,
                {0.3014f, 0.3326f, 0.3648f, 0.3971f, 0.4293f, 0.4615f, 0.4937f,
                 0.526f, 0.5582f, 0.5904f, 0.6227f, 0.6549f, 0.6871f, 0.7193f,
                 0.7516f, 0.7838f, 0.816f, 0.8482f, 0.8805f, 0.9127f, 0.9449f,
                 0.9771f, 0.9912f, 0.9912f, 0.9912f, 0.9912f, 0.9912f, 0.9912f,
                 0.9912f, 0.9912f, 0.9912f, 0.9912f});
    ap.oscTable(params::atSuffix,
                {1.0f, 0.6619f, 1.0f, 0.657f, 0.3336f, 0.0008f, 0.0008f,
                 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f,
                 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f,
                 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f, 0.0008f,
                 0.0008f, 0.0008f, 0.0008f, 0.0008f});
    ap.oscTable(params::volumeSuffix,
                {0.2727f, 0.1962f, 0.1412f, 0.1016f, 0.0731f, 0.0526f, 0.0379f,
                 0.0272f, 0.0196f, 0.0141f, 0.0101f, 0.0073f, 0.0053f, 0.0038f,
                 0.0027f, 0.002f, 0.0014f, 0.001f, 0.0007f, 0.0005f, 0.0004f,
                 0.0003f, 0.0002f, 0.0001f, 0.0001f, 0.0001f, 0.0001f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f});
    ap.set("h01_sync", 1.0f);
    ap.set("h02_pan", -1.0f);
    ap.set("h02_sync", 1.0f);
    ap.set("h03_sync", 1.0f);
    ap.set("h04_pan", 1.0f);
    ap.set("h04_sync", 1.0f);
    ap.set("h05_pan", 1.0f);
    ap.set("h05_sync", 1.0f);
    ap.set("h06_pan", -1.0f);
    ap.set("h06_sync", 1.0f);
    ap.set("h07_pan", 1.0f);
    ap.set("h07_sync", 1.0f);
    ap.set("h08_pan", 1.0f);
    ap.set("h08_sync", 1.0f);
    ap.set("h09_pan", -1.0f);
    ap.set("h09_sync", 1.0f);
    ap.set("h10_pan", -1.0f);
    ap.set("h10_sync", 1.0f);
    ap.set("h11_pan", 1.0f);
    ap.set("h11_sync", 1.0f);
    ap.set("h12_pan", 1.0f);
    ap.set("h12_sync", 1.0f);
    ap.set("h13_pan", -1.0f);
    ap.set("h13_sync", 1.0f);
    ap.set("h14_pan", -1.0f);
    ap.set("h14_sync", 1.0f);
    ap.set("h15_pan", 1.0f);
    ap.set("h15_sync", 1.0f);
    ap.set("h16_pan", 1.0f);
    ap.set("h16_sync", 1.0f);
    ap.set("h17_pan", -1.0f);
    ap.set("h17_sync", 1.0f);
    ap.set("h18_pan", -1.0f);
    ap.set("h18_sync", 1.0f);
    ap.set("h19_pan", 1.0f);
    ap.set("h19_sync", 1.0f);
    ap.set("h20_pan", 1.0f);
    ap.set("h20_sync", 1.0f);
    ap.set("h21_pan", -1.0f);
    ap.set("h21_sync", 1.0f);
    ap.set("h22_pan", -1.0f);
    ap.set("h22_sync", 1.0f);
    ap.set("h23_pan", 1.0f);
    ap.set("h23_sync", 1.0f);
    ap.set("h24_pan", 1.0f);
    ap.set("h24_sync", 1.0f);
    ap.set("h25_pan", -1.0f);
    ap.set("h25_sync", 1.0f);
    ap.set("h26_pan", -1.0f);
    ap.set("h26_sync", 1.0f);
    ap.set("h27_pan", 1.0f);
    ap.set("h27_sync", 1.0f);
    ap.set("h28_pan", 1.0f);
    ap.set("h28_sync", 1.0f);
    ap.set("h29_pan", -1.0f);
    ap.set("h29_sync", 1.0f);
    ap.set("h30_pan", -1.0f);
    ap.set("h30_sync", 1.0f);
    ap.set("h31_pan", 1.0f);
    ap.set("h31_sync", 1.0f);
    ap.set("h32_pan", 1.0f);
    ap.set("h32_sync", 1.0f);
    ap.set("clipType", 8.0f);
    ap.set("echoAge", 0.4942f);
    ap.set("echoFeedback", 0.1151f);
    ap.set("echoMix", 0.2025f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.1057f);
    ap.set("masterGain", 0.0f);
    ap.set("reverbDamp", 0.1707f);
    ap.set("reverbDecay", 4.3137f);
    ap.set("reverbMix", 0.0302f);
    ap.set("reverbType", 2.0f);
    ap.set("stretch", 297.4283f);
    ap.set("track", 8.7f);
    ap.set("wobble", 0.1622f);
    return true;
  }

  if (name == "Synth Ensemble") {
    ap.neutralBase();

    // Strings and brass as an ensemble: a strike amount stretches the attack
    // as the touch softens, and a random tremolo deepens up the series.
    ap.oscTable(params::pmDepthSuffix,
                {3.0539f, 7.5661f, 10.6856f, 10.8007f, 10.9168f, 11.0337f,
                 11.1516f, 11.2704f, 11.3901f, 11.5107f, 11.6322f, 11.7547f,
                 11.8782f, 12.0026f, 12.128f, 12.2543f, 12.3816f, 12.5099f,
                 12.6392f, 12.7695f, 12.9009f, 13.0332f, 13.1666f, 13.3009f,
                 13.4364f, 13.5729f, 13.7105f, 13.8491f, 13.9887f, 14.1295f,
                 14.2714f, 14.4099f});
    ap.oscTable(params::driftSuffix,
                {1.0325f, 2.4834f, 3.2579f, 3.2727f, 3.2876f, 3.3026f, 3.3175f,
                 3.3325f, 3.3476f, 3.3627f, 3.3778f, 3.3929f, 3.4081f, 3.4233f,
                 3.4386f, 3.4539f, 3.4692f, 3.4846f, 3.5f, 3.5155f, 3.531f,
                 3.5465f, 3.5621f, 3.5777f, 3.5933f, 3.609f, 3.6247f, 3.6405f,
                 3.6563f, 3.6721f, 3.688f, 3.7034f});
    ap.oscTable(params::strikeSuffix,
                {0.8098f, 0.8081f, 0.8064f, 0.8047f, 0.803f, 0.8013f, 0.7997f,
                 0.798f, 0.7963f, 0.7946f, 0.7929f, 0.7913f, 0.7896f, 0.7879f,
                 0.7862f, 0.7845f, 0.7828f, 0.7812f, 0.7795f, 0.7778f, 0.7761f,
                 0.7744f, 0.7727f, 0.7711f, 0.7694f, 0.7677f, 0.766f, 0.7643f,
                 0.7627f, 0.761f, 0.7593f, 0.7577f});
    ap.oscTable(params::attackSuffix,
                {0.0221f, 0.0223f, 0.0221f, 0.0222f, 0.0221f, 0.022f, 0.0221f,
                 0.0219f, 0.0221f, 0.0217f, 0.0221f, 0.0216f, 0.0221f, 0.0214f,
                 0.0221f, 0.0213f, 0.0221f, 0.0212f, 0.0221f, 0.021f, 0.0221f,
                 0.0209f, 0.0221f, 0.0207f, 0.0221f, 0.0206f, 0.0221f, 0.0205f,
                 0.0221f, 0.0203f, 0.0221f, 0.0202f});
    ap.allOsc(params::decaySuffix, [](int) { return 2.5173; });
    ap.allOsc(params::releaseSuffix, [](int) { return 0.252; });
    ap.allOsc(params::amShapeSuffix, [](int) { return 6.0; });
    ap.oscTable(params::amRateSuffix,
                {1.6249f, 1.6249f, 1.1034f, 1.6249f, 1.3157f, 1.1034f, 0.9767f,
                 1.6249f, 1.435f, 1.3157f, 1.9557f, 1.1034f, 1.3692f, 0.9767f,
                 1.7434f, 1.6249f, 1.8058f, 1.435f, 2.2094f, 1.3157f, 2.3705f,
                 1.9557f, 1.9557f, 1.1034f, 1.3692f, 1.3692f, 2.4382f, 0.9767f,
                 0.9767f, 1.7434f, 1.7434f, 1.6249f});
    ap.oscTable(params::amDepthSuffix,
                {0.0555f, 0.0843f, 0.1141f, 0.1438f, 0.1736f, 0.2033f, 0.233f,
                 0.2628f, 0.2925f, 0.3223f, 0.352f, 0.3817f, 0.4115f, 0.4412f,
                 0.471f, 0.5007f, 0.5304f, 0.5602f, 0.5899f, 0.6196f, 0.6494f,
                 0.6791f, 0.7089f, 0.7386f, 0.7683f, 0.7981f, 0.8278f, 0.8576f,
                 0.8873f, 0.917f, 0.9468f, 0.9765f});
    ap.oscTable(params::velSuffix,
                {0.3393f, 0.5528f, 0.5705f, 0.5786f, 0.6078f, 0.5929f, 0.6285f,
                 0.5998f, 0.6659f, 0.6913f, 0.7079f, 0.6906f, 0.745f, 0.7702f,
                 0.7934f, 0.7633f, 0.8103f, 0.8292f, 0.8541f, 0.8726f, 0.8904f,
                 0.9093f, 0.9154f, 0.9322f, 0.9391f, 0.9485f, 0.9575f, 0.9716f,
                 0.976f, 0.9889f, 0.9994f, 0.9819f});
    ap.oscTable(params::atSuffix,
                {0.2469f, 0.293f, 0.2446f, 0.2736f, 0.2253f, 0.2543f, 0.2059f,
                 0.2349f, 0.1866f, 0.2156f, 0.1672f, 0.1962f, 0.1478f, 0.1768f,
                 0.1285f, 0.1575f, 0.1091f, 0.1381f, 0.0898f, 0.1188f, 0.0704f,
                 0.0994f, 0.0511f, 0.0801f, 0.0317f, 0.0607f, 0.0143f, 0.0529f,
                 0.0143f, 0.0529f, 0.0143f, 0.0529f});
    ap.set("h01_volume", 0.9945f);
    ap.set("h02_pan", 0.246f);
    ap.set("h02_sustain", 0.7132f);
    ap.set("h02_volume", 0.9681f);
    ap.set("h03_delay", 0.05f);
    ap.set("h03_pan", -0.5008f);
    ap.set("h03_pmRate", 3.2236f);
    ap.set("h03_sustain", 0.4396f);
    ap.set("h03_volume", 0.9197f);
    ap.set("h04_pan", 0.749f);
    ap.set("h04_sustain", 0.9032f);
    ap.set("h04_volume", 0.8532f);
    ap.set("h05_delay", 0.1004f);
    ap.set("h05_pan", -1.0f);
    ap.set("h05_pmRate", 2.6973f);
    ap.set("h05_sustain", 0.3751f);
    ap.set("h05_volume", 0.7729f);
    ap.set("h06_delay", 0.05f);
    ap.set("h06_pan", -1.0f);
    ap.set("h06_pmRate", 3.2236f);
    ap.set("h06_sustain", 0.8387f);
    ap.set("h06_volume", 0.6836f);
    ap.set("h07_delay", 0.1509f);
    ap.set("h07_pan", 1.0f);
    ap.set("h07_pmRate", 2.9626f);
    ap.set("h07_sustain", 0.3106f);
    ap.set("h07_volume", 0.5904f);
    ap.set("h08_pan", 1.0f);
    ap.set("h08_sustain", 0.7742f);
    ap.set("h08_volume", 0.498f);
    ap.set("h09_delay", 0.1999f);
    ap.set("h09_pan", -1.0f);
    ap.set("h09_pmRate", 2.0403f);
    ap.set("h09_sustain", 0.2461f);
    ap.set("h09_volume", 0.41f);
    ap.set("h10_delay", 0.1004f);
    ap.set("h10_pan", -1.0f);
    ap.set("h10_pmRate", 2.6973f);
    ap.set("h10_sustain", 0.7097f);
    ap.set("h10_volume", 0.3297f);
    ap.set("h11_delay", 0.2504f);
    ap.set("h11_pan", 1.0f);
    ap.set("h11_pmRate", 4.4038f);
    ap.set("h11_sustain", 0.1815f);
    ap.set("h11_volume", 0.2588f);
    ap.set("h12_delay", 0.05f);
    ap.set("h12_pan", 1.0f);
    ap.set("h12_pmRate", 3.2236f);
    ap.set("h12_sustain", 0.6452f);
    ap.set("h12_volume", 0.1984f);
    ap.set("h13_delay", 0.3f);
    ap.set("h13_pan", -1.0f);
    ap.set("h13_pmRate", 1.4318f);
    ap.set("h13_sustain", 0.117f);
    ap.set("h13_volume", 0.1485f);
    ap.set("h14_delay", 0.1509f);
    ap.set("h14_pan", -1.0f);
    ap.set("h14_pmRate", 2.9626f);
    ap.set("h14_sustain", 0.5806f);
    ap.set("h14_volume", 0.1086f);
    ap.set("h15_delay", 0.35f);
    ap.set("h15_pan", 1.0f);
    ap.set("h15_pmRate", 3.8436f);
    ap.set("h15_sustain", 0.0525f);
    ap.set("h15_volume", 0.0775f);
    ap.set("h16_pan", 1.0f);
    ap.set("h16_sustain", 0.5161f);
    ap.set("h16_volume", 0.054f);
    ap.set("h17_delay", 0.4f);
    ap.set("h17_pan", -1.0f);
    ap.set("h17_pmRate", 4.5083f);
    ap.set("h17_sustain", 0.0f);
    ap.set("h17_volume", 0.0368f);
    ap.set("h18_delay", 0.1999f);
    ap.set("h18_pan", -1.0f);
    ap.set("h18_pmRate", 2.0403f);
    ap.set("h18_sustain", 0.4516f);
    ap.set("h18_volume", 0.0244f);
    ap.set("h19_delay", 0.45f);
    ap.set("h19_pan", 1.0f);
    ap.set("h19_pmRate", 2.7099f);
    ap.set("h19_sustain", 0.0f);
    ap.set("h19_volume", 0.0159f);
    ap.set("h20_delay", 0.1004f);
    ap.set("h20_pan", 1.0f);
    ap.set("h20_pmRate", 2.6973f);
    ap.set("h20_sustain", 0.3871f);
    ap.set("h20_volume", 0.01f);
    ap.set("h21_delay", 0.5001f);
    ap.set("h21_pan", -1.0f);
    ap.set("h21_pmRate", 1.5076f);
    ap.set("h21_sustain", 0.0f);
    ap.set("h21_volume", 0.0062f);
    ap.set("h22_delay", 0.2504f);
    ap.set("h22_pan", -1.0f);
    ap.set("h22_pmRate", 4.4038f);
    ap.set("h22_sustain", 0.3226f);
    ap.set("h22_volume", 0.0037f);
    ap.set("h23_delay", 0.2504f);
    ap.set("h23_pan", 1.0f);
    ap.set("h23_pmRate", 4.4038f);
    ap.set("h23_sustain", 0.0f);
    ap.set("h23_volume", 0.0022f);
    ap.set("h24_delay", 0.05f);
    ap.set("h24_pan", 1.0f);
    ap.set("h24_pmRate", 3.2236f);
    ap.set("h24_sustain", 0.2581f);
    ap.set("h24_volume", 0.0013f);
    ap.set("h25_delay", 0.3f);
    ap.set("h25_pan", -1.0f);
    ap.set("h25_pmRate", 1.4318f);
    ap.set("h25_sustain", 0.0f);
    ap.set("h25_volume", 0.0007f);
    ap.set("h26_delay", 0.3f);
    ap.set("h26_pan", -1.0f);
    ap.set("h26_pmRate", 1.4318f);
    ap.set("h26_sustain", 0.1935f);
    ap.set("h26_volume", 0.0004f);
    ap.set("h27_delay", 0.55f);
    ap.set("h27_pan", 1.0f);
    ap.set("h27_pmRate", 4.4557f);
    ap.set("h27_sustain", 0.0f);
    ap.set("h27_volume", 0.0002f);
    ap.set("h28_delay", 0.1509f);
    ap.set("h28_pan", 1.0f);
    ap.set("h28_pmRate", 2.9626f);
    ap.set("h28_sustain", 0.129f);
    ap.set("h28_volume", 0.0001f);
    ap.set("h29_delay", 0.1509f);
    ap.set("h29_pan", -1.0f);
    ap.set("h29_pmRate", 2.9626f);
    ap.set("h29_sustain", 0.0f);
    ap.set("h29_volume", 0.0001f);
    ap.set("h30_delay", 0.35f);
    ap.set("h30_pan", -1.0f);
    ap.set("h30_pmRate", 3.8436f);
    ap.set("h30_sustain", 0.0645f);
    ap.set("h31_delay", 0.35f);
    ap.set("h31_pan", 1.0f);
    ap.set("h31_pmRate", 3.8436f);
    ap.set("h31_sustain", 0.0f);
    ap.set("h32_sustain", 0.001f);
    ap.character(Character::Valve);
    ap.set("echoAge", 0.6465f);
    ap.set("echoFeedback", 0.6923f);
    ap.set("echoMix", 0.248f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.1305f);
    ap.set("noise_aftertouch", 0.068f);
    ap.set("noise_amDepth", 0.8133f);
    ap.set("noise_amRate", 0.3334f);
    ap.set("noise_amShape", 6.0f);
    ap.set("noise_attack", 0.0152f);
    ap.set("noise_colour", 0.0945f);
    ap.set("noise_decay", 2.7863f);
    ap.set("noise_keyboard", 0.3806f);
    ap.set("noise_strike", 0.9973f);
    ap.set("noise_sustain", 0.4616f);
    ap.set("noise_vel", 0.4988f);
    ap.set("noise_volume", 0.1072f);
    ap.set("reverbDamp", 0.2763f);
    ap.set("reverbDecay", 2.9417f);
    ap.set("reverbMix", 0.33f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0228f);
    ap.set("stretch", 9.5576f);
    ap.set("track", 3.0f);
    ap.set("wobble", 0.1011f);
    return true;
  }
  if (name == "Tape Choir") {
    ap.neutralBase();

    // Vowel-ish: a formant hump in the low partials, breathing on every
    // channel.
    ap.allOsc(params::volumeSuffix, [](int n) {
      const double formant = std::exp(-0.5 * std::pow((n - 3.0) / 2.6, 2.0));
      return n <= 14 ? 0.25 + 0.75 * formant : 0.0;
    });

    ap.allOsc(params::attackSuffix, [](int) { return 0.35; });
    ap.allOsc(params::releaseSuffix, [](int) { return 0.9; });
    ap.allOsc(params::amDepthSuffix, [](int) { return 0.22; });
    ap.allOsc(params::amRateSuffix, [](int n) { return 0.4 + 0.09 * n; });
    ap.allOsc(params::driftSuffix, [](int) { return 14.0; });
    ap.allOsc(params::velSuffix, [](int) { return 0.4098; });

    // Voices thin out at the top of their range.
    ap.series(0.0f, 3.5f);

    // Valve adds an octave on every partial.
    ap.character(Character::Valve);

    ap.fanOut(0.85);

    // An old machine: dark, unsteady repeats a beat and a half behind.
    ap.echo(0.33f, 0.5f, 0.55f, 0.8f);
    ap.reverb(0.4f, 4.5f, 0.5f, ReverbType::Plate);
    ap.set("masterGain", -13.0f);
    return true;
  }
  if (name == "Tape Pluck") {
    ap.neutralBase();

    // A plucked string on VCO over a quiet pad, with one tremolo for the
    // whole keyboard, printed to the cassette.
    ap.set("h01_amDepth", 0.8468f);
    ap.set("h01_attack", 0.0026f);
    ap.set("h01_decay", 4.1222f);
    ap.set("h01_delay", 0.0031f);
    ap.set("h01_drift", 0.6889f);
    ap.set("h01_keyboard", -0.5765f);
    ap.set("h01_pan", -0.1023f);
    ap.set("h01_pmDepth", 0.9653f);
    ap.set("h01_release", 0.0341f);
    ap.set("h01_sustain", 0.0152f);
    ap.set("h01_vel", 0.3318f);
    ap.set("h01_volume", 1.0f);
    ap.set("h02_amDepth", 0.9355f);
    ap.set("h02_attack", 0.002f);
    ap.set("h02_decay", 2.1157f);
    ap.set("h02_delay", 0.0515f);
    ap.set("h02_drift", 1.7875f);
    ap.set("h02_keyboard", -0.3893f);
    ap.set("h02_pan", 0.226f);
    ap.set("h02_pmDepth", 7.6426f);
    ap.set("h02_release", 0.0526f);
    ap.set("h02_sustain", 0.0138f);
    ap.set("h02_vel", 0.4522f);
    ap.set("h02_volume", 0.2479f);
    ap.set("h03_amDepth", 0.8039f);
    ap.set("h03_amRate", 3.1049f);
    ap.set("h03_amShape", 6.0f);
    ap.set("h03_attack", 0.1807f);
    ap.set("h03_decay", 6.2016f);
    ap.set("h03_drift", 2.0327f);
    ap.set("h03_glide", 0.2585f);
    ap.set("h03_keyboard", -0.2062f);
    ap.set("h03_pan", -1.0f);
    ap.set("h03_pmDepth", 5.0087f);
    ap.set("h03_pmRate", 3.2085f);
    ap.set("h03_pmShape", 7.0f);
    ap.set("h03_sustain", 0.0218f);
    ap.set("h03_vel", 0.8494f);
    ap.set("h03_volume", 0.0112f);
    ap.set("h04_amDepth", 0.8007f);
    ap.set("h04_amRate", 3.6247f);
    ap.set("h04_amShape", 6.0f);
    ap.set("h04_attack", 0.1819f);
    ap.set("h04_decay", 6.1479f);
    ap.set("h04_drift", 1.9898f);
    ap.set("h04_glide", 0.2545f);
    ap.set("h04_keyboard", -0.1992f);
    ap.set("h04_pan", 1.0f);
    ap.set("h04_pmDepth", 4.9764f);
    ap.set("h04_pmRate", 3.3156f);
    ap.set("h04_pmShape", 7.0f);
    ap.set("h04_sustain", 0.0206f);
    ap.set("h04_vel", 0.8506f);
    ap.set("h04_volume", 0.0112f);
    ap.set("h05_pmDepth", 0.421f);
    ap.set("h06_amDepth", 0.8521f);
    ap.set("h06_amRate", 3.7634f);
    ap.set("h06_amShape", 6.0f);
    ap.set("h06_attack", 0.223f);
    ap.set("h06_decay", 7.1283f);
    ap.set("h06_drift", 3.6726f);
    ap.set("h06_glide", 0.3342f);
    ap.set("h06_keyboard", 0.2461f);
    ap.set("h06_pan", 1.0f);
    ap.set("h06_pmDepth", 8.9946f);
    ap.set("h06_pmRate", 3.9164f);
    ap.set("h06_pmShape", 7.0f);
    ap.set("h06_sustain", 0.0733f);
    ap.set("h06_vel", 0.9635f);
    ap.set("h06_volume", 0.0089f);
    ap.set("h08_amDepth", 0.8468f);
    ap.set("h08_amRate", 3.8708f);
    ap.set("h08_amShape", 6.0f);
    ap.set("h08_attack", 0.223f);
    ap.set("h08_decay", 7.1075f);
    ap.set("h08_drift", 3.6857f);
    ap.set("h08_glide", 0.3458f);
    ap.set("h08_keyboard", 0.2484f);
    ap.set("h08_pan", -1.0f);
    ap.set("h08_pmDepth", 8.973f);
    ap.set("h08_pmRate", 4.0094f);
    ap.set("h08_pmShape", 7.0f);
    ap.set("h08_sustain", 0.0684f);
    ap.set("h08_vel", 0.9573f);
    ap.set("h08_volume", 0.0089f);
    ap.set("h12_amDepth", 0.8987f);
    ap.set("h12_amRate", 4.8256f);
    ap.set("h12_amShape", 6.0f);
    ap.set("h12_attack", 0.3755f);
    ap.set("h12_decay", 5.1208f);
    ap.set("h12_drift", 5.6234f);
    ap.set("h12_glide", 0.3864f);
    ap.set("h12_keyboard", 0.3551f);
    ap.set("h12_pan", 1.0f);
    ap.set("h12_pmDepth", 13.7509f);
    ap.set("h12_pmRate", 4.5722f);
    ap.set("h12_pmShape", 7.0f);
    ap.set("h12_sustain", 0.0903f);
    ap.set("h12_vel", 1.0f);
    ap.set("h12_volume", 0.007f);
    ap.set("h16_amDepth", 0.8992f);
    ap.set("h16_amRate", 4.4977f);
    ap.set("h16_amShape", 6.0f);
    ap.set("h16_attack", 0.3744f);
    ap.set("h16_decay", 5.0912f);
    ap.set("h16_drift", 5.5872f);
    ap.set("h16_glide", 0.3889f);
    ap.set("h16_keyboard", 0.3527f);
    ap.set("h16_pan", -1.0f);
    ap.set("h16_pmDepth", 13.8519f);
    ap.set("h16_pmRate", 4.4662f);
    ap.set("h16_pmShape", 7.0f);
    ap.set("h16_sustain", 0.0874f);
    ap.set("h16_vel", 1.0f);
    ap.set("h16_volume", 0.0071f);
    ap.set("h24_amDepth", 0.948f);
    ap.set("h24_amRate", 6.0511f);
    ap.set("h24_amShape", 6.0f);
    ap.set("h24_attack", 0.6117f);
    ap.set("h24_decay", 6.1046f);
    ap.set("h24_drift", 6.1393f);
    ap.set("h24_glide", 0.4112f);
    ap.set("h24_keyboard", 0.498f);
    ap.set("h24_pan", -1.0f);
    ap.set("h24_pmDepth", 17.3143f);
    ap.set("h24_pmRate", 5.1291f);
    ap.set("h24_pmShape", 7.0f);
    ap.set("h24_sustain", 0.1519f);
    ap.set("h24_vel", 1.0f);
    ap.set("h24_volume", 0.006f);
    ap.set("h32_amDepth", 0.9515f);
    ap.set("h32_amRate", 5.9638f);
    ap.set("h32_amShape", 6.0f);
    ap.set("h32_attack", 0.6024f);
    ap.set("h32_decay", 6.163f);
    ap.set("h32_drift", 6.1882f);
    ap.set("h32_glide", 0.4099f);
    ap.set("h32_keyboard", 0.4992f);
    ap.set("h32_pan", 1.0f);
    ap.set("h32_pmDepth", 18.6527f);
    ap.set("h32_sustain", 0.1466f);
    ap.set("h32_vel", 1.0f);
    ap.set("h32_volume", 0.006f);
    ap.set("amInPhase", 1.0f);
    ap.set("character", 10.0f);
    ap.set("clipType", 7.0f); // Print
    ap.set("echoAge", 0.6038f);
    ap.set("echoFeedback", 0.8972f);
    ap.set("echoMix", 0.1695f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.1002f);
    ap.set("glideMode", 1.0f);
    ap.set("glideTrigger", 1.0f);
    ap.set("masterGain", -5.1f);
    ap.set("noise_amDepth", 0.6735f);
    ap.set("noise_attack", 0.0004f);
    ap.set("noise_colour", 0.3535f);
    ap.set("noise_decay", 0.0301f);
    ap.set("noise_keyboard", 0.5788f);
    ap.set("noise_offLevel", 0.189f);
    ap.set("noise_release", 0.0201f);
    ap.set("noise_strike", -0.514f);
    ap.set("noise_string", 0.3969f);
    ap.set("noise_stringDamp", 0.5726f);
    ap.set("noise_stringDecay", 10.0f);
    ap.set("noise_stringPoint", 0.6507f);
    ap.set("noise_sustain", 0.0f);
    ap.set("noise_swell", 0.0045f);
    ap.set("noise_vel", 1.0f);
    ap.set("noise_volume", 1.0f);
    ap.set("resonatorDamp", 0.2818f);
    ap.set("resonatorDecay", 0.3407f);
    ap.set("resonatorMix", 0.2013f);
    ap.set("resonatorMode", 2.0f);
    ap.set("reverbDamp", 0.2917f);
    ap.set("reverbDecay", 2.5292f);
    ap.set("reverbMix", 0.203f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0806f);
    ap.set("stretch", -0.3618f);
    ap.set("track", 8.0f);
    ap.set("wobble", 0.2197f);
    return true;
  }
  if (name == "Vibraphone") {
    ap.neutralBase();

    // A fast strike where the fundamental rings for seconds and the rest is
    // gone inside one.
    ap.oscTable(params::driftSuffix,
                {0.0183f, 0.0f, 0.0f, 0.0637f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0647f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f});
    ap.allOsc(params::attackSuffix, [](int) { return 0.002; });
    ap.oscTable(params::decaySuffix,
                {3.0f, 0.6f, 0.6f, 1.5f, 0.6f, 0.6f, 0.6f, 0.6f, 0.6f, 0.8f,
                 0.6f, 0.6f, 0.6f, 0.6f, 0.6f, 0.6f, 0.6f, 0.6f, 0.6f, 0.6f,
                 0.6f, 0.6f, 0.6f, 0.6f, 0.6f, 0.6f, 0.6f, 0.6f, 0.6f, 0.6f,
                 0.6f, 0.6f});
    ap.allOsc(params::sustainSuffix, [](int) { return 0.0; });
    ap.oscTable(params::releaseSuffix,
                {3.0f, 0.4f, 0.4f, 1.5f, 0.4f, 0.4f, 0.4f, 0.4f, 0.4f, 0.8f,
                 0.4f, 0.4f, 0.4f, 0.4f, 0.4f, 0.4f, 0.4f, 0.4f, 0.4f, 0.4f,
                 0.4f, 0.4f, 0.4f, 0.4f, 0.4f, 0.4f, 0.4f, 0.4f, 0.4f, 0.4f,
                 0.4f, 0.4f});
    ap.oscTable(params::amRateSuffix,
                {5.0f, 4.0f, 4.0f, 5.0f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f, 5.0f,
                 4.0f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f,
                 4.0f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f, 4.0f,
                 4.0f, 4.0f});
    ap.oscTable(params::amDepthSuffix,
                {0.6f, 0.0f, 0.0f, 0.6f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.6f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f});
  ap.oscTable(params::velSuffix,
              {0.4684f, 0.5f,    0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f,
               0.5f,    0.6139f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f,
               0.5f,    0.5f,    0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f,
               0.5f,    0.5f,    0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f});
    ap.oscTable(params::volumeSuffix,
                {1.0f, 0.0f, 0.0f, 0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.25f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f});
    ap.oscTable(params::panSuffix,
                {0.0f, 0.0f, 0.0f, 0.1598f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 -0.357f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, 0.0f});
    ap.set("masterGain", -6.0f);
    ap.set("track", 3.0f);
    ap.character(Character::Opamp);
    ap.set("echoOn", 1.0f);
    ap.set("echoMix", 0.1163f);
    ap.set("echoTime", 0.0873f);
    ap.set("echoFeedback", 0.0544f);
    ap.set("echoAge", 0.5274f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbMix", 0.1853f);
    ap.set("reverbDecay", 1.3049f);
    ap.set("reverbPreDelay", 0.0047f);
    ap.set("noise_colour", 0.1791f);
    ap.set("noise_attack", 0.0006f);
    ap.set("noise_decay", 0.0053f);
    ap.set("noise_sustain", 0.0f);
    ap.set("noise_amDepth", 0.711f);
    ap.set("noise_volume", 0.1882f);
    return true;
  }
  if (name == "Warmed Up") {
    ap.neutralBase();

    ap.allOsc(params::pmShapeSuffix, [](int) { return 8.0; });
    ap.oscTable(params::pmRateSuffix,
                {0.4036f, 13.387f, 13.387f, 13.387f, 13.387f, 13.387f, 13.387f,
                 13.387f, 13.387f, 13.387f, 13.387f, 13.387f, 13.387f, 13.387f,
                 13.387f, 13.387f, 13.387f, 13.387f, 13.387f, 13.387f, 13.387f,
                 13.387f, 13.387f, 13.387f, 13.387f, 13.387f, 13.387f, 13.387f,
                 13.387f, 13.387f, 13.387f, 13.387f});
    ap.oscTable(params::pmDepthSuffix,
                {99.8879f, 1189.2161f, 1189.2161f, 1189.2161f, 1189.2161f,
                 1189.2161f, 1189.2161f, 1189.2161f, 1189.2161f, 1189.2161f,
                 1189.2161f, 1189.2161f, 1189.2161f, 1189.2161f, 1189.2161f,
                 1189.2161f, 1189.2161f, 1189.2161f, 1189.2161f, 1189.2161f,
                 1189.2161f, 1189.2161f, 1189.2161f, 1189.2161f, 1189.2161f,
                 1189.2161f, 1189.2161f, 1189.2161f, 1189.2161f, 1189.2161f,
                 1189.2161f, 1189.2161f});
    ap.oscTable(params::driftSuffix,
                {0.0064f, 0.2138f, 0.4441f, 0.6922f, 0.9594f, 1.2472f, 1.5573f,
                 1.8913f, 2.2511f, 2.6387f, 3.0562f, 3.5059f, 3.9904f, 4.5122f,
                 5.0744f, 5.6799f, 6.3322f, 7.0349f, 7.7917f, 8.6071f, 9.4853f,
                 10.4314f, 11.4505f, 12.5483f, 13.7308f, 15.0047f, 16.3768f,
                 17.8549f, 19.4471f, 21.1623f, 23.0098f, 25.0f});
    ap.allOsc(params::strikeSuffix, [](int) { return 0.1514; });
    ap.oscTable(params::delaySuffix,
                {0.0001f, 0.002f, 0.0044f, 0.0074f, 0.0111f, 0.0155f, 0.0211f,
                 0.0278f, 0.0361f, 0.0463f, 0.0589f, 0.0743f, 0.0931f, 0.1163f,
                 0.1447f, 0.1797f, 0.2225f, 0.2751f, 0.3397f, 0.419f, 0.5164f,
                 0.6359f, 0.7826f, 0.9626f, 1.1837f, 1.455f, 1.7881f, 2.197f,
                 2.6989f, 3.3151f, 4.0715f, 5.0f});
    ap.allOsc(params::attackSuffix, [](int) { return 0.007; });
    ap.allOsc(params::decaySuffix, [](int) { return 6.274; });
    ap.allOsc(params::sustainSuffix, [](int) { return 0.0; });
    ap.oscTable(params::releaseSuffix,
                {0.13f, 0.127f, 0.124f, 0.1211f, 0.1182f, 0.1155f, 0.1127f,
                 0.1101f, 0.1075f, 0.105f, 0.1025f, 0.1001f, 0.0978f, 0.0955f,
                 0.0932f, 0.091f, 0.0889f, 0.0868f, 0.0848f, 0.0828f, 0.0808f,
                 0.0789f, 0.0771f, 0.0753f, 0.0735f, 0.0718f, 0.0701f, 0.0684f,
                 0.0668f, 0.0653f, 0.0637f, 0.0622f});
    ap.allOsc(params::amShapeSuffix, [](int) { return 6.0; });
    ap.oscTable(params::amRateSuffix,
                {1.239f, 1.3185f, 1.4054f, 1.4979f, 1.5966f, 1.7017f, 1.8138f,
                 1.9333f, 2.0606f, 2.1964f, 2.341f, 2.4952f, 2.6595f, 2.8347f,
                 3.0214f, 3.2204f, 3.4325f, 3.6586f, 3.8996f, 4.1564f, 4.4302f,
                 4.722f, 5.0329f, 5.3645f, 5.7177f, 6.0944f, 6.4958f, 6.9236f,
                 7.3796f, 7.8657f, 8.3837f, 8.9322f});
    ap.allOsc(params::amDepthSuffix, [](int) { return 0.5388; });
    ap.oscTable(params::velSuffix,
                {0.1467f, 0.2989f, 0.3292f, 0.3595f, 0.3898f, 0.4201f, 0.4504f,
                 0.4807f, 0.511f, 0.5413f, 0.5716f, 0.6019f, 0.6322f, 0.6625f,
                 0.6928f, 0.7231f, 0.7534f, 0.7837f, 0.814f, 0.8443f, 0.8746f,
                 0.905f, 0.9353f, 0.9656f, 0.9959f, 1.0f, 1.0f, 1.0f, 1.0f,
                 1.0f, 1.0f, 1.0f});
    ap.oscTable(params::volumeSuffix,
                {1.0f, 0.69f, 0.4761f, 0.3286f, 0.2267f, 0.1564f, 0.108f,
                 0.0745f, 0.0514f, 0.0355f, 0.0245f, 0.0169f, 0.0117f, 0.008f,
                 0.0055f, 0.0038f, 0.0026f, 0.0018f, 0.0013f, 0.0009f, 0.0006f,
                 0.0004f, 0.0003f, 0.0002f, 0.0001f, 0.0001f, 0.0001f, 0.0f,
                 0.0f, 0.0f, 0.0f, 0.0f});
    ap.set("h02_pan", -1.0f);
    ap.set("h03_pan", 1.0f);
    ap.set("h04_pan", -1.0f);
    ap.set("h05_pan", 1.0f);
    ap.set("h06_pan", -1.0f);
    ap.set("h07_pan", 1.0f);
    ap.set("h08_pan", -1.0f);
    ap.set("h09_pan", 1.0f);
    ap.set("h10_pan", -1.0f);
    ap.set("h11_pan", 1.0f);
    ap.set("h12_pan", -1.0f);
    ap.set("h13_pan", 1.0f);
    ap.set("h14_pan", -1.0f);
    ap.set("h15_pan", 1.0f);
    ap.set("h16_pan", -1.0f);
    ap.set("h17_pan", 1.0f);
    ap.set("h18_pan", -1.0f);
    ap.set("h19_pan", 1.0f);
    ap.set("h20_pan", -1.0f);
    ap.set("h21_pan", 1.0f);
    ap.set("h22_pan", -1.0f);
    ap.set("h23_pan", 1.0f);
    ap.set("character", 7.0f);
    ap.set("clipType", 8.0f);
    ap.set("echoAge", 0.2838f);
    ap.set("echoFeedback", 0.0f);
    ap.set("echoMix", 0.2423f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.0963f);
    ap.set("echoType", 1.0f);
    ap.set("masterGain", -5.1f);
    ap.set("noise_amShape", 6.0f);
    ap.set("noise_attack", 0.0112f);
    ap.set("noise_colour", 0.0f);
    ap.set("noise_decay", 0.0637f);
    ap.set("noise_stringDamp", 1.0f);
    ap.set("noise_stringPoint", 0.9013f);
    ap.set("noise_sustain", 0.0f);
    ap.set("noise_vel", 0.3227f);
    ap.set("noise_volume", 0.5521f);
    ap.set("reverbDamp", 0.1757f);
    ap.set("reverbDecay", 2.8914f);
    ap.set("reverbMix", 0.1076f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbType", 2.0f);
    ap.set("stretch", 150.7594f);
    ap.set("track", 3.0f);
    ap.set("wobble", 0.1922f);
    return true;
  }

  if (name == "Wurli") {
    ap.neutralBase();

    // A Wurlitzer 200A electric piano.
    ap.allOsc(params::driftSuffix, [](int) { return 1.463; });
    ap.oscTable(params::attackSuffix,
                {0.0193f, 0.0018f, 0.0011f, 0.0011f, 0.4406f, 0.0011f, 0.001f,
                 0.0009f, 0.0009f, 0.0008f, 0.0008f, 0.0008f, 0.001f, 0.0008f,
                 0.0007f, 0.0007f, 0.0008f, 0.0008f, 0.0009f, 0.0008f, 0.001f,
                 0.0008f, 0.0007f, 0.0008f, 0.0008f, 0.0008f, 0.0007f, 0.0008f,
                 0.0008f, 0.0009f, 0.0007f, 0.0008f});
    ap.oscTable(params::decaySuffix,
                {17.8235f, 6.8692f, 6.0151f, 4.6458f, 4.9433f, 4.2602f, 3.5376f,
                 3.7996f, 2.8692f, 3.7686f, 2.3638f, 3.8018f, 2.4036f, 2.8405f,
                 1.9962f, 3.0232f, 1.7166f, 3.2789f, 1.9723f, 2.008f, 1.5554f,
                 1.9113f, 1.5109f, 2.1526f, 1.277f, 2.3079f, 1.8298f, 1.7569f,
                 2.0609f, 2.0971f, 1.8512f, 2.1827f});
    ap.allOsc(params::sustainSuffix, [](int) { return 0.0; });
    ap.oscTable(params::swellSuffix,
                {0.0043f, 0.0042f, 0.0041f, 0.004f, 0.0039f, 0.0038f, 0.0037f,
                 0.0037f, 0.0036f, 0.0035f, 0.0035f, 0.0034f, 0.0033f, 0.0033f,
                 0.0032f, 0.0032f, 0.0031f, 0.0031f, 0.003f, 0.003f, 0.0029f,
                 0.0029f, 0.0028f, 0.0028f, 0.0028f, 0.0027f, 0.0027f, 0.0027f,
                 0.0026f, 0.0026f, 0.0026f, 0.0026f});
    ap.oscTable(params::offLevelSuffix,
                {0.668f, 0.6466f, 0.6193f, 0.5929f, 0.5674f, 0.5428f, 0.519f,
                 0.4961f, 0.474f, 0.4526f, 0.432f, 0.4121f, 0.3929f, 0.3744f,
                 0.3565f, 0.3393f, 0.3226f, 0.3065f, 0.291f, 0.276f, 0.2616f,
                 0.2476f, 0.2342f, 0.2212f, 0.2086f, 0.1965f, 0.1848f, 0.1735f,
                 0.1627f, 0.1521f, 0.142f, 0.1322f});
    ap.allOsc(params::releaseSuffix, [](int) { return 0.0626; });
    ap.oscTable(params::amRateSuffix,
                {5.6956f, 5.6956f, 5.6956f, 5.6956f, 5.6956f, 5.6956f, 5.6956f,
                 5.6956f, 5.6956f, 5.6956f, 5.6957f, 5.6956f, 5.6956f, 5.6956f,
                 5.6956f, 5.6956f, 5.6956f, 5.6956f, 5.6956f, 5.6956f, 5.6956f,
                 5.6956f, 5.6956f, 5.6956f, 5.6956f, 5.6956f, 5.6956f, 5.6956f,
                 5.6956f, 5.6956f, 5.6956f, 5.6956f});
    ap.allOsc(params::amDepthSuffix, [](int) { return 0.4893; });
    ap.oscTable(params::velSuffix,
                {-0.1104f, 0.0001f, 0.3521f, 0.4088f, 0.4962f, 0.5372f, 0.5581f,
                 0.5674f, 0.5914f, 0.5973f, 0.6096f, 0.6166f, 0.6289f, 0.6424f,
                 0.6476f, 0.6377f, 0.6594f, 0.6723f, 0.6764f, 0.6922f, 0.701f,
                 0.7086f, 0.715f, 0.7344f, 0.7432f, 0.7467f, 0.7631f, 0.7707f,
                 0.7766f, 0.7894f, 0.7982f, 0.783f});
    ap.oscTable(params::keySuffix,
                {0.0338f, -0.2914f, -0.4567f, -0.3242f, -0.4989f, -0.4567f,
                 -0.4989f, -0.3524f, -0.4989f, -0.4989f, -0.4989f, -0.4567f,
                 -0.4989f, -0.4989f, -0.4989f, -0.3524f, -0.4989f, -0.4989f,
                 -0.4989f, -0.4989f, -0.4989f, -0.4989f, -0.4989f, -0.4567f,
                 -0.4989f, -0.4989f, -0.4989f, -0.4989f, -0.4989f, -0.4989f,
                 -0.4989f, -0.3524f});
    ap.oscTable(params::volumeSuffix,
                {0.9984f, 0.4176f, 0.5227f, 0.1632f, 0.2148f, 0.0923f, 0.2002f,
                 0.0691f, 0.1642f, 0.0579f, 0.1238f, 0.0218f, 0.0976f, 0.0353f,
                 0.0845f, 0.0222f, 0.067f, 0.0149f, 0.0393f, 0.0231f, 0.0452f,
                 0.0231f, 0.0294f, 0.0175f, 0.0246f, 0.0085f, 0.0115f, 0.0101f,
                 0.0052f, 0.0059f, 0.0071f, 0.005f});
    ap.set("h02_delay", 0.0005f);
    ap.set("h03_delay", 0.0036f);
    ap.set("h04_delay", 0.0034f);
    ap.set("h05_delay", 0.0032f);
    ap.set("h06_delay", 0.003f);
    ap.set("h07_delay", 0.0028f);
    ap.set("h08_delay", 0.0026f);
    ap.set("h09_delay", 0.0024f);
    ap.set("h10_delay", 0.0023f);
    ap.set("h11_delay", 0.0035f);
    ap.set("h12_delay", 0.002f);
    ap.set("h13_delay", 0.0019f);
    ap.set("h14_delay", 0.0017f);
    ap.set("h15_delay", 0.0015f);
    ap.set("h16_delay", 0.0014f);
    ap.set("h17_delay", 0.0013f);
    ap.set("h18_delay", 0.0012f);
    ap.set("h19_delay", 0.0011f);
    ap.set("h20_delay", 0.001f);
    ap.set("h21_delay", 0.0009f);
    ap.set("h22_delay", 0.0008f);
    ap.set("h23_delay", 0.0007f);
    ap.set("h24_delay", 0.0006f);
    ap.set("h25_delay", 0.0005f);
    ap.set("h26_delay", 0.0005f);
    ap.set("h27_delay", 0.0004f);
    ap.set("h28_delay", 0.0003f);
    ap.set("h29_delay", 0.0002f);
    ap.set("h30_delay", 0.0002f);
    ap.set("h31_delay", 0.0001f);
    ap.set("h32_delay", 0.0001f);
    // One tremolo across the whole keyboard, in the amplifier as on a 200A.
    ap.set("amInPhase", 1.0f);
    ap.character(Character::Bulb);
    ap.set("clipType", 5.0f); // Console
    ap.set("echoAge", 0.44f);
    ap.set("echoFeedback", 0.3841f);
    ap.set("echoMix", 0.0986f);
    ap.set("echoOn", 1.0f);
    ap.set("echoTime", 0.0925f);
    ap.set("masterGain", -7.0f);
    ap.set("noise_attack", 0.0002f);
    ap.set("noise_colour", 0.0f);
    ap.set("noise_decay", 2.2004f);
    ap.set("noise_delay", 0.0035f);
    ap.set("noise_offLevel", 1.0f);
    ap.set("noise_release", 0.2451f);
    ap.set("noise_sustain", 0.0f);
    ap.set("noise_swell", 0.0677f);
    ap.set("noise_volume", 0.0234f);
    ap.set("reverbDamp", 0.1765f);
    ap.set("reverbDecay", 0.9978f);
    ap.set("reverbMix", 0.0843f);
    ap.set("reverbOn", 1.0f);
    ap.set("reverbPreDelay", 0.0059f);
    ap.set("stretch", 0.1305f);
    ap.set("track", 3.1f);
    return true;
  }
  // clang-format on

  return false;
}
} // namespace

void apply(APVTS &apvts, int index) {
  const Applier ap{apvts};

  if (!juce::isPositiveAndBelow(index, (int)std::size(kNames)))
    return;

  // Every name has a block. A test checks it.
  const bool found = build(ap, kNames[index]);
  jassert(found);
  juce::ignoreUnused(found);

  // The only place the preset reaches the host, one write per changed
  // parameter.
  ap.flush();
}

} // namespace ovt::presets
