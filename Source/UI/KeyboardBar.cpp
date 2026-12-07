#include "KeyboardBar.h"

#include <cmath>

#include "../dsp/Exact.h"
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

/// How far a lit key's glow reaches onto the keys beside it.
constexpr float kSpill = 5.0f;

/// The filament's colour as it dies down, before it goes dark.
const juce::Colour kEmber{0xffd8480c};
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

float PianoKeys::brightnessFor(int velocity) noexcept {
  // From dark at nought, where only the key going down shows it is held, to
  // a little brighter than full for the hardest note.
  return kHardest * juce::jlimit(0.0f, 1.0f, (float)velocity / 127.0f);
}

void PianoKeys::setHeld(const std::array<juce::uint8, 128> &now) {
  if (now == held)
    return;

  held = now;
  startGlowing();
}

void PianoKeys::startGlowing() {
  for (int note = 0; note < 128; ++note)
    if (!exactly(glow[(size_t)note], glowTarget(note)) ||
        !exactly(press[(size_t)note], isLit(note) ? 1.0f : 0.0f)) {
      if (!isTimerRunning())
        startTimerHz(60);
      return;
    }
}

void PianoKeys::timerCallback() { advanceGlow(1.0 / 60.0); }

void PianoKeys::advanceGlow(double seconds) {
  const auto up = (float)(1.0 - std::exp(-seconds / kWarmUp));
  const auto down = (float)(1.0 - std::exp(-seconds / kAfterglow));
  const auto travel = (float)(1.0 - std::exp(-seconds / kTravel));
  bool moving = false;

  // Moves a value towards its target, settling once the step is too small
  // to see. Says whether it changed.
  const auto follow = [&moving](float &value, float target, float rate) {
    if (exactly(value, target))
      return false;

    value += (target - value) * rate;

    if (std::abs(target - value) < 0.004f)
      value = target;
    else
      moving = true;

    return true;
  };

  for (int note = 0; note < 128; ++note) {
    const auto target = glowTarget(note);
    auto &level = glow[(size_t)note];
    const auto glowed = follow(level, target, target > level ? up : down);
    const auto moved =
        follow(press[(size_t)note], isLit(note) ? 1.0f : 0.0f, travel);

    // The key and the glow it casts on its neighbours.
    if ((glowed || moved) && note >= lowest && note <= highest)
      repaint(keyBounds(note)
                  .withY(0.0f)
                  .withHeight((float)getHeight())
                  .expanded(kSpill + 2.0f, 0.0f)
                  .getSmallestIntegerContainer());
  }

  if (!moving)
    stopTimer();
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
  mouseVelocity = note >= 0 ? velocity : 0;
  startGlowing();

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
  // The keys sit in a dark well, the same as the switches' wells.
  g.setColour(juce::Colour(0xff1a1f26));
  g.fillRoundedRectangle(getLocalBounds().toFloat(), 2.0f);

  const auto level = [this](int note) {
    return note >= 0 && note < 128 ? glow[(size_t)note] : 0.0f;
  };

  // The filament's colour at a brightness: the lamp's amber when it is full,
  // deeper and redder as it dims, the way a bulb dies down.
  const auto filament = [](float brightness) {
    return kEmber.interpolatedWith(lampLit, std::pow(brightness, 0.6f));
  };

  // A key lit from behind, over its unlit face, as strong as the lamp is
  // bright. The light gathers in a soft spot towards the back of the key,
  // where the bulb sits, and falls away towards the front and the sides.
  const auto paintLamp = [&g, &filament](juce::Rectangle<float> face,
                                         float corner, float brightness,
                                         float plastic) {
    // Dimmer, the lamp shows its own colour more and the plastic's white less.
    // Past full, for the hardest notes, the plastic itself gets brighter.
    const auto over = juce::jmax(0.0f, brightness - 1.0f);
    const auto lamp =
        OvertoniumLookAndFeel::lampFace(filament(brightness), true)
            .interpolatedWith(filament(brightness), 1.0f - brightness)
            .brighter(0.6f * over)
            .darker(plastic);
    const auto alpha = juce::jlimit(0.0f, 1.0f, brightness * 1.25f);

    juce::ColourGradient down(lamp.darker(0.12f).withAlpha(alpha), face.getX(),
                              face.getY(), lamp.darker(0.22f).withAlpha(alpha),
                              face.getX(), face.getBottom(), false);
    down.addColour(0.3, lamp.withAlpha(alpha));
    g.setGradientFill(down);
    g.fillRoundedRectangle(face, corner);

    // The hot spot, taller than it is wide, clipped to the key.
    {
      juce::Graphics::ScopedSaveState state(g);
      juce::Path shape;
      shape.addRoundedRectangle(face, corner);
      g.reduceClipRegion(shape);

      const auto centre = juce::Point<float>(
          face.getCentreX(), face.getY() + face.getHeight() * 0.3f);
      const auto stretch = juce::jmax(
          1.0f, face.getHeight() / juce::jmax(1.0f, face.getWidth()) * 0.55f);
      g.addTransform(
          juce::AffineTransform::scale(1.0f, stretch, centre.x, centre.y));

      const auto radius = face.getWidth() * 0.9f;
      juce::ColourGradient spot(
          juce::Colours::white.withAlpha(0.42f * brightness), centre.x,
          centre.y, lamp.withAlpha(0.0f), centre.x + radius, centre.y, true);
      spot.addColour(0.35, lamp.brighter(0.2f).withAlpha(0.3f * brightness));
      g.setGradientFill(spot);
      g.fillEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f)
                        .withCentre(centre));
    }

    const auto edge = juce::Colours::black.withAlpha(0.14f * alpha);
    juce::ColourGradient sides(edge, face.getX(), face.getCentreY(), edge,
                               face.getRight(), face.getCentreY(), false);
    sides.addColour(0.25, juce::Colours::transparentBlack);
    sides.addColour(0.75, juce::Colours::transparentBlack);
    g.setGradientFill(sides);
    g.fillRoundedRectangle(face, corner);
  };

  // The white keys, in the plastic the panel's caps are moulded in, a dark
  // line between each. Light at the back and a little darker towards the
  // front edge, with a lip along the front.
  const auto unlit = OvertoniumLookAndFeel::lampFace(lampLit, false);

  for (int note = lowest; note <= highest; ++note) {
    if (isBlack(note))
      continue;

    const auto key = keyBounds(note).reduced(0.5f, 0.0f).withTrimmedTop(1.0f);
    const auto face = key.withTrimmedBottom(1.0f);
    const auto brightness = level(note);
    const auto down = pressOf(note);

    g.setGradientFill(juce::ColourGradient(
        unlit.brighter(0.08f), face.getX(), face.getY(), unlit.darker(0.12f),
        face.getX(), face.getBottom(), false));
    g.fillRoundedRectangle(face, 1.5f);

    if (brightness > 0.0f)
      paintLamp(face, 1.5f, brightness, 0.0f);

    // The lip along the front, less of it showing while the key is down.
    // Lit, it glows a deeper orange than the face, since it faces away from
    // the lamp.
    const auto lipHeight = 3.0f - 2.0f * down;
    const auto lip =
        face.withTop(face.getBottom() - lipHeight).reduced(0.5f, 0.0f);
    g.setColour(unlit.darker(0.45f));
    g.fillRect(lip);

    if (brightness > 0.0f) {
      g.setColour(
          filament(brightness).darker(0.35f).withAlpha(0.75f * brightness));
      g.fillRect(lip);
      g.setColour(juce::Colours::white.withAlpha(0.1f * brightness));
      g.fillRect(lip.withHeight(juce::jmin(1.0f, lipHeight)));
    }

    // Down, the key sits lower than the keys round it, which shade its
    // sides and its back.
    if (down > 0.0f) {
      const auto top = face.withBottom(face.getBottom() - lipHeight);
      const auto shade = juce::Colours::black.withAlpha(0.38f * down);

      g.setGradientFill(juce::ColourGradient(shade, top.getX(), top.getY(),
                                             shade.withAlpha(0.0f), top.getX(),
                                             top.getY() + 6.0f, false));
      g.fillRect(top.withHeight(6.0f));

      juce::ColourGradient sides(shade, top.getX(), top.getCentreY(), shade,
                                 top.getRight(), top.getCentreY(), false);
      const auto reach = (double)juce::jmin(0.25f, 3.0f / top.getWidth());
      sides.addColour(reach, juce::Colours::transparentBlack);
      sides.addColour(1.0 - reach, juce::Colours::transparentBlack);
      g.setGradientFill(sides);
      g.fillRect(top);

      // The walls of the keys either side, standing above it.
      g.setColour(juce::Colours::black.withAlpha(0.35f * down));
      g.fillRect(top.withWidth(1.0f));
      g.fillRect(top.withX(top.getRight() - 1.0f).withWidth(1.0f));
    }

    g.setColour(juce::Colours::white.withAlpha((0.12f + 0.13f * brightness) *
                                               (1.0f - 0.6f * down)));
    g.fillRect(face.withWidth(1.0f).withTrimmedBottom(lipHeight));
  }

  // The glow a lit white key casts: into the gaps either side of it and
  // onto the edges of the keys beside it, fading over a few pixels.
  for (int note = lowest; note <= highest; ++note) {
    const auto brightness = level(note);

    if (isBlack(note) || brightness <= 0.0f)
      continue;

    const auto key =
        keyBounds(note).withTrimmedTop(1.0f).withTrimmedBottom(4.0f);
    const auto warm = filament(brightness);

    g.setColour(warm.withAlpha(0.55f * brightness));
    g.fillRect(key.withWidth(1.0f).translated(-0.5f, 0.0f));
    g.fillRect(key.withX(key.getRight() - 0.5f).withWidth(1.0f));

    const auto cast = [&g, &warm, brightness](float from, float to,
                                              juce::Rectangle<float> band) {
      g.setGradientFill(juce::ColourGradient(
          warm.withAlpha(0.28f * brightness), from, band.getCentreY(),
          warm.withAlpha(0.0f), to, band.getCentreY(), false));
      g.fillRect(band);
    };

    cast(key.getX(), key.getX() - kSpill,
         key.withX(key.getX() - kSpill).withWidth(kSpill));
    cast(key.getRight(), key.getRight() + kSpill,
         key.withX(key.getRight()).withWidth(kSpill));
  }

  // The black keys, over them, in the dark well colour. A lit one is the
  // lamp through darker plastic, and casts its glow round its foot on the
  // white keys. An unlit one catches a lit neighbour's light on its side.
  for (int note = lowest; note <= highest; ++note) {
    if (!isBlack(note))
      continue;

    const auto key = keyBounds(note).reduced(0.5f, 0.0f);
    const auto corner = juce::jmin(1.7f, key.getWidth() * 0.15f);
    const auto brightness = level(note);

    if (brightness > 0.0f) {
      // Soft, in a few steps, each a little closer and stronger.
      const auto warm = filament(brightness);

      for (int step = 3; step >= 1; --step) {
        const auto reach = kSpill * (float)step / 3.0f;
        g.setColour(warm.withAlpha(0.09f * brightness));
        g.fillRoundedRectangle(
            key.expanded(reach, 0.0f).withTrimmedBottom(-reach),
            corner + reach);
      }
    }

    // The dark edge round the key, which takes on its own light and the
    // light of a lit white key beside it.
    const auto rim = key.expanded(1.0f, 0.0f).withTrimmedTop(-1.0f);
    g.setColour(juce::Colour(0xff0e1116));
    g.fillRoundedRectangle(rim, corner);

    if (brightness > 0.0f) {
      g.setColour(filament(brightness).withAlpha(0.45f * brightness));
      g.fillRoundedRectangle(rim, corner);
    }

    const auto rimSide = [&g, &rim, &filament](float beside, float x) {
      if (beside <= 0.0f)
        return;

      const auto warm = filament(beside);
      g.setGradientFill(juce::ColourGradient(
          warm.withAlpha(0.15f * beside), x, rim.getY(),
          warm.withAlpha(0.5f * beside), x, rim.getBottom(), false));
      g.fillRect(juce::Rectangle<float>(x, rim.getY(), 1.5f, rim.getHeight()));
    };

    rimSide(level(note - 1), rim.getX());
    rimSide(level(note + 1), rim.getRight() - 1.5f);

    // The top of the key, and its front below it, which shows less while
    // the key is down, the way the white keys' lips do.
    const auto down = pressOf(note);
    const auto frontHeight = 4.0f - 2.5f * down;
    const auto body = key.reduced(1.0f, 0.0f).withTrimmedBottom(0.5f);
    const auto front = body.withTop(body.getBottom() - frontHeight);
    const auto face = body.withBottom(front.getY());

    g.setGradientFill(juce::ColourGradient(
        juce::Colour(0xff434b57), front.getX(), front.getY(),
        juce::Colour(0xff2a3039), front.getX(), front.getBottom(), false));
    g.fillRoundedRectangle(front.withTrimmedTop(-corner), corner);

    if (brightness > 0.0f) {
      g.setColour(
          filament(brightness).darker(0.45f).withAlpha(0.65f * brightness));
      g.fillRoundedRectangle(front.withTrimmedTop(-corner), corner);
    }

    g.setGradientFill(juce::ColourGradient(
        juce::Colour(0xff2c333d), face.getX(), face.getY(),
        juce::Colour(0xff1c2128), face.getX(), face.getBottom(), false));
    g.fillRoundedRectangle(face, corner);
    g.setColour(juce::Colours::white.withAlpha(0.08f));
    g.fillRect(face.withHeight(1.0f).reduced(1.0f, 0.0f));

    if (brightness > 0.0f)
      paintLamp(face, corner, brightness, 0.12f);

    // The edge between the top and the front catches the light.
    g.setColour(juce::Colours::white.withAlpha(0.12f + 0.06f * brightness));
    g.fillRect(front.withHeight(1.0f).reduced(corner, 0.0f));

    // Down, the key sits lower and its back falls into shadow.
    if (down > 0.0f) {
      const auto shade = juce::Colours::black.withAlpha(0.35f * down);
      g.setGradientFill(juce::ColourGradient(shade, face.getX(), face.getY(),
                                             shade.withAlpha(0.0f), face.getX(),
                                             face.getY() + 6.0f, false));
      g.fillRect(face.withHeight(6.0f));
    }

    // The sides facing a lit white key pick up its light.
    const auto left = level(note - 1), right = level(note + 1);

    const auto catchLight = [&g, &face, &filament](float beside, float x) {
      if (beside <= 0.0f)
        return;

      const auto warm = filament(beside);
      g.setGradientFill(juce::ColourGradient(
          warm.withAlpha(0.05f * beside), x, face.getY(),
          warm.withAlpha(0.3f * beside), x, face.getBottom(), false));
      g.fillRect(juce::Rectangle<float>(x, face.getY(), 1.0f,
                                        face.getHeight() - 1.0f));
    };

    catchLight(left, face.getX());
    catchLight(right, face.getRight() - 1.0f);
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

void KeyboardBar::showPlaying(const std::array<juce::uint8, 128> &held,
                              float bendNow, float wheelNow,
                              float pressureNow) {
  piano.setHeld(held);
  bend.show(bendNow);
  wheel.show(wheelNow);
  pressure.show(pressureNow);
}

} // namespace ovt::ui
