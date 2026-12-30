#pragma once

#include <array>
#include <functional>
#include <memory>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "ChannelCopy.h"
#include "ComputerKeys.h"
#include "PluginProcessor.h"
#include "Recording.h"
#include "UI/ChannelStrip.h"
#include "UI/KeyboardBar.h"
#include "UI/KeyboardFocus.h"
#include "UI/LookAndFeel.h"
#include "UI/MacroPanel.h"
#include "UI/NoiseStrip.h"
#include "UI/Notice.h"
#include "UI/OptionBars.h"
#include "UI/TopBar.h"
#include "dsp/Drift.h"

/// Left-hand caption column. Lays out the same rows as a channel strip so every
/// knob in the mixer gets its name once, here, for all 32 channels.
class RowGutter : public juce::Component, public juce::TooltipClient {
public:
  RowGutter();

  /// What the caption under the pointer does. See tooltipAt.
  juce::String getTooltip() override;

  /// What the caption at this point does, from the manual's description of its
  /// row, or empty away from a caption, such as on a folded row. The band under
  /// LEVEL's caption belongs to the fader. Public so a test can ask for any
  /// point directly.
  juce::String tooltipAt(juce::Point<int>) const;

  void paint(juce::Graphics &) override;

  /// Brightens the caption for the row the pointer is on.
  void setHighlightedRow(ovt::ui::Row);

  /// Which sections are folded, so only open rows are drawn and the headings
  /// show which way they point.
  void setCollapsedSections(ovt::ui::SectionMask);

  /// How far the parameters are scrolled. The editor hands the gutter, every
  /// strip and the noise channel the same number so captions stay beside their
  /// knobs. Snapped to a row boundary inside layoutRows.
  void setScroll(int);

  /// Which of the two modulators are shared by all notes. Lights the switch
  /// beside each modulator's shape caption, since a preset can turn it on.
  void setSharedModulators(bool pitch, bool amp);

  /// Fired when one of the shared switches is clicked. The editor owns the
  /// parameter.
  std::function<void()> onPitchInPhaseClicked;
  std::function<void()> onAmpInPhaseClicked;

  /// The two glide switches beside the GLIDE caption: whether a note glides
  /// only legato, and whether every glide takes a fixed time, where the other
  /// setting moves at a fixed rate. Both are part of the patch.
  void setGlideSwitches(bool legato, bool fixedTime);

  /// Fired when one of those switches is clicked. The editor owns the
  /// parameter.
  std::function<void()> onGlideLegatoClicked;
  std::function<void()> onGlideFixedTimeClicked;

  /// The G switch beside the SYNC caption: whether a glide sweeps a synced
  /// partial across its new note's harmonics. Part of the patch.
  void setSyncGlide(bool on);

  /// Fired when the G switch is clicked. The editor owns the parameter.
  std::function<void()> onSyncGlideClicked;

  /// The switch beside each modulator's RATE caption: whether that rate
  /// follows the host's tempo, so the knob picks a note value. Part of the
  /// patch.
  void setTempoSwitches(bool pitch, bool amp);

  /// Fired when one of the tempo switches is clicked. The editor owns the
  /// parameter.
  std::function<void()> onPitchTempoClicked;
  std::function<void()> onAmpTempoClicked;

  /// The dB switch beside the VELOCITY caption: whether every channel's
  /// velocity row works in decibels or on the Classic curve. Part of the patch.
  void setVelocityCurve(bool decibels);

  /// Fired when the dB switch is clicked. The editor owns the parameter, and
  /// converts every channel's amount with it.
  std::function<void()> onVelocityCurveClicked;

  /// Fired when a heading is clicked. The editor owns the fold state, since the
  /// strips are told too.
  std::function<void(ovt::ui::Section)> onSectionToggled;

  /// Fired as the pointer moves over the gutter's own headings, so the editor
  /// can light the matching row on the strips.
  std::function<void(ovt::ui::Row)> onHoverChanged;

  /// Fired when the tool button is clicked, with the button to hang the menu
  /// off.
  std::function<void(juce::Component *)> onLinkClicked;

  /// Which tool the button shows, and the cursor for it.
  void setTool(ovt::ui::PointerTool, ovt::ui::LinkCurve);

