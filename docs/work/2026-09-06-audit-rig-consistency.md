# Audit 1/4: consistent rig commands and startup

**Date:** 2026-09-06
**Branch:** fix/audit-rig-consistency
**Roadmap item:** September audit findings 1–3. The owner approved implementing the four audit priorities and opening four PRs.

## Goal
The saved rig, UI, assistant receipts and engine configuration agree, including within a batched assistant turn.

## Approach
Use a synchronous current-state commit before publishing React state; derive amp/cab validation and startup parameter dispatch from typed registries. No DSP tone changes. This is the first PR in an ordered four-PR stack.

## Steps
- [x] Make every rig update visible to the next synchronous command.
- [x] Route all amp parameters and cabinets on startup and validate assistant capabilities without fallback success.
- [x] Add regression coverage through actual controller/startup paths and document results.

## How this will be measured
Champ startup must send parameter 17 and cabinet 3; all supported amp/cab commands must change current state; add/add and add/configure must preserve every edit. Web build, regression tests and existing test suites.

## Manual test steps
- [ ] Save a Champ/Tweed rig with volume 0.10, stop/start, and confirm the same tone.
- [ ] Ask the assistant to add and configure two pedals in one response; both must remain.
- [ ] Send an unsupported amp/cab request; it must return an error without changing the rig.

## Out of scope for this session
Audio lifecycle and real-time fixes are PR 2; circuitry is PR 3; calibration/DI/comparison/undo and cabinet workflow are PR 4. No paid model calls or golden updates.

## What actually happened
All rig setters commit their next immutable state to the current-state ref before React publication. Startup iterates AMP_PARAM_ID and all builtin cabinets; tool schemas and executors use the capability lists and reject unsupported/no-op selections. Added a bundled Node integration harness using the actual App controller and mocked browser audio objects; no model/API calls.
## Measured results
2 integration tests pass, covering all 8 amps/4 cabinets and batched add/configure/reorder/remove. Web TypeScript + Vite build passes. History 10/10, artifact-script 12/12, Electron 20/20. Server 13/15, with the same two environment networkInterfaces errors as the audit. The unchanged DSP core retains the audited 34 passing substantive executables and 7 XFAIL ledgers; no goldens/artifacts changed. Local Chromium installation is unavailable so browser playback remains a CI/manual gate.
## Files created / modified
See PR diff.
## Deferred to next session
None within this slice.
## Status
- [x] Complete — implementation and available local verification; browser/DAW listening remains manual.
