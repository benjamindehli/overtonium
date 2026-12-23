#include "KeyboardFocus.h"

#include <algorithm>
#include <set>

#include "ShapeButton.h"
#include "Theme.h"

namespace ovt::ui {

namespace {
/// How far a search first scrolls the rows, finer than any row, so a row
/// shows up as soon as its first pixel is in view. Each step after it is twice
/// as far, up to a quarter of the column's height, so a control far out of
/// sight is reached in a few layouts. A step that size still leaves every row
/// in view for at least one step, so the first new control is the next one.
constexpr int kScrollStep = 8;

/// Shown and enabled all the way up to @p root, and with somewhere to be.
bool canTakeFocus(const juce::Component &c, const juce::Component &root) {
  if (!c.isEnabled() || c.getWidth() <= 0 || c.getHeight() <= 0)
    return false;

  for (auto *at = &c; at != &root; at = at->getParentComponent())
    if (at == nullptr || !at->isVisible())
      return false;

  return true;
}

/// Sorts @p items into reading order: lines from the top, each line from the
/// left. An item is on the line when it overlaps the line's first item from
/// top to bottom, so a small switch beside a tall knob reads with it.
/// @p boundsOf gives an item's place.
template <typename Item, typename BoundsOf>
void sortIntoLines(std::vector<Item> &items, BoundsOf &&boundsOf) {
  std::stable_sort(items.begin(), items.end(), [&](auto a, auto b) {
    return boundsOf(a).getY() < boundsOf(b).getY();
  });

  std::vector<Item> out;
  out.reserve(items.size());

  for (size_t first = 0; first < items.size();) {
    const auto line = boundsOf(items[first]);
    auto end = first + 1;

    while (end < items.size() && boundsOf(items[end]).getY() < line.getBottom())
      ++end;

    std::stable_sort(items.begin() + (std::ptrdiff_t)first,
                     items.begin() + (std::ptrdiff_t)end, [&](auto a, auto b) {
                       return boundsOf(a).getX() < boundsOf(b).getX();
                     });

    out.insert(out.end(), items.begin() + (std::ptrdiff_t)first,
               items.begin() + (std::ptrdiff_t)end);
    first = end;
  }

  items = std::move(out);
}

/// Sorts @p controls into reading order one group at a time: the groups in
/// reading order, and the controls of each in reading order. A control in no
/// group reads as a group of its own.
void sortByGroup(
    std::vector<juce::Component *> &controls,
    std::vector<juce::Rectangle<int>> groups,
    const std::function<juce::Rectangle<int>(juce::Component *)> &boundsOf) {
  std::vector<std::vector<juce::Component *>> members(groups.size());

  for (auto *c : controls) {
    const auto at = boundsOf(c);
    const auto found =
        std::find_if(groups.begin(), groups.end(),
                     [&](const auto &g) { return g.contains(at.getCentre()); });

    if (found != groups.end()) {
      members[(size_t)(found - groups.begin())].push_back(c);
    } else {
      groups.push_back(at);
      members.push_back({c});
    }
  }

  std::vector<size_t> order(groups.size());
  for (size_t i = 0; i < order.size(); ++i)
    order[i] = i;

  sortIntoLines(order, [&](size_t i) { return groups[i]; });

  controls.clear();
  for (auto i : order) {
    sortIntoLines(members[i], boundsOf);
    controls.insert(controls.end(), members[i].begin(), members[i].end());
  }
}

/// Adds the controls under @p c, without looking inside a control.
void collect(juce::Component &c, std::vector<juce::Component *> &out) {
  for (auto *child : c.getChildren()) {
    if (FocusNavigator::isControl(*child))
      out.push_back(child);
    else
      collect(*child, out);
  }
}
} // namespace

bool FocusNavigator::isControl(const juce::Component &c) {
  bool clicks = false, childClicks = false;
  c.getInterceptsMouseClicks(clicks, childClicks);

  if (!clicks)
    return false;

  if (auto *display = dynamic_cast<const SegmentDisplay *>(&c))
    return display->onClick != nullptr;

  return dynamic_cast<const juce::Slider *>(&c) != nullptr ||
         dynamic_cast<const juce::Button *>(&c) != nullptr ||
         dynamic_cast<const juce::ComboBox *>(&c) != nullptr ||
         dynamic_cast<const ShapeButton *>(&c) != nullptr;
}

void FocusNavigator::prepare(juce::Component &root) {
  std::vector<juce::Component *> controls;
  collect(root, controls);

  for (auto *c : controls) {
    c->setWantsKeyboardFocus(true);
    c->setMouseClickGrabsKeyboardFocus(false);
    c->addKeyListener(this);
  }
}

juce::Rectangle<int> FocusNavigator::boundsIn(const juce::Component &root,
                                              const juce::Component &c) {
  return root.getLocalArea(&c, c.getLocalBounds());
}

int FocusNavigator::areaOf(const std::vector<Area> &all,
                           const juce::Component *c) {
  if (c == nullptr)
    return -1;

  for (size_t i = 0; i < all.size(); ++i)
    if (all[i].root != nullptr && all[i].root->isParentOf(c))
      return (int)i;

  return -1;
}

juce::Component *FocusNavigator::columnOf(const Area &area,
                                          const juce::Component *c) {
  if (!area.byColumn || c == nullptr)
    return area.root;

  auto *at = const_cast<juce::Component *>(c);

  while (at != nullptr && at->getParentComponent() != area.root)
    at = at->getParentComponent();

  return at;
}

std::vector<juce::Component *> FocusNavigator::controlsIn(const Area &area) {
  std::vector<juce::Component *> out;

  if (area.root == nullptr || !area.root->isVisible())
    return out;

  collect(*area.root, out);

  out.erase(
      std::remove_if(out.begin(), out.end(),
                     [&](auto *c) { return !canTakeFocus(*c, *area.root); }),
      out.end());

  const auto boundsOf = [&](const juce::Component *c) {
    return boundsIn(*area.root, *c);
  };

  if (!area.byColumn) {
    if (auto *grouped = dynamic_cast<const ReadsByGroup *>(area.root))
      sortByGroup(out, grouped->readingGroups(), boundsOf);
    else
      sortIntoLines(out, boundsOf);

    return out;
  }

  // Column by column from the left, and down each column. Within a column a
  // row reads from the left, as a channel's mute and solo do.
  std::map<juce::Component *, std::vector<juce::Component *>> byColumn;

  for (auto *c : out)
    byColumn[columnOf(area, c)].push_back(c);

  std::vector<juce::Component *> columns;
  for (auto &[column, controls] : byColumn) {
    columns.push_back(column);
    sortIntoLines(controls, boundsOf);
  }

  std::stable_sort(columns.begin(), columns.end(),
                   [](auto *a, auto *b) { return a->getX() < b->getX(); });

  out.clear();
  for (auto *column : columns)
    out.insert(out.end(), byColumn[column].begin(), byColumn[column].end());

  return out;
}

std::vector<juce::Component *>
FocusNavigator::controlsInColumn(const Area &area,
                                 const juce::Component *column) {
  if (!area.byColumn || column == nullptr)
    return controlsIn(area);

  // The one column alone, since a search that scrolls asks after every step.
  std::vector<juce::Component *> out;

  if (!area.root->isVisible())
    return out;

  collect(*const_cast<juce::Component *>(column), out);

  out.erase(
      std::remove_if(out.begin(), out.end(),
                     [&](auto *c) { return !canTakeFocus(*c, *area.root); }),
      out.end());

  sortIntoLines(
      out, [&](const juce::Component *c) { return boundsIn(*area.root, *c); });

  return out;
}

std::vector<juce::Component *> FocusNavigator::columnsOf(const Area &area) {
  if (!area.byColumn)
    return {area.root};

  std::vector<juce::Component *> columns;

  // A column with nothing in view still counts in an area that scrolls,
  // since scrolling brings its controls back.
  for (auto *child : area.root->getChildren()) {
    if (!child->isVisible())
      continue;

    std::vector<juce::Component *> controls;
    collect(*child, controls);

    if (!controls.empty())
      columns.push_back(child);
  }

  std::stable_sort(columns.begin(), columns.end(),
                   [](auto *a, auto *b) { return a->getX() < b->getX(); });

  return columns;
}

void FocusNavigator::scrollToEnd(bool bottom) {
  if (scrollRowsBy)
    scrollRowsBy(bottom ? std::numeric_limits<int>::max() / 2
                        : -std::numeric_limits<int>::max() / 2);
}

juce::Component *FocusNavigator::scrollToNew(const Area &area,
                                             const juce::Component *column,
                                             bool forward) {
  if (!area.scrolls || !scrollRowsBy)
    return nullptr;

  const auto before = controlsInColumn(area, column);
  const std::set<juce::Component *> seen(before.begin(), before.end());

  const int largest =
      juce::jmax(kScrollStep, column != nullptr ? column->getHeight() / 4 : 0);

  for (int step = kScrollStep; scrollRowsBy(forward ? step : -step);
       step = juce::jmin(step * 2, largest)) {
    const auto now = controlsInColumn(area, column);

    // Rows come into view at the foot going down and at the head going up.
    if (forward) {
      for (auto *c : now)
        if (seen.count(c) == 0)
          return c;
    } else {
      for (auto it = now.rbegin(); it != now.rend(); ++it)
        if (seen.count(*it) == 0)
          return *it;
    }
  }

  return nullptr;
}

juce::Component *FocusNavigator::stepThrough(const Area &area,
                                             juce::Component *from,
                                             bool forward) {
  auto *column = columnOf(area, from);
  const auto inColumn = controlsInColumn(area, column);
  const auto at = std::find(inColumn.begin(), inColumn.end(), from);

  if (at != inColumn.end()) {
    if (forward && at + 1 != inColumn.end())
      return *(at + 1);

    if (!forward && at != inColumn.begin())
      return *(at - 1);
  }

  if (auto *found = scrollToNew(area, column, forward))
    return found;

  // On to the next column, from its top going down and from its foot going
  // up. Past the last, nullptr, so the move goes on to the next area.
  const auto columns = columnsOf(area);
  const auto count = (int)columns.size();
  auto index = (int)(std::find(columns.begin(), columns.end(), column) -
                     columns.begin());

  // A column no longer there starts from the edge.
  if (index >= count)
    index = forward ? -1 : count;

  for (index += forward ? 1 : -1; index >= 0 && index < count;
       index += forward ? 1 : -1) {
    if (area.scrolls)
      scrollToEnd(!forward);

    const auto next = controlsInColumn(area, columns[(size_t)index]);

    if (!next.empty())
      return forward ? next.front() : next.back();
  }

  return nullptr;
}

juce::Component *FocusNavigator::enterAtEdge(const Area &area, bool atStart) {
  auto columns = columnsOf(area);

  if (!atStart)
    std::reverse(columns.begin(), columns.end());

  if (area.scrolls)
    scrollToEnd(!atStart);

  for (auto *column : columns) {
    const auto controls = controlsInColumn(area, column);

    if (!controls.empty())
      return atStart ? controls.front() : controls.back();
  }

  return nullptr;
}

juce::Component *FocusNavigator::beside(const Area &area, juce::Component *from,
                                        bool right) {
  const auto here = boundsIn(*area.root, *from);
  juce::Component *best = nullptr;
  int bestDistance = std::numeric_limits<int>::max();

  for (auto *c : controlsIn(area)) {
    if (c == from)
      continue;

    const auto there = boundsIn(*area.root, *c);

    // On the same row: overlapping from top to bottom.
    if (there.getBottom() <= here.getY() || there.getY() >= here.getBottom())
      continue;

    const int distance = right ? there.getCentreX() - here.getCentreX()
                               : here.getCentreX() - there.getCentreX();

    if (distance <= 0)
      continue;

    // The nearest, and of two as near, the one closer in height.
    const int score =
        distance * 4 + std::abs(there.getCentreY() - here.getCentreY());

    if (score < bestDistance) {
      bestDistance = score;
      best = c;
    }
  }

  return best;
}

juce::Component *FocusNavigator::enterArea(const Area &area) {
  const auto controls = controlsIn(area);

  // The control the area last had, while it is still in view. One scrolled
  // out or folded away gives way to the first.
  if (auto it = lastIn.find(area.root); it != lastIn.end())
    if (auto *last = it->second.getComponent();
        last != nullptr &&
        std::find(controls.begin(), controls.end(), last) != controls.end())
      return last;

  return controls.empty() ? nullptr : controls.front();
}

juce::Component *FocusNavigator::move(juce::Component *from, Move move) {
  if (!areas)
    return nullptr;

  const auto all = areas();
  const int current = areaOf(all, from);

  // Picks up any control made since the window opened.
  for (const auto &area : all)
    if (area.root != nullptr)
      prepare(*area.root);

  juce::Component *target = nullptr;
  int targetArea = current;

  switch (move) {
  case Move::Next:
  case Move::Previous:
    if (current < 0) {
      // Nothing has the focus yet, so the first area takes it.
      for (int i = 0; i < (int)all.size() && target == nullptr; ++i) {
        target = enterArea(all[(size_t)i]);
        targetArea = i;
      }
    } else {
      const bool forward = move == Move::Next;
      target = stepThrough(all[(size_t)current], from, forward);

      // Past either end of the area, on into the next one in the order F6
      // takes, and round from the last to the first. With one area open, round
      // to its own start.
      const int count = (int)all.size();

      for (int tried = 1; tried <= count && target == nullptr; ++tried) {
        targetArea =
            ((current + (forward ? tried : -tried)) % count + count) % count;
        target = enterAtEdge(all[(size_t)targetArea], forward);
      }
    }
    break;

  case Move::Left:
  case Move::Right:
    if (current >= 0)
      target = beside(all[(size_t)current], from, move == Move::Right);
    break;

  case Move::NextArea:
  case Move::PreviousArea: {
    const int count = (int)all.size();
    const int step = move == Move::NextArea ? 1 : -1;
    int index = current < 0 ? (step > 0 ? -1 : count) : current;

    for (int tried = 0; tried < count && target == nullptr; ++tried) {
      index = (index + step + count) % count;
      target = enterArea(all[(size_t)index]);
      targetArea = index;
    }
    break;
  }
  }

  if (target == nullptr || targetArea < 0)
    return nullptr;

  reveal(*target, all[(size_t)targetArea]);
  lastIn[all[(size_t)targetArea].root] = target;
  return target;
}

void FocusNavigator::reveal(juce::Component &control, const Area &area) {
  // Sideways, through the viewport that holds the mixer.
  if (auto *viewport = control.findParentComponentOfClass<juce::Viewport>()) {
    if (auto *viewed = viewport->getViewedComponent()) {
      const auto at = boundsIn(*viewed, control);
      auto view = viewport->getViewArea();

      if (at.getX() < view.getX())
        view.setX(at.getX());
      else if (at.getRight() > view.getRight())
        view.setX(at.getRight() - view.getWidth());

      viewport->setViewPosition(view.getPosition());
    }
  }

  if (!area.scrolls || !scrollRowsBy)
    return;

  // Up and down, clear of the column's pinned header. A control in front of
  // the header, such as the gutter's tool button, stays where it is.
  auto *column = columnOf(area, &control);
  if (column == nullptr)
    return;

  const HeaderCap *cap = nullptr;
  for (auto *child : column->getChildren())
    if (auto *found = dynamic_cast<const HeaderCap *>(child))
      cap = found;

  auto *holder = &control;
  while (holder->getParentComponent() != column)
    holder = holder->getParentComponent();

  if (cap != nullptr && column->getIndexOfChildComponent(holder) >
                            column->getIndexOfChildComponent(cap))
    return;

  const auto at = boundsIn(*column, control);
  const int top = cap != nullptr ? cap->getBottom() : 0;

  if (at.getY() < top)
    scrollRowsBy(at.getY() - top);
  else if (at.getBottom() > column->getHeight())
    scrollRowsBy(at.getBottom() - column->getHeight());
}

std::optional<FocusNavigator::Move>
FocusNavigator::moveFor(const juce::KeyPress &key, bool onControl) {
  const auto mods = key.getModifiers();
  const bool otherModifier =
      mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown();

  if (otherModifier)
    return std::nullopt;

  if (key.getKeyCode() == juce::KeyPress::tabKey)
    return mods.isShiftDown() ? Move::Previous : Move::Next;

  if (key.getKeyCode() == juce::KeyPress::F6Key)
    return mods.isShiftDown() ? Move::PreviousArea : Move::NextArea;

  if (onControl && !mods.isShiftDown()) {
    if (key.getKeyCode() == juce::KeyPress::leftKey)
      return Move::Left;

    if (key.getKeyCode() == juce::KeyPress::rightKey)
      return Move::Right;
  }

  return std::nullopt;
}

void FocusNavigator::openMenuOf(juce::Component &control) {
  const auto centre = control.getLocalBounds().getCentre().toFloat();
  const auto now = juce::Time::getCurrentTime();
  const juce::MouseEvent click(
      juce::Desktop::getInstance().getMainMouseSource(), centre,
      juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier),
      juce::MouseInputSource::defaultPressure,
      juce::MouseInputSource::defaultOrientation,
      juce::MouseInputSource::defaultRotation,
      juce::MouseInputSource::defaultTiltX,
      juce::MouseInputSource::defaultTiltY, &control, &control, now, centre,
      now, 1, false);

