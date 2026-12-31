#pragma once

#include <functional>
#include <vector>

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include "dsp/Resynthesis.h"

namespace ovt::recording {

/// The files "Make a preset from a recording..." offers.
inline constexpr const char *kFilePatterns = "*.wav;*.wave;*.aif;*.aiff;*.flac";

/// Reads the start of a recording, up to resynthesis::kLongestSeconds, with
/// its channels mixed to one, and for a stereo file half the left less the
/// right in `side`, which is left empty otherwise.
///
/// @returns why the file is unusable, in words for a message, or an empty
/// string when it was read.
juce::String read(const juce::File &, std::vector<float> &samples,
                  std::vector<float> &side, double &sampleRate);

/// What to tell someone when a recording gave no settings, in words for a
/// message. Empty for one that did.
juce::String explain(resynthesis::Outcome, const juce::String &fileName);

/// Measures a recording on a thread of its own, so the window keeps going
/// while it is read, and hands what it made to `done` on the message thread.
///
/// Owned by whoever started it, never a static. Deleting it waits for a
/// measurement under way to finish, which takes a second or two at most, so
/// no thread outlives its owner. `done` can still arrive after its owner has
/// gone, so it must check for that.
class Measurement : private juce::Thread {
public:
  using Done = std::function<void(const resynthesis::Result &)>;

  Measurement();
  ~Measurement() override;

  /// False while one is still being measured, when this one is left alone.
  bool start(std::vector<float> samples, std::vector<float> side,
             double sampleRate, Done done);

  bool isBusy() const { return isThreadRunning(); }

private:
  void run() override;

  std::vector<float> samples, side;
  double sampleRate = 0.0;
  Done done;
};

} // namespace ovt::recording
