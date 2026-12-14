# Levi Voice Chat v0.3.3-beta.3

## In-game status and clearer server setup

- Create and Join now show an in-panel progress state while connecting to the relay.
- After the relay accepts a Create request, the panel displays **GROUP CREATED!** and the group name.
- Join success is confirmed separately as **JOINED GROUP!**.
- Server rejections and connection failures are shown in the panel instead of only appearing in the Android log.
- Missing group details, invalid passwords, missing relay settings, and microphone permission requirements now have visible explanations.
- The Server tab is labelled and described as the **voice-chat relay** setup. It explicitly says this is not the Minecraft world server and that everyone in a voice group must use the same relay details.

## Target

- Minecraft Bedrock 1.26.70
- LeviLauncher Android v1.7.8
- Android ARM64 / arm64-v8a

## Testing status

The release workflow verifies the Android ARM64 native build, package archives, and relay integration tests. The new status UI and relay confirmation flow still require testing on a physical Android device; automated CI cannot confirm the in-game appearance or a real two-device voice call.
