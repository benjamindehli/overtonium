#pragma once

#include <functional>

#include <juce_gui_basics/juce_gui_basics.h>

namespace ovt::ui {

/// A question with two answers, as a card over the dimmed mixer.
///
/// Drawn in the window. A modal dialog is unavailable to a plugin and would
/// stall a host scanning plugins. Answered only by its buttons. A click beside
/// the card is ignored.
class Notice final : public juce::Component {
public:
  Notice();

  /// Puts the question up, replacing any already showing.
  void show(const juce::String &title, const juce::String &message,
            const juce::String &primary, const juce::String &secondary,
            std::function<void()> onPrimary, std::function<void()> onSecondary);

  bool isShowing() const noexcept { return isVisible(); }

  /// Answers with the second button, as Escape does.
  void decline() { answer(secondaryAction); }

  /// Called once the card is up, and once it is put away with whether the
  /// keyboard focus was in it, before the answer runs. The window moves the
  /// focus in and back out with these.
  std::function<void()> onShown;
  std::function<void(bool hadFocus)> onClosed;

  /// The message showing, for the tests.
  const juce::String &getMessage() const noexcept { return message; }

  /// The two answers, for the tests, which press them.
  juce::TextButton &primaryButton() noexcept { return primary; }
  juce::TextButton &secondaryButton() noexcept { return secondary; }

  void paint(juce::Graphics &) override;
  void resized() override;

private:
  juce::String heading, message;
  juce::TextButton primary, secondary;
  std::function<void()> primaryAction, secondaryAction;
  juce::Rectangle<int> card;

  /// Puts the card away and runs the chosen answer.
  void answer(const std::function<void()> &action);
};

} // namespace ovt::ui
