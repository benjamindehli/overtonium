Page: Overtonium controls: every knob on a channel strip
URL: https://benjamindehli.github.io/overtonium/controls/
Last changed: 2027-01-02

# Overtonium controls

Thirty-two channel strips, a noise channel, and a bar of global controls across the top. Every strip has the same twenty-five controls. That is eight hundred of them before the bar is counted, so much of the design is about moving many of them at once.

This page covers the mixer. The bar across the top, from the oscillator character to the output stage, is covered on [Effects](https://benjamindehli.github.io/overtonium/effects/). Playing the instrument from a keyboard, a host or a controller is covered on [Playing](https://benjamindehli.github.io/overtonium/playing/).

## A channel strip

[Image: A close view of the first six channels, showing the row captions in the gutter with the pointer tool button above them and the KEYS button and the Dehli Musikk mark at their foot, and the interval colour of each channel.]

Six channels and the caption gutter. Each row is named once, on the left.

Hold the pointer over a row's name in the gutter to see what the row does. The table below says the same at more length.

| Control                         | Range                                                                                  | What it does                                                                                                                                                                                                                                                                                                                     |
| ------------------------------- | -------------------------------------------------------------------------------------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| TUNE                            | equal to just                                                                          | Where this partial sits between the tempered position and the exact ratio. The readout shows the resulting cent offset. On the six octave channels both tunings agree, so the knob leaves them in place and the readout stays at 0.0                                                                                             |
| PITCH MOD shape, rate, depth    | Eight shapes or another partial, 0.01 to 30 Hz, 0 to 1200 cents or an index of 0 to 12 | Per-partial vibrato, or another partial's wave moving this one's phase                                                                                                                                                                                                                                                           |
| DRIFT                           | 0 to 25 cents                                                                          | Smooth random pitch wander, its own stream per partial                                                                                                                                                                                                                                                                           |
| GLIDE                           | Off to 5 s                                                                             | How long this partial takes to reach a new note, so the partials can arrive one at a time. The L and T switches beside the caption, and the knob's right-click menu, set whether it glides always or only legato, and at a fixed rate or in a fixed time. See [Glide](https://benjamindehli.github.io/overtonium/playing/#glide) |
| SYNC                            | off or on                                                                              | Restarts the partial on every cycle of its note, as oscillator sync does. The G switch beside the caption makes a glide sweep the sync. See [Sync to the note](https://benjamindehli.github.io/overtonium/controls/#sync)                                                                                                        |
| ENVELOPE strike, delay, A, D, S | -100 to +100%, 0 to 5 s, 90° then 0.2 ms to 5 s, 1 ms to 20 s, 0 to 100%               | Exponential decay. The harder the key is struck, the sooner and faster STRIKE starts the partial                                                                                                                                                                                                                                 |
| KEY OFF swell, level, release   | 0 to 5 s, 0 to 100%, 1 ms to 20 s                                                      | A second envelope that runs when the key is released                                                                                                                                                                                                                                                                             |
| AMP MOD shape, rate, depth      | Seven shapes or another partial, 0.01 to 30 Hz, 0 to 100%                              | Per-partial tremolo, or another partial's wave multiplying this one                                                                                                                                                                                                                                                              |
| VELOCITY                        | -100 to +100%                                                                          | How much key velocity scales this partial. Negative inverts it. The dB switch beside the caption picks the curve                                                                                                                                                                                                                 |
| KEYBOARD                        | -200 to +200%                                                                          | How the level follows the key played. Up to 100% it tilts around middle C, and past 100% the turn moves away from middle C                                                                                                                                                                                                       |
| AFTERTOUCH                      | -100 to +100%                                                                          | How much key pressure moves this partial. Negative fades it out                                                                                                                                                                                                                                                                  |
| PAN                             | hard left to hard right                                                                | Equal power, so the level stays the same as the partial moves across the stereo field                                                                                                                                                                                                                                            |
| M and S                         |                                                                                        | Mute overrides solo. Option-click or Alt-click either one to mute or solo only that channel. Right-click either one for the same, or to clear every mute or every solo at once                                                                                                                                                   |
| LEVEL                           | -inf to 0 dB                                                                           | Fader scaled in decibels, with the meter inside its track                                                                                                                                                                                                                                                                        |

## What the modulators trace

Both per-partial modulators have a shape as well as a rate and a depth. You pick the shape from a small drawing of the wave between the two knobs. Click it to see the list by name. Pitch has eight shapes that cycle and two that play once per note, and amplitude has seven. Each channel has its own, the noise channel included, so the fifth partial can switch on and off while the fourth swells smoothly.

[Image: The PITCH MOD rows of the first eight channels, each on a different shape: sine, triangle, sawtooth, reverse sawtooth, square, square up, sample and hold, and random. Under each shape are its rate, depth, drift and glide knobs and a SYNC button. The caption gutter on the left names the rows and holds the shared switch beside shape, the tempo switch beside rate, and the L, T and G buttons.]

The first eight channels on the eight cycling pitch shapes.

| Shape                      | What it does                                                                                                                                                                           |
| -------------------------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Sine                       | The default                                                                                                                                                                            |
| Triangle                   | The same range at an even speed, which sounds more mechanical than a sine                                                                                                              |
| Sawtooth, Reverse Sawtooth | A ramp and a sudden jump back, in either direction                                                                                                                                     |
| Square                     | Two values and a jump between them. On pitch it is a trill. It comes in a bipolar form, which goes the same distance above and below the note, and a unipolar form, which only goes up |
| Sample & Hold              | A new random value each cycle, held until the next. On pitch, with the depth at full, it plays random notes anywhere within an octave above or below                                   |
| Random                     | The same random values, moving smoothly from one to the next. It is the contour DRIFT follows, at a rate you set                                                                       |
| Fall, Rise                 | An envelope that plays once per note. On pitch, the partial starts above the note, or below it, and settles onto it. On amplitude, the level falls from the fader, or rises up to it   |

**Fall and Rise are a pitch envelope.** Each starts when the note starts. DEPTH sets how far from the note the partial begins, up to an octave. RATE sets how long it takes to arrive, one period of the rate, so 2 Hz arrives in half a second. While Fall or Rise is chosen, RATE shows that time, from 33 ms to 100 s. The curve moves fast at first and slows as it arrives, like the envelope's decay. A key struck again starts the curve again, and a legato note carries it on with the envelope. Shared by all notes leaves Fall and Rise alone, since they belong to each note. A struck partial that bends into tune, a brass-like scoop from below and a falling drum all come from these.

**On amplitude, Fall and Rise are a second envelope on the level.** Fall starts at the fader and falls, and Rise starts under the fader and rises to it. DEPTH sets how far under the fader the curve ends or starts, so at 100% Fall dies away to silence and Rise swells up from it. RATE is the time it takes, as on pitch, and the curve has the same shape. The noise channel offers them too. Fall on the noise with a raised fader puts a burst at the start of a held hiss, the way a drum's head sounds before its snares settle.

**Amplitude has only one square.** A tremolo only ever lowers the level set by the fader, so it already moves in one direction, as a unipolar shape does. The one square switches across the whole depth. For the same reason, every amplitude shape starts a quarter of a cycle ahead. A note begins at full level and then dips. Starting from the middle of the cycle would leave it half attenuated.

[Image: The AMP MOD rows of the first eight channels: sine, triangle, sawtooth, reverse sawtooth, square, sample and hold, random and sine again, each over its rate and depth knobs. The caption gutter on the left holds the shared switch beside shape and the tempo switch beside rate.]

The seven amplitude shapes, so the eighth channel starts again at the sine.

**Another partial as the source.** The Channel submenu under the amplitude shapes lets a channel take its amplitude modulation from another partial. It lists every partial, its own place unavailable, then the noise channel. That partial's wave multiplies this one sample by sample, which makes the sum and the difference of their two frequencies. On A3, partial 2 following partial 1 is 440 Hz times 220 Hz, which gives 220 Hz and 660 Hz. Every partial is a whole multiple of the note, so the two new frequencies are too, and the result stays in tune. DEPTH goes from the partial's own tone alone at 0% to the product alone at 100%, which is ring modulation. In between, the tone is still there with the two new ones beside it. RATE goes dark, as on a muted channel, since the source sets the rate. The screen shows the source's number on a two-digit display, lit in the source's colour.

The source passes on its envelope, its velocity, aftertouch and KEYBOARD row, and its own AMP MOD. Its fader and its mute stay with it. A partial can be muted or pulled all the way down and still modulate, and a source with a tremolo puts that tremolo into what it rings. Along a chain, where the source follows a partial in turn, the products multiply all the way along. When the sum of the two frequencies comes near the top of the audio band, the depth fades out, so the sum stays under the top of the band and in tune. Two partials can follow each other, by AMP MOD, by PITCH MOD or both, and so can a partial and the noise channel. The ones in a loop like that play together a sample at a time, as a DX7 plays its operators, so the first of them hears the others one sample late, the least a loop can be. Round a loop, each passes on less of its own ring the deeper the other links in the loop are. With them at full depth it passes on its own wave alone, since a product fed back into itself dies away, and with any of them at zero it passes on all of it, as along a chain. A link at zero depth breaks the loop, so turning DEPTH down to zero sounds the same as choosing a shape.

The small lamp beside a channel's number lights while that channel modulates another, so the sources show across the whole mixer. Pointing at a channel lights the numbers of the channels it takes from and of the channels that take from it, each in its own colour. When it is in a loop, every channel in the loop lights in the same colour as the one you point at, since they play together as one.

**A partial as the pitch source.** The pitch shapes have the same Channel submenu. There, the other partial's wave moves this one's phase sample by sample, which is how FM synthesizers make their tones. It spreads the partial into pairs of tones either side of it, one source frequency apart. On A3, partial 2 moved by partial 1 keeps 440 Hz and gains 660 Hz and 880 Hz above it, and 220 Hz below. Every one of them is a whole multiple of the note, so the result stays in tune however deep it goes. DEPTH is then the modulation index, from 0 to 12, and the popup shows it as an index. Around 1 the tone gains a few warm pairs, and higher it turns bright and metallic, the way an index does on an FM synthesizer. RATE goes dark, and the source passes on the same things it passes on for amplitude.

The pairs reach about the index plus one source frequencies above the partial. When that would pass the top of the audio band, the index is held back, so every tone stays under the top and in tune, and a partial already near the top barely moves. A partial whose phase is moved passes its new tones on to any partial that follows it, so partials can be stacked as an FM synthesizer stacks its operators. Host automation still shows the depth in cents, a hundred to each step of the index.

**Feedback.** In the pitch shapes' Channel submenu, a partial's own place is Feedback, which moves a partial's phase by its own wave, as the feedback operator on a DX7 does. It takes the average of the partial's last two samples, which keeps a deep setting from flipping between two values every sample. The partial keeps its pitch and gains its own harmonics, so it stays in tune. As the index rises it turns from a sine towards a sawtooth, at about 1.5 it is close to one, and from about 2 it turns to noise, which grows denser up to 12. The deeper the index and the higher the partial, the further its harmonics reach. Up to where they would fold back from the top of the audio band, the index follows the knob: to about 2 on a low partial, about 1.1 on a partial at 1.8 kHz, and close to a sine on one at 10 kHz. From there it rises slowly at first and catches up with the knob at 2, so the knob changes the sound all the way up, and some of it folds back as it nears 2. Past 2 the knob goes straight through to noise at every pitch. On the lo-fi rate the knob's full index applies. Feeding back makes the wave lean to one side, which would put in an offset, so that is taken out, as the DX7's output does. Feedback passes on the same things as a partial as the source, and a partial set to feedback can be the source for others, muted or playing. The screen shows FB in the channel's own colour, the B drawn as seven bars draw it.

**The noise channel as the source.** Both Channel submenus end with **Noise**, the noise channel as it comes out of COLOUR and STRING. For amplitude, noise multiplying a partial spreads it into a band of noise around its own pitch, so a little DEPTH gives a tone some breath and full depth leaves a whistle at the partial's pitch. For pitch, noise moving the phase makes the partial rough and unsteady, and deep enough it turns to noise. Noise peaks at random, so the index is read against its level, and dark noise, which is quieter, moves it less than bright. With STRING up, the source is the string, which rings at the fundamental, so the new tones are whole multiples of the note and stay in tune, and they die away as the string does. The noise channel passes on what a partial passes on: its envelope, velocity, aftertouch, KEYBOARD row and its own AMP MOD. Its fader and mute stay with it, so it can be pulled all the way down and still be the source. The screen shows the noise trace, the mark at the head of the noise channel, in its colour.

**A partial as the noise channel's source.** The noise channel's own amplitude menu has the Channel submenu, with all 32 partials. The partial's wave then multiplies the noise, which moves the noise up around the partial's pitch. Following the fundamental, the noise pulses at the note's pitch, which gives a voiced breath or a buzz that follows the key. The noise channel keeps its own fader, envelope and pan. A partial and the noise channel can follow each other, as two partials can.

The square and stepped shapes play click-free. A partial's gain changes smoothly across each control block, so each edge takes about two thirds of a millisecond. That is short enough to sound like an edge and long enough to stay clear of a click.

LINK works on values. It moves a value across the series along a weighted curve, and a weighted curve needs numbers, where the shapes are a list of names. For shapes, the shape menu sets every channel at once. **Set every channel to this** copies the channel's own shape to all the others, and **Set every channel to** lists every shape, so all the channels can change to a new shape in one step, from any channel. Either one is a single step to undo. Their lists hold the shapes, Noise, and in the pitch menu Feedback. A single partial chosen for every channel would leave that partial following itself. Noise sets every partial to follow the noise channel, and Feedback makes every channel take it from its own partial.

**Shared by all notes** is the other entry in that menu, one for each of the two modulators. It is also the switch beside each SHAPE caption on the left of the mixer, marked with three strokes joining into one. By default each note has its own modulator. Play a chord one note at a time and you get three tremolos, each starting when its own key went down, so they move out of step. With the entry ticked, the modulator belongs to the channel. A note that arrives late joins the modulation already running, so the chord moves as one however it was played. An instrument with a single tremolo circuit behaves like this, which is why [Wurli](https://benjamindehli.github.io/overtonium/presets/), Tape Pluck and Soft Trio ship with their tremolo shared, and StyloPoly and Combo Organ with their vibrato.

Each channel keeps its own rate and shape either way. Sharing gives one modulator per channel, so a patch built on thirty-two unrelated rates still sounds the same with the switch on. The switch is part of the patch, so a preset saves it. Both switches stay off until a patch turns them on.

The switch lights when its modulator is shared, so a preset with a shared tremolo shows it on the panel as well as in the menu. There is one switch per modulator, and it applies to all thirty-three channels.

## Following the tempo

Each of the two modulators has a switch beside its RATE caption on the left of the mixer, marked with a crotchet. Lit, every channel's RATE for that modulator follows the host's tempo, and the knob picks a note value in place of a frequency. It goes from 4 bars at the left end, through 1/1, 1/2, 1/4 and their dotted and triplet values, to 1/32 at the right end. The knob's reading names the value, such as 1/4 or 1/8 dotted, and so does the parameter in the host.

The switch uses the same RATE knob and the same parameter, so turning it on and off moves no knob. A knob at the middle that reads a few hertz with the switch off reads a quarter or an eighth with it on. A macro on RATE steps through the note values. While Fall or Rise is chosen, RATE is a time that follows the tempo too, so a fall can take exactly one beat.

With **Shared by all notes** on as well, the modulator keeps in step with the song while the host plays, so a quarter-note tremolo dips on every beat wherever playback starts. Stopped, it runs freely at the same rate. A modulator that each note starts for itself keeps the rate and starts with its key. A host that sends no tempo leaves it at 120 BPM.

The switches are part of the patch, so a preset saves them. Both are off until you turn them on, and each applies to all thirty-three channels. The echo's time has a switch of its own, in the echo menu. See [Echo](https://benjamindehli.github.io/overtonium/effects/#echo).

## Sync to the note

The SYNC lamp at the foot of PITCH MOD restarts the partial's cycle every time its note starts a new one, as oscillator sync does on an analogue synthesizer. The note is the key's pitch after the temperament, pitch bend and the partial's own glide. At pure harmonic tuning every partial fits a whole number of cycles into the note's, so each restart lands where the cycle already was and SYNC changes nothing. It is heard as soon as the partial moves off its harmonic. TUNE, STRETCH, drift, pitch modulation, Fall and Rise all move the partial and leave the note alone. A synced partial then sounds on the note's harmonics, with a peak where its own pitch is, so sweeping its pitch sweeps that peak. Fall with a deep DEPTH on a synced partial gives the falling sync sound of an analogue lead.

**G**, the switch beside the SYNC caption, makes a glide sweep the sync. Off, as it starts, the note glides with the partial, so a synced partial glides in pitch and keeps its sound. On, the note is the new key at once, so a synced partial sounds the new note straight away and its glide sweeps it across that note's harmonics on the way. G applies to every channel, is saved with the patch, and is also in the right-click menu of any SYNC lamp.

A partial that takes its PITCH MOD from another channel uses DEPTH as the modulation index, and the shapes, Fall and Rise among them, are left out. Its own cycle stays at its harmonic under that modulation, so SYNC on it is heard through TUNE, STRETCH, drift, or a glide with G on. A partial that takes its AMP MOD from another channel keeps its PITCH MOD, so Fall and Rise still sweep it.

With TUNE at equal temperament, most partials sit a few cents off their harmonics, so SYNC on them pulls each one back to the note's cycle and changes the tone slightly. The six octave channels are the same either way.

Every character restarts its own wave, and Motor, whose tables span three cycles, restarts at the start of a turn, every third cycle of the note. The restart is smoothed so it folds back very little from above the top of the audio band, and the lo-fi rate leaves it unsmoothed, as it leaves everything else. A synced partial that modulates another partial passes on its synced wave, muted or not.

Click a lamp to switch it, or drag across the lamps to set every one you cross the way the first one went. A drag is one step to undo. A right-click on a lamp offers **Sync every channel** and **Sync no channel**, each one step, **Glide sweeps sync**, and MIDI Learn. Lit, the lamp glows in the warm amber every plain cap lights in. SYNC and G are saved with the patch, and SYNC is copied with a channel. Presets and sessions from before they existed load with both off.

## Velocity and pressure, per partial

Because velocity is set per partial, a soft note can have a different timbre as well as a lower level. Set the fundamental to 0% and the upper partials to 100%, and the tone gets brighter as you play harder. A struck string or bar behaves roughly like this.

Both controls go either side of zero. A positive amount makes harder or heavier playing louder. A negative amount inverts that, so the partial is loudest when you play softly. The two halves mirror each other exactly, so -50% at a given velocity matches +50% at the opposite velocity. The negative half is useful for crossfading. Give one set of partials a positive amount and another set a negative one, and the two timbres swap places across the velocity range.

**The dB switch** beside the VELOCITY caption picks how velocity becomes level, for every channel at once. Lit, each step of velocity takes the same number of decibels off. At 100% a medium note is 20 dB down and the softest note 40 dB down, and at 50% each of those is half as much. Dark is the Classic curve, which takes velocity off as a fraction of the level. Even at 100% it leaves a medium note only 6 dB down, and most of what it does happens on the softest notes, so it only starts to sound like much near the top of the knob.

Patches made before the switch existed keep Classic, so a saved project and a saved preset sound as they did. The factory presets use dB. Clicking the switch converts every channel's amount with it, so a medium note keeps its level and only the soft and loud ends move. Classic at 100% becomes about 30% on dB. Both the switch and the conversion are a single step to undo.

Aftertouch works the same way but **adds** to the fader, where velocity scales it. The two work independently. A strip with its fader all the way down is silent until you press into the key, and then it fades in. A negative amount fades an open strip out. Both channel pressure and polyphonic aftertouch are accepted, and the higher of the two is used. Pressure is smoothed over about 15 ms, so the gain moves smoothly through the steps of seven-bit MIDI.

By default the mod wheel also works as aftertouch, because most keyboards lack aftertouch and the wheel is close to hand. A wheel left at rest reads zero, so on a controller that does send pressure, the pressure alone sets the amount. To use only one or the other, choose it in the "Aftertouch from" entry in Settings. With Mod wheel, pressure of every kind is left out, polyphonic and MPE pressure included.

## Following the keyboard, per partial

KEYBOARD turns a partial down depending on which key is played, so a patch can be voiced across the keyboard the way an organ builder voices a stop: a fundamental that is weaker in the bass, bell partials only on the top keys, or the noise only in one range. It only ever turns a key down, so a partial stays at or under its fader. At zero, the default, every key plays at the fader's level.

Up to 100% either way it tilts around middle C, which always stays at the fader's level. A positive amount turns down the keys below middle C and a negative one the keys above it. At 100% the slope is 24 dB per octave. The knob is shaped so the gentle slopes get most of its travel: 50% is 6 dB per octave and 25% is 1.5.

**Past 100% the slope stays at 24 dB per octave and the turn moves** away from middle C, an octave for every 20%. A positive amount moves it up, so only the treble is left, and at 200% it is at C9, near the top of the MIDI range. A negative amount moves it down, and at -200% it is at C-1, the bottom. Turning the knob further from zero always turns more of the keyboard down, so a macro, LINK or automation moving it does more of the same all the way. A moved turn always comes with the steepest slope, which makes a near split, with a partial fading out over a few keys.

The readout under the knob gives the slope and the key the fade starts from, such as "6.0 dB/oct below C4" or "24 dB/oct above F#1". Middle C is C4.

It reads the key number, so pitch bend, TUNE, the temperament and drift leave the level alone. When a glide carries a note to a new key, the level follows the note as it slides. It also scales what AFTERTOUCH adds, so on keys the row has faded a partial out of, pressure keeps it out too. TRACK in the bar does a different job: it dulls the top of every partial alike, by frequency. KEYBOARD is set per channel and can go either way.

## The two-part envelope

Delay, attack, decay and sustain while the key is down. Releasing the key runs a small envelope of its own before the fade. The KEY OFF rows set the level the sound moves to when the key is released, and how long it takes to get there. Only then does the release run from that level down to silence.

[Diagram: The two-part envelope. While the key is down the partial waits for its delay, rises over its attack, falls over its decay and holds at its sustain. When the key comes up it moves over the swell time to the key-off level, then releases from there to silence. STRIKE moves the delay and the attack with how hard the key is struck. envelope key off key up level strike delay attack decay sustain swell release.]

The stages in order. STRIKE moves the delay and the attack with how hard the key is struck.

A key-off level above the sustain gives a release click or swell, like the sound of a damper landing or a hammer returning, and it can be louder than the held note. _Drawbar Organ_ uses it this way: the upper drawbars jump to 55% for two milliseconds as the contacts break. A level below the sustain gives the fast drop into a long tail that a piano or a struck bell has, which is probably the more common use. A key-off level of zero skips the stage and releases from the current level.

[Image: The ENVELOPE rows of the first eight channels, strike, delay, attack, decay and sustain, then the KEY OFF rows, swell, level and release, each row named once in the gutter.]

The ENVELOPE and KEY OFF rows, with STRIKE at the top over the four rows of the first part.

**How fast you release the key scales that tail**, on a keyboard that can sense release velocity. The fastest release doubles the level, the slowest halves it, and 64 leaves it unchanged. It scales the level the tail starts from. On a patch with its own key-off level it changes that level, and on a patch whose key-off level is zero it changes the sustain. It works by itself, outside the patch's knobs and parameters, because like velocity it belongs to how you play. A partial already at full level stays there on a fast release, since the envelope stops at full scale.

Most keyboards lack release velocity, and on those every tail starts at its usual level. They send either a note-off with a velocity of zero or a note-on with a velocity of zero in its place. Both are read as an unknown speed, which leaves the level as set.

The delay stage keeps a partial silent before its attack begins. Setting different delays across the series makes the spectrum build up gradually. This is how _Slow Pad_ and _Shimmer_ open up. The delay is fixed in samples at note-on, so a note already waiting keeps its timing when you move the knob.

**ATTACK goes below its shortest time.** Turned below 0.2 ms, it sets where in its cycle the partial starts. This runs from 0°, a rising zero crossing, to 90° at the bottom of the knob, which starts the partial at its peak, instantly. A zero crossing is the softest possible start. From a zero crossing, a partial takes a quarter of its period to reach its peak, and below about 500 Hz that is longer than the shortest attack. So on most of the keyboard, where the cycle starts shapes the start of a note more than the envelope does. One millisecond into an A1, a partial starting from the zero crossing is a third of the way up, one starting from 45° is nine tenths of the way up, and one starting from the peak is all the way up. This part of the knob's ring is marked with dots, and the time part with ticks, so you can see at a glance whether a knob is set in degrees or in milliseconds.

Like every row, it is set per channel, so some partials can start sharply and others softly. LINK can spread it across the series in one drag. If every partial starts at its peak at the same time, the result is a spike: for 32 partials on a falling series, the first sample is about four times the steady peak, and the output stage has to handle it. Spreading the start points across the channels keeps the sharp start and removes the spike. With phase reset off in Settings, a partial carries on from wherever its cycle was, and this part of the knob acts as the shortest attack. The noise channel is unpitched, so its ATTACK stops at 0.2 ms.

**STRIKE** is at the top of the section because it is about how hard the key is struck. The rows under it shape the envelope. It applies velocity to the two rows below it, the way the velocity row applies it to the fader. At zero it leaves both rows as set. A positive amount makes a hard note start sooner and rise faster, and makes a soft note wait and then rise slowly. A negative amount inverts this.

The two act in opposite directions on purpose, so each knob stays the limit of its own row. Velocity only ever lengthens the attack, so ATTACK is always the fastest the partial can rise. It only ever shortens the delay, so DELAY is always the latest the partial can arrive. At full amount both cover eight octaves, a range of 256 to 1. A partial set to a 2 ms attack rises in 2 ms when struck hardest and takes half a second when struck softest. A 400 ms delay stays 400 ms when struck softest and drops to under two milliseconds when struck hardest. The lengthened attack stops at five seconds, the longest the ATTACK row goes. STRIKE moves the whole row, including the part below the shortest time. A partial set to start at its peak starts there when struck hard, nearer the zero crossing when struck more lightly, and past it into a short attack when struck softest. A quarter turn is worth two octaves of attack, so at full amount the softest note turns a start at the peak into an attack of about 13 ms.

Because it is set per partial, it does more than a velocity curve for the whole instrument. Give the upper partials a strike amount and leave the fundamental at zero. A hard chord then arrives all at once and bright, while a soft one builds up, with the fundamental first and the upper partials after it.

One useful shape is the one a music box or a thumb piano has. Set the sustain to zero, so the partial decays to silence while the key is still down, and then set a key-off level that brings it back. The note stays alive after it decays to zero.

## Ganging the channels

**One button at the top of the caption column on the left** sets what a drag in the mixer does. It shows the pointer you will get: a plain arrow, an arrow with two chain links, or an arrow with a drawn contour. Click it to see the three by name. A right-click anywhere in the mixer opens the same menu.

**Link** gangs the strips: dragging any knob moves the same knob on the other strips. It works relatively. It adds an offset to each strip's current value, so a spectrum you have shaped by hand keeps its shape. The offset is always measured from the values at the start of the drag, so moving the knob back to where you started restores the strips exactly, even if some of them hit the end of their range along the way.

Which channels a drag reaches, and how the movement is shared between them, are set in the same menu, under the three tools. With Link chosen, pointing at a knob lights every knob a drag from it would move, before you click. How brightly each one lights follows the curve.

**Draw** is the third tool. Dragging across the faders sets each channel you pass over to the pointer's height, so you can draw a spectrum in one stroke. Holding shift does the same whatever tool is chosen, and the button shows the contour while the key is down. Either way, the button shows what a drag would do.

Drawing and Link do two different jobs. Link shares one relative move across the channels by a rule, and drawing sets absolute values freehand. Channels the pointer skips over between one moment and the next are filled in, so a fast drag fills every channel it crosses, and the whole stroke is a single undo step. Drawing works on the faders only, because a fader's value is its height, and a knob's value is an angle.

While drawing is armed, every fader lights in the same accent colour as the button, so you can see what the next drag would reach before you click, the same way Link previews its knobs. The pointer becomes a pencil. If you hold shift with another tool chosen, the button shows the pencil while the key is down and goes back to your tool when you let go.

| Scope          | Reaches                                                                                                              |
| -------------- | -------------------------------------------------------------------------------------------------------------------- |
| All            | every partial                                                                                                        |
| Same interval  | only the strips sharing the interval class of the one you grab, so you can move just the fifths, or just the octaves |
| Odd harmonics  | 1, 3, 5 and so on, the half of the series that sounds hollow                                                         |
| Even harmonics | 2, 4, 6 and so on                                                                                                    |
| Selected       | the channels you picked by their numbers, whichever they are                                                         |

To move any set of channels you choose, pick them. Cmd-click a channel's number on a Mac, or Ctrl-click on Windows and Linux, to pick it or put it back, and drag across the numbers to do the same to every channel you cross. A drag that starts on a picked channel takes channels away. Picked channels show a short bar under their number, and picking one switches to Link with the Selected scope, so the next drag moves only those channels. The selection is kept with your session, and Clear selection in the Link menu empties it.

[Image: The tops of the first eight channels with channels 3, 5 and 6 picked, each with a short bar under its number. The tool button above the gutter is lit and shows the pointer with a chain link, for Link. Under the numbers are the TUNE knobs and the cents readouts.]

Channels 3, 5 and 6 picked, which switched the tool to Link.

| Curve               | How the drag is shared out                                                                                                   |
| ------------------- | ---------------------------------------------------------------------------------------------------------------------------- |
| Uniform             | every selected strip moves by the same amount                                                                                |
| Taper from the grab | a strip moves less the further along the series it sits from the one you grabbed                                             |
| Spread / gather     | dragging up spreads the strips apart in random directions, dragging down pulls them together onto the strip you are dragging |

Taper is centred on the strip you grabbed, which always moves by the full amount of the drag, because the knob under the mouse has to follow the mouse. From there, each strip's share falls off in a straight line with distance, reaching zero thirty-one channels away.

So the channel you grab sets the shape. Grab channel 1 and the movement tilts down across the full width of the mixer, from the full amount to zero. Grab channel 32 and it tilts up. Grab channel 10 and the curve peaks at that channel and falls away on both sides, to 0.71 at channel 1 and 0.29 at channel 32. Distance is measured against the full width, so the reach is the same wherever you grab. Scaling it to the nearer end would make a grab on channel 2 drop channel 1 to zero in a single step.

LINK gangs the 32 partials only, the channels with tuning, pitch modulation and drift.

## Working the panel

**Double-clicking a knob resets it to its default**, which is that control's own default. On the faders it is 0 dB for partial 1, falling to about -18 dB for partial 8, and off for the partials above it and for the noise.

**Undo and redo** matter more here than on a smaller instrument, because one LINK drag moves the same knob on all 32 channels. Undo takes it back. The other way back is to reload the preset. Each step is a whole gesture, so that drag is undone in one step. Cmd-Z and Cmd-Shift-Z, or Ctrl with the same keys on other systems, work when the host passes them on. Many hosts keep those keys for their own undo. Both are also near the top of the Settings menu, and that always works. Loading a session starts with an empty undo history.

**Hovering over a strip** shows the partial it belongs to: the harmonic number, the interval that harmonic makes with the fundamental, how many semitones above the played note its tempered position is, and how far the exact ratio is from that in cents. It is that channel's row in [the table of the series](https://benjamindehli.github.io/overtonium/tuning/), shown in the mixer. The mute and solo buttons show which harmonic they would silence.

**Right-clicking anywhere in the mixer** opens the LINK menu. On the mute and solo buttons, a right-click offers to mute or solo only that channel, or to clear every mute or every solo at once.

**Right-clicking a channel's number** adds Copy and Paste for that channel at the top of the menu. A copy holds every setting on the strip except mute and solo, and Paste sets another channel to it in one step to undo. With channels picked, Paste to selected channels sets all of them at once. A channel that modulates itself is copied as feedback, so it pastes as feedback on the new channel. The copy goes on the clipboard as text, so it pastes into another Overtonium too. The noise channel has its own set of controls, so Copy and Paste cover the 32 partials.

**Option-click or Alt-click** on M or S mutes or solos only that channel, and turns the switch off on every other channel, the noise channel included. Doing it again on the channel that is already alone turns it off, so the same click goes in and out of hearing one partial. Either way it is a single step to undo.

### From the keyboard

**Every control can be reached and changed from the keyboard.** In the mixer, Tab runs down a channel from TUNE to the fader and the mute and solo buttons, then on to the top of the next channel, so a channel reads from top to bottom. Elsewhere it reads along each line and then down, and the top bar one group at a time. Past the last control of an area, Tab goes on to the next area. The rows and the mixer scroll to show the control that has the focus, and white corners mark it while the keyboard is in use. A click puts the corners away.

| Keys                 | On                                      | Do                                                                                                                                                                                                     |
| -------------------- | --------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| Tab, Shift+Tab       | any control                             | move to the next or the previous control, and on into the next or the previous area at either end of one                                                                                               |
| Left, Right          | any control                             | move to the control beside it on the same row, in the mixer the same row on the channel beside it                                                                                                      |
| F6, Shift+F6         | anywhere                                | move to the next or the previous area: the top bar, the Playing and Tuning bars, the caption gutter, the mixer, the noise channel and the keyboard bar. Each area goes back to the control it last had |
| Up, Down             | a knob or fader                         | move it a hundredth of its travel                                                                                                                                                                      |
| Shift+Up, Shift+Down | a knob or fader                         | move it a thousandth of its travel                                                                                                                                                                     |
| Page Up, Page Down   | a knob or fader                         | move it a tenth of its travel                                                                                                                                                                          |
| Home, End            | a knob or fader                         | set it to its lowest or highest value                                                                                                                                                                  |
| Delete, Backspace    | a knob or fader                         | set it to its default, as a double-click does                                                                                                                                                          |
| Space, Enter         | a switch or a button                    | press it                                                                                                                                                                                               |
| Space, Enter         | a shape screen or a display with a list | open its menu                                                                                                                                                                                          |
| Shift+F10            | any control                             | open the menu a right-click opens, beside the control. In a channel it also has Copy and Paste for that channel                                                                                        |
| Escape               | MACROS                                  | close it, and put the focus back on the control that opened it                                                                                                                                         |

**A key changes a value as a drag does.** The step is a share of the travel, so a knob such as a time or a rate moves as evenly from the keys as under the pointer. A control with a few fixed settings moves one setting at a time. The reading shows beside the control, and a screen reader reads it out. Each press is one step to undo and one gesture for the host, and a key held down is one step for as long as it repeats. LINK and the selected channels carry a key's change across the mixer as they carry a drag.

**Menus and MACROS work from the keyboard too.** In an open menu the arrows move, Enter chooses and Escape closes it, and the focus goes back to the control. MACROS opened from the keyboard takes the focus to its first control, and Tab and F6 stay inside it until it closes.

**A host chooses which keys reach the window**, as with undo above. In the standalone the letter keys play notes, as described in [Playing](https://benjamindehli.github.io/overtonium/playing/#computer-keyboard), and none of the keys above is one of them. Folding a section, picking channels for Selected, drawing across the faders, and the keys and wheels on the keyboard bar still need a pointer.

## Reading the mixer

### The two readouts

Each channel shows two figures: the cents set by its tuning knob and the level of its fader. Both are drawn as seven-segment displays, so a number the instrument reports looks different from a number you typed. Two of the readings are letters. A partial left in equal temperament reads **Et**, and a fader all the way down reads **-inF**. The fundamental and the octaves read **0.0**, because their just interval is the note itself. As on a real display, each has a fixed row of cells whose segments are either lit or unlit, so the figures are always the same size.

### Lamps on the rules

Each of the rules that divide a strip into groups has a lamp. It shows what the group below it is doing to this partial at that moment.

| Rule      | Shows                                                                                                                                                                                                              |
| --------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| PITCH MOD | a needle on a track, flat to the left and sharp to the right, showing where modulation, drift and any glide still in progress have put the partial                                                                 |
| ENVELOPE  | how far up its envelope the partial is, while the key is down                                                                                                                                                      |
| KEY OFF   | the same, once the key is up and the key-off stage has taken over                                                                                                                                                  |
| AMP MOD   | how far the tremolo has lowered the level, so it pulses at the tremolo's rate and swings further at greater depth. With a partial as the source, how deep the modulation goes                                      |
| OUTPUT    | one long lamp in three parts, one for each row below it: V shows how much of the partial velocity has left, K how much the keyboard row has left on the key being played, and A what pressure on the key is adding |

The lamps read the voice pool, so they show what a note is doing, and they go still when the notes stop. They follow the loudest voice on that partial, the same one the meter follows. The output rule has one long lamp in three parts, one for each row below it and in the same order, lettered V, K and A. Each letter glows in the channel's colour as far as its part is lit. VELOCITY can only reduce the level, so its lamp shows what the row leaves: full when velocity has left the partial at full level, dark when it has taken all of it, and full at every velocity when the knob is at the centre. KEYBOARD reads the same way, for the key being played, and follows a glide across. AFTERTOUCH adds level, so its lamp is dark at rest and lights up as you press into the key, whichever direction that row is set to push. The needle's scale is fixed and the same on every strip, so you can compare two channels by eye. Full deflection is 225 cents. That covers a vibrato and a drift at full depth. The depth knob reaches further. A square set to jump an octave pushes the needle to the end of its track, and so does a wide glide until it is within a couple of semitones of its note. With a scale wide enough for an octave, an ordinary vibrato would leave the needle standing still.

### Meters

Each channel meters the actual output of its partial, on a decibel scale down to -48 dB. The envelope, tremolo, velocity, aftertouch and mute or solo all show in it, and you can watch the spectrum change as a note decays. The meter fills the fader's own track, and the fader cap is drawn as translucent glass so the meter shows through it. It shows the loudest instance of the partial across the sounding voices, so it shows the shape of the patch. A sum would hit the top as soon as you play a chord. On the noise channel with STRING up, it also shows the string ringing after the noise that struck it has died away.

[Image: The OUTPUT rows of the first eight channels with a chord sounding: the V, K and A lamps on the rule, the velocity row with its dB button, keyboard, aftertouch and pan, the mute and solo buttons, and the faders, each with its meter lit through the glass of the cap and a level readout under it. The KEYS button and the Dehli Musikk mark sit in the gutter.]

The output rows and the faders. Each meter fills the track behind its fader.

### Colour and hover

Channels are coloured by interval class, in chromatic order along a narrow range from blue at the octave, through magenta and red, to yellow at the major seventh, so you can pick out octaves, fifths and thirds while you scroll. The range is narrow on purpose, so 32 channels look like one family, and the colours stay clear of the green and cyan of the global controls. Pointing at a knob highlights its row across the whole mixer and marks its channel, so the control where the two meet is the one a drag would move.

### Silenced channels

A channel silenced by its mute or by another channel's solo turns its lights off. Its knob rings, both readouts and the macro columns beside its fader go dark, and its waveform screens switch off. The pointer on each knob and the fader cap still show where they are set, and M and S stay lit, since one of them is usually what silenced it.

A silenced channel that still modulates one you can hear, directly or along a chain, keeps its knobs, its tuning readout and its waveform screens lit, since its settings still change the sound. Only its fader and its level readout go dark, since only its own output is off. Only a link with some depth counts.

### Folding the mixer down

Clicking a section heading in the caption gutter folds that group of rows away on every channel at once. Clicking that section's rule on any strip does the same, so you can fold from where you are working and keep your place. Pointing at a rule shows the same hand pointer as a heading and lights that section's caption and its disclosure mark, so you can see what the click would fold before you click. The window shrinks by exactly the height of those rows. Pitch modulation, envelope, key off, amp mod and output can each be folded. The tuning at the top and the faders at the bottom always stay. A folded heading keeps its activity lamp, so a hidden group still shows whether it is doing anything. The fold state is saved with the session.

## The noise channel

A noise channel, marked with a noise trace where the others have a number, sits on the right, after the series. It has the same envelope, tremolo, velocity, keyboard, aftertouch, pan, mute, solo, level and meter as a partial, and takes part in solo alongside them. It stands outside the harmonic series, so COLOUR and a string take the place of tuning, pitch modulation and drift. It can be the source of a partial's amplitude or pitch modulation, and a partial can be the source of its amplitude modulation. See [the modulators](https://benjamindehli.github.io/overtonium/controls/#modulators).

COLOUR tilts the noise from a dark rumble at one end, through flat in the middle, to a bright hiss at the other. The middle is fully flat. Each voice runs its own noise stream, so a chord layers eight different streams.

**A string** sits under COLOUR, where a partial's pitch modulation would be, for the noise to strike. It is a Karplus-Strong string: a delay line one period of the note long, fed back through a gentle low-pass filter, so a burst of noise sent into it comes out as a plucked note that loses its high frequencies first. It is tuned to the note and follows the pitch wheel and Adaptive like the fundamental does. The noise strikes it after COLOUR and the envelope have shaped the noise, so a darker colour strikes it more softly. STRING crossfades from the noise alone to the string alone. DECAY sets how long the string rings while the key is down, DAMP how quickly it loses its high frequencies, and POINT where along the string the noise strikes. POINT runs from near the end, which keeps every harmonic, to the middle, which removes the even ones. GLIDE sets how long the string takes to reach a new note, as a partial's GLIDE does, with the same L and T switches, and the channel's KEYBOARD row follows the same glide.

The envelope sets how the string is played. A noise envelope a few milliseconds long plucks the string and lets it ring, like the start of a harpsichord note, or of a guitar note under the organ. A noise held on a short, dark string blows into it, which gives a pitched breath. When the key is released, the channel's RELEASE damps the string. At the top of the keyboard, where the string is too short to tune, it fades back to plain noise. COLOUR and the string's five knobs belong only to the noise channel, so the row highlight stays off when you point at them. The [Space Cowboy](https://benjamindehli.github.io/overtonium/presets/#what-ships) preset plucks it for its tremolo guitar, and KarplusStrong strikes it beside a lone fundamental.

[Image: Partials 31 and 32 beside the noise channel, from their tops to their faders. Where the partials have a number, a TUNE knob, a cents readout and the pitch modulation rows, the noise channel has a noise trace, the COLOUR knob and the string's STRING, DECAY, DAMP, POINT and GLIDE knobs. Every row from the envelope down is the same on all three.]

The noise channel, after partial 32.
