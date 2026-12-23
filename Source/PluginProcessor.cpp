#include "PluginProcessor.h"

#include "Presets.h"
#include "Scala.h"
#include "dsp/Tempo.h"

#include <cmath>
#include <utility>
#include <vector>

namespace {
/// One step in the history: the normalised values of everything that moved
/// in one edit, and the channels of the macros on Selected, which a preset
/// load also sets.
class ParameterEdit final : public juce::UndoableAction {
public:
  struct Change {
    juce::RangedAudioParameter *param;
    float before, after;
  };

  using Masks = std::array<std::uint32_t, ovt::params::kNumMacros>;

  ParameterEdit(std::vector<Change> movedIn, juce::String nameIn,
                ovt::params::MacroChannels &channelsIn, Masks beforeIn,
                Masks afterIn)
      : moved(std::move(movedIn)), name(std::move(nameIn)),
        channels(channelsIn), masksBefore(beforeIn), masksAfter(afterIn) {}

  /// Returns at once the first time, since a step is pushed after its change
  /// has already happened. A redo writes the values.
  bool perform() override {
    if (std::exchange(pushed, true)) {
      setMasks(masksAfter);
      return apply(&Change::after);
    }

    return true;
  }

  bool undo() override {
    setMasks(masksBefore);
    return apply(&Change::before);
  }

  int getSizeInUnits() override { return (int)(moved.size() * sizeof(Change)); }

private:
  void setMasks(const Masks &masks) {
    for (size_t m = 0; m < masks.size(); ++m)
      channels[m].store(masks[m]);
  }

  bool apply(float Change::*which) {
    for (const auto &change : moved)
      if (change.param != nullptr)
        change.param->setValueNotifyingHost(change.*which);

    return true;
  }

  std::vector<Change> moved;
  juce::String name;
  ovt::params::MacroChannels &channels;
  Masks masksBefore, masksAfter;
  bool pushed = false;
};

ParameterEdit::Masks masksOf(const ovt::params::MacroChannels &channels) {
  ParameterEdit::Masks out{};

  for (size_t m = 0; m < out.size(); ++m)
    out[m] = channels[m].load();

  return out;
}
} // namespace

juce::AudioProcessor::BusesProperties OvertoniumProcessor::buses() {
  return BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(),
                                      true);
}

OvertoniumProcessor::OvertoniumProcessor()
    : juce::AudioProcessor(buses()),
      apvts(*this, nullptr, "OVERTONIUM",
            ovt::params::createParameterLayout()) {
  paramCache.connect(apvts);
  mpeInstrument.addListener(this);

  // The bus stage's latency and the output stage's curves', which are the
  // same at every rate, known before the host prepares the plugin. A host that
  // asks before it activates the plugin gets the right answer too.
  // prepareToPlay adds the lookahead when it is on.
  setLatencySamples(ovt::BusDrive::kLatency +
                    dm::OutputStage::latencySamples(
                        0.0, false, ovt::SynthEngine::kAliasFreeCurves));

  // Listens to itself to tell a person's edits from automation. See
  // audioProcessorParameterChangeGestureBegin.
  addListener(this);

  // Only carries housekeeping, so it can run slowly and keeps running while
  // every window is closed. See timerCallback.
  startTimerHz(20);
}

OvertoniumProcessor::~OvertoniumProcessor() {
  // Before anything else goes. Timer is a base class and is destroyed last,
  // so a tick during teardown would call into a half destroyed object. The
  // same goes for the listener.
  stopTimer();
  removeListener(this);
}

// -----------------------------------------------------------------------------
// The undo history: only what a person did.

void OvertoniumProcessor::beginEdit() {
  editBaseline.clear();
  editBaseline.reserve((size_t)getParameters().size());

  for (const auto *param : getParameters())
    editBaseline.push_back(param->getValue());

  masksBaseline = masksOf(paramCache.macroChannels);
}

void OvertoniumProcessor::endEdit(const juce::String &name) {
  const auto &params = getParameters();

  if (editBaseline.size() != (size_t)params.size()) {
    editBaseline.clear();
    return;
  }

  std::vector<ParameterEdit::Change> moved;

  for (int i = 0; i < params.size(); ++i) {
    const auto before = editBaseline[(size_t)i];
    const auto after = params[i]->getValue();

    // Exactly: these are stored values, so a parameter moved and moved back
    // holds its original bits. Two comparisons keep the float-equality warning
    // quiet.
    if (!(before < after) && !(after < before))
      continue;

    if (auto *ranged = dynamic_cast<juce::RangedAudioParameter *>(params[i]))
      moved.push_back({ranged, before, after});
  }

  editBaseline.clear();

  const auto masks = masksOf(paramCache.macroChannels);

  if (moved.empty() && masks == masksBaseline)
    return;

  // Its own transaction, so one gesture is one step.
  undoManager.beginNewTransaction(name);
  undoManager.perform(new ParameterEdit(
      std::move(moved), name, paramCache.macroChannels, masksBaseline, masks));
}

void OvertoniumProcessor::forgetEdits() {
  undoManager.clearUndoHistory();
  openGestures = 0;
  editBaseline.clear();
}

void OvertoniumProcessor::windowClosing() {
  if (openGestures > 0) {
    openGestures = 0;
    endEdit("Move a control");
  }
}

void OvertoniumProcessor::recordEdit(const juce::String &name,
                                     const std::function<void()> &change) {
  if (change == nullptr)
    return;

  // A nested recording would take its own baseline, so the outer one records
  // everything.
  if (recording || openGestures > 0) {
    change();
    return;
  }

  const juce::ScopedValueSetter<bool> guard(recording, true);

  beginEdit();
  change();
  endEdit(name);
}

