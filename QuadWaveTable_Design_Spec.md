# Quad Wave Table — Design Spec

Version 1 design, co-designed with the owner on 2026-12-12 (questions
one at a time). Port of the Quad Wavetable Oscillator from the
Music Software Modular / Virack project
(`Sources/MusicSoftwareModularCore/QuadWavetableOscillator.swift`,
`AudioProcessor+QuadWavetable.swift`, `WavetableData.swift`),
re-designed for VCV Rack + RackAccess. Owner decisions are marked;
builder details are explicitly marked and tunable after ear testing.

## Identity

- Module name (spoken): **Quad Wave Table** (provisional — owner may
  rename before first packaging)
- Plugin slug: `QuadWaveTable` (no spaces)
- Brand: **Warrior Audio Labs**
- Tags: Oscillator, Wavetable, Utility
- Source project: Music Software Modular (Virack), Swift
  implementation with passing tests (115 tests, 2026-11-29).

## Purpose in one paragraph

Quad Wave Table is a four-oscillator wavetable synthesizer voice
bank. Each of four oscillator channels plays a wavetable (frame
position morphing across the table and into a second target table),
with unison voices, chord mode, sub-oscillator, internal/external FM
and ring modulation, and a simple attack/release amplifier envelope.
Channels are polyphonic (one poly cable can feed all four, with
routing modes), mixed through a master section with tuning, warmth,
and a full Preset Morph snapshot system inherited from the original.

## Architecture (owner decisions)

### Focused oscillator editor

The panel carries **one Oscillator selector (1–4)** and a focused
editor block that syncs to the selected oscillator (suite pattern,
Session Mod/FD16 precedent). All per-oscillator parameters live in
the focused editor; each oscillator stores its own full settings.
The master section has dedicated always-visible controls.

Per-oscillator focused parameters (factory order):

Enable (switch), Wavetable (selector, spoken “Category — Name”),
Position (0–1), Morph (0–1), Morph Target (selector),
Octave (−4…+4 semitones), Fine (±100 cents),
Voices (1–8), Unison (switch), Detune (0–100 cents),
Spread (0–1 stereo pan spread),
Chord Mode (switch), Chord Type (selector: Off, Maj, Min, Sus2,
Sus4, Dim, Aug, 7th, Min7, Maj7, 5th, Oct — intervals as original),
Sub Level (0–1), Sub Octave (−2…0),
FM Amount (0–1), FM Source (selector: Off, Osc 1–4; external FM
input always available), Ring Mod Amount (0–1),
Ring Mod Source (selector: Off, Osc 1–4),
Attack (0.001–5 s), Release (0.001–10 s), Level (0–1),
Free Running (switch, default On).

Voice allocation semantics from the original are retained: when
Unison or Chord Mode is on (or Voices = 1) every unison voice is
triggered per note; otherwise voices round-robin allocate per note.
Total voices per oscillator are capped as in the original
(voicesPerNote = min(Voices, 16/polyChannels), CPU safety).

### Polyphony and routing (owner decisions)

- **One Poly Pitch In + one Poly Gate In** for the whole module.
- **Routing mode** (context menu, global):
  - **Distribute** — ch1→Osc1, ch2→Osc2, ch3→Osc3, ch4→Osc4
    (each oscillator one chord tone).
  - **Broadcast** — every oscillator receives all channels
    (full polyphony per oscillator).
  - **Blocks** — Osc1 ch1–4, Osc2 ch5–8, Osc3 ch9–12, Osc4 ch13–16.
- **Per-oscillator mono V/Oct + Gate jacks** retained for classic
  mono patching; a patched mono jack takes precedence for that
  oscillator over poly routing (builder rule, documented in panel
  labels/status).
- **Master V/Oct** (polyphonic) adds to every oscillator’s pitch
  (global transpose); **Master Gate** (polyphonic) ORs into every
  voice’s gate. Both retained from the original (owner decision).
- Per-oscillator outputs are **polyphonic mirroring** the channel
  count they receive (voice *n* out on channel *n*, its unison stack
  summed), plus **Mix Out** (mono sum) and **Mix Out L/R** (stereo
  sum with Spread panning) as in the original.

### Master section (dedicated controls)

Master Volume, Master Tune (±24 semitones), Master Detune
(0–100 cents, added to all), Output Warmth (0–100%: tanh drive +
one-pole low-pass as original), Preset Morph knob + Preset Morph
CV input, Preset Morph Curve selector (Linear, Ease In, Ease Out,
S-Curve, Stepped), Preset Morph Steps (2–16), and **Capture
Snapshot A / Capture Snapshot B** buttons. Morph interpolates all
snapshot parameters live (enums/toggles rounded, values clamped,
curve-shaped, stepped quantisation) exactly as the original;
snapshots persist in patch JSON.

## Wavetable content (owner decisions)

- **Curated built-in set** shipped in the plugin `res/wavetables/`:
  the Virack project's own Generated tables plus a selection from
  Frames categories (Bell, Spectral and similar), target roughly
  48–96 tables, ordered by category then name, spoken values
  prefixed with category (“Bell — Bell Wavetable 1”).
  The full 2,741-file Virack library does **not** ship.
