# Contributing

Bug reports, patches and reports of how the plugin behaves in hosts still untried here are all welcome. Windows and Linux in particular are built and tested on every push, and both are still to be loaded into a DAW. Anything you find there is new information.

When you open an issue there is a form for each of these, including one for a host report where everything went fine. "It loaded and behaved" is worth filing for a platform still untried in a host.

By taking part you agree to the [code of conduct](CODE_OF_CONDUCT.md). For how the code is arranged, see [ARCHITECTURE.md](ARCHITECTURE.md).

## Before a pull request

CI runs seven jobs on every push and pull request: the build and both test suites on all three platforms, the Linux build as the release makes it, formatting, the sanitizers, the DSP core on its own, the structured data on the site, and the counts in the docs. An eighth, pluginval against a sanitized plugin, runs weekly and when started by hand. The macOS build runs in a workflow of its own, so it can be run again as soon as it ends. GitHub often finds no macOS machine for it, and when the job ends without running a step, a third workflow runs it again, twice at most. Each job can be run locally, and this section says how.

**The tests pass.** `ctest --test-dir build --build-config Release` runs both suites.

**The Linux build loads on Ubuntu 22.04.** The release builds Linux in an Ubuntu 22.04 container with GCC 11, because a Linux program needs at least the glibc and libstdc++ of the system it was built on. The "Linux, as released" job builds the same way, runs both suites and then `python3 .github/scripts/glibc_floor.py build/Overtonium_artefacts/Release`, which fails if any file asks for a newer glibc or libstdc++ than Ubuntu 22.04 has. A build on a newer system always fails that check, so locally it is only worth running inside an Ubuntu 22.04 container.

**Warnings are errors.** This is the default, so a plain `cmake -B build` already gives you the build CI does. A build tree keeps the setting it was configured with, so if one was configured with `-DOVERTONIUM_WARNINGS_AS_ERRORS=OFF`, reconfigure it with `ON` or delete it.

Compilers differ on warnings. JUCE turns on more warnings for clang than for gcc, and a newer clang warns about more than an older one. So all three runners can still fail after a clean local build.

If your compiler differs from the three the runners use, and it warns about something new to this project, `-DOVERTONIUM_WARNINGS_AS_ERRORS=OFF` builds the plugin anyway. Please report the warning as well, because only your compiler reports it.

**Formatting.** C++ uses clang-format with stock LLVM style as it ships, so running `clang-format -i` on each file you touched is all you need. Everything else, meaning the docs, the readme and the workflows, uses prettier:

```sh
npm ci
npm run format
```

`npm run format:check` is what CI runs. Prettier is pinned in `package-lock.json` because its output changes between versions, and a check that disagrees with your copy does more harm than good.

CI checks the C++ the same way, and clang-format is pinned for the same reason. Install it from pip. A package manager's copy formats differently from the CI job:

```sh
pip install clang-format==23.1.1
clang-format --style=LLVM -i $(find Source Tests Tools -name '*.cpp' -o -name '*.h')
```

One region is deliberately exempt. The factory presets inside `build` in `Presets.cpp` sit between `clang-format off` and `on`, because `factoryCode` writes them and does its own wrapping. If they were reformatted, a preset regenerated from the same patch would differ from the file it came from. That match is how a preset is checked against what its author actually set.

