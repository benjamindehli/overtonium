#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <vector>

#include "Theme.h"

namespace ovt::ui {

/// The SYNC lamp on a channel strip, which restarts the partial on every
/// cycle of its note. See OscParams::sync.
///
/// A click switches it. A drag from it across the other strips' lamps sets
/// each one it crosses as the first one was set, and the whole drag is one
/// step in the undo history. A right-click falls through to the strip, whose
/// menu adds sync on every channel or none. See ui::sync.
class SyncSwitch : public GlowButton {
public:
  SyncSwitch(juce::AudioProcessorValueTreeState &state, int index0);

  void mouseDown(const juce::MouseEvent &) override;
  void mouseDrag(const juce::MouseEvent &) override;
  void mouseUp(const juce::MouseEvent &) override;

  /// The parameter this lamp switches.
  const juce::String &parameterId() const noexcept { return id; }

  /// Sets this lamp as a drag across it asks, opening a gesture on it that
  /// stays open until the drag ends. Public so a test can drag without a
  /// window. Returns false if it was already part of the drag.
  bool crossedBy(std::vector<juce::RangedAudioParameter *> &dragged, bool on);

private:
  /// The lamp under a point on the screen, if there is one in this window.
  SyncSwitch *lampAt(juce::Point<float> onScreen);

  juce::AudioProcessorValueTreeState &apvts;
  juce::String id;

  /// What a drag sets, the parameters it holds open, and where the pointer
  /// was last, so a fast drag still catches every lamp between.
  bool dragging = false;
  bool settingOn = false;
  std::vector<juce::RangedAudioParameter *> held;
  juce::Point<float> lastScreen;
};

} // namespace ovt::ui
