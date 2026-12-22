#pragma once

#include <array>
#include <memory>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "ChannelStrip.h"
#include "MuteSoloButton.h"
#include "ShapeButton.h"
#include "Theme.h"

namespace ovt::ui {

/// The noise channel.
///
/// It shares the row layout of the partial strips so the gutter labels line up,
/// and since noise is unpitched, the tuning, pitch modulation and drift rows
/// are left empty. Colour takes the tuning row: it tilts the noise from dark
/// through flat to bright.
class NoiseStrip : public StripColumn {
public:
  NoiseStrip(juce::AudioProcessorValueTreeState &state,
             HoverTarget &hoverTarget, juce::Component &popupParent);

  void paint(juce::Graphics &) override;

  void resized() override;

  /// Lights this channel's fader while a drag across the mixer would draw it.
  void setDrawGlow(bool);

  void mouseDown(const juce::MouseEvent &) override;

  /// As TopBar::onLearnRequested, with the MIDI Learn items alone.
  std::function<void(const juce::String &)> onLearnRequested;
  void mouseExit(const juce::MouseEvent &) override;

  /// Keeps a wheel that landed on a control from scrolling the mixer as well.
  /// The strip listens deeply for hover, so it hears its controls' wheels too.
  /// Only a wheel that landed on the strip itself is passed up.
  void mouseWheelMove(const juce::MouseEvent &,
                      const juce::MouseWheelDetails &) override;

  /// @returns the region of this strip that needs redrawing. See
  /// ChannelStrip::setMeterLevel.
  juce::Rectangle<int> setMeterLevel(float level) {
    const auto band = meter.push(level);
    return band.isEmpty() ? band : band.translated(meter.getX(), meter.getY());
  }

  /// The lamps on the section rules, with the pitch rule unlit. See
  /// ChannelStrip::setActivity.
  void setActivity(float envelope, float tremolo, float velGain, float keyGain,
                   float pressure, juce::Array<juce::Rectangle<int>> &into);

  /// As ChannelStrip::setMacroTint, for the rows the noise channel has. A
  /// role it lacks is ignored.
  void setMacroTint(Role, juce::Colour, float result, int number);

  /// The knob for a role, or nullptr for one the noise channel lacks. The
  /// tuning row's knob is COLOUR, which stays outside the macros' reach, so it
  /// maps to nullptr too.
  juce::Slider *sliderForRole(Role);

  /// For tests: the amplitude modulator's shape and its rate.
  ShapeButton &getAmShape() { return amShape; }
  const juce::Slider &getAmRate() const { return amRate; }

private:
  void updateLevelReadout();

  using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
  using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

  void setUpKnob(juce::Slider &, const char *suffix, juce::Colour fill,
                 const juce::String &tooltip, const char *title = nullptr);

  /// Outside the harmonic series, so LINK previews skip it.
  int hoverIndex() const override { return -1; }
  juce::Slider &fader() override { return volume; }
  void silenceChanged() override;

  /// Colour on the tuning rows and the string on the pitch modulation rows.
  bool isOwnRow(Row) const override;

  juce::AudioProcessorValueTreeState &apvts;
  juce::Component &popupHost;

  const juce::Colour colour;

  // The core's slider, which leaves a right-click to the strip for its menu.
  LinkableSlider colourKnob, strike, delay, attack, decay, sustain, swell,
      offLevel, release, amRate, amDepth, velocity, keyboard, aftertouch, pan,
      volume;

  /// The string the noise strikes and its glide, under the colour knob in the
  /// rows a partial's tuning and pitch modulation take. Each of the six has
  /// its own caption, since the gutter names those rows for the partials.
  LinkableSlider stringAmount, stringDecay, stringDamp, stringPoint, glide;
  std::array<juce::Rectangle<int>, 6> captions{};
  /// The tremolo's shape.
  ShapeButton amShape;

  MuteSoloButton muteButton, soloButton;
  /// The level, drawn as a partial's is.
  SegmentDisplay levelReadout{{}};
  LevelMeter meter;
  ActivityLamp envLamp, keyOffLamp, tremoloLamp;
  SplitLamp outputLamp;

  std::vector<std::unique_ptr<SliderAttachment>> sliderAttachments;
  std::unique_ptr<ButtonAttachment> muteAttachment, soloAttachment;

  /// Hides a row that has scrolled under the pinned header. See HeaderCap.
  HeaderCap headerCap;

  void paintHeaderBand(juce::Graphics &);
  void repaintHeader() override { headerCap.repaint(); }

  /// When the last click on this strip happened, so the same click arriving a
  /// second time acts once. See mouseDown.
  juce::Time lastClick;

  bool drawGlow = false;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NoiseStrip)
};

} // namespace ovt::ui
