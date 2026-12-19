# Plug-in undo and redo

**Date:** 2026-12-19
**Branch:** fix/plugin-undo
**Roadmap item:** Standing risk "no undo path" (ROADMAP, M13 expansion); owner report that undo/redo does not work in the Logic plug-in

## Goal

In Logic, every edit made in the Clipper window can be undone and redone, including
board edits (add, remove, swap and move pedal) and cab changes. That covers both the
plug-in's own Undo/Redo and Command-Z / Shift-Command-Z while the window has focus.

## Why it fails today (from reading the code; not yet reproduced on a Mac)

1. Board order and the custom IR path are deliberately **not** parameters. They are
   children of the APVTS state tree (`PluginProcessor.h`, "THE BOARD"). Logic's plug-in
   undo records **parameter** changes only, so removing, swapping or moving a pedal and
   loading an IR can never be undone through Logic.
2. `apvts` is built with no `UndoManager` (`PluginProcessor.cpp:296`), and the editor has
   no undo of its own (`ToneControls` keeps one slot, for the standalone tone bridge only).
3. Logic's undo for knob moves also needs the plug-in parameter changes setting turned on
   (Apple: "Include Parameter Changes From: Plug-in"). If it is off, knob moves made with a
   JUCE gesture are not undoable either. That setting has to be checked on the Mac.
4. If the Clipper window holds keyboard focus, Command-Z may never reach Logic. This has
   to be checked on the Mac.

## Approach

A plug-in-owned undo history built from snapshots, on the message thread only:

- `RigHistory` (new, `native/src/RigHistory.{h,cpp}`) keeps bounded undo/redo stacks
  (64 steps) of rig snapshots. A snapshot holds every parameter's normalised value, the
  board order and the cab path; it is the state tree minus nothing.
