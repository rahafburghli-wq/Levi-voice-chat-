# Android LeviPack port design

## Goal and scope

Build a native Android LeviLauncher mod for Minecraft Bedrock 1.26.70, ARM64 only, distributed as one `.levipack`.

The feature is **password-protected group voice chat**, not proximity chat. Every room has a maximum of 10 connected members, enforced by the voice server.

Out of scope:
- Proximity audio or 3D spatial attenuation.
- Minecraft player-position or view-angle hooks.
- Windows or LeviLamina builds.
- A resource-pack-only implementation.

## Group model

Use a Mumble-compatible server. Each group maps to one server channel/room. A group has:
- Server address and port.
- Room/channel name.
- Group password represented by a channel access token.
- A server-enforced channel maximum of 10 users.

The client connects to the selected server, supplies the group access token during authentication, resolves the target room from the server's channel state, and joins that room. Every member uses the same server and room.

### Why the 10-member cap must be server-side

A limit stored only in a client can be bypassed by a modified client. Mumble servers expose a channel `max_users` value and enforce channel capacity during entry. Every room must be configured with `max_users = 10`; the client should also show the limit and handle a full-room rejection cleanly. Do not claim a hard 10-member cap when the server has not set it.

### Group password semantics

Mumble's interoperable mechanism for protected channel access is an access token sent in the Authenticate message. The server's channel ACLs must be configured so that possession of the group's token grants entry to that room. The client must not pretend that an arbitrary string becomes a server password automatically. A server administrator must provision the channel, its token/ACL, and its 10-user maximum.

## Flarial source assessment

Flarial's public Mumble Link code provides the idea of connecting Minecraft to a Mumble voice session, but its current positional bridge is Windows-specific:
- `flarialmc/dll-oss` reads Bedrock player position, rotation, player name, and a context string.
- `flarialmc/mumble` runs a Windows helper that writes these values into Mumble's Windows shared-memory Link plugin.

The helper uses Winsock and Windows shared-memory APIs. None of this is needed for group-only rooms, so the Android mod should not port the position-sharing code.

Flarial's module also does not implement microphone capture or the actual Mumble voice session. Those parts require an Android audio pipeline and Mumble-compatible protocol implementation.

## Proposed Android architecture

### 1. LeviLauncher native module

- Build an ARM64 `preload-native` module using the LeviLauncher Android preloader.
- Use the native lifecycle and Mod Menu APIs for module controls and persistent settings.
- Target Bedrock 1.26.70 in the manifest.
- Package the native library and configuration in a single `.levipack`.

### 2. Android audio engine

- Request microphone permission only when voice is enabled/connected.
- Capture mono PCM at 48 kHz.
- Encode/decode voice with Opus.
- Play received audio through Android's low-latency output path.
- Use a jitter buffer and packet-loss concealment.
- Handle audio focus, device changes, mute, push-to-talk, and safe shutdown.
- Stop and release microphone resources when disconnecting, disabling the mod, or leaving the game.

### 3. Mumble-compatible group session

- TLS control connection and Mumble authentication.
- Send the selected group password as an access token.
- Parse server channel/user state and identify the selected room.
- Join the room through the Mumble control protocol.
- Send and receive Opus voice packets with Mumble-compatible encryption and UDP transport.
- Support TCP tunnelling fallback when UDP voice is unavailable.
- Handle server certificate validation, disconnects, reconnects, and full-room errors.

The official `mumble-voip/libmumble` project provides C++ building blocks for connections, TCP/UDP transport, cryptography, and Opus. It is a low-level library, not a finished mobile voice client. Protocol session state, audio routing, and the LeviLauncher integration still need implementation and testing.

### 4. Group limits and UI

The in-game UI should expose server address/port, nickname, group name, group password/access token, connect/leave, mute, and push-to-talk. It should show connection state, current room, member count, and a maximum of 10.

The authoritative full-room decision must come from the server. If the server does not report or enforce a maximum, the mod must not imply the room is capped.

## Upstream references

- Flarial Bedrock module: https://github.com/flarialmc/dll-oss
- Flarial Mumble Link helper: https://github.com/flarialmc/mumble
- Official Mumble C++ library: https://github.com/mumble-voip/libmumble
- Android Mumble client reference: https://github.com/Womsxd/mumdroid
- LeviLauncher Android native-mod example: https://github.com/LiteLDev/LeviLauncher-Android/tree/main/examples/full-cpp-mod
- Mumble protocol: https://www.mumble.info/documentation/

## Milestones

1. **Native package scaffold:** ARM64 LeviPack, version-gated manifest, CI build, and package validation.
2. **Audio proof:** microphone capture, Opus loopback, speaker playback, mute, and push-to-talk.
3. **Server proof:** connect and authenticate to a test Mumble server; join a token-protected channel; send and receive voice.
4. **Room-capacity proof:** configure a test channel with max users 10; verify the 11th member is rejected by the server.
5. **LeviLauncher integration:** in-game configuration and lifecycle-safe connect/leave controls.
6. **Release:** publish only after end-to-end testing with multiple Android clients.

## Release gate

A successful CMake build or valid ZIP archive is not proof of working voice chat. A release must pass:
- ARM64 ELF and LeviPack structure validation.
- Import/enable/disable test in LeviLauncher.
- Microphone permission and mute/push-to-talk tests.
- Two-way voice test with multiple Android clients on a Mumble-compatible server.
- Correct access-token handling for protected rooms.
- Server-enforced ten-member limit, including rejection of an eleventh connection.
- No crash on world leave, disconnect, app pause/resume, or mod disable.

Do not publish a non-functional placeholder as a voice-chat release.
