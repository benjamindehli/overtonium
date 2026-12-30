#include "Recording.h"

#include <algorithm>
#include <memory>
#include <utility>

namespace ovt::recording {

juce::String read(const juce::File &file, std::vector<float> &samples,
                  double &sampleRate) {
  samples.clear();
  sampleRate = 0.0;

  if (!file.existsAsFile())
    return file.getFileName() + " cannot be found.";

  juce::AudioFormatManager formats;
  formats.registerBasicFormats();

  const std::unique_ptr<juce::AudioFormatReader> reader(
      formats.createReaderFor(file));

  if (reader == nullptr)
    return file.getFileName() +
           " is not a WAV, AIFF or FLAC file Overtonium can read.";

  if (reader->sampleRate <= 0.0 || reader->numChannels == 0 ||
      reader->lengthInSamples <= 0)
    return file.getFileName() + " holds no sound.";

  const auto wanted =
      (juce::int64)(resynthesis::kLongestSeconds * reader->sampleRate);
  const auto length = (int)std::min(reader->lengthInSamples, wanted);
  const auto channels = (int)reader->numChannels;

  juce::AudioBuffer<float> buffer(channels, length);

  if (!reader->read(&buffer, 0, length, 0, true, true))
    return file.getFileName() + " could not be read to the end.";

  // Mixed down as a mean, so a stereo file keeps the level of either side.
  samples.assign((size_t)length, 0.0f);

  for (int c = 0; c < channels; ++c) {
    const auto *from = buffer.getReadPointer(c);

    for (int i = 0; i < length; ++i)
      samples[(size_t)i] += from[i] / (float)channels;
  }

  sampleRate = reader->sampleRate;
  return {};
}

juce::String explain(resynthesis::Outcome outcome,
                     const juce::String &fileName) {
  switch (outcome) {
  case resynthesis::Outcome::Made:
    return {};

  case resynthesis::Outcome::TooShort:
    return fileName + " is too short. It needs at least 50 ms of one note.";

  case resynthesis::Outcome::Silent:
    return fileName + " is silent.";

  case resynthesis::Outcome::NoPitch:
    return "Overtonium could not find a pitch in " + fileName +
           ". It needs one note, rather than a chord or a drum.";
  }

  return {};
}

Measurement::Measurement() : juce::Thread("Overtonium recording") {}

Measurement::~Measurement() {
  // It cannot be stopped part way, and it is short, so it is waited for.
  stopThread(-1);
}

bool Measurement::start(std::vector<float> newSamples, double newSampleRate,
                        Done newDone) {
  if (isThreadRunning())
    return false;

  samples = std::move(newSamples);
  sampleRate = newSampleRate;
  done = std::move(newDone);

  return startThread();
}

void Measurement::run() {
  const auto result = resynthesis::analyse(samples, sampleRate);

  samples.clear();
  samples.shrink_to_fit();

  juce::MessageManager::callAsync(
      [handOver = done, result] { handOver(result); });
}

} // namespace ovt::recording
