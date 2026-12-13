# Android LeviPack menu setup

## Target

- LeviLauncher Android, ARM64 (arm64-v8a)
- Minecraft Bedrock 1.26.70
- Android package: `.levipack`; LeviMC catalog package: root-layout `.mcmod`

## 1. Prepare the relay

Deploy a relay server using [the server README](../server/README.md). You need its hostname, TLS port, and SHA-256 certificate fingerprint. Share those relay details with the people in your group.

## 2. Open the group menu

1. Install the mod through LeviMC Resources when its listing is live, or manually import the Android `.levipack` from the GitHub release.
2. Enable **Voice Chat Groups** in LeviLauncher.
3. Tap the **GROUP** touchscreen HUD button while in a world. The in-game panel shows every connected member's nickname and microphone status. Tap **GROUP** again to close it.

### Create Group tab

Enter a unique group name. The password is optional:
- Leave it blank to create a **public group**. Anyone who knows the group name can join.
- Enter 8–128 characters to make it password-protected.

Press **Create Group & Connect**. The relay reserves the name if it is unused.

### Join Group tab

Enter the exact group name:
- Leave the password blank for a public group.
- Enter the group's password for a protected group.

Press **Join Group**. This only joins an existing group; it does not create one. Group names are case-insensitive.

### Server tab

Enter the relay hostname, TLS port, certificate SHA-256 fingerprint, and your nickname once. Use **Leave Voice Group** here to disconnect. The relay enforces the maximum of 10 connected members per group.

## 3. Use voice chat

- Tap **MUTE** once to mute. The button stays toggled while muted.
- Tap **MUTE** again to unmute. While unmuted, your microphone sends live audio to the group.
- Press the configured keyboard key to toggle the same mute state. The default is **M**; change it under **Voice Chat Settings → Controls**.
- Tap **GROUP** to show the in-game roster; tap it again to close.
- To disconnect, open **Voice Chat Groups → Server** and choose **Leave Voice Group**.

## 4. Voice Chat Settings

The separate **Voice Chat Settings** module has three categories:

- **Microphone** — press **Check Microphone Permission**. It opens and immediately closes an input stream to check Android access; it does not record. If permission is blocked, go to Android Settings → Apps → LeviLauncher → Permissions → Microphone, allow it, and check again.
- **Appearance** — choose Comfortable, Compact, or High Contrast. This changes the MUTE and GROUP HUD button styling.
- **Controls** — assign the keyboard shortcut for the MUTE toggle. The default is M.

No group names, group passwords, relay connection fields, or create/join controls appear under Voice Chat Settings.

## Password and privacy

Passwords are optional. A blank password creates a public group; anyone who knows its name can join. A non-empty password must be 8–128 characters. Client password fields are held in memory only and are not written to the settings file. The relay stores a salted scrypt hash for protected groups, not the password itself. The text field is not masked by the current LeviLauncher Mod Menu control, so take care when entering a password around other people.

## Build and verification

GitHub Actions checks the relay integration tests, builds the Android ARM64 native mod with the pinned LeviLauncher Android preloader, validates the ELF architecture, and creates both the LeviPack and root-layout `.mcmod` archives.

CI does not replace physical Android testing. A successful build alone does not confirm that the microphone captures audio or that another device hears playback; verify those on Android before treating the mod as production-ready.
