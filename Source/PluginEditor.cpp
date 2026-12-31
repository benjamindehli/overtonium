#include "PluginEditor.h"
#include "UI/LearnMenu.h"
#include "UI/SettingsMenus.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Presets.h"
#include "Scala.h"
#include "UI/Theme.h"
#include "UpdateCheck.h"

using namespace ovt;
using namespace ovt::ui;

namespace {
using ovt::ui::kScrollBarThickness;
/// Breathing room between the noise channel and the scrolling series.
constexpr int kMasterGap = 8;

/// The space between the maker's badge and the KEYS button under it.
constexpr int kBadgeGap = 8;

/// How far the LEVEL caption reaches into the top of the fader row.
constexpr int kLevelCaptionRoom = 20;

/// The pointer tool button's height. It is taller than the header row it
/// stands in, which is only as tall as the channel numbers need.
constexpr int kToolButtonHeight = 22;

/// The two bars under the top bar and the keyboard along the bottom, as bits
/// of OvertoniumEditor::openBars.
constexpr int kPlayingBar = 1;
constexpr int kTuningBar = 2;
constexpr int kKeyboardBar = 4;

/// The narrowest window, in logical pixels: a usable stretch of mixer, and at
/// least as wide as the top bar needs to lay itself out.
int minimumLogicalWidth() {
  return juce::jmax(kGutterWidth + kStripWidth + kMasterGap + 6 * kStripWidth +
                        kScrollBarThickness,
                    ovt::ui::TopBar::minimumWidth());
}

/// State keys stored alongside the parameters so window size survives a reopen.
const juce::Identifier kEditorWidth{"editorWidth"};
const juce::Identifier kEditorHeight{"editorHeight"};
const juce::Identifier kEditorZoom{"editorZoom"};
const juce::Identifier kLinkScope{"linkScope"};

/// The channels the Selected scope reaches, as comma-separated harmonic
/// numbers.
const juce::Identifier kLinkSelection{"linkSelection"};

/// Whether LINK is on. Saved beside the scope and the curve, since it is
/// part of the same setting.
const juce::Identifier kLinkOn{"linkOn"};

/// Whether the fader drawing tool is latched on. Saved with the session, as
/// LINK is.
const juce::Identifier kDrawLatched{"drawLatched"};

/// The curve, by name. See linkCurveFromState.
const juce::Identifier kLinkCurveId{"linkCurveId"};

/// The old index-based curve key. Read when kLinkCurveId is absent, and
/// removed on the next write.
const juce::Identifier kLinkCurve{"linkCurve"};
const juce::Identifier kCollapsedSections{"collapsedSections"};

/// Which bars are open under the top bar, saved with the session.
const juce::Identifier kOpenBars{"openBars"};

/// How far the parameters are scrolled, saved with the session. Clamped on
/// the way in, since the window may be a different height.
const juce::Identifier kScroll{"parameterScroll"};

} // namespace

// =============================================================================

RowGutter::RowGutter() {
  // One button that always opens the tool menu. It shows the current tool's
  // pointer as its icon. See ui::PointerTool.
  toolButton.setTooltip(
      "What dragging in the mixer does. Pointer moves one control, Link moves "
      "its whole row, and Draw paints values across the channels.");
  toolButton.setTitle("Pointer tool");
  toolButton.setColour(juce::TextButton::textColourOnId, lampLit);

  // Always lit, since the plain pointer is a tool too and a dark button
  // would read as disabled. Set here because syncLinkUi returns early before
  // the first paint.
  toolButton.setToggleState(true, juce::dontSendNotification);

  toolButton.onClick = [this] {
    if (onLinkClicked != nullptr)
      onLinkClicked(&toolButton);
  };

  toolButton.onIcon = [this](juce::Graphics &g, juce::Rectangle<float> area,
                             juce::Colour colour) {
    ovt::ui::drawToolIcon(g, area, colour, tool);
  };

  addAndMakeVisible(toolButton);

  keyboardButton.setButtonText("KEYS");
  keyboardButton.setTitle("Keyboard");
  keyboardButton.setTooltip("Opens a keyboard along the bottom of the window, "
                            "to play with the mouse, with pitch bend, mod "
                            "wheel and pressure beside it");
  keyboardButton.setColour(juce::TextButton::textColourOnId, lampLit);
  keyboardButton.setWantsKeyboardFocus(false);
  keyboardButton.onClick = [this] {
    if (onKeyboardClicked)
      onKeyboardClicked();
  };
  addAndMakeVisible(keyboardButton);

  // L and T, like a channel's M and S, with the full name in the tooltip and
  // the accessible title.
  glideLegato.setButtonText("L");
  glideLegato.setTooltip(
      "Legato glide: only glide from a key that is still held. When off, every "
      "note glides from the last one, even after its key is released.");
  glideLegato.setTitle("Legato glide");
  glideLegato.setComponentID("glideLegato");
  glideLegato.onClick = [this] {
    if (onGlideLegatoClicked != nullptr)
      onGlideLegatoClicked();
  };

  glideFixedTime.setButtonText("T");
  glideFixedTime.setTooltip(
      "Fixed time: every glide takes the knob's time, however far it goes. "
      "When off, the knob is the time per octave, so wide leaps take longer.");
  glideFixedTime.setTitle("Fixed glide time");
  glideFixedTime.setComponentID("glideFixedTime");
  glideFixedTime.onClick = [this] {
    if (onGlideFixedTimeClicked != nullptr)
      onGlideFixedTimeClicked();
  };

  for (auto *b : {&glideLegato, &glideFixedTime})
    addAndMakeVisible(*b);

  syncGlide.setButtonText("G");
  syncGlide.setTooltip(
      "Glide sweeps sync: a synced partial sounds a new note at once, and its "
      "glide sweeps it across that note's harmonics. When off, the note glides "
      "with the partial.");
  syncGlide.setTitle("Glide sweeps sync");
  syncGlide.setComponentID("syncGlide");
  syncGlide.onClick = [this] {
    if (onSyncGlideClicked != nullptr)
      onSyncGlideClicked();
  };
  addAndMakeVisible(syncGlide);

  // dB, lit for the curve in decibels and dark for Classic.
  velocityDecibels.setButtonText("dB");
  velocityDecibels.setTooltip(
      "Velocity in dB: every step of velocity takes the same number of "
      "decibels, down to 40 dB at full. Dark is the Classic curve that patches "
      "made before it use. Switching converts every channel's amount so a "
      "medium note keeps its level.");
  velocityDecibels.setTitle("Velocity in decibels");
  velocityDecibels.setComponentID("velocityCurve");
  velocityDecibels.onClick = [this] {
    if (onVelocityCurveClicked != nullptr)
      onVelocityCurveClicked();
  };
  addAndMakeVisible(velocityDecibels);

  // The shared-modulator switch on each shape row, the same switch as the
  // last item in every shape button's menu.
  const auto setUpInPhase = [this](ovt::ui::ScreenSwitch &b, const char *which,
                                   const char *id,
                                   std::function<void()> RowGutter::*callback) {
    b.onIcon = ovt::ui::drawSharedIcon;
    b.setTooltip(juce::String(which) +
                 " shared by all notes: every note follows the same modulator "
                 "on each channel. When off, each note starts its own.");
    b.setTitle(juce::String(which) + " shared by all notes");
    b.setComponentID(id);
    b.onClick = [this, callback] {
      if (this->*callback != nullptr)
        (this->*callback)();
    };
    addAndMakeVisible(b);
  };

  setUpInPhase(pitchInPhase, "Pitch modulation", "pitchInPhase",
               &RowGutter::onPitchInPhaseClicked);
  setUpInPhase(ampInPhase, "Amp modulation", "ampInPhase",
               &RowGutter::onAmpInPhaseClicked);

  // The tempo switch on each rate row, a crotchet for a note value.
  const auto setUpTempo = [this](ovt::ui::ScreenSwitch &b, const char *which,
                                 const char *id,
                                 std::function<void()> RowGutter::*callback) {
    b.onIcon = ovt::ui::drawNoteIcon;
    b.setTooltip(juce::String(which) +
                 " rate follows the tempo: the RATE knob picks a note value, "
                 "from 4 bars to 1/32, timed by the host's tempo. While the "
                 "host plays, a shared modulator keeps in step with the song.");
    b.setTitle(juce::String(which) + " rate follows tempo");
    b.setComponentID(id);
    b.onClick = [this, callback] {
      if (this->*callback != nullptr)
        (this->*callback)();
    };
    addAndMakeVisible(b);
  };

  setUpTempo(pitchTempo, "Pitch modulation", "pitchTempo",
             &RowGutter::onPitchTempoClicked);
  setUpTempo(ampTempo, "Amp modulation", "ampTempo",
             &RowGutter::onAmpTempoClicked);

  headerCap.onPaint = [this](juce::Graphics &g) { paintHeaderBand(g); };
  addAndMakeVisible(headerCap);
}

void RowGutter::setHighlightedRow(Row row) {
  if (row == highlighted)
    return;

  const auto rows =
      layoutRows(getLocalBounds().reduced(0, kStripPadY), collapsed, scroll);

  repaintRowHighlight(*this, rows, highlighted);
  highlighted = row;
  repaintRowHighlight(*this, rows, highlighted);
}

void RowGutter::resized() {
  // The same rows the captions use, so the button stands in the band where
  // the strips put their channel numbers.
  const auto rows =
      layoutRows(getLocalBounds().reduced(0, kStripPadY), collapsed, scroll);

  // The cap first, then the button, so the button is in front of it. The
  // cap reaches the foot of the header row, which already includes the
  // column's top padding.
  headerCap.setBounds(0, 0, getWidth(),
                      juce::jmax(0, rows[(size_t)Row::Header].getBottom()));

  // The switches beside their captions, hidden when the section is folded.
  // Laid out before the cap is brought forward, so a row scrolled under the
  // header slides under it.
  const auto headerBottom = headerCap.getBottom();
  placeCaps(Row::PmShape, {&pitchInPhase}, rows, headerBottom);
  placeCaps(Row::Glide, {&glideLegato, &glideFixedTime}, rows, headerBottom);
  placeCaps(Row::Sync, {&syncGlide}, rows, headerBottom);
  placeCaps(Row::PmRate, {&pitchTempo}, rows, headerBottom);
  placeCaps(Row::AmShape, {&ampInPhase}, rows, headerBottom);
  placeCaps(Row::AmRate, {&ampTempo}, rows, headerBottom);
  placeCaps(Row::Velocity, {&velocityDecibels}, rows, headerBottom);

  headerCap.toFront(false);

  // Centred on the channel numbers, and reaching a little past the header row
  // into the padding above and the row below. See kToolButtonHeight.
  const auto header = rows[(size_t)Row::Header];
  toolButton.setBounds(
      header.withSizeKeepingCentre(header.getWidth() - 14, kToolButtonHeight));
  toolButton.toFront(false);

  // Under the maker's badge, and hidden when the window is too short to keep
  // it clear of the LEVEL caption.
  const auto button = keyboardButtonBounds(rows);
  keyboardButton.setVisible(button.getY() >= rows[(size_t)Row::Fader].getY() +
                                                 kLevelCaptionRoom);
  keyboardButton.setBounds(button);
}

juce::Rectangle<int>
RowGutter::keyboardButtonBounds(const ovt::ui::RowBounds &rows) const {
  // The tool button's place mirrored from the top of the column to its foot,
  // so the two stand the same distance in from either end.
  const auto header = rows[(size_t)Row::Header];
  const auto fromTop = header.getCentreY() - kToolButtonHeight / 2;
  const auto foot = rows[(size_t)Row::FaderText].getBottom() + kStripPadY;

  return {7, foot - fromTop - kToolButtonHeight, getWidth() - 14,
          kToolButtonHeight};
}

void RowGutter::setKeyboardOpen(bool open) {
  keyboardButton.setToggleState(open, juce::dontSendNotification);
}

