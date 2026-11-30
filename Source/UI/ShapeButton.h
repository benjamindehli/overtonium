#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "../PluginParameters.h"
#include "../dsp/Lfo.h"
#include "Theme.h"

namespace ovt::ui {

/// Picks the shape a modulator traces, and draws one turn of the shape it is
/// set to. A click opens a menu of the shapes by name.
class ShapeButton : public juce::Component {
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

  /// Draws one turn of a shape inside `area`. Free of any parameter, so the
  /// menu and the docs renderer can use it too.
  static void drawShape(juce::Graphics &, juce::Rectangle<float> area, LfoShape,
                        juce::Colour);

  /// Which entry of the list is selected, or 0 if the parameter has gone.
  int selectedIndex() const;

  /// The shape that is selected.
  LfoShape selectedShape() const;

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
  bool hovered = false;

  /// Its last two looks, kept as pictures.
  PaintCache looks;

  /// Repaints when the parameter moves from elsewhere, and writes it with a
  /// gesture when a shape is chosen here.
  ///
  /// Declared last so it is destroyed first and stops listening before the
  /// fields it draws from are gone.
  std::unique_ptr<juce::ParameterAttachment> attachment;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ShapeButton)
};

} // namespace ovt::ui
