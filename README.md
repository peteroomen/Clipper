# Tonesmith
An AI-assisted Guitar Rig Sim

## Native standalone and browser control

Build and launch on macOS with `bash scripts/native.sh`. Choose **Bridge off**
to try the [local browser control panel](docs/TONE-BRIDGE.md). This optional
service controls the native rig and starts disabled.

## Mac desktop app

A native macOS wrapper lives in [`electron/`](electron/): it runs the same proxy
as `npm run server` in-process and loads the built web app in an Electron window
(the same Chromium the test suite uses). Build a `.dmg` on your Mac with
`cd web && npm run build && cd ../electron && npm install && npm run dist:mac`.
See the **"Mac app (Electron)"** section of
[`docs/DEVELOPMENT.md`](docs/DEVELOPMENT.md) for the dev loop, API-key setup, and
the unsigned-app first-launch note.