void RowGutter::placeCaps(Row row,
                          std::initializer_list<juce::Component *> caps,
                          const ovt::ui::RowBounds &rows, int headerBottom) {
  // The size of a channel's M and S.
  constexpr int kCapSize = 18;
  constexpr int kGap = 4;

  const auto area = rows[(size_t)row];
  const bool shown = area.getHeight() > 0 && !rowIsCollapsed(row, collapsed) &&
                     area.getBottom() > headerBottom;

  // Right up against the caption, which is right-aligned eight pixels in and
  // measured in the unlit weight.
  const auto caption =
      juce::GlyphArrangement::getStringWidthInt(makeFont(9.5f), rowLabel(row));

  auto x = area.getRight() - 8 - caption - kGap - (int)caps.size() * kCapSize;
  const auto y = area.getCentreY() - kCapSize / 2;

  for (auto *cap : caps) {
    if (shown)
      cap->setBounds(x, y, kCapSize, kCapSize);

    cap->setVisible(shown);
    x += kCapSize;
  }
}

void RowGutter::setTool(ovt::ui::PointerTool which, ovt::ui::LinkCurve curve) {
  if (which == tool &&
      toolIcon.isValid() == (which != ovt::ui::PointerTool::Pointer))
    return;

  tool = which;
  toolIcon = ovt::ui::pointerToolImage(tool, curve, 1.0f);

  // Only the icon changes, and the button must be told or it repaints its
  // cached image. See GlowButton::iconChanged.
  toolButton.setTitle(juce::String("Tool: ") + ovt::ui::pointerToolName(tool));
  toolButton.iconChanged();
  repaint();
}

void RowGutter::setCollapsedSections(SectionMask mask) {
  if (mask == collapsed)
    return;

  collapsed = mask;
  resized();
  repaint();
}

void RowGutter::setScroll(int s) {
  if (s == scroll)
    return;

  scroll = s;
  resized();
  repaint();
}

void RowGutter::setVelocityCurve(bool decibels) {
  velocityDecibels.setToggleState(decibels, juce::dontSendNotification);
}

void RowGutter::setGlideSwitches(bool legato, bool fixedTime) {
  glideLegato.setToggleState(legato, juce::dontSendNotification);
  glideFixedTime.setToggleState(fixedTime, juce::dontSendNotification);
}

void RowGutter::setSyncGlide(bool on) {
  syncGlide.setToggleState(on, juce::dontSendNotification);
}

void RowGutter::setTempoSwitches(bool pitch, bool amp) {
  pitchTempo.setToggleState(pitch, juce::dontSendNotification);
  ampTempo.setToggleState(amp, juce::dontSendNotification);
}

void RowGutter::setSharedModulators(bool pitch, bool amp) {
  pitchInPhase.setToggleState(pitch, juce::dontSendNotification);
  ampInPhase.setToggleState(amp, juce::dontSendNotification);
}

void RowGutter::mouseDown(const juce::MouseEvent &e) {
  const auto rows =
      layoutRows(getLocalBounds().reduced(0, kStripPadY), collapsed, scroll);
  const auto section = headingSectionAt(rows, e.getPosition());

  if (section != Section::NumSections && onSectionToggled != nullptr)
    onSectionToggled(section);
}

void RowGutter::mouseMove(const juce::MouseEvent &e) {
  const auto rows =
      layoutRows(getLocalBounds().reduced(0, kStripPadY), collapsed, scroll);
  const auto section = headingSectionAt(rows, e.getPosition());
  const bool onHeading = section != Section::NumSections;

  setMouseCursor(onHeading ? juce::MouseCursor::PointingHandCursor
                           : juce::MouseCursor::NormalCursor);

  // Only the headings, since the other captions name controls elsewhere.
  if (onHoverChanged)
    onHoverChanged(onHeading ? sectionHeading(section) : kNoRow);
}

juce::String RowGutter::getTooltip() { return tooltipAt(getMouseXYRelative()); }

juce::String RowGutter::tooltipAt(juce::Point<int> point) const {
  const auto rows =
      layoutRows(getLocalBounds().reduced(0, kStripPadY), collapsed, scroll);

  for (int i = 0; i < kNumRows; ++i) {
    const auto row = (Row)i;

    // The rows paint draws a caption on, and only where it draws it.
    if (rowLabel(row) == nullptr || rowIsCollapsed(row, collapsed))
      continue;

    auto area = rows[(size_t)i];

    if (row == Row::Fader)
      area = area.removeFromTop(16);

    if (area.contains(point))
      return rowHelp(row);
  }

  return {};
}

void RowGutter::mouseExit(const juce::MouseEvent &) {
  if (onHoverChanged)
    onHoverChanged(kNoRow);
}

void RowGutter::paintHeaderBand(juce::Graphics &g) {
  // The header holds the tool button, which sits in front of this cap. See
  // resized.
  paintChannelBackground(*this, g, getLocalBounds(),
                         colours::panel.darker(0.37f));
  paintControlLight(*this, g, &headerCap);

  // The right-edge divider too, drawn here so it runs on through the cap.
  g.setColour(colours::outline);
  g.fillRect(getWidth() - 1, 0, 1, getHeight());
}

void RowGutter::paint(juce::Graphics &g) {
  paintChannelBackground(*this, g, getLocalBounds(),
                         colours::panel.darker(0.37f));

  // The light the tool button and the switches give off. Controls scrolled
  // under the header give none.
  paintControlLight(*this, g, &headerCap);

  const auto rows =
      layoutRows(getLocalBounds().reduced(0, kStripPadY), collapsed, scroll);

  if (rowShowsHighlight(highlighted))
    paintRowHighlight(g, rows[(size_t)highlighted]);

  for (int i = 0; i < kNumRows; ++i) {
    const auto row = (Row)i;
    const auto *text = rowLabel(row);

    if (text == nullptr)
      continue;

    auto area = rows[(size_t)i].reduced(8, 0);

    // "LEVEL" sits at the top of the tall fader row.
    if (row == Row::Fader)
      area = area.removeFromTop(16);

    // A folded row has zero height, so its caption would overlap the heading.
    if (rowIsCollapsed(row, collapsed))
      continue;

    const bool heading = isHeadingRow(row);
    const bool lit = row == highlighted && rowShowsHighlight(row);

    g.setFont(makeFont(heading ? 10.0f : 9.5f, heading || lit));
    g.setColour(lit ? colours::accent
                    : (heading ? colours::text : captionText));
    g.drawText(text, area, juce::Justification::centredRight, false);

    // The disclosure mark at the far left of the heading, pointing down when
    // open and right when folded.
    if (heading) {
      const auto section = sectionOf(row);
      const bool folded = isCollapsed(collapsed, section);
      // One triangle turned a quarter for both orientations. The centre clears
      // PITCH MOD, the longest caption.
      constexpr float kAlong = 7.0f;
      constexpr float kAcross = 4.0f;

      const float cx = 9.5f;
      const float cy = (float)rows[(size_t)i].getCentreY();

      juce::Path mark;

      if (folded)
        mark.addTriangle(cx - kAcross * 0.5f, cy - kAlong * 0.5f,
                         cx - kAcross * 0.5f, cy + kAlong * 0.5f,
                         cx + kAcross * 0.5f, cy);
      else
        mark.addTriangle(cx - kAlong * 0.5f, cy - kAcross * 0.5f,
                         cx + kAlong * 0.5f, cy - kAcross * 0.5f, cx,
                         cy + kAcross * 0.5f);

      // Lit with its own caption, since the two are one control.
      g.setColour(lit ? colours::accent : captionText);
      g.fillPath(mark);
    }
  }

  g.setColour(colours::outline);
  g.fillRect(getWidth() - 1, 0, 1, getHeight());

  // ---- the maker's badge ----------------------------------------------------
  // A badge in the foot of the fader row, the one place with spare room, over
  // the KEYS button.
  if (makersMark == nullptr)
    return;

  auto foot = rows[(size_t)Row::Fader];
  foot.removeFromTop(kLevelCaptionRoom);
  foot.setBottom(keyboardButtonBounds(rows).getY() - kBadgeGap);

  const auto art = makersMark->getDrawableBounds();
  const auto width = juce::jmin(getWidth() - 20, 58);
  const auto height = juce::roundToInt((float)width * art.getHeight() /
                                       juce::jmax(1.0f, art.getWidth()));

  // Drawn only when there is room.
  if (foot.getHeight() < height)
    return;

  const juce::Rectangle<int> badge(getWidth() - width - 10,
                                   foot.getBottom() - height, width, height);

  makersMark->drawWithin(g, badge.toFloat(), juce::RectanglePlacement::centred,
                         0.5f);
}

// =============================================================================

