# Android LeviPack in-game menu setup

## Target

- LeviLauncher Android v1.7.8
- Android ARM64 (arm64-v8a)
- Minecraft Bedrock 1.26.70
- Android package: .levipack; LeviMC catalog package: root-layout .mcmod

## 1. Prepare the relay

Deploy a relay server using [the server README](../server/README.md). You need its hostname, TLS port, and SHA-256 certificate fingerprint. Share those relay details with everyone in your group.

## 2. Open the in-game group panel

1. Install the mod through LeviMC Resources when its listing is live, or manually import the Android .levipack from the GitHub release.
2. Enable **Voice Chat Groups** in LeviLauncher.
3. Enter a world and tap the **GROUP** HUD button. This opens a native in-game panel; group creation and joining no longer require the LeviLauncher Mod Menu.
4. Tap **X** or tap outside the panel to close it. Taps on non-interactive areas inside the panel leave it open.

### Create Group tab

Tap the group-name field and enter a unique name. The password is optional:
- Leave it blank for a **public group**. Anyone who knows the group name can join.
- Enter 8–128 characters to make it password-protected.

Press **Create Group & Connect**. The panel first shows **CREATING GROUP...** and then displays **GROUP CREATED!** only after the relay confirms that the group was accepted. If the relay rejects the request or the connection fails, the panel shows the reason so the button never looks silently unresponsive.

### Join Group tab

Enter the exact group name:
- Leave the password blank for a public group.
- Enter the group's password for a protected group.

Press **Join Group**. This only joins an existing group; it does not create one. Group names are case-insensitive.

### Members tab

See the live group roster, including each member's nickname and microphone mute status. Use **Leave Voice Group** to disconnect.

### Server tab

The **Server** tab configures the separate **voice-chat relay**. It is **not your Minecraft world server** and it does not host your Minecraft world. The relay carries voice between players. Tap each field to edit its hostname, TLS port, certificate SHA-256 fingerprint, and your nickname. Everyone in the voice group must use the same relay host, port, and fingerprint. Values are saved as they are entered. The tab also includes **Check Mic**, which requests Android microphone permission through the active Minecraft Activity when access is missing.

## 3. Use voice chat

- Tap **MUTE** once to mute. The button changes to its muted appearance.
- Tap **MUTE** again to unmute. While unmuted, your microphone sends live audio to the group.
- Press the configured keyboard key to toggle the same mute state. The default is **M**; change it under **Voice Chat Settings → Controls**.
- Tap **GROUP** to open the in-game group panel; use **X** or an outside tap to close it. Taps on its background or labels do not dismiss it.
- To disconnect, open **GROUP → Members** and choose **Leave Voice Group**.

## 4. Voice Chat Settings

The separate **Voice Chat Settings** module has three categories:

- **Microphone** — press **Check Microphone Permission**. If access is missing, Android shows its native microphone permission dialog over Minecraft. Grant it without closing the world. If Android has permanently blocked permission requests, open Android Settings → Apps → LeviLauncher → Permissions → Microphone and choose Allow.
- **Appearance** — choose Comfortable, Compact, or High Contrast. This changes the MUTE and GROUP HUD button styling.
- **Controls** — assign the keyboard shortcut for the MUTE toggle. The default is M.

The **Voice Chat Groups** module is only the mod's HUD owner; all Create, Join, Members, and Server actions are in the in-game panel.

## Password and privacy

Passwords are optional. A blank password creates a public group; anyone who knows its name can join. A non-empty password must be 8–128 characters. Client password fields are masked in the in-game panel, held in memory only, and are not written to the settings file. The relay stores a salted scrypt hash for protected groups, not the password itself.

## Build and verification

GitHub Actions checks the relay integration tests, builds the Android ARM64 native mod with the pinned LeviLauncher Android preloader, validates the ELF architecture, and creates both the LeviPack and root-layout .mcmod archives.

CI does not replace physical Android testing. A successful build alone does not confirm that the microphone captures audio or that another device hears playback; verify those on Android before treating the mod as production-ready.