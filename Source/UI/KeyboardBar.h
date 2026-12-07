#pragma once

#include <array>
#include <functional>

#include <juce_gui_basics/juce_gui_basics.h>

#include "ChannelStrip.h"
#include "OptionBars.h"
#include "Theme.h"

namespace ovt::ui {

/// Piano keys to play with the mouse, which light while they are held, from
/// the mouse, the computer keyboard or a controller.
///
/// A click near the back of a key plays it softly and one near the front edge
/// plays it hard. Dragging along the keys plays each key the pointer reaches.
///
/// A held key lights like a bulb behind the plastic, brighter the harder it
/// was played. It takes a moment to come up, glows a little after the key is
/// let go, and turns a deeper orange as it dims.
class PianoKeys : public juce::Component, private juce::Timer {
public:
  PianoKeys();

  /// The narrowest a white key is drawn. The keys shown are as many octaves
  /// as fit at this width.
  static constexpr int kMinWhiteWidth = 20;

  /// A key going down, with a velocity of 1 to 127, and the same key coming
  /// up, with a velocity of zero.
  std::function<void(int note, int velocity)> onNote;

  /// Which keys are held and how hard each was played, 1 to 127, or nought
  /// for a key that is up. The lamps follow over the next few frames, each as
  /// bright as its key was played hard.
  void setHeld(const std::array<juce::uint8, 128> &velocities);

  /// How brightly a lamp glows for a key played at a velocity: dark at
  /// nought, rising in step with the velocity to kHardest at 127.
  static float brightnessFor(int velocity) noexcept;

  /// The brightness of the hardest note, a little past full.
  static constexpr float kHardest = 1.15f;

  /// How brightly a key's lamp glows, nought to one.
  float glowOf(int note) const noexcept { return glow[(size_t)note]; }

  /// Moves every lamp on by this much time towards whether its key is held,
  /// and repaints the keys that changed. The timer calls it each frame while
  /// a lamp is moving, and the tests call it directly.
  void advanceGlow(double seconds);

  /// How long a lamp takes to come up and to die away, as time constants.
  static constexpr double kWarmUp = 0.02, kAfterglow = 0.05;

  /// How far down a key is, nought to one. Held keys go down.
  float pressOf(int note) const noexcept { return press[(size_t)note]; }

  /// How long a key takes to go down and come back up, as a time constant.
  static constexpr double kTravel = 0.012;

  /// The keys the computer keyboard reaches, which are marked along their
  /// back edge. The shown range centres on them.
  void setComputerRange(int lowest, int count);

  /// The lowest and highest keys shown, for the tests.
  int lowestShown() const noexcept { return lowest; }
  int highestShown() const noexcept { return highest; }

  /// The key under a point, or -1 for none.
  int noteAt(juce::Point<float>) const;

  /// The velocity a click at this point gives, 1 to 127.
  int velocityAt(juce::Point<float>) const;

  void paint(juce::Graphics &) override;
  void resized() override;
  void mouseDown(const juce::MouseEvent &) override;
  void mouseDrag(const juce::MouseEvent &) override;
  void mouseUp(const juce::MouseEvent &) override;

  static bool isBlack(int note) noexcept;

  /// Ends the note the mouse is holding, if any, for when the window closes
  /// with the button still down.
  void letGo();

private:
  std::array<juce::uint8, 128> held{};
  std::array<float, 128> glow{}, press{};
  int computerLowest = 60, computerCount = 16;

  /// The shown range, always from a C to a B.
  int lowest = 36, highest = 95;

  /// The key the mouse is playing, or -1, and how hard.
  int mouseNote = -1, mouseVelocity = 0;

  /// Works out the shown range from the width and the computer range.
  void chooseRange();

  /// Where a key is drawn.
  juce::Rectangle<float> keyBounds(int note) const;

  /// How wide each white key is drawn at the current size.
  float whiteWidth() const;

  /// Index of a note among the white keys, counting from C0.
  static int whiteIndex(int note) noexcept;

  void playMouseNote(int note, int velocity);

  /// The velocity a key is held at, by the mouse or as setHeld says, or
  /// nought.
  int heldVelocity(int note) const noexcept {
    return note == mouseNote
               ? juce::jmax(mouseVelocity, (int)held[(size_t)note])
               : (int)held[(size_t)note];
  }

  bool isLit(int note) const noexcept { return heldVelocity(note) > 0; }

