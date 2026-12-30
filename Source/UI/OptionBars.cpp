#include "OptionBars.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>
#include <vector>

#include "../PluginParameters.h"
#include "../dsp/Temperament.h"
#include "LookAndFeel.h"
#include "SettingsMenus.h"

namespace ovt::ui {

namespace {
/// The top bar's margins, with one more at the bottom for the bar's 1 px
/// bottom line.
constexpr int kBarMargin = 7;
constexpr int kBarPadTop = 5;
constexpr int kBarPadBottom = 6;

/// The gap between rows, the top bar's own.
constexpr int kRowGap = 4;

/// Below the controls in a frame, as in the top bar.
constexpr int kBelowControls = 1;
constexpr int kGroupGap = 6;
constexpr int kGroupPad = 6;
constexpr int kControlGap = 6;
constexpr int kControlHeight = 24;

/// Between the two pedal lamps, stacked in one column.
constexpr int kPedalGap = 4;

/// How far a screen that fills its group stands in from the group's edge.
constexpr int kReadoutInset = 5;

/// How close in cents an interval has to be to its pure size to count as
/// pure.
constexpr double kPureWithin = 1.0;

/// Short enough for the cells the displays have.
constexpr const char *kAftertouchWords[] = {"PRESSURE", "WHEEL", "EITHER"};
constexpr const char *kSlideWords[] = {"OFF", "BRIGHT", "TUNING"};
} // namespace

OptionBar::OptionBar(juce::String nameToShow, int rowHeightToUse)
    : name(std::move(nameToShow)), rowHeight(rowHeightToUse) {
  // In capitals on the panel, and in sentence case for a screen reader.
  setTitle(name.substring(0, 1) + name.substring(1).toLowerCase());

  addMouseListener(this, true);
}

void OptionBar::mouseDown(const juce::MouseEvent &e) {
  if (!e.mods.isPopupMenu() || onLearnRequested == nullptr)
    return;

  const auto id = learn::parameterIdAt(e.originalComponent);

  if (id.isNotEmpty())
    onLearnRequested(id);
}

void OptionBar::mouseWheelMove(const juce::MouseEvent &e,
                               const juce::MouseWheelDetails &wheel) {
  if (e.originalComponent == this)
    juce::Component::mouseWheelMove(e, wheel);
}

juce::Rectangle<int> OptionBar::rowsArea() const {
  return getLocalBounds()
      .reduced(kBarMargin, 0)
      .withTrimmedTop(kBarPadTop)
      .withTrimmedBottom(kBarPadBottom);
}

juce::Colour OptionBar::captionColour(const Item &) const {
  return colours::textDim;
}

int OptionBar::addGroup(std::vector<Item> items) {
  for (auto &item : items)
    addAndMakeVisible(item.control);

  groups.push_back({std::move(items), true});
  return (int)groups.size() - 1;
}

void OptionBar::setGroupShown(int group, bool shown) {
  if (group < 0 || group >= (int)groups.size() ||
      groups[(size_t)group].shown == shown)
    return;

  groups[(size_t)group].shown = shown;
  resized();
  repaint();

  if (onHeightMayChange)
    onHeightMayChange();
}

void OptionBar::setItemShown(juce::Component &control, bool shown) {
  for (auto &group : groups)
    for (auto &item : group.items)
      if (item.control == &control && item.shown != shown) {
        item.shown = shown;
        resized();
        repaint();

        if (onHeightMayChange)
          onHeightMayChange();
        return;
      }
}

int OptionBar::widthOf(const Group &group) {
  if (!group.shown)
    return 0;

  int width = 0, shownItems = 0;
  for (const auto &item : group.items)
    if (item.shown) {
      width += item.width + (shownItems > 0 ? kControlGap : 0);
      ++shownItems;
    }

  return shownItems > 0 ? width + 2 * kGroupPad : 0;
}

int OptionBar::perLine(const Group &group, int room) {
  int shown = 0, widest = 1;
  for (const auto &item : group.items)
    if (item.shown) {
      ++shown;
      widest = juce::jmax(widest, item.width);
    }

  if (shown == 0 || widthOf(group) - 2 * kGroupPad <= room)
    return juce::jmax(1, shown);

  // As many as fit across at the widest control's width, then shared out.
  const auto fit = juce::jmax(1, (room + kControlGap) / (widest + kControlGap));
  const auto lines = (shown + fit - 1) / fit;
  return (shown + lines - 1) / lines;
}

std::vector<juce::Rectangle<int>>
OptionBar::placeGroups(juce::Rectangle<int> area, int *rows) const {
  std::vector<juce::Rectangle<int>> placed;
  placed.reserve(groups.size());

  // Left to right, onto a new row when the next group is too wide for what is
  // left. A group wider than the whole bar wraps its own controls onto lines
  // inside its frame and stands alone.
  int rowIndex = 0, x = area.getX(), used = 0;

  for (const auto &group : groups) {
    auto width = widthOf(group);

    if (width == 0) {
      placed.push_back({});
      continue;
    }

    int lines = 1;

    if (width > area.getWidth()) {
      // Shared out the way resized lays them out, so the two agree.
      const auto each = perLine(group, area.getWidth() - 2 * kGroupPad);
      int shown = 0, line = 0, widest = 0;

      for (const auto &item : group.items) {
        if (!item.shown)
          continue;

        if (shown > 0 && shown % each == 0) {
          widest = juce::jmax(widest, line);
          line = 0;
          ++lines;
        }

        line += item.width + (line > 0 ? kControlGap : 0);
        ++shown;
      }

      width = juce::jmax(widest, line) + 2 * kGroupPad;
    }

    if (used > 0 && (lines > 1 || x + width > area.getRight())) {
      ++rowIndex;
      x = area.getX();
      used = 0;
    }

    placed.push_back({x, area.getY() + rowIndex * (rowHeight + kRowGap), width,
                      lines * rowHeight + (lines - 1) * kRowGap});

    if (lines > 1) {
      rowIndex += lines;
      x = area.getX();
      used = 0;
      continue;
    }

    x += width + kGroupGap;
    ++used;
  }

  if (rows != nullptr)
    *rows = juce::jmax(1, used > 0 ? rowIndex + 1 : rowIndex);

  // A group with a stretching item takes what its row has left, pushing the
  // groups after it on the row to the right.
  for (size_t g = 0; g < groups.size(); ++g) {
    if (placed[g].isEmpty() || placed[g].getHeight() != rowHeight)
      continue;

    const auto stretches = std::any_of(
        groups[g].items.begin(), groups[g].items.end(),
        [](const Item &item) { return item.shown && item.stretches; });

    if (!stretches)
      continue;

    auto rowRight = placed[g].getRight();
    for (size_t h = g + 1; h < groups.size(); ++h)
      if (!placed[h].isEmpty() && placed[h].getY() == placed[g].getY())
        rowRight = juce::jmax(rowRight, placed[h].getRight());

    const auto spare = area.getRight() - rowRight;
    if (spare <= 0)
      continue;

    placed[g].setWidth(placed[g].getWidth() + spare);
    for (size_t h = g + 1; h < groups.size(); ++h)
      if (!placed[h].isEmpty() && placed[h].getY() == placed[g].getY())
        placed[h].translate(spare, 0);

    break;
  }

  return placed;
}

int OptionBar::heightForWidth(int width) const {
  int rows = 1;
  placeGroups({kBarMargin, kBarPadTop, juce::jmax(1, width - 2 * kBarMargin),
               rowHeight},
              &rows);
  return rows * rowHeight + (rows - 1) * kRowGap + kBarPadTop + kBarPadBottom;
}

void OptionBar::resized() {
  groupBounds = placeGroups(rowsArea(), nullptr);

  for (size_t g = 0; g < groups.size(); ++g) {
    const auto &bounds = groupBounds[g];

    // The line the controls go along, one row tall, moving down a row when the
    // next control is too wide for what is left.
    auto line = bounds.withHeight(rowHeight - kBelowControls);
    auto inner = line.reduced(kGroupPad, 0);
    bool first = true;
    int placedHere = 0;
    const auto each = perLine(groups[g], rowsArea().getWidth() - 2 * kGroupPad);

    for (auto &item : groups[g].items) {
      const bool shown = !bounds.isEmpty() && item.shown;
      item.control->setVisible(shown);

      if (!shown)
        continue;

      if (placedHere > 0 && placedHere % each == 0) {
        line = line.translated(0, rowHeight + kRowGap);
        inner = line.reduced(kGroupPad, 0);
        first = true;
      }

      if (!first)
        inner.removeFromLeft(kControlGap);
      first = false;
      ++placedHere;
      item.line = line;

      // Centred on the line the top bar's dials stand on, with the caption in
      // the band its knobs put theirs in. A stretching item also takes what
      // its group was given beyond its own width.
      const auto spare =
          item.stretches && bounds.getHeight() == rowHeight
              ? juce::jmax(0, bounds.getWidth() - widthOf(groups[g]))
              : 0;
      const auto column = inner.removeFromLeft(item.width + spare);
      const auto dial = LabelledKnob::dialBounds(column);

      // A knob takes the whole column, as the top bar's do, since it draws its
      // own caption under its dial.
      if (dynamic_cast<LabelledKnob *>(item.control) != nullptr)
        item.control->setBounds(column);
      else if (item.fills)
        item.control->setBounds(
            column.withY(line.getY() + kReadoutInset)
                .withHeight(line.getHeight() - 2 * kReadoutInset));
      else
        item.control->setBounds(column.getX(),
                                dial.getCentreY() - kControlHeight / 2,
                                column.getWidth(), kControlHeight);
    }
  }
}

void OptionBar::paint(juce::Graphics &g) {
  // A shade darker than the top bar.
  g.setColour(colours::panel.darker(0.12f));
  g.fillRect(getLocalBounds());

  // The grain and the brushed texture the channels have, its lines along the
  // bar, then the window's key light, which runs across the bar too.
  paintGrain(g, getLocalBounds());
  paintPanelTexture(*this, g, getLocalBounds(), true);
  paintPanelLight(*this, g, getLocalBounds());

  g.setColour(colours::outline);
  g.fillRect(0, getHeight() - 1, getWidth(), 1);

  g.setFont(makeFont(9.0f, true));

  for (size_t i = 0; i < groups.size() && i < groupBounds.size(); ++i) {
    const auto &bounds = groupBounds[i];

    if (bounds.isEmpty())
      continue;

    paintGroupPocketFill(g, bounds);

    // After the pocket, which leaves its own outline colour behind.
    g.setColour(colours::textDim);

    paintGroupGround(g, (int)i, bounds);

    // The pocket's shading again, over whatever the bar laid in it.
    paintGroupPocketShade(g, bounds);
  }

  // The light the knobs and lamps give off, on the pockets and under the
  // captions.
  paintControlLight(*this, g);

  for (size_t i = 0; i < groups.size() && i < groupBounds.size(); ++i) {
    if (groupBounds[i].isEmpty())
      continue;

    for (const auto &item : groups[i].items)
      if (item.caption.isNotEmpty() && item.shown) {
        g.setColour(captionColour(item));
        // Centred under each control, a little wider than it so a caption
        // longer than a narrow display still fits.
        g.drawText(item.caption,
                   LabelledKnob::captionBounds(item.line)
                       .withX(item.control->getX() - kControlGap)
                       .withWidth(item.control->getWidth() + 2 * kControlGap),
                   juce::Justification::centred, false);
      }
  }
}

void OptionBar::showList(juce::Component &anchor, const juce::PopupMenu &list,
                         juce::AudioProcessorValueTreeState &apvts) {
  auto menu = list;
  menu.setLookAndFeel(&getLookAndFeel());

  juce::Component::SafePointer<OptionBar> self(this);

  menu.showMenuAsync(juce::PopupMenu::Options()
                         .withTargetComponent(&anchor)
                         .withStandardItemHeight(22),
                     [self, &apvts](int result) {
                       if (result == settings::kLoadScala) {
                         if (self != nullptr && self->onLoadScale != nullptr)
                           self->onLoadScale();
                         return;
                       }

                       if (result != 0 && settings::apply(apvts, result) &&
                           self != nullptr)
                         self->refresh();
                     });
}

void OptionBar::styleSwitch(GlowButton &button, const juce::String &word,
                            const juce::String &title,
                            const juce::String &tooltip) {
  button.setButtonText(word);
  button.setTitle(title);
  button.setTooltip(tooltip);
  button.setColour(juce::TextButton::textColourOnId, lampLit);
}

// ---- Playing ----------------------------------------------------------------

PlayingBar::PlayingBar(juce::AudioProcessorValueTreeState &state,
                       juce::Component &popupHost)
    : OptionBar("PLAYING"), apvts(state), popupParent(popupHost) {
  styleSwitch(legato, "LEGATO", "Legato",
              "A key pressed while another is held continues the note "
              "instead of starting a new one");
  styleSwitch(noStack, "NO STACK", "No stack",
              "A key played again reuses its own voice instead of "
              "starting another");
  styleSwitch(
      mpe, "MPE", "MPE",
      "Each note gets its own MIDI channel for bend, pressure and slide");

  const auto flip = [this](settings::Id id) {
    settings::apply(apvts, id);
    refresh();
  };

  legato.onClick = [flip] { flip(settings::kLegato); };
  noStack.onClick = [flip] { flip(settings::kOneVoicePerKey); };
  mpe.onClick = [flip] { flip(settings::kMpe); };

  voices.setTooltip("How many notes can sound at once");
  bend.setTooltip("How far the pitch wheel bends, in semitones");
  aftertouch.setTooltip("Which control the AT row on every channel follows");
  slide.setTooltip("What sliding a finger along an MPE key moves");

  voices.onClick = [this] { showList(voices, settings::voices(apvts), apvts); };
  bend.onClick = [this] { showList(bend, settings::bendRange(apvts), apvts); };
  aftertouch.onClick = [this] {
    showList(aftertouch, settings::aftertouchFrom(apvts), apvts);
  };
  slide.onClick = [this] { showList(slide, settings::slideTo(apvts), apvts); };

  // Every display as wide as its cells need.
  const auto natural = [](const SegmentDisplay &d) {
    return d.naturalWidth(kControlHeight);
  };

  inUse.setTooltip("Voices sounding, release tails included. At the VOICES "
                   "limit, a new note takes one over.");

  // Lit only by the pedal.
  sustain.setInterceptsMouseClicks(false, false);
  sustain.setWantsKeyboardFocus(false);
  sustain.setButtonText("SUSTAIN");
  sustain.setTitle("Sustain pedal");
  sustain.setTooltip(
      "Lit while a sustain pedal is down, with a bar for how far. Part way "
      "down, the notes it holds fade, faster the less it is down. A key it "
      "holds still counts as held, for Legato and for Adaptive.");

  sostenuto.setInterceptsMouseClicks(false, false);
  sostenuto.setWantsKeyboardFocus(false);
  sostenuto.setButtonText("SOSTENUTO");
  sostenuto.setTitle("Sostenuto pedal");
  sostenuto.setTooltip(
      "Lit while a sostenuto pedal is down. It holds only the keys that were "
      "down when it went down, and the resonator's strings for them.");
  addChildComponent(sostenuto);

  addGroup({{&voices, juce::jmax(40, natural(voices)), "VOICES"},
            {&inUse, juce::jmax(40, natural(inUse)), "IN USE"},
            {&legato, 62, {}},
            {&noStack, 74, {}}});
  addGroup({{&bend, juce::jmax(40, natural(bend)), "BEND"}});
  addGroup({{&mpe, 44, {}},
            {&aftertouch, natural(aftertouch), "AFTERTOUCH"},
            {&slide, natural(slide), "SLIDE"}});
  // The wheel and pressure rest at nought, so their centre is unmarked.
  wheelNeedle.showCentre(false);
  pressureNeedle.showCentre(false);

  bendNeedle.setTitle("Pitch bend");
  wheelNeedle.setTitle("Mod wheel");
  pressureNeedle.setTitle("Pressure");

  // Read from what the needles show, when a screen reader asks.
  bendNeedle.setValueText([this] {
    return bendText(shown.bend,
                    settings::choiceIndex(apvts, params::bendRangeId));
  });
  wheelNeedle.setValueText([this] { return percentText(shown.wheel); });
  pressureNeedle.setValueText([this] { return percentText(shown.pressure); });

  // The two pedals one above the other in one column, as tall as the group,
  // which leaves the bar on one row. See resized.
  addGroup({{&sustain, 80, {}, true},
            {&bendNeedle, 50, "PITCH"},
            {&wheelNeedle, 50, "WHEEL"},
            {&pressureNeedle, 50, "PRESSURE"}});

  // Captioned with the row each is aimed at once it is made, and with its
  // number until then.
  std::vector<Item> knobs;

  for (int m = 0; m < params::kNumMacros; ++m) {
    auto &knob = *(macros[(size_t)m] =
                       std::make_unique<LabelledKnob>(juce::String(m + 1)));
    auto &slider = knob.slider;

    slider.getProperties().set("bipolar", true);
    slider.setTitle("Macro " + juce::String(m + 1) + " amount, Playing bar");
    slider.setDoubleClickReturnValue(true, 0.0);

    macroAttachments[(size_t)m] =
        std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            apvts, params::macroAmountId(m), slider);

    knobs.push_back({&knob, kMacroWidth, {}});
  }

