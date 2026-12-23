"""Everything the docs site says more than once, said once.

Tools/build_site.py reads this and writes the parts of docs/ that repeat from
page to page: each page's <head>, the header and its contents rail, the trail
above the title, the links at the foot of the page, the footer, the two card
lists and the questions on the front page. The prose in between stays in the
HTML and is edited there.

Any string here can name a count the source knows, and the generator fills it
in from the source each build:

    {presets}       the factory presets in words, "fifty-four"
    {parameters}    the host parameters in figures, "850"
    {preset_names}  every factory preset, in the order the menu lists them

The version is read from CMakeLists.txt. RELEASED is the day that version went
out, in UTC, and the release workflow rewrites the line on the tag. Everything
else here stays the same from release to release.
"""

RELEASED = "2026-12-17"

BASE = "https://benjamindehli.github.io/overtonium/"

# The Atom feed GitHub publishes of the releases, which a page that lists them
# names in its <head> so a feed reader finds it from the page address.
FEED = "https://github.com/benjamindehli/overtonium/releases.atom"

# The 404 page is served at whatever address was asked for, so a relative link
# on it resolves against that address. Its links are absolute under this
# prefix, so they resolve against the site.
ROOT_PATH = "/overtonium/"

THEME_COLOUR = "#0b0d10"

# The prose is British English, which is what a screen reader should speak it
# in and what a search engine should file it under.
LANGUAGE = "en-GB"

AUTHOR = {
    "@type": "Person",
    "@id": "https://musicbrainz.org/artist/56639e59-2bb5-40bd-9d5a-97d964298b6f",
    "name": "Benjamin Dehli",
    "url": "https://github.com/benjamindehli",
    "sameAs": ["https://www.wikidata.org/wiki/Q141757746"],
}

PUBLISHER = {
    "@type": "Organization",
    "@id": "https://www.dehlimusikk.no/",
    "name": "Dehli Musikk",
    "url": "https://www.dehlimusikk.no/",
    "sameAs": ["https://www.wikidata.org/wiki/Q141757809"],
}

# One description of the instrument, for every page that carries one. The
# structured-data job insists that blocks sharing an @id agree, and two copies
# typed by hand disagreed.
PRODUCT = {
    "@context": "https://schema.org",
    "@type": "SoftwareApplication",
    "@id": "https://www.dehlimusikk.no/products/overtonium/#product",
    "name": "Overtonium",
    "url": BASE,
    "applicationCategory": "MultimediaApplication",
    "applicationSubCategory": "Audio plugin",
    "operatingSystem": "macOS, Windows, Linux",
    "description": "An additive synthesizer laid out like a 32-channel mixer. Every channel is one sine partial locked to a harmonic of the played note, with its own tuning, envelope, modulation and pan.",
    "image": BASE + "overtonium.png",
    "screenshot": BASE + "overtonium.png",
    "isAccessibleForFree": True,
    "license": "https://www.gnu.org/licenses/agpl-3.0.html",
    "sameAs": [
        "https://www.dehlimusikk.no/products/overtonium/",
        "https://www.dehlimusikk.no/en/products/overtonium/",
        "https://www.kvraudio.com/product/overtonium-by-dehli-musikk",
        "https://github.com/benjamindehli/overtonium",
        "https://www.youtube.com/watch?v=L1oYdPxGlGA",
        "https://www.youtube.com/watch?v=6scfdVeF3D8",
        "https://www.wikidata.org/wiki/Q141757590",
    ],
    "codeRepository": "https://github.com/benjamindehli/overtonium",
    "downloadUrl": BASE + "install/#downloads",
    "installUrl": BASE + "install/#downloads",
    "programmingLanguage": "C++",
    "releaseNotes": BASE + "releases/",
    "softwareHelp": {"@type": "CreativeWork", "url": BASE + "controls/"},
    # Filled in by the generator: the version from CMakeLists, the day from
    # RELEASED.
    "softwareVersion": None,
    "datePublished": None,
    "offers": {"@type": "Offer", "price": 0, "priceCurrency": "USD"},
    "author": AUTHOR,
    "publisher": PUBLISHER,
    "featureList": [
        "32 sine partials plus a noise channel",
        "Fourteen oscillator characters: an exact sine, five analogue circuits, and eight measured from recordings of real instruments, a tonewheel organ, an FM and a phase distortion synthesizer, a 6581 sound chip, an analogue VCO, a transistor combo organ, and both modes of a pedal synthesizer driven by a motor",
        "A Karplus-Strong string in the noise channel, tuned to the note, that the noise plucks or blows into",
        "Continuous blend between equal temperament and just intonation",
        "Nine keyboard temperaments on any root, one of them adaptive, tunings loaded from Scala files, and MTS-ESP",
        "Inharmonic stretch and keyboard tracking",
        "Per-partial envelope, tremolo, pitch modulation and pan",
        "MPE, with pitch bend and pressure per note",
        "A resonator of 88 sympathetic strings that resonate with what you play and respond to the sustain pedal",
        "An echo and a reverb with three machines each, and a lo-fi converter",
        "LINK, which moves many channels with one drag: all of them, the odd or even ones, one interval, or only the channels you pick by their numbers",
        "Eight macros, each one host parameter that moves a whole row of channels",
        "MIDI Learn on every control",
        "An output stage with nine machines, including a lookahead limiter, a measured console mix bus, a measured cassette recorder and a measured microphone preamp",
        "Glide on every channel, with each partial reaching a new note over its own time",
    ],
}

# The recordings of the instrument being played, by their YouTube id. A page
# names the ones it shows in "videos", and gets a VideoObject for each. Each
# chapter runs to the start of the next, and the last to the end of the video.
VIDEOS = {}

