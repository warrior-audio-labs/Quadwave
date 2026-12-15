# Memory Writes - Quad Wave Table

Persistent project memory. Update at every milestone.

## 2026-12-12 - Design session (owner co-design, questions one at a time)

- Port of the Virack **Quad Wavetable Oscillator** (Music Software
  Modular session: `QuadWavetableOscillator.swift`,
  `AudioProcessor+QuadWavetable.swift`, `WavetableData.swift`;
  4 osc channels × ~20 params, Serum-style 2048-frame `.wav` tables,
  2741 built-in files/69 MB, tests passing) to a Warrior Audio Labs
  VCV Rack module. Provisional name **Quad Wave Table**, slug
  `QuadWaveTable` (owner: might change before packaging).
- Documentation at build standard in this folder:
  `QuadWaveTable_Design_Spec.md`, `QuadWaveTable_Implementation_Plan.md`
  (incl. licence gate), `QuadWaveTable_Acceptance_Checklist.md`,
  `AGENTS.md`.
- Key owner decisions:
  - **Focused oscillator editor** (Osc selector 1–4 + synced focused
    params; master dedicated) — never a 90-knob panel.
  - Wavetables: **curated built-in subset** (~48–96, Generated +
    clean-provenance Frames), **exclude** shipping all 2741 files;
    user `.wav` loading via menu. Owner states tables were legally
    downloaded from a Serum pack — recorded; licence gate in plan
    Phase 0 must verify redistribution terms before bundling any
    Serum-derived files (user-loaded tables unaffected).
  - **Polyphonic**: single Poly Pitch In + Poly Gate In pair with
    context-menu routing modes **Distribute** (ch→Osc 1:1),
    **Broadcast** (all channels to all osc), **Blocks** (4ch per osc);
    per-osc mono V/Oct/Gate jacks retained and override poly routing
    when patched; per-osc outputs polyphonic mirroring channels;
    Master V/Oct (additive transpose) + Master Gate (OR) retained.
  - **Preset Morph retained in full**: Capture A/B panel buttons,
    morph knob + CV, Curve selector, Steps; snapshots in patch JSON.
  - Original semantics retained: unison stack-all vs round-robin
    allocation, voice cap 16/osc for CPU, warmth tanh+LP, chord
    interval table, sub-osc, FM/Ring sources Osc1–4.
  - Factory presets: Init, one demo per shipped family, Morph Demo.
- NOT built yet. Next: build on owner go-ahead per plan phases 0–8.
- Documentation hardening 2026-12-12 (owner instruction): licensing removed from builder scope — owner handles wavetable licensing and will designate exactly which files to bundle (spec wavetable section, plan Phase 0, AGENTS updated). Tab-order/audit safeguards made explicit against the known incident classes (creation≠panel order, overlaps, off-panel widgets, dead space, wrong/stale artwork, stale shifted rows, hidden/dead controls) in spec Panel section and plan Phase 6, with any hit a pre-packaging build failure. Assessment: documentation set is complete to build standard; no further documents needed before the build.
- Wavetable bundle designated by owner 2026-12-12 and copied into res/wavetables/ (preserving Virack category paths): Meta Wavetables (all 390 files: Analog Timbres 69, Classic Waveforms 172, Digital Wavetables 149), WaveTables By Instrument/Native Instruments (31), Frames/Waldorf* ten folders (105) + WaveTables By Instrument/Waldorf (11) = 537 files, ~13.5 MB (verified 537 files / 12.9 MB copied; an initial copy missed By Instrument/Waldorf and was completed same session). Owner confirmed size acceptable and handles licensing personally (builder copies designated set only). Selector categories derive from these relative paths.
- BUILD COMPLETE 2026-12-13 (owner go-ahead "Begin the build"): Warrior module QuadWaveTable (provisional name Quad Wave Table) built per spec/plan. Single-file src/QuadWaveTable.cpp: C++ port of WavetableLoader (RIFF/clm, 16/24/32-bit), dirent-based recursive store scan (Rack SDK compiles C++11 - std::filesystem unavailable, replaced), 537 owner-designated wavetables bundled in res/wavetables (Meta 390 + Native Instruments 31 + Waldorf Frames 105 + Waldorf Instrument 11, ~13.8MB, category paths preserved), 4-oscillator DSP faithful to original semantics (two-pass FM/ring with phase-mod lookup, square sub, stack-all vs round-robin allocation, 16-voice CPU cap, warmth per-osc + master), single Poly Pitch/Gate in with Distribute/Broadcast/Blocks routing modes (mono jacks override), Master V/Oct+Gate, polyphonic mirroring osc outputs + Mix/MixL/MixR, focused oscillator editor (33 params frozen creation order), Preset Morph snapshots A/B with curves/steps + morph CV, tabbable status field, menu routing/user wavetable load (file+folder). Panel 540x420 SVG from coords. 8 factory presets generated against the runtime-sorted table index (Init, Analog/Classic/Digital demos, Waldorf Frames, Native Instruments, Waldorf Instrument, Morph Demo with A/B snapshots in data). Bugs fixed in-pass: duplicate customScale member, C++11 filesystem, static constexpr tables, per-sample cache allocation removed, preset generator key bug (regenerated). Compiles clean (no warnings after fixes). Packaged plain-named (10.2MB compressed) to test builds/Quad Wave Table, clean-installed HASH-OK SHA-256 5a8a6d4108ed93acee769246d090d88c2a6861affa0eb328bdb6195215dd2bcd, 537 wavs + 8 presets verified installed. RESTART RACK. Owner ear tests pending per acceptance checklist (start: mono osc patch, unison detune, single-cable Distribute chord, morph demo sweep).
- SCAFFOLD FIX 2026-12-13: plugin.hpp/cpp referenced modelUltraTropic while QuadWaveTable.cpp defines modelQuadWaveTable; installed dylib had undefined _modelUltraTropic. Fixed, rebuilt, nm-verified, repackaged, clean-installed HASH-OK SHA-256 05528daa0b00815de5711032c5320236ecd65e24f0bba370677f2aa16a090f6b. Restart Rack; ear tests pending (never successfully loaded before).
- SGS300 GENERATED TABLES BUNDLED 2026-12-14 (owner instruction): generated 24 WAVs from SGS300's own WavetableBank.hpp (deterministic code recipes, GPL-clean) into res/wavetables/SGS300/ (mono 16-bit 2048-frame, loader-verified format). Committed ONLY that folder (Serum collections remain gitignored/local-only). Version bumped 2.0.1; GitHub release verified: packages contain exactly 24 wav files. Local dist/test/live copies built from full local res (Serum+SGS) for personal use; installed copy restored Serum folders after clean install (561 wavs total locally, dylib hash 9a144d3ef66443c31a47a96ce2027bcd8243273dc51659baedd81fa68217dcbb). README owner sentence adjusted: starter generated set bundled + Serum link retained. Battlestation v1.9.1 refreshes bundle with new Quadwave release.
- NAME-BASED WAVETABLE PERSISTENCE 2026-12-14 (owner request): oscToJson now also stores wavetableCategory/wavetableName + morphCategory/morphName; oscFromJson resolves by (category,name) in current scan, falling back to stored index. Old presets/patches (index-only) still load; new saves are remap-proof when banks are added/removed. Snapshots covered (same oscToJson). Version 2.0.2 (major 2 per ABI rule). Installed hash 69e358339634ad312acccbedd25fea9d8f3b322a7528aeb93c1c4134e056bff6 (local copy keeps full 561-table set). GitHub v2.0.2 release verified 4 platforms. SGS300 generated WAVs also copied to Desktop/musictech/wave tables/sgs/ per owner.