  addGroup(std::move(knobs));

  refresh();
  showActivity({});
}

juce::String PlayingBar::macroCaption(int row) {
  if (row <= 0 || row > params::kNumMacroRows)
    return {};

  const juce::String name = params::macroRowName(row);

  // The ones too long for the space, in the words the mixer and the tooltips
  // already use for them.
  static const std::pair<const char *, const char *> shorter[] = {
      {"Pitch mod rate", "PM RATE"}, {"Pitch mod depth", "PM DEPTH"},
      {"Amp mod rate", "AM RATE"},   {"Amp mod depth", "AM DEPTH"},
      {"Key-off swell", "SWELL"},    {"Key-off level", "OFF LVL"},
      {"Aftertouch", "AT"}};

  for (const auto &[from, to] : shorter)
    if (name == from)
      return to;

  return name.toUpperCase();
}

void PlayingBar::mouseDown(const juce::MouseEvent &e) {
  if (e.mods.isPopupMenu() && onMacroMenuRequested != nullptr)
    for (auto *c = e.originalComponent; c != nullptr && c != this;
         c = c->getParentComponent())
      for (int m = 0; m < params::kNumMacros; ++m)
        if (c == macros[(size_t)m].get()) {
          onMacroMenuRequested(m);
          return;
        }

  OptionBar::mouseDown(e);
}