VIDEOS["L1oYdPxGlGA"] = {
    "id": "L1oYdPxGlGA",
    "name": "Overtonium - Sound Examples",
    "description": "Eleven of the {presets} factory presets in Overtonium, played on an Expressive E Osmose, with the plugin's own effects as the only processing on the output.",
    "thumbnail": BASE + "overtonium-video.webp",
    # Google wants a time and a time zone with the date. The day is the day the
    # video went up. The time is noon in Norway, standing in for the unknown
    # minute.
    "uploaded": "2026-09-26T12:00:00+02:00",
    "seconds": 674,
    "chapters": [
        ("Synth Ensemble", 0),
        ("Metallic Piano", 124),
        ("Dream Phase", 175),
        ("FM Piano", 244),
        ("Sparkle Pad", 347),
        ("Dire Dire EP", 416),
        ("Music Box", 426),
        ("Stepped", 445),
        ("Wurli", 512),
        ("Lo-fi", 525),
        ("Nylon EP", 603),
    ],
}

VIDEOS["6scfdVeF3D8"] = {
    "id": "6scfdVeF3D8",
    "name": "Karplus-Strong, Adaptive Tuning, FM and AM in Overtonium",
    "description": "Eight of the {presets} factory presets in Overtonium, played on an Expressive E Osmose, showing the Karplus-Strong string, Adaptive tuning, and FM and ring modulation between the partials, with the plugin's own effects as the only processing on the output.",
    "thumbnail": BASE + "overtonium-video-2.webp",
    "uploaded": "2026-11-17T12:00:00+01:00",
    "seconds": 550,
    "chapters": [
        ("KarplusStrong with Adaptive tuning", 0),
        ("FM String Machine", 25),
        ("Space Cowboy", 128),
        ("Chapel", 192),
        ("FM Perc Piano", 229),
        ("8-bit Choir", 286),
        ("FM KarplusStrong", 339),
        ("Tape Pluck", 372),
    ],
}

# The questions at the foot of a page, read by search engines as an FAQPage.
# The answer is HTML, with links relative to the page it is on, and the
# structured copy is the same words with the markup taken out, so the two
# always say the same thing. These are the front page's, and the two below are
# the questions people bring to the install and presets pages, each answered
# in short with a link to the section that answers it in full.
QUESTIONS = [
    (
        "Which hosts does Overtonium run in?",
        "It comes as a VST3 and a CLAP on macOS, Windows and Linux, an Audio Unit on macOS and an LV2 on Linux, so it loads in any host that supports "
        "those formats. There is also a standalone build.",
    ),
    (
        "Is Overtonium free?",
        "Yes. It is free of charge, and it is free software as well. It is released under the AGPLv3 because it uses JUCE, and all of the "
        "source is on GitHub.",
    ),
    (
        "What is additive synthesis?",
        "It builds a sound by adding sine waves together, where subtractive synthesis starts from a rich waveform and filters it. Every timbre is a stack of partials at "
        "different frequencies and levels, and additive synthesis lets you control those partials directly. Overtonium gives you 32 of "
        "them, one per mixer channel.",
    ),
    (
        "Can Overtonium do microtonal tunings and just intonation?",
        "Yes, both, and they are set separately. TUNE moves each partial between its equal-tempered position and its exact whole-number "
        "ratio. The keyboard has its own tuning: equal, just, Pythagorean, quarter-comma meantone, Werckmeister III, Vallotti, Kirnberger III or Young, on any root, at "
        'any of eleven reference pitches from 415 to 466 Hz. It can also use <a href="tuning/#adaptive">Adaptive</a>, which keeps the chord you hold in '
        "just intonation as you play, and moves a held note when the next chord needs it, or any "
        '<a href="tuning/#scala">Scala file</a> of up to 128 notes, and it can follow an <a href="tuning/#mts-esp">MTS-ESP</a> master.',
    ),
    (
        "Does Overtonium support MPE?",
        'Yes. With <a href="playing/#mpe">MPE</a> switched on, pitch bend and pressure work per note, and each of the 33 channels has its '
        "own pressure amount. An ordinary single-channel keyboard works either way.",
    ),
    (
        "Can I play Overtonium from a MIDI controller?",
        'Yes. Right-click any control, choose <a href="playing/#midi-learn">MIDI Learn</a> and move a knob or fader on the controller. The '
        'mapping is saved with your project and stays the same when you change preset. A <a href="playing/#macros">macro</a> is one parameter that moves a whole '
        "row, so one controller or one automation lane can move up to 32 controls at once.",
    ),
    (
        "Can I use Overtonium without a mouse?",
        "Yes, from the keyboard. Tab moves through every control, down a channel and on to the next, Left and Right move across the channels, F6 moves between the "
        "top bar, the bars, the mixer and the noise channel, and white corners mark the control that has the focus. Up and Down change a value, "
        "Space presses a button, and Shift+F10 opens the menu a right-click opens. Every control has a name a screen reader reads, and every "
        'one is also a host parameter. <a href="controls/#keyboard">Working the panel from the keyboard</a> lists every key.',
    ),
    (
        "Does Overtonium have portamento or glide?",
        "Yes, on each channel separately. Each partial slides to a new note over its own GLIDE time, so the partials can arrive one at a "
        "time. Two switches apply to every channel. One sets whether it glides always or only when you play legato, and the other whether it "
        'moves at a fixed rate or takes a fixed time. <a href="playing/#glide">Glide</a> on the Playing page has the details.',
    ),
    (
        "How much CPU does Overtonium use?",
        "Eight voices of 32 partials each, with every modulator running, use about 7% of one core, and sixteen voices about 14%. The "
        "effects add little, except the resonator with all its strings free, which costs about half as much as eight voices. Lowering the "
        "render rate saves a lot. "
        "At 8 kHz the whole voice pool costs a fifth as much. "
        '<a href="install/#cost">The full figures</a> are on the install page.',
    ),
]