void OvertoniumProcessor::audioProcessorParameterChangeGestureBegin(
    juce::AudioProcessor *, int) {
  // Only on the message thread. A host may open a gesture from the audio
  // thread, and taking a baseline there would allocate.
  if (recording || !juce::MessageManager::existsAndIsCurrentThread())
    return;

  if (openGestures++ == 0)
    beginEdit();
}

void OvertoniumProcessor::audioProcessorParameterChangeGestureEnd(
    juce::AudioProcessor *, int) {
  if (recording || !juce::MessageManager::existsAndIsCurrentThread())
    return;

  if (openGestures > 0 && --openGestures == 0)
    endEdit("Move a control");
}

void OvertoniumProcessor::prepareToPlay(double sampleRate,
                                        int maximumExpectedSamplesPerBlock) {
  engine.prepare(sampleRate);

  // Two stages add latency: the bus stage's oversampling filters, and the
  // output stage's alias-free curves and its limiter lookahead. All of them
  // delay by the same amount whatever the patch, so the reported latency stays
  // the same across presets. The Settings lookahead switch alone changes it.
  // See BusDrive::kLatency, dm::Curves::kLatency,
  // dm::OutputStage::kLookaheadSeconds and reportLatency.
  hostRate = sampleRate;
  setLatencySamples(latencyAtThisRate());

  // A floor under the host's block size, so a block larger than the host
  // promised is rendered in few pieces.
  scratch.setSize(2, juce::jmax(512, maximumExpectedSamplesPerBlock), false,
                  true, true);
  pitchBendNormalised = 0.0f;
  channelPressure = 0.0f;
  modWheel = 0.0f;
  pedalChannels = 0;
  pedalDepths.fill(0.0f);
}

bool OvertoniumProcessor::mpeIsOn() const noexcept {
  return paramCache.mpe->load() > 0.5f;
}

void OvertoniumProcessor::setMpeEnabled(bool on) {
  mpeWasOn = on;

  // Notes started by the other set of entry points are out of reach from here
  // and would hang.
  mpeInstrument.releaseAllNotes();
  engine.allNotesOff();
  keyDowns.fill(0);
  pedalChannels = 0;
  pedalDepths.fill(0.0f);

  if (!on) {
    mpeInstrument.setZoneLayout({});
    return;
  }

  // A lower zone using every remaining channel, which a controller's own
  // layout messages may replace. The master bend range follows the BEND knob,
  // and the per-note range is the 48 semitones the specification asks for.
  const auto masterRange = mpeBendRangeWanted();

  juce::MPEZoneLayout layout;
  layout.setLowerZone(15, 48, masterRange);
  mpeInstrument.setZoneLayout(layout);
  mpeMasterRange = masterRange;
  mpeMasterBend = juce::MPEValue::centreValue();

  // From here the wheel is folded into each note's bend and pressure arrives
  // per note, so the channel-wide values are reset to avoid applying them
  // twice.
  pitchBendNormalised = 0.0f;
  channelPressure = 0.0f;
}

int OvertoniumProcessor::mpeBendRangeWanted() const noexcept {
  return juce::jlimit(0, 96, (int)std::lround(paramCache.bendRange->load()));
}

void OvertoniumProcessor::followMpeBendRange() {
  if (!mpeWasOn)
    return;

  const auto range = mpeBendRangeWanted();

  if (range == mpeMasterRange)
    return;

  mpeMasterRange = range;

  // The same RPN a controller sends to set the range. A new zone layout would
  // also set it, but the parser lets go of every note when its layout is
  // replaced. The last two messages deselect the RPN, so a later data entry
  // from the controller changes nothing by accident.
  for (const auto &rpn :
       {std::pair{101, 0}, std::pair{100, 0}, std::pair{6, range},
        std::pair{101, 127}, std::pair{100, 127}})
    mpeInstrument.processNextMidiEvent(
        juce::MidiMessage::controllerEvent(1, rpn.first, rpn.second));

  // The parser works out a note's bend when a bend arrives, so the held notes
  // are bent again by the new range.
  mpeInstrument.pitchbend(1, mpeMasterBend);
}

// -----------------------------------------------------------------------------
// The notes an MPE controller sends. Each owns a channel that carries its
// bend and pressure.

void OvertoniumProcessor::noteAdded(juce::MPENote note) {
  engine.noteOnPerNote(note.midiChannel, note.initialNote,
                       note.noteOnVelocity.asUnsignedFloat(), currentParams);

  // A note can arrive already bent and pressed, so both are applied now to
  // avoid a jump.
  notePitchbendChanged(note);
  notePressureChanged(note);

  // The slide waits for the first CC74. Before any CC74 the timbre is JUCE's
  // centre value, which may differ from the controller's, and using it as the
  // rest position would make a controller that rests at one end lurch. See
  // Voice::setSlide.
}

void OvertoniumProcessor::notePressureChanged(juce::MPENote note) {
  engine.setNotePressure(note.midiChannel, note.initialNote,
                         note.pressure.asUnsignedFloat());
}

void OvertoniumProcessor::noteTimbreChanged(juce::MPENote note) {
  // Bipolar around the centre, where JUCE starts a note's timbre.
  engine.setNoteSlide(note.midiChannel, note.initialNote,
                      note.timbre.asUnsignedFloat() * 2.0f - 1.0f);
}

