# Levi Voice Chat 0.3.1

**Password-protected group voice chat for Minecraft Bedrock on LeviLauncher Android.**

A native Android ARM64 LeviPack for Bedrock 1.26.70. Players speak together in named groups. There is **no proximity audio** and no Minecraft position tracking.

## The menus

The client now has two separate Mod Menu modules:

### Voice Chat Groups

This is the actual group menu, with three purpose-specific tabs:

- **Create Group** — enter a new group name and password, then choose **Create Group & Connect**. The server refuses to create a name that already exists.
- **Join Group** — enter an existing group name and its password, then choose **Join Group**. Joining does not silently create a missing group.
- **Server** — configure the shared relay hostname, port, TLS certificate fingerprint, and nickname. The single **Leave Voice Group** action is here.

Group names are case-insensitive. Passwords are held in memory by the client and are not written to its settings file. Create and Join each show only their own form and action; shared server controls are not repeated.

### Voice Chat Settings

Settings contains:
- **Microphone** — check whether LeviLauncher can open the Android microphone. The check opens and immediately closes an input stream; it does not record. When access is blocked, Android Settings instructions are shown.
- **Appearance** — choose Comfortable, Compact, or High Contrast HUD button styling.
- **Controls** — choose the keyboard shortcut for the mute toggle (default: M).

Group names, passwords, relay details, and join/create actions are not placed in Voice Chat Settings.

Two in-game touchscreen buttons are available:
- **MUTE** — a toggle. When active, your microphone is muted and no voice packets are sent. When inactive, your microphone is unmuted and voice is sent to the group. The configured keyboard shortcut operates this same toggle.
- **GROUP** — toggles an in-game roster overlay directly over Minecraft. It shows each connected member's nickname and whether their microphone is muted or unmuted. Tap GROUP again to close it; it does not open LeviLauncher's Mod Menu.

You do not need to hold a push-to-talk button; when connected and unmuted, the microphone is live.

## Voice and security

- Android microphone capture and speaker playback using AAudio.
- Opus voice at 48 kHz mono with 20 ms frames.
- A single mute toggle: unmuted members send live microphone audio; muted members send no voice packets.
- TLS WebSocket transport with a pinned SHA-256 server-certificate fingerprint.
- Group passwords stored by the server as salted scrypt hashes.
- A server-enforced maximum of **10 connected members per group**.
- No proximity audio, player-position hooks, or 3D spatial attenuation.

## Target and package

- Minecraft Bedrock 1.26.70
- LeviLauncher for Android
- ARM64 (arm64-v8a)
- One .levipack
- No Windows, LeviLamina, or .mcpack build

## A relay server is required

The LeviPack is the Android client. It does not host an internet voice server inside Minecraft. A separately hosted Levi Voice Chat relay is required and must be reachable over TLS by all group members.

See [Server Setup](server/README.md) for deployment and [Android Menu Setup](native/README.md) for the in-game controls. There is no public default server address; a group admin must host one.

## Build and testing status

GitHub Actions builds the ARM64 .levipack, validates the package structure and ELF architecture, and runs relay integration tests for creating, joining, passwords, voice forwarding, and the 10-user maximum. Successful pushes publish a rolling development release at [GitHub Releases](https://github.com/rahafburghli-wq/Levi-voice-chat-/releases).

CI passing is not the same as a real-device test. This remains a development build until the new tabs, microphone permission, and two-way voice have been confirmed on Android devices.
