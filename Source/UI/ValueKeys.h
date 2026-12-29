#pragma once

#include <memory>
#include <optional>

#include <juce_gui_basics/juce_gui_basics.h>

namespace ovt::ui {

/// Changes the focused control's value from the keyboard.
///
/// On a knob or fader, Up and Down move it a step, Shift a tenth of a step,
/// Page Up and Page Down ten steps, Home and End to either end, and Delete and
/// Backspace back to the value a double-click sets. A step is a hundredth of
/// the travel the pointer drags through, so a skewed knob moves as evenly from
/// the keys as it does under the pointer. On a switch or a button, Space and
/// Enter press it, and on a shape screen or a readout with a menu they open
/// the menu, as a click does.
///
/// A change is wrapped in the slider's own drag notifications, so the host
/// sees a gesture, the undo history takes one step, and LINK carries it across
/// the mixer as it does a drag. A key held down repeats inside one gesture,
/// which closes once the keys are let go, or a second after the last repeat in
/// a host that keeps key releases to itself.
class ValueKeys : private juce::Timer {
public:
  ValueKeys();
  ~ValueKeys() override;

  /// Where the reading's bubble goes, the component the controls sit in. A
  /// slider in a panel beside it, laid over it in the same parent, has its
  /// bubble in that panel.
  juce::Component *bubbleParent = nullptr;

  /// Changes @p control for @p key. Returns whether the key was taken.
  bool keyPressed(juce::Component &control, const juce::KeyPress &key);

  /// Closes the gesture once no key that changes a value is held.
  void keyStateChanged();

  /// Closes any gesture still open. The editor calls this before its
  /// controls go.
  void letGo();

  /// Whether a key's gesture is open.
  bool isChanging() const noexcept { return drag != nullptr; }

  /// The reading's bubble while it shows, or nullptr.
  juce::Component *bubble() const noexcept;

  /// Whether @p key is Space or Enter with no modifier, which presses a
  /// switch or a button and opens a shape screen's or a readout's menu.
  static bool isPress(const juce::KeyPress &);

  /// The value @p key asks of @p slider, or nothing for a key that changes no
  /// value. Already within the range and on the slider's interval.
  static std::optional<double> valueFor(juce::Slider &, const juce::KeyPress &);

  /// The share of the travel one press moves.
  static constexpr double kStep = 0.01;
  static constexpr double kFineStep = kStep / 10.0;
  static constexpr double kLargeStep = kStep * 10.0;

private:
  /// The component the bubble for @p slider goes in. See bubbleParent.
  juce::Component &parentFor(juce::Slider &slider) const;

  class Bubble;

  void timerCallback() override;

  juce::Component::SafePointer<juce::Slider> held;
  std::unique_ptr<juce::Slider::ScopedDragNotification> drag;
  std::unique_ptr<Bubble> reading;
};

} // namespace ovt::ui
