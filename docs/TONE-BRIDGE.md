# Control native Clipper from a browser

This opt-in service runs inside the JUCE standalone editor. Audio stays on the
native interface. Closing the editor or turning the bridge off ends the session.
The current rig stays loaded. AU, VST3 and Electron do not start listeners.

## Try it on a Mac

1. Build this branch with `bash scripts/native.sh`. This launches the new
   standalone app. Select the interface, start with low monitor volume and
   save anything you need before changing rigs.
2. Select **Bridge off → Browser test panel**. Use **Copy session key**.
3. Open **Bridge: Test → Open test panel**. Confirm the address is
   `http://127.0.0.1:48763/`. Paste the session key and press **Connect**.
4. Press **Paranoid** to put an SD drive in front of the JCM800 and Brit 4×12.
   Try **Downtown** for a bright Twin with a clean 2×12. These are starting
   points inspired by early Sabbath and post-punk sounds.
5. Press **Undo** to go back one bridge edit. Move the treble slider, then
   change a knob in Clipper and press **Refresh rig** to read the current state.
6. Choose **Disconnect and turn off** in Clipper. Reconnecting generates a new
   key. Treat it as a password. Copying a key puts it on the system clipboard.

A busy port usually means another instance is connected. If the test page
cannot pair, check the selected origin and copy the current key again.
The panel only works in test mode.

## Web integration

The Riff and Verse menu choices authorise one origin at a time. Their sites
still need a client. Configure the exact production origins in ToneBridge::origin
when domains change. For an integration, ask the player to choose the matching
origin in Clipper and paste the session key into the local browser UI. Only
send commands after an explicit player request. Keep the key in memory and
out of chat, model prompts, logs, analytics, URLs and server requests.

```js
async function clipper(command, sessionKey) {
  const response = await fetch('http://127.0.0.1:48763/v1/' + command, {
    method: 'POST',
    headers: { Authorization: 'Bearer ' + sessionKey },
    credentials: 'omit',
    redirect: 'error',
    signal: AbortSignal.timeout(5000)
  })
  if (!response.ok) throw new Error('Clipper returned ' + response.status)
  return response.json()
}
```

Use the browser on the same computer as Clipper. A hosted API cannot reach the
player's loopback address. Allow the loopback endpoint in the site's connect-src
policy. Browser support for HTTPS to HTTP loopback varies. Local network
permission may be required. Don't disable browser security to get around it.

| Bodyless POST command | Action |
| --- | --- |
| state | Read amp, cabinet, pedal type IDs, supported presets, writable controls, selected settings and undo availability |
| preset/paranoid | Load the British rig |
| preset/downtown | Load the bright clean rig |
| set/treble/63 | Set one control to 63 percent |
| undo | Restore the fields affected by the last successful bridge edit |

The settings use native parameter IDs. Knob values are 0 to 1 in responses.
Write an integer from 0 to 100 for bass, middle, treble, reverb, jcmGain or
jcmPresence. Some controls are voice-specific. Cabinet and pedal integers
follow CabChoice and PedalType in native/src/ClipperEngine.h. The state is
a summary. It contains no IR file paths or complete project data.

The response reflects the processor settings on the message thread. An audio
block or cabinet fade may still be in progress. Commands are serial. After a
timeout read state before retrying. A 400 response indicates malformed input,
an unsupported command or unavailable undo. A 403 indicates an invalid
origin or credential. Browsers can hide this status when CORS fails.

## Verification

Build the clipper_bridge_test target and run
`ctest --test-dir native/build -R clipper_bridge --output-on-failure`.
For manual browser testing without audio hardware, run the test executable
with `--panel` locally. It prints its own temporary key to the terminal and
serves the real processor without an audio stream until interrupted. Keep
that terminal private.