juce::PopupMenu PlayingBar::macroMenu(int macro, bool made,
                                      const MidiLearn &learning,
                                      juce::RangedAudioParameter *amount) {
  const auto number = juce::String(macro + 1);

  juce::PopupMenu m;
  m.addSectionHeader("Macro " + number);

  if (!made) {
    m.addItem(kAssignMacro, "Assign macro " + number + "...");
    return m;
  }

  learn::appendItems(m, learning, amount);
  m.addSeparator();
  m.addItem(kEditMacro, "Edit macro " + number + "...");
  return m;
}

void PlayingBar::resized() {
  OptionBar::resized();

  // SUSTAIN was given the group's height, and shares it with SOSTENUTO below.
  const auto both = sustain.getBounds();
  const auto each = (both.getHeight() - kPedalGap) / 2;
  sustain.setBounds(both.withHeight(each));
  sostenuto.setBounds(both.withTrimmedTop(both.getHeight() - each));
  sostenuto.setVisible(sustain.isVisible());

  pushNeedles();
}

juce::String PlayingBar::bendText(float bend, int range) {
  const auto tenths =
      juce::roundToInt(juce::jlimit(-1.0f, 1.0f, bend) * (float)range * 10.0f);

  if (tenths == 0)
    return "0 semitones";

  // Whole semitones as whole numbers.
  const auto size = std::abs(tenths);
  auto number = juce::String(size / 10);

  if (size % 10 != 0)
    number << "." << juce::String(size % 10);

  return (tenths > 0 ? "+" : "-") + number +
         (size == 10 ? " semitone" : " semitones");
}

