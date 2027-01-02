#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "../PluginParameters.h"
#include "../dsp/Lfo.h"
#include "Theme.h"

namespace ovt::ui {

/// Picks the shape a modulator traces, and draws the shape it is set to. With
/// followKnobs, the trace shows more turns as the rate knob goes up and
/// grows from a flat line as the depth knob goes up. A click opens a menu of
/// the shapes by name.
class ShapeButton : public juce::Component, private juce::Timer {
public:
  /// @param shapes  the list this destination offers, which differs between
  ///                pitch and amplitude. Indexes match the parameter's.
  /// @param suffix  the same control on every other channel, for the entry
  ///                 that sets them all
  /// @param ownPartial  the channel's partial, 0 to 31, for a modulator that
  ///                 can follow another partial or the noise channel,
  ///                 kNoiseSource for the noise channel's, which can follow
  ///                 any partial, or -1 for one that offers the shapes alone.
  ///                 The parameter then lists the partials after the shapes,
  ///                 and the noise channel after them on a partial's. See
  ///                 params::ampSourceNames.
  /// @param offersFeedback  whether it can follow its own partial too, which
  ///                 the pitch modulator can as feedback. See
  ///                 OscParams::pmSource.
  ShapeButton(juce::AudioProcessorValueTreeState &state,
              const juce::String &parameterId, const char *suffix,
              juce::Span<const LfoShape> shapes, juce::StringArray shapeNames,
              int ownPartial = -1, bool offersFeedback = false);

  void paint(juce::Graphics &) override;
  void resized() override;
  void mouseDown(const juce::MouseEvent &) override;
  void mouseEnter(const juce::MouseEvent &) override;
  void mouseExit(const juce::MouseEvent &) override;

  /// Opens the menu of shapes under the screen, as a click does. Space and
  /// Enter call this from the keyboard. See ValueKeys.
  void showMenu();

  /// Draws a shape inside `area`, `turns` cycles across and scaled to
  /// `depth` of the height, 0 to 1. Free of any parameter, so it can draw the
  /// shape anywhere. The defaults draw one turn at full height.
  static void drawShape(juce::Graphics &, juce::Rectangle<float> area, LfoShape,
                        juce::Colour, float turns = 1.0f, float depth = 1.0f);

  /// Adds shapes the parameter stores at the end of its list, after its
  /// partials and its noise channel, from @p fromIndex on, and lists them in
  /// the menu after the other shapes. Fall and Rise, on pitch and amplitude.
  /// See params::kPitchOneShots and params::kAmpOneShots.
  void offerOneShots(juce::Span<const LfoShape> shapes,
                     juce::StringArray shapeNames, int fromIndex);

  /// Has the trace follow this modulator's rate and depth knobs. Without it,
  /// the button draws one turn at full height.
  void followKnobs(const juce::String &rateId, const juce::String &depthId);

  /// How many turns the trace shows, from the rate knob's travel.
  float shownTurns() const;

  /// The trace's height, 0 to 1, from the depth knob's travel. Full height
  /// for a moment after a new shape is picked, then easing down to the knob's.
  float shownDepth() const;

  /// Which entry of the list is selected, or 0 if the parameter has gone.
  int selectedIndex() const;

  /// The shape that is selected, one of the one-shot shapes included.
  LfoShape selectedShape() const;

  /// Which of the one-shot shapes is selected, or -1 for none. See
  /// offerOneShots.
  int selectedOneShot() const;

  /// The partial, 0 to 31, this modulator follows, kNoiseSource when it
  /// follows the noise channel, or -1 when it traces one of the shapes. Its
  /// own partial when it feeds itself back.
  int selectedPartial() const;

  /// Whether it follows its own partial, as feedback.
  bool feedsBack() const;

  /// Called when the parameter moves, from wherever it is moved. The strip
  /// uses it to grey the rate, which is idle while a partial is the source, and
  /// to show the pitch depth as an index.
  std::function<void()> onChange;

  /// Reported to a screen reader, since a glyph carries only a picture.
  juce::String currentName() const;

  /// Whether this modulator is one circuit the whole keyboard hears. A global
  /// switch, shown in each channel's menu. See GlobalParams::ampModInPhase.
  bool inPhase() const;

  /// The menu the glyph opens, as data, so tests can walk it headless.
  juce::PopupMenu buildMenu() const;

  /// Does what the menu entry with this id says, as the menu does when one is
  /// picked. Zero, for a menu put away, is ignored. Public so a test can pick
  /// entries directly, since opening the menu needs a window.
  void chooseFromMenu(int result);

private:
  /// Sets the shape at `index` in this button's list on every channel that has
  /// this control, as one step in the undo history. What both "Set every
  /// channel" entries in the menu do.
  void applyToEveryChannel(int index);

  /// Sets one-shot shape @p k on every channel that has this control, as one
  /// step in the undo history. Each channel's list stores it at its own place.
  void applyOneShotToEveryChannel(int k);

  /// Sets every channel to follow its own partial, as feedback, as one step
  /// in the undo history.
  void applyFeedbackToEveryChannel();

  /// Sets every partial's channel to follow the noise channel, as one step
  /// in the undo history.
  void applyNoiseToEveryChannel();

  /// Whether it offers the noise channel as a source, which a partial's
  /// does.
  bool offersNoise() const;

  /// Everything paint draws, before it is kept as a picture.
  void paintShape(juce::Graphics &);

  /// The source's number, FB for feedback, in the source's colour. Shown
  /// while a partial is the source. See paintShape for the noise channel.
  SegmentDisplay sourceDigits{{}, SegmentDisplay::Bars::Seven, 2};

  /// Sets sourceDigits from the stored choice and the channel's lights.
  void showSource();

  juce::AudioProcessorValueTreeState &apvts;

  /// Writes the shared switch.
  void setInPhase(bool);

  /// Which of the two shared switches this button's modulator answers to,
  /// picked by its suffix.
  const char *inPhaseId() const;

  juce::String id;
  const char *sharedSuffix;
  int partialOf = -1;
  bool feedbackOffered = false;
  juce::Span<const LfoShape> offered;
  juce::StringArray names;

  /// See offerOneShots. Empty, with oneShotFrom at -1, until it is called.
  juce::Span<const LfoShape> oneShots;
  juce::StringArray oneShotNames;
  int oneShotFrom = -1;
  bool hovered = false;

  /// Its last two looks, kept as pictures.
  PaintCache looks;

  /// The knobs the trace follows. Null until followKnobs is called.
  juce::RangedAudioParameter *rateParam = nullptr;
  juce::RangedAudioParameter *depthParam = nullptr;

  /// When the full-height trace after a new shape began, in milliseconds, or
  /// -1 when none is showing.
  double flashStartMs = -1.0;

  /// Shows the new shape at full height, then eases it to the depth knob's.
  void startFlash();

  /// Steps the ease, and stops when it is done.
  void timerCallback() override;

  /// Repaint when the rate or depth moves.
  std::unique_ptr<juce::ParameterAttachment> rateAttachment, depthAttachment;

  /// Repaints when the parameter moves from elsewhere, and writes it with a
  /// gesture when a shape is chosen here.
  ///
  /// Declared last so it is destroyed first and stops listening before the
  /// fields it draws from are gone.
  std::unique_ptr<juce::ParameterAttachment> attachment;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ShapeButton)
};

} // namespace ovt::ui