void OvertoniumProcessor::notePitchbendChanged(juce::MPENote note) {
  // The sum of the note's own bend and the master channel's.
  engine.setNoteBend(note.midiChannel, note.initialNote,
                     (float)note.totalPitchbendInSemitones);
}

void OvertoniumProcessor::noteKeyStateChanged(juce::MPENote note) {
  // A key come up under its zone's sustain pedal. The parser holds it, and the
  // engine fades it as far as that pedal is up.
  if (note.keyState == juce::MPENote::sustained)
    engine.holdByPedal(note.midiChannel, note.initialNote,
                       ovt::liftFromVelocity(note.noteOffVelocity.as7BitInt()));
}

void OvertoniumProcessor::noteReleased(juce::MPENote note) {
  engine.noteOffPerNote(
      note.midiChannel, note.initialNote,
      ovt::liftFromVelocity(note.noteOffVelocity.as7BitInt()));
}

void OvertoniumProcessor::releaseResources() {
  engine.allSoundOff();
  scratch.setSize(2, 1, false, true, true);
}

bool OvertoniumProcessor::isBusesLayoutSupported(
    const BusesLayout &layouts) const {
  if (layouts.getMainInputChannels() != 0)
    return false;

  const auto out = layouts.getMainOutputChannelSet();

  if (out != juce::AudioChannelSet::mono() &&
      out != juce::AudioChannelSet::stereo())
    return false;

  return true;
}

double OvertoniumProcessor::getTailLengthSeconds() const {
  // A snapshot of its own, since the host asks from its own thread while the
  // audio thread rewrites currentParams every block. The snapshot only reads
  // the parameters' atomics, and it applies the macros, so a macro on Release
  // or Key-off swell counts.
  ovt::SynthParams now;
  paramCache.snapshot(now, 0.0f);
  ovt::tempo::follow(now, hostBpm.load());

  // The longest release currently dialled in, so offline bounces end close to
  // the last sound. The worst case the ranges allow would pad them with
  // silence. The key-off swell runs before the release.
  float longest = 0.0f;

  for (const auto &osc : now.osc)
    longest = juce::jmax(longest, osc.swell + osc.release);

  longest = juce::jmax(longest, now.noise.swell + now.noise.release);

  // Plus whatever is still ringing in the master effects.
  return (double)longest + (double)engine.effectsTailSeconds(now) + 0.1;
}

void OvertoniumProcessor::updateAftertouch() {
  using ovt::params::AftertouchSource;

  const auto source = (AftertouchSource)juce::jlimit(
      0, (int)ovt::params::kAftertouchSourceNames.size() - 1,
      (int)std::lround(paramCache.atSource->load()));

  // A note's own pressure is pressure too, so the wheel alone shuts it out.
  // The pressure meter still shows it, as what the keyboard sends.
  currentParams.global.notePressure = source != AftertouchSource::ModWheel;

  switch (source) {
  case AftertouchSource::ChannelPressure:
    currentParams.global.aftertouch = channelPressure;
    break;

  case AftertouchSource::ModWheel:
    currentParams.global.aftertouch = modWheel;
    break;

  case AftertouchSource::Either:
    currentParams.global.aftertouch = juce::jmax(channelPressure, modWheel);
    break;
  }
}

void OvertoniumProcessor::handleMidiMessage(const juce::MidiMessage &m) {
  // Before the MPE parser, which would otherwise swallow a bound controller.
  // Safe because MidiLearn refuses the numbers the parser needs. See
  // MidiLearn::isReserved.
  if (m.isController() &&
      midiLearn.handle(m.getControllerNumber(), m.getControllerValue()))
    return;

  followPedal(m);
  followKeys(m);

  if (mpeWasOn) {
    // The sostenuto pedal goes to the engine. The parser keeps one state for
    // both pedals, so lifting either would let go of what the other holds. On a
    // zone's master channel, as the parser takes the sustain pedal, and ignored
    // on a member channel, as that is.
    if (m.isController() && m.getControllerNumber() == 66) {
      if (mpeInstrument.isMasterChannel(m.getChannel()))
        engine.setSostenutoPedal(m.isSostenutoPedalOn(),
                                 sustainedZoneChannels());
      return;
    }

    // A zone's sustain pedal. The engine is told how far down it is, so the
    // notes it holds fade as far as it is up, and the parser is told only
    // whether it is down at all, at the engine's own point, where the parser's
    // own is 64. Notes the sostenuto pedal handed to the sustain pedal are the
    // engine's to let go of, since the parser released them long ago.
    if (m.isController() && m.getControllerNumber() == 64 &&
        mpeInstrument.isMasterChannel(m.getChannel())) {
      const auto channel = m.getChannel();
      const auto depth =
          ovt::SynthEngine::sustainDepthFor(m.getControllerValue());

      engine.setZoneSustainDepth(zoneChannels(channel), depth);

      if (depth <= 0.0f)
        engine.releaseHeldBySustain(zoneChannels(channel));

      mpeInstrument.processNextMidiEvent(juce::MidiMessage::controllerEvent(
          channel, 64, depth > 0.0f ? 127 : 0));
      return;
    }

    // Kept so the held notes can be bent again when BEND moves.
    if (m.isPitchWheel() && m.getChannel() == 1)
      mpeMasterBend = juce::MPEValue::from14BitInt(m.getPitchWheelValue());

    // With MPE on, the parser takes notes, bend, pressure, the pedal and the
    // layout messages. An ordinary keyboard on the master channel still plays.
    mpeInstrument.processNextMidiEvent(m);

    // What the parser leaves alone: the mod wheel, all-sound-off (CC 120) and
    // program changes. All-sound-off also releases the parser's notes.
    if (m.isAllSoundOff())
      mpeInstrument.releaseAllNotes(); // or it goes on holding notes that are
                                       // already gone from the pool

    // An MPE controller sends program changes on a member channel too.
    const bool leftOver = (m.isController() && m.getControllerNumber() == 1) ||
                          m.isAllSoundOff() || m.isProgramChange();

    if (!leftOver)
      return;
  }

  handleOrdinaryMidiMessage(m);
}

