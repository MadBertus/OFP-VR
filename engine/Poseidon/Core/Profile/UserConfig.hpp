#pragma once

#include <Poseidon/Core/Profile/DifficultyTypes.hpp>

namespace Poseidon
{

class ParamFile;

/// Player profile preferences plus OpenXR settings shared by UI and gameplay.
/// Profile values live in UserInfo.cfg; VR values are persisted to game-folder vr.cfg.
class UserConfig
{
  public:
    UserConfig();

    /// Initializes defaults first, then overlays parsed values from UserInfo.cfg.
    void LoadFromFile(const char* filepath);

    /// Preserves existing fields not managed by this class (identity, keybindings, etc.)
    void SaveToFile(const char* filepath) const;

    /// Persist only the OpenXR settings to <game folder>/vr.cfg.
    bool SaveVRSettings() const;

    /// Default every setting from the difficulty descriptors.
    void InitDefaults();
    void InitDifficulties();

    bool HasCustomFov() const { return _customFov; }
    bool MigrateFov(float automaticLeft, float automaticTop);
    void SetCustomFov(float left, float top);
    void SetAutomaticFov();

    /// Whether the toggle is enabled in the current difficulty mode. A server
    /// override (set in multiplayer) takes precedence over the local profile.
    bool IsEnabled(DifficultyType type) const;

    /// Adopt the server's per-flag difficulty so queries are server-authoritative.
    void SetServerDifficulty(const bool* flags);
    /// Drop the server override; queries fall back to the local profile.
    void ClearServerDifficulty();
    bool HasServerDifficulty() const { return _serverDifficultyActive; }

    // --- Difficulty Settings ---
    bool cadetDifficulty[DTN];   // Flags for cadet mode
    bool veteranDifficulty[DTN]; // Flags for veteran mode

    // --- UI Preferences ---
    bool showTitles = true; // Show subtitles
    bool easyMode = true;   // true = cadet, false = veteran

    // OpenXR comfort options, persisted separately in the local vr.cfg.
    float vrVignetteIntensity = 0.0f;                // maximum edge opacity, 0..1; scaled by movement speed
    float vrVignetteSensitivity = 0.0f;              // movement threshold, 0..0.8; zero preserves current response
    int vrVignetteScaleVersion = 2;                  // persisted vignette-slider schema version
    int vrTurnMode = 0;                              // 0 = smooth, 1 = snap
    float vrSmoothTurnSpeedDegreesPerSecond = 90.0f; // smooth right-stick rotation speed, 30..240 deg/s
    float vrSnapTurnAngleDegrees = 45.0f;            // snap-turn amount, 15..90 degrees
    bool vrTransitionFrames = false;                 // brief black transition for snap turns and teleport hops
    bool vrTeleportMovement = false;                 // replace XR left-stick locomotion with collision-checked hops
    int vrLeftThumbstickDeadzonePercent = 0;         // radial OpenXR left-stick deadzone, 0..99 percent
    int vrRightThumbstickDeadzonePercent = 0;        // radial OpenXR right-stick deadzone, 0..99 percent
    bool vrHeadHeightControl = true;                 // smooth HMD height control while the right stick is clicked
    float vrHeightCalibrationMeters = 0.0f;          // persistent VR camera height offset, -5..+5 m
    // Zero-centered rotation offsets applied after the default right-hand calibration.
    float vrRightControllerPitchDegrees = 0.0f;
    float vrRightControllerYawDegrees = 0.0f;
    float vrRightControllerRollDegrees = 0.0f;
    int vrFovMode = 1;                       // 0 = headset FOV, 1 = game/cutscene/optic FOV
    bool vrMonoscopic = false;           // render the same centered view to both eyes
    float vrHudDistanceMeters = 6.5f;    // distance of the head-locked VR HUD plane
    bool vrFixedFoveation = false;       // fixed centered foveation if runtime supports it
    bool vrLogFps = false;               // optional periodic VR frame-rate logging
    bool vrMirrorEnabled = true;         // show an OpenXR desktop preview
    int vrMirrorEye = 1;                 // 0 = left, 1 = right, 2 = side-by-side both eyes
    int vrDebugScreenshotMode = 0; // 0 = off, 1 = RGBA pair, 2 = opaque RGB pair
    // Kept config-only: the VR menu uses right-hand aim; vr.cfg can still opt into head aim.
    int vrOpticsAimMode = 0; // 0 = overlay follows right-hand barrel, 1 = barrel follows head
    int vrDominantEye = 1;               // eye used for infantry right-hand-based optics (0 = left, 1 = right)

    // --- Aspect / FOV ---
    float fovTop;  // Vertical FOV multiplier (default 4:3)
    float fovLeft; // Horizontal FOV multiplier (widescreen = higher)

  private:
    void LoadFromParamFile(const ParamFile& cfg);
    void SaveToParamFile(ParamFile& cfg) const;

    bool _customFov = false;
    bool _fovMigrationPending = false;
    int _loadedVersion = 0;

    // Server difficulty pushed by the host in multiplayer (session-local, not persisted).
    bool _serverDifficultyActive = false;
    bool _serverDifficulty[DTN] = {};
};
} // namespace Poseidon
