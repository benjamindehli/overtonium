## What this changes

<!-- What it does, and why it is worth doing. A sentence is often enough. -->

## How you know it works

<!--
What you ran, or what you listened to. A change to the DSP wants a test that fails before the change and passes after it. A change to the interface wants saying which host or platform you looked at it in, since CI builds all three and only a person can listen to them.
-->

## Before you open it

CI runs more than this, but these three catch most of what it finds and are quick to check first. [CONTRIBUTING.md](https://github.com/benjamindehli/overtonium/blob/main/CONTRIBUTING.md) has the commands for all of it.

- [ ] `ctest --test-dir build --build-config Release` passes, both suites
- [ ] It builds clean. Warnings are errors by default, so your build already shows this
- [ ] `clang-format -i` on the C++ you touched, and `npm run format` for everything else

The list is a guide. If one of them fails and you want a second pair of eyes on why, open it anyway and say so.

## Anything you are unsure about

<!--
A decision you went back and forth on, a measurement that surprised you, a place you think the reasoning is thin. This is the useful part of a pull request and the easiest one to leave out.
-->
