#include <Poseidon/Core/Profile/VR/UserConfigVR.hpp>

#include <Poseidon/Core/Profile/UserConfig.hpp>
#include <Poseidon/Foundation/Common/GamePaths.hpp>
#include <Poseidon/IO/Filesystem/Utf8Paths.hpp>
#include <Poseidon/IO/ParamFile/ParamFile.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <system_error>

// VR options are game-wide, so their storage and legacy migration stay apart
// from the per-user difficulty and display preferences in UserConfig.
namespace Poseidon::Profile::VR
{
namespace
{
constexpr int kVignetteScaleVersion = 2;

std::string GameVrConfigPath()
{
    const std::string& gameDir = GamePaths::Instance().GameDir();
    if (!gameDir.empty())
        return gameDir + "vr.cfg";
    return FilesystemPathToUtf8(std::filesystem::current_path() / "vr.cfg");
}

bool HasVrSettings(const ParamFile& config)
{
    return config.FindEntry("vrVignetteIntensity") || config.FindEntry("vrVignetteSensitivity") ||
           config.FindEntry("vrVignetteScaleVersion") ||
           config.FindEntry("vrTurnMode") || config.FindEntry("vrSmoothTurnSpeedDegreesPerSecond") ||
           config.FindEntry("vrSnapTurnAngleDegrees") || config.FindEntry("vrTransitionFrames") ||
           config.FindEntry("vrTeleportMovement") || config.FindEntry("vrHeadHeightControl") ||
           config.FindEntry("vrHeightCalibrationMeters") || config.FindEntry("vrLeftThumbstickDeadzonePercent") ||
           config.FindEntry("vrRightThumbstickDeadzonePercent") || config.FindEntry("vrRightControllerPitchDegrees") ||
           config.FindEntry("vrRightControllerYawDegrees") || config.FindEntry("vrRightControllerRollDegrees") ||
           config.FindEntry("vrMonoscopic") || config.FindEntry("vrHudDistanceMeters") ||
           config.FindEntry("vrFixedFoveation") || config.FindEntry("vrLogFps") ||
           config.FindEntry("vrMirrorEnabled") || config.FindEntry("vrMirrorEye") ||
           config.FindEntry("vrCaptureEyeScreenshots") || config.FindEntry("vrDebugScreenshotMode") ||
           config.FindEntry("vrOpticsAimMode") || config.FindEntry("vrDominantEye") ||
           config.FindEntry("vrFovMode");
}

void ReadSettings(UserConfig& config, const ParamFile& source)
{
    int vignetteScaleVersion = 0;
    const ParamEntry* versionEntry = source.FindEntry("vrVignetteScaleVersion");
    if (versionEntry)
        vignetteScaleVersion = static_cast<int>(*versionEntry);
    const ParamEntry* entry = source.FindEntry("vrVignetteIntensity");
    if (entry)
    {
        const float value = static_cast<float>(*entry);
        if (std::isfinite(value))
        {
            const float clamped = std::clamp(value, 0.0f, 1.0f);
            // Rebase the former slider: the old 55% setting had no useful
            // visible radial edge, so it is the new zero. The full slider
            // range then maps old 55..100% into the stronger new range.
            config.vrVignetteIntensity = vignetteScaleVersion < kVignetteScaleVersion
                                             ? std::clamp((clamped - 0.55f) / 0.45f, 0.0f, 1.0f)
                                             : clamped;
        }
    }
    entry = source.FindEntry("vrVignetteSensitivity");
    if (entry)
    {
        const float value = static_cast<float>(*entry);
        if (std::isfinite(value))
            config.vrVignetteSensitivity = std::clamp(value, 0.0f, 0.8f);
    }
    entry = source.FindEntry("vrTurnMode");
    if (entry)
        config.vrTurnMode = std::clamp(static_cast<int>(*entry), 0, 1);
    entry = source.FindEntry("vrSmoothTurnSpeedDegreesPerSecond");
    if (entry)
    {
        const float value = static_cast<float>(*entry);
        if (std::isfinite(value))
            config.vrSmoothTurnSpeedDegreesPerSecond = std::clamp(value, 30.0f, 240.0f);
    }
    entry = source.FindEntry("vrSnapTurnAngleDegrees");
    if (entry)
    {
        const float value = static_cast<float>(*entry);
        if (std::isfinite(value))
            config.vrSnapTurnAngleDegrees = std::clamp(value, 15.0f, 90.0f);
    }
    entry = source.FindEntry("vrTransitionFrames");
    if (entry)
        config.vrTransitionFrames = *entry;
    entry = source.FindEntry("vrTeleportMovement");
    if (entry)
        config.vrTeleportMovement = *entry;
    entry = source.FindEntry("vrLeftThumbstickDeadzonePercent");
    if (entry)
        config.vrLeftThumbstickDeadzonePercent = std::clamp(static_cast<int>(*entry), 0, 99);
    entry = source.FindEntry("vrRightThumbstickDeadzonePercent");
    if (entry)
        config.vrRightThumbstickDeadzonePercent = std::clamp(static_cast<int>(*entry), 0, 99);
    entry = source.FindEntry("vrHeadHeightControl");
    if (entry)
        config.vrHeadHeightControl = *entry;
    entry = source.FindEntry("vrHeightCalibrationMeters");
    if (entry)
    {
        const float value = static_cast<float>(*entry);
        if (std::isfinite(value))
            config.vrHeightCalibrationMeters = std::clamp(value, -5.0f, 5.0f);
    }
    entry = source.FindEntry("vrRightControllerPitchDegrees");
    if (entry)
    {
        const float value = static_cast<float>(*entry);
        if (std::isfinite(value))
            config.vrRightControllerPitchDegrees = std::clamp(value, -180.0f, 180.0f);
    }
    entry = source.FindEntry("vrRightControllerYawDegrees");
    if (entry)
    {
        const float value = static_cast<float>(*entry);
        if (std::isfinite(value))
            config.vrRightControllerYawDegrees = std::clamp(value, -180.0f, 180.0f);
    }
    entry = source.FindEntry("vrRightControllerRollDegrees");
    if (entry)
    {
        const float value = static_cast<float>(*entry);
        if (std::isfinite(value))
            config.vrRightControllerRollDegrees = std::clamp(value, -180.0f, 180.0f);
    }
    entry = source.FindEntry("vrMonoscopic");
    if (entry)
        config.vrMonoscopic = *entry;
    entry = source.FindEntry("vrHudDistanceMeters");
    if (entry)
    {
        const float value = static_cast<float>(*entry);
        if (std::isfinite(value))
            config.vrHudDistanceMeters = std::clamp(value, 2.0f, 20.0f);
    }
    entry = source.FindEntry("vrFixedFoveation");
    if (entry)
        config.vrFixedFoveation = *entry;
    entry = source.FindEntry("vrLogFps");
    if (entry)
        config.vrLogFps = *entry;
    entry = source.FindEntry("vrMirrorEnabled");
    if (entry)
        config.vrMirrorEnabled = *entry;
    entry = source.FindEntry("vrMirrorEye");
    if (entry)
        config.vrMirrorEye = std::clamp(static_cast<int>(*entry), 0, 2);
    entry = source.FindEntry("vrDebugScreenshotMode");
    if (entry)
        config.vrDebugScreenshotMode = std::clamp(static_cast<int>(*entry), 0, 2);
    entry = source.FindEntry("vrOpticsAimMode");
    if (entry)
        config.vrOpticsAimMode = std::clamp(static_cast<int>(*entry), 0, 1);
    entry = source.FindEntry("vrDominantEye");
    if (entry)
        config.vrDominantEye = std::clamp(static_cast<int>(*entry), 0, 1);
    entry = source.FindEntry("vrFovMode");
    if (entry)
        config.vrFovMode = std::clamp(static_cast<int>(*entry), 0, 1);
}

} // namespace

void InitializeDefaults(UserConfig& config)
{
    config.vrVignetteIntensity = 0.0f;
    config.vrVignetteSensitivity = 0.0f;
    config.vrVignetteScaleVersion = kVignetteScaleVersion;
    config.vrTurnMode = 0;
    config.vrSmoothTurnSpeedDegreesPerSecond = 90.0f;
    config.vrSnapTurnAngleDegrees = 45.0f;
    config.vrTransitionFrames = false;
    config.vrTeleportMovement = false;
    config.vrLeftThumbstickDeadzonePercent = 0;
    config.vrRightThumbstickDeadzonePercent = 0;
    config.vrHeadHeightControl = true;
    config.vrHeightCalibrationMeters = 0.0f;
    config.vrRightControllerPitchDegrees = 0.0f;
    config.vrRightControllerYawDegrees = 0.0f;
    config.vrRightControllerRollDegrees = 0.0f;
    config.vrMonoscopic = false;
    config.vrHudDistanceMeters = 6.5f;
    config.vrFixedFoveation = false;
    config.vrLogFps = false;
    config.vrMirrorEnabled = true;
    config.vrMirrorEye = 1;
    config.vrDebugScreenshotMode = 0;
    config.vrOpticsAimMode = 0;
    config.vrDominantEye = 1;
    config.vrFovMode = 1;
}

void LoadSettings(UserConfig& config, const char* profileConfigPath, const ParamFile& profileConfig)
{
    // VR settings are game-wide and live beside the executable. Migrate the
    // former per-profile file on first launch, preserving its values.
    const std::string gameVrPath = GameVrConfigPath();
    bool loadedVrCfg = false;
    std::string legacyVrPath;
    bool migratedLegacyVr = false;
    ParamFile vrCfg;
    // ParamFile::Parse reports LSOK when a file is absent, so test existence
    // first; otherwise a missing game-folder file would hide legacy settings.
    if (FileExistsUtf8(gameVrPath.c_str()) && vrCfg.Parse(gameVrPath.c_str()) == LSOK)
    {
        loadedVrCfg = true;
        ReadSettings(config, vrCfg);
    }
    else if (profileConfigPath && *profileConfigPath)
    {
        legacyVrPath = std::string(profileConfigPath);
        const size_t slash = legacyVrPath.find_last_of("/\\");
        if (slash != std::string::npos)
            legacyVrPath.resize(slash + 1);
        else
            legacyVrPath.clear();
        legacyVrPath += "vr.cfg";
        if (legacyVrPath != gameVrPath && FileExistsUtf8(legacyVrPath.c_str()) &&
            vrCfg.Parse(legacyVrPath.c_str()) == LSOK)
        {
            loadedVrCfg = true;
            migratedLegacyVr = true;
            ReadSettings(config, vrCfg);
        }
    }

    // Older builds stored VR keys inline in UserInfo.cfg; migrate those only
    // when neither the game-folder nor per-profile vr.cfg was available.
    if (profileConfigPath && *profileConfigPath && !loadedVrCfg && HasVrSettings(profileConfig))
    {
        loadedVrCfg = true;
        migratedLegacyVr = true;
        ReadSettings(config, profileConfig);
    }

    if (migratedLegacyVr)
    {
        if (config.SaveVRSettings() && !legacyVrPath.empty())
        {
            std::error_code error;
            std::filesystem::remove(FilesystemPathFromUtf8(legacyVrPath), error);
        }
    }
    else if (!loadedVrCfg)
        config.SaveVRSettings(); // create game-folder defaults on first launch
    else if (!migratedLegacyVr &&
             (!vrCfg.FindEntry("vrLeftThumbstickDeadzonePercent") ||
              !vrCfg.FindEntry("vrRightThumbstickDeadzonePercent") || !vrCfg.FindEntry("vrVignetteScaleVersion") ||
              !vrCfg.FindEntry("vrVignetteSensitivity") || !vrCfg.FindEntry("vrDebugScreenshotMode") ||
              !vrCfg.FindEntry("vrDominantEye") || !vrCfg.FindEntry("vrFovMode") ||
              static_cast<int>(*vrCfg.FindEntry("vrVignetteScaleVersion")) < kVignetteScaleVersion))
        config.SaveVRSettings(); // migrate current defaults and vignette slider scaling
}

void RemoveLegacySettings(ParamFile& profileConfig)
{
    profileConfig.Delete("vrVignetteIntensity");
    profileConfig.Delete("vrVignetteSensitivity");
    profileConfig.Delete("vrVignetteScaleVersion");
    profileConfig.Delete("vrTurnMode");
    profileConfig.Delete("vrSmoothTurnSpeedDegreesPerSecond");
    profileConfig.Delete("vrSnapTurnAngleDegrees");
    profileConfig.Delete("vrTransitionFrames");
    profileConfig.Delete("vrTeleportMovement");
    profileConfig.Delete("vrLeftThumbstickDeadzonePercent");
    profileConfig.Delete("vrRightThumbstickDeadzonePercent");
    profileConfig.Delete("vrHeadHeightControl");
    profileConfig.Delete("vrHeightCalibrationMeters");
    profileConfig.Delete("vrRightControllerPitchDegrees");
    profileConfig.Delete("vrRightControllerYawDegrees");
    profileConfig.Delete("vrRightControllerRollDegrees");
    profileConfig.Delete("vrMonoscopic");
    profileConfig.Delete("vrHudDistanceMeters");
    profileConfig.Delete("vrFixedFoveation");
    profileConfig.Delete("vrLogFps");
    profileConfig.Delete("vrMirrorEnabled");
    profileConfig.Delete("vrMirrorEye");
    profileConfig.Delete("vrCaptureEyeScreenshots");
    profileConfig.Delete("vrDebugScreenshotMode");
    profileConfig.Delete("vrOpticsAimMode");
    profileConfig.Delete("vrDominantEye");
    profileConfig.Delete("vrFovMode");
}

bool SaveSettings(const UserConfig& config)
{
    const std::string path = GameVrConfigPath();
    ParamFile vrCfg;
    vrCfg.Parse(path.c_str());
    vrCfg.Add("vrVignetteIntensity", std::clamp(config.vrVignetteIntensity, 0.0f, 1.0f));
    const float safeVignetteSensitivity =
        std::isfinite(config.vrVignetteSensitivity) ? config.vrVignetteSensitivity : 0.0f;
    vrCfg.Add("vrVignetteSensitivity", std::clamp(safeVignetteSensitivity, 0.0f, 0.8f));
    vrCfg.Add("vrVignetteScaleVersion", kVignetteScaleVersion);
    vrCfg.Add("vrTurnMode", std::clamp(config.vrTurnMode, 0, 1));
    const float safeSmoothTurnSpeed =
        std::isfinite(config.vrSmoothTurnSpeedDegreesPerSecond) ? config.vrSmoothTurnSpeedDegreesPerSecond : 90.0f;
    vrCfg.Add("vrSmoothTurnSpeedDegreesPerSecond", std::clamp(safeSmoothTurnSpeed, 30.0f, 240.0f));
    const float safeSnapTurnAngle =
        std::isfinite(config.vrSnapTurnAngleDegrees) ? config.vrSnapTurnAngleDegrees : 45.0f;
    vrCfg.Add("vrSnapTurnAngleDegrees", std::clamp(safeSnapTurnAngle, 15.0f, 90.0f));
    vrCfg.Add("vrTransitionFrames", config.vrTransitionFrames);
    vrCfg.Add("vrTeleportMovement", config.vrTeleportMovement);
    vrCfg.Add("vrLeftThumbstickDeadzonePercent", std::clamp(config.vrLeftThumbstickDeadzonePercent, 0, 99));
    vrCfg.Add("vrRightThumbstickDeadzonePercent", std::clamp(config.vrRightThumbstickDeadzonePercent, 0, 99));
    vrCfg.Add("vrHeadHeightControl", config.vrHeadHeightControl);
    const float safeHeightCalibration =
        std::isfinite(config.vrHeightCalibrationMeters) ? config.vrHeightCalibrationMeters : 0.0f;
    vrCfg.Add("vrHeightCalibrationMeters", std::clamp(safeHeightCalibration, -5.0f, 5.0f));
    const float safeControllerPitch =
        std::isfinite(config.vrRightControllerPitchDegrees) ? config.vrRightControllerPitchDegrees : 0.0f;
    const float safeControllerYaw =
        std::isfinite(config.vrRightControllerYawDegrees) ? config.vrRightControllerYawDegrees : 0.0f;
    const float safeControllerRoll =
        std::isfinite(config.vrRightControllerRollDegrees) ? config.vrRightControllerRollDegrees : 0.0f;
    vrCfg.Add("vrRightControllerPitchDegrees", std::clamp(safeControllerPitch, -180.0f, 180.0f));
    vrCfg.Add("vrRightControllerYawDegrees", std::clamp(safeControllerYaw, -180.0f, 180.0f));
    vrCfg.Add("vrRightControllerRollDegrees", std::clamp(safeControllerRoll, -180.0f, 180.0f));
    vrCfg.Add("vrMonoscopic", config.vrMonoscopic);
    const float safeHudDistance = std::isfinite(config.vrHudDistanceMeters) ? config.vrHudDistanceMeters : 6.5f;
    vrCfg.Add("vrHudDistanceMeters", std::clamp(safeHudDistance, 2.0f, 20.0f));
    vrCfg.Add("vrFixedFoveation", config.vrFixedFoveation);
    vrCfg.Add("vrLogFps", config.vrLogFps);
    vrCfg.Add("vrMirrorEnabled", config.vrMirrorEnabled);
    vrCfg.Add("vrMirrorEye", std::clamp(config.vrMirrorEye, 0, 2));
    vrCfg.Delete("vrCaptureEyeScreenshots"); // replaced by the three-state debug screenshot mode
    vrCfg.Add("vrDebugScreenshotMode", std::clamp(config.vrDebugScreenshotMode, 0, 2));
    vrCfg.Add("vrOpticsAimMode", std::clamp(config.vrOpticsAimMode, 0, 1));
    vrCfg.Add("vrDominantEye", std::clamp(config.vrDominantEye, 0, 1));
    vrCfg.Add("vrFovMode", std::clamp(config.vrFovMode, 0, 1));
    return vrCfg.Save(path.c_str()) == LSOK;
}

} // namespace Poseidon::Profile::VR