OvertoniumEditor::OvertoniumEditor(OvertoniumProcessor &p)
    : juce::AudioProcessorEditor(&p), topBar(p.apvts, *this),
      playingBar(p.apvts, *this), tuningBar(p.apvts, *this),
      noiseStrip(p.apvts, *this, *this), macroPanel(p.apvts) {
  for (int i = 0; i < kNumHarmonics; ++i)
    for (int r = 0; r < kNumRoles; ++r)
      oscParams[(size_t)i][(size_t)r] =
          p.apvts.getParameter(params::oscParamId(roleSuffix((Role)r), i));

  setLookAndFeel(&lookAndFeel);

  // A key light across the window, glow from the lit knobs and lamps, longer
  // shadows and a fine texture. Each panel paints the light under its own
  // controls. See dm::ui::paintControlLight.
  lookAndFeel.setPanelLit(true);

  // The background is filled edge to edge.
  setOpaque(true);

  addAndMakeVisible(content);
  content.addAndMakeVisible(topBar);
  content.addChildComponent(playingBar);
  content.addChildComponent(tuningBar);
  content.addChildComponent(keyboardBar);
  content.addAndMakeVisible(gutter);
  content.addAndMakeVisible(noiseStrip);
  content.addAndMakeVisible(viewport);

  viewport.setViewedComponent(&stripsHolder, false);
  viewport.setScrollBarsShown(false,
                              true); // horizontal only, so rows stay aligned
  viewport.setScrollBarThickness(kScrollBarThickness);

  strips.reserve(kNumHarmonics);
  for (int i = 0; i < kNumHarmonics; ++i) {
    auto strip =
        std::make_unique<ChannelStrip>(plugin().apvts, *this, *this, *this, i);
    strip->onSectionToggled = [this](Section s) { toggleSection(s); };
    stripsHolder.addAndMakeVisible(*strip);
    strips.push_back(std::move(strip));
  }

  topBar.isUpdateCheckAllowed = [] { return ovt::updateCheckAllowed(); };

  topBar.onUpdateCheckToggled = [this](bool allowed) {
    ovt::setUpdateCheckAllowed(allowed);

    // Answered in the menu, so the question counts as asked.
    ovt::markUpdateCheckOffered();

    if (allowed)
      maybeCheckForUpdates();
    else
      topBar.setUpdateAvailable({}, {});
  };

  // applyPreset goes through the processor, which records the name, so this
  // only shows it.
  topBar.onPresetChosen = [this](int index) {
    applyPreset(index);
    topBar.setPresetName(plugin().presetName());
  };

  topBar.onUserPresetChosen = [this](juce::File file) {
    juce::String error;
    bool loaded = false;

    plugin().recordEdit("Load preset", [this, &file, &error, &loaded] {
      loaded =
          presets::load(plugin().apvts, file, error, &plugin().macroChannels());
    });

    if (loaded)
      setPresetName(file.getFileNameWithoutExtension());
    else
      complain("Could not load that preset", error);
  };

  topBar.onSaveUserPreset = [this](juce::String name) {
    juce::String error;

    if (presets::save(plugin().apvts, name, error, &plugin().macroChannels()))
      setPresetName(presets::sanitiseName(name));
    else
      complain("Could not save that preset", error);
  };

  topBar.onCopyFactoryCode = [this] {
    const auto name = presets::sanitiseName(topBar.getPresetName());

    juce::SystemClipboard::copyTextToClipboard(presets::factoryCode(
        plugin().apvts, name.isEmpty() ? "Untitled" : name));

    complain("Copied", "The C++ for this patch is on the clipboard. Paste it "
                       "into Presets.cpp as a new case and add its name to "
                       "kNames.");
  };

  topBar.onZoomChanged = [this](float z) { setZoom(z); };

  // The Scala file the session holds, for both temperament lists, the Tuning
  // bar's readouts, and loading another.
  topBar.scaleName = [this] { return plugin().scaleName(); };
  tuningBar.scaleName = [this] { return plugin().scaleName(); };
  tuningBar.scaleTable = [this] { return plugin().scaleTable(); };
  topBar.onMakeFromRecording = [this] { chooseRecording(); };
  topBar.onLoadScale = [this] { chooseScaleFile(); };
  tuningBar.onLoadScale = [this] { chooseScaleFile(); };
  topBar.mtsStatus = [this] { return mtsStatus(); };
  tuningBar.mtsStatus = [this] { return mtsStatus(); };
  topBar.onFitAllChannels = [this] { fitAllChannels(); };

  topBar.onUndo = [this] { stepHistory(false); };
  topBar.onRedo = [this] { stepHistory(true); };
  topBar.canUndo = [this] { return plugin().undo().canUndo(); };
  topBar.canRedo = [this] { return plugin().undo().canRedo(); };

  // Needed to see key presses at all. Many hosts keep Cmd-Z for themselves,
  // so the menu has undo and redo too.
  setWantsKeyboardFocus(true);
  addMouseListener(&clickListener, true);

  // ---- moving between the controls from the keyboard ------------------------
  //
  // The areas in the order F6 visits them, top to bottom of the window. See
  // ovt::ui::FocusNavigator.
  navigator.areas = [this] {
    using Area = ovt::ui::FocusNavigator::Area;

    // A question covers the window until it is answered, and MACROS while it
    // is open, so the focus stays in it.
    if (notice.isShowing())
      return std::vector<Area>{{&notice, false, false}};

    if (macroPanel.isVisible())
      return std::vector<Area>{{&macroPanel, false, false}};

    std::vector<Area> out{{&topBar, false, false}};

    if (playingBar.isVisible())
      out.push_back({&playingBar, false, false});

    if (tuningBar.isVisible())
      out.push_back({&tuningBar, false, false});

    out.push_back({&gutter, false, true});
    out.push_back({&stripsHolder, true, true});
    out.push_back({&noiseStrip, false, true});

    if (keyboardBar.isVisible())
      out.push_back({&keyboardBar, false, false});

    return out;
  };

  // Whether the rows moved, where scrollParameters reports a wheel taken even
  // at either end.
  navigator.scrollRowsBy = [this](int delta) {
    const int before = scrollY;
    scrollParameters(delta);
    return scrollY != before;
  };

  navigator.isCovered = [this](const juce::Component &control) {
    if (notice.isShowing())
      return !notice.isParentOf(&control);

    return macroPanel.isVisible() && !macroPanel.isParentOf(&control);
  };

  navigator.onEscape = [this] {
    if (notice.isShowing()) {
      notice.decline();
      return true;
    }

    if (!macroPanel.isVisible())
      return false;

    showMacroPanel(false);
    return true;
  };

  navigator.prepare(content);
  navigator.values.bubbleParent = &content;
  addKeyListener(&navigator);

  // Over every control, MACROS and the notices included, and shown only while
  // the keyboard moves the focus. On top, so a panel brought to the front
  // stays under it. Unzoomed, as MACROS is.
  focusIndicator.setAlwaysOnTop(true);
  addAndMakeVisible(focusIndicator);

  // ---- restore the last window size -----------------------------------------
  //
  // A copy, taken once under the lock, since a host may be in
  // setStateInformation on another thread. See OvertoniumProcessor::stateLock.
  const auto state = [this] {
    const juce::ScopedLock sl(plugin().stateLock());
    return plugin().apvts.state.createCopy();
  }();

  zoom = (float)(double)state.getProperty(kEditorZoom, 1.0);
  zoom = juce::jlimit(0.5f, 2.0f, zoom);
  topBar.setZoomChoice(zoom);

  drawLatched = state.getProperty(kDrawLatched, false);
  drawArmed = drawLatched;

  topBar.setLinkEnabled(state.getProperty(kLinkOn, false));
  topBar.setLinkScope((LinkScope)juce::jlimit(
      0, (int)LinkScope::NumScopes - 1, (int)state.getProperty(kLinkScope, 0)));
  topBar.setLinkCurve(
      linkCurveFromState(state.getProperty(kLinkCurveId).toString(),
                         (int)state.getProperty(kLinkCurve, -1)));

  for (const auto &number : juce::StringArray::fromTokens(
           state.getProperty(kLinkSelection).toString(), ",", "")) {
    const auto i = number.trim().getIntValue() - 1;

    if (i >= 0 && i < kNumHarmonics)
      selection[(size_t)i] = true;
  }

  topBar.onSelectionCleared = [this] { clearSelection(); };
  selectionChanged(false);

  topBar.onLinkSettingsChanged = [this] {
    rememberTool();

    {
      // Every direct write to this tree holds the lock. See
      // OvertoniumProcessor::stateLock.
      const juce::ScopedLock sl(plugin().stateLock());
      auto &tree = plugin().apvts.state;

      tree.setProperty(kLinkScope, (int)topBar.getLinkScope(), nullptr);
      tree.setProperty(kLinkCurveId, linkCurveId(topBar.getLinkCurve()),
                       nullptr);
      tree.removeProperty(kLinkCurve, nullptr);
    }

    syncLinkUi();
  };

  // A function shared with the callback above, so opening a window and a
  // menu choice update the same things.
  syncLinkUi();

  // The menu belongs to the bar, which holds what it changes. The gutter
  // holds the button.
  gutter.onLinkClicked = [this](juce::Component *anchor) {
    topBar.showLinkMenu(anchor, {}, &plugin().midiLearn, currentTool());
  };

  topBar.onToolChosen = [this](ovt::ui::PointerTool which) {
    chooseTool(which);
  };

  topBar.onLearnRequested = [this](const juce::String &id) {
    showLearnMenu(id);
  };

  // Over everything including the bar, and hidden until asked for.
  addChildComponent(macroPanel);

  // Above even MACROS, so a waiting question stays on top.
  addChildComponent(notice);

  // While the window has the keyboard, a question takes it, so the keys
  // answer it and leave the controls under it alone. Answered, the keyboard
  // goes back to where it was.
  navigator.prepare(notice);

  notice.onShown = [this] {
    if (!hasKeyboardFocus(true) || notice.hasKeyboardFocus(true))
      return;

    auto *marked = focusIndicator.shownFor();
    noticeOpener = marked;

    notice.primaryButton().grabKeyboardFocus();

    if (marked != nullptr)
      focusIndicator.showFor(notice.primaryButton());
  };

  notice.onClosed = [this](bool hadFocus) {
    auto *back = noticeOpener.getComponent();
    noticeOpener = nullptr;

    if (!hadFocus)
      return;

    if (back != nullptr && back->isShowing()) {
      back->grabKeyboardFocus();
      focusIndicator.showFor(*back);
    } else {
      grabKeyboardFocus();
    }
  };

  macroPanel.channels = &plugin().macroChannels();
  macroPanel.recordEdit = [this](const juce::String &name,
                                 const std::function<void()> &change) {
    plugin().recordEdit(name, change);
  };
  macroPanel.currentSelection = [this] {
    std::uint32_t mask = 0;

    for (int i = 0; i < kNumHarmonics; ++i)
      if (selection[(size_t)i])
        mask |= 1u << i;

    return mask;
  };

  macroPanel.onLearnRequested = [this](const juce::String &id) {
    showLearnMenu(id);
  };

  macroPanel.onDismiss = [this] { showMacroPanel(false); };

  topBar.onMacrosClicked = [this] { showMacroPanel(!macroPanel.isVisible()); };

  for (auto *bar : {static_cast<ovt::ui::OptionBar *>(&playingBar),
                    static_cast<ovt::ui::OptionBar *>(&tuningBar)})
    bar->onLearnRequested = [this](const juce::String &id) {
      showLearnMenu(id);
    };

  playingBar.onMacroMenuRequested = [this](int macro) { showMacroMenu(macro); };

  noiseStrip.onLearnRequested = [this](const juce::String &id) {
    showLearnMenu(id);
  };

  // Filled now, since housekeeping only runs at 4 Hz.
  topBar.updatePanelReadouts(plugin().getSampleRate());

  // Read before the heights below, which depend on the fold state.
  collapsedSections =
      (SectionMask)(int)state.getProperty(kCollapsedSections, 0) &
      ((1u << kNumSections) - 1u);
  publishCollapsedSections();

  // Also before the heights, since an open bar takes height.
  openBars = (int)state.getProperty(kOpenBars, 0) &
             (kPlayingBar | kTuningBar | kKeyboardBar);
  playingBar.setVisible((openBars & kPlayingBar) != 0);
  tuningBar.setVisible((openBars & kTuningBar) != 0);
  keyboardBar.setVisible((openBars & kKeyboardBar) != 0);
  topBar.setBarsOpen(playingBar.isVisible(), tuningBar.isVisible());
  topBar.onPlayingClicked = [this] { toggleBar(kPlayingBar); };

  // A bar that gains or loses a row takes the mixer's height with it.
  for (auto *bar : {static_cast<ovt::ui::OptionBar *>(&playingBar),
                    static_cast<ovt::ui::OptionBar *>(&tuningBar),
                    static_cast<ovt::ui::OptionBar *>(&keyboardBar)})
    bar->onHeightMayChange = [this] {
      if (getWidth() > 0) {
        applyResizeLimits();
        resized();
      }
    };
  topBar.onTuningClicked = [this] { toggleBar(kTuningBar); };

  // The on-screen keyboard plays as the computer keys do, and moves and shows
  // their octave and velocity.
  gutter.setKeyboardOpen(keyboardBar.isVisible());
  gutter.onKeyboardClicked = [this] { toggleBar(kKeyboardBar); };

  keyboardBar.onNote = [this](int note, int velocity) {
    sendKeyboardNote(note, velocity);
  };
  keyboardBar.onOctaveStep = [this](int step) {
    computerKeys.stepOctave(step);
    showComputerKeys();
  };
  keyboardBar.onVelocityStep = [this](int step) {
    computerKeys.stepVelocity(step);
    showComputerKeys();
  };
  keyboardBar.onBend = [this](float v) { plugin().queueKeyboardBend(v); };
  keyboardBar.onWheel = [this](float v) { plugin().queueKeyboardWheel(v); };
  keyboardBar.onPressure = [this](float v) {
    plugin().queueKeyboardPressure(v);
  };
  showComputerKeys();

  // Clamped later by resized(), once the scroll range is known.
  scrollY = juce::jmax(0, (int)state.getProperty(kScroll, 0));

  // Hidden until there is something to scroll.
  content.addChildComponent(parameterBar);
  parameterBar.addListener(this);
  parameterBar.setAutoHide(false);

  gutter.onSectionToggled = [this](Section s) { toggleSection(s); };

  // A switch click flips the parameter in one gesture. The switch lights
  // from the parameter, so presets and menus that move it show too.
  const auto flip = [this](const char *id) {
    if (auto *param = plugin().apvts.getParameter(id))
      ovt::params::setAsOneStep(param, param->getValue() > 0.5f ? 0.0f : 1.0f);

    syncSharedModulators();
  };

  gutter.onGlideLegatoClicked = [flip] { flip(ovt::params::glideTriggerId); };
  gutter.onGlideFixedTimeClicked = [flip] { flip(ovt::params::glideModeId); };
  gutter.onSyncGlideClicked = [flip] { flip(ovt::params::syncGlideId); };
  gutter.onPitchInPhaseClicked = [flip] { flip(ovt::params::pmInPhaseId); };
  gutter.onAmpInPhaseClicked = [flip] { flip(ovt::params::amInPhaseId); };
  gutter.onPitchTempoClicked = [flip] { flip(ovt::params::pmTempoId); };
  gutter.onAmpTempoClicked = [flip] { flip(ovt::params::amTempoId); };

  // More than a flip: every channel's amount is converted with it.
  gutter.onVelocityCurveClicked = [this] {
    ovt::params::switchVelocityCurve(plugin().apvts);
    syncSharedModulators();
  };

  // Index -1, as for the noise channel, so LINK previews arm only from the
  // partials' strips.
  gutter.onHoverChanged = [this](Row row) { hoverChanged(-1, row); };
  noiseStrip.onSectionToggled = [this](Section s) { toggleSection(s); };

  const auto standard = standardSize();

  const int savedWidth =
      (int)state.getProperty(kEditorWidth, standard.getWidth());
  const int savedHeight =
      (int)state.getProperty(kEditorHeight, standard.getHeight());

  setResizable(true, true);
  applyResizeLimits(savedWidth);

  // Explicit casts, to keep clang's precision warning quiet.
  setSize(juce::roundToInt((float)savedWidth * zoom),
          juce::roundToInt((float)savedHeight * zoom));

  // Before the first paint, ahead of the first housekeeping tick.
  syncSharedModulators();

  startTimerHz(30);

  // Whatever was loaded before this window opened. Empty shows the
  // placeholder.
  topBar.setPresetName(plugin().presetName());

  // Last, so a prompt appears only over a finished window.
  offerUpdateCheck();
}

