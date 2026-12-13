# Android LeviPack menu setup

## Target

- LeviLauncher Android, ARM64 (arm64-v8a)
- Bedrock 1.26.70
- One native .levipack

## 1. Prepare the relay

Deploy a relay server using the server README. You need its hostname, TLS port, and SHA-256 certificate fingerprint. Share those relay details with the people in your group.

## 2. Open the group menu

1. Import the Android .levipack and enable **Voice Chat Groups**.
2. Tap the **GROUP** touchscreen HUD button while in a world.
3. An in-game panel appears over Minecraft showing every connected member's nickname and microphone status. Tap **GROUP** again to close the panel. This does not open LeviLauncher's Mod Menu.

### Create Group tab

Enter a new group name and a strong password. Press **Create Group & Connect**. The relay creates the group only if that name is unused, then connects you to it.

### Join Group tab

Enter the exact existing group name and its password. Press **Join Group**. This only joins an existing group; it does not create one.

### Server tab

Enter the relay hostname, TLS port, certificate SHA-256 fingerprint, and your nickname once. Use **Leave Voice Group** here to disconnect. The relay is responsible for password validation and the maximum of 10 connected members.

## 3. Use voice chat

- Tap **MUTE** once to mute. The button stays toggled while muted.
- Tap **MUTE** again to unmute. While unmuted, your microphone sends live audio to the group.
- Press the configured keyboard key to toggle the same mute state. The default is **M**; change it under **Voice Chat Settings → Controls**.
- Tap **GROUP** to show the in-game roster; tap it again to close.
- To disconnect, open the launcher Mod Menu's **Voice Chat Groups → Server** tab and choose **Leave Voice Group**.

## 4. Voice Chat Settings

The separate **Voice Chat Settings** module has three categories:

- **Microphone** — press **Check Microphone Permission**. It opens and immediately closes an input stream to check Android access; it does not record. If permission is blocked, go to Android Settings → Apps → LeviLauncher → Permissions → Microphone, allow it, and check again.
- **Appearance** — choose Comfortable, Compact, or High Contrast. This changes the MUTE and GROUP HUD button styling.
- **Controls** — assign the keyboard shortcut for the MUTE toggle. The default is M. The keyboard shortcut and touchscreen button operate the same toggle state.

No group names, group passwords, relay connection fields, or create/join controls appear under Voice Chat Settings.

## Password and privacy

The group password is entered in the tab where you create or join. It is held in the mod's memory only and is not written to the config file. The relay stores a salted scrypt hash, not the password itself. The text field is not masked by the current LeviLauncher Mod Menu control, so take care when entering it around other people.

## Build and verification

The GitHub Actions workflow checks out the pinned LeviLauncher Android preloader, configures the Android NDK for arm64-v8a, builds Opus and Mbed TLS, links the native mod, validates the ELF architecture and packages the .levipack.

CI does not replace physical Android testing. Test the menu tabs, permission check, import, mute/PTT, leaving a group, and a two-device call before treating this as production-ready.
