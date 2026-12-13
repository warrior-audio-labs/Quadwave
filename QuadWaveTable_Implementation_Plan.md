# Quad Wave Table — Implementation Plan

Build plan for `QuadWaveTable_Design_Spec.md` (owner co-designed
2026-12-12), porting the Virack Quad Wavetable Oscillator (Swift,
`Sources/MusicSoftwareModularCore/`) to a Warrior Audio Labs VCV
Rack module. Brand Warrior Audio Labs, slug `QuadWaveTable`
(provisional name). Build only on owner go-ahead; compile per
phase; sweeps, packaging, hash-verified install and owner ear
tests (spec Acceptance) at the end.

## Frozen foundations (Phase 0)

- Project folder `Quad Wave Table/` with `src/`, `res/wavetables/`,
  `presets/QuadWaveTable/`, `plugin.json`
  (brand Warrior Audio Labs, "Quad Wave Table",
  Oscillator/Wavetable/Utility), suite Makefile, `plugin.hpp/cpp`.
- **Wavetable files:** licensing is handled by the owner. Copy into
  `res/wavetables/` only the exact file set the owner designates;
  perform no licence verification of your own. Record the designated
  set (or its source folder) in MemoryWrites before Phase 2.
- **Enum order frozen at scaffold in panel creation order:**
  Oscillator selector; focused editor params in factory order
  (Enable, Wavetable, Position, Morph, Morph Target, Octave, Fine,
  Voices, Unison, Detune, Spread, Chord Mode, Chord Type,
  Sub Level, Sub Octave, FM Amount, FM Source, Ring Amount,
  Ring Source, Attack, Release, Level, Free Running);
  master params (Volume, Tune, Detune, Warmth, Preset Morph,
  Curve, Steps, Capture A, Capture B);
  inputs per spec routing design; outputs per spec.
  Appends only thereafter.

## Phase 1 — Wavetable store and loader

- C++ port of `WavetableLoader` behaviour: RIFF parse, `fmt `/`data`/
  `clm ` chunks, 16/24/32-bit int + 32-bit float samples, frame
  splitting at clm frame size (default 2048), short final frame
  padded with last sample, values clamped [-1,1], NaN→0.
- Built-in index built at first use by scanning
  `res/wavetables/` recursively (asset path), sorted by
  category-then-name (Virack order); cache parsed tables with a
  bounded LRU (builder detail, original used 64).
- User load: menu file picker (+ folder import), tables appended
  under “User” category for the session; patch stores builtin
  index or user table name with fallback to index 0 (status note).

## Phase 2 — Oscillator DSP core (mono path first)

Per oscillator channel state (phases per unison voice, envelope,
sub-phase — mirroring `WavetableVoice`):

- Phase-accumulated table lookup: frame position = Position knob +
  Position CV×0.1 (original scaling), frame interpolation between
  adjacent frames and linear within-frame interpolation.
- Morph: second table lookup at Morph Target blended by Morph knob
  + Morph CV×0.1 (clamped 0–1).
- Pitch: note = 60 + Octave×12 + Fine/100 + Master Tune +
  Master Detune/100 + V/Oct×12 + Master V/Oct×12 (semitones),
  unison voices offset by Detune spread (original law:
  voice note += t·2·detune/100 across the stack).
- Chord mode stacks chord-tone voices (original interval table).
- Sub-oscillator sine at Sub Octave, Sub Level mix.
- Amp envelope: Attack/Release one-pole per voice as original
  (stage machine idle/attack/sustain/release; Free Running holds
  sustain at level 1, gates ignored for envelope but pitch tracks).
- Voice allocation: stack-all when Unison/Chord/voices==1, else
  round-robin (original semantics); cap voicesPerNote = min(Voices,
  16/polyChannels) for CPU safety.

## Phase 3 — FM, Ring Mod, Spread, Warmth, Master mix

