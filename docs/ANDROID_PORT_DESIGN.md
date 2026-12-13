# Android LeviPack port design

## Goal and constraints

Build a native Android LeviLauncher mod for Bedrock 1.26.70, ARM64 only, distributed as one `.levipack`. The mod must own the complete client-side voice path: microphone input, Opus encoding, Mumble-compatible networking, decoding, playback, and Minecraft positional data.

Do not ship the Windows helper, a Windows DLL, a LeviLamina package, a resource pack pretending to implement voice, or a non-functional placeholder release.

## What the Flarial source actually provides

The Flarial reference has two distinct pieces:

1. `flarialmc/dll-oss` contains the Bedrock-side Mumble Link module. Its implementation reads the local player's position, yaw/pitch, name, and a context string, then sends those values to a local helper over TCP port 5080.
2. `flarialmc/mumble` contains the Windows helper. It listens on localhost:5080 and writes the values into the Windows `MumbleLink` shared-memory mapping for Mumble's Link plugin.

The helper uses Windows-only APIs such as Winsock, `OpenFileMappingW`, and `MapViewOfFile`. That transport and shared-memory bridge cannot be used on Android. The Flarial code also does not implement microphone capture or voice transport; Mumble provides those.

The Android port therefore needs to retain the positional-data concept, not copy the Windows implementation verbatim.

## Proposed Android architecture

### 1. LeviLauncher native module

- Build an ARM64 `preload-native` module using the LeviLauncher Android preloader.
- Use the native lifecycle and Mod Menu APIs for enable/disable, persistent settings, and in-game controls.
- Target Bedrock 1.26.70 in the manifest.
- Keep all runtime code in the packaged native library; do not assume the .levipack can add Java/Kotlin classes to LeviLauncher's APK.

### 2. Android audio engine

- Capture mono PCM at 48 kHz from the Android microphone with the platform audio APIs.
- Encode/decode voice with Opus.
- Play received audio through Android's low-latency output path.
- Add a jitter buffer, packet-loss concealment, echo handling where available, and safe audio-thread shutdown.
- Respect the microphone permission and Android audio-focus/lifecycle behaviour. Never open the microphone until the user enables voice chat.

### 3. Mumble-compatible session and transport

- Implement Mumble TCP/TLS control messages and authentication.
- Implement UDP voice framing and OCB2-AES128 packet protection, with TCP tunnelling fallback.
- Use the Mumble protobuf definitions and Opus voice format.
- Validate server certificates and handle disconnect/reconnect states.
- Do not invent a proprietary server protocol and call it Mumble-compatible.

The official `mumble-voip/libmumble` project provides useful C++ primitives for connection, UDP/TCP transport, cryptography, and Opus. It is not by itself a complete drop-in voice client; session state, Mumble messages, and the Android audio pipeline still need to be integrated.

### 4. Minecraft positional bridge

- Obtain the local player's world position and view orientation through a verified Android/Bedrock hook for the target game version.
- Build a stable context identifier from the current multiplayer server/session so users in different worlds do not hear each other positionally.
- Publish position, orientation, identity, and context to the Mumble client at a modest update rate.
- Convert Bedrock's coordinates/orientation into Mumble's coordinate convention and test with two clients in the same world.
- If no safe 1.26.70 position hook is available, keep voice chat functional without positional effects and mark proximity mode unavailable; do not guess offsets or crash the game.

## Upstream references

- Flarial Bedrock module: https://github.com/flarialmc/dll-oss
- Flarial Mumble Link helper and setup: https://github.com/flarialmc/mumble
- Mumble positional audio data and context: https://www.mumble.info/documentation/user/positional-audio/
- Mumble native Link integration: https://www.mumble.info/documentation/developer/positional-audio/link-plugin/
- Official C++ library: https://github.com/mumble-voip/libmumble
- Android Mumble client reference (Kotlin application, not a LeviPack library): https://github.com/Womsxd/mumdroid
- LeviLauncher Android native-mod example: https://github.com/LiteLDev/LeviLauncher-Android/tree/main/examples/full-cpp-mod

## Milestones

1. **Build scaffold:** native ARM64 LeviPack, version-gated manifest, CI build, package validation.
2. **Audio proof:** microphone capture, Opus loopback, speaker playback, mute and push-to-talk.
3. **Network proof:** connect to a test Mumble server, authenticate, send and receive voice, UDP/TCP fallback.
4. **Minecraft bridge:** verified Bedrock 1.26.70 position/orientation source and matching context.
5. **Integration test:** two Android clients in the same Bedrock server, proximity volume/direction, reconnect, permission denial, and background/resume cases.
6. **Release:** publish only after the actual ARM64 package is inspected and the end-to-end voice test passes.

## Release gate

A successful CMake build or a valid ZIP archive is not proof of working voice chat. A release must pass all of these:

- ARM64 ELF and LeviPack structure validation.
- Import/enable/disable test in LeviLauncher.
- Microphone permission and mute/push-to-talk tests.
- Two-client voice test against a real Mumble-compatible server.
- Positional direction and distance test in the same Bedrock world.
- No crash on world leave, server disconnect, app pause/resume, or mod disable.