juce::String PlayingBar::percentText(float amount) {
  return juce::String(
             juce::roundToInt(juce::jlimit(0.0f, 1.0f, amount) * 100.0f)) +
         "%";
}

void PlayingBar::pushNeedles() {
  const auto push = [](ActivityNeedle &needle, float position) {
    if (needle.push(position))
      needle.repaint();
  };

  push(bendNeedle, shown.bend);
  push(wheelNeedle, 2.0f * shown.wheel - 1.0f);
  push(pressureNeedle, 2.0f * shown.pressure - 1.0f);
}

void PlayingBar::showActivity(const PlayingActivity &activity) {
  const auto count = juce::String(activity.voicesInUse);

  // Lit at nought too.
  if (inUse.getReading() != count || inUse.getTitle().isEmpty()) {
    inUse.setReading(count, true);
    inUse.setTitle("In use: " + count +
                   (activity.voicesInUse == 1 ? " voice" : " voices"));
  }

  sustain.setToggleState(activity.sustain, juce::dontSendNotification);
  sustain.setLevel(activity.sustainDepth);
  sostenuto.setToggleState(activity.sostenuto, juce::dontSendNotification);

  shown = activity;
  pushNeedles();
}

void PlayingBar::refresh() {
  const auto count = settings::voiceCount(apvts);
  voices.setReading(juce::String(count), true);
  voices.setTitle("Voices: " + juce::String(count));

  const auto range = settings::choiceIndex(apvts, params::bendRangeId);
  bend.setReading(juce::String(range), true);
  bend.setTitle("Pitch bend range: " + juce::String(range) + " semitones");

  const auto source =
      juce::jlimit(0, 2, settings::choiceIndex(apvts, params::atSourceId));
  aftertouch.setReading(kAftertouchWords[source], true);
  aftertouch.setTitle(juce::String("Aftertouch from: ") +
                      params::kAftertouchSourceNames[(size_t)source]);

  const auto target =
      juce::jlimit(0, 2, settings::choiceIndex(apvts, params::slideDestId));
  slide.setReading(kSlideWords[target], true);
  slide.setTitle("Slide to: " + params::slideDestChoices[target]);

  legato.setToggleState(settings::legatoOn(apvts), juce::dontSendNotification);
  noStack.setToggleState(settings::isOn(apvts, params::oneVoicePerKeyId),
                         juce::dontSendNotification);
  mpe.setToggleState(settings::isOn(apvts, params::mpeId),
                     juce::dontSendNotification);

  for (int m = 0; m < params::kNumMacros; ++m) {
    auto &slider = macros[(size_t)m]->slider;
    const auto row =
        settings::choiceIndex(apvts, params::macroRowId(m).toRawUTF8());
    const bool made = row != 0;

    // The first colour is the uncoloured one, which the panel draws in the
    // accent too.
    const auto tint = params::macroColour(
        settings::choiceIndex(apvts, params::macroColourId(m).toRawUTF8()));
    const auto fill = !made || tint.isTransparent() ? colours::accent : tint;

    const auto number = juce::String(m + 1);
    macros[(size_t)m]->setCaption(made ? macroCaption(row) : number);
    slider.setTitle("Macro " + number + " amount, " +
                    (made ? juce::String(params::macroRowName(row)) + ", "
                          : juce::String()) +
                    "Playing bar");

    const bool changed =
        (bool)slider.getProperties()["blank"] != !made ||
        slider.findColour(juce::Slider::rotarySliderFillColourId) != fill;

    slider.getProperties().set("blank", !made);
    slider.setColour(juce::Slider::rotarySliderFillColourId, fill);
    slider.setEnabled(made);
    slider.setPopupDisplayEnabled(made, made, &popupParent);
    slider.setTooltip(
        made ? "How far macro " + number +
                   " pushes its row. Right-click to bind a controller to it "
                   "or to change it in MACROS."
             : "Macro " + number +
                   " is not assigned. Right-click to assign it to a row.");

    // The row's own feel, as the panel's slider has it.
    if (made)
      slider.setSkewFactor((double)params::macroRowRange(apvts, row).skew,
                           true);

    if (changed)
      slider.repaint();
  }
}

