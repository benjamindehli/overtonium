#pragma once

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "../MidiLearn.h"
#include "ChannelMenu.h"
#include "ChannelStrip.h"
#include "LookAndFeel.h"
#include "SettingsMenus.h"
#include "Theme.h"

namespace ovt::ui {
/// The bar along the top of the window: presets, the series knobs, the
/// character, the resonator, the echo, the reverb, the output meter and the
/// buttons that open the menus, the macro panel and the option bars.
class TopBar : public juce::Component,
               public OpensMenuOnRightClick,
               public ReadsByGroup {
public:
  TopBar(juce::AudioProcessorValueTreeState &apvts,
         juce::Component &popupParent);

  void paint(juce::Graphics &) override;
  void resized() override;

  /// A right-click on one of the bar's own controls, carrying the parameter
  /// it moves. The editor puts up the MIDI Learn menu.
  std::function<void(const juce::String &)> onLearnRequested;

  /// Fired when MACROS is clicked, which puts the macro panel up over the
  /// mixer. See ui::MacroPanel.
  std::function<void()> onMacrosClicked;

  /// Fired when one of the three tools is chosen from the tool menu.
  std::function<void(PointerTool)> onToolChosen;

  /// Fired when PLAYING or TUNING is clicked. The editor answers through
  /// setBarsOpen, so a lamp follows its bar.
  std::function<void()> onPlayingClicked, onTuningClicked;

  /// Lights PLAYING and TUNING while their bars are open.
  void setBarsOpen(bool playing, bool tuning);

  /// Says how many macros are made. The lamp lights whenever any are, whether
  /// the panel is up or closed.
  void setMacroCount(int);

  void mouseDown(const juce::MouseEvent &) override;

  /// Heard from every control in the bar too, since the bar listens deeply.
  /// Only a wheel that landed on the bar itself is passed up, so turning a knob
  /// leaves the mixer's scroll alone.
  void mouseWheelMove(const juce::MouseEvent &,
                      const juce::MouseWheelDetails &) override;

  /// Says a newer release is out: SETTINGS lights, and the release is the first
  /// item in its menu. An empty version turns SETTINGS back off and takes the
  /// release out of its menu.
  void setUpdateAvailable(const juce::String &version, const juce::String &url);

  /// The release SETTINGS is saying is out, or empty. Read back by the tests.
  const juce::String &availableUpdate() const noexcept { return updateVersion; }
  bool isSettingsLit() const { return settingsButton.getToggleState(); }

  // ---- callbacks the editor fills in ----
  std::function<void(int)> onPresetChosen;
  std::function<void(juce::File)> onUserPresetChosen;
  std::function<void(juce::String)> onSaveUserPreset;
  /// "Make a preset from a recording...", which the editor answers with a
  /// file chooser.
  std::function<void()> onMakeFromRecording;
  std::function<void()> onCopyFactoryCode;
  std::function<void(float)> onZoomChanged;

  /// The session's Scala file, by name, for the Temperament list, and what
  /// "Load Scala file..." there does. Set by the editor.
  std::function<juce::String()> scaleName;
  std::function<void()> onLoadScale;

  /// What MTS-ESP is doing, for the Tuning section. Set by the editor. Until it
  /// is set the menu shows the library and the master as absent.
  std::function<settings::MtsStatus()> mtsStatus;

  /// Sets the window back to the size that shows the whole mixer.
  std::function<void()> onFitAllChannels;

  /// Undo and redo, at the head of the Settings menu, since most hosts keep
  /// Cmd-Z for themselves.
  std::function<void()> onUndo, onRedo;

  /// The update-check setting, read when the menu opens and written when it is
  /// toggled. The editor owns the value.
  std::function<bool()> isUpdateCheckAllowed;
  std::function<void(bool)> onUpdateCheckToggled;
  std::function<bool()> canUndo, canRedo;

  /// Shown on the preset button, so the bar says what is loaded.
  void setPresetName(const juce::String &);
  juce::String getPresetName() const;

  /// What the character button is showing. Read back by the tests.
  juce::String getCharacterName() const {
    return characterButton.getButtonText();
  }

  /// Whether the character button is lit, and in what. Read back by the tests.
  bool isCharacterLit() const { return characterButton.getToggleState(); }

  juce::Colour getCharacterColour() const {
    return characterButton.findColour(juce::TextButton::textColourOnId);
  }

  /// The colour the rings in the character's frame light in.
  juce::Colour getCharacterRingColour() const {
    return stretch.slider.findColour(juce::Slider::rotarySliderFillColourId);
  }

  bool isLinkEnabled() const { return linkOn; }

  /// Latched by the editor at the start of each LINK drag.
  LinkScope getLinkScope() const { return scope; }
  LinkCurve getLinkCurve() const { return curve; }

  void setLinkEnabled(bool);
  void setLinkScope(LinkScope);
  void setLinkCurve(LinkCurve);

  std::function<void()> onLinkSettingsChanged;

  /// Whether any channel is selected, so the menu can offer to clear it. The
  /// selection itself is the editor's. See LinkScope::Selected.
  void setHasSelection(bool any) { hasSelection = any; }

  /// Asked for when "Clear selection" is chosen from the menu.
  std::function<void()> onSelectionCleared;

  /// The LINK menu, for the button in the bar and a right-click on a strip.
  ///
  /// @param anchor       what to hang the menu off, or nullptr to put it
  ///                      under the pointer.
  /// @param parameterId   what a right-click landed on, empty when the menu
  ///                      came from the LINK button.
  /// @param map           where a learned binding goes
  /// @param tool          the tool now chosen. Required, so every caller
  ///                      passes it.
  /// @param channel       copy and paste for the channel whose number was
  ///                      right-clicked, put at the top, or nullptr.
  void showLinkMenu(juce::Component *anchor, const juce::String &parameterId,
                    MidiLearn *map, PointerTool tool,
                    const channelmenu::Offer *channel = nullptr);

  /// The bar's height at this width, since it reflows onto further rows when
  /// the groups are too wide for one. Static because the editor needs it before
  /// it sets the bar's bounds.
  static int heightForWidth(int width);

  /// Narrowest window the bar can lay out with every group showing. The editor
  /// takes this as a floor.
  static int minimumWidth();

  /// Refreshes what the bar reads straight from the parameters, such as the
  /// converter readouts and the character. The host rate is passed in for the
  /// setting that follows the host.
  void updatePanelReadouts(double hostSampleRate);

  /// Where the resonator's group sits on the bar, for the docs renderer's
  /// picture of it.
  juce::Rectangle<int> resonatorBounds() const {
    return groupBounds[ResonatorGroup];
  }

  /// The groups as laid out, for Tab: the buttons with the preset name, the
  /// four effect groups, and the output.
  std::vector<juce::Rectangle<int>> readingGroups() const override {
    std::vector<juce::Rectangle<int>> out;
    for (const auto &r : groupBounds)
      if (!r.isEmpty())
        out.push_back(r);
    return out;
  }
  void setOutputLevels(float l, float r) { meter.push(l, r); }
  void setZoomChoice(float zoom);

private:
  /// The release SETTINGS is advertising and its link, empty when none.
  juce::String updateVersion, updateUrl;

  using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
  using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

  void styleToggle(GlowButton &, const juce::String &text,
                   const juce::String &tooltip);

  /// One effect knob, wired to its parameter.
  struct Control {
    std::unique_ptr<LabelledKnob> knob;
    std::unique_ptr<SliderAttachment> attachment;
  };

  void addKnob(std::vector<Control> &into, const juce::String &group,
               const juce::String &caption, const juce::String &paramId,
               const juce::String &tooltip, juce::Component &popupParent);

  /// Puts up the Settings menu.
  void showSettingsMenu();

public:
  /// The Settings menu as data, so tests can walk it headless.
  juce::PopupMenu buildSettingsMenu();

  /// The zoom typed into the Custom zoom box, as a factor. Whole percentages
  /// from 50 to 200: a decimal is rounded, a value past either end is set to
  /// that end, and a "%" after the number is allowed. Empty for any text other
  /// than a number, so the zoom stays as it is.
  static std::optional<float> zoomFromText(const juce::String &text);

  /// The clipper's machines, and applying a choice from that menu.
  juce::PopupMenu buildClipMenu();
  void chooseClip(int id);

  /// The echo's four positions: off, and one per machine. Off writes the
  /// echo's on switch, the others write the switch and a type.
  juce::PopupMenu buildEchoMenu();

  /// The same, for the reverb.
  juce::PopupMenu buildReverbMenu();

  /// What the resonator is tuned to, or Off, in one parameter.
  juce::PopupMenu buildResonatorMenu();

  /// How wide the buttons that name a machine are, each sized for the longest
  /// word it can show. A word too long for its button is silently cut, so a
  /// test measures these. See testBarButtonsFitTheirWords.
  static constexpr int kCharacterWidth = 62;
  static constexpr int kResonatorWidth = 62;
  static constexpr int kEchoWidth = 62;
  static constexpr int kReverbWidth = 58;

  /// The caption under each of those buttons, in the same order as the
  /// widths above, and checked by the same test.
  static constexpr const char *kGroupNames[] = {"CHARACTER", "RESONATOR",
                                                "ECHO", "REVERB"};

  /// The clipper's button, under the meter beside the converter readouts,
  /// wide enough for the longest machine's short name.
  static constexpr int kClipWidth = 50;

  /// The clipper's caption. Shared with the tests, which find the button by it.
  static constexpr const char *kClipName = "CLIP";

  /// The version line the Settings menu shows. Public for the tests.
  static juce::String versionLine();

  /// Applies what buildEchoMenu came back with. Zero means dismissed. Public
  /// so a test can choose an item.
  void chooseEcho(int id);

private:
  /// Whether an effect's knobs show a lit ring, which they do only while the
  /// stage is in the signal.
  void setRingsLive(std::vector<Control> &controls, bool live);

  /// The colour a group's rings light in, which is its button's.
  static void setRingColour(juce::Slider &, juce::Colour);
  static void setRingColour(std::vector<Control> &controls, juce::Colour);

  /// The same for the reverb.
  void chooseReverb(int id);

  /// And for the resonator.
  void chooseResonator(int id);

  /// Shows a machine with an on switch and a type on its button: the short
  /// name lit in the machine's colour, or OFF.
  static void showMachine(juce::Button &, const juce::String &label,
                          bool running, const juce::String &name,
                          const juce::String &shortName, juce::Colour colour);

  /// Opens a menu below a button on the bar and hands back what was picked.
  void showMenuUnder(juce::Button &, juce::PopupMenu,
                     std::function<void(int)> chosen);

public:
private:
  /// Puts up the preset menu.
  void showPresetMenu();

public:
  /// The preset menu as data, so tests can walk it headless.
  ///
  /// A Factory submenu, a Saved submenu and then the actions. Folders inside
  /// the preset directory become nested groups under Saved.
  juce::PopupMenu buildPresetMenu();

private:
  /// Puts up the list behind a choice parameter shown on the panel, such as
  /// the converter settings and the oscillator character.
  void showChoiceMenu(const char *paramId, const juce::StringArray &choices,
                      juce::Component *anchor);

  /// Asks for a name and hands it back. Its own window, since a menu takes
  /// clicks only.
  void askForPresetName();

  /// Asks for a zoom in percent and hands it to onZoomChanged.
  void askForZoom();

  /// Related controls sit together in a bordered group.
  enum Group {
    VoiceGroup = 0,
    PresetGroup,
    SeriesGroup,
    ResonatorGroup,
    EchoGroup,
    ReverbGroup,
    OutputGroup,
    NumGroups
  };

  /// Where the rows break. Entry r is the first group on row r, and the last
  /// entry is NumGroups, so row r holds [start[r], start[r + 1]).
  struct RowPlan {
    int rows = 1;
    std::array<int, NumGroups + 1> start{};
  };

  /// Packs the groups into as many rows as it takes.
  static RowPlan planRows(int width, int maxRows);

  /// Clears every control's bounds before a fresh pass, so a control left
  /// unplaced ends up with empty bounds.
  void parkControls();

  void layoutRow(juce::Rectangle<int> row, int firstGroup, int lastGroup);
  void placeGroup(int group, juce::Rectangle<int> bounds);

  std::array<juce::Rectangle<int>, NumGroups> groupBounds{};

  juce::AudioProcessorValueTreeState &apvts;

  /// The output level, a fader laid over the output meter as the channel
  /// faders are over theirs. The core's slider, which leaves a right-click to
  /// the bar for its menu.
  LinkableSlider masterFader;

  /// The knobs that shape the harmonic series itself.
  LabelledKnob stretch{"STRETCH"}, track{"TRACK"}, wobble{"WOBBLE"};

  StereoOutputMeter meter;

  /// The converter's rate and bits, under the meter. On the panel because a
  /// preset can change them.
  SegmentDisplay rateDisplay{"kHz"},
      bitsDisplay{"bit", SegmentDisplay::Bars::Seven, 2};

  /// The oscillator character. Lights in the character's colour, and stays dark
  /// on Pure.
  GlowButton characterButton;

  /// What the resonator is tuned to. Lit while it rings, and saying OFF while
  /// it is silent.
  GlowButton resonatorButton;

  /// The logo, rescaled once to the size it is drawn at, so a repaint reuses
  /// it.
  juce::Image logo, logoScaled;

  /// The preset name, in nine fourteen-segment cells so it can spell. Always
  /// nine, so the letters keep their size. Longer names are fitted by
  /// SegmentDisplay::squeeze.
  SegmentDisplay presetDisplay{{}, SegmentDisplay::Bars::Fourteen, 9};

  /// The name as it was given, since the display upper-cases it.
  juce::String presetName;

  /// Icons, to save width. See kGroupMinWidth.
  GlowButton settingsButton, macroButton;

  /// Under those two, opening the Playing and Tuning bars.
  GlowButton playingButton, tuningButton;
  int macrosMade = 0;

  /// Whether LINK is on. The switch is in the gutter, but its state lives here
  /// with the scope and the curve.
  bool linkOn = false;

  /// Held between opening the menu and acting on it, so the ids the menu hands
  /// back mean something.
  juce::Array<juce::File> userPresetFiles;

  std::unique_ptr<juce::AlertWindow> nameWindow, zoomWindow;
  GlowButton echoButton, reverbButton, clipButton;

  /// The zoom, set from the Settings menu.
  float zoom = 1.0f;

  std::vector<Control> resonatorControls, echoControls, reverbControls;

  LinkScope scope = LinkScope::All;
  LinkCurve curve = LinkCurve::Uniform;
  bool hasSelection = false;

  std::unique_ptr<SliderAttachment> masterAttachment, stretchAttachment,
      trackAttachment, wobbleAttachment;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TopBar)
};

} // namespace ovt::ui