void OvertoniumEditor::parentHierarchyChanged() {
  // Deferred, since this runs while the window is taking the editor as its
  // content and is still at its initial size. Restyling now would lay the
  // editor out at that size. Safe if the editor closes first.
  juce::MessageManager::callAsync([safe = SafePointer<OvertoniumEditor>(this)] {
    if (safe != nullptr)
      safe->dressStandaloneWindow();
  });
}

void OvertoniumEditor::dressStandaloneWindow() {
  if (plugin().wrapperType != juce::AudioProcessor::wrapperType_Standalone)
    return;

  // The keys play only once the window is the standalone's, and the window
  // needs the keyboard before the first key.
  setComputerKeysEnabled(true);
  grabKeyboardFocus();

  // After the constructor, since the standalone makes the editor its content
  // only afterwards.
  if (auto *window =
          dynamic_cast<juce::DocumentWindow *>(getTopLevelComponent()))
    dressWindow(*window);
}

void OvertoniumEditor::componentMovedOrResized(juce::Component &component, bool,
                                               bool wasResized) {
  if (!wasResized)
    return;

  if (auto *window = dynamic_cast<juce::DocumentWindow *>(&component))
    centreWindowOptionsButton(*window);
}

void OvertoniumEditor::centreWindowOptionsButton(juce::DocumentWindow &window) {
  const auto bar = window.getTitleBarArea();

  // By name, since the button is JUCE's. Only the standalone's window has
  // one.
  for (auto *child : window.getChildren()) {
    auto *button = dynamic_cast<juce::TextButton *>(child);

    if (button == nullptr || button->getName() != "Options")
      continue;

    button->setBounds(button->getBounds().withY(
        bar.getY() + (bar.getHeight() - button->getHeight()) / 2));
    return;
  }
}

void OvertoniumEditor::dressWindow(juce::DocumentWindow &window) {
  // Only once, since this runs on every hierarchy change and restyling sends
  // a look and feel change through the whole window.
  if (&window.getLookAndFeel() == &lookAndFeel)
    return;

  // Recreates the title bar buttons in our style. Safe although the window
  // outlives the editor, since a component holds its look and feel weakly. A
  // test pins that.
  window.setLookAndFeel(&lookAndFeel);
  window.setBackgroundColour(colours::background);

  // Re-centres the title bar contents after every layout. Only one window is
  // listened to at a time.
  if (auto *previous = standaloneWindow.getComponent())
    previous->removeComponentListener(this);

  window.addComponentListener(this);
  standaloneWindow = &window;

  centreWindowOptionsButton(window);
}

void OvertoniumEditor::setPresetName(const juce::String &name) {
  plugin().setLoadedPresetName(name);
  topBar.setPresetName(name);
}

OvertoniumEditor::~OvertoniumEditor() {
  stopTimer();
  removeMouseListener(&clickListener);

  // A key's gesture is closed while its slider is still here.
  navigator.values.letGo();

  // So a key held as the window closes does not leave its note sounding, nor
  // a key or a bend held with the mouse.
  setComputerKeysEnabled(false);
  keyboardBar.letGo();

  if (auto *window = standaloneWindow.getComponent())
    window->removeComponentListener(this);

  // Asked to stop and left to finish: waiting on the message thread could hang
  // the window.
  plugin().updates().cancel();
  plugin().updates().setListener(nullptr);

  // Before the controls go, since a control being dragged leaves its gesture
  // open when it is destroyed.
  plugin().windowClosing();

  setLookAndFeel(nullptr);
}

void OvertoniumEditor::paint(juce::Graphics &g) {
  const auto r = getLocalBounds().toFloat();

  g.setGradientFill(juce::ColourGradient(
      colours::background.brighter(0.16f), r.getX(), r.getY(),
      colours::background.darker(0.35f), r.getRight(), r.getBottom(), false));
  g.fillRect(r);

  // A plain fill, since the opaque strips cover almost the whole window and
  // would hide grain and a vignette. A vignette would also need
  // paintOverChildren, which runs for every meter repaint.
}

void OvertoniumEditor::resized() {
  // A drag of the window's corner is painted unlit, since every step repaints
  // the whole window and the light makes that about three times as slow.
  lookAndFeel.windowResized(*this);

  const int logicalWidth = juce::roundToInt((float)getWidth() / zoom);
  const int logicalHeight = juce::roundToInt((float)getHeight() / zoom);

  // The minimum height changes when the top bar reflows, so the limits are
  // reapplied on a change. Only on a change, since applying them resizes and
  // comes back here.
  if (chromeHeight(juce::jmax(minimumLogicalWidth(), logicalWidth)) !=
      limitsChromeHeight) {
    const auto before = getBounds();
    applyResizeLimits(logicalWidth);

    // If raising the floor grew the window, that pass has already laid
    // everything out at the new size.
    if (getBounds() != before)
      return;
  }

  // Over the whole window and unzoomed, since the macro panel and notices sit
  // outside the instrument's scale.
  macroPanel.setBounds(getLocalBounds());
  notice.setBounds(getLocalBounds());

  content.setTransform(juce::AffineTransform::scale(zoom));
  content.setBounds(0, 0, logicalWidth, logicalHeight);

  auto area = content.getLocalBounds();
  topBar.setBounds(
      area.removeFromTop(ovt::ui::TopBar::heightForWidth(logicalWidth)));

  // Playing above Tuning, in the order their buttons stand in.
  for (auto *bar : {static_cast<juce::Component *>(&playingBar),
                    static_cast<juce::Component *>(&tuningBar)})
    if (bar->isVisible())
      bar->setBounds(area.removeFromTop(
          static_cast<ovt::ui::OptionBar *>(bar)->heightForWidth(
              logicalWidth)));

  // The keyboard along the bottom, under the faders.
  if (keyboardBar.isVisible())
    keyboardBar.setBounds(
        area.removeFromBottom(keyboardBar.heightForWidth(logicalWidth)));

  // Flush with the edges. The vertical breathing room is kStripPadY inside each
  // column.
  const auto gutterArea = area.removeFromLeft(kGutterWidth);

  // The scroll bar width is always reserved, so the channels stay put when it
  // appears.
  const auto parameterBarArea = area.removeFromRight(kScrollBarThickness);

  // Noise is pinned on the far right, outside the scrolling series.
  const auto noiseArea = area.removeFromRight(kStripWidth);
  area.removeFromRight(kMasterGap);

  viewport.setBounds(area);

  const int stripHeight = viewport.getMaximumVisibleHeight();

  gutter.setBounds(gutterArea.withHeight(stripHeight));
  noiseStrip.setBounds(noiseArea.withHeight(stripHeight));
  stripsHolder.setSize(kNumHarmonics * kStripWidth, stripHeight);

  for (int i = 0; i < (int)strips.size(); ++i)
    strips[(size_t)i]->setBounds(i * kStripWidth, 0, kStripWidth, stripHeight);

  // Every column gets the same scroll, so captions stay beside their knobs.
  // Clamped here, since the range depends on the height and the fold state.
  const auto bands =
      layoutBands(juce::Rectangle<int>(0, 0, kStripWidth, stripHeight)
                      .reduced(kStripPadX, kStripPadY),
                  collapsedSections);

  scrollRange = bands.maxScroll;
  scrollBandHeight = bands.middle.getHeight();

  scrollY = juce::jlimit(0, scrollRange, scrollY);

  // The full height of the mixer, which reaches past the band it scrolls.
  parameterBar.setVisible(scrollRange > 0);
  parameterBar.setBounds(parameterBarArea);

  parameterBar.setRangeLimits(0.0, (double)bands.contentHeight,
                              juce::dontSendNotification);
  syncScrollBar();

  gutter.setScroll(scrollY);
  noiseStrip.setScroll(scrollY);

  for (auto &strip : strips)
    strip->setScroll(scrollY);

  // Only write what changed, since a live resize fires this constantly. The
  // lock covers the reads as well as the writes. See
  // OvertoniumProcessor::stateLock.
  const juce::ScopedLock sl(plugin().stateLock());
  auto &state = plugin().apvts.state;

  if ((int)state.getProperty(kEditorWidth, -1) != logicalWidth)
    state.setProperty(kEditorWidth, logicalWidth, nullptr);

  if ((int)state.getProperty(kEditorHeight, -1) != logicalHeight)
    state.setProperty(kEditorHeight, logicalHeight, nullptr);

  if (std::abs((double)state.getProperty(kEditorZoom, -1.0) - (double)zoom) >
      1.0e-6)
    state.setProperty(kEditorZoom, (double)zoom, nullptr);
}

juce::Rectangle<int> OvertoniumEditor::standardSize() const {
  // Wide enough for all 32 strips, and tall enough for every open section.
  const int width = kGutterWidth + kStripWidth + kMasterGap +
                    kNumHarmonics * kStripWidth + kScrollBarThickness;

  // At this width the sideways scroll bar is hidden, so its room goes to the
  // strips.
  return {width, chromeHeight(width) - kScrollBarThickness +
                     preferredStripHeight(collapsedSections)};
}

void OvertoniumEditor::fitAllChannels() {
  const auto standard = standardSize();

  // The limits first, for the width about to be set, since setSize ignores
  // them.
  applyResizeLimits(standard.getWidth());

  setSize(juce::roundToInt((float)standard.getWidth() * zoom),
          juce::roundToInt((float)standard.getHeight() * zoom));
}

void OvertoniumEditor::applyResizeLimits() {
  applyResizeLimits(juce::roundToInt((float)getWidth() / zoom));
}

void OvertoniumEditor::applyResizeLimits(int forLogicalWidth) {
  // Limits are in logical pixels, so they scale with the zoom.
  const int minWidth = minimumLogicalWidth();

  // The height floor follows the width, since the top bar takes more rows
  // as the window narrows. Computed from at least minWidth, which covers an
  // unset size during construction.
  const int width = juce::jmax(minWidth, forLogicalWidth);
  const int chrome = chromeHeight(width);
  const int minHeight = chrome + minimumStripHeight(collapsedSections);

  limitsChromeHeight = chrome;

  setResizeLimits(juce::roundToInt((float)minWidth * zoom),
                  juce::roundToInt((float)minHeight * zoom),
                  juce::roundToInt(2600.0f * zoom),
                  juce::roundToInt(1400.0f * zoom));
}

void OvertoniumEditor::setZoom(float newZoom) {
  newZoom = juce::jlimit(0.5f, 2.0f, newZoom);

  if (std::abs(newZoom - zoom) < 0.001f)
    return;

  const auto logicalWidth = (float)getWidth() / zoom;
  const auto logicalHeight = (float)getHeight() / zoom;

  zoom = newZoom;

  // The bar keeps its own copy for the tick in the Zoom submenu.
  topBar.setZoomChoice(zoom);

  applyResizeLimits(juce::roundToInt(logicalWidth));

  setSize(juce::roundToInt(logicalWidth * zoom),
          juce::roundToInt(logicalHeight * zoom));
}

void OvertoniumEditor::publishCollapsedSections() {
  gutter.setCollapsedSections(collapsedSections);
  noiseStrip.setCollapsedSections(collapsedSections);

  for (auto &strip : strips)
    strip->setCollapsedSections(collapsedSections);
}

void OvertoniumEditor::scrollBarMoved(juce::ScrollBar *bar, double newStart) {
  if (bar != &parameterBar)
    return;

  // Through scrollParameters, as the wheel is. Guarded so the bar stays under
  // the pointer while it is being dragged.
  const juce::ScopedValueSetter<bool> dragging(barIsDriving, true);

  scrollParameters(juce::roundToInt(newStart) - scrollY);
}

