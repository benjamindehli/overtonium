#include "SynthEngine.h"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace ovt {

void SynthEngine::prepare(double newSampleRate) {
  sampleRate = std::max(1.0, newSampleRate);
  renderRate = sampleRate;

  outputStage.prepare(sampleRate, kAliasFreeCurves);
  sympathetic.prepare(sampleRate);

  // Builds the racks the oscillator circuits were built into on the first
  // read, so the cost lands outside the audio thread, ahead of the first
  // note. The voices take the oscillator tables in their own prepare.
  (void)UnitSpread::instance();

  // Distinct seeds so each voice draws a drift contour of its own.
  for (size_t i = 0; i < voices.size(); ++i)
    voices[i].prepare(sampleRate, (uint32_t)(i + 1) * 2654435761u);

  wobble.prepare(sampleRate);
  busDrive.prepare(sampleRate);
  echo.prepare(sampleRate);
  bucket.prepare(sampleRate);
  digital.prepare(sampleRate);
  plate.prepare(sampleRate);
  spring.prepare(sampleRate);
  reverb.prepare(sampleRate);

  reset();
}

void SynthEngine::reset() noexcept {
  for (auto &v : voices) {
    v.reset();
    v.restartStreams();
  }

  wobble.reset();
  busDrive.reset();
  sympathetic.reset();
  outputStage.reset();
  echo.reset();
  bucket.reset();
  digital.reset();
  plate.reset();
  spring.reset();
  reverb.reset();

  heldBySustain.fill(false);
  caughtBySostenuto.fill(false);
  heldBySostenuto.fill(false);
  sustainDown = false;
  sostenutoDown = false;
  sustainDepth.fill(0.0f);
  panClock = 1 << 30;
  lastPan.fill(0.0f);
  lastDriven.fill(false);
  forgetChord();
  ageCounter = 0;
  lastNoteFrequency = 0.0;
  adaptiveVersion.fill(0);
  adaptiveSnapshots.publish(AdaptiveSnapshot{});
  clock = 0;
  motorTurns = 0.0;

  // From the start of their streams and their turns, so two renders of the
  // same thing after a reset match.
  sharedRandom.reseed(kSharedSeed);
  hissRandom.reseed(kHissSeed);

  for (auto &m : pitchModulators)
    m.reset();

  for (auto &m : ampModulators)
    m.reset();

  hissLowGain = hissHighGain = hissFirst = hissLowState = hissTopState = 0.0f;
  pressedAt.fill(0);
  pressedWithOthers.fill(false);
  forgetLine();
  legatoDepth = 0;
  smoothedMasterGain = -1.0f;

  // Past 1 so the first host sample of the next block draws a fresh frame.
  resamplePhase = 1.0;
  heldL = heldR = 0.0f;

  publish({});

  for (auto &level : partialLevels)
    level.store(0.0f, std::memory_order_relaxed);

  noiseLevel.store(0.0f, std::memory_order_relaxed);
  outputLevelL.store(0.0f, std::memory_order_relaxed);
  outputLevelR.store(0.0f, std::memory_order_relaxed);
}

void SynthEngine::setPolyphony(int n) noexcept {
  const auto was = topLine();
  polyphony = std::clamp(n, 1, kMaxPolyphony);

  if (was != topLine())
    forgetLine();
}

void SynthEngine::setLegato(bool on) noexcept {
  const auto was = topLine();
  legato = on;

  if (was != topLine())
    forgetLine();
}

void SynthEngine::forgetLine() noexcept {
  handedOff.fill(false);
  takenFrom.fill(-1);
}

void SynthEngine::letGo(size_t index, float lift) noexcept {
  auto &v = voices[index];

  // Under the top line, a note whose phrase a key above carried on, and the
  // upper note of a trill whose lower key is still down, both go quickly, so
  // the phrase stays clear of a long release.
  bool quiet = false;

  if (topLine()) {
    const auto from = takenFrom[index];

    quiet = handedOff[index] || (from >= 0 && voices[(size_t)from].isActive() &&
                                 !voices[(size_t)from].isReleasing());
  }

  if (quiet)
    v.fade((float)kHandoffFadeSeconds);
  else
    v.noteOff(lift);
}

int SynthEngine::countSounding() const noexcept {
  int c = 0;
  for (const auto &v : voices)
    if (v.isActive() && !v.isReleasing())
      ++c;

  return c;
}

int SynthEngine::getActiveVoiceCount() const noexcept {
  int c = 0;
  for (const auto &v : voices)
    if (v.isActive())
      ++c;

  return c;
}

SynthEngine::HeldExpression SynthEngine::heldExpression() const noexcept {
  HeldExpression held;

  for (const auto &v : voices) {
    if (!v.isActive() || v.isReleasing())
      continue;

    if (std::abs(v.getNoteBend()) > std::abs(held.bendSemitones))
      held.bendSemitones = v.getNoteBend();

    held.pressure = std::max(held.pressure, v.getPolyPressure());
  }

  return held;
}

Voice *SynthEngine::findFreeVoice() noexcept {
  for (auto &v : voices)
    if (!v.isActive())
      return &v;

  return nullptr;
}

Voice *SynthEngine::findOldestSounding(int spare) noexcept {
  Voice *oldest = nullptr;

  for (size_t i = 0; i < voices.size(); ++i) {
    auto &v = voices[i];

    if (v.isActive() && !v.isReleasing() && (int)i != spare)
      if (oldest == nullptr || v.getAge() < oldest->getAge())
        oldest = &v;
  }

  // When it is the only one left, the spared one goes after all.
  if (oldest == nullptr && spare >= 0 && voices[(size_t)spare].isActive())
    oldest = &voices[(size_t)spare];

  return oldest;
}

Voice *SynthEngine::findQuietestExpendable() noexcept {
  Voice *best = nullptr;
  bool bestReleasing = false;

  for (auto &v : voices) {
    if (!v.isActive())
      return &v;

    // A voice already releasing is always taken before one with a key still
    // down, however loud each is.
    const bool releasing = v.isReleasing();

    if (best == nullptr || (releasing && !bestReleasing) ||
        (releasing == bestReleasing && v.lastLevel() < best->lastLevel())) {
      best = &v;
      bestReleasing = releasing;
    }
  }

  return best;
}

bool SynthEngine::matches(const Voice &v, int channel, int note) noexcept {
  return v.isActive() && v.getNote() == note && v.getChannel() == channel;
}

void SynthEngine::noteOn(int note, float velocity,
                         const SynthParams &p) noexcept {
  noteOnImpl(0, note, velocity, p);
}

void SynthEngine::noteOnPerNote(int channel, int note, float velocity,
                                const SynthParams &p) noexcept {
  noteOnImpl(channel, note, velocity, p);
}

void SynthEngine::legatoRelease(int channel, int note) noexcept {
  for (int i = 0; i < legatoDepth; ++i) {
    const auto &key = legatoHeld[(size_t)i];

    if (key.channel != channel || key.note != note)
      continue;

    for (int j = i; j + 1 < legatoDepth; ++j)
      legatoHeld[(size_t)j] = legatoHeld[(size_t)j + 1];

    --legatoDepth;
    return;
  }
}

SynthEngine::HeldKey *SynthEngine::legatoKey(int channel, int note) noexcept {
  for (int i = 0; i < legatoDepth; ++i) {
    auto &key = legatoHeld[(size_t)i];

    if (key.channel == channel && key.note == note)
      return &key;
  }

  return nullptr;
}