INSTALL_QUESTIONS = [
    (
        "Does Overtonium run on Apple Silicon?",
        "Yes. The macOS download is a universal binary, so one download covers Apple Silicon and Intel, and it is signed and notarised. "
        'It needs macOS 11.0 on Apple Silicon and macOS 10.13 on Intel. <a href="#macos">macOS</a> above has the details.',
    ),
    (
        "Why does Windows say the publisher is unknown?",
        'The Windows installer is unsigned, so SmartScreen shows that warning. Choose "More info" and then "Run anyway". The Windows zip '
        'holds the same plugins without an installer, and you can also <a href="#building">build it from source</a>.',
    ),
    (
        "Which Linux distributions does Overtonium run on?",
        "Any with glibc 2.35 or newer, which includes Ubuntu 22.04, Linux Mint 21, Debian 12, Fedora 36 and every later version of them. "
        "Put the VST3 folder in <code>~/.vst3</code>, the LV2 folder in <code>~/.lv2</code> and the CLAP file in <code>~/.clap</code>.",
    ),
    (
        "Why is Overtonium missing from my host after installing it?",
        "Logic and GarageBand look for new Audio Units only when they start, so quit and reopen them. In other hosts, check that the format "
        "the host uses was installed. Logic uses the Audio Unit and most other hosts the VST3, and the macOS installer lets you choose the "
        'formats one by one. <a href="#troubleshooting">When it is missing from a host</a> has more to try.',
    ),
]

PRESET_QUESTIONS = [
    (
        "Where does Overtonium save my presets?",
        "In <code>~/Library/Application Support/Dehli Musikk/Overtonium/Presets</code> on macOS, "
        "<code>%APPDATA%\\Dehli Musikk\\Overtonium\\Presets</code> on Windows and <code>~/.config/Dehli Musikk/Overtonium/Presets</code> on "
        "Linux. Each preset is one small XML file, so you can copy, share and edit them, and a folder in there becomes a group in the menu.",
    ),
    (
        "Does loading a preset change my tuning?",
        "No. A preset holds the patch alone. Your temperament, reference pitch, polyphony, MPE setting and the rest of the Settings menu stay as "
        'you set them. <a href="#what-a-preset-carries">What a preset carries</a> lists what is kept.',
    ),
    (
        "Can I change presets with a MIDI program change?",
        "Yes. A program change loads a factory preset by its place in the alphabetical Factory list, counting from zero. Your own presets have "
        'no numbers, because their folder can change at any time. <a href="#program-change">Switching them over MIDI</a> has the details.',
    ),
]

FOOTER_LINKS = [
    ("https://github.com/benjamindehli/overtonium", "Source"),
    ("https://github.com/benjamindehli/overtonium/blob/main/DESIGN.md", "Design notes"),
    ("https://github.com/benjamindehli/overtonium/blob/main/ARCHITECTURE.md", "Architecture"),
    ("https://github.com/benjamindehli/overtonium/blob/main/ACCESSIBILITY.md", "Accessibility"),
    ("https://github.com/benjamindehli/overtonium/issues", "Issue tracker"),
    ("https://www.kvraudio.com/product/overtonium-by-dehli-musikk", "KVR listing"),
]

