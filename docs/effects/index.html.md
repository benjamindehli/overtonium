Page: Overtonium effects: character, echo, reverb, converter and CLIP
URL: https://benjamindehli.github.io/overtonium/effects/
Last changed: 2026-12-27

# Overtonium effects

Everything on the bar along the top of the window affects the whole instrument at once: the oscillator character every partial is built from, the wobble under the series, the resonator, the drive on the bus where the channels are summed, the echo, the reverb, the converter, and the output stage with its meter.

## The signal chain

[Diagram: The order the signal passes through. Each of the thirty-three channels runs a sine partial through its envelope and key-off stage, its tremolo, its velocity and pressure amounts, its fader and its pan. The thirty-three are summed and run through the converter, the resonator and the bus drive. The mix then passes through the wobble, the echo, the reverb, the master fader and the safety clipper before it leaves. each of the thirty-three channels sine partial n envelope and key off tremolo velocity and pressure fader pan then the mix of all of them converter rate, bits resonator 88 strings bus drive wobble echo reverb master fader clipper summed out.]

The order things happen in. Everything on a channel strip runs before the channels are mixed. On the bar, the character, STRETCH and TRACK shape every partial before the mix, and everything else on the bar runs on the mix. This is why a channel meter and the output meter disagree while a tail is ringing.

[Image: The top bar: four icon buttons in two rows, settings and macros above the buttons that open the Playing and Tuning bars, then the wordmark over the loaded preset on a fourteen-segment display, the oscillator character, the stretch, track and wobble controls, the resonator with its mode and three knobs, the echo, the reverb, and the output meter with the master fader across it, two seven-segment converter readouts reading kilohertz and bits, and the output stage reading CNSL, for Console.]

## Character

Chooses the oscillator that every partial uses, and is the first control in the group that sets up the series. All fourteen are sine oscillators. They differ in how each one fails to make a perfect sine. **Pure** is an ideal sine, purer than any real circuit produces. **Bulb** is a Wien bridge oscillator kept steady by a lamp. It stays a pure sine, but its level lags half a second behind every change of pitch, so it reacts to gestures. A vibrato is heard in the level as well as in the pitch, and a bend dips and then recovers as the lamp catches up. A steady held note sounds exactly like Pure, because the circuit's job is to hold the level steady. **Rail** is a phase-shift oscillator driven into its own supply rail. This hardens the tone with a third harmonic, and every harmonic it adds is odd. **Diode** is a triangle rounded into a sine by a pair of diodes, measured from a real diode clipper. It comes out close to a sine, its added harmonics mostly odd with the fifth the strongest, and each partial lands on a slightly different shade.

The photos on this page show the equipment a character or machine was recorded from, measured from or tuned against.

[Image: Small glass diodes with orange bodies soldered to a board of copper pads, between white and blue capacitors, with a chip in a socket behind them.]

The hand-built diode clipper Diode was measured from.

**Valve** is a sine through a measured valve stage. The valve bends as a square law from rest, which adds an octave above the partial, and its knee adds a twelfth of about the same strength. The summing bus runs the mix through the same valve, so quiet playing there gets the octave alone.

[Image: Two glass valves glowing orange in a metal chassis, the nearer one in focus with its heater lit through the gaps in its plates.]

Valves in the tonewheel organ Wheel was recorded from. Valve itself was measured from a valve overdrive pedal.

**Op-amp** is an amplifier too slow to keep up with a fast note. It is the one that changes as you play. Below a kilohertz the partials pass through as they are. Above it they lose first their corners and then everything but their slopes, which leaves a triangle. So the top of the series gets harder as it climbs while the bottom stays the same, and a chord played high sounds like a different instrument from the same chord played low.

[Image: A small eight-pin chip soldered to a green circuit board, with red, white and black wires running past it.]

An op-amp chip in an effects pedal, the kind of circuit Op-amp is modelled on.

