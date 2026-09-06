# Audit 2/4: audio and lifecycle reliability
**Date:** 2026-09-06
**Branch:** fix/audit-audio-reliability
**Roadmap item:** September audit findings 5, 7–10; approved four-PR implementation.

## Goal
Remove cabinet FFT preparation from the render thread, close failed starts, prevent overlapping engines, smooth Champ automation, surface stream failures, and honor native render contracts.
## Approach
Cabinet spectra are compiled in a dedicated Worker with the same C++ algorithm and transferred into preallocated inactive convolution storage; the existing declick/commit stays intact. Sample-level Champ volume smoothing is steady-tone neutral. Native scratch is prepared up front and oversized callbacks are chunked. No golden changes.
## Steps
- [x] Implement and test worker compilation / bounded spectrum installation.
- [x] Correct lifecycle, stream errors, native scratch/tail and Champ smoothing.
- [x] Rebuild WASM, compare convolution outputs exactly and run regression suites.
## How this will be measured
Exact prepared-spectrum versus ordinary convolution output; no allocations during spectrum installation; maximum-sized WASM installation timings against a 2.667 ms quantum; low-level volume step slew; failed-start contexts closed and repeated starts coalesced; SSE error/truncation rejects before executing incomplete tools.
## Manual test steps
- [ ] Play while switching built-in/custom cabinets rapidly; last selection wins without crackle.
- [ ] Deny microphone permission, retry, and double-click Start; one engine only.
- [ ] Stop a streaming assistant reply; partial text stays visible with a cancellation notice.
- [ ] Render a delay/reverb tail in a native host and automate Champ volume quietly.
## Out of scope
Circuit tone changes are PR 3. No paid model calls or golden updates.
## What actually happened
Dedicated worker uses the same C++ normalization and FFT implementation. The render thread installs bounded spectra into reserved buffers and flips at the fade zero. Removed pedal handles enter a high-water reuse pool until context destruction, so removing/re-adding cannot free WASM state in the callback. Added abortable startup with cleanup, a synchronous double-start guard and reconciliation of intervening rig edits; streaming completion/error checks, cancellation and timeout; per-sample Champ volume smoothing; native prepared scratch/chunking and a conservative 60-second tail.
## Measured results
- Spectrum installation: zero allocations and exact sample equality across 137000 samples including dirty-buffer reuse and 1/1024/4096/16384-sample IRs.
- Committed WASM compiler time 13.71/54.25/202.81 ms for builtin/4096/16384 samples (now on Worker). Median C-ABI install 0.018/0.027/0.074 ms; maximum 0.271 ms over 100 calls each. These host timings exclude browser scheduling/structured-message overhead.
- Champ volume step 0.10→0.20 at 0.001 V: 13.814× → 0.967× steady slew.
- Web TypeScript/build passes; integration suites pass without paid calls. Full core suite passes: 34 executables, with seven existing XFAIL ledgers skipped (747.66 seconds).
- Browser attempted but Chromium executable could not be installed; stopped repeated launch failures. Native configure blocked by missing pkg-config/system libraries; package installation unavailable in this environment. DAW listening/host behavior is not verified.
## Files created / modified
See diff.
## Deferred to next session
Fresh pedal creation and changing oversampling can still prepare DSP on the render thread. This PR removes cabinet FFT work and retirement frees; it does not claim the entire worklet is now allocation-free. A fully prepared voice pool or shared-memory worker architecture needs a separate design. Native/browser manual gates remain as above.
## Status
- [x] Complete; browser/native manual gates remain documented.