# The pages, in the order the rail lists them, which is also the order the
# previous and next links at the foot of every inner page follow, so the site
# reads front to back. Per page:
#
#   path         where it lives under docs/, "" for the front page
#   nav          its name in the rail and in the trail above its title
#   title        the <title>, and what a shared link is headed with
#   description  what a search result shows, so at most about 155 characters
#   social       what a shared link shows, which has room for more
#   image        the card a shared link carries, 1200 by 630
#   image_alt    what that card shows
#   scripts      deferred, in this order
#   jsonld       the structured blocks besides the page's own, in this order:
#                website, product, faq, breadcrumbs, video. Every page also
#                gets a WebPage block tying it to the site and the product.
#   card         its card under "Where to go next" on the front page
#   card_404     its card on the page-not-found page, which lists them all
#   questions    the questions in its <dl class="qa">, with "faq" in jsonld
#   feed         True to name the releases feed in the <head>, left out otherwise
#   llms         its line in llms.txt, which may carry Markdown links
#   priority     its priority in the sitemap
#
# A page's contents rail is read from the page's own headings, so a section
# that is renamed or added is in the rail by the next build.
PAGES = [
    {
        "path": "",
        "nav": "Overview",
        "title": "Overtonium, a free additive synthesizer VST3, AU and CLAP plugin",
        "description": "A free additive synthesizer laid out like a 32-channel mixer, one sine partial per channel, with TUNE sweeping between equal and just. VST3, AU, CLAP and LV2.",
        "social": "A free additive synthesizer laid out like a 32-channel mixer. Every channel is one sine partial with its own tuning, envelope, modulation and pan, and TUNE sweeps the whole series between equal temperament and just intonation. VST3, AU, CLAP and LV2 for macOS, Windows and Linux.",
        "image": "overtonium-card.jpg",
        "image_alt": "The Overtonium wordmark over the plugin window: rows of per-partial knobs above 32 channel faders and lit meters.",
        "scripts": ["video.js", "contents.js"],
        "jsonld": ["website", "product", "faq"],
        "videos": ["6scfdVeF3D8"],
        "card": None,
        "card_404": "What Overtonium is, what it sounds like, and where it came from.",
        "questions": QUESTIONS,
        "feed": True,
        "llms": 'what the instrument is, what TUNE does, a video of [eight of the {presets} factory presets played on a keyboard](https://www.youtube.com/watch?v=6scfdVeF3D8), showing the Karplus-Strong string, Adaptive tuning, and FM and ring modulation between the partials, common questions, and the three sample instruments that came before it.',
        "priority": "1.0",
    },
    {
        "path": "tuning/",
        "nav": "Tuning",
        "title": "The Overtonium tuning system: TUNE, stretch, temperaments and Scala files",
        "description": "Hear TUNE blend every partial between equal temperament and just intonation, plus inharmonic stretch, nine temperaments, Scala files, keyboard tracking and drift.",
        "social": "Audio of TUNE blending every partial between equal temperament and just intonation, STRETCH from harmonic to beyond a piano, a chord in equal temperament against Werckmeister III, keyboard tracking thinning the partials as you play higher, and per-partial drift. There is also a diagram of where each partial falls against the semitone it snaps to.",
        "image": "overtonium-card-tuning.jpg",
        "image_alt": "The Overtonium wordmark over the plugin window, captioned Tuning.",
        "scripts": ["contents.js"],
        "jsonld": ["breadcrumbs"],
        "card": "TUNE, inharmonic stretch, eight historical temperaments, an adaptive one and Scala files on any root, and how the spectrum thins out higher up the keyboard.",
        "card_404": "TUNE, inharmonic stretch, nine temperaments, Scala files and keyboard tracking.",
        "llms": 'TUNE from equal to just, inharmonic stretch, eight historical temperaments, an adaptive one that retunes each key as it is played, and tunings loaded from Scala files, on any root, at a reference pitch from a list running 415 to 466 Hz, or the tuning of an MTS-ESP master, keyboard tracking, and per-partial drift. Includes audio of each and a diagram of where every partial falls against the semitone it snaps to.',
        "priority": "0.8",
    },
    {
        "path": "controls/",
        "nav": "Controls",
        "title": "Overtonium controls: every knob on a channel strip",
        "description": "Every control on an Overtonium channel strip: tuning, glide, envelope, modulation, velocity, keyboard, pressure, LINK, the lamps, and the noise channel's string.",
        "social": "A reference for every control on an Overtonium channel strip: the twenty-four on each of the 32 channels, the two-part envelope, per-partial velocity, keyboard and pressure, LINK for ganging the series, the lamps and meters, the gestures the panel responds to, and the noise channel.",
        "image": "overtonium-card-controls.jpg",
        "image_alt": "The Overtonium wordmark over the plugin window, captioned Controls.",
        "scripts": ["contents.js", "moved.js"],
        "jsonld": ["breadcrumbs"],
        "card": "Every knob on a channel strip, the two-part envelope, LINK for ganging channels, the lamps and meters, and the noise channel.",
        "card_404": "Every knob on a channel strip.",
        "llms": "every knob on a channel strip, the two-part envelope, per-partial velocity and pressure, LINK for ganging the 32 channels or only the ones you pick, the lamps and meters, the gestures the panel responds to, and the noise channel.",
        "priority": "0.8",
    },
    {
        "path": "effects/",
        "nav": "Effects",
        "title": "Overtonium effects: character, echo, reverb, converter and CLIP",
        "description": "Overtonium's top bar: fourteen oscillator characters, wobble, a resonator, bus drive, three echoes, three reverbs, a lo-fi converter and nine clip machines.",
        "social": "The bar across the top of Overtonium: fourteen oscillator characters that set which oscillator every partial is modelled on, a wobble across the whole series, a resonator of 88 sympathetic strings that resonate with what you play, a bus drive that responds to how hard you play, an echo and a reverb with three machines each, a lo-fi converter, and an output stage with nine clip machines including a lookahead limiter, a measured console mix bus, a measured cassette recorder and a measured microphone preamp.",
        "image": "overtonium-card-effects.jpg",
        "image_alt": "The Overtonium wordmark over the plugin window, captioned Effects.",
        "scripts": ["contents.js"],
        "jsonld": ["breadcrumbs"],
        "card": "The bar across the top: the oscillator characters, wobble, the resonator, the echo and reverb machines, the converter and CLIP on the output.",
        "card_404": "The bar: character, wobble, resonator, echo, reverb, the converter and CLIP.",
        "llms": "the bar across the top: the fourteen oscillator characters, wobble, the resonator of sympathetic strings with its Piano, Open, Octave, Series, Fifths and Chord modes, bus drive, the echo and the reverb with their three machines each, the converter, the nine CLIP machines on the output, the lookahead limiter, the console mix bus, the cassette recorder and the two printed together, the microphone preamp, the output meter, and a diagram of the order the signal passes through.",
        "priority": "0.7",
    },
    {
        "path": "playing/",
        "nav": "Playing",
        "title": "Playing Overtonium: MPE, automation, macros and MIDI Learn",
        "description": "Playing Overtonium: MPE, legato, glide on every channel, the Settings menu, automation with all {parameters} parameters, macros and MIDI Learn.",
        "social": "MPE with pitch bend and pressure per note, legato, a glide on every channel with each partial on its own time, every entry in the Settings menu, automating Overtonium from a host with all {parameters} parameters listed by name and id, eight macros that each move a whole row of channels, and MIDI Learn on every control.",
        "image": "overtonium-card-playing.jpg",
        "image_alt": "The Overtonium wordmark over the plugin window, captioned Playing.",
        "scripts": ["contents.js"],
        "jsonld": ["breadcrumbs"],
        "card": "MPE, legato and glide, the Settings menu, automation, macros and MIDI Learn, and playing it from a controller, the computer keyboard or the on-screen keys.",
        "card_404": "MPE, legato and glide, the Settings menu, automation, macros and MIDI Learn.",
        "llms": "MPE, legato with one voice or as a top line over a polyphonic accompaniment, glide with a time on every channel and the two switches that set when it glides and what the time means, every entry in the Settings menu with its default, how the {parameters} host parameters are named and why automation keeps working when a release adds more, every one of them listed with its id, range and default, macros, MIDI Learn, and playing it from the on-screen keyboard or the computer's keyboard.",
        "priority": "0.7",
    },
    {
        "path": "presets/",
        "nav": "Presets",
        "title": "Overtonium presets: the {presets} that ship, and saving your own",
        "description": "All {presets} Overtonium factory presets, each playable on the page, what a preset carries, and where your own are stored on each platform.",
        "social": "The {presets} factory presets in Overtonium, each one playable on the page, what a preset stores and what it leaves out on purpose, how a MIDI program change selects one, and where your own presets are stored on macOS, Windows and Linux.",
        "image": "overtonium-card-presets.jpg",
        "image_alt": "The Overtonium wordmark over the plugin window, captioned Presets.",
        "scripts": ["video.js", "contents.js"],
        "jsonld": ["faq", "breadcrumbs"],
        "questions": PRESET_QUESTIONS,
        "videos": ["6scfdVeF3D8", "L1oYdPxGlGA"],
        "card": "The {presets} that ship, what a preset carries, and where your own are kept on each platform.",
        "card_404": "The {presets} that ship, and where your own are kept.",
        "llms": 'the {presets} that ship, each one playable on the page, two videos of them played on a keyboard, [eight](https://www.youtube.com/watch?v=6scfdVeF3D8) and [eleven](https://www.youtube.com/watch?v=L1oYdPxGlGA) of them, with a chapter link to each, what a preset stores and what it leaves out on purpose, how a MIDI program change selects one, where user presets are kept on each platform, and how folders in that directory become groups in the menu.',
        "priority": "0.6",
    },
    {
        "path": "install/",
        "nav": "Install",
        "title": "Installing Overtonium on macOS, Windows and Linux",
        "description": "Install Overtonium on macOS, Windows or Linux, get a host to see it, check its CPU use, or build it from source.",
        "social": "How to install Overtonium: a signed and notarised universal package for macOS, an installer for Windows, and a zip for Linux, what to do when the plugin is missing from a host, how much CPU it uses, and how to build it from source.",
        "image": "overtonium-card-install.jpg",
        "image_alt": "The Overtonium wordmark over the plugin window, captioned Install.",
        "scripts": ["contents.js"],
        "jsonld": ["product", "faq", "breadcrumbs"],
        "questions": INSTALL_QUESTIONS,
        "card": "Installers for macOS and Windows, a zip for Linux, what to do when it is missing from a host, and building from source.",
        "card_404": "Downloads for macOS, Windows and Linux, and what to do when it is missing from a host.",
        "llms": 'which download to take on each platform, what to do when the plugin is missing from a host, what it costs in CPU at one, eight and sixteen voices, the opt-in update check, and building from source.',
        "priority": "0.9",
    },
    {
        "path": "releases/",
        "nav": "Releases",
        "title": "Overtonium releases: what changed in each version",
        "description": "Every Overtonium release since 1.0.0, newest first: what each one added, what it fixed, and what to know before upgrading.",
        "social": None,
        "image": "overtonium-card-releases.jpg",
        "image_alt": "The Overtonium wordmark over the plugin window, captioned Releases.",
        "scripts": ["contents.js"],
        "jsonld": ["breadcrumbs"],
        "card": None,
        "card_404": "What changed in each version, newest first.",
        "feed": True,
        "llms": 'what changed in each version since 1.0.0, newest first, with what to know before upgrading and a link to the full notes for each.',
        "priority": "0.7",
        # Each heading is "1.11.0, 7 October 2026", and the rail has room for
        # the version alone.
        "rail_before_comma": True,
    },
]

