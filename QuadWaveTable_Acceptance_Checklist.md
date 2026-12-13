# Quad Wave Table — Acceptance Checklist (owner ear tests)

Run after install and Rack restart. Report mismatches with the exact
phrase heard and the control used.

## Startup and focused editor

- [ ] Osc selector speaks Parts 1–4; switching recalls each
      oscillator’s own settings in the focused editor.
- [ ] Wavetable selector speaks “Category — Name” for every shipped
      table; Morph Target selector likewise.
- [ ] Status field speaks selected oscillator, table and morph.

## Mono patching per oscillator

- [ ] Wavetable + Position scan audibly morphs through frames.
- [ ] Morph knob blends into Morph Target table; Morph CV sweeps it.
- [ ] Octave/Fine speak semitones/cents and pitch follows.
- [ ] Voices 1→8 with Unison on: stack thickens, Detune spreads
      beating, Spread widens the stereo mix image.
- [ ] Chord Mode with Maj/Min/7th types stacks chord tones per note.
- [ ] Sub Level adds weight below; Sub Octave −2 lowest.
- [ ] Attack/Release shape the amp envelope with Free Running off;
      Free Running on drones through pitch changes with no gating.
- [ ] Enable off silences that oscillator channel only.

## FM and Ring Mod

- [ ] External FM input bends pitch with FM Amount; internal
      FM Source Osc 1→2 cross-modulates audibly.
- [ ] Ring Mod Amount blends in metallic sidebands from the
      selected source oscillator.

## Polyphonic routing (single cable)

- [ ] Distribute: a 4-note chord cable gives one note per oscillator.
- [ ] Broadcast: the full chord sounds in every oscillator; each
      osc output cable mirrors the chord channels.
- [ ] Blocks: sub-chords of 4 channels per oscillator.
- [ ] Mono jack patched on Osc 2 overrides poly routing for Osc 2 only.
- [ ] Master Gate alone plays all oscillators; Master V/Oct
      transposes everything by the patched voltage.

## Master and Preset Morph

- [ ] Master Tune/Detune/Volume/Warmth behave as named; Warmth
      darkens and softens highs audibly at high values.
- [ ] Capture Snapshot A, change many params, Capture B, sweep
      Preset Morph: parameters interpolate and are heard moving.
- [ ] Curve Stepped with Steps 4 jumps in 4 stages; S-Curve eases.
- [ ] Morph CV sweeps the morph from patch voltage (0–10 V).
- [ ] Reload patch: snapshots, curve, steps and selections intact.

## User wavetables and presets

- [ ] Menu-load a Serum-style `.wav`: appears under User, plays,
      survives patch reload if the file path still exists.
- [ ] Each factory preset loads by name and sounds as described;
      Morph Demo morphs between its captured snapshots.

## RackAccess walk and safety

- [ ] Full tab walk in band order, every stop specifically named,
      focused editor names always describe the selected oscillator.
- [ ] Maximum polyphony stress (4 osc × 8 voices × 16 ch capped):
      no dropouts at normal sample rates, no NaN/DC bursts at
      extremes of Warmth, Detune and Morph.
