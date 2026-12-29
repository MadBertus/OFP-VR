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
| Right secondary | Person view |
| Right menu short tap | Escape |
| Right menu hold (550 ms) | Switch first/third person view |
| Left primary | Reload magazine |
| Left secondary | Toggle weapons |
| Left thumbstick | Infantry movement; driver turning |
| Right thumbstick X | Smooth infantry turning by default; snap turn is configurable |
| Right thumbstick Y | Infantry aim; scrolls action-menu entries up/down while the action menu is visible |
| Right thumbstick click | With Y deflected, steps through authored standing/crouched/lying stance transitions; in map/editor contexts it acts as held right mouse |
| Driver right trigger | Move forward |
| Driver left trigger | Move backward |
| Either grip / squeeze | Right hand performs contextual actions and local body grabs; either hand can latch visible object geometry for climbing |

The OpenXR action names are `select`, `menu`, `primary`, `secondary`,
`trigger`, `squeeze`, `thumbstick`, `thumbstick_click`, `grip_pose`,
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

## Grip pickup and drop

Right squeeze press processes the first available take-weapon action. A second press within 600 ms processes an available drop-weapon action. This uses the existing contextual weapon actions; if the corresponding action is unavailable, no weapon change occurs. The hand pose keeps the weapon attached through the existing pruka section.


## Nearby interactions

Right squeeze selects the nearest available contextual action at a 0.3 m hand reach. Vehicle entry uses the nearest available pos driver, pos commander, pos gunner, or pos cargo point. An available get-out action on the current vehicle can be selected from inside the cabin. Weapon pickup uses the existing take-weapon action; a second squeeze within 600 ms uses an available drop-weapon action. Other contextual actions require contact with the target's geometry.

When a squeeze misses available actions and nearby geometry, the same press retries at 1 m and held grip retries for up to 2 seconds. Geometry contact is checked against the engine's visible object list and action targets.

## Climbing

Either hand's squeeze against nearby visible object geometry can latch for climbing. While the grip stays held, CWR applies a network-aware physics impulse opposite the tracked hand displacement, capped at 3 m/s hand speed. Release while the forward movement action is active applies a bounded impulse targeting about 1 m upward and 0.5 m forward under normal gravity; the velocity change is capped at 5 m/s. The player remains subject to ordinary world collision.


## Local human grabs

Right squeeze first checks existing gun and vehicle actions, then can latch a nearby locally simulated character. The contacted body point follows the tracked right hand while grip remains held; release or loss of geometry contact clears the latch. Dead bodies follow by root only. Live characters use a per-instance right arm approximation through `pbiceps`, `ploket`, and `pruka`. This uses local object movement only, excludes remote/network characters, and does not replicate the grab. The arm pose is approximate because CWR does not expose a usable bone-parent chain.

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
| `vrMirrorEye` | `1` | `0` mirrors the left eye to the desktop; `1` mirrors the right eye. This affects the monitor preview only. |
| `vrOpticsAimMode` | `0` | `0` moves and downsizes the right-eye irons/scope overlay toward the tracked weapon barrel, keeping it inside the eye view; `1` keeps the overlay centered and temporarily aligns the rendered weapon with the HMD view while optics are active. |

Action-menu scrolling consumes large right-thumbstick Y deflections one entry at a time while the menu is visible, and suppresses gun-aim Y input during that interval. In map and editor contexts, holding right-thumbstick click is exposed as the existing right-mouse state, so the map/editor drag handlers can pan or manipulate their current view. Teleport checks use the engine's ground and object collision queries before moving the local player.

The monitor preview is optional and does not change either headset eye. Legacy menus and maps use the smaller distant UI plane; weapon sights, binoculars, and cinematic borders fill the tracked eye view.
