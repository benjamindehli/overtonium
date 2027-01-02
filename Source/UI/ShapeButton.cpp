#include "ShapeButton.h"
#include "SettingsMenus.h"

#include <cmath>
#include <cstring>
#include <iterator>
#include <vector>

#include "LookAndFeel.h"
#include "Theme.h"

namespace ovt::ui {

namespace {
/// How many points one turn of a curve is drawn with. The other shapes are
/// drawn from their corners.
constexpr int kCurvePoints = 48;

/// A fixed sequence drawn for the random shapes, so the glyph stays the same
/// on every repaint. One turn reads the first five. More turns read further
/// along, so the pattern keeps changing at the top of the rate knob.
constexpr float kRandomPoints[] = {
    -0.6f, 0.35f, -0.15f, 0.8f,   -0.45f, 0.55f,  -0.85f, 0.1f,
    0.7f,  -0.3f, 0.25f,  -0.7f,  0.9f,   -0.05f, 0.45f,  -0.55f,
    0.15f, 0.75f, -0.9f,  0.3f,   -0.2f,  0.6f,   -0.65f, 0.05f,
    0.85f, -0.4f, 0.4f,   -0.75f, 0.2f,   0.65f,  -0.1f,  -0.5f};

/// How many steps of the random shapes one turn holds.
constexpr int kRandomSteps = 5;

float randomPoint(int i) {
  return kRandomPoints[(size_t)i % std::size(kRandomPoints)];
}

/// The turns drawn at the bottom and top of the rate knob. Indicative only.
constexpr float kFewestTurns = 0.5f;
constexpr float kMostTurns = 4.0f;

/// After a new shape is picked, it is shown at full depth for kFlashHoldMs,
/// then eases to the depth knob's over kFlashFallMs.
constexpr double kFlashHoldMs = 350.0;
constexpr double kFlashFallMs = 450.0;

/// Menu ids well past any shape's index, so every id stays distinct from the
/// shapes'.
constexpr int kEveryChannel = 1000;
constexpr int kInPhase = 1001;

/// The first id of the "Set every channel to" submenu, one per shape after it.
constexpr int kEveryChannelTo = 2000;

/// The first id of the partials in the "Channel" submenu, one per partial.
constexpr int kPartialFrom = 3000;

/// The first id of the one-shot shapes, and of the same shapes in the "Set
/// every channel to" submenu.
constexpr int kOneShotFrom = 4000;
constexpr int kEveryChannelOneShot = 5000;

/// Following its own partial, and setting every channel to follow its own.
constexpr int kFeedback = 1002;
constexpr int kEveryChannelFeedback = 1003;

/// Following the noise channel, and setting every channel to.
constexpr int kNoise = 1004;
constexpr int kEveryChannelNoise = 1005;
} // namespace

void ShapeButton::drawShape(juce::Graphics &g, juce::Rectangle<float> area,
                            LfoShape shape, juce::Colour colour, float turns,
                            float depth) {
  turns = juce::jmax(0.05f, turns);
  depth = juce::jlimit(0.0f, 1.0f, depth);

  // The trace is built in turns along x and -1 to 1 up y, then fitted to the
  // area.
  std::vector<juce::Point<float>> points;
  const auto add = [&points](float x, float v) { points.push_back({x, v}); };
  const auto wholeTurns = (int)std::ceil(turns);

  switch (shape) {
  case LfoShape::BipolarSquare:
  case LfoShape::UnipolarSquare: {
    const float low = shape == LfoShape::BipolarSquare ? -1.0f : 0.0f;

    for (int k = 0; k < wholeTurns; ++k) {
      add((float)k, 1.0f);
      add((float)k + 0.5f, 1.0f);
      add((float)k + 0.5f, low);
      add((float)k + 1.0f, low);
    }
    break;
  }

  case LfoShape::Sawtooth:
  case LfoShape::ReverseSawtooth: {
    const float from = shape == LfoShape::Sawtooth ? -1.0f : 1.0f;

    for (int k = 0; k < wholeTurns; ++k) {
      add((float)k, from);
      add((float)k + 1.0f, -from);
    }
    break;
  }

  case LfoShape::Triangle:
    for (int k = 0; k < wholeTurns; ++k) {
      add((float)k, 0.0f);
      add((float)k + 0.25f, 1.0f);
      add((float)k + 0.75f, -1.0f);
      add((float)k + 1.0f, 0.0f);
    }
    break;

  case LfoShape::SampleAndHold: {
    const auto step = 1.0f / (float)kRandomSteps;

    for (int i = 0; i < wholeTurns * kRandomSteps; ++i) {
      add((float)i * step, randomPoint(i));
      add((float)(i + 1) * step, randomPoint(i));
    }
    break;
  }

  case LfoShape::Random: {
    // The same points the stepped one uses, eased from one to the next. One
    // turn spans the first five, so it has four gaps.
    constexpr int perGap = 12;
    const auto gap = 1.0f / (float)(kRandomSteps - 1);

    for (int i = 0; i < wholeTurns * (kRandomSteps - 1); ++i)
      for (int j = 0; j < perGap; ++j) {
        const auto u = (float)j / (float)perGap;
        const auto eased = u * u * (3.0f - 2.0f * u);
        add(((float)i + u) * gap,
            juce::jmap(eased, randomPoint(i), randomPoint(i + 1)));
      }

    add((float)(wholeTurns * (kRandomSteps - 1)) * gap,
        randomPoint(wholeTurns * (kRandomSteps - 1)));
    break;
  }

  case LfoShape::Fall:
  case LfoShape::Rise: {
    // The curve from the note's start. The screen spans a quarter as many
    // periods of the rate as a cycling shape shows turns, from an eighth of
    // the time at the bottom of the knob to the whole time at the top. The
    // curve is steep, and a longer span would show it arrived early at every
    // rate.
    const float sign = shape == LfoShape::Fall ? 1.0f : -1.0f;
    constexpr int kSteps = 96;
    constexpr float kSpan = 0.25f;

    for (int i = 0; i <= kSteps; ++i) {
      const auto x = turns * (float)i / (float)kSteps;
      add(x, sign * Lfo::oneShotLevel((double)(x * kSpan)));
    }
    break;
  }

  case LfoShape::Sine:
  case LfoShape::NumShapes:
  default: {
    const auto count = (int)std::ceil(turns * (float)kCurvePoints);

    for (int i = 0; i <= count; ++i) {
      const auto x = (float)i / (float)kCurvePoints;
      add(x, std::sin(x * 6.283185307179586f));
    }
    break;
  }
  }

  const auto midY = area.getCentreY();
  const auto amp = area.getHeight() * 0.5f * depth;
  const auto at = [&](juce::Point<float> p) {
    return juce::Point<float>(area.getX() + p.x / turns * area.getWidth(),
                              midY - p.y * amp);
  };

  // Cut at the last part turn, so the trace ends partway through a cycle.
  juce::Path path;

  for (size_t i = 0; i < points.size(); ++i) {
    auto p = points[i];

    if (p.x > turns) {
      if (i == 0)
        break;

      const auto prev = points[i - 1];
      const auto f = (turns - prev.x) / (p.x - prev.x);
      p = {turns, prev.y + (p.y - prev.y) * f};
    }

    if (i == 0)
      path.startNewSubPath(at(p));
    else
      path.lineTo(at(p));

    if (p.x >= turns)
      break;
  }

  strokeGlowing(g, path, colour, 1.3f);
}

ShapeButton::ShapeButton(juce::AudioProcessorValueTreeState &state,
                         const juce::String &parameterId, const char *suffix,
                         juce::Span<const LfoShape> shapes,
                         juce::StringArray shapeNames, int ownPartial,
                         bool offersFeedback)
    : apvts(state), id(parameterId), sharedSuffix(suffix),
      partialOf(ownPartial), feedbackOffered(offersFeedback && ownPartial >= 0),
      offered(shapes), names(std::move(shapeNames)) {
  setWantsKeyboardFocus(false);

  // Drawn over the button, which still takes every click.
  sourceDigits.setInterceptsMouseClicks(false, false);
  addChildComponent(sourceDigits);
  showSource();

  if (auto *param = apvts.getParameter(id))
    attachment =
        std::make_unique<juce::ParameterAttachment>(*param, [this](float) {
          showSource();
          startFlash();
          repaint();

          if (onChange != nullptr)
            onChange();
        });
}

void ShapeButton::offerOneShots(juce::Span<const LfoShape> shapes,
                                juce::StringArray shapeNames, int fromIndex) {
  oneShots = shapes;
  oneShotNames = std::move(shapeNames);
  oneShotFrom = fromIndex;
  repaint();
}

int ShapeButton::selectedOneShot() const {
  if (oneShotFrom < 0)
    return -1;

  const auto k = settings::choiceIndex(apvts, id) - oneShotFrom;
  return k >= 0 && k < (int)oneShots.size() ? k : -1;
}

void ShapeButton::followKnobs(const juce::String &rateId,
                              const juce::String &depthId) {
  rateParam = apvts.getParameter(rateId);
  depthParam = apvts.getParameter(depthId);

  const auto redraw = [this](float) { repaint(); };

  rateAttachment.reset();
  depthAttachment.reset();

  if (rateParam != nullptr)
    rateAttachment =
        std::make_unique<juce::ParameterAttachment>(*rateParam, redraw);

  if (depthParam != nullptr)
    depthAttachment =
        std::make_unique<juce::ParameterAttachment>(*depthParam, redraw);

  repaint();
}

float ShapeButton::shownTurns() const {
  if (rateParam == nullptr)
    return 1.0f;

  // The knob's travel, so the count grows evenly as it turns.
  return kFewestTurns *
         std::pow(kMostTurns / kFewestTurns, rateParam->getValue());
}

float ShapeButton::shownDepth() const {
  // The knob's travel. Pitch depth is skewed toward small values, and its
  // cents would leave the trace almost flat over most of the knob.
  const auto target = depthParam != nullptr ? depthParam->getValue() : 1.0f;

  if (flashStartMs < 0.0)
    return target;

  const auto elapsed = juce::Time::getMillisecondCounterHiRes() - flashStartMs;

  if (elapsed < kFlashHoldMs)
    return 1.0f;

  const auto u =
      (float)juce::jmin(1.0, (elapsed - kFlashHoldMs) / kFlashFallMs);
  const auto eased = u * u * (3.0f - 2.0f * u);

  return juce::jmap(eased, 1.0f, target);
}

void ShapeButton::startFlash() {
  // Only worth it where the trace is drawn below full height, and only in a
  // window on screen. The screenshot renderers draw without one, so their
  // pictures show the knob's own depth.
  if (depthParam == nullptr || selectedPartial() >= 0 ||
      depthParam->getValue() >= 0.999f || !isShowing())
    return;

  flashStartMs = juce::Time::getMillisecondCounterHiRes();
  startTimerHz(60);
}

void ShapeButton::timerCallback() {
  const auto elapsed = juce::Time::getMillisecondCounterHiRes() - flashStartMs;

  if (elapsed >= kFlashHoldMs + kFlashFallMs) {
    flashStartMs = -1.0;
    stopTimer();
  }

  // Nothing moves while the full trace is held.
  if (elapsed >= kFlashHoldMs)
    repaint();
}

int ShapeButton::selectedIndex() const {
  return juce::jlimit(0, (int)offered.size() - 1,
                      settings::choiceIndex(apvts, id));
}

LfoShape ShapeButton::selectedShape() const {
  if (const auto k = selectedOneShot(); k >= 0)
    return oneShots[(size_t)k];

  return offered[(size_t)selectedIndex()];
}

int ShapeButton::selectedPartial() const {
  if (partialOf < 0)
    return -1;

  // The partials follow the shapes in the parameter's list, and the noise
  // channel follows them.
  auto partial = settings::choiceIndex(apvts, id) - (int)offered.size();

  if (partial < 0 || partial > kNoiseSource)
    partial = -1;

  // Following itself is feedback where that is offered. Elsewhere it turns the
  // modulation off, which is outside the menu's choices, so it reads as the
  // shape underneath.
  return partial == partialOf && !feedbackOffered ? -1 : partial;
}

bool ShapeButton::offersNoise() const {
  return partialOf >= 0 && partialOf < kNoiseSource;
}

bool ShapeButton::feedsBack() const {
  return feedbackOffered && selectedPartial() == partialOf;
}

juce::String ShapeButton::currentName() const {
  if (feedsBack())
    return "Feedback";

  const auto partial = selectedPartial();

  if (partial == kNoiseSource)
    return "Noise";

  if (const auto k = selectedOneShot(); k >= 0)
    return oneShotNames[k];

  return partial >= 0 ? "Partial " + juce::String(partial + 1)
                      : names[selectedIndex()];
}

void ShapeButton::paint(juce::Graphics &g) {
  // Lit or dark with the rest of the channel, which only sets a property.
  // Set here, since paintShape is skipped for a kept look, so the number
  // follows the channel when it comes back to a look drawn before.
  showSource();

  LookKey key;
  key.add(selectedIndex())
      .add(selectedOneShot())
      .add(selectedPartial())
      .add(hovered)
      .add(std::round(shownTurns() * 256.0f))
      .add(std::round(shownDepth() * 256.0f))
      .add(getProperties());

  looks.paint(g, *this, key,
              [this](juce::Graphics &into) { paintShape(into); });
}

void ShapeButton::resized() {
  // The display's own recess sits a pixel inside its bounds, so this puts it
  // where the button draws its screen.
  sourceDigits.setBounds(getLocalBounds().reduced(2, 1));
}

void ShapeButton::showSource() {
  const auto partial = selectedPartial();
  const bool digits = partial >= 0 && partial != kNoiseSource;

  sourceDigits.setVisible(digits);

  if (!digits)
    return;

  // On seven bars a B is drawn as an 8, so feedback shows as an F and an 8.
  // Only when it changes, since this runs on every paint and a new colour
  // asks the display to paint again.
  const auto colour = intervalColour(harmonic(partial).pitchClass);

  if (sourceDigits.getLampColour() != colour)
    sourceDigits.setLampColour(colour);

  sourceDigits.setReading(
      feedsBack() ? juce::String("F8") : juce::String(partial + 1),
      !(bool)getProperties().getWithDefault("unlit", false));
}

void ShapeButton::paintShape(juce::Graphics &g) {
  // The source's number is a display of its own. See showSource.
  if (sourceDigits.isVisible())
    return;

  const auto area = getLocalBounds().toFloat().reduced(3.0f, 2.0f);

  paintRecess(g, area, 2.0f);
  paintDisplayGround(g, area, 2.0f, hovered);

  // On a silent channel the screen is dark, like the readouts beside it.
  if ((bool)getProperties().getWithDefault("unlit", false))
    return;

  const auto ink = colours::accent.withAlpha(hovered ? 1.0f : 0.88f);

  // Following the noise channel: its trace, the mark that stands in for its
  // number at the head of its strip, in its colour.
  if (selectedPartial() == kNoiseSource) {
    const auto markWidth = area.getHeight() * 1.1f;
    drawNoiseTrace(
        g, area.withSizeKeepingCentre(markWidth, area.getHeight() * 0.45f),
        noiseColour.withAlpha(hovered ? 1.0f : 0.88f), 1.2f);
    return;
  }

  // The same accent the tuning digits light in.
  drawShape(g, area.reduced(3.0f, 2.5f), selectedShape(), ink, shownTurns(),
            shownDepth());
}

juce::PopupMenu ShapeButton::buildMenu() const {
  juce::PopupMenu m;

  const auto partial = selectedPartial();
  const auto feedback = feedsBack();
  const auto oneShot = selectedOneShot();
  const auto current = partial >= 0 || oneShot >= 0 ? -1 : selectedIndex();

  for (int i = 0; i < (int)offered.size(); ++i)
    m.addItem(i + 1, names[i], true, i == current);

  // The one-shot shapes, apart from the cycling ones.
  if (!oneShots.empty()) {
    m.addSeparator();

    for (int k = 0; k < (int)oneShots.size(); ++k)
      m.addItem(kOneShotFrom + k, oneShotNames[k], true, k == oneShot);
  }

  // Another channel's wave, on a channel that can follow one: every partial,
  // then the noise channel. A partial's own place in the list is Feedback
  // where that is offered, and otherwise stays, unavailable, so the list
  // always lines up with the channel numbers.
  if (partialOf >= 0) {
    juce::PopupMenu channels;

    for (int j = 0; j < kNumHarmonics; ++j) {
      if (j != partialOf)
        channels.addItem(kPartialFrom + j, "Partial " + juce::String(j + 1),
                         true, j == partial);
      else if (feedbackOffered)
        channels.addItem(kFeedback, "Feedback", true, feedback);
      else
        channels.addItem(kPartialFrom + j, "Partial " + juce::String(j + 1),
                         false, false);
    }

    if (offersNoise()) {
      channels.addSeparator();
      channels.addItem(kNoise, "Noise", true, partial == kNoiseSource);
    }

    m.addSubMenu("Channel", channels, true, nullptr, partial >= 0);
  }

  // This control is outside LINK's reach, so the menu sets every channel,
  // either to this channel's shape or to any shape straight from the menu. The
  // partial choices are feedback, which each channel takes from its own, and
  // the noise channel, which every partial can follow. A single partial is left
  // out, since the channel of that partial would then follow itself.
  m.addSeparator();
  m.addItem(kEveryChannel, "Set every channel to this",
            partial < 0 || feedback ||
                (partial == kNoiseSource && offersNoise()));

  juce::PopupMenu every;

  for (int i = 0; i < (int)offered.size(); ++i)
    every.addItem(kEveryChannelTo + i, names[i]);

  for (int k = 0; k < (int)oneShots.size(); ++k)
    every.addItem(kEveryChannelOneShot + k, oneShotNames[k]);

  if (offersNoise())
    every.addItem(kEveryChannelNoise, "Noise");

  if (feedbackOffered)
    every.addItem(kEveryChannelFeedback, "Feedback");

  m.addSubMenu("Set every channel to", every);

  // Whether this modulator is one circuit the whole keyboard hears or one per
  // note.
  m.addSeparator();
  m.addItem(kInPhase, "Shared by all notes", true, inPhase());

  return m;
}

const char *ShapeButton::inPhaseId() const {
  // Compared by content, so a copy of the string works too.
  const auto pitch = std::strcmp(sharedSuffix, params::pmShapeSuffix) == 0;

  return pitch ? params::pmInPhaseId : params::amInPhaseId;
}

bool ShapeButton::inPhase() const {
  auto *param = apvts.getParameter(inPhaseId());

  return param != nullptr && param->getValue() > 0.5f;
}

void ShapeButton::setInPhase(bool shouldShare) {
  params::setAsOneStep(apvts.getParameter(inPhaseId()),
                       shouldShare ? 1.0f : 0.0f);
}

void ShapeButton::mouseEnter(const juce::MouseEvent &) {
  hovered = true;
  repaint();
}

void ShapeButton::mouseExit(const juce::MouseEvent &) {
  hovered = false;
  repaint();
}

void ShapeButton::applyToEveryChannel(int index) {
  std::vector<juce::RangedAudioParameter *> every;

  for (int i = 0; i < kNumHarmonics; ++i)
    every.push_back(apvts.getParameter(params::oscParamId(sharedSuffix, i)));

  // Only the partials have a pitch modulator, so the noise channel is left out
  // there.
  every.push_back(apvts.getParameter(params::noiseParamId(sharedSuffix)));

  std::vector<params::Move> moves;

  for (auto *param : every)
    if (param != nullptr)
      moves.emplace_back(param, param->convertTo0to1((float)index));

  params::moveAsOneStep(moves);
}

void ShapeButton::applyOneShotToEveryChannel(int k) {
  std::vector<juce::RangedAudioParameter *> every;

  for (int i = 0; i < kNumHarmonics; ++i)
    every.push_back(apvts.getParameter(params::oscParamId(sharedSuffix, i)));

  every.push_back(apvts.getParameter(params::noiseParamId(sharedSuffix)));

  std::vector<params::Move> moves;

  // Every list ends with the one-shot shapes, and the noise channel's list is
  // shorter than a partial's, so each is counted from its own end.
  for (auto *param : every)
    if (param != nullptr) {
      const auto end = param->getNormalisableRange().end;
      moves.emplace_back(
          param,
          param->convertTo0to1(end - (float)((int)oneShots.size() - 1 - k)));
    }

  params::moveAsOneStep(moves);
}

void ShapeButton::applyNoiseToEveryChannel() {
  std::vector<params::Move> moves;

  // The noise channel follows only the partials, so it is left out.
  for (int i = 0; i < kNumHarmonics; ++i)
    if (auto *param = apvts.getParameter(params::oscParamId(sharedSuffix, i)))
      moves.emplace_back(
          param,
          param->convertTo0to1((float)((int)offered.size() + kNoiseSource)));

  params::moveAsOneStep(moves);
}

void ShapeButton::applyFeedbackToEveryChannel() {
  std::vector<params::Move> moves;

  // Only a partial has a partial of its own to follow, so the noise channel is
  // left out.
  for (int i = 0; i < kNumHarmonics; ++i)
    if (auto *param = apvts.getParameter(params::oscParamId(sharedSuffix, i)))
      moves.emplace_back(
          param, param->convertTo0to1((float)((int)offered.size() + i)));

  params::moveAsOneStep(moves);
}

void ShapeButton::mouseDown(const juce::MouseEvent &e) {
  // Right-click is left to reach the strip underneath, which opens its menu.
  if (e.mods.isPopupMenu())
    return;

  showMenu();
}

void ShapeButton::showMenu() {
  if (apvts.getParameter(id) == nullptr)
    return;

  // The menu takes the pointer, and this screen misses the pointer leaving.
  hovered = false;
  repaint();

  auto m = buildMenu();
  m.setLookAndFeel(&getLookAndFeel());

  m.showMenuAsync(juce::PopupMenu::Options()
                      .withTargetComponent(this)
                      .withStandardItemHeight(22),
                  [this](int result) { chooseFromMenu(result); });
}

void ShapeButton::chooseFromMenu(int result) {
  if (result <= 0)
    return;

  if (result == kEveryChannel) {
    if (feedsBack())
      applyFeedbackToEveryChannel();
    else if (selectedPartial() == kNoiseSource && offersNoise())
      applyNoiseToEveryChannel();
    else if (selectedOneShot() >= 0)
      applyOneShotToEveryChannel(selectedOneShot());
    else if (selectedPartial() < 0)
      applyToEveryChannel(selectedIndex());

    return;
  }

  if (result == kEveryChannelFeedback) {
    if (feedbackOffered)
      applyFeedbackToEveryChannel();

    return;
  }

  if (result == kEveryChannelNoise) {
    if (offersNoise())
      applyNoiseToEveryChannel();

    return;
  }

  if (result == kNoise) {
    if (offersNoise() && attachment != nullptr)
      attachment->setValueAsCompleteGesture(
          (float)((int)offered.size() + kNoiseSource));

    return;
  }

  if (result == kFeedback) {
    if (feedbackOffered && attachment != nullptr)
      attachment->setValueAsCompleteGesture(
          (float)((int)offered.size() + partialOf));

    return;
  }

  if (result == kInPhase)
    return setInPhase(!inPhase());

  if (result >= kEveryChannelTo &&
      result < kEveryChannelTo + (int)offered.size())
    return applyToEveryChannel(result - kEveryChannelTo);

  if (result >= kEveryChannelOneShot &&
      result < kEveryChannelOneShot + (int)oneShots.size())
    return applyOneShotToEveryChannel(result - kEveryChannelOneShot);

  if (result >= kOneShotFrom && result < kOneShotFrom + (int)oneShots.size()) {
    if (attachment != nullptr)
      attachment->setValueAsCompleteGesture(
          (float)(oneShotFrom + result - kOneShotFrom));

    return;
  }

  if (result >= kPartialFrom && result < kPartialFrom + kNumHarmonics) {
    if (partialOf >= 0 && attachment != nullptr)
      attachment->setValueAsCompleteGesture(
          (float)((int)offered.size() + result - kPartialFrom));

    return;
  }

  if (result - 1 >= (int)offered.size())
    return;

  if (attachment != nullptr)
    attachment->setValueAsCompleteGesture((float)(result - 1));
}

} // namespace ovt::ui