- Two-pass processing as original: first pass base samples per
  channel (also captured as FM/Ring sources), second pass applies
  PM-FM (external FM input + internal source ×0.2, × FM Amount),
  Ring Mod blend, Spread pans into Mix L/R, Level, per-osc output.
- Output Warmth: tanh drive + one-pole LP (original constants
  replayed as starting values), per poly channel state.
- Master mix: per-osc poly outputs summed to Mix (mono) and
  Mix L/R with spread pans; Master Volume scaling.

## Phase 4 — Polyphonic routing

- Inputs: Poly Pitch In + Poly Gate In (the single cable pair),
  Master V/Oct + Master Gate (polyphonic), per-osc mono
  V/Oct/Gate/FM/Position/Morph/Level CV jacks (builder layout).
- Routing modes (context menu global): Distribute (ch i→Osc i),
  Broadcast (all channels to all oscillators), Blocks
  (Osc *k* ← channels 4k+1..4k+4). Mono jack patched overrides poly
  routing for that oscillator.
- Per-osc outputs polyphonic mirroring received channel count
  (capped 16); mono cable in → mono out.
- Gate logic: voice gate = own gate OR Master Gate (per channel,
  original OR semantics with channel fallback to channel 0).

## Phase 5 — Focused editor, snapshots, Preset Morph

- Per-oscillator settings arrays (4 × focused params); selector
  sync pattern from Comp8/Session Mod (archive outgoing, load
  incoming; write-through while active). Selector quantities speak
  table names with category prefix for Wavetable/Morph Target,
  chord names, FM/Ring source names.
- Snapshots: A/B arrays of every parameter value (params by ID),
  captured by panel buttons (also menu duplicates optional builder
  detail). Morph evaluation each block: shaped t from Preset Morph
  knob + Morph CV (0–10 V scaled 0–1, added, clamped), curve
  application (Linear/EaseIn/EaseOut/S-Curve/Stepped×Steps),
  enums rounded to nearest, values clamped; applied params written
  each block while morphing (original semantics).
- Morph CV in and Master V/Oct/Gate handling from Phase 4.

## Phase 6 — Panel, status, menus

- Bands per spec; SVG generated from final coordinates with every
  label; scripted bounds/duplicate/overlap audit must pass —
  explicitly re-checking the failure modes from the DSQ/MSQ audits
  and the Session Mod shifted-row incident: creation-order vs
  panel-order agreement, widget overlaps, off-panel widgets, dead
  space, artwork/label mismatches, stale positions in shifted rows,
  hidden or dead controls. Any hit is a build failure to fix before
  packaging, not a note for later.
- Tabbable status field: selected oscillator, its wavetable name,
  morph position, routing mode (updates in widget step).
- Context menu: routing mode submenu, Load wavetable (.wav),
  Load wavetable folder, Clear user tables (session), plus
  snapshot capture duplicates if panel buttons are omitted at build
  (builder decision recorded in code).

## Phase 7 — Presets and JSON

- JSON: per-oscillator settings arrays, table indices/names,
  master params ride Rack params, snapshots A/B + curve/steps,
  routing mode, user-table name fallbacks. All clamped on load.
- Factory presets in `presets/QuadWaveTable/`: Init, one demo per
  shipped family, Morph Demo (snapshots A/B contrasting) —
  generated programmatically against the frozen param IDs.

## Phase 8 — Verification and packaging

- Compile clean; DSP harness: static table playback identity,
  morph blend endpoints, unison detune symmetry, chord intervals,
  envelope attack/release timing tolerances, warmth stability at
  extremes, morph curve/steps quantisation exactness.
- Completion sweeps per workspace AGENTS.md; panel audit green.
- Package plain-named `QuadWaveTable-mac-arm64.vcvplugin`,
  clean-install with SHA-256 verification; owner ear tests per
  spec Acceptance. CPU check at 4 osc × 8 unison × poly 16 with
  the voice cap applied.