**pluginval.** CI loads the built VST3 into [pluginval](https://github.com/Tracktion/pluginval) at strictness 8 on all three platforms. pluginval is a host that misuses the plugin on purpose. It reaches things beyond the suites here, because they drive the processor directly and pluginval goes through a plugin format. To run it yourself, point it at a built or installed plugin:

```sh
pluginval --strictness-level 8 --validate ~/Library/Audio/Plug-Ins/VST3/Overtonium.vst3
```

pluginval picks random parameter values. CI fixes the seed on a push and leaves it random on a weekly scheduled run. A failure prints the seed it used, and passing that seed back with `--random-seed` reproduces it exactly. For some failures that is the only way to reproduce them at all.

On Linux, pluginval has sometimes passed every test and then crashed while shutting down, with glibc reporting heap corruption. A re-run has always been green, and the sanitized run below has found the plugin clean every time. So on Linux a crash after pluginval prints `SUCCESS` passes the job with a warning that shows the stack. A failed test, or a crash before `SUCCESS`, still fails it.

**The VST3 validator.** This is Steinberg's own conformance suite, separate from pluginval. It checks the VST3 contracts, where pluginval misuses the plugin through a host. CI builds it from a pinned revision of the SDK and runs it on Linux, where the build is cheapest. To run it yourself, build the `validator` target from [the SDK](https://github.com/steinbergmedia/vst3sdk) with the flags CI uses, `-DSMTG_ENABLE_VST3_PLUGIN_EXAMPLES=OFF -DSMTG_ENABLE_VST3_HOSTING_EXAMPLES=OFF -DSMTG_ENABLE_VSTGUI_SUPPORT=OFF -DSMTG_CREATE_PLUGIN_LINK=OFF`, which build only what the validator links. With the hosting examples on, the SDK wants GTK 3 on Linux. Point the result at a built `.vst3`.

**Sanitizers.** Both suites run again on Linux with the address and undefined behaviour sanitizers on. The checks above test whether the plugin does the right thing. This one tests whether it stays inside its arrays and within behaviour the standard defines. Both problems are invisible to the other checks. A read one byte past the end of a buffer returns a plausible number and passes.

```sh
cmake -B build-san -DCMAKE_BUILD_TYPE=RelWithDebInfo -DOVERTONIUM_SANITIZE=ON
cmake --build build-san --target overtonium_dsp_test overtonium_runtime_test
ctest --test-dir build-san --output-on-failure
```

This is off by default, and best kept in a build tree of its own. The build is instrumented throughout, and the result runs several times slower than a plugin you would want to listen to. The sanitizers are set to report everything and carry on past the first problem, so a run can find a fault and still exit with zero. For that reason CI reads the log, and a leak counts the same as an overflow.

**pluginval, sanitized.** Once a week, and when started by hand, CI builds the VST3 with the same two sanitizers across the plugin and JUCE and runs pluginval against it twice, with the pinned seed and with a random one. The suites drive the processor directly, so this is the check that has a host misuse a sanitized plugin, editor included. It stops at the first bad write, where a plain build only notices damage later, when the memory is freed. It is also what makes it safe for the build job to pass a crash in pluginval's own shutdown. On Linux:

```sh
CFLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
CXXFLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
LDFLAGS="-fsanitize=address,undefined" \
  cmake -B build-san-vst3 -DCMAKE_BUILD_TYPE=RelWithDebInfo -DOVERTONIUM_INSTALL_AFTER_BUILD=OFF
cmake --build build-san-vst3 --target Overtonium_VST3
xvfb-run -a env LD_PRELOAD="$(gcc -print-file-name=libasan.so)" \
  pluginval --strictness-level 8 --validate build-san-vst3/Overtonium_artefacts/RelWithDebInfo/VST3/Overtonium.vst3
```

pluginval itself is a plain build, so the sanitizers' runtime has to be preloaded into it, and the plugin needs that runtime to load. Preload it into pluginval alone. Given to `xvfb-run` as well, it reports the leaks in Xvfb and stops before pluginval starts.

**The DSP core on its own.** A separate job compiles `Source/dsp/`, the library's sources and the DSP tests with a bare compiler and `-Werror`, so the claim that the core needs only a compiler is checked on every push. The command is under [Tests](#tests). The same job runs the lambda scan below.

**One check stands in for MSVC.** `.github/scripts/lambda_captures.py` looks for lambdas that read a function-local `constexpr` and leave it out of the capture list. The standard allows that, and gcc and clang agree, but MSVC refuses it with C3493. So the fault only shows up in the Windows job. That job runs last and takes twenty minutes to report. Run the script before pushing:

```
python3 .github/scripts/lambda_captures.py --self-test
python3 .github/scripts/lambda_captures.py Source Tests
```

It tests itself first, because the failure that matters most is a scan that passes everything it is given. Its test cases include a `} // namespace` at the end of a block, after which every function has to still read as a function, and `[&in]`, an explicit capture of one name.

Reading a Windows log takes practice for the same reason. When one lambda fails to compile, every call to it becomes an `<error type>`, so MSVC reports C2064, C2110, C2737 and C3536 throughout the file and gives up at a hundred errors. Start from the first error.

**The structured data.** The site's pages carry JSON-LD, which stays invisible on the page, so a block broken by an edit would fail silently. The job parses every block and checks that the version in it, and the `version:` in `CITATION.cff`, match `project(Overtonium VERSION ...)` in CMakeLists.

**The counts in the docs.** The number of factory presets, published clips and host parameters is written in words across the readme, the design notes, this guide and the site. The job reads the real counts from `kNames` in `Presets.cpp`, the files in `docs/audio/` and the expected total in `Tests/plugin_runtime_test.cpp`, and fails on any number that sits next to one of those nouns and disagrees. So write a count beside the noun it counts. "All fifty-eight presets" can be checked, and "all fifty-eight" alone escapes the check. Release notes and the releases page are left out, since each describes its own release. The same job runs `image_dimensions.py` and `css_cascade.py` over `docs/`, and `release_docs.py` for the version in CMakeLists, which fails until that version has its notes file and its section on the releases page. The structured data and counts checks are `.github/scripts/structured_data.py` and `doc_counts.py`, and run from anywhere: `python3 .github/scripts/doc_counts.py`.

**A new control needs a name before anything else.** JUCE reads a control's accessible name from `Component::setTitle`, and accessibility clients may need a name or a description to reach an element at all. The runtime suite walks the whole mixer and requires every slider to have a title of its own. So "attack" on its own fails, and "Harmonic 19 attack" passes. A control that draws its value as shapes, as the segment readouts do, needs its own spoken name and value. Replacing a plain label with one of those silently removes a name. [ACCESSIBILITY.md](ACCESSIBILITY.md) describes what the project does here and what is still missing.

## Style

Comments explain why the code is the way it is. The repository has a lot of them. The useful ones record a measurement, a rejected alternative or a trap: why the lamps merge by row and what the other way cost, why the scratch buffer has a floor, why the program count is what it is on each format. A comment that repeats the line below it is noise.

Prose in the repository describes the present. Git already records what changed.

Statics in `Source/` hold plain data only, such as tables and identifiers. ODDSound's MTS-ESP client in `ThirdParty/MTS-ESP` is the one exception, since it is their code and copied as published. A plugin is unloaded by its host, and a static that owns an image, a font, a timer or a thread is destroyed at unload, which on Windows can deadlock the host. Keep caches and shared resources in the editor or the look and feel. [ARCHITECTURE.md](ARCHITECTURE.md#threading) explains why.

## Building

You need CMake 3.22 or newer and a C++17 compiler. JUCE is downloaded at configure time. Pass `-DJUCE_PATH=/path/to/JUCE` to use a local checkout. The download is the archive of one JUCE commit, and the configure stops if its SHA-256 differs from the one in `CMakeLists.txt`. To move to a new JUCE release, put in the archive of the commit its tag points to, with that archive's hash.

The output stage comes from [dehli-musikk-plugin-core](https://github.com/benjamindehli/dehli-musikk-plugin-core), the library the Dehli Musikk plugins share, and is downloaded at configure time in the same way. To work on the library and Overtonium together, clone it beside this repository and pass `-DFETCHCONTENT_SOURCE_DIR_DM_PLUGIN_CORE=../dehli-musikk-plugin-core`. To move Overtonium to a newer library, put in the archive of the library's merge commit on `main`, with that archive's hash. The CI jobs read both pins from `CMakeLists.txt`, so that file is the only one to change.

The build copies the plugins into your user plugin folders. Pass `-DOVERTONIUM_INSTALL_AFTER_BUILD=OFF` to skip that. CI does this, and it suits any machine that only builds.

The build also makes the DSP and runtime test suites, `overtonium_dsp_test` and `overtonium_runtime_test`. Pass `-DOVERTONIUM_BUILD_TESTS=OFF` to build only the plugin and the tools.

### macOS

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Drop `-G Ninja` to use Makefiles. Both work with only the Command Line Tools (`xcode-select --install`).

If you have full Xcode installed and want a project to debug in, use `cmake -B build-xcode -G Xcode` followed by `cmake --build build-xcode --config Release`. That generator needs Xcode.app itself. With only the Command Line Tools, CMake reads the version wrong and fails with `Xcode 1.5 not supported`. If you hit that, point it at a real install with `sudo xcode-select -s /Applications/Xcode.app`.

`COPY_PLUGIN_AFTER_BUILD` is on, so the build installs the plugins to `~/Library/Audio/Plug-Ins/VST3` and `~/Library/Audio/Plug-Ins/Components`. Logic and GarageBand only rescan the AU after you quit and relaunch them. If the component is missing, run `auval -v aumu Ovtn Dhmk` to see why.

Building installs into your own folder under `~/Library`, while the `.pkg` installs system-wide under `/Library`. When both contain an `Overtonium.component`, macOS registers one of them and the host uses that one, which can be either. The host can then keep loading a build that is months old while `auval` reports the new one, and every change you make seems to vanish. If the host plays an Audio Unit that ignores your change, check for a second copy before doubting the change:

```sh
ls -d /Library/Audio/Plug-Ins/Components/Overtonium.component \
      ~/Library/Audio/Plug-Ins/Components/Overtonium.component 2>/dev/null
```

Logic shows the version it loaded next to the plugin name. That is the quickest way to tell whether it is using your build.

Every build on macOS also looks for an `Overtonium.component`, `Overtonium.vst3` or, with `-DOVERTONIUM_CLAP=ON`, `Overtonium.clap` under `/Library/Audio/Plug-Ins`, and prints a CMake warning with both versions and the command that removes the installed copy.

The build produces a universal arm64 and x86_64 binary. For a faster local build, add `-DCMAKE_OSX_ARCHITECTURES=arm64`.

### Windows

```sh
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

The VST3 lands in `build/Overtonium_artefacts/Release/VST3/`.

### Linux

```sh
sudo apt install build-essential cmake pkg-config libasound2-dev libfreetype-dev \
  libfontconfig1-dev libx11-dev libxext-dev libxinerama-dev libxrandr-dev \
  libxcursor-dev libxcomposite-dev libgl-dev libcurl4-openssl-dev \
  libxi-dev libegl-dev
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

### Tests

The DSP core is plain C++17, so its tests compile with a compiler alone. They need the library's sources too, from a clone of it beside this repository at the commit `CMakeLists.txt` pins:

```sh
c++ -std=c++17 -O2 -I Source -I ../dehli-musikk-plugin-core/include \
  Tests/dsp_test.cpp Source/dsp/*.cpp ../dehli-musikk-plugin-core/src/dsp/*.cpp -o dsp_test
./dsp_test
```

Through CMake, which also builds the JUCE-linked tests:

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target overtonium_dsp_test
./build/overtonium_dsp_test
```

The tests cover every block in the core: the tuning tables, the temperaments and Adaptive, which is checked against all 125 chord types in `Tests/music_utils_chord_types.h`, the oscillators and characters, envelopes, modulation, glide, voice allocation, the noise channel's string, the resonator, the bus drive, wobble, the three echoes, the three reverbs, the converter and the output stage through the whole instrument. The output stage's own tests are in the library. They also check that parameter changes stay free of clicks, and they end by printing a CPU benchmark.

In the DSP tests, a `SynthEngine` is created with `make_unique` and used through a reference, which keeps it off the stack. One engine is about 260 kB. MSVC gives the main thread a 1 MB stack, where macOS and Linux give 8, so a test that holds a few of them overflows it on Windows alone.

There is a second target, `overtonium_runtime_test`. It builds the plugin sources as a console app and tests parameter wiring, MIDI handling, the factory presets, user preset round-tripping, bus layouts, undo and state round-tripping. The editors it opens stay off the desktop, so it runs on a headless machine. Both targets are registered with CTest, so running `ctest` from the build directory runs them together.

It also checks that the audio thread makes zero allocations, even when a host hands over a bigger block than it promised. [ARCHITECTURE.md](ARCHITECTURE.md#threading) describes how. The test renders the same passage twice, once for a host that keeps its promise and once for a host that promised a sixteenth of what it sent, and compares them sample by sample. They come out identical. The scratch buffer has a floor of 512 frames, so a host that promises very little gets its block cut into pieces of 512 frames or more, with only the last one shorter. The patch it uses keeps every random modulation at zero, because drift is redrawn once per control block, and those blocks fall in different places when a block is cut up.

Both run in CI on macOS, Windows and Linux on every push and pull request. CI builds the plugin itself along the way, so a compile error in the JUCE half fails CI.

### Factory presets

Factory presets are code. The blocks in `Presets.cpp` say `1.0 / n` and `6.0 / (1 + 0.35 * (n - 1))` where the shape has a formula behind it, and give a table of thirty-two figures for the rest. That makes a preset something you can read and argue with. The cost is one extra step between setting up a patch and shipping it, and `Tools/preset_to_code.cpp` is that step:

```sh
cmake --build build --target overtonium_preset_to_code
./build/overtonium_preset_to_code_artefacts/Release/overtonium_preset_to_code "Synth Ensemble.ovtpreset"
```

Save the patch from the plugin's own preset menu, run the tool on the file it saved, and paste the result over the block with the same name. Each block is found by the preset's name, so a new preset goes anywhere in the list, with its name added to `kNames` in alphabetical order. It writes to stdout so you can diff it against what is already there. That is the quickest way to see what a patch actually changed.

It loads the preset into a processor and calls `presets::factoryCode`, the same function the plugin's own authoring menu entry calls, so the generation lives in one place. That menu entry is only built with `-DOVERTONIUM_PRESET_AUTHORING=ON`, which is off by default. A second implementation that agreed most of the time would do more harm than good. The runtime test already checks that `factoryCode` reproduces every factory preset it is given, so the tool shares that check.

It leaves two things alone. `Presets.cpp` stays as it is, because each block has a hand-written comment saying what the patch is and why, and a generator writing the file in place would silently lose them. The session parameters stay out too. The polyphony, the temperament and the reference pitch belong to the player, so `factoryCode` leaves them out, and a test fails the build if one appears in a block.

Regenerating an existing preset is how to check that a patch really is what you think. Running the tool on the file and diffing against the committed case shows exactly the rows that changed.

### Releases

Pushing a tag that starts with `v` builds the plugin on all three platforms and attaches the archives to a GitHub release:

```
git tag -a v1.4.0 -m "Overtonium 1.4.0"
git push origin v1.4.0
```

The notes for the release page come from `release-notes/`, one file per version, named after the tag with its `v` dropped. So `v1.2.0` is described in `release-notes/1.2.0.md`, and that file has to exist and start with the heading `# Overtonium 1.2.0` before the tag is pushed. With one file per release, the notes for a version stay readable in the tree after the next release. The tag also picks its own file by name, so the version decides which notes are used.

The heading is checked as well as the filename. That stops the previous release's notes, copied to a new name and left unedited, from reaching the release page.

Each platform gets an installer where a sensible one exists, and next to it a zip holding every format it can build, plus the readme and the licence. macOS gets VST3, AU, CLAP and Standalone as a universal binary for Apple Silicon and Intel. Linux gets VST3, LV2, CLAP and Standalone, built in an Ubuntu 22.04 container so they load on that release and every newer one, and Windows gets VST3, CLAP and Standalone. macOS gets a `.pkg` built by `packaging/macos/build-pkg.sh`, with a chooser so VST3, the Audio Unit, the CLAP and the standalone can be installed separately. Windows gets an `.exe` from `packaging/windows/overtonium.iss`. The zips are there too, for anyone who lacks administrator rights or keeps their own plugin folders. Linux gets only the zip, because install locations differ between distributions. The tests run before anything is packaged, so a tag that fails them stops before the release.

You can also start the same workflow by hand from the Actions tab. That builds the archives and uploads them to the run, where they stay unpublished. Use it to test the packaging and keep the version number free.

The tag has to match `project(Overtonium VERSION ...)` in CMakeLists, and the workflow fails the release on a mismatch. The archive name comes from the tag, while the version a host displays comes from CMake. The check keeps the two in step.

The version also needs a section on `docs/releases/index.html`, with the version and the date in its heading. That page is the site's own record of what changed, written for someone reading the site. The notes file is written for someone on the release page, so the section is written by hand before the tag is pushed. The check runs before anything is built, so a forgotten entry costs a commit and a second tag, and the published release and the site stay in step.

**What the release writes back.** Publishing a release and updating the site happen together, so the workflow commits to `main` after the release is published:

| What                                                      | Why it has to happen now                                        |
| --------------------------------------------------------- | --------------------------------------------------------------- |
| `docs/latest.json`                                        | the plugin's update check reads it and would report the old one |
| the five download links on the install page               | the buttons would hand out the previous build                   |
| the version and date printed under them                   | the page would name a release that is still unpublished         |
| `RELEASED` in `Tools/site_data.py`, then the site rebuilt | a crawler would carry the old release date into search results  |

Each of those is counted before and after it is rewritten, and the job fails if a substitution matched a different number of times than expected. A `sed` that silently matches zero times is the one way this can fail invisibly. Anyone who clicks a wrong download link sees it at once, but a `softwareVersion` one release behind is visible only to a crawler, which is why it is checked. The site generator reads the version itself from `CMakeLists.txt`.

**What a new version needs before the tag.** The version in `project(Overtonium VERSION ...)` and in `CITATION.cff`, the notes file in `release-notes/`, the section on `docs/releases/index.html`, and the supported version in `SECURITY.md`. CI fails on the first three as soon as CMakeLists names the new version. The last is left to you, so it is easy to forget.

Before committing, the step rebuilds the site and reformats the install page and the feed with Prettier. A longer version number can push a line past Prettier's wrap width, and the format job checks `main` on every push, including this one.

The site waits while a release is on its way. Once the release branch is merged, the pages on `main` describe a version that is still unreleased, so they wait. When the commit above is pushed, the release workflow publishes the site, which [the project page](#the-project-page) describes.

**Signing.** The macOS side signs and notarises when the repository has the secrets for it. When the secrets are missing, it falls back to an ad-hoc signature, so the workflow can be tested before any of the secrets exist. An ad-hoc signature is what lets a bundle load at all on Apple Silicon, which loads signed bundles only. Notarisation is a separate step, and an ad-hoc signed download still has to be opened past Gatekeeper.

| Secret                                 | What it is                                                                        |
| -------------------------------------- | --------------------------------------------------------------------------------- |
| `APPLE_CERTIFICATE_P12`                | Developer ID Application certificate and key, as a base64 `.p12`                  |
| `APPLE_CERTIFICATE_PASSWORD`           | the password that `.p12` was exported with                                        |
| `APPLE_INSTALLER_CERTIFICATE_P12`      | Developer ID Installer certificate, base64 `.p12`, for signing the package itself |
| `APPLE_INSTALLER_CERTIFICATE_PASSWORD` | its export password                                                               |
| `APPLE_ID`                             | the Apple ID to submit for notarisation with                                      |
| `APPLE_APP_SPECIFIC_PASSWORD`          | an app-specific password for that Apple ID, separate from the account password    |
| `APPLE_TEAM_ID`                        | the ten-character team identifier                                                 |

Base64-encode a certificate with `base64 -i cert.p12 | pbcopy`. The two certificates are different. Application signs the bundles, Installer signs the `.pkg`, and notarisation rejects a package signed with the wrong one.

Every step that reaches Apple's servers is tried up to four times, with a pause of 30 seconds that doubles each time, through `packaging/macos/retry.sh`. That covers the signatures, since `--timestamp` asks Apple's timestamp server, and submitting to the notary service, waiting for it, asking for the result and stapling. Apple's servers sometimes fail for a while with errors that look like a fault in the setup, such as a 401 from `notarytool` or "A timestamp was expected but was not found" from `codesign`. When all four attempts fail, check Apple's system status before changing the secrets. A 403 that says a required agreement is missing or has expired comes from the account. The account holder has to accept the new agreement on the Apple Developer site, and then the failed jobs can be run again. A package the notary service rejects is submitted once, and its log is printed in the job.

The Windows installer is unsigned, so SmartScreen tells the user the publisher is unknown, and they have to choose "More info" and then "Run anyway". A certificate that removes the warning is an ongoing cost, so the release notes explain the warning.

### The project page

`docs/` is the site, with one folder per URL so it has addresses like `/tuning/`. It is published by `.github/workflows/pages.yml` as it is committed, with one exception. The download count on the front page is put in by `.github/scripts/download_count.py` just before publishing, as the sum of every download of every release file. The workflow also runs once a day to keep that number current. When GitHub cannot be reached, the committed number is published and the run carries a warning. Run the script by hand now and then so the committed number stays close. `Tools/build_site.py` leaves the count out of the words it dates a page by, so a new count keeps the front page's last-changed day.

**The site is published only while it names the version that is out.** A push to `main` that changes `docs/` publishes it when the version in `project(Overtonium VERSION ...)` is the one in `docs/latest.json`. Between releases the two agree, so a fix to a page goes out within a minute or two. Once a release branch is merged they differ, and the site stays as it was until the release workflow has published the release, written its version into `docs/latest.json` and pushed that. A push from a workflow leaves other workflows idle, so the release workflow then calls the Pages workflow itself. A run that skips publishing says why in a notice on the run. The Pages workflow can also be run by hand from the Actions tab, with the same check.

This needs two settings on GitHub. Under Settings, Pages, the source is "GitHub Actions". Under Settings, Environments, `github-pages`, the deployment branches and tags allow the tag pattern `v*` as well as `main`, since the release workflow runs on a tag.

**The parts every page shares are generated.** `python3 Tools/build_site.py` rewrites them in place, from `Tools/site_data.py` and from what the source code already contains:

| Generated                                                     | From                                                                         |
| ------------------------------------------------------------- | ---------------------------------------------------------------------------- |
| each page's `<head>`: title, descriptions, cards, JSON-LD     | `PAGES`, `PRODUCT`, `VIDEOS` and `QUESTIONS` in the data                     |
| the header, the section list and the page's contents rail     | the page list, and the page's own `<h2>` and `<h3>` ids                      |
| the trail above the title and the links at the foot           | `nav` and `onward` per page                                                  |
| the footer                                                    | `FOOTER_LINKS`                                                               |
| the cards on the front page and on `404.html`                 | `card` and `card_404` per page                                               |
| the questions on the front page and their `FAQPage` copy      | `QUESTIONS`, so the visible and structured answers match                     |
| the version, the release day, the preset and parameter counts | `CMakeLists.txt`, `RELEASED`, `kNames` and `docs/parameters.json`            |
| `sitemap.xml`, with each page's last-modified day and images  | `priority` per page, `Tools/site_dates.json`, and each `<img>` with alt text |
| `llms.txt`                                                    | `llms` per page and the `LLMS_` lists                                        |
| `llms-full.txt`, every page's content as Markdown             | each page's `<main>`                                                         |
| the parameter list on the playing page                        | `docs/parameters.json`                                                       |
| each page's clips as `AudioObject`s in its JSON-LD            | the page's `<audio>` elements and the text that describes each               |

Everything between those parts is ordinary HTML that you edit directly. An edit inside a generated part is overwritten by the next build, so change the data file. The contents rail lists every `<section id>` that starts with an `<h2>`, with each `<h3 id>` inside it as a sub-entry, so giving a new section an id adds it to the rail. The generator runs the pinned Prettier over each page, so run `npm ci` first. The format job runs it with `--check` and fails if the result differs from what is committed.

**The parameter list is written by the plugin.** `docs/parameters.json` lists every parameter the host sees, one per line, with its id, its name, and its range and default as the plugin displays them. `overtonium_runtime_test --write-parameters` writes it from the real layout. The same test, which CI runs on all three platforms, fails when the file and the layout disagree. So when you add or rename a parameter or change its range, run that, then `Tools/build_site.py`. That folds the file into the table on the playing page, with one row for each control, covering all 32 copies.

**A page's last-modified day changes when its text does.** `Tools/site_dates.json` holds a hash of the text in each page's `<main>` and the day it last changed. When the text changes, the build gives the page today's date, in UTC, and the sitemap and the page's `dateModified` both use it. A change to the head, the rail, the footer or the markup around the text leaves the day alone, because what the page says stays the same. The hash is checked too, so CI fails on a page whose text changed after its last rebuild. The day comes from this file, because a CI checkout is shallow and holds a single commit.

**Search engines are told when a page changes.** Once the Pages workflow has published a push that changed `docs/sitemap.xml`, which is every push that changes what a page says, it calls `.github/workflows/indexnow.yml`. That waits until the published sitemap matches the committed one, then sends [IndexNow](https://www.indexnow.org/) every page the sitemap dates today or yesterday, so Bing and the engines that share its index fetch it again straight away. After a release it sends every page, since the pages the release branch changed may be dated days earlier. The key is the one served at the root of `benjamindehli.github.io`, which covers every address on that host. It can also be run by hand from the Actions tab.

`llms.txt` is a summary of the project for language models, in the format [llmstxt.org](https://llmstxt.org/) describes: what the instrument is, then links to each page with a line saying what is on it, then the key facts in one place. `llms-full.txt` is the whole site as Markdown in one file, for a model that would rather read everything than follow links. `robots.txt` names both, because looking for them is optional for crawlers. The facts in `llms.txt` are prose in the data file, and are worth checking when a release changes what the plugin can do. The counts and the preset list in them are filled in from the source.

The screenshots are rendered by the plugin. Its drawing runs headless, so `Tools/render_docs_images.cpp` builds the editor, plays a chord into it, gives the strips the levels the engine measured, and writes the window out with `createComponentSnapshot`. That means the pictures can be regenerated after a layout change and stay current, and it works on a headless machine.

```
cmake --build build --target overtonium_render_docs
./build/overtonium_render_docs_artefacts/Release/overtonium_render_docs out
```

Every picture starts from `Tools/docs-preset.ovtpreset`, a patch kept for the pictures alone and left out of the factory presets, so the mixer and the bar show a range of settings. The display shows it as Demo Patch. To change the pictures, load the file in the plugin, change it, and save it back over the file. That writes the window, the six-channel detail and the top bar. Then, with both bars open and C7 held under Adaptive, it writes the Tuning bar, and the Playing bar with the pedal down, the mod wheel and pressure part way up and three macros made. With the bars closed, it gives the first eight channels a different pitch and amplitude shape each, puts the resonator in Piano, picks channels 3, 5 and 6, and writes the crops the Controls page places beside its text: the PITCH MOD, AMP MOD, envelope, OUTPUT and selection rows of those eight channels, and the last two partials beside the noise channel. Then it writes the resonator's frame for Effects, and opens MACROS for the Playing page's picture of the panel. The crop positions come from `kGutterWidth`, `kStripWidth`, `TopBar::heightForWidth`, `ovt::ui::layoutRows`, `TopBar::resonatorBounds` and `MacroPanel::cardBounds`, so a taller bar or a wider strip moves the crops with it, and every crop stays on the edge of a row. A second argument scales the window. It is a real redraw at the larger size, and it is what artwork that needs the window larger than the page shows it is made from. The crops are published from a run at scale 2, `overtonium_render_docs out 2`, with the `@2x` dropped from their names: the PITCH MOD, AMP MOD, envelope, selection and OUTPUT rows, the resonator's frame and the macros panel. At the plugin's own size a few channels fill well under half the column, and the page shows each crop one image pixel to one CSS pixel. The window, the top bar, the two bars, the six-channel detail and the noise channel come from a run at scale 1.

On a machine that has yet to answer the update question, every window opens with that question showing, because the answer is stored in `Overtonium.settings` next to the presets, outside the tree. The renderer closes that dialog and leaves the question open, so the pictures show the instrument wherever they are rendered, and the settings file stays as it was.

It writes PNG, because JUCE's own encoders write PNG and JPEG. Producing the files the pages actually load is a second step with a lossless encoder:

```
cwebp -lossless out/overtonium.png -o docs/overtonium.webp
```

With Pillow, it is `save(lossless=True, quality=100, method=6)`. The `quality` setting is required. On a lossless save it sets how hard the encoder works, and every pixel is kept. At the default of 80 the window shot comes out about as large as the PNG it is meant to beat. At 100 it is about 40% smaller.

Every image then gets its metadata from `Tools/tag_images.py`, which needs exiftool:

```
python3 Tools/tag_images.py docs/overtonium.webp docs/overtonium.png
```

With no arguments it tags every image git tracks. It empties each file of metadata, keeping only its colour profile, and writes the creator, the credit, a copyright notice for the current year, the licence, Creative Commons Attribution 4.0, as the README gives it, the place as GPS and as city, region and country, and a title and description. The description is the alt text the pages give the image, so the two stay the same. An image the pages show without alt text, such as the hero background or the plugin's own logo, takes its description from a table in the script. JPEG gets EXIF, IPTC and XMP, WebP gets EXIF and XMP, PNG gets EXIF, XMP and its own text chunks, and the SVG an RDF block. The pixels are untouched. Every encoder writes a file without these, so run it after every render or encode, the cards and the hero included.

Regenerating from the same source on the same JUCE version, and tagging in the same year, gives byte-identical files. DRIFT is a random walk, but each voice reseeds from a fixed number in `prepare`, so the meters and the lamps land in the same place every run. A diff therefore means something really changed, which is what makes the pictures worth regenerating after a layout change. Upgrading JUCE is the exception. Its rasteriser can draw slightly different pixels in each version, so a JUCE update can change a few percent of the pixels by a few values each. That is invisible, but it is still a diff.

The target is built by default so that a change that breaks it fails the build at once. A renderer that quietly stops compiling gets lost. `-DOVERTONIUM_BUILD_TOOLS=OFF` skips it.

**The audio examples.** The tuning page is about things you hear, so every section on it has a clip or a pair of clips: _Just Saw_ against _Equal Saw_ and the sweep between them, STRETCH taken from a harmonic series out past a piano, one chord in equal temperament against the same chord in Werckmeister III, five notes up the keyboard with TRACK off and on, and a held chord with DRIFT off and on. The playing page has two pairs of its own: a phrase on the Glide preset with every glide at zero and as the preset sets them, and a melody over slowly swelling chords on Synth Ensemble with Legato off and on. The front page has the first two. They are rendered by the plugin, with the same switch and for the same reason:

```sh
cmake --build build --target overtonium_render_docs_audio
./build/overtonium_render_docs_audio_artefacts/Release/overtonium_render_docs_audio docs/audio
```

That command is for listening. The clips that are committed come from the Linux build job, because the job checks them exactly and another compiler, or another version of the same one, rounds some samples the other way by a step of 16-bit audio. When a change to the sound moves any clip, the job fails and keeps the clips that changed, FLAC and Ogg, as the `clips-changed` artifact of the run. Download it from the run's summary page, unpack it into `docs/audio` and commit those files. The artifact holds only the changed clips, so the Ogg files of the rest, which come out different on every render, stay as they are. A new compiler on GitHub's runner moves every clip by a step at once, and the same artifact puts that right.

The presets page also has one clip per factory preset, all fifty-eight presets playing the same spread C major chord, its notes coming in one at a time and released together. Using the same gesture on every preset is deliberate. The page is for listening down the list, and the same gesture keeps it a description. A patch that showed itself off in its own way would be advertising. The file names come from `slugOf`, which lowercases the preset's name and hyphenates it, so adding a preset adds a clip, and the preset list is the only list to keep up to date. Two more choices are deliberate. The levels are left where the presets set them, because fifty-eight clips meant to be browsed have to show truthfully which patches are quiet. Only clips meant to be compared with each other are level-matched. And every control holds still. Anything that needs a control moved, or the keyboard played across, already has its own clip on the tuning page.

Each clip is a note, a chord or a run of notes, held and released, with a short fade at both ends so every file starts and stops smoothly. TRACK needs the run: the rolloff sits at a fixed 1 kHz while the partials climb through it, so it takes several notes to hear it. A clip may sweep a control as it plays, as the TUNE and STRETCH clips do. The page says those knobs move through a range, and a pair of fixed clips shows only two points of it. The clips are mono, because both patches keep every partial in the centre and a stereo file would hold two copies of one signal. The renderer asserts this. Both clips in a pair come out at the same RMS, so they compare fairly. A louder clip would seem better.

Ogg comes first with FLAC behind it, because that is the only pair JUCE can write that covers every browser. Current versions of Safari play the Ogg, so on every browser checked so far, the Ogg is the file fetched. The FLAC stays as cheap insurance against an unchecked browser. It is also the download the page offers as the last fallback, and that has to be a file worth keeping, the lossless one. Both are lossless or near enough. FLAC is used for the fallback because it is the expensive half: across all seventy-two clips the WAVs come to 53.2 MB and the FLACs to 21.3, for the same samples. With WAVs, a repository whose packed history is 13 MB would triple in size to carry a format that exists for one browser. The `<audio>` elements have `preload="none"`, so a page with audio costs the same as a page of text until somebody presses play. Re-rendering on the same JUCE version gives a byte-identical FLAC and a different Ogg every time, because the Ogg container carries a random stream serial. Across a JUCE upgrade the FLAC changes too, while the sound stays the same: 9.0.1 builds libflac as C, where earlier versions built it as C++, and encodes differently because of it. To tell the two cases apart, compare the MD5 of the unencoded audio that FLAC stores in its own header, which stays the same when only the encoder changed. The Linux build job does that on every push: it renders the clips again and `.github/scripts/audio_clips.py` fails if any committed clip differs from what the plugin plays. That holds for the DRIFT clip too: drift is a random walk, but each voice reseeds from a fixed number in `prepare`, so the same command draws the same contour.

The pages load WebP, encoded losslessly, which is a third smaller than the PNG for a screenshot and pixel-identical to it. Lossy WebP is worse here. The panel grain is high-frequency noise, and at quality 95 the window shot comes out larger than the PNG.

One file is an exception, and it is listed here. `overtonium-674.webp` is the narrow half of the window shot's `srcset`, made by resampling the render down to 674 pixels wide. Resampling has already changed every pixel, so lossless only adds size, several times as much as quality 80. Quality barely changes the result either, because lossy compression damages the grain at every setting. Between 75 and 90 the mean error only falls from 4.5 to 3.2 of 255 while the file doubles, so it is set to 80. It is resampled with Lanczos and encoded with Pillow's default method of 4, which reproduces the published file exactly from the same render. The two hero backgrounds and the equipment photos are the other exceptions, described below. Everything else on the pages is lossless. Some images in `docs/` are read by link previews alone. They are the `og:image` files, and they use PNG and JPEG because those are the formats every social card renderer reads. `overtonium.png` and `overtonium-strips.png` are the screenshots the inner pages point to, so regenerating a screenshot means writing the PNG as well as the WebP. `overtonium-card.jpg` is the front page's card, composed at the 1200x630 every renderer expects. It is a JPEG because the window behind the wordmark is grainy enough that a PNG of it is four times the size for the same look.

**The cards are composed.** `Tools/compose_cards.py` composes all eight: the window shot at full width, centre-cropped to the frame, the wordmark over it at seven tenths of the width, and on the seven page cards a dim layer over the background and a caption under the mark. It needs masters kept outside the repository, together in one folder: the 4x render described below, cropped to the hero's band, the wordmark, which is hand-made artwork, and the seven captions as alpha mattes. The captions are DejaVu Sans at 30 px, centred on 600 with the baseline at 430, so a new one is rendered with Pillow to those numbers and saved beside the others. Every number in that script was measured from the cards it replaced, and `--check` composes the old set again from the old background to show it: they come back within 2.9 of 255, which is the JPEG's own noise and invisible.

The front page hero is layered. The window shot is a background that `object-fit: cover` crops to the frame, and the wordmark is a separate image with an alpha channel, centred over it. The stylesheet sizes the mark as a share of the frame. So the background can be cropped to any band while the name stays whole, and the mark can take a larger share of the width on a phone than on a desktop. Flattening the two would lose both.

The clear pixels of the wordmark in the sidebar, `overtonium-wordmark.webp`, are black. A browser blends the colour of clear pixels into the edges when it shrinks an image, and this one is shown at about a seventeenth of its width, so clear pixels that kept a colour came out as a smear over the letters. An image editor often keeps the last colour painted in pixels it has made clear, so clear them to black after exporting a new one. Pillow's `exact=True` keeps them that way in a lossless WebP.

The hero's background is a plain render, and the recipe is written here so that it stays one. `overtonium_render_docs <dir> 4` writes `overtonium@4x.png` at 5400x4040. The bottom 3301 rows of that are the band the hero uses, and resampling the crop with Lanczos to 2360x1445 and 1180x722 gives the two files in the `srcset`. They are lossy WebP at quality 50 and method 6, because lossless would be over 4 MB. After a re-render, measure the contrast under the hero's text against the brightest pixels under each line, since `style.css` promises 7:1 and a brighter render can break it.

The Effects page shows a photo of the equipment beside each character or CLIP machine that was recorded or measured from it, and beside each echo or reverb machine that was tuned against one. The original is a 16:9 JPEG cropped by hand, 4032x2268, kept outside the repository. Resampled with Lanczos to 1520x855 and 768x432, it gives `overtonium-photo-<name>.webp` and `overtonium-photo-<name>-768.webp`, encoded by Pillow as lossy WebP at quality 80 and method 6, without the camera's colour profile, since the photos are sRGB. A photo is mostly fine texture, so lossless would be several times the size. `<name>` is the lower-case name of the character or machine, `opamp` for Op-amp, with an echo or reverb machine named after its effect, such as `echo-tape`. A machine with more than one photo adds the part each one shows, such as `console-transformer`. `Tools/tag_images.py` titles the photo by its name. Each one sits in a `<figure class="photo">`, which keeps it to the width of the text, so a photo stays under 470 pixels tall. A photo goes after the paragraph about what it shows, with text between it and the next photo, so two photos never sit one after the other. Tag the two files after encoding, as with every image.

A screenshot with a blur and a grade over it, kept outside the repository, is fixed at the moment it was made, so it goes stale as the instrument changes. The stylesheet is what makes a plain render enough. It scales the picture by 1.26, crops it with `object-fit: cover`, lays a radial scrim over it and drifts it. So the softening that was baked into the artwork is applied at display time to whatever the current build looks like. Measured against the brightest patch under each line, a plain render has slightly more contrast than a graded one.

The stylesheet takes its palette from the instrument's, which is in `modules/dm_gui/ui/Theme.h` in dehli-musikk-plugin-core, so the page and the instrument use the same colours. One value deliberately differs. The instrument's dim text is `#77828d`, which measures 4.97 against the page background, 4.55 against a panel and 4.51 against the alternate. At worst that clears the 4.5 that WCAG AA asks for at this size by a hundredth, and it is the colour of the nav, the fact labels, the captions and the footer. The page raises it to `#838d97`, which clears the bar with a margin on every surface it appears on. Changing it in the library's `Theme.h` would change the instrument's own captions too, and put the hero wordmark, which is hand-made, out of step with the plugin.

Images wider than the column that shows them have a `srcset`. A phone lays the front page out at 364 CSS pixels, so the window shot is sent at 674 pixels where the full image is 1350. That is about a third of the bytes, on the connection least able to afford it.

**Every `<img>` has a width and a height**, so the browser reserves the space before the image arrives, and `.github/scripts/image_dimensions.py` checks that what a page declares matches the file. Getting it wrong causes exactly the layout shift those attributes exist to prevent, and it goes unreported: the page looks right to whoever tests it on a fast connection. A window that grows by a few pixels is enough to put every page out of step with its pictures.

```
python3 .github/scripts/image_dimensions.py --self-test
python3 .github/scripts/image_dimensions.py docs
```

It reads PNG, JPEG and WebP headers with its own code, so it is as cheap as the checks next to it. The attributes have to match one of the pictures the element can actually load, because declaring the largest image in a `srcset` is as correct as declaring the one in `src`. Every other entry has to have the same proportions within a percent. A percent of slack, because halving 383 gives 191.5 and a file is a whole number of pixels tall, so a resampled entry is always slightly off. It also checks that the social cards are 1200x630, which is the one thing about them the site itself would hide: browsers skip the cards, so a card of the wrong shape only shows up in someone else's link preview. It tests itself first, for the same reason `lambda_captures.py` does.