void OvertoniumProcessor::followPedal(const juce::MidiMessage &m) noexcept {
  const auto channel = juce::jlimit(0, 31, m.getChannel());
  const auto bit = 1u << (unsigned)channel;

  if (m.isController() && m.getControllerNumber() == 64) {
    const auto depth =
        ovt::SynthEngine::sustainDepthFor(m.getControllerValue());
    pedalDepths[(size_t)channel] = depth;

    if (depth > 0.0f)
      pedalChannels |= bit;
    else
      pedalChannels &= ~bit;
  } else if (m.isAllNotesOff() || m.isAllSoundOff()) {
    pedalChannels = 0;
    pedalDepths.fill(0.0f);
  }

  publishPedal();
}

void OvertoniumProcessor::publishPedal() noexcept {
  // The engine reads the pedal for the strings' dampers, and under MPE hears it
  // only through this. The dampers follow the pedal furthest down.
  currentParams.pedalDown = pedalChannels != 0;
  currentParams.pedalDepth =
      *std::max_element(pedalDepths.begin(), pedalDepths.end());
}

uint32_t OvertoniumProcessor::zoneChannels(int masterChannel) const noexcept {
  const auto layout = mpeInstrument.getZoneLayout();
  const auto zone =
      masterChannel == 1 ? layout.getLowerZone() : layout.getUpperZone();
  uint32_t channels = 0;

  for (int channel = 1; channel <= 16; ++channel)
    if (zone.isUsing(channel))
      channels |= 1u << (unsigned)channel;

  return channels;
}

uint32_t OvertoniumProcessor::sustainedZoneChannels() const noexcept {
  uint32_t channels = 0;

  for (const int master : {1, 16})
    if ((pedalChannels & (1u << (unsigned)master)) != 0)
      channels |= zoneChannels(master);

  return channels;
}

void OvertoniumProcessor::publishPlaying() noexcept {
  const auto held = engine.heldExpression();
  const auto range = juce::jmax(1.0f, paramCache.bendRange->load());

  // The meter shows the furthest bend, whether from the wheel or one MPE note.
  auto bend = pitchBendNormalised;
  if (const auto perNote = held.bendSemitones / range;
      std::abs(perNote) > std::abs(bend))
    bend = perNote;

  sustainShown.store(pedalChannels != 0, std::memory_order_relaxed);
  sostenutoShown.store(engine.isSostenutoDown(), std::memory_order_relaxed);
  sustainDepthShown.store(pedalChannels != 0 ? currentParams.pedalDepth : 0.0f,
                          std::memory_order_relaxed);
  bendShown.store(juce::jlimit(-1.0f, 1.0f, bend), std::memory_order_relaxed);
  wheelShown.store(modWheel, std::memory_order_relaxed);

  std::array<juce::uint32, 4> keys{};
  for (size_t note = 0; note < keyDowns.size(); ++note)
    if (keyDowns[note] > 0)
      keys[note / 32] |= 1u << (note % 32);

  for (size_t i = 0; i < keys.size(); ++i)
    keysShown[i].store(keys[i], std::memory_order_relaxed);

  for (size_t note = 0; note < keyDowns.size(); ++note)
    velocityShown[note].store(keyDowns[note] > 0 ? keyVelocities[note] : 0,
                              std::memory_order_relaxed);
  // What the keyboard sends, before Aftertouch from is applied.
  pressureShown.store(
      juce::jlimit(0.0f, 1.0f, juce::jmax(channelPressure, held.pressure)),
      std::memory_order_relaxed);
}

void OvertoniumProcessor::handleOrdinaryMidiMessage(
    const juce::MidiMessage &m) {
  if (m.isNoteOn()) {
    engine.noteOn(m.getNoteNumber(), m.getFloatVelocity(), currentParams);
  } else if (m.isNoteOff()) {
    // The release velocity, or zero for a note-on of velocity zero, which
    // liftFromVelocity reads as neutral.
    engine.noteOff(m.getNoteNumber(), ovt::liftFromVelocity(m.getVelocity()));
  } else if (m.isPitchWheel()) {
    pitchBendNormalised = ((float)m.getPitchWheelValue() - 8192.0f) / 8192.0f;
    currentParams.global.bendSemitones =
        pitchBendNormalised * paramCache.bendRange->load();
  } else if (m.isChannelPressure()) {
    channelPressure = (float)m.getChannelPressureValue() / 127.0f;
    updateAftertouch();
  } else if (m.isController() && m.getControllerNumber() == 1) {
    // Checked by number so it catches this controller alone, apart from the
    // sustain pedal and the panic messages, which are controllers too.
    modWheel = (float)m.getControllerValue() / 127.0f;
    updateAftertouch();
  } else if (m.isAftertouch()) {
    engine.setPolyPressure(m.getNoteNumber(),
                           (float)m.getAfterTouchValue() / 127.0f);
  } else if (m.isController() && m.getControllerNumber() == 64) {
    // How far down, for half-pedalling.
    engine.setSustainDepth(
        ovt::SynthEngine::sustainDepthFor(m.getControllerValue()));
  } else if (m.isSostenutoPedalOn()) {
    engine.setSostenutoPedal(true);
  } else if (m.isSostenutoPedalOff()) {
    engine.setSostenutoPedal(false);
  } else if (m.isAllNotesOff()) {
    engine.allNotesOff();
  } else if (m.isAllSoundOff()) {
    engine.allSoundOff();
    // The mod wheel is left alone, since it is a physical position.
    channelPressure = 0.0f;
    updateAftertouch();
  } else if (m.isProgramChange()) {
    // Stored for the timer to load, since loading a preset belongs on the
    // message thread. Range checked where the preset list is read.
    pendingProgram.store(m.getProgramChangeNumber(), std::memory_order_relaxed);
  }
}

