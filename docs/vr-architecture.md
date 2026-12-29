# OFP-VR implementation notes

This document records the boundaries and assumptions of the OpenXR work. Keep
platform and runtime behavior behind the existing engine interfaces so the
gameplay layer does not depend on vendor-specific SDKs.

## Code ownership

- `engine/PoseidonGL33/VR/OpenXRGL.*` owns OpenXR instance/session lifetime,
  swapchains, actions, optional runtime extensions, and frame submission. It
  uses the OpenGL graphics binding already used by this engine.
- `engine/PoseidonGL33/VR/OpenXRAdapter.cpp` connects OpenXR frame state to the
  engine. Keep coordinate conversion and per-eye projection work here rather
  than in platform window code.
- `engine/PoseidonGL33/VR/ControllerModelRenderer.*` draws runtime-provided
  controller models when the optional controller-model extension is available,
  and draws the visible aim ray from the active hand.
- `engine/Poseidon/VR/XRInputSource.hpp` is the renderer-independent input
  snapshot consumed by input, UI, and player code.
- `engine/Poseidon/World/VR/` contains screen-space comfort effects and turn
  transition helpers. `engine/Poseidon/UI/Options/` owns the VR settings page.
- `engine/Poseidon/Core/Profile/UserConfig.*` loads and saves the separate
  game-folder `vr.cfg`; UI and gameplay read the same `UserConfig` values.

## Frame and projection rules

OpenXR supplies the eye poses and asymmetric field-of-view angles for each
frame. The adapter uses those measurements; IPD and display optics are not
hard-coded in the game. The game converts OpenXR coordinates through its
`ToCWR`/`DirectionWorldToModel` helpers before applying engine transforms.
Avoid adding an independent axis flip or a second per-eye offset in gameplay.

Stereo world rendering uses each located eye pose and frustum. The shared LOD
reference and expanded culling bounds are frame-level decisions so both eyes
choose consistent detail without changing their camera projection. Head-locked
legacy controls use a separate finite plane at `vrHudDistanceMeters`.

Monoscopic mode has no scene depth to reproject. It renders a centered image
and submits it as a finite OpenXR quad at the configured HUD distance; the
compositor presents that plane to both eyes from their physical viewpoints.
This preserves binocular parallax for the plane but cannot recreate depth
between separate world objects.

## Input and locomotion rules

OpenXR actions are sampled into `XRInputSource` once per frame. Engine action
bindings remain the source of menu, map, and gameplay behavior. Stick deadzones
are applied at the XR input boundary, then the remaining input range is
rescaled to preserve full throw.

With smooth crouch enabled, right-stick click plus vertical movement controls
the HMD-relative head height. The player model chooses the nearest authored
standing, crouched, or lying stance; directional movement continues to use the
matching stance's authored animations and speed. With smooth crouch disabled,
the same click plus a vertical flick requests one normal stance step. A center
band re-arms the next flick.

The OpenXR pose is runtime data. Controller-model orientation, weapon
calibration, and CWR human model section orientation are separate transforms;
keep their offsets explicit so a controller visualization change does not
silently rotate the in-game hand or weapon.

## Portability boundary

The source targets the OpenXR loader and OpenGL, not a headset vendor SDK.
Optional features such as controller render models and foveation are
capability-checked and must remain optional. A headset is usable only when its
installed OpenXR runtime supports the graphics binding and exposes compatible
action profiles. The inherited OpenXR graphics binding currently names Win32
types directly; cross-platform OpenXR is therefore an outstanding issue listed
in `OFP-VR-ISSUES.txt`. Windows, Linux, and macOS compile/runtime validation
must be reported separately; one runtime's success does not establish support
for all headsets or drivers.

## Configuration and scale

`vr.cfg` is stored beside the game data. Values are clamped when read and
written. The vignette has a scale-version field because the slider's meaning
changed: version 2 maps `0..1` strength to `0..60%` eye-image area covered at
full movement. Keep migrations explicit when changing a persisted setting's
meaning.
