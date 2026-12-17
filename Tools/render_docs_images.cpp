// Renders the pictures the project pages use. It builds the editor, plays a
// chord into it, hands the strips the levels the engine measured and writes the
// window out with createComponentSnapshot, so it runs on a headless machine.
//
//   render_docs_images <output-directory> [scale]
//
// The scale is a multiplier on the window and a real redraw at the
// larger size, for artwork that needs the window larger than the page shows it.
// It writes PNG, and CONTRIBUTING.md has the step that turns them into what the
// pages load. Every voice is seeded the same way on each run, so the same
// build draws the same pictures.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <iterator>
#include <memory>
#include <vector>

#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "Presets.h"
#include "UI/ChannelStrip.h"
#include "UI/MacroPanel.h"
#include "UI/NoiseStrip.h"
#include "UI/Theme.h"
#include "UI/TopBar.h"

namespace {

/// The window height for the pictures, set here so every run uses the same
/// one, whatever size a session left behind. The width comes from
/// fitAllChannels, the same call the Settings menu makes. The height is a
/// choice: taller than the shortest window that shows every row, so the faders
/// show at the length the pages have always shown them at.
constexpr int kPictureHeight = 1010;

/// What the pages show: a patch kept beside this file for the pictures alone,
/// set up so the mixer, the lamps and the bar show a range of settings. It is
/// left out of the factory presets, and the display shows it as kPresetName.
/// To change the pictures, load it in the plugin, change it, and save it back
/// over this file.
constexpr const char *kPresetFile = "docs-preset.ovtpreset";
constexpr const char *kPresetName = "Demo Patch";

/// Held while the picture is taken, so the meters have something to show.
constexpr int kChord[] = {48, 55, 64};

/// C7, for the picture of the Tuning bar under Adaptive: 4:5:6:7, with the
/// seventh on the harmonic seventh.
constexpr int kSeventh[] = {48, 52, 55, 58};

/// Long enough at 48 kHz for the envelopes to reach sustain.
constexpr int kBlocks = 220;

/// How many channels the strip detail shows beside the gutter. Six is as many
/// as stay readable at the width the page gives it.
constexpr int kDetailChannels = 6;

/// How many channels the pictures of one group of rows show. Those are short,
/// so the page can give them the width of eight.
constexpr int kGroupChannels = 8;

constexpr double kSampleRate = 48000.0;
constexpr int kBlockSize = 512;

/// Every component of one kind, in the order the editor laid them out.
template <typename T> std::vector<T *> descendantsOf(juce::Component &root) {
  std::vector<T *> found;

  std::function<void(juce::Component &)> walk = [&](juce::Component &c) {
    for (auto *child : c.getChildren()) {
      if (auto *match = dynamic_cast<T *>(child))
        found.push_back(match);

      walk(*child);
    }
  };

  walk(root);
  return found;
}

bool writePng(juce::Component &editor, juce::Rectangle<int> area, float scale,
              const juce::File &file) {
  const auto image = editor.createComponentSnapshot(area, true, scale);

  file.deleteFile();
  juce::FileOutputStream stream(file);

  if (stream.failedToOpen()) {
    std::printf("cannot write %s\n", file.getFullPathName().toRawUTF8());
    return false;
  }

  if (!juce::PNGImageFormat().writeImageToStream(image, stream)) {
    std::printf("encoding failed for %s\n", file.getFullPathName().toRawUTF8());
    return false;
  }

  stream.flush();
  std::printf("  %-28s %d x %d\n", file.getFileName().toRawUTF8(),
              image.getWidth(), image.getHeight());
  return true;
}

} // namespace