void OvertoniumProcessor::timerCallback() {
  applyPendingProgramChange();
  reportLatency();

  if (forgetEditsPending.exchange(false))
    forgetEdits();
}

int OvertoniumProcessor::latencyAtThisRate() const {
  return ovt::BusDrive::kLatency +
         dm::OutputStage::latencySamples(hostRate,
                                         paramCache.lookahead->load() > 0.5f,
                                         ovt::SynthEngine::kAliasFreeCurves);
}

void OvertoniumProcessor::reportLatency() {
  // Polled on the timer. A parameter listener could fire on the audio thread,
  // and telling a host its latency changed from there can deadlock it.
  // setLatencySamples only notifies the host on a change.
  const auto wanted = latencyAtThisRate();

  if (wanted != getLatencySamples())
    setLatencySamples(wanted);
}

void OvertoniumProcessor::applyPendingProgramChange() {
  const int index = pendingProgram.exchange(-1, std::memory_order_relaxed);

  if (index < 0)
    return;

  // Through applyFactoryPreset, so a program change reloads the preset even
  // when it is already current, and the host's preset menu follows.
  // setCurrentProgram skips a preset that is already current.
  applyFactoryPreset(index);
  forgetEditsAfterProgramChange();
}

void OvertoniumProcessor::queueKeyboardMessage(int status, int data1,
                                               int data2) {
  const auto write = keyboardQueue.write(1);

  if (write.blockSize1 > 0)
    keyboardMessages[(size_t)write.startIndex1] = {
        (juce::uint8)status, (juce::uint8)juce::jlimit(0, 127, data1),
        (juce::uint8)juce::jlimit(0, 127, data2)};
}

void OvertoniumProcessor::queueKeyboardNote(int note, int velocity) {
  // A note-off of its own, rather than a note-on of velocity zero, since MPE
  // reads a note-off's velocity.
  if (velocity > 0)
    queueKeyboardMessage(0x90, note, juce::jlimit(1, 127, velocity));
  else
    queueKeyboardMessage(0x80, note, 0);
}

void OvertoniumProcessor::queueKeyboardBend(float bend) {
  const auto value = juce::jlimit(
      0, 16383,
      (int)std::lround(8192.0f + juce::jlimit(-1.0f, 1.0f, bend) *
                                     (bend < 0.0f ? 8192.0f : 8191.0f)));
  queueKeyboardMessage(0xe0, value & 0x7f, value >> 7);
}

void OvertoniumProcessor::queueKeyboardWheel(float wheel) {
  queueKeyboardMessage(0xb0, 1,
                       (int)std::lround(juce::jlimit(0.0f, 1.0f, wheel) * 127));
}

void OvertoniumProcessor::queueKeyboardPressure(float pressure) {
  queueKeyboardMessage(
      0xd0, (int)std::lround(juce::jlimit(0.0f, 1.0f, pressure) * 127), 0);
}

void OvertoniumProcessor::playKeyboardNotes(bool startNotes) {
  const auto read = keyboardQueue.read(keyboardQueue.getNumReady());

  const auto play = [this, startNotes](int start, int size) {
    for (int i = start; i < start + size; ++i) {
      const auto &k = keyboardMessages[(size_t)i];
      const auto m = (k.status & 0xf0) == 0xd0
                         ? juce::MidiMessage(k.status, k.data1)
                         : juce::MidiMessage(k.status, k.data1, k.data2);

      if (startNotes || !m.isNoteOn())
        handleMidiMessage(m);
    }
  };

  play(read.startIndex1, read.blockSize1);
  play(read.startIndex2, read.blockSize2);
}

void OvertoniumProcessor::followKeys(const juce::MidiMessage &m) noexcept {
  if (m.isNoteOn()) {
    auto &downs = keyDowns[(size_t)m.getNoteNumber()];
    downs = (juce::uint8)juce::jmin(255, downs + 1);
    keyVelocities[(size_t)m.getNoteNumber()] =
        (juce::uint8)juce::jlimit(1, 127, (int)m.getVelocity());
  } else if (m.isNoteOff()) {
    auto &downs = keyDowns[(size_t)m.getNoteNumber()];
    downs = (juce::uint8)juce::jmax(0, downs - 1);
  } else if (m.isAllNotesOff() || m.isAllSoundOff() ||
             m.isResetAllControllers()) {
    keyDowns.fill(0);
  }
}

void OvertoniumProcessor::renderSegment(int scratchOffset, int numSamples) {
  if (numSamples <= 0)
    return;

  engine.render(scratch.getWritePointer(0, scratchOffset),
                scratch.getWritePointer(1, scratchOffset), numSamples,
                currentParams);
}