- Owner statement recorded: the Virack tables were legally
  downloaded from a Serum pack. **Licensing is handled by the owner**
  (2026-12-12): the owner will specify exactly which table files are
  to be bundled with the plugin, and the builder copies only that
  designated set into `res/wavetables/`. No licence verification is
  performed by the builder.
- **User wavetable loading:** context-menu “Load wavetable (.wav)…”
  and folder import, Serum-style WAV with `clm ` frame-size chunk
  (16/24/32-bit int and 32-bit float parsing, ported behaviour from
  `WavetableLoader`). User tables appear after built-ins under
  “User” for the session; patches store the table name and a
  fallback to built-in index 0 if the file is absent on unload
  (builder detail, documented in status/menu).
- Tables are 2048-sample frames (frame size from the `clm ` chunk
  when present, tolerant of short final frames, as original).
  Playback interpolates frame position and within-frame phase
  (linear interpolation builder detail; original behaviour).

## Chord mode and extras (from original, retained)

Chord Mode voices per note: chord-tone voices stack with unison
(detuned/spread as set) using the original interval table.
Sub-oscillator: sine (builder detail) at Sub Octave offset, Sub
Level mix. FM: phase modulation amount from external FM input
and/or internal source oscillator's first-pass output as original.
Ring Mod: blend dry with signal × source-oscillator output as
original. Free Running (default On): voices sound continuously
(envelope held at sustain) following pitch inputs; Free Running
Off: Attack/Release envelope per gate with release tail.

## Presets (owner decision)

Eight factory presets (Rack preset JSONs): Init, one demo per
shipped wavetable family, and a Morph Demo with Snapshots A/B
captured to contrasting settings. Presets carry parameters,
snapshots and table indices (built-ins travel; user tables by
fallback rule above).

## Persistence

- All oscillator settings (4 × focused arrays), master settings,
  snapshots A/B + curve/steps, routing mode, and table selections
  saved in patch JSON additively. User wavetable names saved;
  missing files fall back safely (status announcement builder detail).
- Param/Input/Output enums frozen at scaffold in panel creation
  order; appends only thereafter.

## Panel and RackAccess requirements (non-negotiable)

- Standard Rack widgets/ports only; every control specifically
  named; groups contiguous in panel and tab order; creation order
  equals panel order band by band (RackAccess sorts by panel
  position; Rack natively by creation — both must agree).
- Proposed bands (final layout at build, audited): (1) Oscillator
  selector + focused editor rows (wavetable/morph group, pitch/
  unison group, chord/sub group, FM/ring group, envelope/level
  group, enable/free-running); (2) Master section (volume/tune/
  detune/warmth, Preset Morph cluster with Capture A/B, curve,
  steps); (3) status field (tabbable, speaks selected oscillator,
  table name, morph position); (4) jack rows (mono per-osc
  V/Oct/Gate/FM/Position/Morph/Level CVs in focused groups where
  space allows — builder detail; poly in pair + routing-relevant
  jacks on the header band; master V/Oct/Gate; outputs per-osc
  polyphonic mirrored, Mix, Mix L/R). Wide panel expected.
- Audit procedure (owner reminder — the exact failure modes from the
  DSQ/MSQ panel audits and the Session Mod shifted-row bug, all of
  which this design must avoid by construction): (1) creation order
  equals panel order band by band; (2) scripted bounds/duplicate/
  overlap check over every widget before packaging; (3) SVG
  generated from final coordinates and verified label-by-label
  against the actual controls — wrong-module or stale artwork counts
  as a build failure; (4) every shifted row updated in widget code,
  SVG and creation order in the same pass — no stale positions;
  (5) no hidden widgets, no dead controls, no mouse-only actions;
  (6) dead space checked and either used or removed by layout.
- VoiceOver values in real-world units: semitones/cents for pitch,
  seconds for envelopes, % for levels, table names for selectors.

## Acceptance (by ear, RackAccess)

1. Tab to Oscillator selector, switch 1–4: editor recalls each
   oscillator’s own settings; Wavetable selector speaks category
   and table name for every shipped table.
2. Mono patch per oscillator: pitch, gate envelope (Free Running
   off), unison detune beating, chord mode stacking.
3. Single poly cable: Distribute mode plays one chord tone per
   oscillator; Broadcast plays the full chord in every oscillator;
   Blocks mode splits sub-chords. Mono jack patched overrides poly
   for that oscillator.
4. Master Gate alone plays all oscillators; Master V/Oct transposes all.
5. FM and Ring Mod from Osc 1 into Osc 2 audible; external FM in works.
6. Preset Morph: capture contrasting A/B, sweep Morph knob/CV,
   hear stepped vs smooth curve behaviour; snapshots reload in patch.
7. User wavetable loaded from disk plays and appears in selectors.
8. Full tab walk in band order with specific spoken names and a
   current status field; no dead or duplicated stops.
