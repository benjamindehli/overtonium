#pragma once

#include <optional>

#include <juce_data_structures/juce_data_structures.h>

#include "dsp/Temperament.h"

namespace ovt::scala {

/// What reading a Scala file gave: the tuning, or the reason it failed.
struct Reading {
  std::optional<ScaleTable> table;

  /// Why the file is unusable, in words for a message. Empty for a usable file.
  juce::String error;
};

/// Reads the text of a Scala file (.scl).
///
/// The format: lines starting with "!" are comments. The first other line is a
/// description, which may be empty. The next holds how many notes follow. Each
/// note is a line in cents, with a point, or a ratio such as 3/2 or a whole
/// number such as 2. Anything after the number on a line is ignored. The last
/// note is where the scale repeats.
///
/// Scales of 1 to ScaleTable::kMaxNotes notes are accepted, the last being
/// the period. Each key up plays the next note.
Reading read(const juce::String &text);

/// Where the session keeps the loaded file's text and the name it is shown by.
/// On the parameter tree, so it is saved and restored with the session and a
/// preset leaves it as it is.
inline const juce::Identifier kTextProperty{"overtoniumScala"};
inline const juce::Identifier kNameProperty{"overtoniumScalaName"};

/// The name of the file the session holds, or empty when it holds none.
juce::String nameIn(const juce::ValueTree &state);

/// The tuning the session holds, or equal temperament when the session holds no
/// file or an unreadable one.
ScaleTable tableIn(const juce::ValueTree &state);

/// Files longer than this are refused before they are read, since a real Scala
/// file of up to 128 notes stays far below it.
inline constexpr juce::int64 kMaxFileBytes = 256 * 1024;

} // namespace ovt::scala
