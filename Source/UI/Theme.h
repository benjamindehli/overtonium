#pragma once

#include <array>
#include <functional>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "../dsp/Character.h"
#include "../dsp/Harmonics.h"
#include "../dsp/Params.h"
#include "dm/dsp/OutputStage.h"

#include <dm_gui/dm_gui.h>

namespace ovt::ui {

// The look and controls Overtonium shares with the other Dehli Musikk plugins,
// from the dm_gui module in dehli-musikk-plugin-core, under the names the rest
// of the editor uses.
namespace colours = dm::ui::colours;
using dm::ui::ActivityLamp;
using dm::ui::averageColour;
using dm::ui::backdropFromParent;
using dm::ui::channelBackgroundAt;
using dm::ui::FocusIndicator;
using dm::ui::GlowButton;
using dm::ui::GrainTile;
using dm::ui::grainTile;
using dm::ui::grainTileBuildCount;
using dm::ui::isPanelLit;
using dm::ui::kMeterGlowSpread;
using dm::ui::kMeterRecessCorner;
using dm::ui::LabelledKnob;
using dm::ui::LevelMeter;
using dm::ui::logoMakersMark;
using dm::ui::LookKey;
using dm::ui::machineColour;
using dm::ui::makeFont;
using dm::ui::meterLamp;
using dm::ui::meterSegments;
using dm::ui::meterTrack;
using dm::ui::paintBackdropFromParent;
using dm::ui::PaintCache;
using dm::ui::paintChannelBackground;
using dm::ui::paintColumnHighlight;
using dm::ui::paintControlLight;
using dm::ui::paintDisplayGround;
using dm::ui::paintGrain;
using dm::ui::paintGroupPocket;
using dm::ui::paintGroupPocketFill;
using dm::ui::paintGroupPocketShade;
using dm::ui::paintPanelLight;
using dm::ui::paintPanelTexture;
using dm::ui::paintRecess;
using dm::ui::paintRowHighlight;
using dm::ui::ScreenSwitch;
using dm::ui::SegmentDisplay;
using dm::ui::StereoOutputMeter;
using dm::ui::strokeGlowing;
using LinkableSlider = dm::ui::Slider;
using OvertoniumLookAndFeel = dm::ui::LookAndFeel;

/// The grey captions beside and under the knobs: the row names down the left
/// and the noise channel's own knob names. Lighter than colours::textDim so
/// they read easily against the dark channels.
inline const juce::Colour captionText{0xff9aa2aa};

/// What a lamp cap lights in when it has no colour of its own: a warm amber,
/// like a light bulb behind the plastic. The screens and their digits light in
/// colours::accent, so a switch and a reading look different.
inline const juce::Colour lampLit{0xffffc46e};

/// The noise channel's colour: a warm white, like an incandescent bulb, outside
/// the interval palette since noise stands apart from the harmonic series. Kept
/// pale enough to stand apart from the partials' oranges and yellows.
inline const juce::Colour noiseColour{0xffc2b8a6};

/// Colour for an interval class, so the eye can group octaves, fifths and
/// thirds across 32 strips. The twelve classes run in chromatic order along a
/// band from blue through magenta and red to yellow.
juce::Colour intervalColour(int pitchClass);

/// One colour from that same band, from zero at the blue end to one at the
/// yellow end.
juce::Colour bandColour(float t);

/// The colour each oscillator character lights in. Pure stays dark.
juce::Colour characterColour(Character);

/// The colour each machine of the resonator, the echo and the reverb lights
/// in, spread as far apart in hue as each set allows. The output stage's come
/// from the library, as machineColour, since its plugins show them too.
juce::Colour resonatorColour(ResonatorMode);
juce::Colour echoColour(EchoType);
juce::Colour reverbColour(ReverbType);

enum class PointerTool : int;

/// The icons the bar and the gutter wear, drawn in code so they take the colour
/// they are given and stay sharp at any zoom.
void drawGearIcon(juce::Graphics &, juce::Rectangle<float>, juce::Colour);
void drawMacroIcon(juce::Graphics &, juce::Rectangle<float>, juce::Colour);
/// A few keys of a keyboard and a tuning fork, for the two buttons that open
/// the Playing and Tuning bars.
void drawKeyboardIcon(juce::Graphics &, juce::Rectangle<float>, juce::Colour);
void drawTuningForkIcon(juce::Graphics &, juce::Rectangle<float>, juce::Colour);
/// Three strokes merging into one: several notes hearing one modulator. For
/// the gutter switch that shares a modulator between all notes.
void drawSharedIcon(juce::Graphics &, juce::Rectangle<float>, juce::Colour);

/// A crotchet: a filled head with its stem up on the right. For a control
/// that follows the host's tempo. Scales with the area.
void drawNoteIcon(juce::Graphics &, juce::Rectangle<float>, juce::Colour);
/// The noise channel's mark, a jagged trace across `area`, where a numbered
/// channel has its number. The same fixed sequence wherever it is drawn.
void drawNoiseTrace(juce::Graphics &, juce::Rectangle<float> area, juce::Colour,
                    float stroke);

/// The arrow, alone for the plain pointer and with a mark beside it for the
/// other two. Drawn here, since the cursor images have differing offsets from
/// their hotspots.
void drawToolIcon(juce::Graphics &, juce::Rectangle<float>, juce::Colour,
                  PointerTool);

/// Vertical slots in a channel strip. The gutter on the left lays out the same
/// list so the row labels always line up with the controls.
enum class Row {
  Header = 0,
  TuneKnob,
  TuneText,
  PitchModHeading,
  PmShape,
  PmRate,
  PmDepth,
  Drift,
  Glide,
  Sync,
  EnvHeading,
  Strike,
  Delay,
  Attack,
  Decay,
  Sustain,
  KeyOffHeading,
  Swell,
  OffLevel,
  Release,
  AmpModHeading,
  AmShape,
  AmRate,
  AmDepth,
  OutputHeading,
  Velocity,
  Keyboard,
  Aftertouch,
  Pan,
  MuteSolo,
  Fader,
  FaderText,
  NumRows
};

inline constexpr int kNumRows = (int)Row::NumRows;
inline constexpr int kStripWidth = 38;
inline constexpr int kGutterWidth = 78;

/// The scrollbar beyond the noise channel, whose width the window reserves
/// whether it is showing or hidden. The window's opening width is built from
/// it.
inline constexpr int kScrollBarThickness = 10;

/// The inset every column lays its rows inside. The gutter and every strip
/// must agree on it to the pixel so the captions line up. The vertical figure
/// is also the mixer's top and bottom margin.
inline constexpr int kStripPadX = 2;
inline constexpr int kStripPadY = 9;

/// Stands for "no row", which is what a hover over a heading or a gap reports.
inline constexpr Row kNoRow = Row::NumRows;

using RowBounds = std::array<juce::Rectangle<int>, kNumRows>;

/// The groups of rows that can be folded away to get the mixer's height down.
///
/// Each is named by its heading row, which stays shown when folded so it can
/// be clicked to unfold. The tuning rows and the fader rows always show.
enum class Section {
  PitchMod = 0,
  Envelope,
  KeyOff,
  AmpMod,
  Output,
  NumSections
};

inline constexpr int kNumSections = (int)Section::NumSections;

/// Which sections are folded, one bit each. One mask for the whole mixer, so
/// every strip keeps in line with the gutter captions.
using SectionMask = unsigned int;

inline constexpr SectionMask sectionBit(Section s) {
  return (SectionMask)1 << (int)s;
}

inline constexpr bool isCollapsed(SectionMask mask, Section s) {
  return (mask & sectionBit(s)) != 0;
}

/// Whether this row is one of the five that name a section.
bool isHeadingRow(Row);

/// The heading row that names a section, and the reverse.
Row sectionHeading(Section);

/// The section a row is folded away with, or NumSections for a row that always
/// shows. A heading belongs to its own section but stays shown when it folds.
Section sectionOf(Row);

/// Whether this row is hidden under the given mask.
bool rowIsCollapsed(Row, SectionMask);

/// How tall a row stands when it is shown. For a control placed off the rows
/// that still wants to be the size the rows make everything else.
int rowHeight(Row);

/// The section whose heading row is under this point, or NumSections.
Section headingSectionAt(const RowBounds &, juce::Point<int>);

/// How a column's height divides when the parameters can scroll: the channel
/// header pinned at the top, and everything below it scrolling as one list.
struct Bands {
  juce::Rectangle<int> header; ///< Row::Header, pinned
  juce::Rectangle<int> middle; ///< the opening the rest is seen through