void OvertoniumProcessor::followHostTempo() {
  const auto plain = [](const juce::Optional<double> &value) {
    return value.hasValue() ? std::optional<double>(*value) : std::nullopt;
  };

  ovt::tempo::Transport transport;

  if (auto *head = getPlayHead())
    if (const auto position = head->getPosition())
      transport = ovt::tempo::transportFrom(plain(position->getBpm()),
                                            plain(position->getPpqPosition()),
                                            position->getIsPlaying());

  hostBpm.store(transport.bpm);
  ovt::tempo::follow(currentParams, transport.bpm);
  engine.setTransport(transport.beats, transport.playing);
}

void OvertoniumProcessor::processBlock(juce::AudioBuffer<float> &buffer,
                                       juce::MidiBuffer &midi) {
  juce::ScopedNoDenormals noDenormals;

  const int numSamples = buffer.getNumSamples();

  if (numSamples <= 0)
    return;

  if (const auto on = mpeIsOn(); on != mpeWasOn)
    setMpeEnabled(on);

  followMpeBendRange();

  paramCache.snapshot(currentParams, pitchBendNormalised);
  followHostTempo();
  followMtsMaster();
  publishPedal();
  updateAftertouch();
  engine.setPolyphony(paramCache.polyphonyValue());
  engine.setLegato(paramCache.legatoValue());

  // At the start of the block, since the computer keyboard has no timestamps
  // to place a note by.
  playKeyboardNotes();

  // A host may send a bigger block than promised. Growing the scratch would
  // allocate on the audio thread, so the block is rendered in pieces.
  const auto capacity = juce::jmax(1, scratch.getNumSamples());

  auto event = midi.begin();
  const auto noMoreEvents = midi.end();

  for (int done = 0; done < numSamples;) {
    const auto length = juce::jmin(capacity, numSamples - done);
    const auto chunkEnd = done + length;
    const bool lastChunk = chunkEnd >= numSamples;

    // Render in segments split on MIDI timestamps so note timing is sample
    // accurate.
    auto position = done;

    while (event != noMoreEvents) {
      const auto metadata = *event;
      const auto at = juce::jlimit(0, numSamples, metadata.samplePosition);

      // Events past this piece wait for the next one, except on the last piece.
      if (at >= chunkEnd && !lastChunk)
        break;

      // Clamped against `position` so out-of-order timestamps always render
      // forwards.
      const auto eventTime = juce::jlimit(position, chunkEnd, at);

      renderSegment(position - done, eventTime - position);
      position = eventTime;

      handleMidiMessage(metadata.getMessage());
      ++event;
    }

    renderSegment(position - done, chunkEnd - position);

    // ---- write the mix out --------------------------------------------------
    //
    // Channel indices are bounds-checked here. getBusBuffer can point past the
    // end of a buffer a host made too short.
    const int available = buffer.getNumChannels();
    const auto *left = scratch.getReadPointer(0);
    const auto *right = scratch.getReadPointer(1);

    const auto channelOf = [this, available](int channel) {
      const int index = getChannelIndexInProcessBlockBuffer(false, 0, channel);
      return index >= 0 && index < available ? index : -1;
    };

    const int mainChannels = juce::jmax(0, getChannelCountOfBus(false, 0));

    if (mainChannels == 1) {
      if (const int ch = channelOf(0); ch >= 0) {
        auto *dest = buffer.getWritePointer(ch, done);
        for (int n = 0; n < length; ++n)
          dest[n] = 0.5f * (left[n] + right[n]);
      }
    } else if (mainChannels >= 2) {
      if (const int ch = channelOf(0); ch >= 0)
        buffer.copyFrom(ch, done, left, length);

      if (const int ch = channelOf(1); ch >= 0)
        buffer.copyFrom(ch, done, right, length);
    }

    done = chunkEnd;
  }

  activeVoices.store(engine.getActiveVoiceCount());
  publishPlaying();
}

void OvertoniumProcessor::processBlockBypassed(juce::AudioBuffer<float> &buffer,
                                               juce::MidiBuffer &midi) {
  juce::ScopedNoDenormals noDenormals;

  if (const auto on = mpeIsOn(); on != mpeWasOn)
    setMpeEnabled(on);

  followMpeBendRange();

  // Note-offs, the pedals, bend and the controllers all go through as usual.
  // Only a note-on is dropped, so a key let go during the bypass releases its
  // note, and a key pressed during it plays nothing.
  playKeyboardNotes(false);

  for (const auto metadata : midi) {
    const auto m = metadata.getMessage();

    if (!m.isNoteOn())
      handleMidiMessage(m);
  }

  // A synthesizer has no input to pass through, so a bypassed block is
  // silent.
  buffer.clear();

  publishPlaying();
}

int OvertoniumProcessor::getNumPrograms() {
  // More than one program on the Audio Unit only, where Logic and GarageBand
  // read factory presets this way. On VST3 a program count above one makes
  // JUCE publish an automatable Program parameter, which would change the
  // parameter set of released versions and fail pluginval's state test.
  return wrapperType == wrapperType_AudioUnit ? ovt::presets::names().size()
                                              : 1;
}

const juce::String OvertoniumProcessor::getProgramName(int index) {
  const auto all = ovt::presets::names();

  // A host may ask about a stale cached index.
  return juce::isPositiveAndBelow(index, all.size()) ? all[index]
                                                     : juce::String();
}

void OvertoniumProcessor::setCurrentProgram(int index) {
  // Hosts call this on their own, including while restoring a session with the
  // user's edits to that preset, so the same index is ignored. The exception is
  // a new instance, which reports program 0 before loading it.
  if (index == currentProgram && programApplied)
    return;

  applyFactoryPreset(index);
  forgetEditsAfterProgramChange();
}