  /// Fired when the KEYS button is clicked. The editor opens and closes
  /// the keyboard along the bottom.
  std::function<void()> onKeyboardClicked;

  /// Lights the KEYS button while the keyboard is open.
  void setKeyboardOpen(bool);

  void resized() override;
  void mouseDown(const juce::MouseEvent &) override;
  void mouseMove(const juce::MouseEvent &) override;
  void mouseExit(const juce::MouseEvent &) override;

private:
  ovt::ui::Row highlighted = ovt::ui::kNoRow;
  ovt::ui::SectionMask collapsed = 0;
  int scroll = 0;

  /// Hides a row that has scrolled under the pinned header. See HeaderCap.
  ovt::ui::HeaderCap headerCap;

  void paintHeaderBand(juce::Graphics &);

  /// The tool button, in the empty band above the captions where the strips
  /// carry their channel numbers. One button for the three tools, showing the
  /// cursor. See ui::PointerTool.
  ovt::ui::GlowButton toolButton;

  /// The glide switches, a pair just left of the GLIDE caption. Lit is on.
  ovt::ui::ScreenSwitch glideLegato, glideFixedTime;

  /// The switch just left of the SYNC caption. Lit is a glide sweeping the
  /// sync.
  ovt::ui::ScreenSwitch syncGlide;

  /// The velocity curve switch, just left of the VELOCITY caption. Lit is dB.
  ovt::ui::ScreenSwitch velocityDecibels;

  /// The in-phase switches, one just left of each shape caption. Lit is one
  /// modulator shared by the whole keyboard.
  ovt::ui::ScreenSwitch pitchInPhase, ampInPhase;

  /// The tempo switches, one just left of each rate caption. Lit is the rate
  /// following the host's tempo.
  ovt::ui::ScreenSwitch pitchTempo, ampTempo;

  /// Puts a run of switches right up against a row's caption, or hides them
  /// with it.
  void placeCaps(ovt::ui::Row, std::initializer_list<juce::Component *>,
                 const ovt::ui::RowBounds &, int headerBottom);

  /// Where the KEYS button stands: across the foot of the column, as far from
  /// the bottom as the tool button is from the top.
  juce::Rectangle<int> keyboardButtonBounds(const ovt::ui::RowBounds &) const;

  ovt::ui::PointerTool tool = ovt::ui::PointerTool::Pointer;
  juce::Image toolIcon;

  /// Opens the keyboard along the bottom, standing in the foot of the gutter
  /// under the maker's badge.
  ovt::ui::GlowButton keyboardButton;

  /// The maker's badge, in the empty foot of the gutter.
  std::unique_ptr<juce::Drawable> makersMark{ovt::ui::logoMakersMark()};
};