int main(int argc, char **argv) {
  if (argc < 2) {
    std::printf("usage: render_docs_images <output-directory> [scale]\n");
    return 2;
  }

  const juce::File outputDirectory =
      juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]);

  if (!outputDirectory.createDirectory()) {
    std::printf("cannot use %s\n",
                outputDirectory.getFullPathName().toRawUTF8());
    return 1;
  }

  const float scale = argc > 2 ? (float)std::atof(argv[2]) : 1.0f;

  if (scale <= 0.0f) {
    std::printf("scale must be greater than zero\n");
    return 2;
  }

  juce::ScopedJuceInitialiser_GUI juceInit;

  OvertoniumProcessor plugin;

  // Next to this source file, which is where the build finds it.
  const auto presetFile =
      juce::File(juce::String(__FILE__)).getSiblingFile(kPresetFile);

  // Before prepareToPlay, so the bar has a sample rate to report.
  plugin.setRateAndBufferSizeDetails(kSampleRate, kBlockSize);
  plugin.prepareToPlay(kSampleRate, kBlockSize);
  juce::String presetError;

  if (!ovt::presets::load(plugin.apvts, presetFile, presetError,
                          &plugin.macroChannels())) {
    std::printf("%s\n", presetError.toRawUTF8());
    return 1;
  }

  plugin.setLoadedPresetName(kPresetName);

  std::unique_ptr<juce::AudioProcessorEditor> base(plugin.createEditor());
  auto *editor = dynamic_cast<OvertoniumEditor *>(base.get());

  if (editor == nullptr) {
    std::printf("the editor did not open\n");
    return 1;
  }

  // A machine where the update question is still open shows it in every
  // window, which is right for a person and wrong for a picture of the
  // instrument. Hidden and left unanswered, so the machine's settings stay as
  // they are.
  editor->updateNotice().setVisible(false);

  // The width that shows all 32 channels, whatever that is today, and a
  // height chosen for the picture. See kPictureHeight.
  editor->fitAllChannels();
  editor->setSize(editor->getWidth(),
                  juce::jmax(editor->getHeight(), kPictureHeight));

  std::printf("window %d x %d\n", editor->getWidth(), editor->getHeight());

  auto strips = descendantsOf<ovt::ui::ChannelStrip>(*editor);
  auto noise = descendantsOf<ovt::ui::NoiseStrip>(*editor);
  auto bars = descendantsOf<ovt::ui::TopBar>(*editor);

  if ((int)strips.size() != ovt::kNumHarmonics || noise.empty() ||
      bars.empty()) {
    std::printf("the mixer is not all there: %d strips, %d noise, %d bars\n",
                (int)strips.size(), (int)noise.size(), (int)bars.size());
    return 1;
  }

  juce::AudioBuffer<float> buffer(2, kBlockSize);
  juce::MidiBuffer midi;

  for (int note : kChord)
    midi.addEvent(juce::MidiMessage::noteOn(1, note, 0.9f), 0);

  for (int block = 0; block < kBlocks; ++block) {
    buffer.clear();
    plugin.processBlock(buffer, midi);
    midi.clear();
  }

  // What the editor's timer would do, driven directly, since a timer needs a
  // message loop and this build leaves JUCE_MODAL_LOOPS_PERMITTED unset.
  juce::Array<juce::Rectangle<int>> lamps;

  for (int i = 0; i < ovt::kNumHarmonics; ++i) {
    auto &strip = *strips[(size_t)i];

    strip.setMeterLevel(plugin.getPartialLevel(i));
    strip.setActivity(plugin.getPartialEnvelope(i), plugin.getPartialTremolo(i),
                      plugin.getPartialPitch(i), plugin.getPartialVelocity(i),
                      plugin.getPartialKeyboard(i),
                      plugin.getPartialPressure(i), lamps);
    lamps.clearQuick();
  }

  noise.front()->setMeterLevel(plugin.getNoiseLevel());
  noise.front()->setActivity(
      plugin.getNoiseEnvelope(), plugin.getNoiseTremolo(),
      plugin.getNoiseVelocity(), plugin.getNoiseKeyboard(),
      plugin.getNoisePressure(), lamps);

  bars.front()->setOutputLevels(plugin.getOutputLevelLeft(),
                                plugin.getOutputLevelRight());
  bars.front()->updatePanelReadouts(plugin.getSampleRate());

  // Measured from the editor, so a taller bar or a wider strip moves these
  // with it and each picture's edge stays between rows.
  const int windowWidth = editor->getWidth();
  const int windowHeight = editor->getHeight();

  const int barHeight = ovt::ui::TopBar::heightForWidth(windowWidth);
  const int detailWidth =
      ovt::ui::kGutterWidth + kDetailChannels * ovt::ui::kStripWidth;

  // Called closeTo, since the Windows SDK defines "near" as a macro.
  const auto closeTo = [](float a, float b) {
    return std::abs(a - b) < 1.0e-6f;
  };

  const juce::String suffix =
      closeTo(scale, 1.0f)
          ? juce::String()
          : "@" +
                juce::String(scale, closeTo(scale, std::round(scale)) ? 0 : 1) +
                "x";

  std::printf("preset %s, %d voices, %.0f Hz, scale %g\n", kPresetName,
              plugin.getActiveVoiceCount(), plugin.getSampleRate(), scale);

  const auto png = [&](const char *stem) {
    return outputDirectory.getChildFile(stem + suffix + ".png");
  };

  const bool ok =
      writePng(*editor, {0, 0, windowWidth, windowHeight}, scale,
               png("overtonium")) &&
      writePng(*editor, {0, barHeight, detailWidth, windowHeight - barHeight},
               scale, png("overtonium-strips")) &&
      writePng(*editor, {0, 0, windowWidth, barHeight}, scale,
               png("overtonium-bar"));

  // ---- the Playing and Tuning bars ------------------------------------------
  //
  // Opened only once everything above is written, so those pictures are the
  // window as it first opens. The Tuning bar is shown under Adaptive with C7
  // held, the chord the Tuning page describes its readouts on. The Playing bar
  // shows C7 played with the pedal down, the mod wheel part way up, some
  // pressure and three macros made.
  juce::TextButton *playingButton = nullptr, *tuningButton = nullptr;
  for (auto *b : descendantsOf<juce::TextButton>(*editor)) {
    if (b->getTitle() == "Playing")
      playingButton = b;
    if (b->getTitle() == "Tuning")
      tuningButton = b;
  }

  auto playing = descendantsOf<ovt::ui::PlayingBar>(*editor);
  auto tuning = descendantsOf<ovt::ui::TuningBar>(*editor);

  if (playingButton == nullptr || tuningButton == nullptr || playing.empty() ||
      tuning.empty()) {
    std::printf("the bars are not there\n");
    return 1;
  }

  if (auto *temperament = plugin.apvts.getParameter("temperament"))
    temperament->setValueNotifyingHost(
        temperament->convertTo0to1((float)ovt::Temperament::Adaptive));

  // The first chord let go and left to die away before C7, since Adaptive
  // tunes a chord to agree with whatever is still ringing, and the tails of a
  // chord played in equal temperament would pull C7 a comma off home.
  for (int note : kChord)
    midi.addEvent(juce::MidiMessage::noteOff(1, note), 0);

  for (int pass = 0; pass < 2; ++pass) {
    for (int block = 0; block < kBlocks; ++block) {
      buffer.clear();
      plugin.processBlock(buffer, midi);
      midi.clear();
    }

    if (pass == 0) {
      for (int note : kSeventh)
        midi.addEvent(juce::MidiMessage::noteOn(1, note, 0.9f), 0);

      // After the first chord's note-offs, so the pedal holds only C7.
      midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);
      midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 52), 0);
      midi.addEvent(juce::MidiMessage::channelPressureChange(1, 40), 0);
    }
  }

  // Level, Pitch mod depth and Release, in red, green and blue, pushed by
  // differing amounts either way.
  {
    const struct {
      int row, colour;
      float amount;
    } made[] = {{19, 1, 0.45f}, {4, 4, -0.3f}, {13, 6, 0.7f}};

    const auto set = [&plugin](const juce::String &id, float plain) {
      if (auto *parameter = plugin.apvts.getParameter(id))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(plain));
    };

    for (int m = 0; m < (int)std::size(made); ++m) {
      set(ovt::params::macroRowId(m), (float)made[m].row);
      set(ovt::params::macroColourId(m), (float)made[m].colour);
      set(ovt::params::macroAmountId(m), made[m].amount);
    }
  }

  playingButton->onClick();
  tuningButton->onClick();

  // What the editor's timer would hand the bar. See the note above it.
  ovt::AdaptiveSnapshot chord, latest;
  while (plugin.readAdaptiveSnapshot(chord))
    latest = chord;

  playing.front()->refresh();
  playing.front()->showActivity(
      {plugin.getActiveVoiceCount(), plugin.isSustainDown(),
       plugin.isSostenutoDown(), plugin.getSustainDepth(),
       plugin.getBendPosition(), plugin.getWheelPosition(),
       plugin.getPressurePosition()});
  tuning.front()->refresh();
  tuning.front()->showChord(latest);

  const auto areaOf = [&editor](juce::Component &bar) {
    return editor->getLocalArea(&bar, bar.getLocalBounds());
  };

  const bool barsOk = writePng(*editor, areaOf(*playing.front()), scale,
                               png("overtonium-playing-bar")) &&
                      writePng(*editor, areaOf(*tuning.front()), scale,
                               png("overtonium-tuning-bar"));

  // ---- one group of rows at a time ----------------------------------------
  //
  // For the controls page, which describes the strip a group at a time. The
  // bars close again first, so the mixer has its full height back and every
  // row shows. C7 is still held, so the meters and lamps have something to
  // show. The first eight channels get eight different shapes on both
  // modulators, so the shape screens each draw a different wave, and channels
  // 3, 5 and 6 are selected, so the numbers show a selection for LINK.
  playingButton->onClick();
  tuningButton->onClick();

  {
    const auto set = [&plugin](const juce::String &id, float plain) {
      if (auto *parameter = plugin.apvts.getParameter(id))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(plain));
    };

    for (int i = 0; i < kGroupChannels; ++i) {
      set(ovt::params::oscParamId(ovt::params::pmShapeSuffix, i), (float)i);
      set(ovt::params::oscParamId(ovt::params::pmDepthSuffix, i), 12.0f);
      set(ovt::params::oscParamId(ovt::params::pmRateSuffix, i), 5.0f);
      set(ovt::params::oscParamId(ovt::params::amShapeSuffix, i),
          (float)(i % 7));
      set(ovt::params::oscParamId(ovt::params::amDepthSuffix, i), 0.4f);
      set(ovt::params::oscParamId(ovt::params::amRateSuffix, i), 3.0f);
    }

    set(ovt::params::resonatorModeId, 1.0f);
    set(ovt::params::resonatorMixId, 0.35f);
  }

  for (int channel : {2, 4, 5}) {
    editor->selectionStarted(channel, {});
    editor->selectionEnded();
  }

  for (int block = 0; block < kBlocks / 4; ++block) {
    buffer.clear();
    plugin.processBlock(buffer, midi);
  }

  for (int i = 0; i < ovt::kNumHarmonics; ++i) {
    auto &strip = *strips[(size_t)i];

    strip.setMeterLevel(plugin.getPartialLevel(i));
    strip.setActivity(plugin.getPartialEnvelope(i), plugin.getPartialTremolo(i),
                      plugin.getPartialPitch(i), plugin.getPartialVelocity(i),
                      plugin.getPartialKeyboard(i),
                      plugin.getPartialPressure(i), lamps);
    lamps.clearQuick();
  }

  noise.front()->setMeterLevel(plugin.getNoiseLevel());
  bars.front()->setOutputLevels(plugin.getOutputLevelLeft(),
                                plugin.getOutputLevelRight());
  bars.front()->updatePanelReadouts(plugin.getSampleRate());

  // Where a run of rows sits in the window, from the top of the first to the
  // bottom of the last, read off the first strip, which every column lines up
  // with.
  const auto rowsArea = [&](ovt::ui::Row first, ovt::ui::Row last, int x,
                            int width) {
    auto &strip = *strips.front();
    const auto rows = ovt::ui::layoutRows(strip.getLocalBounds().reduced(
        ovt::ui::kStripPadX, ovt::ui::kStripPadY));
    const auto top = editor->getLocalArea(&strip, rows[(size_t)first]).getY();
    const auto bottom =
        editor->getLocalArea(&strip, rows[(size_t)last]).getBottom();

    return juce::Rectangle<int>(x, top, width, bottom - top);
  };

  using ovt::ui::Row;
  const int groupWidth =
      ovt::ui::kGutterWidth + kGroupChannels * ovt::ui::kStripWidth;

  // The last two channels and the noise channel, top to bottom.
  const auto lastTwo = editor->getLocalArea(
      strips[(size_t)ovt::kNumHarmonics - 2],
      strips[(size_t)ovt::kNumHarmonics - 2]->getLocalBounds());
  const auto noiseArea =
      editor->getLocalArea(noise.front(), noise.front()->getLocalBounds());

  auto macroPanels = descendantsOf<ovt::ui::MacroPanel>(*editor);

  if (macroPanels.empty()) {
    std::printf("the macro panel is not there\n");
    return 1;
  }

  const bool groupsOk =
      writePng(*editor,
               rowsArea(Row::PitchModHeading, Row::Sync, 0, groupWidth), scale,
               png("overtonium-pitch-mod")) &&
      writePng(*editor,
               rowsArea(Row::AmpModHeading, Row::AmDepth, 0, groupWidth), scale,
               png("overtonium-amp-mod")) &&
      writePng(*editor, rowsArea(Row::EnvHeading, Row::Release, 0, groupWidth),
               scale, png("overtonium-envelope")) &&
      writePng(*editor, rowsArea(Row::Header, Row::TuneText, 0, groupWidth),
               scale, png("overtonium-selection")) &&
      writePng(*editor,
               rowsArea(Row::OutputHeading, Row::FaderText, 0, groupWidth),
               scale, png("overtonium-output")) &&
      writePng(*editor,
               lastTwo.getUnion(noiseArea).withTop(barHeight).withBottom(
                   windowHeight),
               scale, png("overtonium-noise")) &&
      writePng(
          *editor,
          editor->getLocalArea(bars.front(), bars.front()->resonatorBounds())
              .expanded(4),
          scale, png("overtonium-resonator"));

  bars.front()->onMacrosClicked();

  const bool macrosOk =
      writePng(*editor,
               editor->getLocalArea(macroPanels.front(),
                                    macroPanels.front()->cardBounds()),
               scale, png("overtonium-macros"));

  return ok && barsOk && groupsOk && macrosOk ? 0 : 1;
}
