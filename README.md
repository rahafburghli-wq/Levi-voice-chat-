# Levi Voice Chat

Android-only proximity voice chat for Minecraft Bedrock on LeviLauncher, packaged as a native `.levipack`.

**Target:** Android ARM64 / LeviLauncher / Minecraft Bedrock 1.26.70  
**Package goal:** one `.levipack` containing the native mod and its configuration.  
**Scope:** no Windows build, no LeviLamina build, and no resource-pack-only workaround.

## Current status

This repository is at the Android port/design stage. There is not yet a working voice-chat binary or release.

Flarial's public Mumble Link implementation is the reference for the Minecraft-side positional data, but its current implementation is Windows-specific. The complete voice engine must also be implemented or ported; simply packaging the Flarial module would not capture or transmit microphone audio.

See [the Android port design](docs/ANDROID_PORT_DESIGN.md) for the architecture, upstream references, and implementation milestones.

## Intended features

- Join a Mumble-compatible voice server.
- Microphone capture and speaker playback on Android.
- Push-to-talk and mute controls.
- Opus voice encoding/decoding.
- Proximity audio using Minecraft player position, orientation, and a per-server context.
- Configurable voice distance and volume.
- ARM64 native LeviPack packaging.

## Important

A `.levipack` is the only intended Minecraft mod package. Players will still need access to the same Mumble-compatible voice server. No successful Android voice session or Bedrock 1.26.70 runtime test has been claimed yet.