// ---- the Adaptive readouts
// -----------------------------------------------------

namespace {
juce::String pitchName(int key) {
  return params::kPitchClassNames[(size_t)(((key % 12) + 12) % 12)];
}

/// How many cells each of the Tuning bar's twelve cents displays has.
constexpr int kScaleCells = 4;

double centsBetween(double low, double high) {
  return 1200.0 * std::log2(high / low);
}

/// Cents as a display shows them: one decimal, a minus below zero, and a
/// plain zero for anything that rounds to it.
juce::String centsReading(double cents) {
  // A minus only, since a plus needs more than seven bars.
  if (std::abs(cents) < 0.05)
    return "0.0";

  return juce::String(cents, 1);
}

/// Pure sizes for the intervals a chord reaches for, in cents within an
/// octave, by how many semitones the keys spell. A seventh is pure at 9:5,
/// 16:9 or 7:4, all three of which Adaptive tunes. Seconds and the tritone get
/// an empty list.
std::vector<double> pureSizes(int semitones) {
  const auto c = [](double r) { return 1200.0 * std::log2(r); };

  switch (semitones) {
  case 0:
    return {0.0};
  case 3:
    return {c(6.0 / 5.0)};
  case 4:
    return {c(5.0 / 4.0)};
  case 5:
    return {c(4.0 / 3.0)};
  case 7:
    return {c(3.0 / 2.0)};
  case 8:
    return {c(8.0 / 5.0)};
  case 9:
    return {c(5.0 / 3.0)};
  case 10:
    return {c(9.0 / 5.0), c(16.0 / 9.0), c(7.0 / 4.0)};
  case 11:
    return {c(15.0 / 8.0)};
  default:
    return {};
  }
}
} // namespace