  /// What the rows need, with the fader at whatever height it has here.
  int contentHeight = 0;

  /// How far the middle can be scrolled, which is zero when it all fits.
  int maxScroll = 0;

  /// The fader's height, which is its ideal until everything fits, and from
  /// then on takes the slack.
  int faderHeight = 0;
};

/// Divides a column into its two bands.
///
/// At or above the preferred height every row is shown and the fader takes the
/// slack. Below it the fader keeps its ideal height and the rows scroll.
Bands layoutBands(juce::Rectangle<int> area, SectionMask collapsed = 0);

/// The bounds of every row in a column, scrolled by `scroll` pixels.
RowBounds layoutRows(juce::Rectangle<int> area, SectionMask collapsed = 0,
                     int scroll = 0);

/// The row a point in a strip belongs to, or kNoRow for the header and the
/// section rules. The two readouts answer with the control above them.
Row controlRowAt(const RowBounds &, juce::Point<int>);

/// Whether a row takes the pointer highlight. All rows do except the faders and
/// the mute and solo buttons, and the fader still reports its hover to LINK.
bool rowShowsHighlight(Row);

/// Repaints the band a row highlights, if it highlights one at all.
void repaintRowHighlight(juce::Component &, const RowBounds &, Row);

/// Merges rectangles that share a top and a bottom edge into one band each.
///
/// For the lamps, which sit at the same heights on every strip. Merging them
/// by row repaints far fewer pixels than coalesceRegions would.
void mergeIntoRows(juce::Array<juce::Rectangle<int>> &regions);

/// Reduces a set of dirty rectangles to at most `limit` of them, merging the
/// pairs that add the least area. The result covers every rectangle that went
/// in.
///
/// A few rectangles, because the window manager repaints the bounding box of
/// many, and one merged rectangle is nearly the whole mixer.
void coalesceRegions(juce::Array<juce::Rectangle<int>> &regions, int limit);

/// The height the folded rows give up, which goes to the fader.
int collapsedRowsHeight(SectionMask collapsed);

/// Total height a strip needs before the fader starts being squeezed,
/// padding included.
int preferredStripHeight(SectionMask collapsed = 0);

/// Height below which the fader would be unusably short.
int minimumStripHeight(SectionMask collapsed = 0);

/// Left-gutter caption for a row, or nullptr for an uncaptioned row.
const char *rowLabel(Row r);

/// What the tooltip on a row's caption says, or empty for an uncaptioned row.
/// Written from the manual's own description of each row.
juce::String rowHelp(Row r);

/// The per-strip controls that the LINK switch ganged across all 32 channels.
enum class Role {
  Tune = 0,
  Glide,
  PmRate,
  PmDepth,
  Drift,
  Strike,
  Delay,
  Attack,
  Decay,
  Sustain,
  Swell,
  OffLevel,
  Release,
  AmRate,
  AmDepth,
  Velocity,
  Aftertouch,
  Pan,
  Volume,
  /// After the rest, since a role is also a macro's row and a macro stores
  /// its row by place. See params::kMacroRows.
  Keyboard,
  NumRoles
};

inline constexpr int kNumRoles = (int)Role::NumRoles;

/// Maps a role onto the matching parameter-ID suffix from ovt::params.
const char *roleSuffix(Role r);

/// How far a wheel movement scrolls the parameters, in pixels, by the same
/// arithmetic a Viewport uses, so the parameters and the mixer move by the
/// same amount.
int wheelPixels(const juce::MouseWheelDetails &);

/// What a control is called for a screen reader. Every name here is distinct,
/// where rowLabel can repeat itself.
const char *roleLabel(Role r);

/// The role a parameter suffix belongs to, or NumRoles if none does. Lets the
/// noise channel take its spoken names from the same table.
Role roleForSuffix(const char *suffix);

/// The role a row carries, if it carries one at all.
///
/// @returns false for the mute and solo row, whose buttons sit outside what
/// LINK gangs, and for every empty row.
bool roleForRow(Row, Role &out);

/// Which channels a LINK drag reaches.
enum class LinkScope {
  All = 0,
  SameInterval, ///< only strips sharing the dragged one's interval class
  Odd,          ///< odd harmonic numbers, the hollow half of the series
  Even,
  Selected, ///< the channels picked by their numbers, whichever they are
  NumScopes
};

/// How a LINK drag is distributed across the strips it reaches.
enum class LinkCurve {
  Uniform = 0, ///< every strip moves by the same amount
  Taper,       ///< strips move less the further they sit from the one grabbed
  Spread,      ///< pushing up scatters them, pulling down gathers them
  NumCurves
};

const char *linkScopeName(LinkScope);
const char *linkCurveName(LinkCurve);

/// The curve as a saved state writes it. A name, so saved states survive
/// changes to the list.
const char *linkCurveId(LinkCurve);

/// Reads the curve back from a saved state.
///
/// @param id      what the current property held, empty if it is absent
/// @param legacy  what the older integer property held, negative if absent.
///                Its order was Uniform, Tilt up, Tilt down, Spread, and both
///                tilts read as Taper.
LinkCurve linkCurveFromState(const juce::String &id, int legacy);

/// What a drag in the mixer does.
enum class PointerTool : int { Pointer = 0, Link, Draw, NumTools };

const char *pointerToolName(PointerTool);

/// The cursor that tool gives.
juce::Image pointerToolImage(PointerTool, LinkCurve, float scale);

/// Everything the LINK switch is currently set to.
struct LinkSettings {
  bool enabled = false;
  LinkScope scope = LinkScope::All;
  LinkCurve curve = LinkCurve::Uniform;

