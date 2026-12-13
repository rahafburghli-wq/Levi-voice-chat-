# Levi Voice Chat 0.3.2-beta.1

**Group voice chat for Minecraft Bedrock on LeviLauncher Android.** Create public or password-protected voice groups, talk with up to 10 players, and see the live group roster in-game.

Levi Voice Chat is an Android ARM64 native mod for Bedrock 1.26.70. It uses a separately hosted TLS WebSocket relay. It has no proximity audio and does not track Minecraft player positions.

## Features

- Separate **Create Group**, **Join Group**, **Server**, and **Group Members** tabs.
- **Optional passwords:** leave the password blank for a public group that anyone can join by name; use 8–128 characters for a protected group.
- Server-enforced maximum of **10 connected members per group**.
- In-game **MUTE** toggle and **GROUP** roster button.
- Roster shows each member's nickname and live muted/unmuted status.
- Configurable keyboard shortcut for MUTE (default: **M**).
- Open microphone while unmuted; muted clients send no voice packets.
- Opus mono voice at 48 kHz with 20 ms frames.
- Android microphone permission check and HUD appearance settings.
- TLS WebSocket connection with a pinned SHA-256 certificate fingerprint.

## System requirements

- Minecraft Bedrock **1.26.70**.
- Android device with **ARM64 / arm64-v8a**.
- LeviLauncher Android **v1.7.3** is the intended launcher target for this release. Native loading and gameplay still require real-device verification.
- Internet access to a separately hosted Levi Voice Chat relay.
- Microphone permission and an audio output device.

This release targets Bedrock 1.26.70 and Android ARM64. It has passed automated build and relay tests, but has **not yet been verified in a real two-device Android voice call**.

## Installation

Once the LeviMC Resources listing is published, open the mod on LeviMC and select **Install → Install with LeviLauncher**. It can also be found through **LeviLauncher → Resource Hub → LeviMC**.

For manual installation, download **LeviVoiceChat.levipack** from the GitHub release, import it into LeviLauncher, and enable **Voice Chat Groups**. The catalog uses the separate root-layout **LeviVoiceChat.mcmod** package.

## Settings and controls

### Voice Chat Groups

- **Create Group:** choose a unique name. Leave the password blank for a public group, or enter 8–128 characters for a protected group.
- **Join Group:** enter the group name. A public group needs no password; a protected group needs its password.
- **Server:** configure the shared relay host, TLS port, certificate fingerprint, and nickname. Use **Leave Voice Group** to disconnect.
- **Group Members:** shows the current roster and microphone state.

### In-game controls

- **MUTE:** toggles your microphone. Active means muted; inactive means unmuted.
- **GROUP:** opens or closes the in-game roster overlay.
- **Keyboard shortcut:** defaults to **M** and toggles the same mute state.

### Voice Chat Settings

- **Microphone:** the permission check opens and immediately closes an Android input stream. It checks access without recording. If blocked, allow microphone access in Android app permissions.
- **Appearance:** Comfortable, Compact, or High Contrast HUD button styling.
- **Controls:** configure the mute keyboard shortcut.

The group password is held in client memory only and is not written to the settings file. Protected-group passwords are stored on the relay as salted scrypt hashes. The current launcher text input does not mask password characters.

## Relay server

A separately hosted relay is required; the mod does not host a voice server inside Minecraft. All players in a group must use the same relay host, port, and certificate fingerprint. See [server/README.md](server/README.md) for deployment instructions.

## Compatibility and limitations

- Android ARM64 only; there is no Windows, LeviLamina, or .mcpack build.
- Voice is group-based, not proximity-based. Players do not need to be near each other in Minecraft.
- Maximum 10 connected members per group.
- A public group can be joined by anyone who knows its name; a protected group requires its password.
- A relay server must be hosted and maintained separately.
- Two-way microphone capture and audible playback still need confirmation on physical Android devices for this release.

## Troubleshooting

- **Cannot join:** check the group name, whether it already exists, and whether a password is required. Public groups use a blank password.
- **Room full:** each group allows up to 10 connected members.
- **No microphone:** check Android Settings → Apps → LeviLauncher → Permissions → Microphone, then run the in-mod permission check.
- **No voice playback:** confirm both clients use the same relay and group, have unmuted themselves, and that the relay's TLS certificate fingerprint is correct.
- **Connection rejected:** verify the relay hostname, port, certificate, and network/firewall access.

## Credits

- [LiteLDev / LeviLauncher Android preloader](https://github.com/LiteLDev/preloader-android) for the native mod interface.
- [Opus](https://opus-codec.org/) by Xiph.Org for voice encoding.
- [Mbed TLS](https://github.com/Mbed-TLS/mbedtls), [nlohmann/json](https://github.com/nlohmann/json), [fmt](https://github.com/fmtlib/fmt), [Boost.PFR](https://github.com/boostorg/pfr), and [magic_enum](https://github.com/Neargye/magic_enum) for supporting libraries.

## Contact

Report bugs and compatibility issues in the [GitHub issue tracker](https://github.com/rahafburghli-wq/Levi-voice-chat-/issues).

## License

This repository currently does not include a separate LICENSE file. Do not assume that source-code reuse or redistribution is granted. Third-party dependencies retain their respective licenses.