# llms.txt, in the shape llmstxt.org describes: a summary, then the pages,
# then the rest. The page entries are each page's "llms" field above.

LLMS_SUMMARY = 'A free, open source additive synthesizer plugin laid out like a 32-channel mixer. Every channel is one sine oscillator locked to a harmonic of the played note, and every channel has its own tuning, envelope, modulation and place in the stereo field. VST3, Audio Unit, CLAP, LV2 and standalone, for macOS, Windows and Linux, under the AGPLv3.'

LLMS_INTRO = [
    'The first control to try is TUNE. It moves each partial continuously between equal temperament and just intonation. At the just end a partial sits at an exact whole-number ratio with the fundamental, and the partials blend into one timbre. At the equal end each partial snaps to the nearest semitone, and the same partials sound more like a chord. The factory presets Just Saw and Equal Saw differ only in this control and sound completely different.',
    'Additive synthesizers usually hide their partials behind a spectrum drawing or a few macro controls. Overtonium shows all of them as faders and gives each one the controls of a channel on a mixing desk, so you shape a sound by mixing it.',
    'Written in C++ with JUCE 9 by Benjamin Dehli for Dehli Musikk. Hosts list it under DehliMusikk.',
]

LLMS_SOURCE = [
    ('Repository', 'https://github.com/benjamindehli/overtonium', 'the whole source, AGPLv3.'),
    ('Releases', 'https://github.com/benjamindehli/overtonium/releases', 'installers for macOS and Windows, and a zip for each platform holding the same builds loose.'),
    ('README', 'https://github.com/benjamindehli/overtonium/blob/main/README.md', 'what the instrument is, how to build it, the update check and the licensing.'),
    ('Design notes', 'https://github.com/benjamindehli/overtonium/blob/main/DESIGN.md', 'every control and how the synthesis works, with the reasoning and the measurements behind each decision. Longer than the project page.'),
    ('Architecture', 'https://github.com/benjamindehli/overtonium/blob/main/ARCHITECTURE.md', 'how the code is arranged, and which decisions the rest depends on.'),
    ('Contributing', 'https://github.com/benjamindehli/overtonium/blob/main/CONTRIBUTING.md', 'building, the two test suites, style, and how releases are made.'),
    ('Accessibility', 'https://github.com/benjamindehli/overtonium/blob/main/ACCESSIBILITY.md', 'what has been checked as well as intended, with the measurements, the known barriers, and how to report one. Every control in the plugin window can be reached and changed from the keyboard. It still awaits an evaluation by someone who relies on assistive technology.'),
]