  /// Whether any channel is selected, which is all the menu needs to know to
  /// offer clearing the selection.
  bool hasSelection = false;
};

/// The tool menu: which of the three, and under a separator the settings
/// belonging to whichever is chosen. Built here so tests can check it headless.
juce::PopupMenu buildToolMenu(PointerTool, const LinkSettings &);

/// @return true when the id was a tool, false for one of LINK's settings.
///         On true, `tool` has been moved.
bool applyToolMenuChoice(int id, PointerTool &tool);

/// Applies what the menu came back with.
///
/// @returns false for an id from outside this menu, including the 0 that
/// means the menu was dismissed.
bool applyLinkMenuChoice(int id, LinkSettings &);

/// Whether the menu came back asking for the selection to be cleared. That is
/// an action on the channels, separate from LINK's settings, so it has a
/// function of its own beside applyLinkMenuChoice.
bool isClearSelectionChoice(int id);

/// Weight applied to a strip's share of a LINK drag.
///
/// The dragged strip always gets exactly 1, so the knob under the mouse
/// follows the mouse. Taper falls off with distance from the dragged strip,
/// down to zero thirty-one channels away.
float linkCurveWeight(LinkCurve, int index0, int sourceIndex);

/// Where one linked strip lands partway through a LINK drag.
///
/// A zero delta must return the baseline exactly for every curve, so a drag
/// can be undone by returning the knob.
///
/// @param delta     how far the dragged knob has moved, in the space below
/// @param weight    this strip's share, from linkCurveWeight
/// @param jitter    a fixed direction in [-1, 1], only used by Spread
/// @param target    the dragged strip's live value, gathered towards by Spread
/// @param low,high  the ends of the space this is working in
///
/// The space is normally the knob's travel, nought to one. See linkIsDecibels
/// for the exception.
float linkedValue(LinkCurve, float baseline, float delta, float weight,
                  float jitter, float target, float low = 0.0f,
                  float high = 1.0f);

/// Whether a drag on this row should be shared out in decibels. Otherwise it is
/// shared across the knob's travel.
///
/// True of the faders under Uniform and Taper, because the fader's travel is
/// square-law into gain. Spread stays in the travel.
inline bool linkIsDecibels(Role r, LinkCurve c) {
  return r == Role::Volume && c != LinkCurve::Spread;
}

/// Implemented by the editor, lets a strip say where the pointer is so the
/// mixer and the gutter can highlight that row.
struct HoverTarget {
  virtual ~HoverTarget() = default;

