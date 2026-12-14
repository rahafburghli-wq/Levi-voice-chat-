# Levi Voice Chat v0.3.3-beta.1

## Changes

- Add a dedicated in-game GROUP panel with separate Create, Join, Members, and Server tabs.
- Add touch navigation and keyboard-backed text entry for group and relay fields.
- Mask group password characters in the custom panel; keep passwords in client memory only.
- Request Android RECORD_AUDIO permission from the active Minecraft Activity so Android can display its permission dialog over the running game.
- Refresh the MUTE and GROUP HUD button icons, colors, sizing, and actions.
- Keep the existing TLS WebSocket relay, certificate pinning, public/protected group behavior, and server-enforced 10-member limit.

## Target

- Minecraft Bedrock 1.26.70
- LeviLauncher Android v1.7.8
- Android ARM64 / arm64-v8a

## Testing status

The Android ARM64 library and both package archives passed the GitHub Actions build and package verification. Relay integration tests passed. The permission dialog, in-game touch panel, microphone capture, playback, and a real two-device Android voice call still require physical-device testing. This is a beta build, not a claim of completed device validation.