void SynthEngine::noteOnImpl(int channel, int note, float velocity,
                             const SynthParams &p) noexcept {
  glide = GlideSettings::of(p);

  // The tuning this note is under, which a note-off falling back to a held key
  // needs and gets from here.
  legatoTemperament = p.global.temperament;
  legatoRoot = p.global.tuningRoot;
  legatoScale = p.global.scale;
  legatoKeys = p.global.keys;
  legatoReferenceHz = p.global.referenceHz;
  // An MTS-ESP master decides every key, so Adaptive skips settling.
  adaptiveOn =
      p.global.temperament == Temperament::Adaptive && !p.global.keys.active;
  adaptiveRetune = p.global.adaptiveRetuneSeconds;
  harmonicSevenths = p.global.harmonicSevenths;
  adaptiveHome = p.global.adaptiveHome;

  // ---- where a glide comes from ---------------------------------------------
  //
  // Worked out before anything below steals or retriggers a voice, since the
  // one a glide starts from can be the one about to be taken.
  //
  // Always glides from the note played last, held or not, and from its bare
  // frequency once its voice has finished. Legato glides only from a key that
  // is still down. A key held only by the pedal counts as up.
  const Voice *latest = nullptr;
  const Voice *latestHeld = nullptr;

  for (size_t i = 0; i < voices.size(); ++i) {
    const auto &v = voices[i];

    if (!v.isActive())
      continue;

    if (latest == nullptr || v.getAge() > latest->getAge())
      latest = &v;

    if (!v.isReleasing() && !heldByPedal(i) &&
        (latestHeld == nullptr || v.getAge() > latestHeld->getAge()))
      latestHeld = &v;
  }

  bool glides = false;
  Voice::Pitches from{};

  if (p.global.glideTrigger == GlideTrigger::Legato) {
    if (latestHeld != nullptr) {
      from = latestHeld->notePitches();
      glides = true;
    }
  } else if (latest != nullptr) {
    from = latest->notePitches();
    glides = true;
  } else if (lastNoteFrequency > 0.0) {
    from = Voice::uniformPitches(lastNoteFrequency);
    glides = true;
  }

  // Whether this key belongs to the chord the resonator's Chord mode holds,
  // decided before anything below steals a voice the chord counts on.
  const bool joins = joinChord();

  // ---- legato ---------------------------------------------------------------
  //
  // One voice, and a key going down while another is still held moves the note,
  // so the envelopes carry on. The phrase ends
  // when the last key comes up.
  if (legato && polyphony <= 1) {
    legatoRelease(channel, note);

    if (legatoDepth < (int)legatoHeld.size()) {
      auto &key = legatoHeld[(size_t)legatoDepth++];
      key = HeldKey{};
      key.channel = channel;
      key.note = note;
    }

    // Whatever is still sounding and still held carries the phrase.
    for (auto &v : voices) {
      if (!v.isActive() || v.isReleasing())
        continue;

      // From wherever it is, which mid-glide is somewhere between two notes.
      // A key is held by definition here, so both triggers glide.
      const auto own = v.notePitches();
      v.retune(channel, note,
               frequencyFor(note, p.global.temperament, p.global.tuningRoot,
                            p.global.referenceHz, p.global.scale, p.global.keys,
                            &v));
      v.startGlide(own, glide);
      v.setAge(++ageCounter);
      lastNoteFrequency = v.getFrequency();
      return;
    }

    // With the phrase ended, this key starts a new one. Any tail still
    // fading from the last one is cut, so legato stays on one voice.
    for (auto &v : voices)
      if (v.isActive())
        v.steal();
  }

  // ---- the top line ---------------------------------------------------------
  //
  // Legato with more than one voice. A key landing above every held note but
  // the highest carries the highest note's phrase on: it starts its own voice
  // that takes over that note's envelopes and glides from its pitch. The note
  // it carried on from keeps sounding, in case the key was part of a chord,
  // and fades once its key comes up. Every other key plays as usual.
  const auto now = clock;
  const auto window = (uint64_t)(kChordWindowSeconds * sampleRate);
  bool withOthers = false;

  for (size_t i = 0; i < voices.size(); ++i)
    if (voices[i].isActive() && now - pressedAt[i] < window) {
      pressedWithOthers[i] = true;
      withOthers = true;
    }

  // The voice whose phrase this key carries on, if it does, and the top line
  // the steal below must leave alone.
  int carryFrom = -1;
  int spare = -1;

  if (topLine()) {
    // The highest note a hand is holding, the highest beneath it, and the
    // highest of the keys struck within the chord window. Keys the pedal holds
    // are left out.
    int top = -1, beneath = -1, struckTop = -1;

    for (size_t i = 0; i < voices.size(); ++i) {
      const auto &v = voices[i];

      if (!v.isActive() || v.isReleasing() || heldByPedal(i))
        continue;

      if (top < 0 || v.getNote() > voices[(size_t)top].getNote()) {
        if (top >= 0)
          beneath = std::max(beneath, voices[(size_t)top].getNote());
        top = (int)i;
      } else {
        beneath = std::max(beneath, v.getNote());
      }

      if (now - pressedAt[i] < window)
        struckTop = std::max(struckTop, v.getNote());
    }

    spare = top;

    if (top >= 0) {
      const auto head = voices[(size_t)top].getNote();

      // Under the top note, the melody stepping down and a chord struck under a
      // held melody look the same, so the rule guesses. A wrong guess costs
      // only an attack, since the note it carried on from goes on sounding.
      bool carries = false;

      if (note > head) {
        // The melody going up, or the top of a new chord over it.
        carries = true;
      } else if (note < head && note > beneath) {
        if (!withOthers && beneath >= 0) {
          // Over a chord that is being held, with this key the only one just
          // struck: the melody stepping down, however far.
          carries = true;
        } else {
          // Alone under a lone melody, or among keys struck together: the
          // melody only if it is within kStepDown and the highest of what was
          // just struck.
          carries = head - note <= kStepDown && note > struckTop;
        }
      }

      if (carries)
        carryFrom = top;
    }
  }

  // One key, one voice. Striking a key again takes over whatever it was
  // already doing, so repeated taps on a long release stay one voice. Tails
  // count.
  //
  // Switchable, since building up is sometimes wanted. Off, every strike gets
  // a voice of its own and the previous strike carries on.
  if (p.global.oneVoicePerKey) {
    Voice *held = nullptr;
    size_t heldIndex = 0;

    for (size_t i = 0; i < voices.size(); ++i) {
      auto &v = voices[i];

      if (!matches(v, channel, note))
        continue;

      if (v.isReleasing()) {
        // Cut with the same short fade a stolen voice gets. Fast enough to
        // read as instant, slow enough to stay click-free.
        v.steal();
      } else {
        held = &v;
        heldIndex = i;
      }
    }

    // A key still down, or held by a pedal, is retriggered where it stands,
    // so the envelope continues from its level and a pedalled note is taken
    // back off the pedal. One the sostenuto pedal caught stays caught, as a
    // piano's damper stays up for a key played again under it.
    if (held != nullptr) {
      heldBySustain[heldIndex] = false;
      heldBySostenuto[heldIndex] = false;
      pressedAt[heldIndex] = now;
      pressedWithOthers[heldIndex] = withOthers;
      held->noteOn(channel, note, velocity, p,
                   frequencyFor(note, p.global.temperament, p.global.tuningRoot,
                                p.global.referenceHz, p.global.scale,
                                p.global.keys, held));

      if (glides)
        held->startGlide(from, glide);

      if (joins)
        addToChord(heldIndex, note);

      held->setAge(++ageCounter);
      lastNoteFrequency = held->getFrequency();
      return;
    }
  }

  if (countSounding() >= polyphony)
    if (auto *victim = findOldestSounding(spare))
      victim->steal();

  auto *target = findFreeVoice();

  if (target == nullptr) {
    // Pool exhausted, so one voice has to go this instant. The step in the
    // output is that voice's current level, so take the quietest.
    target = findQuietestExpendable();

    if (target == nullptr)
      return;

    target->reset();
  }

  const auto index = (size_t)std::distance(voices.data(), target);
  clearPedals(index);

  inChord[index] = false;
  if (joins)
    addToChord(index, note);

  // A fresh note starts outside the line, and if it was the line's voice the
  // line has gone with it.
  pressedAt[index] = now;
  pressedWithOthers[index] = withOthers;
  handedOff[index] = false;
  takenFrom[index] = -1;

  // Anything that remembered taking its phrase from whatever played on this
  // voice before forgets it now.
  for (auto &source : takenFrom)
    if (source == (int)index)
      source = -1;

  target->noteOn(channel, note, velocity, p,
                 frequencyFor(note, p.global.temperament, p.global.tuningRoot,
                              p.global.referenceHz, p.global.scale,
                              p.global.keys, target));

  if (carryFrom >= 0 && carryFrom != (int)index &&
      voices[(size_t)carryFrom].isActive()) {
    // The phrase carried on: where the note below it has got to, envelopes,
    // modulators and pitch, with a glide from that pitch. A key is held by
    // definition here, so both triggers glide.
    const auto &source = voices[(size_t)carryFrom];
    target->takeOver(source);
    target->startGlide(source.notePitches(), glide);

    handedOff[(size_t)carryFrom] = true;
    takenFrom[index] = carryFrom;
  } else if (glides) {
    target->startGlide(from, glide);
  }

  target->setAge(++ageCounter);
  lastNoteFrequency = target->getFrequency();
}

double SynthEngine::frequencyFor(int note, Temperament temperament, int root,
                                 double referenceHz, const ScaleTable &scale,
                                 const KeyTable &keys,
                                 const Voice *self) noexcept {
  if (keys.active)
    return keys.at(note);

  if (temperament != Temperament::Adaptive)
    return noteFrequency(note, temperament, root, referenceHz, &scale);

  return settleAdaptive(note, root, referenceHz, self);
}