  /// @param stripIndex  the partial under the pointer, or -1 for the noise
  ///                    channel, which sits outside the series.
  virtual void hoverChanged(int stripIndex, Row row) = 0;

  /// Called when the pointer arrives on a column or leaves it, the noise
  /// channel's included. See StripColumn::isHovered.
  virtual void columnHoverChanged() {}
};

/// Marks a component that opens a menu on a right-click in its mouseDown,
/// either its own or, for one that hears its children's clicks, a menu for
/// the control the click landed on. Shift+F10 hands the focused control's
/// right-click to the control and to each parent marked so, as JUCE hands a
/// click on, and leaves everything else out. A plain slider or button starts
/// a drag or a press on any click and would wait for a release that never
/// comes. See FocusNavigator::openMenuOf.
struct OpensMenuOnRightClick {
  virtual ~OpensMenuOnRightClick() = default;
};

/// An area whose controls sit in groups side by side, each group with lines
/// of its own, such as the top bar. Tab reads one group at a time, the groups
/// in reading order and each group's lines from the top, since lines read
/// straight across the area would run through every group at once. See
/// FocusNavigator::controlsIn.
struct ReadsByGroup {
  virtual ~ReadsByGroup() = default;

  /// Where each group sits, in the area's own coordinates. Empty ones are
  /// left out. A control in none of them reads as a group of its own.
  virtual std::vector<juce::Rectangle<int>> readingGroups() const = 0;
};

/// An opaque lid over a column's pinned header, so it hides and blocks a
/// control scrolled under it.
class HeaderCap final : public juce::Component {
public:
  /// What to draw. Given the column's own coordinates, since the cap sits at
  /// the column's top left and shares them.
  std::function<void(juce::Graphics &)> onPaint;

