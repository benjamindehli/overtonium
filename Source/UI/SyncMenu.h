#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "../PluginParameters.h"
#include "../dsp/Harmonics.h"

namespace ovt::ui {

/// Sync on every channel or on none, and whether a glide sweeps the sync, at
/// the end of the menu a right-click on any channel's SYNC lamp opens.
namespace sync {

/// Item ids, clear of the LINK menu, the learn items at 9001, the glide items
/// at 9101 and the channel items at 9201.
enum MenuIds { kEvery = 9301, kNone = 9302, kGlideSweeps = 9303 };

/// Whether a parameter is one of the channels' SYNC switches.
inline bool isSyncSwitch(const juce::String &parameterId) {
  return parameterId.endsWith(juce::String("_") + params::syncSuffix);
}

/// How many partials are synced.
inline int syncedCount(juce::AudioProcessorValueTreeState &apvts) {
  int on = 0;

  for (int i = 0; i < kNumHarmonics; ++i)
    if (auto *value = apvts.getRawParameterValue(
            params::oscParamId(params::syncSuffix, i)))
      on += value->load() > 0.5f ? 1 : 0;

  return on;
}

/// Adds the two to a menu that is about to be shown, if the click landed on a
/// SYNC lamp. Greyed out where they would change nothing.
///
/// @return true if anything was added.
inline bool appendItems(juce::PopupMenu &menu,
                        juce::AudioProcessorValueTreeState &apvts,
                        const juce::String &parameterId) {
  if (!isSyncSwitch(parameterId))
    return false;

  const auto on = syncedCount(apvts);

  menu.addSeparator();
  menu.addSectionHeader("Sync (every channel)");
  menu.addItem(kEvery, "Sync every channel", on < kNumHarmonics);
  menu.addItem(kNone,
               on > 0 ? "Sync no channel (" + juce::String(on) + ")"
                      : juce::String("Sync no channel"),
               on > 0);

  if (auto *sweep = apvts.getParameter(params::syncGlideId)) {
    menu.addSeparator();
    menu.addItem(kGlideSweeps, "Glide sweeps sync", true,
                 sweep->getValue() > 0.5f);
  }

  return true;
}

/// Sets every partial's SYNC on or off as one step in the undo history.
inline void setEvery(juce::AudioProcessorValueTreeState &apvts, bool on) {
  std::vector<params::Move> moves;

  for (int i = 0; i < kNumHarmonics; ++i)
    if (auto *param =
            apvts.getParameter(params::oscParamId(params::syncSuffix, i)))
      if ((param->getValue() > 0.5f) != on)
        moves.emplace_back(param, on ? 1.0f : 0.0f);

  params::moveAsOneStep(moves);
}

/// Acts on one, if it was one of these.
///
/// @return true when the id belonged here, so the caller stops looking.
inline bool applyChoice(int result, juce::AudioProcessorValueTreeState &apvts) {
  if (result == kGlideSweeps) {
    if (auto *sweep = apvts.getParameter(params::syncGlideId))
      params::setAsOneStep(sweep, sweep->getValue() > 0.5f ? 0.0f : 1.0f);

    return true;
  }

  if (result != kEvery && result != kNone)
    return false;

  setEvery(apvts, result == kEvery);
  return true;
}

} // namespace sync
} // namespace ovt::ui
