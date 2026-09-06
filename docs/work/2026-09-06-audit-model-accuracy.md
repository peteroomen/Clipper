# Audit 3/4: model accuracy

User-approved tone-change slice. Base: audit audio reliability.

## Plan and reference
Correct the 5F1 22 kΩ secondary-to-V1B cathode feedback, B1–10 kΩ–B2–22 kΩ–B3 ladder, shared B3 triode supply, screen's B2 supply and 220 kΩ power grid leak. Source: original Fender drawing at https://robrobinette.com/images/Guitar/HowAmpsWork/5F1_Schematic.gif . Retain the existing V1A bypassed production variant and document it explicitly. Correct Decade's top control to the ±12 dB shelf specified by https://www.jimdunlop.com/content/manuals/M108S.pdf .

## Acceptance
Externally grounded topology and DC KCL assertions; feedback reduces small-signal gain; reset/block invariance and supported sample rates remain valid. Shelf rises monotonically to its plateau and boost/cut are reciprocal. Rebuild WASM; run affected suites and shared-core regressions. No golden reblessing.

## Scope limits
These are circuit-informed reconstructions, not validated captures of individual hardware units. The 16 kHz shelf turnover/order is reconstructed because the manual specifies no transfer function. Champ OT ratio/bandwidth and rectifier source remain reconstructed; preamp supply is a DC operating point (dynamic B3 ripple/load modulation remains unmodeled). The feedback resistor's DC loading stays connected when the test-only AC loop is opened.

## Status
Implementation complete. Champ, EQ, shared Triode and denormal suites pass. Volume smoothing and shared golden regressions pass (reference renders 107.89 s). TypeScript passes; Vite retry underway after a host library error. WASM rebuilt without golden updates.

Measured feedback gain reduction 6.486 dB; shared B3 / B2 current-balance assertions pass. Champ ragged blocks and reset are sample-exact; supported-rate spread 0.026 dB, no silent-tail subnormal samples. Power section 4.82 W, composed amp 3.10 W, normalized peak 0.9157. The full-amp power shortfall remains documented. EQ shelf +6.000 dB at reconstructed 16 kHz turnover and +11.796 dB at 23 kHz; reciprocal cut error <0.05 dB.

Tests that embedded the old wrong topology were explicitly corrected: no-feedback bit identity became a gain-reduction test; shared-rail fitted-voltage assertions became sourced KCL checks; >12% distortion at volume 0.30 was retired while monotonic drive and touch cleanup remain; default staging now prevents excessive volume but does not fit circuit gain to another model. Full details in docs §78.

Manual gate: compare calibrated DI reamps/listening against a documented hardware unit. Native/browser availability limits from PR 2 remain.
