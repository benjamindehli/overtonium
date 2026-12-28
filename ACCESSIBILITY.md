# Accessibility

Overtonium is a synthesizer with six hundred and fifty-nine knobs on it. That is a lot of small targets in a dark window, and the instrument could easily end up usable only by people who see well and point accurately. This document says what the project does about that, what is still missing, and how to report a problem when you find one.

There are two separate things here, and they are in different situations. The **plugin** is a window a host draws, and the **site** is static HTML. Most writing about accessibility in open source is about the second kind. The harder problems are in the first.

## What is true today

These are things that are checked. Where a number appears, it comes from a measurement.

**Every control has a name.** All 659 sliders have an accessible name, and every name is different. The test suite checks this on every commit. A screen reader hears "Harmonic 19 attack" or "Reverb mix", and the noise channel has a name of its own. JUCE reads out an element only when it has a name or a description. On a mixer this size, that check decides whether a screen reader can reach the instrument at all.

**The readouts can also be heard.** The tuning and level figures, the converter readouts and the displays in the Playing and Tuning bars are drawn as segment shapes, which a screen reader sees as empty. Each one therefore has a separate spoken name and value. Replacing a plain label with a segment display has silently removed the name before, and the suite checks for that.

**The Playing bar's meters give their value.** PITCH, WHEEL and PRESSURE show what a controller is doing, so the meter itself is the one place to read it. Each one gives a screen reader its value when it reaches the meter: the pitch bend in semitones with a sign, such as "+1.5 semitones", and the wheel and pressure in percent. The value is read-only, and the meter stays quiet while the needle moves, so a controller being played leaves the rest of the speech clear. The tests check the words for each meter.

**Every control is a host parameter**, 922 parameters in all. This matters more than it sounds. A host's own generic editor is a plain list of named parameters with text fields, and it works with a keyboard and a screen reader. If the mixer is out of reach for you, the host's generic view is a complete alternative. It holds every control.

**The plugin's own window works from the keyboard.** Tab and Shift+Tab move down and up a channel's rows, from TUNE to the fader and the mute and solo buttons, and carry on at the top of the next channel. Outside the mixer they read along each line, and the top bar one group at a time. Past the last control of an area they go on to the next area, so Tab alone reaches every control. Left and Right move to the same row on the channel beside it. F6 and Shift+F6 move between the top bar, the Playing, Tuning and keyboard bars when they are open, the caption gutter, the mixer and the noise channel, and each area keeps the control it last had. The rows and the mixer scroll to show the control that has focus, and white corners mark it while the keyboard is in use. On a knob or fader, Up and Down move it a step, Shift with them a tenth of a step, and Page Up and Page Down ten steps. Home and End set the lowest and highest value, and Delete and Backspace set the default. The reading shows beside the control and a screen reader reads it out. Space and Enter press a switch or a button, and open the menu of a shape screen or a readout. Shift+F10 opens the menu a right-click opens, beside the control. On a control in a channel, that menu also has the channel's copy and paste. The macro panel takes the focus when it is opened from the keyboard, Tab and F6 stay inside it while it is open, and Escape closes it and puts the focus back where it was. The tests check the moving, the values and the macro panel. A test cannot open a menu, so the menus are checked by hand.

**Everything important that colour shows is also shown another way.** Each channel shows its harmonic's number at the top of the strip as well as its interval colour, and its tuning in cents as a figure. The one exception is listed below.

**Text on the lit caps keeps its contrast in both states.** The legend is a fixed near-black printed on the plastic, and it sits outside what lights up, so a word keeps its colour under its own lamp. It measures 4.1 to 1 against the unlit cap and between 4.9 and 11.4 to 1 against the lit ones.

**You can skip past the site's navigation.** Every page starts with a skip link. It is the first thing a keyboard reaches, and the one way past the six section links in a single step. It moves focus to the content as well as scrolling to it. Moving focus takes `tabindex`, and a plain link only scrolls. Every section and subsection also has a name, so a link can point straight to the part of a page that answers a question. Each page lists its own contents under its entry in the one site navigation. On a window wide enough for the navigation to sit beside the page, it marks both the page you are on and the section you are reading. It does this with `aria-current` as well as colour. In that layout it also folds a section's subsections away until you are in that section. That needs script, so with script blocked the whole list is shown open. Folding it there would hide most of the list behind a control that only script can open. Either way it is an ordinary list of links. Only the marking needs script, and every link goes where it says with script on or off.

