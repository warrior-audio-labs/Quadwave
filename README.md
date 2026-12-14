# Quadwave

This is QuadWave, a quad wavetable oscillator plug-in for VCV rack. I've always loved and I always will love wavetable synthesis I wanted to have access to it in VCV Rack, but I didn't find a quad wave table oscillator available, therefore I decided to make one. and this plugin, QuadWave, is the result of that. A starter set of generated wavetables is bundled with the plugin; however, you can also find a link to a lot of serum wavetables at the link below:

https://github.com/mattetti/SerumWavetables

This plugin is completely compatible with VCV Rack. and supports loading in of wavetables, like the ones in the link above. It should be completely accessible to those blind users using screen readers. It was vibe-coded with AI, open code specifically. I am not a software developer and I do not claim to be. If you are a user, feel free to enjoy this plugin. And if you are a developer and feel that you can make a meaningful improvement or contribution to this project, then feel free to submit your contributions for review.

An accessible four-oscillator wavetable synthesizer for VCV Rack, built
RackAccess-first around a focused oscillator editor. Each of the four
oscillators morphs between two wavetables with unison voices, detune/spread,
chord mode, sub-oscillator, FM and ring-mod sources, and its own envelope;
a master section adds tuning, warmth, and preset morphing between two
captured snapshots. No wavetables are bundled with this release (see the
description above) — place your own `.wav` wavetables in the plugin’s
`res/wavetables/` folder and they appear in the Wavetable selectors.

## Using Quadwave with VoiceOver and RackAccess

**Focused oscillator editor:** **Oscillator** selects the oscillator being
edited (1–4); the editor knobs then speak that oscillator’s values:
**Oscillator Enable**, **Free Running**, **Wavetable** (spoken by wavetable
name from your `res/wavetables/` folder), **Oscillator Position** (percent
through the table), **Oscillator Morph** (percent) with **Morph Target
Wavetable**, **Oscillator Octave** (semitones), **Oscillator Fine** (cents),
**Oscillator Voices** (1–8 unison voices), **Unison** with Detune (cents) and
Spread (percent), **Chord Mode** with Chord Type, **Sub Oscillator Level**
and Octave, **FM Amount** with FM Source (Off/Osc 1–4), **Ring Mod Amount**
with source, **Oscillator Attack/Release** (seconds), and
**Oscillator Level** (percent).

**Master section:** **Master Volume** (percent), **Master Tune**
(semitones), **Master Detune** (cents), and **Output Warmth** (percent).

**Preset Morph:** **Capture Snapshot A** and **B** store complete panel
states; **Preset Morph** (percent, with CV input) blends between them, with
**Preset Morph Curve** (Linear, Ease In, Ease Out, S-Curve, Stepped) and
**Preset Morph Steps** shaping the blend.

**Playing it:** one polyphonic pitch/gate cable in, with per-oscillator mono
V/Oct and Gate jacks overriding the poly input for their oscillator. Routing
(Distribute / Broadcast / Blocks) is chosen in the context menu. **Master
V/Oct Input** transposes everything; **Master Gate Input** plays silent
oscillators. Nothing patched into pitch inputs plays the oscillator at its
tuned pitch from the panel settings.

Wavetable selections are stored by category and name, so adding new wavetable files does not remap your saved presets or patches.

Factory presets ship with the plugin (Init, Analog Timbres, Classic
Waveforms, Digital Wavetables, Morph Demo, Native Instruments, Waldorf
Frames, Waldorf Instrument). Presets reference wavetables by name, so they
sound as intended once matching wavetable files are present in
`res/wavetables/`; with an empty folder the module still loads and runs,
silent until wavetables are added.

## Controls reference (focused editor unless noted)

| Control | Range | Spoken value |
|---|---|---|
| Oscillator (selector) | 1–4 | oscillator number |
| Wavetable / Morph Target | your wavetables | wavetable name |
| Position / Morph | 0–100% | percent |
| Octave / Fine | ±4 st class / ±100 cents | semitones / cents |
| Voices / Unison Detune / Spread | 1–8 / cents / % | count / cents / percent |
| Attack / Release | seconds (log) | seconds |
| Master Tune / Detune | semitones / cents | semitones / cents |
| Preset Morph | 0–100% | percent |

## Ports

| Port | Type | Notes |
|---|---|---|
| Poly Pitch Input / Poly Gate Input | CV in (poly) | routed per context-menu mode |
| Master V/Oct Input | CV in | global transpose |
| Master Gate Input | CV in | plays silent oscillators |
| Preset Morph CV Input | CV in | snapshot morph modulation |
| Osc 1–4 V/Oct / Gate Inputs | CV in (mono) | per-oscillator override |

Outputs: **Osc 1–4 Output** (individual oscillator outputs), **Mix Output
Left**, **Mix Output**, and **Mix Output Right**.

## Building from source

Requirements: [VCV Rack](https://vcvrack.com/) 2.x and the
[Rack SDK](https://vcvrack.com/downloads/) for your platform, plus GNU Make and a
C++11 compiler. This plugin has no extra dependencies and **bundles no
wavetable data**: CI packages contain an empty `res/wavetables/` folder —
add your own `.wav` wavetables there (see the description above for a large
public collection) before or after installing.

```
export RACK_DIR=/path/to/Rack-SDK
make            # build plugin.dylib / plugin.dll / plugin.so
make dist       # create dist/QuadWaveTable-<version>-<os>-<cpu>.vcvplugin
make install    # build and install into your Rack user plugins folder
```

On Windows, build inside MSYS2 (mingw64 shell) with the Windows Rack SDK.
GitHub Actions builds all four packages (macOS x64 and ARM64, Windows x64,
Linux x64) on every push; pushing a tag such as `v2.0.0` publishes them as a
GitHub Release (the tag must match the version in `plugin.json`).

Design notes live in `QuadWaveTable_Design_Spec.md` with its companion plan
and acceptance checklist.

## Installation

Manual install: unzip the `.vcvplugin` package into Rack’s user plugins folder
(`Documents/Rack2/plugins-mac-arm64/` on macOS ARM64, `plugins-win-x64/` on
Windows, `plugins-lin-x64/` on Linux), then restart Rack. To add wavetables,
copy your `.wav` files into the installed plugin’s `res/wavetables/` folder.
Or use `make install` when building from source.

## Licence and origins

Quadwave is free software under the **GNU General Public License v3.0 or
later** (see the `LICENSE` file). It is an original implementation inspired by
the Virack Quad Wavetable Oscillator design; the engine was ported from the
author’s own Swift implementation in the Music Software Modular project. No
third-party wavetable data is included in this release.