double SynthEngine::settleAdaptive(int note, int root, double referenceHz,
                                   const Voice *self) noexcept {
  // How each interval the keys spell is pure, as steps along the chain of
  // tempered fifths from the lower key to the higher, and how much it counts.
  // The octave and the fifth carry most. A seventh counts least, so it comes
  // out the same whether or not the fifth beneath it is held: 9:5 for a minor
  // seventh and 15:8 for a major. Seconds and the tritone come last, at the
  // just major sizes 16:15, 9:8 and 45:32. They only tie together notes
  // left over by the stronger intervals, so every held key is in one group and
  // the chord comes out the same however it was played.
  struct Pure {
    int steps;
    int weight;
  };

  static constexpr Pure kByClass[12] = {
      {0, 4},  // unison, octave
      {7, 0},  // minor second: a fourth up, a major third down
      {2, 0},  // major second: two fifths
      {9, 2},  // minor third: a fifth up, a major third down
      {-8, 2}, // major third
      {-1, 3}, // fourth
      {-6, 0}, // tritone: two fifths and a major third
      {1, 3},  // fifth
      {8, 2},  // minor sixth
      {-9, 2}, // major sixth
      {10, 1}, // minor seventh
      {-7, 1}, // major seventh
  };

  // Where each pitch class's middle version sits on that chain, as fifths and
  // major thirds from the root, a third counting as eight fifths down. The
  // same just-major places Temperament.h builds the middle versions from.
  static constexpr int kMiddleStep[12] = {0,  7, 2, 9,  -8, -1,
                                          -6, 1, 8, -9, 10, -7};

  // The same intervals as cents off their equal-tempered size, for weighing
  // what is still ringing, which is known by its frequency alone.
  static constexpr double kFifthOff = tuning::kPureFifth - 700.0;
  static constexpr double kThirdOff = tuning::kPureMajorThird - 400.0;
  static constexpr double kMinorOff = kFifthOff - kThirdOff;
  static constexpr double kSeventhOff = kFifthOff + kMinorOff;
  static constexpr double kMajorSeventhOff = kFifthOff + kThirdOff;
  static constexpr double kOffEqual[12] = {
      0.0, 0.0,       0.0,        kMinorOff,  kThirdOff,   -kFifthOff,
      0.0, kFifthOff, -kThirdOff, -kMinorOff, kSeventhOff, kMajorSeventhOff};

  // Two commas either side of the middle. A comma is twelve steps.
  static constexpr int kReach = 2;

  // A tail is heard while it is still a fair part of what is sounding and
  // above -60 dB.
  static constexpr float kAudibleShare = 0.25f;
  static constexpr float kInaudible = 0.001f;

  const auto classOf = [root](int key) {
    return ((key - root) % 12 + 12) % 12;
  };

  const auto hzOf = [root, referenceHz](int key, int version) {
    return noteFrequency(key, Temperament::Adaptive, root, referenceHz) *
           std::exp2((double)version * tuning::kAdaptiveComma / 1200.0);
  };

  const auto versionOf = [&hzOf](const Voice &v) {
    return (int)std::lround(1200.0 *
                            std::log2(v.getFrequency() / hzOf(v.getNote(), 0)) /
                            tuning::kAdaptiveComma);
  };

  // ---- who takes part
  // --------------------------------------------------------
  struct Node {
    Voice *voice; // null for the key going down
    int key;
    int now;       // its version as it stands, unused for the key going down
    bool young;    // inside the chord window, so it moves at once and cheaply
    bool harmonic; // a seventh tuned 7:4 above its root, off the chain
  };

  std::array<Node, kPoolSize + 1> nodes{};
  int count = 0;

  const auto window = (uint64_t)(kChordWindowSeconds * sampleRate);
  float loudest = 0.0f;

  for (size_t i = 0; i < voices.size(); ++i) {
    auto &v = voices[i];
    if (!v.isActive() || &v == self)
      continue;

    loudest = std::max(loudest, v.lastLevel());

    if (!v.isReleasing())
      nodes[(size_t)count++] = {&v, v.getNote(), versionOf(v),
                                clock - pressedAt[i] < window, false};
  }

  if (note >= 0)
    nodes[(size_t)count++] = {nullptr, note, 0, true, false};

  if (count == 0) {
    // Every note has been let go, which the screen needs to know as well.
    AdaptiveSnapshot none;
    none.referenceHz = referenceHz;
    none.remembered = adaptiveVersion;
    adaptiveSnapshots.publish(none);
    return 0.0;
  }

  // Lowest key first, so where a chord has more intervals than can all be
  // pure, the one left out is the same whatever order the keys went down in.
  std::sort(nodes.begin(), nodes.begin() + count,
            [](const Node &a, const Node &b) { return a.key < b.key; });

  // ---- the harmonic seventh -------------------------------------------------
  //
  // A root's minor seventh is tuned 7:4 above it, unless another held note
  // would then be out of tune with it. With the root, major third, fifth and
  // ninth, the chord is harmonics 4, 5, 6, 7 and 9 of one note. A held minor
  // third, fourth, minor second or tritone above the root would clash with
  // it, so then the seventh keeps the chain's size. It is the only pitch off
  // the chain of fifths, so it is left out of what the chain solves and
  // placed on the root afterwards. Where more than one root qualifies, the
  // lowest on the keyboard wins.
  bool held[12] = {};
  int lowestOf[12];
  for (auto &l : lowestOf)
    l = 1 << 20;
  for (int i = 0; i < count; ++i) {
    const auto pc = classOf(nodes[(size_t)i].key);
    held[(size_t)pc] = true;
    lowestOf[(size_t)pc] = std::min(lowestOf[(size_t)pc], nodes[(size_t)i].key);
  }

  // The dominant stays at -1 when the harmonic seventh is switched off, and
  // every seventh then takes the size the chain gives it.
  int dominant = -1;
  for (int pc = 0; pc < 12 && harmonicSevenths; ++pc)
    if (held[(size_t)pc] && held[(size_t)((pc + 10) % 12)] &&
        !held[(size_t)((pc + 1) % 12)] && !held[(size_t)((pc + 3) % 12)] &&
        !held[(size_t)((pc + 5) % 12)] && !held[(size_t)((pc + 6) % 12)] &&
        (dominant < 0 || lowestOf[(size_t)pc] < lowestOf[(size_t)dominant]))
      dominant = pc;

  if (dominant >= 0)
    for (int i = 0; i < count; ++i)
      nodes[(size_t)i].harmonic =
          classOf(nodes[(size_t)i].key) == (dominant + 10) % 12;

  // ---- the strongest intervals first, each kept if it agrees
  // -----------------
  //
  // A union of groups, each node carrying how many commas it sits from its
  // group's first node. An interval that wants a different difference from
  // the one its group already has is a contradiction, such as the extra
  // third of an augmented triad, and is left out.
  std::array<int, kPoolSize + 1> group{}, offset{};
  for (int i = 0; i < count; ++i) {
    group[(size_t)i] = i;
    offset[(size_t)i] = 0;
  }

  const auto find = [&group, &offset](int i) {
    int total = 0;
    while (group[(size_t)i] != i) {
      total += offset[(size_t)i];
      i = group[(size_t)i];
    }
    return std::pair<int, int>{i, total};
  };

  // In commas, how far above the lower key's version the higher key's has to
  // be for the pair to be pure. The keys are sorted, so a is the lower.
  const auto wanted = [&nodes, &classOf](int a, int b) {
    const auto &low = nodes[(size_t)a];
    const auto &high = nodes[(size_t)b];
    const auto &pure = kByClass[(size_t)((high.key - low.key) % 12)];
    const auto steps = pure.steps - (kMiddleStep[(size_t)classOf(high.key)] -
                                     kMiddleStep[(size_t)classOf(low.key)]);
    return steps / 12; // always whole: see kMiddleStep
  };

  const auto weightOf = [&nodes](int a, int b) {
    if (nodes[(size_t)a].harmonic || nodes[(size_t)b].harmonic)
      return -1;
    return kByClass[(size_t)((nodes[(size_t)b].key - nodes[(size_t)a].key) %
                             12)]
        .weight;
  };

  for (const int weight : {4, 3, 2, 1, 0})
    for (int lowIndex = 0; lowIndex < count; ++lowIndex)
      for (int highIndex = lowIndex + 1; highIndex < count; ++highIndex) {
        if (weightOf(lowIndex, highIndex) != weight)
          continue;
        const auto commas = wanted(lowIndex, highIndex);

        const auto [lowRoot, lowAt] = find(lowIndex);
        const auto [highRoot, highAt] = find(highIndex);

        if (lowRoot == highRoot)
          continue; // agreed, or contradicted, by stronger ones already

        // Hang the high key's group off the low key's.
        group[(size_t)highRoot] = lowRoot;
        offset[(size_t)highRoot] = lowAt + commas - highAt;
      }

  // ---- then as little out of tune as it can be ------------------------------
  //
  // Strongest first can leave out more than the minimum, as in C E G A D, where
  // two fourths outvote three thirds and sixths. So each key is then tried a
  // comma either way, alone or with one other, and kept there if that leaves
  // less out of tune, until the moves stop helping. It looks only at the keys,
  // so the same keys always come out the same.
  std::array<int, kPoolSize + 1> top{}, settled{};
  for (int i = 0; i < count; ++i)
    std::tie(top[(size_t)i], settled[(size_t)i]) = find(i);

  // Every pair's weight and the difference it wants, worked out once.
  std::array<std::array<int, kPoolSize + 1>, kPoolSize + 1> pairWeight{},
      pairWants{};
  for (int a = 0; a < count; ++a)
    for (int b = a + 1; b < count; ++b) {
      const auto weight = weightOf(a, b);
      pairWeight[(size_t)a][(size_t)b] =
          top[(size_t)a] == top[(size_t)b] && weight > 0 ? weight : 0;
      pairWants[(size_t)a][(size_t)b] = wanted(a, b);
    }

  // How far out of tune the pair a, b is, a below b, at the versions given.
  const auto strain = [&](int a, int b, int lowAt, int highAt) {
    return pairWeight[(size_t)a][(size_t)b] *
           std::abs(highAt - lowAt - pairWants[(size_t)a][(size_t)b]);
  };

  // What moving i, and j with it, by step does to the whole chord. The two
  // move together, so the pair between them is left as it is.
  const auto change = [&](int i, int j, int step) {
    int sum = 0;
    const int movers[2] = {i, j};
    for (int m = 0; m < (j == i ? 1 : 2); ++m) {
      const auto moving = movers[m];
      for (int k = 0; k < count; ++k) {
        if (k == i || k == j)
          continue;
        const auto low = std::min(moving, k), high = std::max(moving, k);
        const auto lowAt = settled[(size_t)low];
        const auto highAt = settled[(size_t)high];
        const auto lowStep = low == moving ? step : 0;
        const auto highStep = high == moving ? step : 0;
        sum += strain(low, high, lowAt + lowStep, highAt + highStep) -
               strain(low, high, lowAt, highAt);
      }
    }
    return sum;
  };

  // One key a comma either way, or two a consonance apart together, since a
  // third and the fifth above it can be out of tune with the rest only as a
  // pair.
  for (bool better = true; better;) {
    better = false;
    for (int i = 0; i < count; ++i)
      for (int j = i; j < count; ++j) {
        if (nodes[(size_t)i].harmonic || nodes[(size_t)j].harmonic ||
            (j != i && pairWeight[(size_t)i][(size_t)j] == 0))
          continue;
        for (const int step : {-1, 1})
          if (change(i, j, step) < 0) {
            settled[(size_t)i] += step;
            if (j != i)
              settled[(size_t)j] += step;
            better = true;
          }
      }
  }

  for (int i = 0; i < count; ++i) {
    group[(size_t)i] = top[(size_t)i];
    offset[(size_t)i] = settled[(size_t)i] - settled[(size_t)top[(size_t)i]];
  }

  // ---- where each group sits ------------------------------------------------
  std::array<int, kPoolSize + 1> chosen{};

  for (int g = 0; g < count; ++g) {
    if (find(g).first != g)
      continue;

    int lowest = 1 << 20, highest = -(1 << 20);
    for (int i = 0; i < count; ++i) {
      const auto [r, at] = find(i);
      if (r == g) {
        lowest = std::min(lowest, at);
        highest = std::max(highest, at);
      }
    }

    // Every placement that keeps the whole group inside its reach, or failing
    // that the one that overshoots least.
    int from = -kReach - lowest, to = kReach - highest;
    if (from > to)
      from = to = (from + to) / 2;

    // With Home on, nearness to home comes before everything else, so a
    // progression that would pump moves a held note a comma to stay home. Off,
    // it carries zero weight.
    double bestScore[4] = {1.0e18, 1.0e18, 1.0e18, 1.0e18};
    int bestPlace = from;

    for (int place = from; place <= to; ++place) {
      double moved = 0.0, ringing = 0.0, habit = 0.0;
      int fromHome = 0;

      for (int i = 0; i < count; ++i) {
        const auto [r, at] = find(i);
        if (r != g)
          continue;

        const auto version = std::clamp(place + at, -kReach, kReach);
        const auto &node = nodes[(size_t)i];
        fromHome += version;

        if (node.voice != nullptr)
          moved += (node.young ? 0.01 : 1.0) * std::abs(version - node.now);
        else
          habit += version == adaptiveVersion[(size_t)classOf(node.key)]
                       ? 0.0
                       : 1.0 + std::abs(version);

        // What is still ringing after its key came up only settles a choice
        // the held keys leave open.
        for (const auto &v : voices) {
          if (!v.isActive() || &v == self || !v.isReleasing() ||
              v.lastLevel() < kAudibleShare * loudest ||
              v.lastLevel() < kInaudible)
            continue;

          const auto span = std::abs(node.key - v.getNote());
          const auto &pure = kByClass[(size_t)(span % 12)];
          if (pure.weight == 0)
            continue;

          const auto high = node.key >= v.getNote();
          const auto cents =
              1200.0 *
              std::log2(high ? hzOf(node.key, version) / v.getFrequency()
                             : v.getFrequency() / hzOf(node.key, version));
          ringing += (double)pure.weight *
                     std::abs(cents - (100.0 * (double)span +
                                       kOffEqual[(size_t)(span % 12)]));
        }
      }

      const double home = adaptiveHome ? (double)std::abs(fromHome) : 0.0;
      const double score[4] = {home, moved, ringing, habit};
      if (std::lexicographical_compare(score, score + 4, bestScore,
                                       bestScore + 4)) {
        std::copy(score, score + 4, bestScore);
        bestPlace = place;
      }
    }

    for (int i = 0; i < count; ++i) {
      const auto [r, at] = find(i);
      if (r == g)
        chosen[(size_t)i] = std::clamp(bestPlace + at, -kReach, kReach);
    }
  }

  // ---- move what has to move ------------------------------------------------
  double result = 0.0;

  // What it all came to, for the screen, filled in as each key is placed.
  AdaptiveSnapshot outcome;
  outcome.count = count;
  outcome.referenceHz = referenceHz;

  // The root the harmonic seventh is tuned on, where the chain put it.
  int rootNode = -1;
  if (dominant >= 0)
    for (int i = 0; i < count; ++i)
      if (nodes[(size_t)i].key == lowestOf[(size_t)dominant])
        rootNode = i;

  for (int i = 0; i < count; ++i) {
    const auto &node = nodes[(size_t)i];

    if (node.harmonic && rootNode >= 0) {
      const auto &rootKey = nodes[(size_t)rootNode].key;
      const auto octaves = (node.key - rootKey - 10) / 12;
      const auto hz = hzOf(rootKey, chosen[(size_t)rootNode]) * 1.75 *
                      std::exp2((double)octaves);

      outcome.notes[(size_t)i] = {node.key, hz, 0, true};
      outcome.harmonicRoot = rootKey;

      if (node.voice == nullptr)
        result = hz;
      else if (std::abs(1200.0 * std::log2(node.voice->getFrequency() / hz)) >
               1.0e-3)
        node.voice->retuneTo(hz, node.young ? 0.0 : adaptiveRetune);
      continue;
    }

    const auto version = chosen[(size_t)i];
    adaptiveVersion[(size_t)classOf(node.key)] = version;
    outcome.notes[(size_t)i] = {node.key, hzOf(node.key, version), version,
                                false};

    if (node.voice == nullptr) {
      result = hzOf(node.key, version);
      continue;
    }

    // Compared as frequencies, so a note leaving a
    // dominant seventh, which sat off the chain, is moved back onto it.
    const auto hz = hzOf(node.key, version);
    if (std::abs(1200.0 * std::log2(node.voice->getFrequency() / hz)) > 1.0e-3)
      node.voice->retuneTo(hz, node.young ? 0.0 : adaptiveRetune);
  }

  outcome.remembered = adaptiveVersion;
  adaptiveSnapshots.publish(outcome);
  return result;
}

