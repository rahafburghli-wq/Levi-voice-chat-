# Android group voice chat design

## Goal and scope

Native LeviLauncher Android mod for Bedrock 1.26.70, ARM64 only, distributed as one .levipack.

The feature is password-protected group voice chat. Every room has a hard maximum of 10 connected members, enforced by the relay. Proximity audio and Minecraft position tracking are out of scope.

## Menu structure

The Mod Menu has two separate modules:

### Voice Chat Groups

Uses the Mod Menu's V2 config schema to provide real horizontal category tabs:

- **Create Group** — relay connection details, nickname, new group name, new password, and a create/connect action.
- **Join Group** — relay connection details, nickname, existing group name, password, and a join action.

The Create action reserves a new name. The Join action only accepts an existing name. Both tabs include a leave action. Password fields exist only in the group menu and stay in process memory; they are not stored in the config file.

### Voice Chat Settings

Contains only a microphone permission check and an appearance selector. The microphone check opens and closes an AAudio input stream without recording. Appearance changes the VC, Mute, and PTT HUD button styling.

## Android audio and transport

The native preload-native module uses AAudio to capture microphone samples and play received audio. Opus is 48 kHz mono with 20 ms frames. Push-to-talk sends audio only while the PTT HUD button is held; mute suppresses all outgoing voice.

The client connects to wss://HOST:PORT/voice over TLS. The exact peer certificate is checked against the configured SHA-256 fingerprint before group credentials are sent. The WebSocket relay forwards binary Opus frames only to members of the same room.

## Group authentication and member limit

The first Create Group request reserves a previously unused group name. The relay stores a random salt and a scrypt hash; it does not store plaintext passwords. A second Create request for that name is rejected. Join Group requires an existing record and a matching password.

The active room is hard-capped at 10 clients on the relay. If it already has 10 connected members, the relay rejects and closes the 11th connection. The client cannot override this server-side decision.

## Release gate

- ARM64 ELF and .levipack structure validation.
- Relay integration tests for create/join separation, password validation, voice forwarding, and 11th-user rejection.
- Mod Menu test of the two group tabs and the separate Settings module.
- Microphone permission check, mute, and push-to-talk tests.
- Two-way voice test with at least two Android clients.
- Lifecycle cleanup on disconnect and mod disable.

CI passing is necessary but does not replace physical Android testing. This remains a development build until the device tests pass.
