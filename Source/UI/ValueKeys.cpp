#include "ValueKeys.h"

#include <cmath>

#include "ShapeButton.h"
#include "Theme.h"

namespace ovt::ui {

namespace {
/// How long the gesture stays open and the bubble stays up after a key, in
/// milliseconds. Longer than a key's first repeat takes on any system.
constexpr int kHoldMs = 1000;

/// Whether any key that changes a value is held. JUCE's key codes are set at
/// run time on some systems, so they are read here rather than kept in a
/// table.
bool anyValueKeyDown() {
  for (auto code : {juce::KeyPress::upKey, juce::KeyPress::downKey,
                    juce::KeyPress::pageUpKey, juce::KeyPress::pageDownKey,
                    juce::KeyPress::homeKey, juce::KeyPress::endKey,
                    juce::KeyPress::deleteKey, juce::KeyPress::backspaceKey})
    if (juce::KeyPress::isKeyCurrentlyDown(code))
      return true;

  return false;
}

/// @p value on @p slider's interval and inside its range.
double onInterval(const juce::Slider &slider, double value) {
  const auto low = slider.getMinimum();
  const auto high = slider.getMaximum();
  const auto interval = slider.getInterval();

  if (interval > 0.0)
    value = low + interval * std::round((value - low) / interval);

  return juce::jlimit(low, high, value);
}
} // namespace

/// The reading over the slider, drawn as the slider draws its own bubble while
/// the pointer is on it, which JUCE gives no way to show from outside.
class ValueKeys::Bubble final : public juce::BubbleComponent {
public:
  explicit Bubble(juce::Slider &s)
      : owner(&s), font(s.getLookAndFeel().getSliderPopupFont(s)) {
    setAlwaysOnTop(true);
    setInterceptsMouseClicks(false, false);
    setAllowedPlacement(s.getLookAndFeel().getSliderPopupPlacement(s));
    setLookAndFeel(&s.getLookAndFeel());
  }

  ~Bubble() override { setLookAndFeel(nullptr); }

  juce::Slider *slider() const noexcept { return owner.getComponent(); }

  void show() {
    if (auto *s = owner.getComponent()) {
      text = s->getTextFromValue(s->getValue());
      setPosition(s);
      setVisible(true);
      repaint();
    }
  }

  void paintContent(juce::Graphics &g, int w, int h) override {
    if (auto *s = owner.getComponent()) {
      g.setFont(font);
      g.setColour(s->findColour(juce::TooltipWindow::textColourId, true));
      g.drawFittedText(text, juce::Rectangle<int>(w, h),
                       juce::Justification::centred, 1);
    }
  }

  void getContentSize(int &w, int &h) override {
    w = juce::GlyphArrangement::getStringWidthInt(font, text) + 18;
    h = (int)(font.getHeight() * 1.6f);
  }

private:
  juce::Component::SafePointer<juce::Slider> owner;
  juce::Font font;
  juce::String text;
};

ValueKeys::ValueKeys() = default;

juce::Component &ValueKeys::parentFor(juce::Slider &slider) const {
  // A slider in a panel laid over bubbleParent, such as MACROS, gets its
  // bubble in that panel, so the panel leaves it in sight.
  if (bubbleParent->isParentOf(&slider))
    return *bubbleParent;

  auto *above = bubbleParent->getParentComponent();

  for (auto *at = static_cast<juce::Component *>(&slider); at != nullptr;
       at = at->getParentComponent())
    if (at->getParentComponent() == above)
      return *at;

  return *bubbleParent;
}

ValueKeys::~ValueKeys() {
  letGo();
  reading.reset();
}

juce::Component *ValueKeys::bubble() const noexcept { return reading.get(); }

std::optional<double> ValueKeys::valueFor(juce::Slider &slider,
                                          const juce::KeyPress &key) {
  const auto mods = key.getModifiers();

  if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown())
    return std::nullopt;

  const auto code = key.getKeyCode();
  const bool shift = mods.isShiftDown();