AdaptiveReading AdaptiveReading::of(const AdaptiveSnapshot &snapshot) {
  AdaptiveReading r;
  const auto count =
      juce::jlimit(0, AdaptiveSnapshot::kMaxNotes, snapshot.count);

  if (count == 0) {
    r.verdict = "NO KEYS HELD";
    return r;
  }

  const auto &low = snapshot.notes[0];

  // ---- how far it has drifted
  // -------------------------------------------------
  int versions = 0, onChain = 0;

  for (int i = 0; i < count; ++i) {
    const auto &n = snapshot.notes[(size_t)i];

    if (!n.harmonic) {
      versions += n.version;
      ++onChain;
    }
  }

  r.drift = onChain > 0 ? juce::roundToInt((double)versions / onChain) : 0;

  if (snapshot.harmonicRoot >= 0)
    r.seventhOn = pitchName(snapshot.harmonicRoot);

  if (count < 2) {
    r.verdict = "ONE KEY";
    return r;
  }

  // ---- the chord as one harmonic series
  // --------------------------------------
  //
  // The lowest fundamental of which every note is a harmonic.
  for (int below = 1; below <= 16 && r.harmonics.isEmpty(); ++below) {
    const auto fundamental = low.hz / below;
    juce::StringArray numbers;

    for (int i = 0; i < count; ++i) {
      const auto n = snapshot.notes[(size_t)i].hz / fundamental;
      const auto whole = std::round(n);

      if (whole > 64.0 ||
          std::abs(1200.0 * std::log2(n / whole)) >= kPureWithin)
        break;

      numbers.add(juce::String((int)whole));
    }

    if (numbers.size() == count)
      r.harmonics = numbers.joinIntoString(":");
  }

  // ---- what was given up --------------------------------------------------
  double worst = 0.0, worstSigned = 0.0;
  int worstLow = -1, worstHigh = -1;

  for (int a = 0; a < count; ++a)
    for (int b = a + 1; b < count; ++b) {
      const auto &lo = snapshot.notes[(size_t)a];
      const auto &hi = snapshot.notes[(size_t)b];
      if (lo.harmonic || hi.harmonic)
        continue;

      const auto sizes = pureSizes((hi.key - lo.key) % 12);
      if (sizes.empty())
        continue;

      const auto span = centsBetween(lo.hz, hi.hz);
      const auto within = span - 1200.0 * std::floor((hi.key - lo.key) / 12);

      double best = 1.0e9;
      for (const auto pure : sizes)
        if (std::abs(within - pure) < std::abs(best))
          best = within - pure;

      if (std::abs(best) > worst) {
        worst = std::abs(best);
        worstSigned = best;
        worstLow = lo.key;
        worstHigh = hi.key;
      }
    }

  if (worst >= kPureWithin)
    r.givenUp = pitchName(worstLow) + "-" + pitchName(worstHigh) + " " +
                juce::String(juce::roundToInt(worst)) +
                juce::String::fromUTF8("\xc2\xa2 ") +
                (worstSigned > 0.0 ? "WIDE" : "NARROW");

  r.verdict = r.harmonics.isNotEmpty() ? "NOTHING BEATS"
              : r.givenUp.isNotEmpty() ? r.givenUp
                                       : "ALL PURE";
  return r;
}

juce::String AdaptiveReading::spoken() const {
  if (verdict == "NO KEYS HELD")
    return "Adaptive: no keys held";

  juce::String s = "Adaptive: ";
  if (harmonics.isNotEmpty())
    s << "the chord is harmonics " << harmonics << ", ";
  s << verdict.toLowerCase();
  if (seventhOn.isNotEmpty())
    s << ", harmonic seventh on " << seventhOn;
  s << ", drift " << drift << (std::abs(drift) == 1 ? " comma" : " commas");
  return s;
}

// ---- Tuning -----------------------------------------------------------------

namespace {
/// In Temperament's order, cut to eight cells where needed.
constexpr const char *kTemperamentWords[] = {
    "EQUAL", "JUST",     "PYTHAG",   "MEANTONE", "WERCKIII",
    "YOUNG", "ADAPTIVE", "KIRNBIII", "VALLOTTI", "SCALA"};

/// What the temperament display shows while an MTS-ESP master tunes the keys.
constexpr const char *kMtsWord = "MTS-ESP";
static_assert(std::size(kTemperamentWords) ==
                  (size_t)Temperament::NumTemperaments,
              "a word for every temperament");
} // namespace

const char *TuningBar::temperamentWord(int index) {
  return kTemperamentWords[juce::jlimit(
      0, (int)std::size(kTemperamentWords) - 1, index)];
}

TuningBar::TuningBar(juce::AudioProcessorValueTreeState &state,
                     juce::Component &popupParent)
    : OptionBar("TUNING"), apvts(state) {
  temperament.setTooltip("How the twelve keys of the octave are tuned");
  root.setTooltip(
      "The key the temperament is built on, and the resonator's Series and "
      "Fifths");
  root.showSharpSign(true);
  reference.setTooltip("The pitch A is tuned to");
  retune.slider.setTooltip("How long Adaptive takes to slide a held note to "
                           "where the chord around it needs it. At zero it "
                           "jumps.");
  retune.slider.setTitle("Adaptive retune time");
  learn::tag(retune.slider, params::adaptiveRetuneId);
  retune.slider.setPopupDisplayEnabled(true, true, &popupParent);
  retune.slider.setDoubleClickReturnValue(
      true, (double)params::kAdaptiveRetuneSeconds[0]);
  retuneAttachment =
      std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
          apvts, params::adaptiveRetuneId, retune.slider);

  temperament.onClick = [this] {
    showList(temperament,
             settings::temperament(
                 apvts, scaleName != nullptr ? scaleName() : juce::String(),
                 onLoadScale != nullptr, mts),
             apvts);
  };

  // Opens only when something uses the root. See settings::rootInUse.
  root.onClick = [this] {
    if (settings::rootInUse(apvts, mts.following))
      showList(root, settings::root(apvts), apvts);
  };

  // Stays shut while an MTS-ESP master decides where A is.
  reference.onClick = [this] {
    if (!mts.following)
      showList(reference, settings::referencePitch(apvts), apvts);
  };

  // Every display as wide as its cells need. See PlayingBar.
  const auto natural = [](const SegmentDisplay &d) {
    return d.naturalWidth(kControlHeight);
  };

  std::vector<Item> scaleItems;
  for (int pc = 0; pc < 12; ++pc) {
    scale[(size_t)pc] = std::make_unique<SegmentDisplay>(
        juce::String(), SegmentDisplay::Bars::Seven, kScaleCells);
    scale[(size_t)pc]->setTooltip(
        "How far this note sits from equal temperament, in cents, with A on "
        "the reference pitch");
    scaleItems.push_back({scale[(size_t)pc].get(), natural(*scale[(size_t)pc]),
                          params::kPitchClassNames[(size_t)pc]});
  }
  drift.setTooltip("How far the held chord has drifted from just intonation on "
                   "the root, in commas. Never more than two either way.");
  // Lit only by the chord.
  pure.setInterceptsMouseClicks(false, false);
  pure.setWantsKeyboardFocus(false);
  pure.setButtonText("PURE");
  pure.setTooltip("Lit while every interval in the held chord is pure. Some "
                  "chords cannot be pure throughout.");

  styleSwitch(
      sevenths, "7:4", "Harmonic sevenths",
      "Tunes minor sevenths to the 7:4 harmonic seventh where nothing else in "
      "the chord clashes with it. Off, sevenths follow the chain of fifths.");
  sevenths.onClick = [this] {
    settings::apply(apvts, settings::kHarmonicSevenths);
    refresh();
  };

  styleSwitch(home, "NO DRIFT", "No drift",
              "Keeps the held chord close to home so the keyboard does not "
              "drift, sliding a held note by a comma when needed. Off, the "
              "tuning can wander up to two commas either way.");
  home.onClick = [this] {
    settings::apply(apvts, settings::kAdaptiveHome);
    refresh();
  };

  // What the keyboard is tuned to, and under Adaptive how far it has drifted.
  addGroup({{&temperament, natural(temperament), "TEMPERAMENT"},
            {&root, juce::jmax(30, natural(root)), "ROOT"},
            {&reference, natural(reference), "REFERENCE"},
            {&drift, natural(drift), "DRIFT"}});

  // How Adaptive behaves and what it is doing, only under Adaptive.
  adaptiveGroup = addGroup({{&home, 70, {}},
                            {&sevenths, 40, {}},
                            {&pure, 40, {}},
                            {&retune, 38, {}}});

  // Where every note sits.
  scaleGroup = addGroup(std::move(scaleItems));

  showChord(chord);
  refresh();
}

