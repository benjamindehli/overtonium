#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "MidiLearn.h"
#include "MtsEsp.h"
#include "PluginParameters.h"
#include "UpdateCheck.h"
#include "dsp/SynthEngine.h"

// juce_add_plugin defines this for the plugin targets. The headless integration
// test builds the same sources as a console app, where it is undefined.
#ifndef JucePlugin_Name
#define JucePlugin_Name "Overtonium"
#endif

class OvertoniumProcessor : public juce::AudioProcessor,
                            private juce::MPEInstrument::Listener,
                            private juce::Timer,
                            private juce::AudioProcessorListener {
public:
  OvertoniumProcessor();
  ~OvertoniumProcessor() override;

  void prepareToPlay(double sampleRate,
                     int maximumExpectedSamplesPerBlock) override;
  void releaseResources() override;
  bool isBusesLayoutSupported(const BusesLayout &layouts) const override;
  void processBlock(juce::AudioBuffer<float> &buffer,
                    juce::MidiBuffer &midi) override;

  /// Keeps the base overloads visible, so a double-precision call reaches the
  /// base class. A derived overload would otherwise hide it.
  using juce::AudioProcessor::processBlock;

  /// While the host bypasses the plugin it stays silent, but it still takes
  /// everything that lets go of a note, so nothing is left holding when the
  /// bypass ends. New notes are dropped.
  void processBlockBypassed(juce::AudioBuffer<float> &buffer,
                            juce::MidiBuffer &midi) override;

  using juce::AudioProcessor::processBlockBypassed;

  /// Defined in PluginEditor.cpp so this translation unit stays free of GUI
  /// dependencies.
  juce::AudioProcessorEditor *createEditor() override;
  bool hasEditor() const override { return true; }

  const juce::String getName() const override { return JucePlugin_Name; }

  bool acceptsMidi() const override { return true; }

  /// Read by the AU, AUv3 and VST2 wrappers. Follows the MPE setting, so a
  /// host only reconfigures for MPE once it has been asked for.
  bool supportsMPE() const override { return mpeIsOn(); }
  bool producesMidi() const override { return false; }
  bool isMidiEffect() const override { return false; }
  double getTailLengthSeconds() const override;

  // The factory presets, exposed to the host's own preset menu. Names are
  // fixed, so changeProgramName ignores the call.
  int getNumPrograms() override;
  int getCurrentProgram() override { return currentProgram.load(); }
  void setCurrentProgram(int index) override;
  const juce::String getProgramName(int index) override;
  void changeProgramName(int, const juce::String &) override {}

  /// Loads a factory preset and records it as the current program, even if it
  /// already was, so choosing the current preset from the menu reloads it.
  void applyFactoryPreset(int index);

  /// Loads whatever a MIDI program change has asked for since the last call.
  /// Driven by this class's timer, and public so a test can call it directly,
  /// outside a message loop.
  void applyPendingProgramChange();

  void getStateInformation(juce::MemoryBlock &destData) override;
  void setStateInformation(const void *data, int sizeInBytes) override;

  /// A note from the computer keyboard or the on-screen keyboard, played at
  /// the start of the next block as if it came in on MIDI channel one. A
  /// velocity of zero ends the note. Called from the message thread only, as
  /// are the three below. A message that finds the queue full is dropped.
  void queueKeyboardNote(int note, int velocity);

  /// The on-screen pitch bend, -1 to 1 against the BEND range.
  void queueKeyboardBend(float bend);

  /// The on-screen mod wheel and pressure, 0 to 1.
  void queueKeyboardWheel(float wheel);
  void queueKeyboardPressure(float pressure);

  /// Whether a key is held down, by any controller or by the computer or
  /// on-screen keyboard, as of the last block. A sustain pedal holding a note
  /// after its key is up leaves the key up. Polled by the editor.
  bool isKeyHeld(int note) const noexcept {
    return note >= 0 && note < 128 &&
           (keysShown[(size_t)(note / 32)].load(std::memory_order_relaxed) &
            (1u << (note % 32))) != 0;
  }

  /// How hard a held key was played, 1 to 127, or nought for a key that is
  /// up, as of the last block. The velocity of its latest note-on. Polled by
  /// the editor.
  int keyVelocity(int note) const noexcept {
    return note >= 0 && note < 128
               ? velocityShown[(size_t)note].load(std::memory_order_relaxed)
               : 0;
  }

  /// Polled by the editor for the voice-count readout.
  int getActiveVoiceCount() const noexcept { return activeVoices.load(); }

  /// Polled by the editor for the Playing bar. Each is published at the end of
  /// every block.
  ///
  /// Whether a sustain pedal is down on any channel.
  bool isSustainDown() const noexcept { return sustainShown.load(); }

  /// How far down the sustain pedal furthest down is, nought to one.
  float getSustainDepth() const noexcept { return sustainDepthShown.load(); }

  /// Whether the sostenuto pedal is down, on any channel when MPE is off and on
  /// a zone's master channel when it is on.
  bool isSostenutoDown() const noexcept { return sostenutoShown.load(); }

  /// The pitch wheel, or the widest bend on any key held under MPE, from -1 to
  /// 1 against the BEND range.
  float getBendPosition() const noexcept { return bendShown.load(); }

  /// The mod wheel, 0 to 1.
  float getWheelPosition() const noexcept { return wheelShown.load(); }

  /// Channel pressure, or the strongest pressure on any held key, whichever is
  /// higher, 0 to 1. What the keyboard sends, whatever Aftertouch from is set
  /// to.
  float getPressurePosition() const noexcept { return pressureShown.load(); }

  /// Polled by the editor to drive the per-channel meters.
  float getPartialLevel(int index0) const noexcept {
    return engine.getPartialLevel(index0);
  }

  /// Polled by the editor to drive the noise channel meter.
  float getNoiseLevel() const noexcept { return engine.getNoiseLevel(); }

  /// Polled by the editor to drive the lamps between the knob groups. Taken
  /// from the loudest voice on that partial, as the meter is.
  float getPartialEnvelope(int index0) const noexcept {
    return engine.getPartialEnvelope(index0);
  }

  float getPartialTremolo(int index0) const noexcept {
    return engine.getPartialTremolo(index0);
  }

  /// The held chord as the Adaptive temperament last settled it, for the
  /// Tuning bar's readouts. Returns true and fills @p out when it has been
  /// settled again since the last call. Lock free. From the message thread
  /// only.
  bool readAdaptiveSnapshot(ovt::AdaptiveSnapshot &out) noexcept {
    return engine.readAdaptiveSnapshot(out);
  }

  /// Where a note held by its key or a pedal is sounding, before any bend or
  /// glide, or zero once it is released. For the tests, from the thread that
  /// renders.
  double frequencyOfNote(int note) const noexcept {
    return engine.frequencyOfNote(note);
  }

  float getPartialPitch(int index0) const noexcept {
    return engine.getPartialPitch(index0);
  }

  float getPartialVelocity(int index0) const noexcept {
    return engine.getPartialVelocity(index0);
  }

  float getPartialPressure(int index0) const noexcept {
    return engine.getPartialPressure(index0);
  }

  float getNoiseEnvelope() const noexcept { return engine.getNoiseEnvelope(); }
  float getNoiseTremolo() const noexcept { return engine.getNoiseTremolo(); }
  float getNoiseVelocity() const noexcept { return engine.getNoiseVelocity(); }
  float getNoisePressure() const noexcept { return engine.getNoisePressure(); }

  float getPartialKeyboard(int index0) const noexcept {
    return engine.getPartialKeyboard(index0);
  }

  float getNoiseKeyboard() const noexcept { return engine.getNoiseKeyboard(); }

  /// Polled by the editor to drive the output meter.
  float getOutputLevelLeft() const noexcept {
    return engine.getOutputLevelLeft();
  }

  float getOutputLevelRight() const noexcept {
    return engine.getOutputLevelRight();
  }

  /// The edit history. Declared before the APVTS, which is built beside it.
  ///
  /// Kept apart from the value tree, since a tree with an undo manager records
  /// every write, automation included. Only what a person did goes in here. See
  /// recordEdit.
  juce::UndoManager undoManager{30 * 1024 * 1024};

  juce::AudioProcessorValueTreeState apvts;

  juce::UndoManager &undo() { return undoManager; }

  /// Runs `change` and puts whatever it moved into the history as one step.
  ///
  /// For edits larger than one gesture on one control, such as loading a
  /// preset. Gestures are recorded on their own, see
  /// audioProcessorParameterChangeGestureBegin. A program change from MIDI
  /// bypasses this, so it stays out of the history.
  void recordEdit(const juce::String &name,
                  const std::function<void()> &change);

  /// Called by the window as it closes. A window closed in the middle of a drag
  /// leaves its gesture open, which would keep every later edit out of the
  /// history, so this closes it and keeps what the drag had moved as its step.
  void windowClosing();

  /// The update check. Owned here so a closing window only asks the fetch to
  /// stop and returns at once. An editor that owned it would wait on the
  /// network.
  ovt::UpdateCheck &updates() noexcept { return updateCheck; }

  /// Which controller moves which control. Edited from the editor's menus and
  /// used here as messages arrive. See ovt::MidiLearn for the thread rules.
  ovt::MidiLearn midiLearn;

  /// The name of what is loaded, for the editor to show and the state to carry.
  /// Held here so it outlives the editor. Empty until something is loaded.
  juce::String presetName() const {
    // By value, under the lock, since a host thread restoring a session may
    // write this while the window reads it.
    const juce::ScopedLock sl(sessionLock);
    return loadedPresetName;
  }

  /// For a preset of your own, which is found by name, since only factory
  /// presets have a program index.
  void setLoadedPresetName(const juce::String &name);

  /// Reads a Scala file's text and makes it the tuning Temperament::Scala
  /// plays, then switches the temperament to it as one undo step. The tuning
  /// belongs to the session, like the temperament, so presets leave it out of
  /// what they save and load. Message thread.
  ///
  /// @param name  what the menus call it, usually the file's name
  /// @returns why the text is unusable, or empty when it was loaded
  juce::String loadScale(const juce::String &text, const juce::String &name);

  /// The name of the Scala file the session holds, empty when none.
  juce::String scaleName() const {
    const juce::ScopedLock sl(sessionLock);
    return scaleNameHeld;
  }

  /// The tuning Temperament::Scala plays: the session's Scala file, or equal
  /// temperament when it holds none.
  ovt::ScaleTable scaleTable() const;

  /// Whether the MTS-ESP library is on this computer.
  bool mtsLibraryFound() const;

  /// Whether an MTS-ESP master is tuning the keys now: Follow MTS-ESP is on
  /// and a master is in the project. The temperament is left as it was, and
  /// plays again when this stops being true.
  bool followingMts() const;

  /// The name the master gives its tuning, which may be empty. Message thread.
  juce::String mtsScaleName() const;

  /// The master's frequency for a MIDI key, in Hz, or 0 when no master is
  /// there.
  double mtsFrequency(int midiNote) const;

  /// Replaces the MTS-ESP connection with a stand-in, for the tests. Only while
  /// audio is stopped.
  void useMtsConnection(std::unique_ptr<ovt::mts::Connection>);

  /// What every direct write to apvts.state has to hold, and what the host's
  /// state calls hold while they read or replace it.
  ///
  /// The editor writes non-parameter properties onto the tree from the message
  /// thread, and a host may call getStateInformation from any thread.
  /// juce::ValueTree is single-threaded, and the APVTS lock guards only the
  /// APVTS's own access, so setProperty from outside needs this one. Message
  /// thread and host state calls only, the audio thread leaves it alone.
  juce::CriticalSection &stateLock() noexcept { return sessionLock; }

  /// The same cached atomics the audio thread reads, so the editor can poll
  /// values directly and skip the string lookup the parameter map needs.
  const ovt::params::Cache &parameters() const noexcept { return paramCache; }

  /// The channels each macro on Selected reaches. Held outside the parameter
  /// tree. Written by the macro panel and by a user preset, saved with the
  /// session, and cleared by a factory preset.
  ovt::params::MacroChannels &macroChannels() noexcept {
    return paramCache.macroChannels;
  }

private:
  /// One stereo output. Static because the constructor needs it before there
  /// is an object.
  static BusesProperties buses();

  void handleMidiMessage(const juce::MidiMessage &m);

  /// MIDI handling shared by MPE and ordinary controllers: notes that share one
  /// channel, the wheel, the pedal, the panics.
  void handleOrdinaryMidiMessage(const juce::MidiMessage &m);

  bool mpeIsOn() const noexcept;

  /// Points the MPE parser at a fresh lower zone, or takes it out of use.
  /// Called only when the setting changes, so a controller's own bend range
  /// announcements stay in place.
  void setMpeEnabled(bool on);

  // ---- MPEInstrument::Listener ----------------------------------------------
  void noteAdded(juce::MPENote note) override;
  void notePressureChanged(juce::MPENote note) override;
  void noteTimbreChanged(juce::MPENote note) override;
  void notePitchbendChanged(juce::MPENote note) override;
  void noteReleased(juce::MPENote note) override;
  void noteKeyStateChanged(juce::MPENote note) override;

  /// Folds the channel-wide expression sources into the single value the
  /// per-channel AT amounts read, as the setting says.
  void updateAftertouch();

  /// Handles the work the audio thread hands off: program changes from MIDI,
  /// keeping the reported latency in step with the lookahead switch, and
  /// emptying the history after a restore made on another thread.
  void timerCallback() override;

  /// The latency the host should be told at the current rate and settings.
  int latencyAtThisRate() const;

  /// Tells the host the latency if it has changed. Message thread only.
  void reportLatency();

  /// What prepareToPlay was last given.
  double hostRate = 48000.0;

  // ---- juce::AudioProcessorListener ----
  //
  // Listening to itself tells a person's edits from automation: a control opens
  // a gesture before it writes and closes one after, while automation just
  // writes.
  void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor *,
                                                 int index) override;
  void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor *,
                                               int index) override;

  /// Deliberately empty. A parameter change arrives the same from a person and
  /// from automation, and automation must stay out of the history.
  void audioProcessorParameterChanged(juce::AudioProcessor *, int,
                                      float) override {}

  /// Likewise empty. Programs and latency sit outside the edit history.
  void audioProcessorChanged(
      juce::AudioProcessor *,
      const juce::AudioProcessorListener::ChangeDetails &) override {}

  /// Normalised values in parameter order when the edit being recorded began.
  /// Empty between recordings.
  std::vector<float> editBaseline;

  /// Where the channels of the macros on Selected stood, likewise.
  std::array<std::uint32_t, ovt::params::kNumMacros> masksBaseline{};

  /// How many gestures are open. The first takes the baseline and the last
  /// writes the step, so a LINK drag is one step.
  int openGestures = 0;

  /// Set while recordEdit runs its change, so a gesture inside it joins the
  /// recording already running.
  bool recording = false;

  void beginEdit();
  void endEdit(const juce::String &name);

  /// Empties the history and closes any gesture left open. A restored session
  /// is a different patch from the one the history was recorded against, so
  /// undoing into it would write values from before the restore. Message thread
  /// only.
  void forgetEdits();

  /// forgetEdits after a program change from the host or over MIDI, on the
  /// message thread or left to the timer.
  void forgetEditsAfterProgramChange();

  /// Set by a restore on another thread, for the timer to act on.
  std::atomic<bool> forgetEditsPending{false};

  /// Renders into the scratch at an offset from the scratch start, since a
  /// split host block is rendered one piece at a time.
  void renderSegment(int scratchOffset, int numSamples);

  ovt::params::Cache paramCache;
  ovt::SynthEngine engine;
  ovt::SynthParams currentParams;

  /// The engine always writes here first. The host buffer may be mono, stereo
  /// or wider.
  juce::AudioBuffer<float> scratch;

  /// Parses the MPE channel layout and each note's bend and pressure. The voice
  /// pool is this plugin's own.
  juce::MPEInstrument mpeInstrument{juce::MPEZoneLayout{}};

  /// The setting when last checked, so the zone layout is rebuilt only on a
  /// change.
  bool mpeWasOn = false;

  /// The lower zone's master bend range as last given to the parser, and the
  /// latest bend on its master channel. See followMpeBendRange.
  int mpeMasterRange = 0;
  juce::MPEValue mpeMasterBend = juce::MPEValue::centreValue();

  /// The master bend range BEND asks for under MPE, in whole semitones.
  int mpeBendRangeWanted() const noexcept;

  /// Gives the parser a new master bend range when BEND has moved, and bends
  /// the held notes again by it. Audio thread only.
  void followMpeBendRange();

  float pitchBendNormalised = 0.0f;
  float channelPressure = 0.0f;

  /// CC1, held as a position for the engine to read.
  float modWheel = 0.0f;
  std::atomic<int> activeVoices{0};

  /// MIDI from the computer and on-screen keyboards on its way to the audio
  /// thread, one writer and one reader, so neither waits on the other.
  struct KeyboardMessage {
    juce::uint8 status = 0, data1 = 0, data2 = 0;
  };

  juce::AbstractFifo keyboardQueue{256};
  std::array<KeyboardMessage, 256> keyboardMessages{};

  void queueKeyboardMessage(int status, int data1, int data2);

  /// Plays whatever the computer and on-screen keyboards have queued. With
  /// startNotes false the note-ons are dropped and the rest is played. Audio
  /// thread only.
  void playKeyboardNotes(bool startNotes = true);

  /// How many note-ons each key has had without its note-off, over every
  /// channel. Audio thread only.
  std::array<juce::uint8, 128> keyDowns{};

  /// Keeps keyDowns up to date with one message.
  void followKeys(const juce::MidiMessage &) noexcept;

  /// keyDowns as one bit a key, published at the end of every block.
  std::array<std::atomic<juce::uint32>, 4> keysShown{};

  /// Each key's latest note-on velocity. Audio thread only.
  std::array<juce::uint8, 128> keyVelocities{};

  /// keyVelocities for the keys held, nought for the rest, published at the
  /// end of every block.
  std::array<std::atomic<juce::uint8>, 128> velocityShown{};

  /// One bit per MIDI channel whose sustain pedal is down. Tracked here because
  /// with MPE on the parser takes the pedal and keeps it from the engine.
  uint32_t pedalChannels = 0;

  /// How far down each channel's sustain pedal is, nought to one.
  std::array<float, 32> pedalDepths{};

  /// Hands the engine the pedal furthest down, for the strings' dampers.
  void publishPedal() noexcept;

  void followPedal(const juce::MidiMessage &) noexcept;

  /// Under MPE, the channels of every zone whose master channel has its
  /// sustain pedal down, or of one zone, one bit per MIDI channel.
  uint32_t sustainedZoneChannels() const noexcept;
  uint32_t zoneChannels(int masterChannel) const noexcept;
  void publishPlaying() noexcept;

  std::atomic<bool> sustainShown{false}, sostenutoShown{false};
  std::atomic<float> sustainDepthShown{0.0f};
  std::atomic<float> bendShown{0.0f}, wheelShown{0.0f}, pressureShown{0.0f};

  /// The factory preset the host believes is loaded. Saved with the state so
  /// restoring a session keeps the program the host already shows.
  ///
  /// Atomic because a host may save state on one thread while restoring on
  /// another.
  std::atomic<int> currentProgram{0};

  /// The factory preset a MIDI program change asked for that is still waiting
  /// to load, or -1.
  ///
  /// Written by the audio thread and read by the timer, since loading a preset
  /// allocates and locks and so has to happen on the message thread. A newer
  /// program change replaces an unread one.
  std::atomic<int> pendingProgram{-1};

  /// Whether currentProgram describes something that was actually loaded. A
  /// new instance reports 0 but sounds like the defaults, so picking preset 0
  /// must still load it. See setCurrentProgram.
  std::atomic<bool> programApplied{false};

  /// The name shown on the preset button. Guarded by stateLock, since
  /// std::atomic needs a trivially copyable type and juce::String has its own
  /// storage.
  juce::String loadedPresetName;

  /// See stateLock. Mutable so presetName can take it.
  mutable juce::CriticalSection sessionLock;

  /// The session's Scala file and its name, empty when it holds none. Under
  /// sessionLock. Written into the state when the host asks for it.
  juce::String scaleText, scaleNameHeld;

  /// Registered with MTS-ESP for as long as the instance lives.
  std::unique_ptr<ovt::mts::Connection> mts = ovt::mts::connect();

  /// Reads the host's tempo, song position and play state, turns the note
  /// values in the block's parameters into rates and a time, and tells the
  /// engine where the song is. 120 BPM when the host sends no tempo. Audio
  /// thread. See ovt::tempo.
  void followHostTempo();

  /// The tempo the last block played at, for getTailLengthSeconds, which the
  /// host asks from its own thread.
  std::atomic<double> hostBpm{120.0};

  /// Fills the block's key table from an MTS-ESP master when Follow MTS-ESP
  /// is on and one is there, and turns it off when not. Audio thread.
  void followMtsMaster() noexcept;

  /// Last, so it is destroyed first and its network thread is joined before
  /// the rest of the instance is torn down.
  ovt::UpdateCheck updateCheck;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OvertoniumProcessor)
};
