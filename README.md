# Levi Voice Chat

**Password-protected group voice chat for Minecraft Bedrock on LeviLauncher Android.**

Levi Voice Chat is planned as one native ARM64 `.levipack`. It connects players to voice rooms hosted on a Mumble-compatible server. It is not a resource pack, a Windows mod, or a LeviLamina mod.

## Group system

- Players join a named voice group.
- Each group is protected by a group password/access token.
- Each group is limited to **10 connected members**.
- Groups use normal room audio: everyone in the same room can hear each other.
- No proximity audio, player-position tracking, or distance-based attenuation.

**How the 10-person limit works:** the voice server must enforce a maximum of 10 users on each room/channel. The mod will display the room limit and handle the join flow, but a client-only setting cannot stop a modified client from connecting as an eleventh member. Server-side room limits are mandatory.

## Target

- Minecraft Bedrock 1.26.70
- LeviLauncher for Android
- ARM64 (`arm64-v8a`)
- One `.levipack` package

No Windows, LeviLamina, or `.mcpack` build is planned.

## Current development status

The repository contains the Android port design and the group-chat specification. The working Android audio/network client and a tested `.levipack` release have **not** been completed yet. Do not treat the documentation or a build scaffold as a functional voice-chat release.

## Server requirement

A Mumble-compatible server is required. Each group must be configured as a separate room/channel with its own access token and a server-side maximum of 10 users. All members of a group connect to the same server and join the same room. The group password is used as the room access token; the server controls whether it grants access.

See [Group Rooms and Server Setup](docs/GROUP_ROOMS.md) for the exact model and security requirements, and [Android Port Design](docs/ANDROID_PORT_DESIGN.md) for implementation details.

## Planned in-game controls

- Server address and port
- Player nickname
- Group name
- Group password/access token
- Connect / leave group
- Mute / unmute
- Push-to-talk
- Connection and room member status

Microphone access must only be requested/used after the player chooses to connect or enable voice chat.
