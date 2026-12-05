#include "SyncSwitch.h"

#include <algorithm>

#include "../PluginParameters.h"
#include "../dsp/Harmonics.h"
#include "LookAndFeel.h"

namespace ovt::ui {

SyncSwitch::SyncSwitch(juce::AudioProcessorValueTreeState &state, int index0)
    : apvts(state), id(params::oscParamId(params::syncSuffix, index0)) {
  const auto number = juce::String(harmonic(index0).harmonic);

  setButtonText("SYNC");
  setClickingTogglesState(true);
  setTitle("Harmonic " + number + " sync");
  setTooltip("Restart harmonic " + number +
             " on every cycle of its note. Drag across the lamps to set "
             "several.");
  setColour(juce::TextButton::textColourOnId, lampLit);

  // The word a couple of pixels in from the cap's edge on every side, in the
  // same ink as any other cap's word, since at the cap's full width it would
  // touch the rim.
  onIcon = [this](juce::Graphics &g, juce::Rectangle<float> cap, juce::Colour) {
    const auto area = cap.reduced(2.0f, 1.0f);
    const auto font =
        makeFont(juce::jlimit(8.0f, 13.0f, (float)getHeight() * 0.58f), true);

    juce::GlyphArrangement glyphs;
    glyphs.addFittedText(font, getButtonText(), area.getX(), area.getY(),
                         area.getWidth(), area.getHeight(),
                         juce::Justification::centred, 1, 0.7f);

    g.setGradientFill(dm::ui::LookAndFeel::legendInk(
        dm::ui::LookAndFeel::lampLegend(), cap, getToggleState()));
    glyphs.draw(g);
  };
}

bool SyncSwitch::crossedBy(std::vector<juce::RangedAudioParameter *> &dragged,
                           bool on) {
  auto *param = apvts.getParameter(id);

  if (param == nullptr ||
      std::find(dragged.begin(), dragged.end(), param) != dragged.end())
    return false;

  param->beginChangeGesture();
  param->setValueNotifyingHost(on ? 1.0f : 0.0f);
  dragged.push_back(param);
  return true;
}

SyncSwitch *SyncSwitch::lampAt(juce::Point<float> onScreen) {
  auto *top = getTopLevelComponent();

  if (top == nullptr)
    return nullptr;

  const auto local = top->getLocalPoint(nullptr, onScreen).roundToInt();

  for (auto *c = top->getComponentAt(local); c != nullptr;
       c = c->getParentComponent())
    if (auto *lamp = dynamic_cast<SyncSwitch *>(c))
      return lamp;

  return nullptr;
}

void SyncSwitch::mouseDown(const juce::MouseEvent &e) {
  // A right-click is the strip's, which opens the menu with the sync items.
  if (e.mods.isPopupMenu())
    return;

  auto *param = apvts.getParameter(id);

  if (param == nullptr)
    return;

  // Kept from the button, which would switch it again on letting go.
  dragging = true;
  settingOn = param->getValue() < 0.5f;
  held.clear();
  lastScreen = e.position.translated((float)getScreenX(), (float)getScreenY());
  crossedBy(held, settingOn);
}

void SyncSwitch::mouseDrag(const juce::MouseEvent &e) {
  if (!dragging)
    return;

  const auto now =
      e.position.translated((float)getScreenX(), (float)getScreenY());

  // Every few pixels along the way, so a quick sweep misses no strip.
  const auto distance = lastScreen.getDistanceFrom(now);
  const int steps = std::max(1, (int)std::ceil(distance / 4.0f));

  for (int i = 1; i <= steps; ++i) {
    const auto at = lastScreen + (now - lastScreen) * ((float)i / (float)steps);

    if (auto *lamp = lampAt(at))
      lamp->crossedBy(held, settingOn);
  }

  lastScreen = now;
}

void SyncSwitch::mouseUp(const juce::MouseEvent &) {
  if (!dragging)
    return;

  dragging = false;

  // Closed together, so the drag is one step in the history.
  for (auto *param : held)
    param->endChangeGesture();

  held.clear();
}

} // namespace ovt::ui
