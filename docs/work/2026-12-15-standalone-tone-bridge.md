# Standalone tone bridge

**Date** 2026-12-15
**Branch** feat/standalone-tone-bridge
**Roadmap item** Native path, Full Stack integration requested by Peter

## Plan

Give the JUCE standalone editor a switch for a session-scoped loopback service.
Pair one browser origin at a time. Offer a test page, current settings, curated
rigs and undo. Keep the transport separate from the Clipper adapter. Use existing
processor controls on the message thread. Leave plug-ins and DSP unchanged.

## Manual test steps

1. Lower monitor volume. Launch standalone. Bridge starts off. Enable local test
   and pair. Apply the heavy preset, compare the clean one and undo. Check the
   amp, cabinet, pedal order and trim in the editor.
2. Disable and reconnect. The old key must fail. A second instance must report
   a busy port. Check a VST3 instance never offers the bridge.
3. Try a request from an unrelated origin. It must fail without a rig change.

## Verification

Exercise real native processor state and browser requests. Run the existing
identical-core check for DSP regression. Judge the musical voicings by ear on
guitar hardware separately.

## What actually happened

A standalone-only editor chip now starts a loopback worker for one chosen
origin and issues a fresh key. The worker accepts bounded HTTP requests and
hands them to ToneControls on the JUCE message thread. Disabled by default.
Closing the editor revokes pairing. No core, web or plug-in routing changes.

## Measured results

- Linux JUCE 8.0.4 Debug standalone and VST3 linked. Native bridge test passed
  for the real processor, one-step undo, rejected edits, origin, preflight,
  session rotation and port collision. The existing identical-core test passed.
- Chromium exercised the local panel with the native fixture. A bad key failed,
  both presets loaded, undo restored JCM800 and treble moved from 62 to 63.
- A synthetic pluck sequence of 179200 frames at 48 kHz produced finite output
  in both presets. Absolute peaks before playback normalisation were 0.0472
  (Paranoid) and 0.0677 (Downtown). This is a smoke test, not a tone match.
- Web build and 57 server, history, script and Electron checks passed.

## Files changed

Native editor, ToneBridge, ToneControls, TonePanel, console test, CMake and
CI registration. README and development docs point to the protocol and ADR 028.

## Deferred

Physical guitar listening, macOS and AU testing, Riff and Verse client changes,
AI tool selection, automatic launch and DAW instance routing.