**Wheel**, **FM**, **PD**, **6581**, **VCO**, **Combo**, **Motor** and **Coil** are measured from recordings of real instruments. **Wheel** is the tone generator of a tonewheel organ. Every pitch has its own wheel, so Wheel has seven sets of harmonics and picks one by the pitch of each partial. The low wheels have a strong second harmonic, -13 dB on the lowest C, which gets weaker up to A3 and then drops by fifteen decibels by C4. Above that the wheels are close to pure sines. The wheels also move slightly as they turn, as on the organ. Each one changes in pitch by about a cent and in level by about a tenth of a decibel once per turn of its shaft, between 16 and 31 times a second depending on the note, and the motor that drives them all moves every wheel together by about 0.9 cent at 25 Hz. A held note also carries faint tones from the wheels near it in the organ's generator: the same note one and two octaves down, and the wheels a fourth and a fifth below, 48 to 55 dB under the note. They follow the note's level and stop at C1, the organ's lowest wheel.

[Image: Brown and cream drawbars in a row above an organ's upper keyboard, one pulled out far enough to show the numbers on its stem.]

The drawbars of the tonewheel organ Wheel was recorded from.

**FM** is one operator of a frequency modulation synthesizer playing unmodulated, and **PD** is the oscillator of a phase distortion synthesizer with the distortion turned off. Both are nearly pure, with a second harmonic near -54 and -52 dB and weaker ones above it. That is about thirty decibels below Rail, so the difference from Pure is small, but it is there.

[Image: Two rows of numbered green membrane buttons on a dark synthesizer panel, labelled in gold and lilac, with diagrams of operator layouts printed above them.]

The membrane buttons of the frequency modulation synthesizer FM was recorded from.

Each note on them also carries the noise measured under the instrument's own notes, about 62 dB under the note on FM and 69 dB on PD, a second small step away from a perfect sine. It follows the notes, so the hiss stops when the notes stop. On FM most of the hiss above 6.4 kHz is a fixed part that follows only the loudest note, as on the instrument, so it hardly builds up as you add keys: five keys add about 3.6 dB of hiss up there, where the notes themselves add 7.

[Image: Cream buttons on the grey panel of a synthesizer, under blue headings for its two oscillators and the two parts that shape their waves.]

The panel of the phase distortion synthesizer PD was recorded from.

**6581** is measured from a 6581 sound chip, whose own waveforms are triangle, sawtooth, pulse and noise. It makes every waveform as a 12-bit number and turns it into a voltage with a ladder of resistors whose bits are slightly off their ideal weights. Each bit is worth about 1.95 times the one below, where an exact ladder doubles, so where many bits change at once the output steps down as the count goes up. That uneven staircase, and a slight bow after it, were measured from the chip's slow sawtooth and triangle, and the sine it would make is worked out from them. It has a second harmonic at -23 dB and a long tail of odd harmonics between -55 and -63 dB, which is the chip's grit, carried to the 32nd. Part of the bow comes after the chip's voices are mixed, so a chord on 6581 also gets faint sum and difference tones between its notes, as the chip does. It also has the chip's hiss, which stays the same however many keys you hold. The chip was recorded through [SidStation ASID](https://benjamindehli.github.io/sidstation-asid/), a plugin by the same maker that writes the chip's registers directly, so every setting reached the chip exactly as set and each voice could be recorded on its own.

[Image: A long black 28-pin chip marked 6581 on a green circuit board, among yellow and blue capacitors.]

The 6581 sound chip that 6581 was measured from.

**VCO** is an analogue voltage-controlled oscillator's sine, recorded straight from its output, and the mixer it feeds. The sine is made from a triangle, so it has a second and a third harmonic near -25 dB and weaker ones above them, the same at every pitch. The mixer was recorded driven from quiet to well past clipping. It stays clean until it reaches a rail and then stops, and its negative side reaches its rail about two and a half times sooner than its positive side. On the bus that is what VCO does when you play hard: a chord runs into the negative rail first, which adds an octave as well as a twelfth. Each note also carries the oscillator's own faint hiss, about 122 dB per hertz under the note, and each partial's pitch wanders by about a fifth of a cent, as the recorded oscillator's did, so a held chord always moves slightly.

[Image: A black waveform knob with a silver cap on a dark synthesizer panel, with a red light above it and a toggle switch beside it.]

The waveform knob of the analogue synthesizer whose oscillator VCO was recorded from.

**Combo** is the 8' footage lever of a transistor combo organ. The organ divides one oscillator down for every octave of a note, which gives a square wave, and the lever is that square through a filter. So it has only odd harmonics, and the filter stays put while the notes move, so the low notes keep more of the square: the third harmonic is -16 dB on the lowest C and -35 dB above C7. It has eight sets of harmonics and picks one by the key you play, because the organ filters each key once for all its levers, so the higher partials of a note have the tone of the organ's higher levers on that key. Its notes mix cleanly, so its bus drive is off, and it carries the organ's faint hiss, about 98 dB per hertz under the loudest note, which stays at one level as you add keys.

[Image: Red, yellow, black and white levers standing up from the glossy red panel of a combo organ, over the footage markings 16' and 8' and the word Bright.]

The levers of the transistor combo organ Combo was recorded from. Combo is its 8' lever.

**Motor** and **Coil** are the two modes of a pedal synthesizer that makes its sound with an electric motor, whose coils an inductor picks up. In Motor the coils spin, and the pitch is how fast they turn. In Coil they are driven to sing while standing still. Every note on the pedal has its own tone, and it comes back the same every time the note is played, so both were recorded on every semitone and each partial takes the tone of its own place on the key played, as if every partial were its own motor or coil. Bend and pitch modulation carry that tone smoothly. **Motor** is led by its fundamental, with a second and third harmonic between -6 and -26 dB that change from one semitone to the next. Motor's motor turns once for every three cycles of its note, so its notes also carry a tone at every third of the pitch, between the harmonics.

[Image: A spinning disc with red and grey stripes behind a window in a dark panel, above a row of white lamps with a green M lit beside them.]

The spinning motor of the pedal synthesizer Motor and Coil were recorded from.

**Coil** is a square, mostly odd harmonics, rounded off differently at every pitch, with the third harmonic at -6 dB on the low notes and about -13 dB above the middle of the keyboard. Both ring modulate every partial with the two modulators measured on the nearest note, which puts tones a fixed distance either side of every harmonic, faint on the low notes and strong on the high ones, and a slow one makes the level waver. Both carry more noise than any other character, the motor's and the coils' own, which grows as a partial goes up and follows the notes, so it stops when they stop. The pedal plays one note at a time, so both sum cleanly on the bus. They cost about twice what Pure does.

[Image: An opened small electric motor: copper windings on a slotted iron core between two dark magnets, in a brushed metal housing.]

The copper coils inside a small electric motor, the kind Coil drives to sing while standing still.

Because this is an additive instrument, these harmonics land among the partials you are already mixing, at exact multiples of the partial that made them. The rack's own spread, described below, moves the real partials off those exact ratios, and TUNE and STRETCH move them further. So the two beat against each other, and that beating is what makes a character sound like a circuit. At exact ratios they would simply add up, as a tone control's changes do. The harmonics are removed as a partial climbs, so every harmonic stays under Nyquist. A partial near the top of the range plays a plain sine, or on Motor its fundamental with the two tones under it at a third and two thirds of its pitch.

Each character is also a rack of thirty-two oscillators, one per partial. Units built to the same spec come out slightly different, so each of the five circuits puts each partial a couple of cents and a fraction of a decibel off its target. The tonewheels are all driven by one motor through gears, so Wheel keeps every partial in tune and only varies the level, by up to a decibel. FM, PD and 6581 keep every partial exactly on its pitch and level, like Pure. So does Combo, because the organ makes every octave of a note from one oscillator, and so do Motor and Coil, whose notes all held their pitch within half a cent. Only one VCO was recorded, so it takes the spread of the Op-amp circuit. The amount is fixed for each character, so you get the same rack every time you load the patch, in every host and on every machine. This is separate from DRIFT, which wanders. Partial 1 is the reference the other thirty-one were tuned against, and it stays exactly in place. So a note still lands on the key you played, and choosing a character keeps the patch at the same loudness. This spread is what makes the beating above happen even in a patch left at its exact tuning. The units also differ in how much they distort: in the five circuits, each unit is built to one of three drives, fifteen percent either side of the nominal, or five percent on Op-amp.

The button lights in the character's own colour, so you can tell which one is chosen at a glance. FM, PD and 6581 light in a colour of the instrument they were measured from: FM in the green of the synthesizer's membrane buttons, PD in the colour of the model name printed on the synthesizer, and 6581 in the blue of the startup screen of the computer the chip was made for. The others are placed as far apart from each other and from those three as they can be. Pure stays unlit, because it is the plain sine.

Character is part of the patch, so a preset can change it and saving a preset stores it. Forty-eight of the fifty-four [factory presets](https://benjamindehli.github.io/overtonium/presets/) use one, so most of what you load already uses a circuit or a recording.

## Wobble

Makes the whole instrument sound like a warped record. The pitch is bent by reading the output back through a delay line whose length keeps changing, as happens when a platter runs off-centre or a capstan slips. There is a slow warp at about once per turn of a 33 rpm disc, a faster wander on top, and now and then a sharp slip that bends hard and settles back. The slips come more often with the square of the control and grow in size in step with it, so a low setting sounds like a tired turntable and a high one like a badly failing tape transport. It comes before the echo, so the repeats carry the wobble they were recorded with.

## Resonator

The resonator is eighty-eight sympathetic strings, one for each key of a piano from A0 to C8, that resonate with what you play. Each is a Karplus-Strong string, the same kind the noise channel strikes. They are fed the sum of the thirty-three channels, and what they ring back is mixed in before the bus drive. So the drive and everything after it treat them as part of the instrument itself. It has its own frame on the top bar, after the character's. The RESONATOR button shows the mode and opens a menu of its six modes and Off, and it is lit for every mode other than Off, in a colour for each mode. The ECHO, REVERB and CLIP buttons do the same, each machine in its own colour, so the bar shows what is chosen at a glance. The knobs beside each button light in the same colour.

[Image: The resonator's frame on the top bar: the RESONATOR button lit in violet and reading PIANO, then the MIX, DECAY and DAMP knobs lit in the same colour.]

The resonator in Piano.

**Piano** works like a piano: the strings of the keys you hold are free, the rest are damped, and the sustain pedal lifts every damper. The sostenuto pedal keeps the dampers up for the keys that were down when it went down. With the sustain pedal part way down, the dampers rest lightly on the strings, so they ring for a time between a damped string's and DECAY. A held key's string is tuned to the pitch the key is sounding. The other strings wait at the pitch a key struck now would sound, which under Adaptive is the tuning their pitch class had last. They all keep their pitch through a bend, as a piano's strings do. **Open** is Piano with the sustain pedal always down: every string rings, and held keys ring the loudest. **Octave** is twelve strings from C3, always free, so every note finds something to ring with. **Series** is the tuning root's first eight harmonics from its second octave, tuned pure and always free. It works as a drone that responds to any note that falls on the root's own harmonic series. The root is set on the [Tuning](https://benjamindehli.github.io/overtonium/tuning/#root) bar or in Settings, and it stays available for Series under equal temperament too. **Fifths** is a drone of the root and the pure fifth above it in four octaves, from C2 to G5 on a root of C, always free. It follows the root as Series does. **Chord** is Piano that keeps the last chord: the strings of keys struck together stay free after you let go, so you can play a chord, let go and play a line over it while the chord rings on. A key added while the chord is down joins it, a new chord struck after letting go replaces it, and a single note leaves it be. The strings are as stiff as [STRETCH](https://benjamindehli.github.io/overtonium/tuning/#stretch) makes the partials, so their overtones are spread the same way and a stretched partial still rings its string. Each string rings back on the side of the partials that drive it, so a panned patch keeps its resonator with it, and a patch in the middle rings in the middle.

**MIX** goes from the instrument alone to the resonator alone, as on the echo and the reverb. On a held chord the level stays about the same as you turn it up. At 100 % only the resonator is left, so short notes lose their attack there. **DECAY** sets how long a free string rings, from 200 ms to 10 s. The level stays about the same at any setting. **DAMP** sets how quickly the high end dies away. A damper stops its string over 0.8 s at the bottom of the keyboard and 0.25 s at the top, or sooner if DECAY is shorter, so a released bass key leaves the short hum of a felt damper on a heavy string. A string freed only by the pedal gets much less of the signal than a held key's string, so the pedal adds a bloom under a chord and keeps its level.

The resonator is part of the patch. Metallic Piano, Space Cowboy, KarplusStrong, Tape Pluck, 8-bit Choir, Soft Trio, Pendulum, Chapel, FM Perc Piano, Coil Piano, 2MuchModulation and Rise & Fall use it, and the other factory presets have it off. With eight voices it uses about one percent of a core with the pedal up, and about five percent with every string freed by the pedal.

## Bus drive

The thirty-three channels are summed onto a bus with drive, by an amount and in a style set by the oscillator character. On most characters it saturates the way a mixing desk does, so a patch gets louder into it. It responds to level: play quietly and it is barely there, play hard and you hear it. Pure, FM, Combo, Motor and Coil sum cleanly. Bulb's bus is a lamp. It warms as the mix gets louder and turns the level down over about half a second, and the shape of the wave stays the same. PD's bus has the slight bow measured in the phase distortion synthesizer's own mix, which gives each note its second harmonic and gives a chord faint sum and difference tones between its notes, as the instrument does. The 6581's bus has the part of its chip's bow that was measured on the mix of its voices. The character alone sets it, because the amount is part of the character you choose.

## Echo

Three machines behind one button, and the button shows which one is running. **Tape** is two tape loops side by side, one for each side of the stereo picture, each driven by its own motor. Moving the time knob makes the tape speed up or slow down to the new setting, so the repeats slide in pitch on the way. The two motors wander at slightly different rates, so the left and right repeats drift a little apart, and AGE sets how far. **BBD** is a bucket brigade delay. It loses its high end because a bucket brigade is a sampler with very little filtering, and it sweeps as the clock wanders. **Digital** is a clean delay: what goes in comes back out, later and quieter, crossing to the other side on every repeat. It is the only ping-pong of the three.

[Image: The tape path of a tape echo: a loop of brown tape running past a steel guide post, between a white reel and a knurled knob, with the heads behind it.]

The tape echo that Tape was tuned against.

When the echo is off, its knobs keep their settings, but their rings go dark and only the pointer on each knob shows where it is set. The reverb and the resonator do the same when they are off.

AGE means something different on each machine. On the tape it is wear: the high end lost on every pass, how far the motor wanders, and how hard the tape saturates. On the BBD it darkens the repeats, drives the line harder so each pass grows dirtier, and raises a hiss that swells behind a chord and stays silent when nothing plays. On the digital it is bits and sample rate. Every repeat comes back through the same reduced converter, so the quiet repeats at the end of a tail sound the roughest. The tape keeps a trace of wear at its lowest setting, because a transport that held speed exactly would put the repeat back in mono, and every real transport wanders a little.

[Image: A bucket brigade delay chip in a socket on an orange circuit board, among capacitors, resistors and two white trimmers, one marked BIAS.]

A bucket brigade chip in a delay, the kind of line BBD is modelled on.

**Time follows tempo**, at the foot of the echo menu, sets the repeats to a note value timed by the host's tempo. The time knob's caption then reads BEAT, and the knob goes from 1/32 at the left end, through the dotted and triplet values, to 1/1 at the right end. Its reading names the value, such as 1/8 dotted. When the host changes tempo, the repeats slide to the new time the same way they do when you turn the knob. A host that sends no tempo leaves it at 120 BPM. The setting is part of the patch, so a preset saves it.

## Reverb

Three machines again, on the same kind of button. **Room** is a feedback delay network whose room size follows its decay time, because a long tail in a small room sounds like a spring. **Modulated plate** is a plain sheet of steel, so a hit spreads across all of it at once and the tail is dense from the start, where a room builds up in stages. Its allpass filters move further than a real plate's would, which is why the menu calls it modulated. That movement lets a long decay wash out. A still plate would repeat its own pattern. **Spring** is a tray of coiled springs. A coil carries high frequencies faster than low ones, so a hit comes back as a chirp that starts high and falls. Every bounce adds another chirp, so as a spring decays it grows quieter and also less like what you played.

[Image: Two long coiled springs stretched along the inside of a metal reverb tray, held at one end by a small transducer.]

The springs of the spring reverb that Spring was tuned against.

DECAY, DAMP and PRE mean the same on all three and are matched, so switching machines changes the character of a tail and keeps its length and loudness. On the plate, DAMP is the sheet losing its high end to the air. On the spring, it is the spring's own loss each time the signal crosses the tray.

## The converter

Shown as two seven-segment readouts under the output meter. Turning the sample rate down lowers the rate the engine runs at. The whole voice pool renders at the lower rate, which costs a fifth as much at 8 kHz, and partials above the new ceiling fold back down below it, as aliases. The rate goes down to 1 kHz. Envelopes and modulation are worked out once every 32 samples of the lower rate and follow a straight line in between, so at 1 kHz nothing changes faster than about 32 ms, and a fast attack takes that long.

Turning the bit depth down rounds the sound to fewer steps, down to 2 bits. At 1 bit only the sign is kept, as on a 1-bit converter. Every note plays at the same level whatever its volume, about as loud as a typical patch without the converter, and a tail stops once it falls 40 dB under that level.

## CLIP

Nine machines behind one button, on the finished output after the master fader, so the master fader sets how hard they are driven. The fader and the choice are both saved with the preset, so how hard a patch drives this stage is part of the patch. **Soft** is linear up to seven tenths and then rounds off, gradually and symmetrically. It is the default, and about two fifths of the factory presets use it. **Hard** is a wall at full scale: the signal passes unchanged until it reaches it. It sounds like a converter out of headroom. **Asymmetric** lets one half of the wave bend over before the other, as a single-ended stage does. Soft and Hard treat both halves the same and add odd harmonics. Asymmetric adds even ones, so it changes the sound as well as the level. **Limiter** keeps the shape of the wave. It turns the level down as the signal approaches the ceiling and lets it back up afterwards. **Fold** folds the wave back on itself, where the others flatten it. This makes far more harmonics than the others, and they move with the level, so it sounds tonal where the others crunch. These four are worked out at four times the sample rate past the point where they start to bend, so a loud high note stays clean of aliasing, and below that point the signal comes through exactly as it arrived.

**Console** is a console's mix bus, measured from a real chain at the settings it is used at: a transformer, a bus compressor and a tape stage, into the Limiter with its ceiling at -0.1 dBFS. The transformer thickens the lows as you drive it, because its core saturates on low frequencies long before high ones.

[Image: The undersides of two round metal transformers side by side, with red, green, white and black wires leading out through a grommet in each.]

Transformers in the outboard chain Console was measured from.

The compressor is 4:1 and linked, with its sidechain filtered at 120 Hz so the bass leaves its gain steady, and an automatic release that lets go fast after a short hit and slowly after a long one. The tape stage adds a steady third harmonic once it is driven, the lows first. It changes over time as well as by level, because a compressor does, and it is held at the same level as the others for a quiet signal, so choosing it keeps a patch at the same loudness.

[Image: A lit amber meter on a black rack unit, its needle resting at 0 on a scale marked dB COMPRESSION from 0 to 20, with knobs beside it.]

The meter of the bus compressor in the chain Console was measured from.

**Cassette** is a four-track cassette recorder at 9.5 cm/s with Dolby B on a normal tape, measured by recording a test signal onto it and playing it back, into the Limiter with its ceiling at -0.1 dBFS. The lows saturate first, so a bass line thickens before anything else does, and the top rolls off gently, -3.6 dB at 12 kHz. Dolby lowers the tape's hiss by about 10 dB, and on this machine its two halves are slightly mismatched, so quiet highs come back a few decibels duller while loud ones pass almost untouched. The speed wanders by about a tenth of a percent, with flutter at 68 Hz and a slow wow, so a held chord moves very slightly in pitch. The hiss plays while the notes play, rising a little under loud highs as it does on tape, and stops when they stop. It is held at the same level as the others for a quiet signal.

[Image: A clear cassette with brown tape on its two reels, sitting in the open deck of a grey cassette recorder, with a knob and part of the mixer behind it.]

The four-track cassette recorder Cassette was measured from.

**Print** is Console printed to Cassette, as the outboard chain and the deck were patched: the transformer, the compressor and the tape stage, a limiter at -0.1 dBFS, then the cassette recorder, into the Limiter at the end. From moderate levels the console's tape stage adds its steady third harmonic, where the cassette alone is still clean. At the top the compressor turns the loudest parts down before they reach the deck, and the deck still saturates the lows first. The tape hiss sits 6 dB lower than on Cassette, as it does when the outboard chain puts the music onto the tape at a better level. It is held at the same level as the others for a quiet signal.

**Preamp** is a microphone channel of a PA mixer, measured by playing a test signal into its microphone input and recording its output, into the Limiter with its ceiling at -0.1 dBFS. The tone controls are at a usual setting, the bass a little up and the treble a little more. A quiet signal picks up a little second harmonic from the first stage. Driven harder, the second stage clips one half of the wave flat while the other half rounds over, and its input capacitor charges on every peak, so a loud wave narrows into thin pulses and gets buzzier and thinner where the others get louder. After a burst loud enough to overdrive it hard, the channel goes quiet for a moment while the capacitor drains, then comes back. It runs at eight times the sample rate inside, so the hard clipping stays clean of aliasing. It is held at the same level as the others for a quiet signal.

[Image: Black knobs marked BASS and TREBLE and black faders on the green panel of a mixer, with white scales and red outlines around each control.]

The tone controls and faders of the PA mixer whose microphone channel Preamp was measured from.

Off lets the output go past full scale and reach the host unchanged. Use it when something later in the chain catches the peaks. All nine keep the output within full scale. That limit is the purpose of the stage itself, and each shape stays within it however hard it is driven. The button shortens Asymmetric to ASYM, Limiter to LIMIT, Console to CNSL, Cassette to CASS, Print to PRNT and Preamp to PRE to fit, while the menu and your host's automation lane show the full names. It sits under the meter beside the converter readouts. The converter acts on the mix as soon as the channels are summed, and the output stage acts last, after the master fader. The switch is also in the Settings menu.

With **Limiter lookahead** switched on in the Settings menu, the Limiter looks two milliseconds ahead. The gain reduction is already in place when the peak arrives, and that is what separates a true limiter from a clipper. This adds latency. A plugin whose latency changed with the preset would make the host rebuild its processing graph every time, so the latency applies to all nine machines and to the stage when it is off. Overtonium reports 126 samples at 48 kHz, about two and a half milliseconds, which your host compensates for on playback.

**It is off by default**, and the plugin then reports 30 samples: 12 for the bus stage and 18 for the clean curves of Soft, Hard, Asymmetric and Fold, which every machine pays for the same reason. Only the Limiter, Console, Cassette, Print and Preamp use the lookahead and most factory presets use another machine or Off, so with it on most patches would pay two milliseconds of latency that only those five use. The limiter works with it off too. The detector then sees a single sample, so the gain is exact and immediate and the ceiling still holds. But the gain loses its smoothing, and a gain that jumps in steps is a distortion in itself, about fifteen times as much. It is in Settings because the latency the plugin reports to your host stays fixed across presets, and the bar holds what a preset changes. If you rely on the Limiter, Console, Cassette, Print or Preamp and want them smooth, switch it on. Most hosts pick up the new figure while running, and some only when playback stops or on reload, so choose before a take.

## The output meter

Horizontal, and split into left and right. The two channels are identical until something is panned off centre, and a single summed meter would hide exactly that. It reads the finished output after master gain and the clipper. The lamps run from teal through amber to orange as they approach full scale. Each colour is fixed to its decibel position. A scale below is marked at -48, -36, -24, -12, -6 and 0 dB. Each bar holds its peak for a couple of seconds.