double SynthEngine::restingFrequency(int note,
                                     const SynthParams &p) const noexcept {
  const auto t = p.global.temperament;
  const auto root = p.global.tuningRoot;
  const auto reference = p.global.referenceHz;

  if (p.global.keys.active)
    return p.global.keys.at(note);

  if (t != Temperament::Adaptive)
    return noteFrequency(note, t, root, reference, &p.global.scale);

  const auto version = adaptiveVersion[(size_t)(((note % 12) + 12) % 12)];
  return noteFrequency(note, t, root, reference) *
         std::exp2((double)version * tuning::kAdaptiveComma / 1200.0);
}

bool SynthEngine::joinChord() noexcept {
  // A key joins the chord while any of the chord's own keys is still down,
  // and starts a new one when it is struck together with others, within the
  // chord window, after the old chord's keys have all come up. A key struck
  // on its own is a line over the chord, and leaves it as it was. A key the
  // pedal holds is up.
  const auto window = (uint64_t)(kChordWindowSeconds * sampleRate);
  bool chordDown = false, struckTogether = false;

  for (size_t i = 0; i < voices.size(); ++i) {
    const auto &v = voices[i];
    if (!v.isActive() || v.isReleasing() || heldByPedal(i))
      continue;

    chordDown |= inChord[i];
    struckTogether |= clock - pressedAt[i] < window;
  }

  if (chordDown)
    return true;

  if (!struckTogether)
    return false;

  forgetChord();
  for (size_t i = 0; i < voices.size(); ++i) {
    const auto &v = voices[i];
    if (v.isActive() && !v.isReleasing() && !heldByPedal(i) &&
        clock - pressedAt[i] < window)
      addToChord(i, v.getNote());
  }

  return true;
}

void SynthEngine::addToChord(size_t voice, int note) noexcept {
  inChord[voice] = true;

  const auto s = SympatheticStrings::stringOf(note);
  if (s >= 0 && s < SympatheticStrings::kStrings)
    chordStrings[(size_t)s] = true;
}

void SynthEngine::followChord() noexcept {
  // Where each of the chord's keys sounds while it is held, before any bend,
  // so its string follows Adaptive. Once let go, the string stays where the
  // key last was.
  for (size_t i = 0; i < voices.size(); ++i) {
    const auto &v = voices[i];
    const auto s = SympatheticStrings::stringOf(v.getNote());
    if (inChord[i] && v.isActive() && !v.isReleasing() && s >= 0 &&
        s < SympatheticStrings::kStrings && chordStrings[(size_t)s])
      chordHz[(size_t)s] = v.getFrequency();
  }
}