- An entry is recorded on a **user edit boundary**:
  - a parameter gesture ending (`AudioProcessorParameter::Listener::parameterGestureChanged`).
    The before-snapshot is taken at gesture start. Host automation sends no gestures, so
    automation playback never fills the history.
  - `setChainOrder`, `setCabChoice` and `loadCustomIrFile` from the editor (each brackets
    one entry; add-pedal's engage gesture joins the same entry).
  - session loads (`setStateInformation`) **clear** the history.
- Undo/redo restores a snapshot by setting only the parameters that differ, each as a
  complete gesture (so Logic sees and records the change too), then `setChainOrder` and the
  cab path. The audio thread sees exactly what it sees for any user edit today, so this is
  **fidelity-neutral**: topology changes still go through the existing declick.
- Why not `APVTS(…, &undoManager)`: JUCE writes parameter values into the tree from a timer
  with that manager, so automation playback would flood the stack and nothing marks
  transaction boundaries. Snapshots on gesture boundaries avoid both.
- Editor: Undo and Redo chips in the top bar (`juce::Button`-derived, tooltip, disabled
  when empty), and `keyPressed` handles Command-Z / Shift-Command-Z (Ctrl on Windows/Linux)
  and returns `false` for everything else, so other keys still reach Logic.
- No DSP, core, worklet or WASM change. Web parity is not affected (web undo is a separate
  roadmap item).

## Steps

- [x] `RigHistory` with snapshot, record, undo, redo, clear, canUndo/canRedo, 64-step cap
- [x] Processor: gesture listener on every parameter; bracket board and cab setters;
      clear on `setStateInformation`
- [x] Editor: Undo/Redo chips, `keyPressed`, refresh after restore (board rebuild path)
- [x] `native/tests/undo_test.cpp` (new ctest)
- [x] DEVELOPMENT.md §79, CLAUDE.md Current State, ROADMAP standing-risk line

## How this will be measured

New ctest `undo_test` driving a real `ClipperAudioProcessor`:
- knob gesture → undo restores the exact normalised value; redo re-applies it
- remove pedal / swap / move → undo restores `chainOrder()` exactly
- add pedal (which also engages it) is **one** undo step
- 20 parameter changes without gestures (automation) record **zero** entries
- `setStateInformation` clears both stacks; a new edit after undo clears redo
- cap: 70 edits keep the newest 64
- `identical_core_test` still passes (no DSP change)
Teeth: break each of these in a scratch copy (skip the board bracket, record on
non-gesture changes, drop the clear) and confirm the test fails; record in the PR.

## Manual test steps

- [ ] Logic: turn a knob, Command-Z with the Clipper window focused → knob returns; Shift-Command-Z → back
- [ ] Remove a pedal, click Undo → pedal returns in the same slot with its knob settings
- [ ] Swap and move a pedal, undo both in order
- [ ] Load a custom IR, undo → previous cab plays
- [ ] Edge: play automation on a knob, then Undo → it undoes the last **user** edit, not an automation step
- [ ] Edge: reopen the project → Undo is disabled (history is per session)
- [ ] Edge: Space bar and other Logic shortcuts still work with the Clipper window focused
- [ ] Note Logic's own header Undo still works for knob moves when its plug-in setting is on

## Out of scope for this session

- Web undo (separate roadmap item; same standing risk)
- Merging Clipper's history into Logic's Undo History window (not possible for non-parameter state)
- Presets / A-B compare (listed as follow-ups below)
- The standalone tone bridge's one-slot undo stays as it is

## Follow-ups considered for Logic (not in this slice)

1. **Host bypass parameter** (`getBypassParameter`): Logic's bypass button currently skips
   the plug-in without our declick and drops the reported latency. A bypass parameter keeps
   latency constant and fades in and out.
2. **Parameter groups and value text**: about 100 flat parameters with 0–1 values. Grouping
   by pedal/amp and showing units makes Logic's automation menu, Controls view and Smart
   Controls usable.
3. **Embed the custom IR** in the saved state (or copy it beside the project): today only the
   absolute path is saved, so moving or sharing a Logic project loses the cab.
4. **Factory presets** via programs so Logic's Settings menu lists them.
5. **Latency changes** from Oversampling: Logic may not re-align until playback stops.
   Consider making oversampling a non-automatable setting, or warn in the UI.
6. **MIDI-controlled effect** variant (aumf) for footswitch / program change control.

---

## What actually happened

- **Undo applies only what a step changed.** The first build restored the whole
  "before" snapshot; the automation check caught it rewinding a knob automation had
  moved after the edit. Steps now carry `from`/`to` and write only the differences.
- **The buttons moved to the bottom row.** The plan said top bar, but at the 1040 px
  minimum the standalone's BRIDGE chip leaves no room, and `--check-layout` rejects
  overlaps. They sit left of the board hints.
- **The tone bridge's presets are one step each** (`ToneControls::apply` is wrapped),
  so a bridge change can be undone from the plug-in too.
- A grip drag is one step however many slots the card travels.

## Measured results

- `clipper_undo`: 39/39 checks pass.
- Perturbations: record on every value change → 4 red; no clear on session load → 2
  red; IR load not bracketed → 1 red. All restore green. One dud perturbation (begin+end
  inside `parameterValueChanged`) records nothing by construction and is reported in §79.
- Native suite: `clipper_identical_core`, `clipper_chain_edit`, `clipper_cab_state`,
  `clipper_amp_voice`, `clipper_bridge`, `clipper_undo` 6/6. Layout checks
  `clipper_editor_layout` and `clipper_standalone_layout` 2/2 (xvfb).
- No `core/`, worklet or engine change, so goldens, the WASM artifact and the web suites
  are untouched by construction.

## Files created / modified

- `native/src/RigHistory.{h,cpp}` (new), `native/tests/undo_test.cpp` (new)
- `native/src/PluginProcessor.{h,cpp}`, `PluginEditor.{h,cpp}`, `ToneControls.cpp`
- `native/CMakeLists.txt`, `.github/workflows/ci.yml` (build list + ctest filter)
- `docs/DEVELOPMENT.md` §79, `CLAUDE.md`, `ROADMAP.md`

## Deferred to next session

- **Every manual test step above, in Logic on the Mac.** Nothing here was run in a host.
- If Command-Z does not reach the plug-in in Logic, the buttons still work; the fix is
  in how the AU view takes key focus, and needs the Mac to diagnose.
- Web undo (same standing risk, separate slice).
- The other Logic items are on the roadmap as M15.2–M15.7 (separate docs PR).

## Status

- [x] Partial — built and tested here; Logic verification outstanding
