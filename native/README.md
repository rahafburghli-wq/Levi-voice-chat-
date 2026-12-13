# Android LeviPack setup and development

## Target

- LeviLauncher Android, ARM64 (arm64-v8a)
- Bedrock 1.26.70
- One native `.levipack`
- LeviLauncher must have microphone permission.

## In-game setup

1. Deploy a relay server using `../server/README.md`.
2. Get the server's TLS certificate SHA-256 fingerprint. The command is in the server README.
3. Import the Android `.levipack` and enable **Levi Voice Chat**.
4. In the module settings, fill in:
   - **Voice Server Host** — DNS hostname only, without `https://`.
   - **Voice Server Port** — normally `443`, or the relay's configured port.
   - **TLS Certificate SHA-256** — 64 hex characters from the server certificate's DER SHA-256 fingerprint.
   - **Nickname** — a name up to 24 characters.
   - **Group Name** — the shared room name.
   - **Group Password** — the same 8–128 character password used by everyone in that group.
5. Press the **VC** HUD button to connect. The server confirms the group and current member count.
6. Hold **PTT** to speak. Tap **M** to mute/unmute. Tap **VC** again to leave.

The group is created by the first player who joins that name. Its password hash is stored by the relay. Group names are case-insensitive. Rooms are hard-capped at 10 users on the relay, so a client cannot bypass the limit.

## Security and privacy

- The client requires TLS and refuses to connect unless the peer certificate SHA-256 fingerprint matches the configured pin.
- The group password is sent only inside the pinned TLS connection.
- The mod's own `config/config.json` does not contain the group password. It must be entered again if the Mod Menu does not retain the text control.
- The relay stores a salted scrypt hash, not the raw group password.
- Never commit TLS private keys, live passwords, or certificate private material to GitHub.
- If Android blocks microphone access, grant LeviLauncher microphone permission in Android app settings.

## Android build

The GitHub Actions workflow checks out the pinned LeviLauncher Android preloader, configures the Android NDK for `arm64-v8a`, builds Opus and Mbed TLS, links the native mod, and packages:

- `levi_voice_chat/manifest.json`
- `levi_voice_chat/liblevi_voice_chat.so`
- `levi_voice_chat/config/config.json`
- `levi_voice_chat/config/config.schema.json`

## Audio behavior

- 48 kHz, mono, signed 16-bit PCM capture/playback.
- Opus voice frames at 20 ms.
- Push-to-talk only; no voice is sent while PTT is released or mute is enabled.
- Voice frames are relayed to other members in the same room.
- No proximity effects, player coordinates, yaw/pitch, or Minecraft render hooks.

## Verification status

CI covers native compile/package checks and relay-server integration tests. The native mod still needs end-to-end testing in LeviLauncher on a physical Android device, including microphone permission, lifecycle cleanup, and a real two-device voice call. Until those checks pass, the release is a development build, not a fully device-certified release.