SympatheticStrings::Plan
SynthEngine::planStrings(const SynthParams &p) const noexcept {
  SympatheticStrings::Plan plan;
  constexpr int kStrings = SympatheticStrings::kStrings;

  // As stiff as STRETCH makes the partials, so their overtones meet.
  plan.stiffness = stiffnessFor((double)p.global.stretchCents);

  const auto set = [&plan](int key, double hz, bool free) {
    const auto s = SympatheticStrings::stringOf(key);
    // The class's constant. MSVC would need the local beside it captured.
    if (s >= 0 && s < SympatheticStrings::kStrings) {
      plan.hz[(size_t)s] = hz;
      plan.free[(size_t)s] = free;
    }
  };

  switch (p.resonator.mode) {
  case ResonatorMode::Piano:
  case ResonatorMode::Open:
  case ResonatorMode::Chord: {
    // Open is Piano with the sustain pedal always down. Part way down, the
    // dampers rest lightly on the strings whose keys are up. Chord is Piano
    // with the last chord's strings held free, as a held key's are.
    const bool open = p.resonator.mode == ResonatorMode::Open;
    const bool chord = p.resonator.mode == ResonatorMode::Chord;
    const bool pedal = p.pedalDown || open;
    const float depth = open ? 1.0f : std::clamp(p.pedalDepth, 0.0f, 1.0f);

    // A held key's string is where that key is sounding, before any bend, since
    // a piano's strings stay at their pitch whatever the wheel does. The rest
    // wait where a key struck into silence would sound. A note the sustain
    // pedal holds has its key up, so its damper follows the pedal. One the
    // sostenuto pedal holds is free.
    std::array<double, kStrings> held{};
    std::array<float, kStrings> damperLift{};
    for (size_t i = 0; i < voices.size(); ++i) {
      const auto &v = voices[i];
      const auto s = SympatheticStrings::stringOf(v.getNote());
      if (v.isActive() && !v.isReleasing() && s >= 0 && s < kStrings) {
        held[(size_t)s] = v.getFrequency();
        damperLift[(size_t)s] = std::max(
            damperLift[(size_t)s], heldBySustain[i] && !open
                                       ? std::clamp(depthFor(v), 0.0f, 1.0f)
                                       : 1.0f);
      }
    }

    // The chord's strings, where their keys last sounded. A key of it that is
    // down again sounds where it is now, as any held key does.
    if (chord)
      for (size_t s = 0; s < (size_t)kStrings; ++s)
        if (chordStrings[s]) {
          if (!(held[s] > 0.0))
            held[s] =
                chordHz[s] > 0.0
                    ? chordHz[s]
                    : restingFrequency(SympatheticStrings::keyOf((int)s), p);
          damperLift[s] = 1.0f;
        }

    for (int s = 0; s < kStrings; ++s) {
      const auto key = SympatheticStrings::keyOf(s);
      const bool isHeld = held[(size_t)s] > 0.0;
      const float lift = isHeld ? damperLift[(size_t)s] : pedal ? depth : 0.0f;
      set(key, isHeld ? held[(size_t)s] : restingFrequency(key, p),
          lift > 0.0f);
      plan.rest[(size_t)s] = lift > 0.0f ? 1.0f - lift : 0.0f;
      plan.pedalled[(size_t)s] = !isHeld && pedal;
    }
    break;
  }

  case ResonatorMode::Octave:
    for (int key = 48; key < 60; ++key)
      set(key, restingFrequency(key, p), true);
    break;

  case ResonatorMode::Series: {
    // The root's harmonics from its second octave, pure, each on the string
    // of the key nearest to it.
    const auto rootKey = 36 + ((p.global.tuningRoot % 12) + 12) % 12;
    const auto fundamental = restingFrequency(rootKey, p);

    for (int h = 1; h <= 8; ++h)
      set(rootKey + (int)std::lround(12.0 * std::log2((double)h)),
          fundamental * (double)h, true);
    break;
  }

  case ResonatorMode::Fifths: {
    // The root from its second octave and the pure fifth above it, in four
    // octaves, so the fifths and octaves of the drone stay beat-free.
    const auto rootKey = 36 + ((p.global.tuningRoot % 12) + 12) % 12;
    const auto fundamental = restingFrequency(rootKey, p);

    for (int octave = 0; octave < kFifthsOctaves; ++octave) {
      const auto hz = fundamental * (double)(1 << octave);
      set(rootKey + 12 * octave, hz, true);
      set(rootKey + 12 * octave + 7, hz * 1.5, true);
    }
    break;
  }

  case ResonatorMode::Off:
  case ResonatorMode::NumModes:
    break;
  }

  return plan;
}

void SynthEngine::panStrings(SympatheticStrings::Plan &plan,
                             const SynthParams &p) const noexcept {
  constexpr int kStrings = SympatheticStrings::kStrings;

  // With every channel centred, every string stays in the middle, which is
  // where they are already, so the work is skipped.
  bool panned = std::abs(p.noise.pan) > 0.0f;
  for (const auto &o : p.osc)
    panned |= std::abs(o.pan) > 0.0f;

  if (!panned)
    return;

  // Everything in semitones on the MIDI scale, so a string's key is a partial's
  // position less its mode's, rounded. Each string in use, and how far above
  // its first each of its modes is, stiffness and all.
  std::array<double, kStrings> semitone{};
  bool any = false;
  for (size_t s = 0; s < (size_t)kStrings; ++s)
    if (plan.hz[s] > 0.0) {
      semitone[s] = 69.0 + 12.0 * std::log2(plan.hz[s] / 440.0);
      any = true;
    }

  if (!any)
    return;

  std::array<double, kPanModes + 1> rank{};
  for (int k = 1; k <= kPanModes; ++k)
    rank[(size_t)k] =
        12.0 * std::log2((double)k *
                         std::sqrt(std::max(
                             1.0e-6, 1.0 + plan.stiffness * (double)(k * k))));

  // How much of each channel reaches the strings, which are fed the two sides
  // together, and from where.
  std::array<float, kNumHarmonics> mono{}, side{};
  for (size_t i = 0; i < (size_t)kNumHarmonics; ++i) {
    side[i] = std::clamp(p.osc[i].pan, -1.0f, 1.0f);
    mono[i] = 0.5f * (std::sqrt(0.5f * (1.0f - side[i])) +
                      std::sqrt(0.5f * (1.0f + side[i])));
  }
  const auto noiseSide = std::clamp(p.noise.pan, -1.0f, 1.0f);
  const auto noiseMono = 0.5f * (std::sqrt(0.5f * (1.0f - noiseSide)) +
                                 std::sqrt(0.5f * (1.0f + noiseSide)));

  std::array<double, kStrings> weight{}, toward{};
  constexpr double kSemitonesWide = kPanWidthCents / 100.0;
  constexpr int kLowest = SympatheticStrings::kLowestKey;

  for (const auto &v : voices) {
    if (!v.isActive())
      continue;

    const auto &peaks = v.getPartialPeaks();
    const auto &octaves = v.getPartialOctaves();

    for (size_t i = 0; i < (size_t)kNumHarmonics; ++i) {
      const double level = (double)(peaks[i] * mono[i]);
      if (level < 1.0e-5)
        continue;

      const double power = level * level;
      const double at = 69.0 + 12.0 * (octaves[i] - std::log2(440.0));

      // The key of each string this partial could be the k-th mode of, from
      // its own pitch down, until the strings run out.
      for (int k = 1; k <= kPanModes; ++k) {
        const auto fundamental = at - rank[(size_t)k];
        if (fundamental < (double)kLowest - 0.5)
          break;

        const auto s = (int)(fundamental + 0.5) - kLowest;
        if (s >= kStrings || plan.hz[(size_t)s] <= 0.0)
          continue;

        const auto off = (fundamental - semitone[(size_t)s]) / kSemitonesWide;
        const auto feeds = power / (1.0 + off * off);
        weight[(size_t)s] += feeds;
        toward[(size_t)s] += feeds * (double)side[i];
      }
    }

    // The noise feeds every string a little, from wherever it is panned.
    const double noise = (double)(v.getNoisePeak() * noiseMono);
    if (noise >= 1.0e-5)
      for (size_t s = 0; s < (size_t)kStrings; ++s)
        if (plan.hz[s] > 0.0) {
          weight[s] += noise * noise;
          toward[s] += noise * noise * (double)noiseSide;
        }
  }

  for (size_t s = 0; s < (size_t)kStrings; ++s)
    if (weight[s] > 1.0e-12) {
      plan.pan[s] = (float)(toward[s] / weight[s]);
      plan.driven[s] = true;
    }
}

double SynthEngine::frequencyOfNote(int note) const noexcept {
  for (const auto &v : voices)
    if (v.isActive() && !v.isReleasing() && v.getNote() == note)
      return v.getFrequency();

  return 0.0;
}

void SynthEngine::noteOff(int note, float lift) noexcept {
  noteOffImpl(0, note, lift);
}

void SynthEngine::noteOffPerNote(int channel, int note, float lift) noexcept {
  noteOffImpl(channel, note, lift);
}

