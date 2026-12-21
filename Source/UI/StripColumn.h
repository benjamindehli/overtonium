#pragma once

#include <functional>

#include <juce_gui_basics/juce_gui_basics.h>

#include "Theme.h"

namespace ovt::ui {

/// What a channel strip and the noise strip have in common: the rows they lay
/// out, how far those are scrolled and folded, the row and the column the
/// pointer lights, the fader a drawn line sets, and the lights a solo
/// elsewhere turns off.
class StripColumn : public juce::Component,
                    public juce::SettableTooltipClient,
                    public OpensMenuOnRightClick {
public:
  /// Colours a knob's ring for the macro driving it and marks where the macro
  /// puts it, or clears both for a transparent @p tint. Read by the look and
  /// feel. See drawRotarySlider. Also keeps the macro's number for the
  /// control's reading. See showMacroInReading.
  /// @param result  where the macro puts the control, 0 to 1 of its travel.
  /// @param number  the macro driving it, counted from 1, or 0 for none.
  /// @returns true when anything changed.
  static bool applyMacroTint(juce::Slider &, juce::Colour tint, float result,
                             int number);

  /// Adds the number of the macro driving @p slider to its reading, as in
  /// "250 ms, Macro 3", so the colour is never the only sign of which macro
  /// it is. The reading is what the value bubble shows while the pointer is
  /// on the control, and what a screen reader reads as its value. Call after
  /// the slider's attachment, which sets the plain reading.
  static void showMacroInReading(juce::Slider &);

  /// Which groups of rows are folded away. Set by the editor on every column
  /// at once, since the rows are shared across the whole mixer.
  void setCollapsedSections(SectionMask);

  /// How far the parameters are scrolled, shared by every column.
  ///
  /// The gutter and every strip get the same number, so captions line up with
  /// their knobs. Snapped to a row boundary inside layoutRows.
  void setScroll(int);

  /// Asked for when a click lands on one of the rules between sections, which
  /// line up with the gutter's headings and do the same thing.
  std::function<void(Section)> onSectionToggled;

  /// Sets this column's fader from a height, for a drag that is drawing across
  /// the mixer.
  ///
  /// @p y is in this column's own coordinates. Read through the slider, whose
  /// range is skewed to match the parameter's.
  void drawFaderAt(int y);

  /// The row the pointer is on, with the rules between sections counted as
  /// rows of their own. See reportHover.
  static Row rowUnder(const RowBounds &, juce::Point<int>);

  void mouseEnter(const juce::MouseEvent &) override;
  void mouseMove(const juce::MouseEvent &) override;

  /// The heading wash and the column highlight. Over the children, since the
  /// activity lamps on the heading rows paint opaque backdrops.
  void paintOverChildren(juce::Graphics &) override;

  /// Turns the column's lights and screens off when a mute or another
  /// channel's solo is silencing it. Its mute and solo stay lit.
  ///
  /// A silenced channel that @p feedsHeard, modulating one that is heard,
  /// keeps every light but its fader's and its level's, since its settings
  /// still change the sound.
  void setSilencedByOthers(bool shouldDim, bool feedsHeard = false);

  /// Whether the pointer is on this column, which is what lights it.
  bool isHovered() const noexcept { return hovered; }

  /// The marks at the head of the column for the modulation between
  /// channels: whether this channel modulates another, whether it is linked,
  /// either way, to the channel under the pointer, and whether it is in a loop
  /// with it. A loop lights as one, in the accent, since the voice plays it as
  /// one, a sample at a time.
  void setModulationMarks(bool modulatesOther, bool linkedToHovered,
                          bool loopedWithHovered = false);

  /// Picks out one row, or kNoRow to clear. Every column is told the same
  /// row, so the highlight runs the width of the mixer.
  void setHighlightedRow(Row);

protected:
  explicit StripColumn(HoverTarget &hoverTarget) : hover(hoverTarget) {}

  /// Where every row sits at the current fold and scroll.
  RowBounds currentRows() const;

  /// Tells the editor which row the pointer is on. Called for the column's
  /// own mouse events and for those of every control on it.
  void reportHover(const juce::MouseEvent &);

  /// Lets go of the hover ahead of any mouse event, for when a modal menu is
  /// about to take the pointer away.
  void clearHover();

  /// The colour of the column's background at a height, for a meter or a
  /// lamp that paints an opaque backdrop.
  juce::Colour backdropAt(int y) const;

  /// Turns a knob's lights off while its setting is idle, the way a silenced
  /// channel's are. The knob stays at full strength and can still be turned,
  /// where a disabled knob would grey out.
  void setIdle(juce::Slider &, bool idle);

  /// The level a fader's gain reads as, -inF at the bottom.
  static juce::String levelReading(float gain);

  /// The partial this column is, as the editor numbers them, or -1 for the
  /// noise channel, which sits outside the series.
  virtual int hoverIndex() const = 0;

  /// The fader a drawn line sets.
  virtual juce::Slider &fader() = 0;

  /// A row that holds this column's own controls, apart from what the gutter
  /// names. It stays out of the row highlight.
  virtual bool isOwnRow(Row) const { return false; }

  /// Called once the lights have been turned off or on again, for anything
  /// else that shows the change.
  virtual void silenceChanged() {}

  HoverTarget &hover;

  bool silenced = false;

  /// Silenced, but modulating a channel that is heard.
  bool feeding = false;

  /// See setModulationMarks.
  bool modulates = false;
  bool linked = false;
  bool looped = false;

  /// Repaints whatever draws the number or the mark at the head.
  virtual void repaintHeader() = 0;

  /// The lamp beside the number, whose ink is @p number, lit while this
  /// channel modulates another.
  void paintModulationMark(juce::Graphics &, juce::Rectangle<float> number,
                           juce::Colour) const;

  /// Whether the knobs, the shapes and the tuning go dark.
  bool controlsDark() const noexcept { return silenced && !feeding; }
  Row highlighted = kNoRow;

  /// Folded groups, set by the editor. Every layout and hit test follows it.
  SectionMask collapsed = 0;
  int scroll = 0;

  bool hovered = false;

  /// Set when a menu takes the pointer away, and cleared when the pointer
  /// moves under its own steam again. See clearHover.
  bool hoverSuppressed = false;
};

} // namespace ovt::ui