void OvertoniumProcessor::forgetEditsAfterProgramChange() {
  // A program change from the host or over MIDI is left out of the history,
  // so the history belongs to the patch it replaced, as after a restore.
  // Undoing a step from it would write that patch's values into this one.
  if (juce::MessageManager::existsAndIsCurrentThread())
    forgetEdits();
  else
    forgetEditsPending.store(true);
}

void OvertoniumProcessor::applyFactoryPreset(int index) {
  // Against the number of presets. getNumPrograms is 1 outside the Audio Unit.
  if (!juce::isPositiveAndBelow(index, ovt::presets::names().size()))
    return;

  currentProgram = index;
  programApplied = true;

  {
    // Scoped tightly so the lock is released before the preset load. See
    // stateLock.
    const juce::ScopedLock sl(sessionLock);
    loadedPresetName = ovt::presets::names()[index];
  }

  ovt::presets::apply(apvts, index);

  // Factory presets keep every macro off Selected, so their channels are
  // cleared.
  for (auto &mask : paramCache.macroChannels)
    mask.store(0);

  // So the host's preset display follows a change made from the plugin's menu.
  updateHostDisplay(
      juce::AudioProcessorListener::ChangeDetails{}.withProgramChanged(true));
}

void OvertoniumProcessor::setLoadedPresetName(const juce::String &name) {
  {
    const juce::ScopedLock sl(sessionLock);
    loadedPresetName = name;
  }

  // A user preset sits outside the factory programs, so a repeat program change
  // from the host has to leave it in place.
  programApplied = true;
}

/// The property the current program travels under, named to stay clear of every
/// parameter id in the same tree.
static const juce::Identifier kCurrentProgramProperty{"overtoniumProgram"};

/// The loaded preset's name, saved separately since only factory presets have a
/// program index.
static const juce::Identifier kPresetNameProperty{"overtoniumPresetName"};

/// Where a macro on Selected keeps its channels in the session, one property
/// per macro holding the harmonic numbers, as the LINK selection is kept.
static juce::Identifier macroChannelsProperty(int macro) {
  return juce::Identifier("overtoniumMacro" + juce::String(macro + 1) +
                          "Channels");
}

juce::String OvertoniumProcessor::loadScale(const juce::String &text,
                                            const juce::String &name) {
  const auto reading = ovt::scala::read(text);

  if (!reading.table.has_value())
    return reading.error;

  {
    const juce::ScopedLock sl(sessionLock);
    scaleText = text;
    scaleNameHeld = name.isNotEmpty() ? name : juce::String("Scala file");
  }

  paramCache.publishScale(*reading.table);

  // The switch is the undoable part. The file stays loaded, as a temperament
  // stays chosen in the list, so undo goes back to the temperament before it.
  recordEdit("Load Scala file", [this] {
    auto *temperament = apvts.getParameter(ovt::params::temperamentId);
    ovt::params::setAsOneStep(
        temperament,
        temperament->convertTo0to1((float)(int)ovt::Temperament::Scala));
  });

  return {};
}

ovt::ScaleTable OvertoniumProcessor::scaleTable() const {
  ovt::ScaleTable table;

  for (size_t i = 0; i < table.cents.size(); ++i)
    table.cents[i] = paramCache.scaleCents[i].load();
  table.periodCents = paramCache.scalePeriod.load();
  table.size =
      juce::jlimit(1, ovt::ScaleTable::kMaxNotes, paramCache.scaleSize.load());

  return table;
}

bool OvertoniumProcessor::mtsLibraryFound() const {
  return mts != nullptr && mts->libraryFound();
}

bool OvertoniumProcessor::followingMts() const {
  return mts != nullptr && paramCache.mtsFollowValue() && mts->hasMaster();
}

juce::String OvertoniumProcessor::mtsScaleName() const {
  return mts != nullptr ? mts->scaleName() : juce::String();
}

double OvertoniumProcessor::mtsFrequency(int midiNote) const {
  return mts != nullptr && mts->hasMaster() ? mts->frequency(midiNote) : 0.0;
}

void OvertoniumProcessor::useMtsConnection(
    std::unique_ptr<ovt::mts::Connection> connection) {
  mts = std::move(connection);
}

void OvertoniumProcessor::followMtsMaster() noexcept {
  auto &keys = currentParams.global.keys;
  keys.active = followingMts();

  if (!keys.active)
    return;

  // Read every block, so a note struck after the master changes its tuning
  // takes the new one. A key the master gives an unusable pitch plays as equal
  // temperament on 440 Hz, which is what MTS-ESP measures from.
  for (int note = 0; note < 128; ++note) {
    const auto hz = mts->frequency(note);
    keys.hz[(size_t)note] = std::isfinite(hz) && hz > 0.0
                                ? hz
                                : 440.0 * std::exp2((double)(note - 69) / 12.0);
  }
}