void SynthEngine::noteOffImpl(int channel, int note, float lift) noexcept {
  // Whatever the mode, so a key pressed in mono legato and let go after
  // switching out of it is gone from the held keys when legato is on again.
  legatoRelease(channel, note);

  if (legato && polyphony <= 1) {
    // Another key is still down, so the phrase moves to it. Falling back to the
    // most recent is what makes a trill work.
    if (legatoDepth > 0) {
      for (auto &v : voices)
        if (v.isActive() && !v.isReleasing()) {
          const auto back = legatoHeld[(size_t)legatoDepth - 1];

          // When the key let go was not the one sounding, the note stays as
          // it is.
          if (matches(v, back.channel, back.note))
            return;

          const auto own = v.notePitches();
          const bool otherFinger = back.channel != v.getChannel();

          v.retune(back.channel, back.note,
                   frequencyFor(back.note, legatoTemperament, legatoRoot,
                                legatoReferenceHz, legatoScale, legatoKeys,
                                &v));

          // retune clears the expression on a new channel. The held finger's
          // own goes back on.
          if (otherFinger) {
            v.setNoteBend(back.bend);
            v.setPolyPressure(back.pressure);

            if (back.slid) {
              v.setSlide(back.firstSlide);
              v.setSlide(back.slide);
            }
          }

          v.startGlide(own, glide);
          lastNoteFrequency = v.getFrequency();
          return;
        }

      return;
    }
  }

  for (size_t i = 0; i < voices.size(); ++i) {
    auto &v = voices[i];

    if (matches(v, channel, note) && !v.isReleasing()) {
      // The sostenuto pedal first, so a note it caught stays held when the
      // sustain pedal lifts.
      if (sostenutoDown && caughtBySostenuto[i]) {
        heldBySostenuto[i] = true;
        heldLift[i] = lift;
      } else if (sustainDown) {
        heldBySustain[i] = true;
        heldLift[i] = lift;
      } else {
        heldBySustain[i] = false;
        letGo(i, lift);
      }
    }
  }

  // What is left held may sit better now that this key has gone, so it is
  // settled again.
  if (adaptiveOn)
    settleAdaptive(-1, legatoRoot, legatoReferenceHz, nullptr);
}

void SynthEngine::setSustainDepth(float depth) noexcept {
  depth = std::clamp(depth, 0.0f, 1.0f);
  sustainDepth[0] = depth;
  sustainDown = depth > 0.0f;

  if (sustainDown)
    return;

  for (size_t i = 0; i < voices.size(); ++i) {
    if (heldBySustain[i]) {
      letGo(i, heldLift[i]);
      heldBySustain[i] = false;
      heldLift[i] = 1.0f;
    }
  }

  if (adaptiveOn)
    settleAdaptive(-1, legatoRoot, legatoReferenceHz, nullptr);
}

void SynthEngine::setSostenutoPedal(bool down,
                                    uint32_t sustainedChannels) noexcept {
  if (down == sostenutoDown)
    return;

  sostenutoDown = down;

  if (down) {
    // The keys that are down now. A note only the sustain pedal holds has its
    // key up, so it stays with the sustain pedal, as on a piano.
    for (size_t i = 0; i < voices.size(); ++i) {
      const auto &v = voices[i];
      caughtBySostenuto[i] =
          v.isActive() && !v.isReleasing() && !heldBySustain[i];
    }

    return;
  }

  for (size_t i = 0; i < voices.size(); ++i) {
    if (heldBySostenuto[i]) {
      // Its key is up. The sustain pedal takes it over if that is down,
      // since its damper would stay up for it too.
      const auto channel = voices[i].getChannel();
      const bool zoneSustained =
          channel > 0 && channel < 32 &&
          (sustainedChannels & (1u << (unsigned)channel)) != 0;

      if (sustainDown || zoneSustained)
        heldBySustain[i] = true;
      else {
        letGo(i, heldLift[i]);
        heldLift[i] = 1.0f;
      }
    }

    caughtBySostenuto[i] = false;
    heldBySostenuto[i] = false;
  }

  if (adaptiveOn)
    settleAdaptive(-1, legatoRoot, legatoReferenceHz, nullptr);
}

void SynthEngine::setZoneSustainDepth(uint32_t channels, float depth) noexcept {
  depth = std::clamp(depth, 0.0f, 1.0f);

  for (int channel = 1; channel <= 16; ++channel)
    if ((channels & (1u << (unsigned)channel)) != 0)
      sustainDepth[(size_t)channel] = depth;
}

void SynthEngine::holdByPedal(int channel, int note, float lift) noexcept {
  for (size_t i = 0; i < voices.size(); ++i)
    // A note the sostenuto pedal caught is its to hold, and keeps its level.
    if (matches(voices[i], channel, note) && !voices[i].isReleasing() &&
        !(sostenutoDown && caughtBySostenuto[i])) {
      heldBySustain[i] = true;
      heldLift[i] = lift;
    }
}

void SynthEngine::releaseHeldBySustain(uint32_t channels) noexcept {
  bool released = false;

  for (size_t i = 0; i < voices.size(); ++i) {
    const auto channel = voices[i].getChannel();

    if (heldBySustain[i] && channel > 0 && channel < 32 &&
        (channels & (1u << (unsigned)channel)) != 0) {
      letGo(i, heldLift[i]);
      heldBySustain[i] = false;
      heldLift[i] = 1.0f;
      released = true;
    }
  }

  if (released && adaptiveOn)
    settleAdaptive(-1, legatoRoot, legatoReferenceHz, nullptr);
}

void SynthEngine::setPolyPressure(int note, float pressure) noexcept {
  for (auto &v : voices)
    if (matches(v, 0, note))
      v.setPolyPressure(pressure);
}

void SynthEngine::setNotePressure(int channel, int note,
                                  float pressure) noexcept {
  if (auto *key = legatoKey(channel, note))
    key->pressure = pressure;

  for (auto &v : voices)
    if (matches(v, channel, note))
      v.setPolyPressure(pressure);
}

void SynthEngine::setNoteSlide(int channel, int note, float slide) noexcept {
  if (auto *key = legatoKey(channel, note)) {
    if (!key->slid)
      key->firstSlide = slide;

    key->slide = slide;
    key->slid = true;
  }

  for (auto &v : voices)
    if (matches(v, channel, note))
      v.setSlide(slide);
}

void SynthEngine::setNoteBend(int channel, int note, float semitones) noexcept {
  if (auto *key = legatoKey(channel, note))
    key->bend = semitones;

  for (auto &v : voices)
    if (matches(v, channel, note))
      v.setNoteBend(semitones);
}

void SynthEngine::allNotesOff() noexcept {

  for (size_t i = 0; i < voices.size(); ++i) {
    voices[i].noteOff();
    clearPedals(i);
  }

  // Every key counts as up, so the next note starts a new legato phrase.
  legatoDepth = 0;

  sustainDown = false;
  sostenutoDown = false;
  sustainDepth.fill(0.0f);
  panClock = 1 << 30;
  lastPan.fill(0.0f);
  lastDriven.fill(false);
  forgetChord();
}

void SynthEngine::allSoundOff() noexcept {

  for (auto &v : voices)
    v.reset();

  // All Sound Off asks for silence at once, so the tails of the effects and
  // what the bus and the output stage still hold go too.
  sympathetic.reset();
  wobble.reset();
  busDrive.reset();
  outputStage.reset();
  echo.reset();
  bucket.reset();
  digital.reset();
  plate.reset();
  spring.reset();
  reverb.reset();
  hissLowGain = hissHighGain = hissFirst = hissLowState = hissTopState = 0.0f;
  heldL = heldR = 0.0f;
  legatoDepth = 0;

  heldBySustain.fill(false);
  caughtBySostenuto.fill(false);
  heldBySostenuto.fill(false);
  sustainDown = false;
  sostenutoDown = false;
  sustainDepth.fill(0.0f);
  panClock = 1 << 30;
  lastPan.fill(0.0f);
  lastDriven.fill(false);
  forgetChord();
}

namespace {
/// Rounds to the nearest of 2^(bits-1) steps either side of zero, which
/// with zero itself makes 2^bits + 1 levels. At 1 bit it keeps the sign alone,
/// as a 1-bit converter does: see SynthEngine::kOneBitLevel.
///
/// Leaves the range unclamped. Clipping belongs to the output stage after the
/// fader, and a quantiser that clipped would add a distortion of its own,
/// beyond what the panel describes.
inline void quantise(float *left, float *right, int n, int bits) noexcept {
  if (bits == 1) {
    // The sign alone, at a fixed level, with a signal too quiet to have one
    // read as silence.
    const auto sign = [](float x) {
      if (std::abs(x) < SynthEngine::kOneBitGate)
        return 0.0f;

      return x > 0.0f ? SynthEngine::kOneBitLevel : -SynthEngine::kOneBitLevel;
    };

    for (int i = 0; i < n; ++i) {
      left[i] = sign(left[i]);
      right[i] = sign(right[i]);
    }

    return;
  }

  const float levels = (float)(1 << (bits - 1));
  const float step = 1.0f / levels;

  for (int i = 0; i < n; ++i) {
    left[i] = std::round(left[i] * levels) * step;
    right[i] = std::round(right[i] * levels) * step;
  }
}
} // namespace

double SynthEngine::lofiRenderRate(const SynthParams &p) const noexcept {
  if (p.lofi.rateHz <= 0.0)
    return sampleRate;

  // More than the host rate reads as off.
  return std::clamp(p.lofi.rateHz, 1000.0, sampleRate);
}