bool OvertoniumEditor::scrollParameters(int delta) {
  if (scrollRange <= 0)
    return false;

  // Straight to the pixel asked for. The header cap hides a part row.
  const int wanted = juce::jlimit(0, scrollRange, scrollY + delta);

  // Consumed even at either end, so the wheel stays with the rows, where it
  // would otherwise fall through and scroll the mixer sideways.
  if (wanted == scrollY)
    return true;

  scrollY = wanted;

  gutter.setScroll(scrollY);
  noiseStrip.setScroll(scrollY);

  for (auto &strip : strips)
    strip->setScroll(scrollY);

  if (!barIsDriving)
    syncScrollBar();

  {
    // See OvertoniumProcessor::stateLock.
    const juce::ScopedLock sl(plugin().stateLock());
    plugin().apvts.state.setProperty(kScroll, scrollY, nullptr);
  }

  return true;
}

void OvertoniumEditor::syncScrollBar() {
  // The wheel moves the rows directly, skipping resized(), so the bar is told
  // here. Silently, to avoid a call back.
  parameterBar.setCurrentRange(
      juce::Range<double>((double)scrollY,
                          (double)(scrollY + scrollBandHeight)),
      juce::dontSendNotification);
}

void OvertoniumEditor::mouseWheelMove(const juce::MouseEvent &e,
                                      const juce::MouseWheelDetails &wheel) {
  // Sideways scrolling goes straight to the mixer's viewport, since the
  // gutter and noise channel are its siblings and a bubbled event would stop
  // here.
  const bool sideways = std::abs(wheel.deltaX) > std::abs(wheel.deltaY);

  if (sideways || e.mods.isShiftDown()) {
    if (viewport.useMouseWheelMoveIfNeeded(e, wheel))
      return;
  } else if (scrollParameters(ovt::ui::wheelPixels(wheel))) {
    return;
  }

  juce::Component::mouseWheelMove(e, wheel);
}

int OvertoniumEditor::chromeHeight(int logicalWidth) const {
  // The top bar and each open bar reflow when narrow, so all of it depends
  // on the width.
  auto height =
      ovt::ui::TopBar::heightForWidth(logicalWidth) + kScrollBarThickness;

  if ((openBars & kPlayingBar) != 0)
    height += playingBar.heightForWidth(logicalWidth);
  if ((openBars & kTuningBar) != 0)
    height += tuningBar.heightForWidth(logicalWidth);
  if ((openBars & kKeyboardBar) != 0)
    height += keyboardBar.heightForWidth(logicalWidth);

  return height;
}

void OvertoniumEditor::toggleBar(int bar) {
  openBars ^= bar;

  // Refreshed before it shows, so it always opens on current values.
  playingBar.refresh();
  tuningBar.refresh();

  playingBar.setVisible((openBars & kPlayingBar) != 0);
  tuningBar.setVisible((openBars & kTuningBar) != 0);
  keyboardBar.setVisible((openBars & kKeyboardBar) != 0);
  topBar.setBarsOpen(playingBar.isVisible(), tuningBar.isVisible());
  gutter.setKeyboardOpen(keyboardBar.isVisible());

  {
    // See OvertoniumProcessor::stateLock.
    const juce::ScopedLock sl(plugin().stateLock());
    plugin().apvts.state.setProperty(kOpenBars, openBars, nullptr);
  }

  // The floor moves by a row. A window at the old floor grows, any other
  // keeps its size and the mixer gives up the height.
  applyResizeLimits();
  resized();
}

void OvertoniumEditor::toggleSection(Section section) {
  if (section == Section::NumSections)
    return;

  collapsedSections ^= sectionBit(section);

  publishCollapsedSections();
  {
    // See OvertoniumProcessor::stateLock.
    const juce::ScopedLock sl(plugin().stateLock());
    plugin().apvts.state.setProperty(kCollapsedSections, (int)collapsedSections,
                                     nullptr);
  }

  // The window keeps its size. The rows scroll, so folding only shows more
  // of them.
  resized();
}

void OvertoniumEditor::maybeCheckForUpdates() {
  if (!ovt::updateCheckAllowed())
    return;

  // A SafePointer, since the fetch outlives the window. The answer arrives
  // on the message thread, where the editor is also destroyed, so the pointer
  // is either valid or null.
  plugin().updates().setListener(
      [safe = juce::Component::SafePointer<OvertoniumEditor>(this)] {
        if (auto *editor = safe.getComponent())
          if (const auto release = editor->plugin().updates().newerRelease())
            editor->announceRelease(release->version, release->url);
      });

  plugin().updates().start(OVERTONIUM_VERSION);
}

void OvertoniumEditor::offerUpdateCheck() {
  if (ovt::updateCheckAllowed()) {
    maybeCheckForUpdates();
    return;
  }

  if (ovt::updateCheckOffered())
    return;

  // Shown inside the window, so a host scanning plugins carries on, and marked
  // only when answered, so the one time it is asked waits for a person to
  // answer.
  notice.show(
      "UPDATES",
      "Overtonium can check for a new version when its window opens. "
      "It reads one small file from the project's website and sends "
      "nothing about you. You can change this any time under "
      "SETTINGS.",
      "Check for updates", "Not now",
      [this] {
        ovt::markUpdateCheckOffered();
        ovt::setUpdateCheckAllowed(true);
        maybeCheckForUpdates();
      },
      [] { ovt::markUpdateCheckOffered(); });
}

void OvertoniumEditor::announceRelease(const juce::String &version,
                                       const juce::String &url) {
  // SETTINGS shows it for as long as it is true.
  topBar.setUpdateAvailable(version, url);

  // And a dialog once per release, marked when answered.
  if (ovt::announcedVersion() == version)
    return;

  notice.show(
      "UPDATE",
      "Overtonium " + version +
          " is available. The release notes list what has changed. "
          "SETTINGS stays lit until you install it.",
      "See what's new", "Later",
      [version, url] {
        ovt::markVersionAnnounced(version);
        juce::URL(url).launchInDefaultBrowser();
      },
      [version] { ovt::markVersionAnnounced(version); });
}

void OvertoniumEditor::applyPreset(int index) {
  // Through the processor so the host's program follows. Recorded for undo,
  // since a person chose it. A program change from MIDI stays out of the
  // history.
  plugin().recordEdit("Load preset",
                      [this, index] { plugin().applyFactoryPreset(index); });
}

void OvertoniumEditor::chooseScaleFile() {
  scaleChooser = std::make_unique<juce::FileChooser>("Load a Scala file",
                                                     juce::File(), "*.scl");

  // A SafePointer, since the window can close while the chooser is open.
  juce::Component::SafePointer<OvertoniumEditor> self(this);

  scaleChooser->launchAsync(juce::FileBrowserComponent::openMode |
                                juce::FileBrowserComponent::canSelectFiles,
                            [self](const juce::FileChooser &chooser) {
                              if (self == nullptr)
                                return;

                              const auto file = chooser.getResult();

                              if (file == juce::File())
                                return;

                              const auto error = self->loadScaleFile(file);

                              if (error.isNotEmpty())
                                self->complain("Could not load that Scala file",
                                               error);
                            });
}

void OvertoniumEditor::chooseRecording() {
  // One at a time. A second pick while the first is measured would only be
  // overwritten by it.
  if (recordingMeasurement.isBusy())
    return;

  recordingChooser = std::make_unique<juce::FileChooser>(
      "Make a preset from a recording", juce::File(),
      ovt::recording::kFilePatterns);

  // A SafePointer, since the window can close while the chooser is open, or
  // before the measurement comes back.
  juce::Component::SafePointer<OvertoniumEditor> self(this);

  recordingChooser->launchAsync(
      juce::FileBrowserComponent::openMode |
          juce::FileBrowserComponent::canSelectFiles,
      [self](const juce::FileChooser &chooser) {
        if (self == nullptr)
          return;

        const auto file = chooser.getResult();

        if (file == juce::File())
          return;

        std::vector<float> samples, side;
        double sampleRate = 0.0;
        const auto error =
            ovt::recording::read(file, samples, side, sampleRate);

        if (error.isNotEmpty())
          return self->complain("Could not make a preset from that recording",
                                error);

        const auto name = file.getFileNameWithoutExtension();
        const auto fileName = file.getFileName();

        self->recordingMeasurement.start(
            std::move(samples), std::move(side), sampleRate,
            [self, name, fileName](const ovt::resynthesis::Result &result) {
              if (self == nullptr)
                return;

              if (result.outcome != ovt::resynthesis::Outcome::Made)
                return self->complain(
                    "Could not make a preset from that recording",
                    ovt::recording::explain(result.outcome, fileName));

              self->useRecording(result, name);
            });
      });
}

void OvertoniumEditor::useRecording(const ovt::resynthesis::Result &result,
                                    const juce::String &name) {
  plugin().recordEdit("Make a preset from a recording", [this, &result] {
    presets::fromRecording(plugin().apvts, result);
  });

  // Shown by the file's name until it is saved under one of its own.
  setPresetName(presets::sanitiseName(name));
}

ovt::ui::settings::MtsStatus OvertoniumEditor::mtsStatus() const {
  ovt::ui::settings::MtsStatus status;
  const auto &p = plugin();

  status.libraryFound = p.mtsLibraryFound();
  status.following = p.followingMts();

  if (status.following) {
    status.scaleName = p.mtsScaleName();

    for (int pc = 0; pc < 12; ++pc)
      status.hz[(size_t)pc] = p.mtsFrequency(60 + pc);
  }

  return status;
}

juce::String OvertoniumEditor::loadScaleFile(const juce::File &file) {
  if (!file.existsAsFile())
    return file.getFileName() + " cannot be found.";

  if (file.getSize() > ovt::scala::kMaxFileBytes)
    return file.getFileName() + " is too large to be a Scala file.";

  const auto error = plugin().loadScale(file.loadFileAsString(),
                                        file.getFileNameWithoutExtension());

  // Whatever the temperament did, the table moved, so the readouts are worked
  // out again.
  if (error.isEmpty())
    tuningBar.refresh();

  return error;
}

void OvertoniumEditor::complain(const juce::String &title,
                                const juce::String &detail) {
  // The one button is both the default and the way out, so Return and Escape
  // both close it, whichever platform draws the box.
  juce::NativeMessageBox::showForOptionsAsync(
      juce::MessageBoxOptions()
          .withIconType(juce::MessageBoxIconType::NoIcon)
          .withTitle(title)
          .withMessage(detail)
          .withButton(juce::MessageBoxButtonOptions("OK", 0)
                          .withRole(juce::MessageBoxButtonRole::cancel)
                          .withPreferredAction())
          .withAssociatedComponent(this),
      nullptr);
}

// ---- LINK -------------------------------------------------------------------

juce::RangedAudioParameter *OvertoniumEditor::oscParameter(Role role,
                                                           int index) const {
  if (!juce::isPositiveAndBelow(index, kNumHarmonics) ||
      !juce::isPositiveAndBelow((int)role, kNumRoles))
    return nullptr;

  return oscParams[(size_t)index][(size_t)role];
}

bool OvertoniumEditor::drawStarted(juce::Point<int> onScreen) {
  if (!drawArmed)
    return false;

  // One gesture for the whole drawn line, opened on every fader it could
  // reach. Only the faders that move add to the undo step.
  for (auto *param : faderParameters())
    if (param != nullptr)
      param->beginChangeGesture();

  drawingNow = true;
  lastDrawn = onScreen;
  hoverLocked = true;

  applyDrawAt(onScreen);
  return true;
}

void OvertoniumEditor::drawMovedTo(juce::Point<int> onScreen) {
  if (!drawingNow)
    return;

  // Every column between the last point and this one, so a fast drag draws a
  // continuous line.
  const auto from = lastDrawn;
  const auto steps = juce::jmax(1, std::abs(onScreen.x - from.x));

  for (int i = 1; i <= steps; ++i) {
    const auto t = (double)i / (double)steps;

    applyDrawAt({from.x + juce::roundToInt(t * (onScreen.x - from.x)),
                 from.y + juce::roundToInt(t * (onScreen.y - from.y))});
  }

  lastDrawn = onScreen;
}

void OvertoniumEditor::drawEnded() {
  if (!drawingNow)
    return;

  drawingNow = false;
  hoverLocked = false;

  for (auto *param : faderParameters())
    if (param != nullptr)
      param->endChangeGesture();
}