void OvertoniumProcessor::getStateInformation(juce::MemoryBlock &destData) {
  // Held across the copy and the two session properties only. The editor
  // writes onto this tree from the message thread and a host may call this
  // from any thread. See stateLock.
  auto state = [this] {
    const juce::ScopedLock sl(sessionLock);

    auto copy = apvts.copyState();
    copy.setProperty(kCurrentProgramProperty, currentProgram.load(), nullptr);
    copy.setProperty(kPresetNameProperty, loadedPresetName, nullptr);

    // Cleared when there is none, since a restored tree may still carry one.
    if (scaleText.isNotEmpty()) {
      copy.setProperty(ovt::scala::kTextProperty, scaleText, nullptr);
      copy.setProperty(ovt::scala::kNameProperty, scaleNameHeld, nullptr);
    } else {
      copy.removeProperty(ovt::scala::kTextProperty, nullptr);
      copy.removeProperty(ovt::scala::kNameProperty, nullptr);
    }

    return copy;
  }();

  // Cleared when empty, since a restored tree may still carry an old list.
  for (int m = 0; m < ovt::params::kNumMacros; ++m) {
    const auto mask = paramCache.macroChannels[(size_t)m].load();

    if (mask != 0)
      state.setProperty(macroChannelsProperty(m),
                        ovt::params::channelListText(mask), nullptr);
    else
      state.removeProperty(macroChannelsProperty(m), nullptr);
  }

  // MIDI Learn bindings are saved with the session, since they describe the
  // user's hardware and belong to the setup.
  state.removeChild(state.getChildWithName(ovt::MidiLearn::kTreeType), nullptr);
  state.appendChild(midiLearn.toTree(), nullptr);

  if (auto xml = state.createXml())
    copyXmlToBinary(*xml, destData);
}

void OvertoniumProcessor::setStateInformation(const void *data,
                                              int sizeInBytes) {
  if (auto xml = getXmlFromBinary(data, sizeInBytes)) {
    if (xml->hasTagName(apvts.state.getType())) {
      auto tree = juce::ValueTree::fromXml(*xml);

      // A NaN value, from a corrupted or hand edited file, is
      // put back to the default before anything reads it. NaN is the one value
      // the range clamps let through, and replaceState hands it straight to
      // the parameters, where a block rendered in between would carry it into
      // the feedback in the effects.
      for (auto child : tree)
        if (child.hasProperty("value") &&
            !std::isfinite((double)child.getProperty("value")))
          if (auto *ranged = dynamic_cast<juce::RangedAudioParameter *>(
                  apvts.getParameter(child.getProperty("id").toString())))
            child.setProperty(
                "value", ranged->convertFrom0to1(ranged->getDefaultValue()),
                nullptr);

      // Read before replaceState, so the host's own program restore finds the
      // program already set. Defaults to the first preset when absent.
      const int saved = tree.getProperty(kCurrentProgramProperty, 0);

      // The parameters missing from this state, found before replaceState,
      // which adds an entry for each of them to this same tree. See
      // params::valueInOlderFiles.
      std::vector<std::pair<juce::RangedAudioParameter *, float>> older;

      // And those that take another parameter's value instead, read once the
      // state is in. See params::sourceInOlderFiles.
      std::vector<std::pair<juce::RangedAudioParameter *, juce::String>> copied;

      for (auto *parameter : getParameters())
        if (auto *ranged =
                dynamic_cast<juce::RangedAudioParameter *>(parameter))
          if (!tree.getChildWithProperty("id", ranged->paramID).isValid()) {
            if (const auto value =
                    ovt::params::valueInOlderFiles(ranged->paramID))
              older.emplace_back(ranged, *value);

            if (const auto source =
                    ovt::params::sourceInOlderFiles(ranged->paramID);
                source.isNotEmpty())
              copied.emplace_back(ranged, source);
          }

      {
        // Everything here that getStateInformation reads, changed under the
        // same lock. See stateLock.
        const juce::ScopedLock sl(sessionLock);

        loadedPresetName =
            tree.getProperty(kPresetNameProperty, juce::String());

        // A session from before Scala files, or one saved with no file loaded,
        // restores to an empty one.
        scaleText = tree.getProperty(ovt::scala::kTextProperty).toString();
        scaleNameHeld =
            scaleText.isNotEmpty()
                ? tree.getProperty(ovt::scala::kNameProperty).toString()
                : juce::String();
        paramCache.publishScale(ovt::scala::tableIn(tree));

        // The program is found by name first, since adding a factory preset
        // shifts the indices of the ones after it. Any other name keeps the
        // saved index.
        const auto known = ovt::presets::names().indexOf(loadedPresetName);

        currentProgram =
            known >= 0 ? known
            : juce::isPositiveAndBelow(saved, ovt::presets::names().size())
                ? saved
                : 0;

        // Whatever was restored, a host program change to the same index leaves
        // it in place.
        programApplied = true;

        apvts.replaceState(tree);
      }

      // After replaceState, so bindings resolve against this session's
      // parameters.
      midiLearn.fromTree(tree.getChildWithName(ovt::MidiLearn::kTreeType),
                         *this);

      // A macro reaches only its saved channels.
      for (int m = 0; m < ovt::params::kNumMacros; ++m)
        paramCache.macroChannels[(size_t)m].store(ovt::params::channelListMask(
            tree.getProperty(macroChannelsProperty(m)).toString()));

      // A session saved before a parameter existed gets the value it was made
      // with, where that differs from the parameter's default.
      for (const auto &entry : older)
        entry.first->setValueNotifyingHost(
            entry.first->convertTo0to1(entry.second));

      for (const auto &entry : copied)
        if (auto *source = dynamic_cast<juce::RangedAudioParameter *>(
                apvts.getParameter(entry.second)))
          entry.first->setValueNotifyingHost(entry.first->convertTo0to1(
              source->convertFrom0to1(source->getValue())));

      // The history belongs to the patch that was just replaced. The undo
      // manager is single-threaded, so a restore on another thread leaves it to
      // the timer.
      if (juce::MessageManager::existsAndIsCurrentThread())
        forgetEdits();
      else
        forgetEditsPending.store(true);
    }
  }
}

juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() {
  return new OvertoniumProcessor();
}
