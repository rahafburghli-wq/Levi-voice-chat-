# Levi Voice Chat 0.3.3-beta.4

**Always-on group calls for Minecraft Bedrock on LeviLauncher Android.** Create public or password-protected voice groups and talk with up to 10 players. Creating or joining a group automatically puts you in its live voice call—there is no separate call button, ringing, or accept step.

Levi Voice Chat is an Android ARM64 native mod for Bedrock 1.26.70. It uses a separately hosted TLS WebSocket relay. It has no proximity audio and does not track Minecraft player positions.

## Features

- Dedicated in-game **GROUP** panel with separate **Create**, **Join**, **Members**, and **Server** tabs.
- **Optional passwords:** leave the password blank for a public group that anyone can join by name; use 8–128 characters for a protected group.
- Password characters are masked in the in-game panel; group passwords are held in client memory only and are not written to the config file.
- Server-enforced maximum of **10 connected members per group**.
- Refined **MUTE** and **GROUP** HUD buttons. MUTE has a clear muted appearance.
- Live group-call roster showing each member's nickname and microphone status.
- **Automatic calls:** successfully creating or joining a group immediately connects you to the shared live call. MUTE only silences your microphone; leaving the group ends the call.
- Configurable keyboard shortcut for MUTE (default: **M**).
- Open microphone while unmuted; muted clients send no voice packets.
- Opus mono voice at 48 kHz with 20 ms frames.
- Android microphone permission check that requests permission through the active Minecraft Activity. The Android permission prompt is displayed over the running game.
- TLS WebSocket connection with a pinned SHA-256 certificate fingerprint.

## System requirements

- Minecraft Bedrock **1.26.70**.
- Android device with **ARM64 / arm64-v8a**.
- LeviLauncher Android **v1.7.8**.
- Internet access to a separately hosted Levi Voice Chat relay.
- Microphone permission and an audio output device.

This version has an automated Android build and relay tests, but it has **not yet been verified in a real two-device Android voice call**. The permission prompt and custom in-game panel also require physical-device testing.

## Installation

Once the LeviMC Resources listing is published, open the mod on LeviMC and select **Install → Install with LeviLauncher**. It can also be found through **LeviLauncher → Resource Hub → LeviMC**.

For manual installation, download **LeviVoiceChat.levipack** from the GitHub release, import it into LeviLauncher, and enable **Voice Chat Groups**. The catalog uses the separate root-layout **LeviVoiceChat.mcmod** package.

## In-game GROUP panel

Tap **GROUP** while in a world to open the panel. Its tabs have separate purposes:

- **Create:** choose a unique group name and optionally set a password. Blank means public.
- **Join:** join an existing group by name; enter a password only when the group is protected.
- **Members:** view everyone in the live call and choose **End Call & Leave Group**.
- **Server:** configure the separate voice-chat relay host, TLS port, certificate fingerprint, and nickname. This is **not your Minecraft world server**; everyone in the voice group must use the same relay details. The tab also includes **Check Mic**.

Tap **X** or tap outside the panel to close it. Taps on empty panel areas, labels, and helper text are ignored so they do not dismiss the menu. Tap a field to open the Android keyboard. Password characters are masked in the panel.

## In-game controls

- **MUTE:** toggles only your microphone. You stay in the group call while muted.
- **GROUP:** opens the in-game group panel. When you successfully create or join a group, the voice call starts automatically.
- **Keyboard shortcut:** defaults to **M** and toggles the same mute state.

## Voice Chat Settings

- **Microphone:** press **Check Microphone Permission**. If permission is missing, Android displays its native microphone permission dialog over Minecraft. If Android has permanently blocked further prompts, allow Microphone in LeviLauncher app permissions in Android Settings.
- **Appearance:** Comfortable, Compact, or High Contrast HUD button styling.
- **Controls:** configure the mute keyboard shortcut.

Protected-group passwords are stored on the relay as salted scrypt hashes. Client password fields are held in memory only and are not written to the settings file.

## Relay server

A separately hosted relay is required; the mod does not host a voice server inside Minecraft. All players in a group must use the same relay host, port, and certificate fingerprint. See [server/README.md](server/README.md) for deployment instructions.

## Compatibility and limitations

- Android ARM64 only; there is no Windows, LeviLamina, or mcpack build.
- Voice is group-based, not proximity-based. Every connected member of a group is in the same live call, regardless of where they are in Minecraft. There is no separate call invitation or accept step.
- Maximum 10 connected members per group.
- A public group can be joined by anyone who knows its name; a protected group requires its password.
- A relay server must be hosted and maintained separately.
- Two-way microphone capture and audible playback still need confirmation on physical Android devices for this version.

## Troubleshooting

- **Cannot join:** check the group name, whether it already exists, whether a password is required, and the shared relay settings.
- **Room full:** each group allows up to 10 members.
- **Microphone prompt does not appear:** Android may have permanently blocked permission requests. Open Android Settings → Apps → LeviLauncher → Permissions → Microphone and choose Allow.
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