void SynthEngine::setRenderRate(double rate) noexcept {
  if (exactly(rate, renderRate))
    return;

  renderRate = rate;

  for (auto &v : voices)
    v.setRenderRate(rate);
}

SharedModulation
SynthEngine::advanceSharedModulators(int numFrames,
                                     const SynthParams &p) noexcept {
  SharedModulation out;

  // Turned whatever the character, so switching to Wheel joins a motor that
  // is already running.
  out.motorTurns = motorTurns;
  out.motorStep = kWheelMotorHz / renderRate;
  motorTurns = wrapPhase(motorTurns + out.motorStep * (double)numFrames);

  if (!p.global.pitchModInPhase && !p.global.ampModInPhase)
    return out;

  // The same blocks, of the same lengths, that every voice is about to walk.
  const int blocks =
      (numFrames + Voice::kControlBlock - 1) / Voice::kControlBlock;
  out.stride = kModBoundaries;

  // One channel at a time, because each channel has its own rate and shape.
  const auto fill =
      [&](std::array<Lfo, kNumHarmonics + 1> &modulators,
          std::array<float, (kNumHarmonics + 1) * kModBoundaries> &table,
          int channel, float rateHz, float beats, LfoShape shape,
          double offsetTurns) {
        auto &lfo = modulators[(size_t)channel];
        const double increment = (double)rateHz / renderRate;
        const auto at = (size_t)(channel * kModBoundaries);

        // On a note value while the song plays, the phase is where the song
        // says, so a quarter note turns on every beat. The rate already
        // matches the tempo, so within the chunk it keeps time.
        if (beats > 0.0f && transportPlaying)
          lfo.moveTo(sharedRandom, transportBeats / (double)beats);

        table[at] = lfo.value(shape, offsetTurns);

        for (int b = 0; b < blocks; ++b) {
          const int len = std::min(Voice::kControlBlock,
                                   numFrames - b * Voice::kControlBlock);

          table[at + (size_t)b + 1] = lfo.advance(
              sharedRandom, increment * (double)len, shape, offsetTurns);
        }
      };

  if (p.global.pitchModInPhase) {
    for (int i = 0; i < kNumHarmonics; ++i)
      fill(pitchModulators, sharedPitch, i, p.osc[(size_t)i].pmRateHz,
           p.osc[(size_t)i].pmBeats, p.osc[(size_t)i].pmShape, 0.0);

    // The noise channel is unpitched, so its slot stays where it is.
    out.pitch = sharedPitch.data();
  }

  if (p.global.ampModInPhase) {
    for (int i = 0; i < kNumHarmonics; ++i)
      fill(ampModulators, sharedAmp, i, p.osc[(size_t)i].amRateHz,
           p.osc[(size_t)i].amBeats, p.osc[(size_t)i].amShape, kAmpShapeOffset);

    fill(ampModulators, sharedAmp, kNumHarmonics, p.noise.amRateHz,
         p.noise.amBeats, p.noise.amShape, kAmpShapeOffset);

    out.amp = sharedAmp.data();
  }

  return out;
}

void SynthEngine::sumVoices(float *left, float *right, int numFrames,
                            const SynthParams &p, Activity &into) noexcept {
  std::fill(left, left + numFrames, 0.0f);
  std::fill(right, right + numFrames, 0.0f);

  for (int done = 0; done < numFrames;) {
    // Everything the pool can take in one pass, which for a host asking its
    // usual buffer size is the whole of it.
    const int len = std::min(kModChunk, numFrames - done);
    const auto shared = advanceSharedModulators(len, p);

    sumChunk(left + done, right + done, len, p, into, shared);
    done += len;

    // The song moves on whether or not anything follows it.
    transportBeats += (double)len * p.global.tempoBpm / (60.0 * renderRate);
  }
}

void SynthEngine::sumChunk(float *left, float *right, int numFrames,
                           const SynthParams &p, Activity &into,
                           const SharedModulation &shared) noexcept {
  std::array<bool, kPoolSize> rendered{};

  for (size_t index = 0; index < voices.size(); ++index) {
    auto &v = voices[index];

    if (!v.isActive())
      continue;

    // A note the pedal holds fades as far as the pedal is up. One a key or the
    // sostenuto pedal holds keeps its level.
    v.setPedalFade(heldBySustain[index] && !heldBySostenuto[index]
                       ? pedalFadeRate(depthFor(v))
                       : 0.0f);

    v.render(left, right, numFrames, p, shared);
    rendered[index] = true;

    // The lamps follow the meter: whichever voice is loudest on a partial is
    // the one whose envelope and modulation are shown.
    const auto &peaks = v.getPartialPeaks();
    const auto &envelopes = v.getPartialEnvelopes();
    const auto &tremolos = v.getPartialTremolos();
    const auto &pitches = v.getPartialPitches();
    const auto &velocities = v.getPartialVelocities();
    const auto &pressures = v.getPartialPressures();
    const auto &keyboards = v.getPartialKeyboards();

    for (size_t i = 0; i < peaks.size(); ++i) {
      // A voice that reaches here is sounding, so it reports this partial even
      // at zero. See Activity::claimed. The louder voice wins, and on a tie the
      // newer note. See Activity::ages.
      if (into.claimed[i] &&
          (peaks[i] < into.peaks[i] ||
           (exactly(peaks[i], into.peaks[i]) && v.getAge() <= into.ages[i])))
        continue;

      into.claimed[i] = true;
      into.ages[i] = v.getAge();
      into.peaks[i] = peaks[i];
      into.envelopes[i] = envelopes[i];
      into.tremolos[i] = tremolos[i];
      into.pitches[i] = pitches[i];
      into.velocities[i] = velocities[i];
      into.pressures[i] = pressures[i];
      into.keyboards[i] = keyboards[i];
    }

    if (!into.noiseClaimed || v.getNoiseMeterPeak() > into.noisePeak ||
        (exactly(v.getNoiseMeterPeak(), into.noisePeak) &&
         v.getAge() > into.noiseAge)) {
      into.noiseClaimed = true;
      into.noiseAge = v.getAge();
      into.noisePeak = v.getNoiseMeterPeak();
      into.noiseEnvelope = v.getNoiseEnvelope();
      into.noiseTremolo = v.getNoiseTremolo();
      into.noiseVelocity = v.getNoiseVelocity();
      into.noisePressure = v.getNoisePressure();
      into.noiseKeyboard = v.getNoiseKeyboard();
    }
  }

  if (hasSynthHiss(p.global.character))
    renderHiss(left, right, numFrames, p, rendered);
}

void SynthEngine::renderHiss(
    float *left, float *right, int numFrames, const SynthParams &p,
    const std::array<bool, kPoolSize> &rendered) noexcept {
  // Each instrument's level per hertz below and above the split, and how
  // much of each is fixed. FM's, PD's and the VCO's are flat, the 6581's
  // falls.
  double lowDb = kFmNoiseDbPerHz + kFmByEar.noiseDb, highDb = lowDb;
  auto fixed = kFmFixedHiss;

  if (p.global.character == Character::Pd) {
    lowDb = highDb = kPdNoiseDbPerHz + kPdByEar.noiseDb;
    fixed = kPdFixedHiss;
  } else if (p.global.character == Character::Sid) {
    lowDb = kSidNoiseLowDbPerHz;
    highDb = kSidNoiseHighDbPerHz;
    fixed = kSidFixedHiss;
  } else if (p.global.character == Character::Vco) {
    lowDb = highDb = kVcoNoiseDbPerHz;
    fixed = kVcoFixedHiss;
  } else if (p.global.character == Character::Combo) {
    lowDb = kComboNoiseLowDbPerHz + kComboByEar.noiseDb;
    highDb = kComboNoiseHighDbPerHz + kComboByEar.noiseDb;
    fixed = kComboFixedHiss;
  } else if (p.global.character == Character::Motor ||
             p.global.character == Character::Coil) {
    // Each partial's power already carries the noise at its own pitch. See
    // kMotorNoise and Voice::getBlockPowersHigh.
    lowDb = highDb = 0.0;
    fixed = p.global.character == Character::Motor ? kMotorFixedHiss
                                                   : kCoilFixedHiss;
  }

  // The level per hertz was measured against the fundamental of a mono
  // recording. A centred partial of amplitude a puts a / sqrt 2 in each
  // channel, so each channel's note power is the sum of a squared over four,
  // and white noise spread over half the rate has that much per hertz times
  // half the rate. A uniform draw between -1 and 1 has a variance of a third,
  // which the three makes up.
  const double lowPerPower =
      std::pow(10.0, lowDb / 10.0) * 0.25 * 0.5 * renderRate * 3.0;
  const double highPerPower =
      std::pow(10.0, highDb / 10.0) * 0.25 * 0.5 * renderRate * 3.0;

  // Two poles for the low band, and the rest of the noise is the high band,
  // so the two add back up to the noise itself when their gains are equal.
  // One pole would leave too much of the low band above the split.
  const bool pedal = p.global.character == Character::Motor ||
                     p.global.character == Character::Coil;
  const auto split =
      (float)(1.0 - std::exp(-6.283185307179586 *
                             (pedal ? kPedalHissSplitHz : kHissSplitHz) /
                             renderRate));

  // The motor pedal's noise keeps falling above its split, so its top band
  // goes through one more pole. See kPedalHissTopHz.
  const auto top = (float)(1.0 - std::exp(-6.283185307179586 * kPedalHissTopHz /
                                          renderRate));

  const int blocks =
      (numFrames + Voice::kControlBlock - 1) / Voice::kControlBlock;

  for (int b = 0; b < blocks && b < Voice::kMaxPowerBlocks; ++b) {
    const int start = b * Voice::kControlBlock;
    const int len = std::min(Voice::kControlBlock, numFrames - start);

    // Every note's power this block, added up and at its loudest, below the
    // split and above it.
    double sum = 0.0, loudest = 0.0, highSum = 0.0, highLoudest = 0.0;

    for (size_t v = 0; v < voices.size(); ++v) {
      if (!rendered[v])
        continue;

      const auto power = (double)voices[v].getBlockPowers()[(size_t)b];
      sum += power;
      loudest = std::max(loudest, power);

      const auto high = (double)voices[v].getBlockPowersHigh()[(size_t)b];
      highSum += high;
      highLoudest = std::max(highLoudest, high);
    }

    const auto lowTarget = (float)std::sqrt(
        lowPerPower * (fixed.low * loudest + (1.0 - fixed.low) * sum));
    const auto highTarget =
        (float)std::sqrt(highPerPower * (fixed.high * highLoudest +
                                         (1.0 - fixed.high) * highSum));

    if (hissLowGain <= 0.0f && hissHighGain <= 0.0f && lowTarget <= 0.0f &&
        highTarget <= 0.0f)
      continue;

    // Both gains slide across the block, as a partial's does, so a note
    // coming in or going out moves the noise smoothly.
    float low = hissLowGain, high = hissHighGain;
    const float lowInc = (lowTarget - low) / (float)len;
    const float highInc = (highTarget - high) / (float)len;

    for (int n = start; n < start + len; ++n) {
      const float white = hissRandom.bipolar();
      hissFirst += split * (white - hissFirst);
      hissLowState += split * (hissFirst - hissLowState);

      // One noise for both channels, since the synthesizers it stands for are
      // mono.
      float above = white - hissLowState;

      if (pedal) {
        hissTopState += top * (above - hissTopState);
        above = hissTopState;
      }

      const float s = low * hissLowState + high * above;

      left[n] += s;
      right[n] += s;

      low += lowInc;
      high += highInc;
    }

    hissLowGain = lowTarget;
    hissHighGain = highTarget;
  }
}

