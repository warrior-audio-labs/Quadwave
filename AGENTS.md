# Quad Wave Table — project notes

- Design spec: `QuadWaveTable_Design_Spec.md` (owner co-designed 2026-12-12).
- Implementation plan: `QuadWaveTable_Implementation_Plan.md`
  (Phase 0: bundle only the wavetable files the owner designates —
  licensing is the owner's responsibility).
- Acceptance checklist: `QuadWaveTable_Acceptance_Checklist.md`.
- Source project: `/Users/studiomac/Documents/open code projects/music software modular/`
  (`Sources/MusicSoftwareModularCore/QuadWavetableOscillator.swift`,
  `AudioProcessor+QuadWavetable.swift`, `WavetableData.swift`) —
  behavioural reference only; the Rack module is an original
  Warrior Audio Labs implementation.
- Follows the main workspace rules in
  `/Users/studiomac/Documents/open code projects/VCV Rack accessible modules/AGENTS.md`
  and `Designing for Rec Access.md` there.
- Brand **Warrior Audio Labs**; slug `QuadWaveTable` (provisional
  name “Quad Wave Table” may change before first packaging).
- Build only on owner go-ahead; package plain-named
  `QuadWaveTable-mac-arm64.vcvplugin`, clean-install with SHA-256 check.
- Update `MemoryWrites.md` at every milestone.