  juce::Component::SafePointer<juce::Component> safe(&control);
  opener = &control;

  if (dynamic_cast<OpensMenuOnRightClick *>(&control) != nullptr)
    control.mouseDown(click);

  // Up through the parents, stopping if a menu choice took the control away.
  for (auto *at = control.getParentComponent();
       at != nullptr && safe != nullptr; at = at->getParentComponent())
    if (dynamic_cast<OpensMenuOnRightClick *>(at) != nullptr)
      at->mouseDown(click.getEventRelativeTo(at));

  opener = nullptr;
}

bool FocusNavigator::keyPressed(const juce::KeyPress &key,
                                juce::Component *origin) {
  const bool onControl = origin != nullptr && isControl(*origin);

  if (key == juce::KeyPress(juce::KeyPress::escapeKey) && onEscape != nullptr &&
      onEscape())
    return true;

  // A control covered by something open keeps the focus it had, and the keys
  // leave it alone.
  const bool reachable =
      onControl && (isCovered == nullptr || !isCovered(*origin));

  if (reachable &&
      key == juce::KeyPress(juce::KeyPress::F10Key,
                            juce::ModifierKeys::shiftModifier, 0)) {
    values.letGo();
    openMenuOf(*origin);
    return true;
  }

  const auto wanted = moveFor(key, onControl);

  if (!wanted)
    return reachable && values.keyPressed(*origin, key);

  // A value's gesture ends where the focus leaves its control.
  values.letGo();

  if (auto *target = move(onControl ? origin : nullptr, *wanted))
    target->grabKeyboardFocus();

  // Taken even with nowhere to go, so Left at the first channel leaves the
  // knob where it is, and Tab stays in the window.
  return true;
}

bool FocusNavigator::keyStateChanged(bool isKeyDown, juce::Component *) {
  if (!isKeyDown)
    values.keyStateChanged();

  // Left for the editor too, which lets go of the note keys.
  return false;
}

} // namespace ovt::ui