void SynthEngine::publish(const Activity &a) noexcept {
  for (size_t i = 0; i < a.peaks.size(); ++i) {
    partialLevels[i].store(a.peaks[i], std::memory_order_relaxed);
    partialEnvelopes[i].store(a.envelopes[i], std::memory_order_relaxed);
    partialTremolos[i].store(a.tremolos[i], std::memory_order_relaxed);
    partialPitches[i].store(a.pitches[i], std::memory_order_relaxed);
    partialVelocities[i].store(a.velocities[i], std::memory_order_relaxed);
    partialPressures[i].store(a.pressures[i], std::memory_order_relaxed);
    partialKeyboards[i].store(a.keyboards[i], std::memory_order_relaxed);
  }

  noiseLevel.store(a.noisePeak, std::memory_order_relaxed);
  noiseEnvelope.store(a.noiseEnvelope, std::memory_order_relaxed);
  noiseTremolo.store(a.noiseTremolo, std::memory_order_relaxed);
  noiseVelocity.store(a.noiseVelocity, std::memory_order_relaxed);
  noisePressure.store(a.noisePressure, std::memory_order_relaxed);
  noiseKeyboard.store(a.noiseKeyboard, std::memory_order_relaxed);
}

void SynthEngine::renderVoices(float *left, float *right, int numSamples,
                               const SynthParams &p) noexcept {
  const auto target = lofiRenderRate(p);
  const int bits = std::clamp(p.lofi.bits, 0, 24);

  Activity activity;

  if (target >= sampleRate) {
    setRenderRate(sampleRate);
    sumVoices(left, right, numSamples, p, activity);

    if (bits > 0)
      quantise(left, right, numSamples, bits);
  } else {
    // The whole pool renders at the reduced rate and the result is held between
    // frames. Sampling at the low rate gives the same numbers as rendering at
    // the host rate and holding, so this is a real CPU saving. The
    // per-control-block work lands every 32 frames at the reduced rate, so
    // modulation is coarser in proportion, but all timings stay correct since
    // every coefficient follows the render rate.
    setRenderRate(target);

    const double ratio = target / sampleRate;

    for (int done = 0; done < numSamples;) {
      const int len = std::min(kLofiChunk, numSamples - done);

      // How many frames this chunk of output will draw from. Counted exactly
      // first, so the expansion below stays inside what was rendered.
      int frames = 0;
      {
        double ph = resamplePhase;

        for (int n = 0; n < len; ++n) {
          ph += ratio;

          if (ph >= 1.0) {
            ph -= 1.0;
            ++frames;
          }
        }
      }

      sumVoices(lofiScratchL.data(), lofiScratchR.data(), frames, p, activity);

      if (bits > 0)
        quantise(lofiScratchL.data(), lofiScratchR.data(), frames, bits);

      int src = 0;

      for (int n = 0; n < len; ++n) {
        resamplePhase += ratio;

        if (resamplePhase >= 1.0) {
          resamplePhase -= 1.0;
          heldL = lofiScratchL[(size_t)src];
          heldR = lofiScratchR[(size_t)src];
          ++src;
        }

        left[done + n] = heldL;
        right[done + n] = heldR;
      }

      done += len;
    }
  }

  publish(activity);
}

void SynthEngine::render(float *left, float *right, int numSamples,
                         const SynthParams &p) noexcept {
  if (numSamples <= 0)
    return;

  glide = GlideSettings::of(p);
  renderVoices(left, right, numSamples, p);
  clock += (uint64_t)numSamples;
  followChord();

  // ---- the resonator --------------------------------------------------------
  // On the summed channels and before the bus drive, so the strings ring
  // inside the instrument and the character drives them too. Off, and faded
  // out, the stage is skipped.
  if (p.resonator.mode != ResonatorMode::Off || sympathetic.isBusy()) {
    auto plan = planStrings(p);

    // The sides, worked out every kPanSeconds, so
    // they cost the same whatever block size the host uses. The strings glide
    // to a new side more slowly than that.
    panClock += numSamples;
    if (panClock >= (int)(kPanSeconds * sampleRate)) {
      panClock = 0;
      panStrings(plan, p);
      lastPan = plan.pan;
      lastDriven = plan.driven;
    } else {
      plan.pan = lastPan;
      plan.driven = lastDriven;
    }

    sympathetic.process(left, right, numSamples, p.resonator, plan);
  }

  // ---- the bus the series is summed onto -----------------------------------
  // Before the effects, since this is the summing amplifier. See BusDrive.
  busDrive.process(left, right, numSamples, p.global.character,
                   p.global.busDrive);

  // ---- master effects, ahead of the fader ----------------------------------
  // The channel meters are taken before this point and the output meter
  // after it, so the two differ once a tail is ringing.
  wobble.process(left, right, numSamples, p.global.wobbleAmount);
  // Both are asked and each decides whether the type is its own, so the
  // unchosen one empties its loop. A tail kept there would come back on
  // switching.
  echo.process(left, right, numSamples, p.echo);
  bucket.process(left, right, numSamples, p.echo);
  digital.process(left, right, numSamples, p.echo);
  reverb.process(left, right, numSamples, p.reverb);
  plate.process(left, right, numSamples, p.reverb);
  spring.process(left, right, numSamples, p.reverb);

  // ---- master gain, smoothed over ~10 ms so fader moves stay smooth ---------
  const float target = std::max(0.0f, p.global.masterGain);

  if (smoothedMasterGain < 0.0f)
    smoothedMasterGain = target;

  const auto coef = (float)std::exp(-1.0 / (0.01 * sampleRate));

  if (std::abs(target - smoothedMasterGain) < 1.0e-6f) {
    smoothedMasterGain = target;

    for (int n = 0; n < numSamples; ++n) {
      left[n] *= target;
      right[n] *= target;
    }
  } else {
    float g = smoothedMasterGain;

    for (int n = 0; n < numSamples; ++n) {
      g = target + (g - target) * coef;
      left[n] *= g;
      right[n] *= g;
    }

    smoothedMasterGain = g;
  }

  // Always, because the stage delays whether or not it shapes, so its latency
  // stays fixed whatever this switch says. See
  // dm::OutputStage::kLookaheadSeconds.
  outputStage.process(left, right, numSamples, p.global.clipType,
                      p.global.safetyClip, p.global.lookahead);

  float peakL = 0.0f, peakR = 0.0f;
  for (int n = 0; n < numSamples; ++n) {
    peakL = std::max(peakL, std::abs(left[n]));
    peakR = std::max(peakR, std::abs(right[n]));
  }

  outputLevelL.store(peakL, std::memory_order_relaxed);
  outputLevelR.store(peakR, std::memory_order_relaxed);
}

} // namespace ovt
