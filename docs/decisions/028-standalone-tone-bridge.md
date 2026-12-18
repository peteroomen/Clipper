# 028. Host the first tone bridge in the standalone editor

A web tutor needs to change a local rig while live monitoring stays native.
The standalone editor owns the opt-in session. A single loopback worker handles
bounded, bodyless HTTP requests. It hands allowed commands to a message-thread
callback. The audio thread receives the usual processor parameter and board
updates. No sockets, keys or browser dependencies enter the DSP core.

ToneBridge owns the session and transport. ToneControls owns Clipper presets,
the control allowlist and one undo snapshot. A future independent process can
replace the callback with IPC and keep the adapter in Clipper. Editor lifetime
currently bounds the connection. Background launch, plug-in routing, discovery,
shared memory and live AI tool selection are separate work.
