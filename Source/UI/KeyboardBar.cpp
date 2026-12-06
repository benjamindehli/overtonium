#include "KeyboardBar.h"

#include <cmath>

#include "LookAndFeel.h"

namespace ovt::ui {

namespace {
/// How far a black key reaches down the white keys, and how wide it is
/// against a white key.
constexpr float kBlackLength = 0.6f;
constexpr float kBlackWidth = 0.62f;

/// The softest a click plays, at the very back of a key.
constexpr int kSoftest = 12;

/// The mark along the back of the keys the computer keyboard reaches.
constexpr float kRangeMark = 2.0f;
} // namespace

// ---- PianoKeys --------------------------------------------------------------

PianoKeys::PianoKeys() {
  setTitle("Keyboard");
  setRepaintsOnMouseActivity(false);
}

bool PianoKeys::isBlack(int note) noexcept {
  switch (((note % 12) + 12) % 12) {
  case 1:
  case 3:
  case 6:
  case 8:
  case 10:
    return true;
  default:
    return false;
  }
}

int PianoKeys::whiteIndex(int note) noexcept {
  static constexpr int inOctave[12] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
  return (note / 12) * 7 + inOctave[note % 12];
}

float PianoKeys::whiteWidth() const {
  const auto whites = whiteIndex(highest) - whiteIndex(lowest) + 1;
  return (float)getWidth() / (float)juce::jmax(1, whites);
}

void PianoKeys::chooseRange() {
  // Whole octaves, as many as fit at the narrowest white key, at least one.
  const auto octaves = juce::jlimit(1, 10, getWidth() / (7 * kMinWhiteWidth));

  // Centred on the computer keys, which span about an octave and a half.
  const auto middle = computerLowest + computerCount / 2;
  auto first = (middle / 12 - octaves / 2) * 12;
  first = juce::jlimit(0, juce::jmax(0, 120 - 12 * (octaves - 1)), first);

  lowest = first;
  highest = juce::jmin(127, first + 12 * octaves - 1);
}

void PianoKeys::resized() { chooseRange(); }

void PianoKeys::setComputerRange(int lowestNote, int count) {
  if (lowestNote == computerLowest && count == computerCount)
    return;

  computerLowest = lowestNote;
  computerCount = count;
  chooseRange();
  repaint();
}

void PianoKeys::setHeld(const std::array<bool, 128> &now) {
  if (now == held)
    return;

  for (int note = lowest; note <= highest; ++note)
    if (now[(size_t)note] != held[(size_t)note])
      repaint(keyBounds(note).expanded(2.0f).getSmallestIntegerContainer());

  held = now;
}

juce::Rectangle<float> PianoKeys::keyBounds(int note) const {
  const auto width = whiteWidth();
  const auto height = (float)getHeight();

  if (!isBlack(note)) {
    const auto x = (float)(whiteIndex(note) - whiteIndex(lowest)) * width;
    return {x, 0.0f, width, height};
  }

  // Centred on the line between the white keys either side.
  const auto x = (float)(whiteIndex(note) - whiteIndex(lowest) + 1) * width;
  const auto blackWidth = width * kBlackWidth;
  return {x - blackWidth * 0.5f, 0.0f, blackWidth, height * kBlackLength};
}

int PianoKeys::noteAt(juce::Point<float> p) const {
  if (!getLocalBounds().toFloat().contains(p))
    return -1;

  // Black keys first, since they stand over the white ones.
  for (int note = lowest; note <= highest; ++note)
    if (isBlack(note) && keyBounds(note).contains(p))
      return note;

  for (int note = lowest; note <= highest; ++note)
    if (!isBlack(note) && keyBounds(note).contains(p))
      return note;

  return -1;
}

int PianoKeys::velocityAt(juce::Point<float> p) const {
  const auto note = noteAt(p);
  if (note < 0)
    return 0;

  const auto key = keyBounds(note);
  const auto along =
      juce::jlimit(0.0f, 1.0f, (p.y - key.getY()) / key.getHeight());
  return juce::jlimit(1, 127,
                      kSoftest + (int)std::lround(along * (127 - kSoftest)));
}

void PianoKeys::playMouseNote(int note, int velocity) {
  if (note == mouseNote)
    return;

  if (mouseNote >= 0 && onNote)
    onNote(mouseNote, 0);

  mouseNote = note;

  if (note >= 0 && onNote)
    onNote(note, velocity);
}

void PianoKeys::mouseDown(const juce::MouseEvent &e) {
  if (e.mods.isPopupMenu())
    return;

  playMouseNote(noteAt(e.position), velocityAt(e.position));
}

void PianoKeys::mouseDrag(const juce::MouseEvent &e) {
  if (e.mods.isPopupMenu())
    return;

  playMouseNote(noteAt(e.position), velocityAt(e.position));
}

void PianoKeys::mouseUp(const juce::MouseEvent &) { playMouseNote(-1, 0); }

void PianoKeys::letGo() { playMouseNote(-1, 0); }

void PianoKeys::paint(juce::Graphics &g) {
  const auto lit = [this](int note) {
    return held[(size_t)note] || note == mouseNote;
  };

  // The keys sit in a dark well, the same as the switches' wells.
  g.setColour(juce::Colour(0xff1a1f26));
  g.fillRoundedRectangle(getLocalBounds().toFloat(), 2.0f);

  // A held key lit from behind the way a lamp cap is: the warm lamp through
  // the plastic, brightest a little above the middle and falling off towards
  // its sides, with a trace of the lamp cast round it.
  const auto paintLamp = [&g](juce::Rectangle<float> face, float corner) {
    const auto lamp = OvertoniumLookAndFeel::lampFace(lampLit, true);

    g.setColour(lampLit.withAlpha(0.18f));
    g.fillRoundedRectangle(face.expanded(1.0f, 0.0f), corner);

    juce::ColourGradient down(lamp.darker(0.10f), face.getX(), face.getY(),
                              lamp.darker(0.16f), face.getX(), face.getBottom(),
                              false);
    down.addColour(0.46, lamp.brighter(0.085f));
    g.setGradientFill(down);
    g.fillRoundedRectangle(face, corner);

    const auto edge = juce::Colours::black.withAlpha(0.13f);
    juce::ColourGradient sides(edge, face.getX(), face.getCentreY(), edge,
                               face.getRight(), face.getCentreY(), false);
    sides.addColour(0.28, juce::Colours::transparentBlack);
    sides.addColour(0.72, juce::Colours::transparentBlack);
    g.setGradientFill(sides);
    g.fillRoundedRectangle(face, corner);
  };

  // The white keys, in the plastic the panel's caps are moulded in, a dark
  // line between each. Light at the back and a little darker towards the
  // front edge, with a lip along the front.
  for (int note = lowest; note <= highest; ++note) {
    if (isBlack(note))
      continue;

    const auto key = keyBounds(note).reduced(0.5f, 0.0f).withTrimmedTop(1.0f);
    const auto face = key.withTrimmedBottom(1.0f);
    const auto on = lit(note);
    const auto base = OvertoniumLookAndFeel::lampFace(lampLit, on);

    if (on) {
      paintLamp(face, 1.5f);
    } else {
      g.setGradientFill(juce::ColourGradient(
          base.brighter(0.08f), face.getX(), face.getY(), base.darker(0.12f),
          face.getX(), face.getBottom(), false));
      g.fillRoundedRectangle(face, 1.5f);
    }

    g.setColour(base.darker(0.45f));
    g.fillRect(face.withTop(face.getBottom() - 3.0f).reduced(0.5f, 0.0f));

    g.setColour(juce::Colours::white.withAlpha(on ? 0.25f : 0.12f));
    g.fillRect(face.withWidth(1.0f).withTrimmedBottom(3.0f));
  }

  // The black keys, over them, in the dark well colour, lit the same way.
  for (int note = lowest; note <= highest; ++note) {
    if (!isBlack(note))
      continue;

    const auto key = keyBounds(note).reduced(0.5f, 0.0f);
    const auto corner = juce::jmin(1.7f, key.getWidth() * 0.15f);

    g.setColour(juce::Colour(0xff0e1116));
    g.fillRoundedRectangle(key.expanded(1.0f, 0.0f).withTrimmedTop(-1.0f),
                           corner);

    const auto face = key.reduced(1.0f, 0.0f).withTrimmedBottom(2.0f);

    if (lit(note)) {
      paintLamp(face, corner);
    } else {
      g.setGradientFill(juce::ColourGradient(
          juce::Colour(0xff2c333d), face.getX(), face.getY(),
          juce::Colour(0xff1c2128), face.getX(), face.getBottom(), false));
      g.fillRoundedRectangle(face, corner);
      g.setColour(juce::Colours::white.withAlpha(0.08f));
      g.fillRect(face.withHeight(1.0f).reduced(1.0f, 0.0f));
    }
  }

  // Where the computer keys reach, a line along the back of those keys.
  const auto from = juce::jmax(lowest, computerLowest);
  const auto to = juce::jmin(highest, computerLowest + computerCount - 1);

  if (from <= to) {
    const auto left = keyBounds(from).getX();
    const auto right = keyBounds(to).getRight();
    g.setColour(colours::accent.withAlpha(0.85f));
    g.fillRect(juce::Rectangle<float>(left + 1.0f, 0.0f, right - left - 2.0f,
                                      kRangeMark));
  }

  // The octave names on the Cs, small, at the front edge.
  g.setFont(makeFont(8.0f, true));

  for (int note = lowest; note <= highest; ++note) {
    if (note % 12 != 0)
      continue;

    const auto key = keyBounds(note);
    g.setColour(OvertoniumLookAndFeel::lampLegend().withAlpha(0.7f));
    g.drawText(KeyboardBar::noteName(note),
               key.withTrimmedBottom(3.0f).withTop(key.getBottom() - 14.0f),
               juce::Justification::centredBottom, false);
  }
}

// ---- PlayWheel --------------------------------------------------------------

namespace {
/// How far the wheel turns each way from the middle, in radians. Less than a
/// quarter turn, so the mark stays on the face at either end.
constexpr float kTurn = 1.15f;

/// How far apart the ridges on the wheel's rim are, in radians.
constexpr float kRidgeStep = 0.16f;

/// The space between the slot and the edge of the component, top and bottom.
constexpr float kSlotEnds = 1.0f;
} // namespace

PlayWheel::PlayWheel(bool isBipolar, bool returns)
    : bipolar(isBipolar), springsBack(returns) {
  setRepaintsOnMouseActivity(false);
}

juce::Rectangle<float> PlayWheel::faceBounds() const {
  const auto slot =
      getLocalBounds()
          .toFloat()
          .withSizeKeepingCentre((float)kWheelWidth, (float)getHeight())
          .reduced(0.0f, kSlotEnds);
  return slot.reduced(2.0f, 2.0f);
}

float PlayWheel::valueAt(float y) const {
  const auto face = faceBounds();
  const auto radius = juce::jmax(1.0f, face.getHeight() * 0.5f);
  const auto reach = std::sin(kTurn);
  const auto along =
      juce::jlimit(-reach, reach, (face.getCentreY() - y) / radius);
  const auto signedTurn = std::asin(along) / kTurn;
  return bipolar ? signedTurn : (signedTurn + 1.0f) * 0.5f;
}

void PlayWheel::place(float now) {
  now = juce::jlimit(bipolar ? -1.0f : 0.0f, 1.0f, now);

  // Repainted only when the mark moves a visible amount.
  if (std::abs(now - value) < 0.002f)
    return;

  value = now;
  repaint();
}

void PlayWheel::show(float now) {
  if (!dragging)
    place(now);
}

void PlayWheel::mouseDown(const juce::MouseEvent &e) {
  if (e.mods.isPopupMenu())
    return;

  dragging = true;
  const auto now = valueAt(e.position.y);
  place(now);

  if (onMove)
    onMove(now);
}

void PlayWheel::mouseDrag(const juce::MouseEvent &e) {
  if (!dragging)
    return;

  const auto now = valueAt(e.position.y);
  place(now);

  if (onMove)
    onMove(now);
}

void PlayWheel::mouseUp(const juce::MouseEvent &) { letGo(); }

void PlayWheel::letGo() {
  if (!dragging)
    return;

  dragging = false;

  if (springsBack) {
    place(0.0f);

    if (onMove)
      onMove(0.0f);
  }
}

void PlayWheel::paint(juce::Graphics &g) {
  const auto face = faceBounds();
  const auto slot = face.expanded(2.0f, 2.0f);

  // A slot cut into the panel, the wheel standing in it.
  paintRecess(g, slot, 3.0f);
  g.setColour(juce::Colour(0xff0e1116));
  g.fillRoundedRectangle(slot, 3.0f);

  // The rim, lit from the front: brightest where it faces the player and
  // falling away to dark where it turns into the slot.
  {
    juce::ColourGradient rim(juce::Colour(0xff15191f), face.getX(), face.getY(),
                             juce::Colour(0xff15191f), face.getX(),
                             face.getBottom(), false);
    rim.addColour(0.5, juce::Colour(0xff3a424d));
    g.setGradientFill(rim);
    g.fillRoundedRectangle(face, 2.0f);
  }

  const auto radius = face.getHeight() * 0.5f;
  const auto centreY = face.getCentreY();
  const auto angle = turn() * kTurn;

  // Ridges across the rim, which roll with the wheel, closer together and
  // fainter towards the ends where the rim turns away.
  const auto ridges = face.reduced(1.5f, 0.0f);
  const auto first =
      std::ceil((-juce::MathConstants<float>::halfPi - angle) / kRidgeStep);

  for (auto k = first;; k += 1.0f) {
    const auto onRim = angle + k * kRidgeStep;
    if (onRim >= juce::MathConstants<float>::halfPi)
      break;

    const auto y = centreY - radius * std::sin(onRim);
    const auto facing = std::cos(onRim);
    g.setColour(juce::Colours::black.withAlpha(0.55f * facing));
    g.fillRect(ridges.getX(), y, ridges.getWidth(), 1.0f);
    g.setColour(juce::Colours::white.withAlpha(0.07f * facing));
    g.fillRect(ridges.getX(), y + 1.0f, ridges.getWidth(), 1.0f);
  }

  // The middle, marked on the panel each side of the slot, for a wheel that
  // rests there.
  if (bipolar) {
    g.setColour(colours::accent.withAlpha(0.34f));
    g.fillRect(slot.getX() - 4.0f, centreY - 0.5f, 3.0f, 1.0f);
    g.fillRect(slot.getRight() + 1.0f, centreY - 0.5f, 3.0f, 1.0f);
  }

  // The mark on the rim, lit in the screens' colour, which turns with the
  // wheel.
  const auto markY = centreY - radius * std::sin(angle);
  const auto markHeight = juce::jmax(1.5f, 3.0f * std::cos(angle));
  g.setColour(colours::accent);
  g.fillRoundedRectangle(face.getX() + 1.0f, markY - markHeight * 0.5f,
                         face.getWidth() - 2.0f, markHeight, 1.0f);
}

// ---- KeyboardBar ------------------------------------------------------------

juce::String KeyboardBar::noteName(int note) {
  static constexpr const char *names[12] = {"C",  "C#", "D",  "D#", "E",  "F",
                                            "F#", "G",  "G#", "A",  "A#", "B"};
  return juce::String(names[((note % 12) + 12) % 12]) +
         juce::String(note / 12 - 1);
}

namespace {
/// The screens over the octave and velocity buttons, and the square buttons.
constexpr int kStepScreenHeight = 26;
constexpr int kStepButton = 26;
constexpr int kStepGap = 5;

/// How wide each wheel's column stands, room for its caption.
constexpr int kWheelColumn = 46;
} // namespace

int KeyboardBar::stepColumnWidth() const {
  return juce::jmax(octave.naturalWidth(kStepScreenHeight),
                    velocity.naturalWidth(kStepScreenHeight),
                    2 * kStepButton + kStepGap);
}

void KeyboardBar::resized() {
  OptionBar::resized();

  // Each screen over its two buttons, centred above the caption, and each
  // wheel standing the height of a dial.
  for (int group : {0, 2})
    for (const auto &item : itemsOf(group)) {
      const auto dial = LabelledKnob::dialBounds(item.line);
      const auto x = item.control->getX();
      const auto width = item.control->getWidth();

      if (group == 2) {
        item.control->setBounds(x, dial.getY(), width, dial.getHeight());
        continue;
      }

      const auto top =
          dial.getY() +
          (dial.getHeight() - kStepScreenHeight - kStepGap - kStepButton) / 2;
      item.control->setBounds(x, top, width, kStepScreenHeight);

      auto &lower = item.control == &octave ? octaveLower : velocityLower;
      auto &higher = item.control == &octave ? octaveHigher : velocityHigher;
      const auto buttonY = top + kStepScreenHeight + kStepGap;
      lower.setVisible(item.control->isVisible());
      higher.setVisible(item.control->isVisible());
      lower.setBounds(x, buttonY, kStepButton, kStepButton);
      higher.setBounds(x + width - kStepButton, buttonY, kStepButton,
                       kStepButton);
    }
}

KeyboardBar::KeyboardBar() : OptionBar("KEYBOARD", kRowHeight) {
  const auto step = [](GlowButton &button, const char *word, const char *title,
                       const char *tooltip) {
    button.setButtonText(word);
    button.setTitle(title);
    button.setTooltip(tooltip);
    button.setColour(juce::TextButton::textColourOnId, lampLit);
    button.setWantsKeyboardFocus(false);
  };

  step(octaveLower, "-", "Octave down",
       "Moves the computer keys an octave down. Z does the same");
  step(octaveHigher, "+", "Octave up",
       "Moves the computer keys an octave up. X does the same");
  step(velocityLower, "-", "Softer",
       "Makes the computer keys play softer. C does the same");
  step(velocityHigher, "+", "Harder",
       "Makes the computer keys play harder. V does the same");

  octaveLower.onClick = [this] {
    if (onOctaveStep)
      onOctaveStep(-1);
  };
  octaveHigher.onClick = [this] {
    if (onOctaveStep)
      onOctaveStep(1);
  };
  velocityLower.onClick = [this] {
    if (onVelocityStep)
      onVelocityStep(-1);
  };
  velocityHigher.onClick = [this] {
    if (onVelocityStep)
      onVelocityStep(1);
  };

  octave.setTitle("Computer keys octave");
  octave.setTooltip("The note A plays on the computer keyboard");
  velocity.setTitle("Computer keys velocity");
  velocity.setTooltip("How hard the computer keys play, 1 to 127");

  piano.onNote = [this](int note, int vel) {
    if (onNote)
      onNote(note, vel);
  };

  bend.setTitle("Pitch bend");
  wheel.setTitle("Mod wheel");
  pressure.setTitle("Pressure");
  bend.setTooltip("Drag to bend the pitch. It goes back to the middle when "
                  "let go");
  wheel.setTooltip("Drag to move the mod wheel. It stays where it is left");
  pressure.setTooltip("Drag to press harder on the keys held. It goes back to "
                      "nought when let go");

  bend.onMove = [this](float v) {
    if (onBend)
      onBend(v);
  };
  wheel.onMove = [this](float v) {
    if (onWheel)
      onWheel(v);
  };
  pressure.onMove = [this](float v) {
    if (onPressure)
      onPressure(v);
  };

  // The buttons stand under their screens, placed by resized.
  for (auto *button :
       {&octaveLower, &octaveHigher, &velocityLower, &velocityHigher})
    addAndMakeVisible(button);

  addGroup({{&octave, stepColumnWidth(), "OCTAVE"},
            {&velocity, stepColumnWidth(), "VELOCITY"}});

  {
    Item keysItem{&piano, 7 * PianoKeys::kMinWhiteWidth * 2, {}};
    keysItem.fills = true;
    keysItem.stretches = true;
    addGroup({keysItem});
  }

  addGroup({{&bend, kWheelColumn, "PITCH"},
            {&wheel, kWheelColumn, "WHEEL"},
            {&pressure, kWheelColumn, "PRESSURE"}});

  showComputerKeys(60, 16, 100);
}

void KeyboardBar::letGo() {
  piano.letGo();
  bend.letGo();
  wheel.letGo();
  pressure.letGo();
}

void KeyboardBar::showComputerKeys(int lowest, int count, int vel) {
  octave.setReading(noteName(lowest), true);
  velocity.setReading(juce::String(vel), true);
  piano.setComputerRange(lowest, count);
}

void KeyboardBar::showPlaying(const std::array<bool, 128> &held, float bendNow,
                              float wheelNow, float pressureNow) {
  piano.setHeld(held);
  bend.show(bendNow);
  wheel.show(wheelNow);
  pressure.show(pressureNow);
}

} // namespace ovt::ui
