#pragma once

#include <functional>
#include <map>
#include <optional>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "ValueKeys.h"

namespace ovt::ui {

/// Moves the keyboard focus around the window.
///
/// The window is split into areas: the top bar, each open bar, the row
/// gutter, the mixer and the noise channel. Tab and Shift+Tab move through the
/// area the focus is in and on into the next area at either end, Left and
/// Right move to the control beside it on the same row, and F6 and Shift+F6
/// move from one area to the next, back to the control each one last had.
///
/// In the mixer, Tab runs down a channel's rows and on to the top of the next
/// channel, so a channel reads from top to bottom. Elsewhere it reads like a
/// page, along each line and then down, and in an area marked ReadsByGroup,
/// such as the top bar, one group at a time. Where the rows scroll, a move
/// scrolls them to reach a control out of sight, and the control the focus
/// lands on is scrolled clear of the pinned header and the foot of the column.
///
/// Shift+F10 opens the menu a right-click opens on the focused control, and
/// Escape closes what the editor has open, such as the macro panel.
///
/// Listens for the keys on every control and on the editor. A control's key
/// listeners hear a key before the control does, so Left and Right move the
/// focus even from a knob that would turn with them.
class FocusNavigator : public juce::KeyListener {
public:
  enum class Move { Next, Previous, Left, Right, NextArea, PreviousArea };

  struct Area {
    juce::Component *root = nullptr;

    /// Tab runs down each column, a direct child of the root, before moving
    /// to the next. Otherwise it reads along each line.
    bool byColumn = false;

    /// The rows scroll, with the editor's scroll shared by every column.
    bool scrolls = false;
  };

  /// The areas that are open, in the order F6 visits them.
  std::function<std::vector<Area>()> areas;

  /// Scrolls the rows by @p delta pixels. Returns whether they moved, so a
  /// search for a control out of sight stops at the end of the rows.
  std::function<bool(int)> scrollRowsBy;

  /// Where @p move takes the focus from @p from, which is nullptr when no
  /// control has it. Scrolls the rows and the mixer so the control is in
  /// view, but leaves the focus where it is, so a test can follow it in a
  /// window that is not on screen. Returns nullptr when there is nowhere to
  /// go, such as Left from the first channel.
  juce::Component *move(juce::Component *from, Move);

  /// The move a key asks for, if any. Left and Right only move from a
  /// control, so they stay free for anything else when none has the focus.
  static std::optional<Move> moveFor(const juce::KeyPress &, bool onControl);

  /// Makes every control under @p root able to take the focus from the
  /// keyboard and hands its keys to this navigator first. A click still
  /// leaves the focus where it was. Called again on each move, so a control
  /// added later is picked up.
  void prepare(juce::Component &root);

  /// Whether @p c is a control the focus stops on: a knob, a fader, a
  /// button, a shape screen, or a readout that opens a menu.
  static bool isControl(const juce::Component &c);

  /// The controls in @p area that can take the focus now, in Tab order:
  /// shown, enabled and in an open row.
  std::vector<juce::Component *> controlsIn(const Area &);

  /// Scrolls the rows and the mixer so @p control is in full view.
  void reveal(juce::Component &control, const Area &);

  /// The keys that change the focused control's value.
  ValueKeys values;

  /// Whether @p control sits under something open over it, such as MACROS.
  /// The keys then neither change it nor open its menu. Unset, nothing is
  /// covered.
  std::function<bool(const juce::Component &)> isCovered;

  /// Closes whatever Escape closes, and returns whether there was anything.
  /// Escape is left for the host otherwise.
  std::function<bool()> onEscape;

  /// Opens the menu a right-click on @p control opens. The control and each
  /// parent marked OpensMenuOnRightClick get the click, in the order JUCE
  /// would hand a real one on.
  void openMenuOf(juce::Component &control);

  /// The control whose menu Shift+F10 is opening, while it opens, so a menu
  /// placed under the pointer goes beside the control instead. Otherwise
  /// nullptr.
  juce::Component *menuOpener() const noexcept { return opener.getComponent(); }

  /// Moves the focus for the keys moveFor knows, from @p origin, the control
  /// or the editor the key came to, and hands the rest of a control's keys to
  /// values.
  bool keyPressed(const juce::KeyPress &, juce::Component *origin) override;

  /// Tells values when keys are let go, so a held key's gesture closes.
  bool keyStateChanged(bool isKeyDown, juce::Component *origin) override;

private:
  /// Where @p c sits in @p root's coordinates.
  static juce::Rectangle<int> boundsIn(const juce::Component &root,
                                       const juce::Component &c);

  /// The index of the area holding @p c, or -1.
  static int areaOf(const std::vector<Area> &, const juce::Component *c);

  /// The column of @p area that @p c is in: the direct child of the root that
  /// holds it, or the root itself.
  static juce::Component *columnOf(const Area &, const juce::Component *c);

  /// The controls of @p area in @p column, in Tab order.
  std::vector<juce::Component *>
  controlsInColumn(const Area &, const juce::Component *column);

  /// The columns of @p area that hold a control, left to right.
  std::vector<juce::Component *> columnsOf(const Area &);

  /// The control after or before @p from in @p area, scrolling to reach it.
  /// nullptr past either end of the area.
  juce::Component *stepThrough(const Area &, juce::Component *from,
                               bool forward);
  juce::Component *beside(const Area &, juce::Component *from, bool right);
  juce::Component *enterArea(const Area &);

  /// The first control of @p area, or with @p atStart false the last, for Tab
  /// and Shift+Tab coming in from the area before or after. Scrolls the rows
  /// to that end first.
  juce::Component *enterAtEdge(const Area &, bool atStart);

  /// Scrolls a step at a time towards the end of the rows until a control of
  /// @p column comes into view. Returns it, or nullptr once the rows are at
  /// their end.
  juce::Component *scrollToNew(const Area &, const juce::Component *column,
                               bool forward);

  /// Scrolls the rows all the way up or down.
  void scrollToEnd(bool bottom);

  juce::Component::SafePointer<juce::Component> opener;

  /// The control each area last had, so F6 comes back to it.
  std::map<const juce::Component *,
           juce::Component::SafePointer<juce::Component>>
      lastIn;
};

} // namespace ovt::ui