  /// How bright a key's lamp is heading for.
  float glowTarget(int note) const noexcept {
    return isLit(note) ? brightnessFor(heldVelocity(note)) : 0.0f;
  }

  /// Starts the timer if any lamp has somewhere to go.
  void startGlowing();
  void timerCallback() override;
};

/// A wheel standing in a slot, like a keyboard's pitch and mod wheels, that
/// the mouse drags up and down. It shows what the instrument last heard, and
/// what the mouse is sending while it is held.
class PlayWheel : public juce::Component, public juce::SettableTooltipClient {
public:
  /// @param bipolar      -1 to 1 with a centre mark, else 0 to 1.
  /// @param springsBack  goes back to rest when let go: the centre, or nought.
  PlayWheel(bool bipolar, bool springsBack);

  /// How wide the wheel is drawn, centred in the component.
  static constexpr int kWheelWidth = 18;

  /// What the mouse sends, in the wheel's own range.
  std::function<void(float)> onMove;

  /// What the instrument last heard, shown while the mouse is not dragging.
  void show(float value);

  /// Where the wheel stands, in its own range.
  float getValue() const noexcept { return value; }

  /// The value a click at this height gives, the top end at the top.
  float valueAt(float y) const;

  bool isDragging() const noexcept { return dragging; }

  /// Ends a drag as if the mouse were let go.
  void letGo();

  void paint(juce::Graphics &) override;
  void mouseDown(const juce::MouseEvent &) override;
  void mouseDrag(const juce::MouseEvent &) override;
  void mouseUp(const juce::MouseEvent &) override;

private:
  const bool bipolar, springsBack;
  bool dragging = false;
  float value = 0.0f;

  /// The face of the wheel, inside its slot.
  juce::Rectangle<float> faceBounds() const;

  /// The value as -1 to 1, whatever the wheel's range.
  float turn() const noexcept { return bipolar ? value : value * 2.0f - 1.0f; }

  void place(float value);
};

/// The keyboard along the bottom of the window: octave and velocity for the
/// computer keys, each a screen over its - and + buttons, piano keys for the
/// mouse, and wheels for pitch bend, modulation and pressure.
class KeyboardBar : public OptionBar {
public:
  KeyboardBar();

  /// Taller than the other bars' rows, so the keys are long enough to aim a
  /// velocity at. The bar is 90 px with its padding.
  static constexpr int kRowHeight = 79;

  void refresh() override {}
  void resized() override;

  /// A note, as PianoKeys::onNote.
  std::function<void(int note, int velocity)> onNote;

  /// The octave and velocity buttons, each a step of -1 or 1.
  std::function<void(int step)> onOctaveStep, onVelocityStep;

  /// Bend from -1 to 1, wheel and pressure from 0 to 1.
  std::function<void(float)> onBend, onWheel, onPressure;

  /// What the computer keys are set to: the note A plays, how many notes
  /// they reach, and their velocity.
  void showComputerKeys(int lowest, int count, int velocity);

  /// What the instrument is hearing, from every source.
  void showPlaying(const std::array<juce::uint8, 128> &held, float bend,
                   float wheel, float pressure);

  /// Ends whatever the mouse is holding, as if it were let go.
  void letGo();

  PianoKeys &keys() noexcept { return piano; }
  PlayWheel &bendWheel() noexcept { return bend; }
  PlayWheel &modWheel() noexcept { return wheel; }
  PlayWheel &pressureWheel() noexcept { return pressure; }
  GlowButton &velocityDown() noexcept { return velocityLower; }
  GlowButton &velocityUp() noexcept { return velocityHigher; }
  const SegmentDisplay &octaveDisplay() const noexcept { return octave; }
  const SegmentDisplay &velocityDisplay() const noexcept { return velocity; }
  GlowButton &octaveDown() noexcept { return octaveLower; }
  GlowButton &octaveUp() noexcept { return octaveHigher; }

  /// The name of a note as the octave screen shows it, such as C4 or C-1.
  static juce::String noteName(int note);

private:
  SegmentDisplay octave{{}, SegmentDisplay::Bars::Fourteen, 3};
  SegmentDisplay velocity{{}, SegmentDisplay::Bars::Seven, 3};
  GlowButton octaveLower, octaveHigher, velocityLower, velocityHigher;
  PianoKeys piano;
  PlayWheel bend{true, true}, wheel{false, false}, pressure{false, true};

  /// How wide the octave and velocity columns stand, a screen over its two
  /// buttons.
  int stepColumnWidth() const;
};

} // namespace ovt::ui