LLMS_OPTIONAL = [
    ("The whole site", BASE + "llms-full.txt", "every page above as Markdown in one file, for reading all of it in one request."),
    ("Every parameter", BASE + "parameters.json", "all {parameters} host parameters as JSON, one per line: the id automation is stored against, the name a host shows, the range and the default. The plugin writes this file itself."),
    ('Update feed', 'https://benjamindehli.github.io/overtonium/latest.json', "the version the plugin's opt-in check reads."),
    ('Security policy', 'https://github.com/benjamindehli/overtonium/blob/main/SECURITY.md', 'what the update check sends, and how to report a vulnerability.'),
    ('KVR Audio listing', 'https://www.kvraudio.com/product/overtonium-by-dehli-musikk', "the instrument's page in the KVR plugin database, where people can rate it and compare it with other plugins."),
    ('Dehli Musikk', 'https://www.dehlimusikk.no/', 'the other instruments, most of them sample libraries.'),
]

LLMS_FACTS = [
    ('Formats', 'VST3, CLAP, Audio Unit on macOS, LV2 on Linux, and a standalone application.'),
    ('Platforms', 'macOS as a universal binary for Apple Silicon and Intel, Windows, Linux.'),
    ('Licence', 'GNU Affero General Public License v3, which follows from JUCE.'),
    ('Price', 'free of charge, and free software as well.'),
    ('Partials', "32 sine oscillators plus a noise channel, each with its own tuning, envelope, key-off envelope, tremolo, pitch modulation, drift, glide, velocity and pressure amounts, pan, mute, solo and fader. The noise channel is unpitched, so in place of pitch modulation, drift and glide it has a Karplus-Strong string tuned to the note, which the noise plucks or blows into, with STRING, DECAY, DAMP and POINT knobs. A glide time is how long that partial takes to reach a new note, so the partials can arrive one at a time. Two switches apply to every channel: whether it glides always or only legato, and whether it moves at a fixed rate or takes a fixed time. Both modulators have a waveform per channel: sine, triangle, sawtooth, reverse sawtooth, square, sample and hold, or a smooth random glide. Pitch also has a unipolar square that only bends upward. Each modulator can be switched from one per note to one shared by the whole keyboard, so a chord moves together, every key from the same starting point. There are two switches, one per modulator, called Shared by all notes in the shape button's menu and shown beside each SHAPE caption. They are off by default and saved with the patch. Wurli, Tape Pluck and Soft Trio share their tremolo, and StyloPoly and Combo Organ their vibrato. On a keyboard that senses how fast a key is released, that speed scales the level each partial's tail starts from, from double at the fastest release to half at the slowest. It is always on and read from the keyboard alone. A keyboard that reports a release speed of zero keeps each tail at its usual starting level. It reports that in one of two ways, a note-off carrying zero or a note-on with velocity zero, and both are read as an unknown speed."),
    ('Tuning', 'a continuous blend from equal temperament to just intonation, inharmonic stretch, keyboard tracking, and nine keyboard temperaments: equal, just, Pythagorean, quarter-comma meantone, Werckmeister III, Vallotti, Kirnberger III and Young, and Adaptive. Adaptive gives every pitch class five versions a comma apart and tunes the held chord with whichever versions make it purest. It does this again each time a key goes down or comes up, and slides a held note to its new version over a Retune time from instant to one second. Every chord is pure in every key, including a chord that changes into the next one note at a time. The same keys are tuned the same however they were played, and the keyboard stays within two commas. When a chord has to compromise somewhere, Adaptive keeps the compromise as small as it can. A minor seventh is the harmonic one, 7:4 above its root, unless that would put another held note out of tune with it, so a dominant seventh is 4:5:6:7.'),
    ('Oscillator character', 'one setting for all 32 partials that chooses which oscillator each of them is modelled on. Each is named after the part that gives it its sound. Pure is an exact sine. Bulb is a Wien bridge whose lamp responds slowly, so the level lags behind every pitch change and recovers over about half a second. Rail is a phase-shift oscillator driven into its own supply rail, with a third harmonic at -23 dB and odd harmonics only. Diode is a triangle rounded into a sine by a diode pair measured from a real clipper, close to a sine with mostly odd harmonics added, the fifth at -31 dB the strongest. Valve is a sine through a measured valve stage, a square law from rest, with a second harmonic at -26 dB beside a third at -24. Op-amp is an amplifier that is too slow to keep up. It leaves partials below a kilohertz as they are and turns partials above it into triangles, so the top of the series gets harder as it goes up. Wheel, FM, PD, 6581, VCO, Combo, Motor and Coil are measured from recordings of real instruments. Wheel is a tonewheel organ\'s generator, with seven sets of harmonics chosen by the pitch of each partial: a second harmonic of -13 dB on the lowest C that gets weaker up to A3, drops by 15 dB by C4, and leaves the upper wheels close to pure sines. Each wheel also moves by about a cent in pitch and a tenth of a dB in level once per turn of its shaft, 16 to 31 times a second depending on the note, and the motor moves every wheel together by 0.9 cent at 25 Hz, as measured on the organ. Each held note also carries the faint leakage of the wheels near it in the generator, measured on the organ: the same note two octaves down at -47.7 dB, a fourth down at -49.6, an octave down at -51.9 and a fifth down at -55.4, following the note\'s level and stopping at C1, the organ\'s lowest wheel. FM is one operator of a frequency modulation synthesizer playing unmodulated, and PD is a phase distortion synthesizer\'s oscillator with the distortion off. Both are nearly pure, with a second harmonic near -54 dB on FM and -52 on PD, which is 3 and 6 dB more than was measured, set by ear, and ten harmonics, where the circuits and Wheel carry five. Each note also carries the noise measured under the instrument\'s own notes, white at -105.5 dB per hertz against the note on FM and -111.5 on PD, which includes 3 dB added by ear, about 62 and 69 dB under the note in all. It follows the notes, so the hiss stops when the notes stop. On FM most of the hiss above 6.4 kHz is a fixed part that follows only the loudest note, as measured on the instrument with chords, so it hardly builds up as keys are added: five keys add about 3.6 dB there where the notes add 7. 6581 is measured from a 6581 sound chip. The chip\'s own waveforms are triangle, sawtooth, pulse and noise, so the character takes two parts of it: its 12-bit converter, whose bits are each worth about 1.95 times the one below where an exact converter\'s are worth twice, so the output falls back where many bits change at once, and a slight bow after it, both measured from the chip\'s slow sawtooth and triangle. A sine run through them gets a second harmonic at -23 dB and a long tail of odd harmonics between -55 and -63 dB, carried to the 32nd, plus the chip\'s fixed hiss, which stays at one level however many keys are down. The chip was recorded through SidStation ASID (https://benjamindehli.github.io/sidstation-asid/), a plugin by the same maker that writes the chip\'s registers directly, so every setting reached the chip as set. About 40% of the bow is on the mix, as measured from two of the chip\'s voices together, so a chord also gets faint sum and difference tones between its notes. VCO is an analogue voltage-controlled oscillator\'s sine, recorded straight from its output, and the mixer it feeds. The sine is made from a triangle, with a second and a third harmonic near -25 dB, the same at every pitch, and each note carries the oscillator\'s faint hiss, about -122 dB per hertz against the note, while each partial\'s pitch wanders by about 0.2 cents rms, as the recorded oscillator\'s did. The mixer, recorded driven from quiet to well past clipping, stays clean until it reaches a rail and then stops, and its negative side reaches its rail 2.44 times sooner than its positive side, so a chord played hard runs into it and gains an octave as well as a twelfth. Combo is the 8\' footage lever of a transistor combo organ, which divides one oscillator down for every octave of a note. That gives a square wave through a filter, so it has only odd harmonics, with the third at -16 dB on the lowest C falling to -35 dB above C7, in eight sets chosen by the key played, since the organ filters each key once for all its levers, so the higher partials of a note sound like its higher levers. It carries the organ\'s faint hiss, about -98 dB per hertz against the loudest note, 10 dB under what was measured, set by ear, which stays at one level however many keys are down. Motor and Coil are the two modes of a pedal synthesizer that makes its sound with an electric motor, whose coils an inductor picks up: in Motor they spin, and in Coil they are driven to sing while standing still. Each note on the pedal has its own tone, which comes back the same every time, so both were recorded on every semitone and each partial takes the tone of its own place on the key played, which bend and pitch modulation carry smoothly. Motor is led by its fundamental, with a second and third harmonic between -6 and -26 dB that change from one semitone to the next. Coil is a square, rounded off differently at every pitch, with the third harmonic at -6 dB on the low notes and about -13 dB above the middle of the keyboard. Motor\'s motor turns once for every three cycles of its note, so its notes also carry a tone at every third of the pitch, between the harmonics. Both ring modulate every partial with the two modulators measured on the nearest note, which puts tones a fixed distance either side of every harmonic, faint on the low notes and strong on the high ones, and a slow one makes the level waver. Both carry more noise than any other character, growing with each partial\'s pitch and following the notes. They cost about twice what Pure does. The characters are built as band-limited tables, so the shaping is done once, when a table is built, and every harmonic in a table stays under Nyquist. Each of the five circuits is a rack of 32 units, one per partial. A fixed spread, the same in every session and on every machine, puts each partial a couple of cents and a fraction of a dB off spec, from 1.5 ct and 0.1 dB for Bulb to 3 ct and 0.35 dB for Valve. Partial 1 stays exact, as the one the rest were tuned against. This is separate from DRIFT, which wanders. Wheel keeps every partial in tune, since its wheels are geared to one motor, and spreads only the level, by up to 1 dB. FM, PD, 6581, Combo, Motor and Coil keep every partial exactly on spec, like Pure, and VCO takes the Op-amp circuit\'s, since only one oscillator was recorded. Each unit of the five circuits is also built to one of three drives, 15% either side of nominal, so the channels distort by differing amounts. There are three because the drive is built into a band-limited table, and a drive per channel would need thirty-two tables per character. The character also sets how the bus behaves where the 33 channels are summed. This is separate from the tables and works on the mix as a whole. It is an amplitude-reactive drive that is barely there when you play quietly and comes in when you play hard. It is strongest on Bulb and Rail and gentlest on Diode, and Pure, FM, Combo, Motor and Coil sum cleanly. Wheel uses the triode curve, as the organ\'s own amplifier uses valves. PD\'s bus is the slight quadratic bow measured in the phase distortion synthesizer\'s mix: it gives each note its second harmonic, about -52 dB at full fader, and gives a chord sum and difference tones between its notes 6 dB above that, as the instrument does. It is set by the character alone, because how hard a summing amplifier is driven is part of the character you choose.'),
    ('Effects', "a resonator of 88 sympathetic Karplus-Strong strings between the summed channels and the bus drive, an echo with three machines, a reverb with three machines, a wobble across the whole series, and a converter that reduces render rate and bit depth. Most of the factory presets use the echo, the reverb or both, mostly the tape and the room. 60s Organ, Combo Organ and Warmed Up use the bucket brigade and the spring, FM KarplusStrong and Motorium the bucket brigade and the room, FM String Machine the bucket brigade and the plate, Shimmer, Tape Choir and 2MuchModulation the plate, Glide and 8-bit Choir the digital echo, Chapel the digital echo and the room, and Space Cowboy the digital echo and the plate. The echo is a tape loop with two motors, a bucket brigade, or a digital delay that sends every repeat to the other side. AGE means something different on each: tape wear, a slowing clock and breathing companding, or falling bits and sample rate. The reverb is a feedback delay network sized from its decay, a modulated plate that is dense from the very start, or a tray of springs whose dispersion turns every hit into a chirp that starts high and falls. Decay, damping and pre-delay mean the same on all three, and the wet levels are matched, so switching machines changes the character of a tail and keeps its length and loudness. The resonator's strings are tuned one to each piano key, A0 to C8. Piano lets the held keys' strings ring, and all of them while the sustain pedal is down. Open lets all of them ring, as if the pedal were always down. Octave rings the twelve from C3, and Series rings the tuning root's first eight harmonics, tuned pure. Fifths rings the root and the pure fifth above it in four octaves, and Chord keeps the strings of the last chord ringing after its keys come up. The strings keep their pitch through every bend. Metallic Piano, Space Cowboy, KarplusStrong, Tape Pluck, 8-bit Choir, Soft Trio, Pendulum, Chapel, FM Perc Piano, Coil Piano, 2MuchModulation and Rise & Fall use the resonator, and the other factory presets have it off."),
    ('MPE', 'pitch bend and pressure per note, with the slide axis routable to brightness or tuning.'),
    ('LINK', "makes one drag move many channels: by the same amount, tapered by distance from the channel you grabbed, or scattered apart, reaching all channels, the odd or even ones, one interval, or only the channels you pick. Cmd-click a channel's number on a Mac, or Ctrl-click on Windows and Linux, to pick it, and drag across the numbers to pick a run. Picking one switches LINK to its Selected scope. The selection is kept with the session, and Clear selection in the LINK menu empties it."),
    ('Macros', 'up to eight, each one host parameter that moves a whole row, such as every tuning knob or every decay, across all the partials, all the partials and the noise channel, the odd or even ones, one interval, or the channels you picked, either uniformly or tapering away from a chosen channel. A macro on the picked channels keeps its own copy of them, saved with the session and with user presets, so it keeps them when you pick other channels later. A macro adds an offset to the patch values, so the knobs stay where they are and a ring around each one shows where the macro has moved it. Macros let you automate a relationship across 32 channels with one lane.'),
    ('MIDI Learn', 'right-click any control, choose MIDI Learn and move a controller. It works with MPE on, the map is saved with the project and stays the same across preset changes, and eighteen controllers the instrument already uses, such as the mod wheel, the two pedals and the MPE slide, stay reserved for those uses.'),
    ('Output stage', 'the master fader drives a CLIP stage of nine machines, Soft, Hard, Asymmetric, Limiter, Fold, Console, Cassette, Print and Preamp, or Off. Console is a console\'s mix bus measured from a real chain: a transformer whose lows saturate first, a linked 4:1 bus compressor with its sidechain filtered at 120 Hz and an automatic release, and a tape stage that adds a steady third harmonic once driven, into the limiter at -0.1 dBFS, at unity for a quiet signal. Cassette is a four-track cassette recorder at 9.5 cm/s with Dolby B on a normal tape, measured by recording a test signal onto it and playing it back: the lows saturate first, the top rolls off to -3.6 dB at 12 kHz, the machine\'s Dolby lowers the hiss by about 10 dB and leaves quiet highs a few decibels duller because its two halves are slightly mismatched, the speed wanders by about 0.1% with flutter at 68 Hz, and the hiss plays while the notes play and stops when they stop, into the limiter at -0.1 dBFS. Print is the console\'s chain printed to the cassette recorder: Console, a limiter at -0.1 dBFS, then Cassette, with the tape hiss 6 dB lower than on Cassette. Preamp is a microphone channel of a PA mixer, measured by playing a test signal into its microphone input: a first stage that adds a little second harmonic, then a second stage that clips one half of the wave flat and whose input capacitor charges on every peak, so a loud wave narrows into thin pulses and the channel goes quiet for a moment after a hard burst, run at eight times the sample rate inside so it stays clean of aliasing, into the limiter at -0.1 dBFS, at unity for a quiet signal. Soft, Hard, Asymmetric and Fold are worked out at four times the sample rate past the point where they bend, so a loud high note stays clean of aliasing, which costs 18 samples of latency on every shape. With the Limiter lookahead switched on in Settings, the Limiter looks 2 ms ahead and the plugin reports 126 samples of latency at 48 kHz whichever shape is chosen, so the latency stays the same through every preset change. Lookahead is off by default. The plugin then reports 30 samples, 12 for the bus stage and 18 for the curves, and the Limiter is rougher.'),
    ('Automation', '{parameters} parameters reach the host, 44 global, 23 on each of the 32 partials, 22 on the noise channel and 6 on each of the eight macros. A per-channel parameter has its channel in its name, such as "H7 Tune" or "Noise Level". Each parameter is identified by its own id, so when a release adds parameters, existing automation still controls the same things.'),
    ('Program change', 'a MIDI program change loads a factory preset by its position in the alphabetical Factory list, counting from zero, on any channel and with MPE on. A number past the last preset leaves the current preset playing, and program changes reach the factory presets only.'),
    ('Factory presets', "{preset_names}. Forty-eight of them set an oscillator character, chosen by ear: ten on Op-amp, nine on Bulb, five each on Valve and FM, four on 6581, three each on Diode and Wheel, two each on Rail, PD and VCO, one each on Combo, Motor and Coil, and six on Pure, three of those on purpose (Init, Just Saw, Equal Saw)."),
    ('Audio examples', 'every section of the tuning page has audio, and so do glide, legato and every factory preset: Just Saw against Equal Saw and the TUNE sweep between them, a STRETCH sweep from harmonic out past a piano, one chord in equal against Werckmeister III, a run up the keyboard with tracking off and on, a held chord with drift off and on, a phrase with glide off and on, a melody over chords with Legato off and on, and all {presets} presets playing the same spread C major. They are rendered by the plugin, so they always match what it does.'),
    ('Privacy', 'the update check is the plugin\'s only network traffic. It is off by default, offered once, and runs only when switched on.'),
]

# Sections that have moved to another page. A link to one of them at its old
# address, from a search result, a forum or an old release note, is sent on to
# where it lives now by moved.js, which is written from this and from the ids
# on each new page. With scripts blocked it lands at the top of the old page.
MOVED = {"controls/": ["effects/", "playing/"]}

NOT_FOUND = {
    "file": "404.html",
    "title": "Page not found, Overtonium",
    "description": "That address leads to a missing page on the Overtonium site.",
    "image": "overtonium-card.jpg",
}