  if (!shift) {
    if (code == juce::KeyPress::homeKey)
      return slider.getMinimum();

    if (code == juce::KeyPress::endKey)
      return slider.getMaximum();

    if (code == juce::KeyPress::deleteKey ||
        code == juce::KeyPress::backspaceKey) {
      if (!slider.isDoubleClickReturnEnabled())
        return std::nullopt;

      return onInterval(slider, slider.getDoubleClickReturnValue());
    }
  }

  double share = 0.0;

  if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey)
    share = shift ? kFineStep : kStep;
  else if (!shift && (code == juce::KeyPress::pageUpKey ||
                      code == juce::KeyPress::pageDownKey))
    share = kLargeStep;
  else
    return std::nullopt;

  const bool up =
      code == juce::KeyPress::upKey || code == juce::KeyPress::pageUpKey;
  const double direction = up ? 1.0 : -1.0;

  // Along the travel, so a skewed range steps evenly.
  const auto now = slider.getValue();
  const auto along = slider.valueToProportionOfLength(now);
  auto wanted =
      onInterval(slider, slider.proportionOfLengthToValue(juce::jlimit(
                             0.0, 1.0, along + direction * share)));

  // A control with coarse steps, such as a choice, still moves one of them.
  if (juce::approximatelyEqual(wanted, onInterval(slider, now)) &&
      slider.getInterval() > 0.0)
    wanted = onInterval(slider, now + direction * slider.getInterval());

  return wanted;
}

bool ValueKeys::isPress(const juce::KeyPress &key) {
  const auto code = key.getKeyCode();

  return !key.getModifiers().isAnyModifierKeyDown() &&
         (code == juce::KeyPress::spaceKey ||
          code == juce::KeyPress::returnKey);
}

bool ValueKeys::keyPressed(juce::Component &control,
                           const juce::KeyPress &key) {
  // A switch, a button, a shape screen or a readout with a menu, which
  // Space and Enter press as a click does.
  auto *button = dynamic_cast<juce::Button *>(&control);
  auto *shape = dynamic_cast<ShapeButton *>(&control);
  auto *display = dynamic_cast<SegmentDisplay *>(&control);

  if (display != nullptr && display->onClick == nullptr)
    display = nullptr;

  if (button != nullptr || shape != nullptr || display != nullptr) {
    if (!isPress(key))
      return false;

    if (!control.isEnabled())
      return true;

    if (button != nullptr)
      button->triggerClick();
    else if (shape != nullptr)
      shape->showMenu();
    else
      display->onClick();

    return true;
  }

  auto *slider = dynamic_cast<juce::Slider *>(&control);
  if (slider == nullptr || !slider->isEnabled())
    return false;

  const auto value = valueFor(*slider, key);
  if (!value)
    return false;

  // One gesture for as long as keys keep coming to the same control.
  if (held.getComponent() != slider || drag == nullptr) {
    letGo();
    held = slider;
    drag = std::make_unique<juce::Slider::ScopedDragNotification>(*slider);
  }

  slider->setValue(*value, juce::sendNotificationSync);

  if (bubbleParent != nullptr) {
    if (reading == nullptr || reading->slider() != slider) {
      reading = std::make_unique<Bubble>(*slider);
      parentFor(*slider).addChildComponent(*reading);
    }

    reading->show();
  }

  startTimer(kHoldMs);
  return true;
}

void ValueKeys::keyStateChanged() {
  if (drag == nullptr)
    return;

  if (anyValueKeyDown())
    return;

  // The bubble stays up a moment longer, on the timer.
  letGo();
}

void ValueKeys::letGo() {
  // A slider that has gone would be reached into by the notification's
  // destructor, so it is let go of without it.
  if (held.getComponent() == nullptr)
    (void)drag.release();

  drag.reset();
  held = nullptr;
}

void ValueKeys::timerCallback() {
  stopTimer();
  letGo();
  reading.reset();
}

} // namespace ovt::ui
