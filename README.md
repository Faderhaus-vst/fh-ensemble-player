# FH Ensemble Player

A stage for your instruments (VST3 instrument, Windows and Linux) by Faderhaus: up to 12 samples or VST3 instruments play from one MIDI track, seated like an orchestra in a real room.

[![ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/Z6C22C3YPM)

![FH Ensemble Player](docs/screenshot.png)

Part of [Faderhaus](https://github.com/Faderhaus-vst/faderhaus), the free open-source plugin suite. The easiest way to install it is the Faderhaus app.

## What it does

- **12 slots on one MIDI track**: load samples (WAV, AIFF, FLAC) or your own VST3 instruments, each with volume, pan, octave, semitones, key range and solo. Samples have an envelope, root note and loop
- **Orchestra mode**: 7 halls and 4 seating plans (American, German, chamber orchestra, string quartet). The seat sets direction, distance and sound of every group. Listen on speakers, headphones or with XY and AB microphones
- **3D stage**: small musicians play along. Turn the camera, drag groups around, or place them in the seating plan
- **Humanize**: small differences in timing and velocity, different for every slot
- **De-Reverb** per slot: takes the room out of a sample before it goes into the new hall
- **One ensemble, several players**: connect players on different tracks. They share one hall and one stage, and each plays its own notes. Musicians of the other players wear blue
- **Panorama mode** without a hall, presets, A/B, undo and redo

English by default, German can be set in the plugin or in the Faderhaus app.

On Linux, only players inside the same process can be connected. Most hosts run all plugins that way.

## Build

Requirements: Windows 10/11, Visual Studio 2022 (Desktop development with C++), CMake 3.22 or newer, Git.

```
git clone --recursive https://github.com/Faderhaus-vst/fh-ensemble-player.git
cd fh-ensemble-player
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release
```

`PbEnsemblePlayerHostCheck.exe "<path>\FH Ensemble Player.vst3"` loads the built plugin like a DAW, `PbEnsemblePlayerShots.exe <folder>` renders the interface as PNG. On Linux, JUCE needs `linux/patches/juce-9.0.5.patch` from Faderhaus-vst/faderhaus.

## License

FH Ensemble Player is licensed under the [GNU Affero General Public License v3.0](LICENSE).

Third-party code: [JUCE](https://github.com/juce-framework/JUCE) (AGPLv3 / commercial dual licence) as a git submodule in `libs/JUCE`; JUCE bundles the Steinberg VST3 SDK (MIT).
Fonts: Marcellus and Source Sans 3 (SIL Open Font License, see `Resources/fonts` and `design/fonts`).
Room engine (`modules/fh-reverb-4d`), 3D models and pictures: made by Faderhaus.

VST is a registered trademark of Steinberg Media Technologies GmbH.