void OvertoniumEditor::selectionStarted(int index0, juce::Point<int> onScreen) {
  if (index0 < 0 || index0 >= kNumHarmonics)
    return;

  // The first channel decides the whole drag: starting on an unselected
  // channel adds, starting on a selected one removes.
  selectingAdds = !selection[(size_t)index0];
  selection[(size_t)index0] = selectingAdds;
  selectingNow = true;
  lastSelected = onScreen;

  // Adding to a selection switches LINK on with the Selected scope, as if
  // chosen from the menu. Removing leaves the tool alone.
  if (selectingAdds && (!topBar.isLinkEnabled() ||
                        topBar.getLinkScope() != LinkScope::Selected)) {
    chooseTool(ovt::ui::PointerTool::Link);
    topBar.setLinkScope(LinkScope::Selected);

    if (topBar.onLinkSettingsChanged)
      topBar.onLinkSettingsChanged();
  }

  selectionChanged(false);
}

void OvertoniumEditor::selectionMovedTo(juce::Point<int> onScreen) {
  if (!selectingNow)
    return;

  // Every column between the last point and this one, as for drawing.
  const auto from = lastSelected;
  const auto steps = juce::jmax(1, std::abs(onScreen.x - from.x));

  for (int i = 1; i <= steps; ++i)
    applySelectionAt({from.x + juce::roundToInt((double)i / (double)steps *
                                                (onScreen.x - from.x)),
                      from.y});

  lastSelected = onScreen;
  selectionChanged(false);
}

void OvertoniumEditor::selectionEnded() {
  if (!selectingNow)
    return;

  selectingNow = false;
  selectionChanged(true);
}

void OvertoniumEditor::applySelectionAt(juce::Point<int> onScreen) {
  // By column alone, at any height.
  for (size_t i = 0; i < strips.size(); ++i) {
    const auto local = strips[i]->getLocalPoint(nullptr, onScreen);

    if (local.x >= 0 && local.x < strips[i]->getWidth())
      selection[i] = selectingAdds;
  }
}

void OvertoniumEditor::clearSelection() {
  selection.fill(false);
  selectionChanged(true);
}

void OvertoniumEditor::selectionChanged(bool save) {
  bool any = false;

  for (size_t i = 0; i < strips.size(); ++i) {
    strips[i]->setSelected(selection[i]);
    any = any || selection[i];
  }

  topBar.setHasSelection(any);

  if (save) {
    juce::StringArray numbers;

    for (int i = 0; i < kNumHarmonics; ++i)
      if (selection[(size_t)i])
        numbers.add(juce::String(i + 1));

    // See OvertoniumProcessor::stateLock.
    const juce::ScopedLock sl(plugin().stateLock());
    plugin().apvts.state.setProperty(kLinkSelection,
                                     numbers.joinIntoString(","), nullptr);
  }

  updateLinkGlow();
}

/// Every fader a drawn line can reach, the noise channel included.
std::vector<juce::RangedAudioParameter *>
OvertoniumEditor::faderParameters() const {
  std::vector<juce::RangedAudioParameter *> out;
  out.reserve(kNumHarmonics + 1);

  for (int i = 0; i < kNumHarmonics; ++i)
    out.push_back(oscParameter(Role::Volume, i));

  out.push_back(
      plugin().apvts.getParameter(params::noiseParamId(params::volumeSuffix)));

  return out;
}

/// Sets whichever fader is under this point, if one is.
void OvertoniumEditor::applyDrawAt(juce::Point<int> onScreen) {
  for (auto &strip : strips) {
    const auto local = strip->getLocalPoint(nullptr, onScreen);

    if (local.x >= 0 && local.x < strip->getWidth()) {
      strip->drawFaderAt(local.y);
      return;
    }
  }

  const auto local = noiseStrip.getLocalPoint(nullptr, onScreen);

  if (local.x >= 0 && local.x < noiseStrip.getWidth())
    noiseStrip.drawFaderAt(local.y);
}

void OvertoniumEditor::pollDrawModifier() {
  // Polled, since a Slider under the pointer swallows modifier changes before
  // they reach the editor.
  const auto held = juce::ModifierKeys::getCurrentModifiers().isShiftDown();

  if (held == shiftHeld)
    return;

  shiftHeld = held;
  refreshDrawArmed();
}

void OvertoniumEditor::refreshDrawArmed() {
  // Held or latched, both arm it and both light the button.
  const auto armed = shiftHeld || drawLatched;

  if (armed == drawArmed)
    return;

  drawArmed = armed;
  syncLinkUi();
}

void OvertoniumEditor::rememberTool() {
  // See OvertoniumProcessor::stateLock.
  const juce::ScopedLock sl(plugin().stateLock());
  auto &tree = plugin().apvts.state;

  tree.setProperty(kLinkOn, topBar.isLinkEnabled(), nullptr);
  tree.setProperty(kDrawLatched, drawLatched, nullptr);
}

void OvertoniumEditor::syncLinkUi() {
  // The button is in the gutter and the settings are on the bar, so the
  // button is told. It shows one tool, with drawing winning while armed, so
  // the pencil shows while the modifier is held.
  gutter.setTool(currentTool(), topBar.getLinkCurve());

  // The preview follows at once, before the pointer moves.
  updateLinkGlow();
  updateLinkCursor();
}

bool OvertoniumEditor::isLinkEnabled() const { return topBar.isLinkEnabled(); }

ovt::ui::PointerTool OvertoniumEditor::currentTool() const {
  if (drawArmed)
    return ovt::ui::PointerTool::Draw;

  return topBar.isLinkEnabled() ? ovt::ui::PointerTool::Link
                                : ovt::ui::PointerTool::Pointer;
}

void OvertoniumEditor::chooseTool(ovt::ui::PointerTool which) {
  // LINK's scope and curve are kept, so going back to it finds them as they
  // were. The modifier can still arm drawing.
  drawLatched = which == ovt::ui::PointerTool::Draw;
  topBar.setLinkEnabled(which == ovt::ui::PointerTool::Link);

  // Saved so the next window opens on this tool.
  rememberTool();

  // refreshDrawArmed is called here, since the modifier itself stayed the same.
  refreshDrawArmed();
  syncLinkUi();
}

void OvertoniumEditor::followMacroTints() {
  const auto readInt = [this](const juce::String &id) {
    return ovt::ui::settings::choiceIndex(plugin().apvts, id);
  };

  // The eight macros read once for all controls. Run on every tick, even when
  // the macros are still, since the result also depends on the knob, and the
  // strips only repaint on a change.
  struct Reach {
    int row = 0;
    int scope = 0;
    std::uint32_t selected = 0;
    ovt::params::MacroCurve curve = ovt::params::MacroCurve::Uniform;
    int anchor = 0;
    juce::Colour colour;
    float amount = 0.0f;
    juce::NormalisableRange<float> range{0.0f, 1.0f};
  };

  std::array<Reach, (size_t)ovt::params::kNumMacros> macros;

  for (int m = 0; m < ovt::params::kNumMacros; ++m) {
    auto &reach = macros[(size_t)m];

    reach.row = readInt(ovt::params::macroRowId(m));

    if (reach.row == 0)
      continue;

    reach.scope = readInt(ovt::params::macroScopeId(m));
    reach.selected = plugin().macroChannels()[(size_t)m].load();
    reach.curve =
        (ovt::params::MacroCurve)readInt(ovt::params::macroCurveId(m));
    reach.colour =
        ovt::params::macroColour(readInt(ovt::params::macroColourId(m)));
    reach.range = ovt::params::macroRowRange(plugin().apvts, reach.row);
    reach.anchor = readInt(ovt::params::macroAnchorId(m)) - 1;

    if (auto *p = dynamic_cast<juce::RangedAudioParameter *>(
            plugin().apvts.getParameter(ovt::params::macroAmountId(m))))
      reach.amount = p->convertFrom0to1(p->getValue());
  }

  // The bar's macro count, the only sign of macros while the panel is shut.
  // Updated on this timer so it follows the macros.
  int made = 0;
  for (const auto &reach : macros)
    made += reach.row != 0 ? 1 : 0;

  topBar.setMacroCount(made);

  for (int i = 0; i < kNumHarmonics; ++i) {
    for (int r = 0; r < kNumRoles; ++r) {
      auto *q = oscParameter((Role)r, i);

      if (q == nullptr)
        continue;

      juce::Colour wearing;
      int number = 0;
      auto result = q->getValue();

      // The lowest-numbered macro reaching this control colours it.
      for (const auto &reach : macros) {
        // None, or a different row. Row 1 is the first real one, so a role is
        // row + 1.
        if (reach.row == 0 || reach.row - 1 != r)
          continue;

        if (!ovt::params::macroReaches(reach.scope, i, reach.selected))
          continue;

        // A macro wearing None drives the control and leaves its colour.
        wearing = reach.colour;
        number = (int)(&reach - macros.data()) + 1;

        // Where the engine will put it, by the snapshot's arithmetic. See
        // Cache::snapshot.
        result = juce::jlimit(
            0.0f, 1.0f,
            q->getValue() + reach.amount * ovt::params::macroWeight(
                                               reach.curve, i, reach.anchor));
        break;
      }

      strips[(size_t)i]->setMacroTint((Role)r, wearing, result, number);
    }
  }

  // The noise channel, which only All channels reaches, and with the full
  // amount, so its knobs show what the engine plays.
  for (int r = 0; r < kNumRoles; ++r) {
    if (noiseStrip.sliderForRole((Role)r) == nullptr)
      continue;

    auto *q =
        plugin().apvts.getParameter(ovt::params::noiseMacroParamId(r + 1));

    if (q == nullptr)
      continue;

    juce::Colour wearing;
    int number = 0;
    auto result = q->getValue();

    for (const auto &reach : macros) {
      if (reach.row == 0 || reach.row - 1 != r ||
          !ovt::params::macroReachesNoise(reach.scope))
        continue;

      wearing = reach.colour;
      number = (int)(&reach - macros.data()) + 1;
      result = juce::jlimit(0.0f, 1.0f, q->getValue() + reach.amount);
      break;
    }

    noiseStrip.setMacroTint((Role)r, wearing, result, number);
  }
}

void OvertoniumEditor::followArmedControl() {
  auto *waiting = plugin().midiLearn.armed();
  const juce::String wanted =
      waiting != nullptr ? waiting->paramID : juce::String();

  if (wanted == armedParameter)
    return;

  // Off the old control first, since a second can be armed while the first
  // waits.
  if (auto *was = ovt::ui::learn::controlFor(*this, armedParameter))
    ovt::ui::learn::markArmed(*was, false);

  armedParameter = wanted;

  if (auto *now = ovt::ui::learn::controlFor(*this, armedParameter))
    ovt::ui::learn::markArmed(*now, true);
}

void OvertoniumEditor::showLearnMenu(const juce::String &parameterId) {
  auto *parameter = dynamic_cast<juce::RangedAudioParameter *>(
      plugin().apvts.getParameter(parameterId));

  if (parameter == nullptr)
    return;

  juce::PopupMenu m;
  m.setLookAndFeel(&getLookAndFeel());

  // A header first, since appendItems opens with a separator.
  m.addSectionHeader(parameter->getName(40));
  ovt::ui::learn::appendItems(m, plugin().midiLearn, parameter);

  // A SafePointer, since a menu with a null target component outlives the
  // window, and closing the window dismisses it with a call to this.
  juce::Component::SafePointer<OvertoniumEditor> self(this);

  m.showMenuAsync(
      placeMenu(juce::PopupMenu::Options().withStandardItemHeight(22)),
      [self, parameter](int result) {
        if (self != nullptr)
          ovt::ui::learn::applyChoice(result, self->plugin().midiLearn,
                                      parameter);
      });
}

void OvertoniumEditor::showMacroPanel(bool show) {
  // The keyboard is in use while the focus mark shows. Then the focus goes
  // into the panel with it, and back to where it came from after.
  auto *marked = focusIndicator.shownFor();
  const bool wasOpen = macroPanel.isVisible();

  if (show)
    macroPanel.refresh();

  macroPanel.setVisible(show);
  macroPanel.toFront(false);

  juce::Component *focusOn = nullptr;

  if (show && !wasOpen) {
    // Empty when the pointer opened it.
    macroOpener = marked;

    if (marked != nullptr) {
      navigator.prepare(macroPanel);
      const auto controls = navigator.controlsIn({&macroPanel, false, false});

      if (!controls.empty())
        focusOn = controls.front();
    }
  } else if (!show && wasOpen) {
    // Only while the keyboard is still in the panel, and to a control still
    // in view, which one on a bar closed since is not.
    bool back = macroOpener != nullptr && macroPanel.isParentOf(marked) &&
                isParentOf(macroOpener);

    for (auto *at = macroOpener.getComponent(); back && at != this;
         at = at->getParentComponent())
      back = at->isVisible();

    if (back)
      focusOn = macroOpener.getComponent();

    macroOpener = nullptr;
  }

  if (focusOn != nullptr) {
    focusOn->grabKeyboardFocus();

    // Also shown directly, since a window off screen cannot take the focus.
    focusIndicator.showFor(*focusOn);
  }

  // A question still waiting stays in front of it.
  if (notice.isShowing())
    notice.toFront(false);
}

