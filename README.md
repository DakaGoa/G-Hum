# G-Hum

A goa trance synth for Windows (VST3 and standalone app). Hum a melody and it becomes MIDI, optionally finished by Claude, Codex, Gemini or several of them together.

![G-Hum](docs/main.png)

## Install

1. Download `G-Hum-v1.0.0-win64.zip` from the [latest release](https://github.com/DakaGoa/G-Hum/releases/latest) and unzip it.
2. Copy the `G-Hum.vst3` folder to `C:\Program Files\Common Files\VST3\` (needs administrator permission).
3. Rescan plugins in your DAW and add G-Hum as an instrument.

`G-Hum.exe` is a standalone version that runs without a DAW. The files are not code-signed, so Windows SmartScreen may warn the first time.

## Hum to MIDI

1. Press **Hum**. Allow microphone access if Windows asks.
2. Hum in time after the four clicks. If your DAW is playing, recording starts at the next bar instead.
3. Press the button again to stop. It stops by itself after 16 bars, the longest clip, or after 60 seconds.
4. The clip appears in the piano roll. **Play** it on the synth, **drag** it onto a DAW track, or **save** it as a `.mid` file.

If every note lands a step late, your headphones or audio driver add delay. Press **Earlier** until it fits: G-Hum allows for the same delay in your next take and saves it with the song.

The pitch tracking runs on your computer and works with no AI at all (**Off**). The AI then gets the detected notes and cleans them up (**As hummed**), writes a lead from them (**Goa lead**) or a bassline under them (**Bassline**). If the AI fails, you keep the plain transcription.

Turn on two or three AIs and they work together. Each writes its own take at the same time, then the first one that delivered (Claude, then Codex, then Gemini) combines the takes into one clip. If one of them fails, the others carry on and the status line says what went wrong.

The recording never leaves your computer. The detected notes, tempo, key and your "Extra direction" text go to the AIs you pick.

### Setting up an AI

G-Hum runs the command-line tools you already have, so it needs no API key. Install one and sign in once in a terminal:

| Button | Command | Checked with this build |
| ------ | ------- | ----------------------- |
| Claude | `claude` | yes |
| Codex  | `codex`  | yes |
| Gemini | `gemini` | no, written from its documentation |

Each request counts against that tool's plan. Working together takes one request per AI, plus one to combine the takes when they differ.

## Build

Needs Visual Studio 2022 (C++), CMake 3.22 or newer, and JUCE 9 in `%USERPROFILE%\JUCE` (or configure with `-DGHUM_JUCE_PATH=<folder>`).

```powershell
.\build.ps1
```

The plugin is `build\GHum_artefacts\Release\VST3\G-Hum.vst3`. Copy that folder to `%LOCALAPPDATA%\Programs\Common\VST3` and rescan in your DAW. `.\build.ps1 -Target GHum_Standalone` builds the app.

## Tests

```powershell
.\build.ps1 -Target GHumTests
```

`GHumTests.exe` is in `build\GHumTests_artefacts\Release`. With no arguments it runs every offline test. `ai claude,codex`, `vst3 <path>`, `ui <folder>` and `wav <folder>` are described at the top of [tests/Tests.cpp](tests/Tests.cpp).

## Licence

G-Hum is free software under the [GNU AGPLv3](LICENSE). It is built with [JUCE](https://juce.com), used here under the same licence.