void TuningBar::refresh() {
  mts = mtsStatus != nullptr ? mtsStatus() : settings::MtsStatus{};

  const auto picked = settings::choiceIndex(apvts, params::temperamentId);
  const auto adaptive = picked == (int)Temperament::Adaptive && !mts.following;

  temperament.setReading(mts.following ? kMtsWord : temperamentWord(picked),
                         true);

  // A Scala file by its name, or as equal temperament when there is none.
  const auto file = picked == (int)Temperament::Scala && scaleName != nullptr
                        ? scaleName()
                        : juce::String();
  temperament.setTitle(
      juce::String("Temperament: ") +
      (mts.following
           ? (mts.scaleName.isNotEmpty() ? "MTS-ESP, " + mts.scaleName
                                         : juce::String("MTS-ESP master"))
       : picked != (int)Temperament::Scala
           ? juce::String(temperamentName((Temperament)picked))
       : file.isNotEmpty() ? "Scala file, " + file
                           : juce::String("Scala, no file loaded, so equal")));

  const auto key =
      juce::jlimit(0, (int)params::kPitchClassNames.size() - 1,
                   settings::choiceIndex(apvts, params::tuningRootId));
  const auto rootUsed = settings::rootInUse(apvts, mts.following);
  root.setReading(params::kPitchClassNames[(size_t)key], rootUsed);
  root.setTitle(juce::String("Root: ") + params::kPitchClassNames[(size_t)key] +
                (rootUsed        ? ""
                 : mts.following ? ", not used while MTS-ESP tunes the keys"
                                 : ", not used by equal temperament"));

  const auto hz = params::kReferenceHzChoices[(size_t)juce::jlimit(
      0, (int)params::kReferenceHzChoices.size() - 1,
      settings::choiceIndex(apvts, params::referenceHzId))];
  reference.setReading(juce::String(hz), !mts.following);
  reference.setTitle(
      "Reference pitch: " + juce::String(hz) + " Hz" +
      (mts.following ? ", not used while MTS-ESP tunes the keys" : ""));

  // The switches, PURE, Retune and the drift are only shown under Adaptive.
  setGroupShown(adaptiveGroup, adaptive);
  setItemShown(drift, adaptive);
  sevenths.setToggleState(settings::isOn(apvts, params::adaptiveSeventhId),
                          juce::dontSendNotification);
  home.setToggleState(settings::isOn(apvts, params::adaptiveHomeId),
                      juce::dontSendNotification);

  showScale();
}

void TuningBar::showChord(const AdaptiveSnapshot &snapshot) {
  chord = snapshot;

  const auto reading = AdaptiveReading::of(snapshot);

  // Pure needs at least two keys and every interval kept.
  const auto allPure = snapshot.count > 1 && reading.givenUp.isEmpty();
  pure.setToggleState(allPure, juce::dontSendNotification);
  pure.setTitle(allPure ? "Pure: every interval is pure"
                : reading.givenUp.isNotEmpty()
                    ? "Pure: dark, " + reading.givenUp.toLowerCase() +
                          " given up"
                    : juce::String("Pure: dark"));

  // Dark while the held chord is empty, where a zero would read as a value.
  const auto held = snapshot.count > 0;
  drift.setReading(held ? juce::String(reading.drift) : juce::String(), held);
  drift.setTitle(held
                     ? "Drift: " + juce::String(reading.drift) +
                           (std::abs(reading.drift) == 1 ? " comma" : " commas")
                     : juce::String("Drift: no keys held"));

  showScale();
}

bool TuningBar::isWhiteKey(const juce::Component *control) const {
  static constexpr bool kWhite[12] = {true,  false, true,  false, true,  true,
                                      false, true,  false, true,  false, true};

  for (int pc = 0; pc < 12; ++pc)
    if (control == scale[(size_t)pc].get())
      return kWhite[pc];

  return false;
}