  void paint(juce::Graphics &g) override {
    if (onPaint)
      onPaint(g);
  }
};

/// Implemented by the editor, lets a strip broadcast a drag to its 31 siblings
/// and reach the gestures that cross strips.
struct LinkTarget {
  virtual ~LinkTarget() = default;

  virtual bool isLinkEnabled() const = 0;
  virtual void linkDragStarted(Role role, int sourceIndex) = 0;
  /// @param plainValue  the un-normalised value. The editor converts it per
  /// destination.
  virtual void linkValueChanged(Role role, int sourceIndex,
                                float plainValue) = 0;
  virtual void linkDragEnded(Role role, int sourceIndex) = 0;

  /// Pops the LINK menu under the pointer, for a right-click in the mixer.
  ///
  /// @param parameterId  what the click landed on, empty when it landed
  ///                     outside every parameter a controller could move. The
  ///                     menu grows its MIDI Learn items from this. See
  ///                     ui::learn.
  virtual void showLinkMenu(const juce::String &parameterId) = 0;

  /// Pops the same menu for a right-click on a channel's number, with the
  /// channel's copy and paste at the top. Those items appear only where
  /// something offers copy and paste.
  ///
  /// @param channel  0 to kNumHarmonics - 1
  virtual void showChannelMenu(int channel) {
    juce::ignoreUnused(channel);
    showLinkMenu({});
  }

  /// A wheel over a column, which scrolls the parameters. Through the editor
  /// because every column and the gutter must scroll together.
  ///
  /// @param delta  pixels to move by, positive downward. Snapped to a row
  ///               boundary by the layout, so the caller passes the raw amount.
  /// @returns whether it was taken. False means the rows all fit, and the
  ///          wheel falls through to the viewport to move sideways.
  virtual bool scrollParameters(int delta) = 0;

  /// A drag held with a modifier, which draws the faders it passes over.
  /// Through the editor because the pointer stays with the strip the drag began
  /// on.
  ///
  /// @param onScreen  where the pointer is, in screen coordinates
  /// @returns whether the drag was taken. False leaves the fader to move
  ///          itself, as it does with the modifier released.
  virtual bool drawStarted(juce::Point<int> onScreen) = 0;
  virtual void drawMovedTo(juce::Point<int> onScreen) = 0;
  virtual void drawEnded() = 0;

  /// A command-click on a channel's number, which toggles it in the
  /// selection, and a drag from there across the numbers, which toggles every
  /// channel it crosses. Through the editor for the same reason as drawing.
  ///
  /// @param index0    the channel whose number was clicked, from zero
  /// @param onScreen  where the pointer is, in screen coordinates
  virtual void selectionStarted(int index0, juce::Point<int> onScreen) {
    juce::ignoreUnused(index0, onScreen);
  }
  virtual void selectionMovedTo(juce::Point<int> onScreen) {
    juce::ignoreUnused(onScreen);
  }
  virtual void selectionEnded() {}
};

} // namespace ovt::ui
