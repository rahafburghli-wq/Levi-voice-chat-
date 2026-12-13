# Levi Voice Chat

**Password-protected group voice chat for Minecraft Bedrock on LeviLauncher Android.**

A native Android ARM64 LeviPack for Bedrock `1.26.70`. Players join named, password-protected voice groups. Everyone in a group can hear one another; there is **no proximity audio** and no Minecraft position tracking.

## Features in the source

- Android microphone capture and speaker playback using AAudio.
- Opus voice encoding/decoding at 48 kHz mono with 20 ms frames.
- Hold-to-talk and mute controls in LeviLauncher's Mod Menu / HUD buttons.
- TLS WebSocket transport with a pinned SHA-256 server-certificate fingerprint.
- Group passwords stored by the server as salted scrypt hashes.
- A server-enforced maximum of **10 connected members per group**.
- Server integration tests for password checks, voice packet relay, and rejection of the 11th member.

## Target and package

- Minecraft Bedrock 1.26.70
- LeviLauncher for Android
- ARM64 (arm64-v8a)
- One `.levipack`
- No Windows, LeviLamina, or `.mcpack` build

## A relay server is required

The LeviPack is the Android client. It does not host an internet voice server inside Minecraft. A separately hosted Levi Voice Chat relay is required and must be reachable over TLS by all group members.

See [Server Setup](server/README.md) for deployment and [Android Mod Setup](native/README.md) for the in-game settings. There is no public default server address; a group admin must host one.

The first person to join a new group name reserves that name with the chosen password. Other players must enter the same group name and password. The relay—not the client—enforces the 10-user maximum.

## Releases and testing status

GitHub Actions builds the Android ARM64 `.levipack`, validates the package structure and ELF architecture, and runs relay integration tests. Successful pushes to `main` publish a rolling development release at [GitHub Releases](https://github.com/rahafburghli-wq/Levi-voice-chat-/releases).

A successful CI build is not the same as a real-device test. The first release remains a development build until microphone permission, LeviLauncher import, and two-way voice have been confirmed on Android devices.

## Project structure

- `native/` — LeviLauncher preload-native module and Android audio/network client.
- `server/` — TLS WebSocket room relay and integration tests.
- `docs/` — design notes and group behavior.