**Pictures on the site declare their size.** Every image has a width and a height, so the page holds still while it loads, and a check compares the declared numbers with the files. Every picture that shows something has alternative text, and the purely decorative ones have an empty one, so a screen reader skips them.

## Known limitations

These are described as what you would run into.

**A few things in the plugin window still need a pointer.** They are folding a section, picking channels for Selected, drawing across the faders, and playing the keys and wheels on the keyboard bar. A host also chooses which keys it passes to a plugin window, and some can keep keys such as Space for themselves. Every control can still be reached from the host's generic parameter view, and from MIDI Learn.

**At a glance, which macro controls a knob is shown by colour.** A knob under a macro lights its ring in that macro's colour. On a channel that is muted or silenced by a solo the ring goes dark, so the colour is gone there too. Pointing at a knob or a fader names the macro after the value in its popup, as in "250 ms, Macro 3", on a silenced channel too, and a screen reader reads the same with the control's value. The macro panel lists which rows and channels each macro reaches, and the macro knobs in the Playing bar name the row each one targets.

**The window keeps its own size when the operating system's text size changes.** It has its own zoom, in the Settings menu, which scales the whole window, text and controls together.

**The video on the front page relies on YouTube's captions**, which are automatic. The fifty-eight preset clips each have a written description next to them, which describes the sound.

**All of this is still to be evaluated by someone who relies on assistive technology.** Everything above is what the code does and what the tests check. It describes the work so far. A conformance claim would need an audit, which is still to be done. If you use a screen reader or a keyboard and try this, your report will be worth more than anything in this file.

## What is being worked towards

[WCAG 2.2 Level AA](https://www.w3.org/TR/WCAG22) is the target for the site. It guides the work, and meeting it is still the aim.

The plugin needs goals of its own, because WCAG is written for web content and a plugin window is native desktop software. Two of its three goals are built: keyboard navigation of the mixer, and a focus indicator that works on a panel this dense. Both still need someone who works from the keyboard every day to try them. The third is still to do: a second cue for the macro colours that shows without pointing at a control.

## If you contribute

**For the plugin.** A new control needs a name before anything else. JUCE reads it from `Component::setTitle`, and the suite requires every slider to have a title of its own. If a control draws its value as shapes, as the segment displays do, it needs its own spoken name and value.

**For the site.** Keep the heading order unbroken, give links text that says where they go, put alternative text on images, and declare each image's width and height. Pair every meaning that colour carries with a second cue. Give a new section an id, because something will want to link to it, and give a new page the same skip link the others have.

**What runs on every commit.** The accessible-names check over the whole mixer, and the image-dimensions check over the site. Both cover a small part. Passing them is the minimum.

## Reporting a barrier

Open an issue at [github.com/benjamindehli/overtonium/issues](https://github.com/benjamindehli/overtonium/issues). An accessibility report tells the project things about the instrument that only someone using it that way can find.

What helps, as far as you are willing to share:

- What you were trying to do and what actually happened.
- Where: the plugin window, a particular page of the site, or the host's own view of the parameters.
- Your operating system, and your host if it is the plugin.
- Your assistive technology and its version.
- A recording, if you are comfortable making one.

Describing the problem is enough. Details about yourself are optional, and working out how severe it is or which guideline it falls under is the maintainer's job.

## What happens then

This is one person working on it in his own time, and that limits what can be promised.

- You will get a reply that describes the problem as it is understood, so you can say if that is wrong.
- If there is a workaround in the meantime, you will be told what it is.
- If a fix is a long way off, you will be told so. A known, documented barrier is more useful than one that waits silently in a queue.
- Everything reported goes into the known limitations above, fixed or still open, so the next person finds it before running into it.
- You may be asked whether a fix actually helped before the issue is closed.

## Where it has been tried

The plugin runs as VST3, AU, CLAP and LV2 on macOS, Windows and Linux, and as a standalone application. The site is plain static HTML.

Both are still to be tested with a screen reader by someone who uses one daily. The accessible names are checked by the tests, which proves they exist and are all different. Whether they are useful to listen to is still for listeners to judge.

## Suggestions

If something here is wrong, missing, or promises more than the project delivers, open an issue or a pull request. A statement that claims too much is worse than one that admits a gap.
