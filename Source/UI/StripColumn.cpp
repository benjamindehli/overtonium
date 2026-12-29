#include "StripColumn.h"

#include <cmath>

#include "../PluginParameters.h"
#include "LookAndFeel.h"
#include "MuteSoloButton.h"
#include "ShapeButton.h"

namespace ovt::ui {

bool StripColumn::applyMacroTint(juce::Slider &slider, juce::Colour tint,
                                 float result, int number) {
  auto &props = slider.getProperties();

  // The number is kept for a macro wearing None too, which leaves the colour
  // alone and still drives the control.
  const bool numberChanged =
      (int)props.getWithDefault("macroNumber", 0) != number;

  if (number > 0)
    props.set("macroNumber", number);
  else
    props.remove("macroNumber");

  if (tint.isTransparent()) {
    if (!props.contains("macroColour") && !props.contains("macroResult"))
      return numberChanged;

    props.remove("macroColour");
    props.remove("macroResult");
  } else {
    const auto argb = (int)tint.getARGB();

    if (props.contains("macroColour") && (int)props["macroColour"] == argb &&
        std::abs((double)props["macroResult"] - (double)result) < 1.0e-4)
      return numberChanged;

    props.set("macroColour", argb);
    props.set("macroResult", (double)result);
  }

  slider.repaint();
  return true;
}

void StripColumn::showMacroInReading(juce::Slider &slider) {
  // The slider owns the function, so the reference cannot outlive it.
  slider.textFromValueFunction = [plain = slider.textFromValueFunction,
                                  &slider](double value) {
    const auto text = plain != nullptr ? plain(value) : juce::String(value, 2);
    const int number =
        (int)slider.getProperties().getWithDefault("macroNumber", 0);

    return number > 0 ? text + ", Macro " + juce::String(number) : text;
  };
}

RowBounds StripColumn::currentRows() const {
  return layoutRows(getLocalBounds().reduced(kStripPadX, kStripPadY), collapsed,
                    scroll);
}

void StripColumn::setCollapsedSections(SectionMask mask) {
  if (mask == collapsed)
    return;

  collapsed = mask;

  // A hover held on a row that just folded away would keep the gutter caption
  // lit for a hidden knob.
  if (rowIsCollapsed(highlighted, collapsed))
    highlighted = kNoRow;

  resized();
  repaint();
}

void StripColumn::setScroll(int s) {
  if (s == scroll)
    return;

  scroll = s;
  resized();
  repaint();
}

void StripColumn::drawFaderAt(int y) {
  auto &volume = fader();
  const auto track = volume.getBounds();

  if (track.getHeight() <= 1)
    return;

  // Top of the track is full, bottom is empty, and anything past either end is
  // that end.
  const auto fromTop = juce::jlimit(
      0.0, 1.0, (double)(y - track.getY()) / (double)track.getHeight());

  // Through the slider, whose range carries the parameter's skew.
  volume.setValue(volume.proportionOfLengthToValue(1.0 - fromTop),
                  juce::sendNotificationSync);
}

Row StripColumn::rowUnder(const RowBounds &rows, juce::Point<int> p) {
  const auto section = headingSectionAt(rows, p);

  return section != Section::NumSections ? sectionHeading(section)
                                         : controlRowAt(rows, p);
}

void StripColumn::mouseEnter(const juce::MouseEvent &e) {
  hoverSuppressed = false;
  reportHover(e);
}

void StripColumn::mouseMove(const juce::MouseEvent &e) {
  hoverSuppressed = false;
  reportHover(e);

  // The same hand the gutter's headings show, for the column's own events
  // only. Back to the parent's cursor, so LINK and the drawing tool can still
  // set one across the whole mixer.
  if (e.originalComponent == this)
    setMouseCursor(headingSectionAt(currentRows(), e.getPosition()) !=
                           Section::NumSections
                       ? juce::MouseCursor::PointingHandCursor
                       : juce::MouseCursor::ParentCursor);
}

void StripColumn::reportHover(const juce::MouseEvent &e) {
  const auto p = e.getEventRelativeTo(this).getPosition();
  const auto inside = getLocalBounds().contains(p) && !hoverSuppressed;

  // Worked out from where the pointer is now, since leaving one knob for the
  // next fires the exit before the enter. A rule between sections answers
  // with its own heading, since it is clickable.
  const auto row = inside ? rowUnder(currentRows(), p) : kNoRow;
  hover.hoverChanged(hoverIndex(), isOwnRow(row) ? kNoRow : row);

  // The column highlight, worked out from the pointer for the same reason.
  if (inside != hovered) {
    hovered = inside;
    repaint();
    hover.columnHoverChanged();
  }
}

void StripColumn::clearHover() {
  // Held until the pointer moves again. The exit that comes as a menu opens
  // carries a position inside this column and would light it back up.
  hoverSuppressed = true;

  hover.hoverChanged(hoverIndex(), kNoRow);

  if (hovered) {
    hovered = false;
    repaint();
    hover.columnHoverChanged();
  }
}

void StripColumn::paintOverChildren(juce::Graphics &g) {
  if (rowShowsHighlight(highlighted) && isHeadingRow(highlighted) &&
      !isOwnRow(highlighted))
    paintRowHighlight(g, currentRows()[(size_t)highlighted]);

  if (hovered)
    paintColumnHighlight(g, getLocalBounds());
}

void StripColumn::setHighlightedRow(Row row) {
  if (row == highlighted)
    return;

  const auto rows = currentRows();

  // Only the two bands that changed are repainted.
  repaintRowHighlight(*this, rows, highlighted);
  highlighted = row;
  repaintRowHighlight(*this, rows, highlighted);
}

void StripColumn::setSilencedByOthers(bool shouldDim, bool feedsHeard) {
  const bool shouldFeed = shouldDim && feedsHeard;

  if (silenced == shouldDim && feeding == shouldFeed)
    return;

  silenced = shouldDim;
  feeding = shouldFeed;

  // Turns the controls' lights off and leaves the rest of the column at full
  // strength, so the mute and solo stay readable.
  std::function<void(juce::Component &)> drain = [&](juce::Component &c) {
    for (auto *child : c.getChildren()) {
      // The mute and solo pair are skipped.
      if (dynamic_cast<MuteSoloButton *>(child) != nullptr)
        continue;

      // Sliders and the waveform displays carry colour of their own. The meters
      // and the lamps go blank on a silenced channel. A channel feeding one
      // that is heard keeps every light except its fader's, since only its own
      // output is silenced.
      if (dynamic_cast<juce::Slider *>(child) != nullptr ||
          dynamic_cast<ShapeButton *>(child) != nullptr) {
        const bool dark = child == &fader() ? silenced : controlsDark();

        // An idle knob stays dark when the channel comes back.
        child->getProperties().set(
            "unlit",
            dark || (bool)child->getProperties().getWithDefault("idle", false));
        child->repaint();
      }

      drain(*child);
    }
  };

  drain(*this);

  silenceChanged();
  repaint();
}

void StripColumn::setIdle(juce::Slider &knob, bool idle) {
  knob.getProperties().set("idle", idle);
  knob.getProperties().set("unlit", controlsDark() || idle);
  knob.repaint();
}

void StripColumn::setModulationMarks(bool modulatesOther, bool linkedToHovered,
                                     bool loopedWithHovered) {
  if (modulates == modulatesOther && linked == linkedToHovered &&
      looped == loopedWithHovered)
    return;

  modulates = modulatesOther;
  linked = linkedToHovered;
  looped = loopedWithHovered;
  repaintHeader();
}

void StripColumn::paintModulationMark(juce::Graphics &g,
                                      juce::Rectangle<float> number,
                                      juce::Colour colour) const {
  // A small round lamp up at the number's top right, mounted in a hole like
  // the lamps on the section rules, and lit while this channel modulates
  // another. Unlit is the channel colour held down low, as theirs is.
  constexpr float diameter = 5.0f;
  const auto lamp = juce::Rectangle<float>(diameter, diameter)
                        .withCentre({number.getRight() + 3.0f + diameter * 0.5f,
                                     number.getY() + diameter * 0.5f - 0.5f});

  paintRecess(g, lamp, diameter * 0.5f);

  if (modulates) {
    g.setColour(colour.withAlpha(0.10f));
    g.fillEllipse(lamp.expanded(diameter * 0.42f));

    g.setColour(colour.withAlpha(0.12f));
    g.fillEllipse(lamp.expanded(diameter * 0.18f));
  }

  // Lit, the channel colour itself. Unlit, the channel colour held down low,
  // blended into the column's background so the face is solid. A lit panel's
  // background varies with the light and carries a texture, so there the face
  // takes the background's colour averaged over it, which keeps the light and
  // leaves the glass smooth.
  auto ground = backdropAt(juce::roundToInt(lamp.getCentreY()));

  if (!modulates && isPanelLit(*this)) {
    // At the display's own scale, so the background comes from the same kept
    // picture the column paints with.
    const auto area = lamp.getSmallestIntegerContainer();
    const auto scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    juce::Image under(
        juce::Image::ARGB,
        juce::jmax(1, juce::roundToInt((float)area.getWidth() * scale)),
        juce::jmax(1, juce::roundToInt((float)area.getHeight() * scale)), true);
    {
      juce::Graphics behind(under);
      behind.addTransform(juce::AffineTransform::scale(scale));
      behind.setOrigin(-area.getPosition());
      paintChannelBackground(*this, behind, getLocalBounds(), colours::channel);
    }
    ground = averageColour(under, area.toFloat(), lamp);
  }

  g.setColour(modulates ? colour : ground.interpolatedWith(colour, 0.16f));
  g.fillEllipse(lamp);
}

juce::Colour StripColumn::backdropAt(int y) const {
  return channelBackgroundAt(colours::channel, y, getHeight());
}

juce::String StripColumn::levelReading(float gain) {
  // A fader all the way down reads -inF. Everything above counts down to
  // params::kQuietestLevelDb, which is as far as the cells reach.
  if (params::isSilentGain(gain))
    return "-inF";

  const auto db = params::levelDecibels(gain);

  return (db >= 0.0f ? "" : "-") + juce::String(std::abs(db), 1);
}

} // namespace ovt::ui
