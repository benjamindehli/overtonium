Page: Installing Overtonium on macOS, Windows and Linux
URL: https://benjamindehli.github.io/overtonium/install/
Last changed: 2026-12-17

# Installing Overtonium

Installers for macOS and Windows, and a zip for Linux. Every release also has a zip next to the installer with the same builds unpacked, for anyone who lacks administrator rights or keeps plugins in their own folders.

## Download

Five files. Most people want the installer for their platform.

| File                                                                                                                      | Holds                              | When to use it                                                                                                                                    |
| ------------------------------------------------------------------------------------------------------------------------- | ---------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------- |
| [macOS installer](https://github.com/benjamindehli/overtonium/releases/download/v1.20.0/Overtonium-v1.20.0-macOS.pkg)     | VST3, Audio Unit, CLAP, Standalone | The usual choice on a Mac. You choose which of the four formats to install                                                                        |
| [macOS zip](https://github.com/benjamindehli/overtonium/releases/download/v1.20.0/Overtonium-v1.20.0-macOS.zip)           | VST3, Audio Unit, CLAP, Standalone | On a Mac where you lack administrator rights, or if you keep your plugins in a folder of your own                                                 |
| [Windows installer](https://github.com/benjamindehli/overtonium/releases/download/v1.20.0/Overtonium-v1.20.0-Windows.exe) | VST3, CLAP, Standalone             | The usual choice on Windows. It needs administrator rights, and SmartScreen will say the publisher is unknown                                     |
| [Windows zip](https://github.com/benjamindehli/overtonium/releases/download/v1.20.0/Overtonium-v1.20.0-Windows.zip)       | VST3, CLAP, Standalone             | On Windows where you lack administrator rights, if you keep your plugins in a folder of your own, or if you prefer to avoid an unsigned installer |
| [Linux zip](https://github.com/benjamindehli/overtonium/releases/download/v1.20.0/Overtonium-v1.20.0-Linux.zip)           | VST3, LV2, CLAP, Standalone        | The only download for Linux. A zip suits every distribution, since each one has its own place for plugins                                         |

Every file above is from **version 1.20.0**, released 17 December 2026. [What changed in it](https://benjamindehli.github.io/overtonium/releases/), and in every version before it, has a page of its own. Older builds and the source are on the [releases page](https://github.com/benjamindehli/overtonium/releases/latest).

## What each platform gets

| Platform | Installer              | Formats                            |
| -------- | ---------------------- | ---------------------------------- |
| macOS    | `.pkg`, with a chooser | VST3, Audio Unit, CLAP, Standalone |
| Windows  | `.exe`                 | VST3, CLAP, Standalone             |
| Linux    | the zip                | VST3, LV2, CLAP, Standalone        |

### macOS

The package asks which of the four formats you want and installs only those. It is a universal binary, so one download covers Apple Silicon and Intel, and it is signed and notarised, so macOS opens it straight away. The minimum is macOS 10.13 on Intel and 11.0 on Apple Silicon, which is the lowest version the toolchain supports for that architecture.

### Windows

The installer is unsigned, so SmartScreen says the publisher is unknown. Choose "More info" and then "Run anyway". If you prefer to avoid that, [build it from source](https://benjamindehli.github.io/overtonium/install/#building). The VST3 and the CLAP go to the shared plugin folders, so the installer asks for administrator rights.

### Linux

Linux gets a zip, because each distribution has its own install location. The zip holds VST3, LV2, CLAP and standalone. The VST3 and LV2 folders go in `~/.vst3` and `~/.lv2`, and the CLAP file in `~/.clap`. It needs glibc 2.35 or newer, which Ubuntu 22.04, Linux Mint 21, Debian 12, Fedora 36 and every later version of them have.

### CLAP

The CLAP is there for hosts that load CLAP plugins and for anyone who prefers the format. It is the same instrument, with the same sound, settings and latency as the VST3. Most hosts show the parameters that are a list of choices, such as the temperament, as sliders, which step through the choices. It has been tried in REAPER on macOS and is checked with clap-validator on every platform. Bitwig Studio and MPE controllers are still untried with it, so please report anything that differs from the VST3 there.

## When it is missing from a host

| Symptom                                         | What to try                                                                                                                                                                                       |
| ----------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Overtonium is missing from Logic or GarageBand  | They look for new Audio Units only when they start, so quit and reopen them                                                                                                                       |
| A host lists it but fails to load it            | Check you have the right format. Logic uses the Audio Unit and most others use the VST3. It is easy to install only one of the two by accident in the chooser                                     |
| The plugin is missing after installing on macOS | Confirm where the files went with `pkgutil --files com.dehlimusikk.overtonium.vst3`. The plugins belong in `/Library/Audio/Plug-Ins` and the app in `/Applications`                               |
| The plugin loads but is silent                  | Check the master fader and whether a channel is [soloed](https://benjamindehli.github.io/overtonium/controls/). Solo is per channel and mute overrides solo, so a soloed strip can still be muted |
| Held notes sound but new notes stay silent      | Overtonium is a synthesizer and needs MIDI. The cause is in the track's input, so check that                                                                                                      |

Please report anything else on the [issue tracker](https://github.com/benjamindehli/overtonium/issues), especially on Windows and Linux, for the reason below.

## Telling you about new versions

The check is off until you turn it on. The first time you open the window, a dialog asks whether to turn it on. The plugin uses the network only after you say yes. Either answer is remembered, so the dialog appears once. After that, the setting is under Settings.

With it on, the plugin downloads one small file from this site when the window opens and compares the version in it with the build you are running. If there is a newer version, a dialog says so, once for each release, SETTINGS lights up, and the first item in its menu opens the release page. It is a plain, anonymous request for a static file, and that request is all that leaves your machine. The [security policy](https://github.com/benjamindehli/overtonium/blob/main/SECURITY.md) lists exactly what is sent.

The dialogs are drawn inside the plugin's own window. To a plugin, someone opening it and a host scanning its plugin folder at startup look the same, and a separate window that waited for an answer would stop the scan. These dialogs let everything carry on while they are open, and a question counts as asked from the moment someone answers it.

## What it costs to run

Polyphony is what matters most, because eight voices of 32 partials is 256 sine oscillators. Measured on one core at 48 kHz with everything running at once: both modulators on every channel, drift, velocity, aftertouch, the meters and the noise channel.

| Voices         | Oscillators | One core  |
| -------------- | ----------- | --------- |
| 1              | 32          | about 1%  |
| 8, the default | 256         | about 7%  |
| 16             | 512         | 14 to 15% |

The effects on the bar add to that, and cost the same at any polyphony, because they process the sum of the voices. Most of them cost far less than the voices: the room and the plate are around half a percent each and the echoes less. The spring is the exception at about two and a half percent, because its dispersion is a chain of filters per spring and there are three springs. The resonator costs about a tenth of what eight voices do in Piano or Octave. In Open, or in Piano with the sustain pedal down, all eighty-eight of its strings are free to ring, and it costs about half of what eight voices do. These are one machine's figures, and yours will differ, but the proportions hold: the voices are the main cost, and the resonator with all its strings free is the only effect that comes near them.

**The render rate is the control to reach for** if you need it cheaper. Turning it down lowers the rate the engine runs at. The whole voice pool renders at the lower rate, and at 8 kHz it costs a fifth as much. You can also hear it, which is why it is on the panel. Lowering the polyphony also works, in proportion.

What keeps it affordable is that the engine stays a plain bank of oscillators. It uses a 4096-point interpolated sine table, which is cheaper than a sine call per sample. Modulators and envelope coefficients update once per 32-sample block, and only the oscillator and the envelope run at sample rate. A partial that is muted, faded out or at zero skips the oscillator entirely.

## What has been tested

All three platforms are built and run through the test suite on every push, the VST3 is checked with pluginval at strictness 8 on each of them, and the CLAP with clap-validator. macOS is the only platform where the plugin has been loaded into a real host, and there the Audio Unit and the VST3 also pass `auval`. The Windows and Linux builds are still to be run in a DAW, so treat those as untested.

## Building from source

You need CMake 3.22 or newer and a C++17 compiler. JUCE is downloaded at configure time, so CMake and the compiler are all you install on macOS or Windows.

```
git clone https://github.com/benjamindehli/overtonium.git
cd overtonium
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The plugins are copied into your user plugin folders as part of the build. Pass `-DOVERTONIUM_INSTALL_AFTER_BUILD=OFF` to skip that, and `-DOVERTONIUM_CLAP=ON` to build the CLAP too, which downloads three more archives. Linux needs a handful of development packages first, which the [contributing guide](https://github.com/benjamindehli/overtonium/blob/main/CONTRIBUTING.md#linux) lists.

The build treats warnings as errors, the same as the project's own checks. If your compiler is one the project is untested with, add `-DOVERTONIUM_WARNINGS_AS_ERRORS=OFF` to the first cmake command and it builds anyway.

Overtonium is free software under the AGPLv3, which follows from JUCE. The whole source, including the tests and the packaging, is in the [repository](https://github.com/benjamindehli/overtonium).

## Questions

**Does Overtonium run on Apple Silicon?**

Yes. The macOS download is a universal binary, so one download covers Apple Silicon and Intel, and it is signed and notarised. It needs macOS 11.0 on Apple Silicon and macOS 10.13 on Intel. [macOS](https://benjamindehli.github.io/overtonium/install/#macos) above has the details.

**Why does Windows say the publisher is unknown?**

The Windows installer is unsigned, so SmartScreen shows that warning. Choose "More info" and then "Run anyway". The Windows zip holds the same plugins without an installer, and you can also [build it from source](https://benjamindehli.github.io/overtonium/install/#building).

**Which Linux distributions does Overtonium run on?**

Any with glibc 2.35 or newer, which includes Ubuntu 22.04, Linux Mint 21, Debian 12, Fedora 36 and every later version of them. Put the VST3 folder in `~/.vst3`, the LV2 folder in `~/.lv2` and the CLAP file in `~/.clap`.

**Why is Overtonium missing from my host after installing it?**

Logic and GarageBand look for new Audio Units only when they start, so quit and reopen them. In other hosts, check that the format the host uses was installed. Logic uses the Audio Unit and most other hosts the VST3, and the macOS installer lets you choose the formats one by one. [When it is missing from a host](https://benjamindehli.github.io/overtonium/install/#troubleshooting) has more to try.
