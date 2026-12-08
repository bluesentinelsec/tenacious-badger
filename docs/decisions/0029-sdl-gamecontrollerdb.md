# SDL GameControllerDB for Linux evdev

**Date:** 2026-12-07

## Decision

Use the vendored SDL_GameControllerDB mappings to normalize Linux evdev
gamepads. Match the database's Linux entries by the device GUID and use its
button, axis and hat selectors to build the engine's standard gamepad state.
Keep the existing evdev rules as a fallback when a device has no usable
database mapping. Embed the database at build time; do not add SDL as a
runtime dependency.

## Why

Linux evdev exposes device-specific controls, and maintaining mappings by
hand does not scale to the range of controllers in use. SDL's community
database provides established per-device mappings in a small text format.
The engine already owns the evdev reader and can apply those mappings without
adopting SDL's runtime or API.

## Rules out

- Linking SDL or adding SDL as a package dependency.
- Replacing the engine's standard gamepad API with SDL's API.
- Removing the existing Linux fallback for devices absent from the database.
