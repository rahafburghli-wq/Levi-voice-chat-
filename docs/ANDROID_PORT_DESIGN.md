# Android group voice chat design

## Goal and scope

Build a native LeviLauncher Android mod for Bedrock 1.26.70, ARM64 only, distributed as one `.levipack`.

The feature is password-protected group voice chat. Every room has a hard maximum of 10 connected members, enforced by the relay server.

Out of scope:
- Proximity audio or 3D spatial attenuation.
- Minecraft player-position or view-angle hooks.
- Windows or LeviLamina builds.
- A resource-pack-only implementation.

## Architecture

### Android LeviPack client

The native `preload-native` module integrates with LeviLauncher's Mod Menu and HUD buttons. It provides text settings for server host/port, TLS SHA-256 fingerprint, nickname, group name, and group password.

The Android audio engine uses AAudio to capture microphone samples and play received audio. It uses Opus at 48 kHz mono with 20 ms frames. Push-to-talk sends audio only while the PTT HUD button is held; mute suppresses all outgoing voice.

### Secure transport

The client connects to `wss://HOST:PORT/voice` over TLS. The exact peer certificate is checked against the configured SHA-256 fingerprint before group credentials are sent. The client then performs a WebSocket upgrade and sends a JSON join request containing the group, nickname, and password.

The relay sends room state as JSON and forwards binary Opus frames to other members. Voice frames are not routed based on Minecraft coordinates or distance.

### Group password and member limit

The first player to join a previously unused group name creates its password record. The relay stores a random salt and a scrypt hash in `groups.json`; it does not store plaintext passwords. Later clients must prove knowledge of the same password.

The active room is hard-capped at 10 clients on the relay. If it already has 10 connected members, the relay rejects and closes the 11th connection. The client cannot override this server-side decision.

Group names are case-insensitive. Group records remain after the active room empties, so a later group with the same name must use the original password. To reset a group's password, the relay administrator removes that group's hash record from the data file while the server is stopped.

## Flarial source assessment

Flarial's public Mumble Link code provides a Minecraft-to-Mumble positional bridge, but its helper uses Windows shared-memory and Winsock APIs. Since this project explicitly has no proximity behavior, that bridge is unnecessary and is not included. The Android client uses a direct group-room voice transport instead.

## Source layout

- `native/src/VoiceChat.cpp` — lifecycle registration, Mod Menu controls, AAudio, Opus, TLS, and WebSocket client.
- `native/CMakeLists.txt` — Android ARM64 build and LeviPack packaging.
- `server/server.js` — TLS WebSocket relay and group authentication.
- `server/test/voice-server.test.js` — password, forwarding, and 10-member-cap integration test.

## Release gate

- ARM64 ELF and `.levipack` structure validation.
- Relay integration tests for password checks, voice forwarding, and 11th-user rejection.
- Import/enable/disable test in LeviLauncher.
- Microphone permission and mute/push-to-talk tests.
- Two-way voice test with at least two Android clients.
- Lifecycle cleanup on disconnect, app pause/resume, world exit, and mod disable.

CI passing is necessary but does not replace physical Android testing. Development builds must remain labelled as such until the device tests pass.
