Page: Overtonium, a free additive synthesizer VST3, AU and CLAP plugin
URL: https://benjamindehli.github.io/overtonium/
Last changed: 2026-12-28

# Overtonium, a 32-partial additive overtone synthesizer

32-partial overtone synthesizer

An additive synthesizer laid out like a 32-channel mixer. Every channel is one sine oscillator locked to a harmonic of the played note, and every channel has its own tuning, envelope, modulation and place in the stereo field.

- [Download](https://benjamindehli.github.io/overtonium/install/#downloads)
- [Source on GitHub](https://github.com/benjamindehli/overtonium)
- [Star the repo](https://github.com/login?return_to=%2Fbenjamindehli%2Fovertonium)
- [Follow @benjamindehli](https://github.com/login?return_to=%2Fbenjamindehli)

**Version**

1.20.0

**Downloads**

6,706

**Formats**

VST3, CLAP, Standalone, AU on macOS, LV2 on Linux

**Platforms**

macOS, Windows, Linux

**Licence**

AGPLv3

Additive synthesis usually hides its partials behind a spectrum drawing or a few macro controls. Overtonium puts all of them on the surface as faders, and gives each one the controls of a channel on a mixing desk. You shape a sound by mixing it.

[Image: The Overtonium window: a top bar of global controls above 32 channel strips and a noise channel, with the meters lit by a held chord.]

The whole instrument. Thirty-two channels, a noise channel pinned on the right, and the global controls along the top.

## What it sounds like

Eight of the fifty-eight [factory presets](https://benjamindehli.github.io/overtonium/presets/), played on an Expressive E Osmose, with the plugin's own effects as the only processing on the output. It shows the Karplus-Strong string, Adaptive tuning, and FM and ring modulation between the partials. All the other audio on this site is the plugin rendering a chord to a file. That keeps those clips accurate. The video shows how the plugin responds to playing.

[Video: Karplus-Strong, Adaptive Tuning, FM and AM in Overtonium](https://www.youtube.com/watch?v=6scfdVeF3D8)

[The presets page](https://benjamindehli.github.io/overtonium/presets/#video) has a chapter link for each of the eight, an earlier video of eleven others, and a clip of every one of the fifty-eight presets.

## The control to try first

TUNE sweeps each partial continuously between equal temperament and just intonation. At the just end, each partial sits at an exact whole-number ratio to the fundamental and the whole stack blends into one timbre. At the equal end, each partial snaps to the nearest semitone and the same stack sounds like a chord.

Two of the [factory presets](https://benjamindehli.github.io/overtonium/presets/), **Just Saw** and **Equal Saw**, differ in that one control alone. They sound completely different.

**Just Saw**

**Equal Saw**

One note each, the same patch, the same level. Only TUNE differs.

The tuning is computed. For harmonic `n` the just interval is `1200 * log2(n)` cents, the equal position is that rounded to the nearest semitone, and TUNE dials in the remainder. [The tuning system](https://benjamindehli.github.io/overtonium/tuning/) explains it in detail, along with stretch, the nine keyboard temperaments and keyboard tracking.

## Where to go next

- [**Tuning**TUNE, inharmonic stretch, eight historical temperaments, an adaptive one and Scala files on any root, and how the spectrum thins out higher up the keyboard.](https://benjamindehli.github.io/overtonium/tuning/)
- [**Controls**Every knob on a channel strip, the two-part envelope, LINK for ganging channels, the lamps and meters, and the noise channel.](https://benjamindehli.github.io/overtonium/controls/)
- [**Effects**The bar across the top: the oscillator characters, wobble, the resonator, the echo and reverb machines, the converter and CLIP on the output.](https://benjamindehli.github.io/overtonium/effects/)
- [**Playing**MPE, legato and glide, the Settings menu, automation, macros and MIDI Learn, and playing it from a controller, the computer keyboard or the on-screen keys.](https://benjamindehli.github.io/overtonium/playing/)
- [**Presets**The fifty-eight that ship, what a preset carries, and where your own are kept on each platform.](https://benjamindehli.github.io/overtonium/presets/)
- [**Install**Installers for macOS and Windows, a zip for Linux, what to do when it is missing from a host, and building from source.](https://benjamindehli.github.io/overtonium/install/)

What changed in each version, newest first, and what to know before upgrading are on [the releases page](https://benjamindehli.github.io/overtonium/releases/).

## Questions

**Which hosts does Overtonium run in?**

It comes as a VST3 and a CLAP on macOS, Windows and Linux, an Audio Unit on macOS and an LV2 on Linux, so it loads in any host that supports those formats. There is also a standalone build.

**Is Overtonium free?**

Yes. It is free of charge, and it is free software as well. It is released under the AGPLv3 because it uses JUCE, and all of the source is on GitHub.

**What is additive synthesis?**

It builds a sound by adding sine waves together, where subtractive synthesis starts from a rich waveform and filters it. Every timbre is a stack of partials at different frequencies and levels, and additive synthesis lets you control those partials directly. Overtonium gives you 32 of them, one per mixer channel.

**Can Overtonium do microtonal tunings and just intonation?**

Yes, both, and they are set separately. TUNE moves each partial between its equal-tempered position and its exact whole-number ratio. The keyboard has its own tuning: equal, just, Pythagorean, quarter-comma meantone, Werckmeister III, Vallotti, Kirnberger III or Young, on any root, at any of eleven reference pitches from 415 to 466 Hz. It can also use [Adaptive](https://benjamindehli.github.io/overtonium/tuning/#adaptive), which keeps the chord you hold in just intonation as you play, and moves a held note when the next chord needs it, or any [Scala file](https://benjamindehli.github.io/overtonium/tuning/#scala) of up to 128 notes, and it can follow an [MTS-ESP](https://benjamindehli.github.io/overtonium/tuning/#mts-esp) master.

**Does Overtonium support MPE?**

Yes. With [MPE](https://benjamindehli.github.io/overtonium/playing/#mpe) switched on, pitch bend and pressure work per note, and each of the 33 channels has its own pressure amount. An ordinary single-channel keyboard works either way.

**Can I play Overtonium from a MIDI controller?**

Yes. Right-click any control, choose [MIDI Learn](https://benjamindehli.github.io/overtonium/playing/#midi-learn) and move a knob or fader on the controller. The mapping is saved with your project and stays the same when you change preset. A [macro](https://benjamindehli.github.io/overtonium/playing/#macros) is one parameter that moves a whole row, so one controller or one automation lane can move up to 32 controls at once.

**Can I use Overtonium without a mouse?**

Yes, from the keyboard. Tab moves through every control, down a channel and on to the next, Left and Right move across the channels, F6 moves between the top bar, the bars, the mixer and the noise channel, and white corners mark the control that has the focus. Up and Down change a value, Space presses a button, and Shift+F10 opens the menu a right-click opens. Every control has a name a screen reader reads, and every one is also a host parameter. [Working the panel from the keyboard](https://benjamindehli.github.io/overtonium/controls/#keyboard) lists every key.

**Does Overtonium have portamento or glide?**

Yes, on each channel separately. Each partial slides to a new note over its own GLIDE time, so the partials can arrive one at a time. Two switches apply to every channel. One sets whether it glides always or only when you play legato, and the other whether it moves at a fixed rate or takes a fixed time. [Glide](https://benjamindehli.github.io/overtonium/playing/#glide) on the Playing page has the details.

**How much CPU does Overtonium use?**

Eight voices of 32 partials each, with every modulator running, use about 7% of one core, and sixteen voices about 14%. The effects add little, except the resonator with all its strings free, which costs about half as much as eight voices. Lowering the render rate saves a lot. At 8 kHz the whole voice pool costs a fifth as much. [The full figures](https://benjamindehli.github.io/overtonium/install/#cost) are on the install page.

## Where it came from

Overtonium is the fourth instrument in a series, and the first that computes its sound. The three before it play back recordings. The two ideas it is built on both came from sitting at a drawbar organ, and both reach beyond organs.

The first was the [Voltage Controlled Cassette Organ](https://github.com/benjamindehli/VoltageControlledCassetteOrgan), in 2023. It is a Korg CX-3 sampled through cassette tape, with every note of every drawbar recorded as its own file. The tape was the main idea: wow, flutter and random warbles gave the organ a movement like a chorus or a rotary speaker, freer than the fixed rate of a modulation effect. It was recorded to tape twice, which doubled it, and because every tape deck plays back a little differently each time, the two passes always differed slightly.

[Strykebrett](https://github.com/benjamindehli/Strykebrett) followed in October of the same year, a sampled Logan String Melody II. It has six faders where an organ has nine drawbars, each setting the level of one octave or one of the voices across a bass and a treble section, and four of them have their own envelope and their own LFO. It is a string machine, and that is what makes it useful here: the workflow still worked on a different instrument.

[EDB-Orgel](https://github.com/benjamindehli/EDB-Orgel) followed in 2024. It keeps the drawbar workflow but puts four digital synthesis types under it as the sound source.

All three gave each drawbar its own envelope and LFO, which is the first of the two ideas. A drawbar is a partial, and on an organ you move the drawbars by hand while the note sounds. Nine of them shaped separately already sound unlike an organ. Thirty-two, each with a full channel of controls, take that idea as far as it goes.

The second idea is about how the drawbars are tuned. A drawbar is a harmonic, but an organ only has the twelve notes of the keyboard to build it from, so each drawbar is tuned to the nearest one. The second, fifth and eighth are all fifths an octave apart, so holding a C puts three G's into the sound. A harmonic series works differently. Its real intervals are whole-number ratios, 2:1, 3:2, 4:3, and only the octaves land on a key. [TUNE](https://benjamindehli.github.io/overtonium/tuning/) turns that difference into a control, and computing the partials is what makes it possible. A sampled partial is stuck at the pitch it was recorded at. A computed one can sit where the organ would put it, at its exact ratio, or anywhere between.

You can hear the ancestry in the details. DRIFT is the cassette's random warble, per partial. WOBBLE is the same thing applied to the whole instrument. The tape echo's two paths, each with its own motor speed and its own random stream, are the double tracking. Its AGE control keeps a trace of wear at its lowest setting, for the same reason the two tape passes differed: a transport that held speed exactly would put the repeat back in mono, and every real transport wanders a little.

All three earlier instruments are sample libraries with a plugin wrapper, sold at [Dehli Musikk](https://store.dehlimusikk.no/). This one is free software, and its code is separate from theirs.

## How it is made

Overtonium is made from code I write myself, code written with the help of Claude, an AI model from Anthropic, graphics I draw, and recordings of instruments and circuits I own.

My background is in JavaScript. I often try out a part of the instrument first as a small web page in JavaScript, HTML and CSS, where I work fastest. Claude then helps me turn the prototype into the C++ the plugin is written in. That way I spend my time on the instrument itself, in the tools I know best. Every change is built and checked by the test suite on macOS, Windows and Linux before it is merged.

I draw most of the panel in an image editor, and Claude helps me turn the drawings into the code that paints them. The knobs are drawn from photographs of hardware I own. Some of them were first made for my earlier plugin [MaskinTrommer](https://benjamindehli.github.io/MaskinTrommer/), and are used here in darker colours.

The sound is set by ear. Many of the characters and output machines are modelled on digital and analogue instruments and equipment I own, among them Wheel, FM, PD, 6581, VCO, Combo, Motor, Coil, Diode, Valve, Console and Cassette. For each one I spend hours recording, trying settings and running test signals through the hardware. Claude helps analyse the recordings and suggests values to start from. I use those as a reference, then set and adjust everything by listening. I make every factory preset myself, without AI.

Some of that hardware I built and soldered myself. Diode uses the limiter stage of my own [Dehli Musikk Fuzz Boost Limiter](https://www.dehlimusikk.no/en/equipment/effects/dehli-musikk-fuzz-boost-limiter/) pedal. Console and Print use [a FET compressor](https://www.dehlimusikk.no/en/equipment/effects/hairball-audio-fet-rack-revision-d/) and [a VCA bus compressor](https://www.dehlimusikk.no/en/equipment/effects/diy-recording-equipment-g-bus-vca-compressor/) that I built from kits.

Much of the documentation is written with Claude's help. English is my second language, and writing documentation is the part of the work I enjoy least, so this makes it easier to write the pages and keep them up to date as the instrument changes.

What the instrument does, how it looks and how it sounds are my decisions. AI is one of the tools I use to make it, along with programming, drawing, hardware and a lot of listening.