void OvertoniumEditor::showMacroMenu(int macro) {
  using ovt::ui::PlayingBar;

  auto *amount = dynamic_cast<juce::RangedAudioParameter *>(
      plugin().apvts.getParameter(ovt::params::macroAmountId(macro)));
  auto *row = dynamic_cast<juce::RangedAudioParameter *>(
      plugin().apvts.getParameter(ovt::params::macroRowId(macro)));

  if (amount == nullptr || row == nullptr)
    return;

  const bool made = ovt::ui::settings::choiceIndex(
                        plugin().apvts, ovt::params::macroRowId(macro)) != 0;

  auto m = PlayingBar::macroMenu(macro, made, plugin().midiLearn, amount);
  m.setLookAndFeel(&getLookAndFeel());

  juce::Component::SafePointer<OvertoniumEditor> self(this);

  m.showMenuAsync(
      placeMenu(juce::PopupMenu::Options().withStandardItemHeight(22)),
      [self, macro, amount](int result) {
        if (self == nullptr)
          return;

        if (result == PlayingBar::kAssignMacro) {
          self->macroPanel.make(macro);
          self->showMacroPanel(true);
          self->playingBar.refresh();
        } else if (result == PlayingBar::kEditMacro) {
          self->showMacroPanel(true);
        } else {
          ovt::ui::learn::applyChoice(result, self->plugin().midiLearn, amount);
        }
      });
}

void OvertoniumEditor::showLinkMenu(const juce::String &parameterId) {
  auto *anchor = navigator.menuOpener();

  // From the keyboard, a control in a channel also offers the channel's copy
  // and paste, which the pointer finds on the channel's number.
  if (anchor != nullptr)
    if (auto *strip =
            anchor->findParentComponentOfClass<ovt::ui::ChannelStrip>()) {
      auto offer = channelOffer(strip->channelIndex());
      topBar.showLinkMenu(anchor, parameterId, &plugin().midiLearn,
                          currentTool(), &offer);
      return;
    }

  topBar.showLinkMenu(anchor, parameterId, &plugin().midiLearn, currentTool());
}

juce::PopupMenu::Options
OvertoniumEditor::placeMenu(juce::PopupMenu::Options options) const {
  if (auto *anchor = navigator.menuOpener())
    return options.withTargetComponent(anchor);

  const auto p = juce::Desktop::getInstance()
                     .getMainMouseSource()
                     .getScreenPosition()
                     .roundToInt();

  return options.withTargetScreenArea({p.x, p.y, 1, 1});
}

void OvertoniumEditor::showChannelMenu(int channel) {
  auto offer = channelOffer(channel);
  topBar.showLinkMenu(navigator.menuOpener(), {}, &plugin().midiLearn,
                      currentTool(), &offer);
}

ovt::ui::channelmenu::Offer OvertoniumEditor::channelOffer(int channel) {
  ui::channelmenu::Offer offer;
  offer.channel = channel;
  offer.canPaste =
      channelcopy::fromText(juce::SystemClipboard::getTextFromClipboard())
          .has_value();
  offer.hasSelection =
      std::find(selection.begin(), selection.end(), true) != selection.end();

  // A SafePointer, since the menu can outlive the window.
  juce::Component::SafePointer<OvertoniumEditor> self(this);

  offer.choose = [self, channel](int choice) {
    if (self != nullptr)
      self->chooseChannelItem(channel, choice);
  };

  return offer;
}

void OvertoniumEditor::chooseChannelItem(int channel, int choice) {
  auto &apvts = plugin().apvts;

  if (choice == ui::channelmenu::kCopy) {
    juce::SystemClipboard::copyTextToClipboard(
        channelcopy::toText(channelcopy::read(apvts, channel)));
    return;
  }

  // Read again here, since the clipboard may have changed while the menu was
  // open.
  const auto copied =
      channelcopy::fromText(juce::SystemClipboard::getTextFromClipboard());

  if (copied.has_value())
    pasteChannel(*copied, channel, choice == ui::channelmenu::kPasteSelected);
}

void OvertoniumEditor::pasteChannel(const channelcopy::Settings &copied,
                                    int channel, bool toSelection) {
  auto &apvts = plugin().apvts;
  std::vector<params::Move> moves;

  for (int i = 0; i < kNumHarmonics; ++i) {
    if (toSelection ? !selection[(size_t)i] : i != channel)
      continue;

    for (const auto &move : channelcopy::movesFor(apvts, copied, i))
      moves.push_back(move);
  }

  if (moves.empty())
    return;

  const auto name = toSelection
                        ? juce::String("Paste to selected channels")
                        : "Paste to channel " + juce::String(channel + 1);

  plugin().recordEdit(name, [&moves] { params::moveAsOneStep(moves); });
}

void OvertoniumEditor::updateLinkCursor() {
  // Set on the holder, since the strips and knobs take their parent's
  // pointer. A pencil while drawing is armed, the LINK cursor while LINK is
  // on. The noise channel is outside the holder, as LINK stops at the partials.
  stripsHolder.setMouseCursor(drawArmed ? drawCursor()
                              : topBar.isLinkEnabled()
                                  ? linkCursor(topBar.getLinkCurve())
                                  : juce::MouseCursor());

  // The pointer may be still over a strip, so it is updated now.
  stripsHolder.updateMouseCursor();
}

void OvertoniumEditor::gatherLinkWeights(
    int sourceIndex, LinkScope scope, LinkCurve curve,
    std::array<float, kNumHarmonics> &out) const {
  const auto sourceClass = harmonic(sourceIndex).pitchClass;

  for (int i = 0; i < kNumHarmonics; ++i) {
    bool selected = true;

    switch (scope) {
    case LinkScope::SameInterval:
      selected = harmonic(i).pitchClass == sourceClass;
      break;
    case LinkScope::Odd:
      selected = ((i + 1) % 2) == 1;
      break;
    case LinkScope::Even:
      selected = ((i + 1) % 2) == 0;
      break;
    case LinkScope::Selected:
      selected = selection[(size_t)i];
      break;
    case LinkScope::All:
    case LinkScope::NumScopes:
    default:
      break;
    }

    // The strip under the mouse is always part of its own drag.
    selected = selected || i == sourceIndex;

    out[(size_t)i] =
        selected ? juce::jmax(0.001f, linkCurveWeight(curve, i, sourceIndex))
                 : 0.0f;
  }
}

void OvertoniumEditor::linkDragStarted(Role role, int sourceIndex) {
  hoverLocked = true;

  // LINK's state is latched at drag start, so every gesture a drag opens is
  // closed, even when LINK is toggled mid-drag.
  if (!isLinkEnabled())
    return;

  auto &gesture = linkGesture;
  gesture.active = true;
  gesture.role = role;
  gesture.curve = topBar.getLinkCurve();
  gesture.source = sourceIndex;

  gatherLinkWeights(sourceIndex, topBar.getLinkScope(), gesture.curve,
                    gesture.weight);

  for (int i = 0; i < kNumHarmonics; ++i) {
    auto *param = oscParameter(role, i);
    gesture.baseline[(size_t)i] = param != nullptr ? param->getValue() : 0.0f;
    gesture.jitter[(size_t)i] = spreadRandom.bipolar();

    if (gesture.includes(i) && i != sourceIndex && param != nullptr)
      param->beginChangeGesture();
  }

  updateLinkGlow();
}

void OvertoniumEditor::linkValueChanged(Role role, int sourceIndex,
                                        float plainValue) {
  auto &gesture = linkGesture;

  if (!gesture.active || gesture.role != role ||
      gesture.source != sourceIndex || propagatingLink)
    return;

  auto *source = oscParameter(role, sourceIndex);
  if (source == nullptr)
    return;

  const juce::ScopedValueSetter<bool> guard(propagatingLink, true);

  // The faders are shared out in decibels, since their travel is shaped for the
  // hand. See linkIsDecibels.
  if (linkIsDecibels(role, gesture.curve)) {
    const auto decibelsAt = [](const juce::RangedAudioParameter *p,
                               float normalised) {
      return params::levelDecibels(p->convertFrom0to1(normalised));
    };

    const auto now = params::levelDecibels(plainValue);
    const auto delta =
        now - decibelsAt(source, gesture.baseline[(size_t)sourceIndex]);

    for (int i = 0; i < kNumHarmonics; ++i) {
      if (i == sourceIndex || !gesture.includes(i))
        continue;

      auto *param = oscParameter(role, i);
      if (param == nullptr)
        continue;

      const auto landed = linkedValue(
          gesture.curve, decibelsAt(param, gesture.baseline[(size_t)i]), delta,
          gesture.weight[(size_t)i], gesture.jitter[(size_t)i], now,
          params::kQuietestLevelDb, 0.0f);

      param->setValueNotifyingHost(param->convertTo0to1(
          juce::Decibels::decibelsToGain(landed, params::kQuietestLevelDb)));
    }

    return;
  }

  // How far the dragged knob has travelled, in normalised units.
  const auto delta =
      source->convertTo0to1(plainValue) - gesture.baseline[(size_t)sourceIndex];

  // The dragged strip's live value, which Gather collapses everything onto.
  const auto target =
      juce::jlimit(0.0f, 1.0f, gesture.baseline[(size_t)sourceIndex] + delta);

  for (int i = 0; i < kNumHarmonics; ++i) {
    if (i == sourceIndex || !gesture.includes(i))
      continue;

    if (auto *param = oscParameter(role, i))
      param->setValueNotifyingHost(linkedValue(
          gesture.curve, gesture.baseline[(size_t)i], delta,
          gesture.weight[(size_t)i], gesture.jitter[(size_t)i], target));
  }
}

void OvertoniumEditor::linkDragEnded(Role role, int sourceIndex) {
  hoverLocked = false;

  if (!linkGesture.active)
    return;

  linkGesture.active = false;

  for (int i = 0; i < kNumHarmonics; ++i)
    if (i != sourceIndex && linkGesture.includes(i))
      if (auto *param = oscParameter(role, i))
        param->endChangeGesture();

  // Back to a preview: the pointer is still on the knob that was just let go.
  updateLinkGlow();
}

// ---- hover ------------------------------------------------------------------

void OvertoniumEditor::hoverChanged(int stripIndex, Row row) {
  if (hoverLocked || (stripIndex == hoverStrip && row == hoverRow))
    return;

  const bool rowMoved = row != hoverRow;

  hoverStrip = stripIndex;
  hoverRow = row;

  if (rowMoved) {
    for (auto &strip : strips)
      strip->setHighlightedRow(row);

    noiseStrip.setHighlightedRow(row);
    gutter.setHighlightedRow(row);
  }

  updateLinkGlow();
}

void OvertoniumEditor::updateLinkGlow() {
  // Armed, the faders alone light, through the same glow as
  // LINK's preview.
  if (drawArmed) {
    for (auto &strip : strips)
      strip->setLinkGlow(Role::Volume, 1.0f, true);

    // Every channel number lights too, since drawing reaches every channel.
    for (auto &strip : strips)
      strip->setLinkReach(1.0f);

    noiseStrip.setDrawGlow(true);
    return;
  }

  noiseStrip.setDrawGlow(false);

  auto role = Role::Tune;
  std::array<float, kNumHarmonics> weight{};

  if (linkGesture.active) {
    role = linkGesture.role;
    weight = linkGesture.weight;
  } else if (isLinkEnabled() && !drawArmed && hoverStrip >= 0 &&
             roleForRow(hoverRow, role)) {
    // Before a grab, preview what the knob under the pointer would take with
    // it.
    gatherLinkWeights(hoverStrip, topBar.getLinkScope(), topBar.getLinkCurve(),
                      weight);
  }

  auto strongest = 0.0f;
  for (auto w : weight)
    strongest = juce::jmax(strongest, w);

  for (int i = 0; i < kNumHarmonics; ++i) {
    const auto w = weight[(size_t)i];

    // Relative to the strip that moves most, so a curve shows its slope. The
    // floor keeps a barely moving strip visibly in the drag.
    const auto glow =
        w > 0.0f && strongest > 0.0f ? 0.4f + 0.6f * (w / strongest) : 0.0f;

    strips[(size_t)i]->setLinkGlow(role, glow);

    // The channel number takes the same reading on every scope, All included,
    // so anything armed always lights the mixer.
    strips[(size_t)i]->setLinkReach(glow);
  }
}