/// The plugin window: the top bar, the option bars, the mixer of 32 channel
/// strips with the gutter and the noise channel, and the macro panel.
class OvertoniumEditor : public juce::AudioProcessorEditor,
                         public ovt::ui::LinkTarget,
                         public juce::ScrollBar::Listener,
                         public ovt::ui::HoverTarget,
                         private juce::Timer,
                         private juce::ComponentListener {
public:
  explicit OvertoniumEditor(OvertoniumProcessor &);
  ~OvertoniumEditor() override;

  void paint(juce::Graphics &) override;
  void resized() override;

  bool keyPressed(const juce::KeyPress &) override;
  bool keyStateChanged(bool isKeyDown) override;

  /// Whether the computer keyboard plays notes. On in the standalone only,
  /// since in a host the keys are the host's. Public for the tests.
  void setComputerKeysEnabled(bool on);

  /// The keyboard along the bottom, for the tests.
  ovt::ui::KeyboardBar &keyboard() noexcept { return keyboardBar; }

  /// Where Tab, the arrows and F6 take the focus, for the tests.
  ovt::ui::FocusNavigator &focusNavigator() noexcept { return navigator; }

  // ---- ovt::ui::LinkTarget ----
  bool isLinkEnabled() const override;

  /// Brings everything that depends on the LINK settings into step: the
  /// gutter's button, the drag preview glow, and the pointer.
  void syncLinkUi();

  /// Whether a drag across the faders would draw them, either because the
  /// modifier is held or because the tool is latched on. Whether a drag is
  /// under way is a separate question.
  bool drawArmed = false;
  bool shiftHeld = false;
  bool drawLatched = false;

  /// Read on the housekeeping tick. See the body.
  void pollDrawModifier();
  void refreshDrawArmed();

  /// Writes which tool is selected into the session. Both flags the tool is
  /// derived from are written here, and every path that changes either goes
  /// through this.
  void rememberTool();

  /// Whether a drawn drag is under way, as opposed to merely possible.
  bool drawingNow = false;

  /// Where the drawing last reached, so the columns in between can be filled
  /// in.
  juce::Point<int> lastDrawn;

  bool drawStarted(juce::Point<int>) override;
  void drawMovedTo(juce::Point<int>) override;
  void drawEnded() override;

  std::vector<juce::RangedAudioParameter *> faderParameters() const;
  void applyDrawAt(juce::Point<int>);

  /// The channels picked by their numbers, which the Selected scope reaches.
  /// Saved with the session beside LINK's other settings.
  std::array<bool, ovt::kNumHarmonics> selection{};

  /// A selection drag under way: whether it adds or removes, decided by the
  /// channel it began on, and where it last reached.
  bool selectingNow = false;
  bool selectingAdds = true;
  juce::Point<int> lastSelected;

  void selectionStarted(int index0, juce::Point<int>) override;
  void selectionMovedTo(juce::Point<int>) override;
  void selectionEnded() override;

  /// Sets whichever channel's column this point is in, at any height.
  void applySelectionAt(juce::Point<int>);

  /// Hands the selection to the strips, the bar and the session, and updates
  /// the LINK preview.
  void selectionChanged(bool save);
  void clearSelection();
  void linkDragStarted(ovt::ui::Role, int sourceIndex) override;
  void linkValueChanged(ovt::ui::Role, int sourceIndex,
                        float plainValue) override;
  void linkDragEnded(ovt::ui::Role, int sourceIndex) override;

  void showLinkMenu(const juce::String &parameterId) override;
  void showChannelMenu(int channel) override;

  /// Copy and paste for @p channel, as its menu offers them.
  ovt::ui::channelmenu::Offer channelOffer(int channel);

  /// Where a menu that opens under the pointer goes: beside the control
  /// Shift+F10 opened it from, or under the pointer.
  juce::PopupMenu::Options placeMenu(juce::PopupMenu::Options) const;

  /// Copy and paste from a channel's menu, through the system clipboard.
  ///
  /// @param choice  channelmenu::kCopy, kPaste or kPasteSelected
  void chooseChannelItem(int channel, int choice);

  /// Sets one channel, or every selected channel, to a copy, as one undo
  /// step. Public so a test can call it, since the clipboard needs a display.
  ///
  /// @param toSelection  true for every selected channel, false for this one
  void pasteChannel(const ovt::channelcopy::Settings &, int channel,
                    bool toSelection);

  /// Reads a Scala file and loads it as the session's tuning. Public so a
  /// test can call it, since the file chooser needs a window.
  ///
  /// @returns why it is unusable, or empty when it was loaded
  juce::String loadScaleFile(const juce::File &);

  /// What MTS-ESP is doing, for both temperament lists and the Tuning bar.
  ovt::ui::settings::MtsStatus mtsStatus() const;

  /// The MIDI Learn items alone, for controls outside LINK's reach: the bars
  /// and the noise channel.
  void showLearnMenu(const juce::String &parameterId);

  /// Keeps the waiting marker on whichever control MIDI Learn is armed for.
  /// Polled, since the wait ends on the audio thread. See ovt::MidiLearn.
  void followArmedControl();

  /// Gives every control a macro drives that macro's colour. Worked out here
  /// since only the editor sees all eight macros.
  void followMacroTints();

  /// The parameter that carries the marker now, so it can be taken off.
  juce::String armedParameter;
  bool scrollParameters(int delta) override;

  /// A wheel over the gutter or the noise channel, which sit outside the
  /// mixer's viewport, scrolls the parameters too.
  void mouseWheelMove(const juce::MouseEvent &,
                      const juce::MouseWheelDetails &) override;

  void scrollBarMoved(juce::ScrollBar *, double newStart) override;

  // ---- ovt::ui::HoverTarget ----
  void hoverChanged(int stripIndex, ovt::ui::Row) override;
  void columnHoverChanged() override;

  /// Sets the window back to the size that shows all 32 channels. In the
  /// Settings menu beside the zoom. Public so a test can call it.
  void fitAllChannels();

  /// Which of the three tools a drag would use right now, derived from LINK's
  /// switch and whether drawing is armed. Drawing wins.
  ovt::ui::PointerTool currentTool() const;

  /// Sets the flags a chosen tool means. Public so a test can call it.
  void chooseTool(ovt::ui::PointerTool);

  /// Puts this editor's look and feel and its panel colour on the standalone's
  /// window, which otherwise wears JUCE's default style. Public so a test can
  /// hand it a window.
  void dressWindow(juce::DocumentWindow &);

  /// A newer release has been found: SETTINGS lights, and the first time this
  /// release is found a dialog says so. Public for the tests.
  void announceRelease(const juce::String &version, const juce::String &url);

  /// The two questions the update check asks. Public for the tests.
  ovt::ui::Notice &updateNotice() noexcept { return notice; }

  /// Where a click on @p clicked puts the keyboard: the control it landed on,
  /// or the editor for a click beside every control, or on one under MACROS or
  /// a question. Public for the tests, since a window that is not on screen
  /// cannot take the focus.
  juce::Component &keyboardAfterClickOn(juce::Component *clicked);

private:
  void timerCallback() override;

  /// Opens or closes MACROS, as its button in the top bar does.
  void showMacroPanel(bool show);

  /// What a right-click on a macro knob in the Playing bar offers. See
  /// PlayingBar::macroMenu.
  void showMacroMenu(int macro);

  /// Finds the standalone's window, if this is the standalone, and dresses it.
  /// Only in the standalone, since a host owns its own window.
  void dressStandaloneWindow();

  void parentHierarchyChanged() override;

  void setZoom(float newZoom);

  /// The size that shows the whole mixer, at the fold state it is in.
  juce::Rectangle<int> standardSize() const;

  /// Sets the resize limits for a window of the given logical width.
  ///
  /// The height floor follows the width, since the top bar reflows onto more
  /// rows as the window narrows. The width is passed because both callers run
  /// before the new width lands.
  void applyResizeLimits(int forLogicalWidth);

  /// The same, for the width the window has now.
  void applyResizeLimits();
  void applyPreset(int index);

  /// Records the name on the processor and shows it on the button.
  void setPresetName(const juce::String &name);

  /// Folds or unfolds one group of rows across the whole mixer, and takes the
  /// window's height with it.
  void toggleSection(ovt::ui::Section);

  /// Opens or closes one of the two bars under the top bar. The mixer gives up
  /// the height, unless the window is already as short as it can be, in which
  /// case it grows.
  void toggleBar(int bar);

  /// Everything above and below the strips at a width: the top bar, the bars
  /// open under it, and the scroll bar.
  int chromeHeight(int logicalWidth) const;

  /// Hands the current fold state to the gutter and every strip.
  void publishCollapsedSections();

  /// Lights the switch of a modulator shared by all notes. See
  /// RowGutter::setSharedModulators.
  void syncSharedModulators();

  /// Asks once, the first time an editor opens, whether to look for new
  /// versions. The machine sends its first request only after someone has said
  /// yes.
  void offerUpdateCheck();

  /// Starts a check if the setting allows one.
  void maybeCheckForUpdates();

  /// Shows a message asynchronously, leaving the message thread free.
  void complain(const juce::String &title, const juce::String &detail);

  /// Opens the file chooser for "Load Scala file...", and loads what is
  /// picked.
  void chooseScaleFile();

  /// Kept while it is open, since an asynchronous chooser closes when it is
  /// deleted.
  std::unique_ptr<juce::FileChooser> scaleChooser;

  /// Opens the file chooser for "Make a preset from a recording...", reads
  /// what is picked and measures it.
  void chooseRecording();

  /// Sets the channels from what a recording measured, as one undo step, or
  /// says why it gave nothing.
  void useRecording(const ovt::resynthesis::Result &, const juce::String &name);

  std::unique_ptr<juce::FileChooser> recordingChooser;

  /// Measures the recording off the message thread. Its thread reads only its
  /// own copy of the samples, and what it makes comes back through the
  /// message thread, so nothing else here is touched from it.
  ovt::recording::Measurement recordingMeasurement;

  /// Which strips a drag from this one would reach, and by how much. Zero marks
  /// a strip the scope leaves out.
  void gatherLinkWeights(int sourceIndex, ovt::ui::LinkScope,
                         ovt::ui::LinkCurve,
                         std::array<float, ovt::kNumHarmonics> &out) const;

  /// Lights the control LINK is moving, or would move if you grabbed the one
  /// under the pointer.
  void updateLinkGlow();

  /// Marks every channel that modulates another, and lights the numbers of
  /// the channels linked to the one under the pointer. See modulation.
  void updateModulationMarks();

  /// Where each channel takes its modulation from, read with mute and solo.
  ovt::params::Cache::Sources modulation{};

  /// Hands the strips a pointer that says what a drag would do to them.
  void updateLinkCursor();

  /// Everything a LINK drag needs, latched when it begins.
  ///
  /// Offsets are measured from the start, so returning the knob restores
  /// everything exactly, and a drag keeps one rule even when the scope changes
  /// mid-drag.
  struct LinkGesture {
    bool active = false;
    ovt::ui::Role role = ovt::ui::Role::Tune;
    ovt::ui::LinkCurve curve = ovt::ui::LinkCurve::Uniform;
    int source = -1;

    std::array<float, ovt::kNumHarmonics> baseline{};
    std::array<float, ovt::kNumHarmonics>
        weight{}; ///< zero for an unselected channel
    std::array<float, ovt::kNumHarmonics> jitter{}; ///< fixed spread directions

    bool includes(int i) const { return weight[(size_t)i] > 0.0f; }
  };

  LinkGesture linkGesture;

  /// Seeded once on purpose, so each spread differs from the last.
  ovt::Xorshift spreadRandom{0x9e3779b9u};

  /// A channel's parameter for a row, or nullptr for a row with none.
  juce::RangedAudioParameter *oscParameter(ovt::ui::Role, int index) const;

  /// Every channel's parameters, looked up once. The macro tints read all of
  /// them 30 times a second, and a lookup builds the id and searches a map.
  std::array<std::array<juce::RangedAudioParameter *, ovt::ui::kNumRoles>,
             ovt::kNumHarmonics>
      oscParams{};

  /// The processor the base class holds, cast to its real type, so the editor
  /// holds one reference.
  OvertoniumProcessor &plugin() const {
    return static_cast<OvertoniumProcessor &>(processor);
  }

  // Declared first so it outlives every component that borrows it.
  ovt::ui::OvertoniumLookAndFeel lookAndFeel;

  juce::TooltipWindow tooltips{this, 600};

  /// Moves the focus from the keyboard. Declared before the controls, which
  /// hold it as a key listener, so it outlives them.
  ovt::ui::FocusNavigator navigator;

  /// The standalone's window, once dressed. Held so the component listener
  /// can be removed, since a listener is a raw pointer.
  juce::Component::SafePointer<juce::DocumentWindow> standaloneWindow;

  /// Single child holding the whole UI, so zoom is one AffineTransform.
  juce::Component content;
  ovt::ui::TopBar topBar;

  /// Between the top bar and the mixer, each opened by its button in the top
  /// bar. Both start closed.
  ovt::ui::PlayingBar playingBar;
  ovt::ui::TuningBar tuningBar;

  /// The keyboard along the bottom of the window.
  ovt::ui::KeyboardBar keyboardBar;
  RowGutter gutter;
  ovt::ui::NoiseStrip noiseStrip;

  /// Over the mixer when open.
  ovt::ui::MacroPanel macroPanel;

  /// The two questions the update check asks, over everything else.
  ovt::ui::Notice notice;

  /// The mark on the control that has the keyboard focus, over the whole
  /// window while the keyboard is in use.
  ovt::ui::FocusIndicator focusIndicator;

  /// The control the keyboard opened MACROS from, which the focus goes back
  /// to when it closes.
  juce::Component::SafePointer<juce::Component> macroOpener;

  /// The control the keyboard was on when a question took the focus, marked
  /// at the time, which the focus goes back to when it is answered.
  juce::Component::SafePointer<juce::Component> noticeOpener;

  // Declared before the viewport that displays it, so the viewport is
  // destroyed first.
  juce::Component stripsHolder;
  juce::Viewport viewport;

  std::vector<std::unique_ptr<ovt::ui::ChannelStrip>> strips;

  float zoom = 1.0f;

  /// Which groups of rows are folded away. Saved in the state with the window
  /// size and zoom.
  ovt::ui::SectionMask collapsedSections = 0;

  /// Which bars are open, as kPlayingBar, kTuningBar and kKeyboardBar bits.
  /// Remembered with the session, like the fold mask.
  int openBars = 0;

  /// How far the parameters are scrolled, and how far they can be. One number
  /// for the whole mixer so captions stay beside their knobs. The range is
  /// zero when everything fits.
  int scrollY = 0;
  int scrollRange = 0;

  /// The height of the band, recorded by resized() for scrollParameters.
  int scrollBandHeight = 0;

  /// Whether the scroll is being driven by a drag on the bar itself, in which
  /// case the bar is left where the pointer has it.
  bool barIsDriving = false;

  void syncScrollBar();

  /// The vertical scroll bar at the far right, shown only when there is
  /// something to scroll.
  juce::ScrollBar parameterBar{true};

  /// The chrome height the current limits were worked out for.
  /// setResizeLimits resizes too, so resized() and applyResizeLimits call
  /// each other. Reapplying only when this changes stops the loop.
  int limitsChromeHeight = -1;

  /// Counts timer callbacks, so the meters and the housekeeping can each run
  /// at their own fraction of it.
  int tick = 0;

  /// Steps back or forward through the history.
  void stepHistory(bool redo);

  /// The notes held on the computer keyboard, and whether it plays at all.
  ovt::ComputerKeys computerKeys;
  bool computerKeysOn = false;

  /// Hands a note from the computer keyboard to the processor.
  void sendKeyboardNote(int note, int velocity);

  /// Shows the computer keys' octave and velocity on the keyboard bar.
  void showComputerKeys();

  /// Hands the keyboard bar what the instrument is hearing.
  void showKeyboardActivity();

  /// Ends the notes of keys that are up, or of every key once the window has
  /// lost the keyboard, which can happen without a key event to say so.
  void followComputerKeys();

  /// Gives the keyboard to the editor when it has gone outside it, to the
  /// standalone's window or to nothing. Left where it is while a control in
  /// the editor has it, and while a menu or a dialog is open.
  void takeKeyboardBack();

  /// Moves the keyboard to where keyboardAfterClickOn says, so the keys
  /// change the control that was clicked and never one the keyboard reached
  /// before it. Left alone while a menu or a dialog is open.
  void followClick(juce::Component *clicked);

  /// Hears every click in the editor, so a click anywhere in it moves the
  /// keyboard. JUCE offers a click to the nearest control that takes the
  /// focus, every control refuses it from a click, and the click alone would
  /// leave the keyboard where it was.
  struct ClickListener : juce::MouseListener {
    explicit ClickListener(OvertoniumEditor &e) : editor(e) {}
    void mouseDown(const juce::MouseEvent &e) override {
      editor.followClick(e.originalComponent);
    }
    OvertoniumEditor &editor;
  };

  ClickListener clickListener{*this};

  // ---- juce::ComponentListener ----
  //
  // On the standalone's window, so its title bar contents can be put back
  // after it lays them out.
  void componentMovedOrResized(juce::Component &, bool moved,
                               bool resized) override;

  /// Centres the standalone's Options button in its title bar, since JUCE
  /// places it low and keeps its placement internal. Moved back after each
  /// layout.
  void centreWindowOptionsButton(juce::DocumentWindow &);

  int hoverStrip = -1;
  ovt::ui::Row hoverRow = ovt::ui::kNoRow;

  /// A rotary drag hides the pointer, so the positions it reports are
  /// arbitrary. The highlight stays where it was grabbed until the drag ends.
  bool hoverLocked = false;

  /// How many rectangles the mixer may invalidate in one frame. Few enough that
  /// a window manager keeps them separate. Past that it repaints their bounding
  /// box.
  static constexpr int kMaxDirtyRegions = 6;

  /// Reused every frame, since this runs at 30 Hz.
  juce::Array<juce::Rectangle<int>> dirtyRegions;

  /// The lamp bands for a whole frame, and the scratch one strip fills. Members
  /// so a frame reuses their storage.
  juce::Array<juce::Rectangle<int>> lampRegions, stripLamps;

  bool propagatingLink = false;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OvertoniumEditor)
};
