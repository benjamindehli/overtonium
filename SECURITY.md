# Security policy

## Supported versions

| Version | Supported |
| ------- | --------- |
| 1.19.x  | yes       |
| < 1.19  | no        |

Fixes go into the next release, and older releases stay as they shipped. This is a one-person project, and the newest release line is the only one it maintains.

## Reporting a vulnerability

Use GitHub's private vulnerability reporting, on the [Security tab](https://github.com/benjamindehli/overtonium/security) of the repository. That opens a report only the maintainer can see, so the report stays private while it is being looked at.

Please use the private report for anything exploitable, because issues are public as soon as they are filed.

Expect an acknowledgement within a week. A week is the fastest response a one-person project can promise.

## What is worth reporting

Overtonium is an audio plugin. It processes audio and MIDI, draws its editor with its own code, and stores only presets and settings, so most of what a security policy usually covers lies outside it. What it has is the untrusted input it reads, and the one request it can make:

- **Preset files.** A `.ovtpreset` preset is XML read from disk, and presets get passed between people. Anything that turns a malformed or hostile preset into a crash, an out-of-bounds access or code execution is worth reporting.
- **Host state blobs.** The state a host hands back through `setStateInformation` is untrusted in the same way, since it travels inside project files.
- **MIDI input**, including MPE, which arrives from hardware and from other software.
- **The update check.** When it is switched on, and only then, the plugin fetches `https://benjamindehli.github.io/overtonium/latest.json` in the background and reads a version string out of it. The request itself is all it sends, and the response is length-capped and parsed as JSON. Any way to make a hostile response do more than fail quietly is worth reporting.
- **The installers.** The macOS package is signed and notarised. The Windows installer is deliberately unsigned. This is a known and documented gap. SmartScreen warns about it, and the release notes explain why.

A crash on its own is a bug, and an ordinary issue is the right place for it. Report it privately if you can see a way to make it do something worse than stop.

## The update check

The update check is off until you turn it on. The first time an editor opens, a dialog drawn inside it asks whether to turn the check on, and the plugin sends a request only after the answer is yes. Either answer is remembered, the question is asked once, and from then on the setting is under Settings. The dialog is part of the editor. To a plugin, a person opening it and a host scanning the plugin folder at startup look the same, and a separate window waiting for an answer would stop the scan.

The check is a GET request for one static file on the project's own GitHub Pages site. It sends no identifier, no version and no telemetry. The file's address is the only thing the plugin puts in the request, and it goes to the same server that serves the documentation.

The preference is kept in a settings file beside the presets, so it belongs to the machine. If it were kept in the plugin's own state, it would belong to a patch, and every new instance would ask again.

## Vulnerabilities in JUCE and hosts

Vulnerabilities in JUCE itself belong to [the JUCE project](https://github.com/juce-framework/JUCE), and vulnerabilities in a host belong to whoever makes the host. Report it here anyway if the problem is in how it interacts with Overtonium.
