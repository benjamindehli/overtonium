#pragma once

#include <array>
#include <cstddef>

namespace ovt {

/// Plays notes from the computer's keyboard, for the standalone without a MIDI
/// controller.
///
/// The keys are laid out as a piano: the middle letter row is the white keys
/// and the row above it the black keys, A for C up to L for D, with W, E, T,
/// Y, U, O and P between them. Z and X move an octave down and up, and C and V
/// step the velocity down and up. A starts as middle C.
///
/// Keys are letter codes in upper case. The editor reads the keyboard and
/// sends the notes, and this keeps what is held, so a repeated key starts
/// nothing and a key lifted after an octave change ends the note it started.
class ComputerKeys {
public:
  static constexpr int kLowestOctave = -5;
  static constexpr int kHighestOctave = 4;
  static constexpr std::array<int, 6> kVelocities{20, 40, 60, 80, 100, 127};

  /// A key going down. Returns whether it is one of these keys, so the editor
  /// can leave the rest to others. A note key sends its note on unless it is
  /// already held.
  template <typename Send> bool press(int key, Send &&send) {
    switch (key) {
    case 'Z':
      stepOctave(-1);
      return true;
    case 'X':
      stepOctave(1);
      return true;
    case 'C':
      stepVelocity(-1);
      return true;
    case 'V':
      stepVelocity(1);
      return true;
    default:
      break;
    }

    const auto index = noteIndex(key);
    if (index < 0)
      return false;

    auto &slot = held[(std::size_t)index];
    if (slot >= 0)
      return true;

    const auto note = 60 + 12 * octave + index;
    if (note < 0 || note > 127)
      return true;

    slot = note;
    send(note, velocity());
    return true;
  }

  /// Ends the notes of every held key that isDown says is up, with a velocity
  /// of zero.
  template <typename IsDown, typename Send>
  void releaseLifted(IsDown &&isDown, Send &&send) {
    for (std::size_t i = 0; i < held.size(); ++i)
      if (held[i] >= 0 && !isDown(kNoteKeys[i]))
        release(i, send);
  }

  /// Ends every held note, for when the window loses the keyboard.
  template <typename Send> void releaseAll(Send &&send) {
    for (std::size_t i = 0; i < held.size(); ++i)
      if (held[i] >= 0)
        release(i, send);
  }

  bool anyHeld() const noexcept {
    for (const auto note : held)
      if (note >= 0)
        return true;
    return false;
  }

  /// Moves the keys by whole octaves, or steps the velocity, stopping at the
  /// ends. For Z, X, C and V, and for the on-screen keyboard's buttons.
  void stepOctave(int by) noexcept {
    octave = octave + by < kLowestOctave    ? kLowestOctave
             : octave + by > kHighestOctave ? kHighestOctave
                                            : octave + by;
  }

  void stepVelocity(int by) noexcept {
    const auto step = (int)velocityStep + by;
    const auto last = (int)kVelocities.size() - 1;
    velocityStep = (std::size_t)(step < 0 ? 0 : step > last ? last : step);
  }

  /// The note A plays, and how many notes the keys reach from it.
  int lowestNote() const noexcept { return 60 + 12 * octave; }
  static constexpr int kKeyCount = 16;

  int currentOctave() const noexcept { return octave; }
  int velocity() const noexcept { return kVelocities[velocityStep]; }

private:
  /// The keys from C up, in the order of their notes.
  static constexpr std::array<int, 16> kNoteKeys{'A', 'W', 'S', 'E', 'D', 'F',
                                                 'T', 'G', 'Y', 'H', 'U', 'J',
                                                 'K', 'O', 'L', 'P'};

  static int noteIndex(int key) noexcept {
    for (std::size_t i = 0; i < kNoteKeys.size(); ++i)
      if (kNoteKeys[i] == key)
        return (int)i;
    return -1;
  }

  template <typename Send> void release(std::size_t index, Send &send) {
    send(held[index], 0);
    held[index] = -1;
  }

  /// The note each key started, or -1 when it is up.
  std::array<int, 16> held{-1, -1, -1, -1, -1, -1, -1, -1,
                           -1, -1, -1, -1, -1, -1, -1, -1};
  int octave = 0;
  std::size_t velocityStep = 4;
};

} // namespace ovt
