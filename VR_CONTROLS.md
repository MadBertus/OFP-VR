# OFP-VR OpenXR controller controls

This guide describes the fork's current bindings and settings. The engine
compatibility version remains CWR-CE 3.05; the OFP-VR release version is
maintained separately.

OpenXR controllers are exposed as a separate input device in the normal
controller binding page. The XR bindings can be edited per action profile;
physical gamepad and keyboard bindings remain independent.

## Default actions

| XR control | Default action |
| --- | --- |
| Right select / trigger | Fire |
| Right primary / A | Irons/scope view |
| Right secondary / B | Reload magazine |
| Right grip / squeeze click | Activate the highlighted action-menu entry |
| Right menu short tap | Escape |
| Right menu hold (550 ms) | Switch first/third person view |
| Left secondary | Toggle weapons |
| Left thumbstick up/down | Walk forward/back on foot |
| Left thumbstick left/right | Strafe left/right on foot; turn while driving |
| Left thumbstick click (hold) | Run while moving on foot |
| Right thumbstick X | Smooth infantry turning by default; snap turn is configurable |
| Right thumbstick Y | Infantry aim; scrolls action-menu entries while visible; zooms map/editor views |
| Right thumbstick click | With Y deflected, steps through authored standing/crouched/lying stance transitions; in map/editor contexts it acts as held right mouse |
| Driver right trigger | Move forward |
| Driver left trigger | Move backward |
| Left trigger | Capture both eye images to `logs/` while VR is active |
| Left grip / squeeze | Latches nearby visible geometry for climbing |

The OpenXR action names are `select`, `menu`, `primary`, `secondary`,
`trigger`, `squeeze`, `grip_click`, `thumbstick`, `thumbstick_click`, `grip_pose`,
`aim_pose`, and `haptic`. Bindings are suggested for Khronos simple controller,
Oculus Touch, Microsoft Motion Controller, and Valve Index profiles. OpenXR
runtime rejection of any profile binding suggestion is logged and does not
prevent other profiles from being used. XR input is sampled before the game's
normal input update. Rumble requests are sent to both hands.

Night vision has no default VR-controller binding. Existing OpenXR NVG bindings
are removed when the context-controls file migrates to version 7; keyboard and
gamepad NVG bindings are preserved.

Tracked grip poses directly drive the local player's `lruka` and `pruka`
sections. The current VR pass also estimates shoulder, biceps, and forearm
rotations from the animated arm lengths so the full arm follows the hand pose.
This remains an approximate two-bone solution because the model format does not
expose a stable runtime skeleton hierarchy.

## Grip interactions

Right grip activates only the highlighted contextual action through the existing
`UAAction` path. It does not choose actions by hand distance, pick up or drop
weapons, enter or exit vehicles, grab people or bodies, or climb. Those direct
grip interactions remain an open implementation issue; see
`KNOWN-ISSUES.txt`. Left grip still supports the existing local geometry
climbing behavior.

## Comfort options

Comfort settings are stored in `vr.cfg` beside the local player's
`UserInfo.cfg`. Older values in `UserInfo.cfg` are migrated on load and removed
from that file the next time settings are saved.

| Setting | Default | Effect |
| --- | --- | --- |
| `vrVignetteIntensity` | `0` | Radial edge strength from `0` to `1`, scaled by controlled movement. At full movement, the 100% setting covers about 60% of the eye image; old slider values below 55% migrate to 0%. |
| `vrTurnMode` | `0` | `0` uses smooth right-thumbstick turning; `1` turns in 30-degree steps. Right-stick X controls turning while XR is active. |
| `vrTeleportMovement` | `0` | `1` replaces left-thumbstick smooth locomotion with 1.5 m hops. Hops require nearby solid ground and reject destinations intersecting non-passable geometry. |
| `vrLeftThumbstickDeadzonePercent` | `0` | Radial left-stick deadzone from `0` to `99` percent, applied before locomotion, teleport, and left-stick actions. Values outside the deadzone are rescaled to retain the full input range. |
| `vrRightThumbstickDeadzonePercent` | `0` | Radial right-stick deadzone from `0` to `99` percent, applied before turning, aiming, crouch, and right-stick actions. Values outside the deadzone are rescaled to retain the full input range. |
| `vrHeadHeightControl` | `1` | Hold right-thumbstick click and deflect right-thumbstick Y to step through the existing standing, crouched, and lying stance transitions. Center the stick or release the click to rearm the next step. Head IK stays aligned to the HMD independently of the stance. |
| `vrMonoscopic` | `0` | `1` renders the centered view once and submits the identical image to both eyes. |
| `vrFixedFoveation` | `0` | `1` requests centered medium foveation when the OpenXR runtime and OpenGL driver support it. Eye-tracked foveation is selected automatically when the runtime reports support. |
| `vrMirrorEnabled` | `1` | `0` disables the optional desktop preview while VR remains active. |
| `vrMirrorEye` | `1` | `0` mirrors the left eye; `1` mirrors the right eye; `2` shows both eyes side-by-side. This affects the monitor preview only. |
| `vrOpticsAimMode` | `0` | `0` moves and downsizes the right-eye irons/scope overlay toward the tracked weapon barrel, keeping it inside the eye view; `1` keeps the overlay centered and temporarily aligns the rendered weapon with the HMD view while optics are active. |

Action-menu scrolling consumes large right-thumbstick Y deflections one entry
at a time while the menu is visible, and suppresses gun-aim Y input during that
interval. In map and editor contexts, right-thumbstick Y zooms the view, while
holding right-thumbstick click is exposed as the existing right-mouse state so
the map/editor drag handlers can pan or manipulate their current view.
Teleport checks use the engine's ground and object collision queries before
moving the local player.

The monitor preview is optional and does not change either headset eye. Legacy menus and maps use the smaller distant UI plane; weapon sights and binoculars fill the tracked eye view. Cinema borders are disabled. The left controller trigger captures both eye images, replacing the former F12 capture shortcut.