juce::Colour TuningBar::captionColour(const Item &item) const {
  // On a white key, the ink a cap's legend is printed in.
  if (isWhiteKey(item.control))
    return OvertoniumLookAndFeel::lampLegend();

  return OptionBar::captionColour(item);
}

void TuningBar::paintGroupGround(juce::Graphics &g, int group,
                                 juce::Rectangle<int> bounds) const {
  if (group != scaleGroup)
    return;

  // Inside the pocket's own rounded edge, so its lip still shows round the
  // white keys at either end.
  juce::Graphics::ScopedSaveState state(g);
  juce::Path pocket;
  pocket.addRoundedRectangle(bounds.toFloat().reduced(1.0f), 3.0f);
  g.reduceClipRegion(pocket);

  // The unlit plastic every cap on the panel is moulded in.
  g.setColour(OvertoniumLookAndFeel::lampFace(colours::accent, false));

  // Each white key runs halfway into the gap either side of it, or out to the
  // pocket's edge at the end of a line, and the same top to bottom.
  const auto &items = itemsOf(group);
  const auto rowGap = (float)kRowGap;

  for (size_t i = 0; i < items.size(); ++i) {
    const auto &item = items[i];
    if (!item.shown || !item.control->isVisible() || !isWhiteKey(item.control))
      continue;

    const auto onLine = [&item](const Item &other) {
      return other.shown && other.control->isVisible() &&
             other.line.getY() == item.line.getY();
    };

    const auto x = (float)item.control->getX();
    const auto r = (float)item.control->getRight();
    const auto left = i > 0 && onLine(items[i - 1])
                          ? ((float)items[i - 1].control->getRight() + x) * 0.5f
                          : (float)bounds.getX();
    const auto right = i + 1 < items.size() && onLine(items[i + 1])
                           ? (r + (float)items[i + 1].control->getX()) * 0.5f
                           : (float)bounds.getRight();
    const auto top = item.line.getY() == bounds.getY()
                         ? (float)bounds.getY()
                         : (float)item.line.getY() - rowGap * 0.5f;
    const auto bottom = item.line.getBottom() == bounds.getBottom()
                            ? (float)bounds.getBottom()
                            : (float)item.line.getBottom() + rowGap * 0.5f;

    g.fillRect(juce::Rectangle<float>(left, top, right - left, bottom - top));
  }
}

void TuningBar::showScale() {
  const auto picked = settings::choiceIndex(apvts, params::temperamentId);
  const auto adaptive = picked == (int)Temperament::Adaptive && !mts.following;
  const auto rootClass =
      juce::jlimit(0, 11, settings::choiceIndex(apvts, params::tuningRootId));
  const auto referenceHz = (double)params::kReferenceHzChoices[(
      size_t)juce::jlimit(0, (int)params::kReferenceHzChoices.size() - 1,
                          settings::choiceIndex(apvts, params::referenceHzId))];

  const auto count = juce::jlimit(0, AdaptiveSnapshot::kMaxNotes, chord.count);
  const auto table = scaleTable != nullptr ? scaleTable() : ScaleTable{};

  for (int pc = 0; pc < 12; ++pc) {
    // Middle C's octave stands for every octave, since a pitch class sits the
    // same distance from equal temperament in all of them. A Scala file of a
    // size other than twelve, or an MTS-ESP master, can differ from one octave
    // to the next, so for those it is that octave alone.
    const auto key = 60 + pc;
    double hz = 0.0, equal = referenceHz * std::exp2((double)(key - 69) / 12.0);
    bool sounding = !adaptive;

    if (adaptive) {
      for (int i = 0; i < count && !sounding; ++i) {
        const auto &n = chord.notes[(size_t)i];
        if (((n.key % 12) + 12) % 12 == pc) {
          sounding = true;
          hz = n.hz;
          equal = chord.referenceHz * std::exp2((double)(n.key - 69) / 12.0);
        }
      }

      // For a pitch class outside the held chord, where it would land if it
      // were struck into silence: the version its pitch class used last.
      if (!sounding) {
        const auto version =
            chord.remembered[(size_t)((pc - rootClass + 12) % 12)];
        hz = noteFrequency(key, Temperament::Adaptive, rootClass, referenceHz) *
             std::exp2((double)version * tuning::kAdaptiveComma / 1200.0);
      }
    } else if (mts.following) {
      // From equal temperament on 440 Hz, which is what MTS-ESP measures
      // from, since the master decides where A is.
      equal = 440.0 * std::exp2((double)(key - 69) / 12.0);
      hz = mts.hz[(size_t)pc] > 0.0 ? mts.hz[(size_t)pc] : equal;
    } else {
      hz = noteFrequency(key, (Temperament)picked, rootClass, referenceHz,
                         &table);
    }

    const auto cents = centsBetween(equal, hz);
    const auto text = centsReading(cents);
    auto &display = *scale[(size_t)pc];

    // A Scala file can sit hundreds of cents from equal, more than four cells
    // hold with the tenth. Whole cents then, and the over-range sign only
    // past a thousand. Screen readers still get the tenth.
    const auto cellsNeeded = text.length() - (text.containsChar('.') ? 1 : 0);
    display.setReading(cellsNeeded > kScaleCells
                           ? juce::String(juce::roundToInt(cents))
                           : text,
                       sounding);
    display.setTitle(juce::String(params::kPitchClassNames[(size_t)pc]) + ": " +
                     text + " cents from equal" +
                     (adaptive ? (sounding ? ", held" : ", not held") : ""));
  }
}

} // namespace ovt::ui