// ---- polling ----------------------------------------------------------------

void OvertoniumEditor::stepHistory(bool redo) {
  auto &undo = plugin().undo();

  if (redo)
    undo.redo();
  else
    undo.undo();
}

bool OvertoniumEditor::keyPressed(const juce::KeyPress &key) {
  const auto mods = key.getModifiers();

  if (mods.isCommandDown() && key.getKeyCode() == 'Z') {
    stepHistory(mods.isShiftDown());
    return true;
  }

  // Shortcuts are left alone, so only keys pressed without them play.
  if (!computerKeysOn || mods.isCommandDown() || mods.isCtrlDown() ||
      mods.isAltDown())
    return false;

  // JUCE gives a letter in either case depending on the platform.
  auto code = key.getKeyCode();
  if (code >= 'a' && code <= 'z')
    code += 'A' - 'a';

  const auto taken = computerKeys.press(code, [this](int note, int velocity) {
    sendKeyboardNote(note, velocity);
  });

  if (taken)
    showComputerKeys();

  return taken;
}

bool OvertoniumEditor::keyStateChanged(bool isKeyDown) {
  if (!computerKeysOn || isKeyDown || !computerKeys.anyHeld())
    return false;

  computerKeys.releaseLifted(
      [](int code) { return juce::KeyPress::isKeyCurrentlyDown(code); },
      [this](int note, int velocity) { sendKeyboardNote(note, velocity); });
  return false;
}

void OvertoniumEditor::setComputerKeysEnabled(bool on) {
  if (!on)
    computerKeys.releaseAll(
        [this](int note, int velocity) { sendKeyboardNote(note, velocity); });

  computerKeysOn = on;
}

void OvertoniumEditor::sendKeyboardNote(int note, int velocity) {
  plugin().queueKeyboardNote(note, velocity);
}

void OvertoniumEditor::showComputerKeys() {
  keyboardBar.showComputerKeys(computerKeys.lowestNote(),
                               ovt::ComputerKeys::kKeyCount,
                               computerKeys.velocity());
}

void OvertoniumEditor::showKeyboardActivity() {
  if (!keyboardBar.isVisible())
    return;

  std::array<juce::uint8, 128> held{};
  for (int note = 0; note < 128; ++note)
    held[(size_t)note] = (juce::uint8)plugin().keyVelocity(note);

  keyboardBar.showPlaying(held, plugin().getBendPosition(),
                          plugin().getWheelPosition(),
                          plugin().getPressurePosition());
}

void OvertoniumEditor::followComputerKeys() {
  if (!computerKeys.anyHeld())
    return;

  const auto send = [this](int note, int velocity) {
    sendKeyboardNote(note, velocity);
  };

  if (!hasKeyboardFocus(true)) {
    computerKeys.releaseAll(send);
    return;
  }

  computerKeys.releaseLifted(
      [](int code) { return juce::KeyPress::isKeyCurrentlyDown(code); }, send);
}

void OvertoniumEditor::takeKeyboardBack() {
  if (!isShowing() || hasKeyboardFocus(true) ||
      isCurrentlyBlockedByAnotherModalComponent())
    return;

  grabKeyboardFocus();
}

juce::Component &
OvertoniumEditor::keyboardAfterClickOn(juce::Component *clicked) {
  for (auto *at = clicked; at != nullptr && at != this;
       at = at->getParentComponent())
    if (ovt::ui::FocusNavigator::isControl(*at) && at->getWantsKeyboardFocus())
      return navigator.isCovered != nullptr && navigator.isCovered(*at)
                 ? static_cast<juce::Component &>(*this)
                 : *at;

  return *this;
}

void OvertoniumEditor::followClick(juce::Component *clicked) {
  if (!isShowing() || isCurrentlyBlockedByAnotherModalComponent())
    return;

  auto &target = keyboardAfterClickOn(clicked);

  if (!target.hasKeyboardFocus(false))
    target.grabKeyboardFocus();
}

void OvertoniumEditor::syncSharedModulators() {
  // Read back from the cached atomics every tick, since a preset or a menu can
  // change these. The gutter acts only on calls that change something.
  const auto &cache = plugin().parameters();

  const auto on = [](const std::atomic<float> *p) {
    return p != nullptr && p->load() > 0.5f;
  };

  gutter.setSharedModulators(on(cache.pmInPhase), on(cache.amInPhase));
  gutter.setGlideSwitches(on(cache.glideTrigger), on(cache.glideMode));
  gutter.setSyncGlide(on(cache.syncGlide));
  gutter.setTempoSwitches(on(cache.pmTempo), on(cache.amTempo));
  gutter.setVelocityCurve(on(cache.velocityCurve));
}

void OvertoniumEditor::timerCallback() {
  ++tick;

  followComputerKeys();

  // While the keys play, which is in the standalone only, a click on the
  // window's title bar or edge gives the window the keyboard, and the keys
  // then reach the window and never the editor inside it. In a host the
  // keyboard is the host's until a click in the editor.
  if (computerKeysOn)
    if (auto *peer = getPeer(); peer != nullptr && peer->isFocused())
      takeKeyboardBack();

  pollDrawModifier();
  followArmedControl();
  followMacroTints();

  // A knob or a lamp repaints only itself, and on the lit panel its glow
  // reaches past it.
  dm::ui::repaintChangedLight(*this);

  // Frames and the area the dirty rectangles enclose both cost the window
  // manager, so the mixer is invalidated as a few merged rectangles, and the
  // meters are read every other tick, 15 times a second.
  if ((tick % 2) != 0)
    return;

  dirtyRegions.clearQuick();

  const auto add = [this](juce::Component &from, juce::Rectangle<int> band) {
    if (!band.isEmpty())
      dirtyRegions.add(content.getLocalArea(&from, band));
  };

  for (int i = 0; i < kNumHarmonics; ++i) {
    auto &strip = *strips[(size_t)i];
    add(strip, strip.setMeterLevel(plugin().getPartialLevel(i)));

    // Kept apart from the meter bands, which merge differently. See
    // mergeIntoRows.
    strip.setActivity(
        plugin().getPartialEnvelope(i), plugin().getPartialTremolo(i),
        plugin().getPartialPitch(i), plugin().getPartialVelocity(i),
        plugin().getPartialKeyboard(i), plugin().getPartialPressure(i),
        stripLamps);

    for (const auto &band : stripLamps)
      lampRegions.add(content.getLocalArea(&strip, band));

    stripLamps.clearQuick();
  }

  add(noiseStrip, noiseStrip.setMeterLevel(plugin().getNoiseLevel()));

  noiseStrip.setActivity(
      plugin().getNoiseEnvelope(), plugin().getNoiseTremolo(),
      plugin().getNoiseVelocity(), plugin().getNoiseKeyboard(),
      plugin().getNoisePressure(), stripLamps);

  for (const auto &band : stripLamps)
    lampRegions.add(content.getLocalArea(&noiseStrip, band));

  stripLamps.clearQuick();

  coalesceRegions(dirtyRegions, kMaxDirtyRegions);
  mergeIntoRows(lampRegions);

  for (const auto &region : dirtyRegions)
    content.repaint(region);

  for (const auto &region : lampRegions)
    content.repaint(region);

  lampRegions.clearQuick();

  // Its own region, at the other end of the window from the mixer.
  topBar.setOutputLevels(plugin().getOutputLevelLeft(),
                         plugin().getOutputLevelRight());

  showKeyboardActivity();

  // How the instrument is being played, at the full rate.
  playingBar.showActivity(
      {plugin().getActiveVoiceCount(), plugin().isSustainDown(),
       plugin().isSostenutoDown(), plugin().getSustainDepth(),
       plugin().getBendPosition(), plugin().getWheelPosition(),
       plugin().getPressurePosition()});

  // What Adaptive did to the held chord, at the full rate, and read even
  // while the bar is closed so it opens on the current chord.
  {
    ovt::AdaptiveSnapshot chord;
    if (plugin().readAdaptiveSnapshot(chord))
      tuningBar.showChord(chord);
  }

  // The rest is housekeeping, at a fraction of the rate.
  if ((tick % 8) != 0)
    return;

  // Through the cached atomics, since the parameter map needs a string
  // lookup.
  const auto &cache = plugin().parameters();

  const auto on = [](const std::atomic<float> *p) {
    return p != nullptr && p->load() > 0.5f;
  };

  topBar.updatePanelReadouts(plugin().getSampleRate());

  // Only while open. A closed bar is read again as it opens.
  for (auto *bar : {static_cast<ovt::ui::OptionBar *>(&playingBar),
                    static_cast<ovt::ui::OptionBar *>(&tuningBar)})
    if (bar->isVisible())
      bar->refresh();

  syncSharedModulators();

  // A MIDI program change can load a preset silently, so the button is compared
  // with what is loaded and set only on a difference.
  if (const auto loaded = plugin().presetName();
      loaded != topBar.getPresetName())
    topBar.setPresetName(loaded);

  // Dim whatever a solo elsewhere is silencing. Solo spans the noise channel
  // too.
  bool anySolo = on(cache.noise.solo);

  for (int i = 0; i < kNumHarmonics && !anySolo; ++i)
    anySolo = on(cache.osc[(size_t)i].solo);

  ovt::params::Cache::ChannelFlags heard{};

  for (int i = 0; i < kNumHarmonics; ++i) {
    const auto &osc = cache.osc[(size_t)i];
    heard[(size_t)i] = on(osc.mute) ? false : (anySolo ? on(osc.solo) : true);
  }

  heard[kNoiseSource] =
      on(cache.noise.mute) ? false : (!anySolo || on(cache.noise.solo));

  // A silenced channel that still modulates one that is heard keeps its
  // lights, since its settings still change the sound.
  modulation = cache.modulationSources();
  const auto feeding = ovt::params::Cache::feedingHeard(modulation, heard);

  for (int i = 0; i < kNumHarmonics; ++i)
    strips[(size_t)i]->setSilencedByOthers(!heard[(size_t)i],
                                           feeding[(size_t)i]);

  noiseStrip.setSilencedByOthers(!heard[kNoiseSource], feeding[kNoiseSource]);

  updateModulationMarks();
}

void OvertoniumEditor::columnHoverChanged() { updateModulationMarks(); }

void OvertoniumEditor::updateModulationMarks() {
  auto column = [this](int at) -> ovt::ui::StripColumn & {
    if (at == kNoiseSource)
      return noiseStrip;
    return *strips[(size_t)at];
  };

  int pointed = -1;
  for (int at = 0; at <= kNoiseSource && pointed < 0; ++at)
    if (column(at).isHovered())
      pointed = at;

  ovt::params::Cache::ChannelFlags modulates{}, linked{};

  for (int at = 0; at <= kNoiseSource; ++at) {
    for (const int source : modulation[(size_t)at]) {
      if (source < 0)
        continue;

      modulates[(size_t)source] = true;

      // Either way: the one under the pointer and what it takes from, or what
      // takes from it.
      if (at == pointed)
        linked[(size_t)source] = true;
      if (source == pointed)
        linked[(size_t)at] = true;
    }
  }

  // The loops, and the one the channel under the pointer is in.
  const auto loops = ovt::params::Cache::loopsOf(modulation);
  const int pointedLoop = pointed >= 0 ? loops[(size_t)pointed] : -1;

  for (int at = 0; at <= kNoiseSource; ++at) {
    const int loop = loops[(size_t)at];
    column(at).setModulationMarks(modulates[(size_t)at], linked[(size_t)at],
                                  loop >= 0 && loop == pointedLoop);
  }
}

// =============================================================================

juce::AudioProcessorEditor *OvertoniumProcessor::createEditor() {
  return new OvertoniumEditor(*this);
}
