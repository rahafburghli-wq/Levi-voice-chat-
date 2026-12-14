# Levi Voice Chat v0.3.3-beta.2

## Bug fix

- Fix touch handling for the in-game GROUP panel.
- Taps on empty panel space, the header, labels, and helper text are now consumed by the panel instead of being mistaken for outside taps.
- Tabs, text fields, Create / Join / Leave, microphone-check, and the X close button keep their existing actions.
- Tapping **X** or tapping outside the panel still closes it.

## Target

- Minecraft Bedrock 1.26.70
- LeviLauncher Android v1.7.8
- Android ARM64 / arm64-v8a

## Testing status

The change is covered by the Android ARM64 build and package verification workflow. The behavior still needs confirmation on a physical Android device; no device-side touch test is available in CI.
