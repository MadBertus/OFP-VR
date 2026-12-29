#include <Poseidon/Core/Profile/UserConfig.hpp>
#include <Poseidon/Core/SaveVersion.hpp>
#include <Poseidon/IO/ParamFile/ParamFile.hpp>
#include <Poseidon/Foundation/Common/GamePaths.hpp>
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <filesystem>
#include <system_error>
#include <Poseidon/Foundation/Strings/RString.hpp>

namespace Poseidon
{
namespace
{
constexpr float kDefaultFovLeft = 1.0f;
constexpr float kDefaultFovTop = 0.75f;
// Version 2 changes the slider's interpretation, not the persisted 0..1 type.
// Earlier values below 0.55 become zero so old defaults do not darken the view.
constexpr int kVignetteScaleVersion = 2;

bool ValidFov(float left, float top)
{
    return std::isfinite(left) && std::isfinite(top) && left > 0.0f && top > 0.0f;
}

bool SameFov(float leftA, float topA, float leftB, float topB)
{
    constexpr float tolerance = 0.0001f;
    return std::abs(leftA - leftB) <= tolerance && std::abs(topA - topB) <= tolerance;
}

std::string GameVrConfigPath()
{
    const std::string& gameDir = GamePaths::Instance().GameDir();
    if (!gameDir.empty())
        return gameDir + "vr.cfg";
    return std::filesystem::current_path().string() + "/vr.cfg";
}

bool HasVrSettings(const ParamFile& cfg)
{
    return cfg.FindEntry("vrVignetteIntensity") || cfg.FindEntry("vrVignetteScaleVersion") ||
           cfg.FindEntry("vrTurnMode") ||
           cfg.FindEntry("vrSmoothTurnSpeedDegreesPerSecond") ||
           cfg.FindEntry("vrSnapTurnAngleDegrees") || cfg.FindEntry("vrTransitionFrames") ||
           cfg.FindEntry("vrTeleportMovement") || cfg.FindEntry("vrHeadHeightControl") ||
           cfg.FindEntry("vrLeftThumbstickDeadzonePercent") ||
           cfg.FindEntry("vrRightThumbstickDeadzonePercent") ||
           cfg.FindEntry("vrRightControllerPitchDegrees") || cfg.FindEntry("vrRightControllerYawDegrees") ||
           cfg.FindEntry("vrRightControllerRollDegrees") ||
           cfg.FindEntry("vrMonoscopic") || cfg.FindEntry("vrHudDistanceMeters") ||
           cfg.FindEntry("vrFixedFoveation") || cfg.FindEntry("vrLogFps") ||
           cfg.FindEntry("vrMirrorEnabled") || cfg.FindEntry("vrMirrorEye") ||
           cfg.FindEntry("vrCaptureEyeScreenshots") || cfg.FindEntry("vrOpticsAimMode");
}

void ReadVrSettings(UserConfig& config, const ParamFile& vrCfg)
{
    int vignetteScaleVersion = 0;
    const ParamEntry* versionEntry = vrCfg.FindEntry("vrVignetteScaleVersion");
    if (versionEntry)
        vignetteScaleVersion = static_cast<int>(*versionEntry);
    const ParamEntry* entry = vrCfg.FindEntry("vrVignetteIntensity");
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
    entry = vrCfg.FindEntry("vrTurnMode");
    if (entry) config.vrTurnMode = std::clamp(static_cast<int>(*entry), 0, 1);
    entry = vrCfg.FindEntry("vrSmoothTurnSpeedDegreesPerSecond");
    if (entry)
    {
        const float value = static_cast<float>(*entry);
        if (std::isfinite(value)) config.vrSmoothTurnSpeedDegreesPerSecond = std::clamp(value, 30.0f, 240.0f);
    }
    entry = vrCfg.FindEntry("vrSnapTurnAngleDegrees");
    if (entry)
    {
        const float value = static_cast<float>(*entry);
        if (std::isfinite(value)) config.vrSnapTurnAngleDegrees = std::clamp(value, 15.0f, 90.0f);
    }
    entry = vrCfg.FindEntry("vrTransitionFrames");
    if (entry) config.vrTransitionFrames = *entry;
    entry = vrCfg.FindEntry("vrTeleportMovement");
    if (entry) config.vrTeleportMovement = *entry;
    entry = vrCfg.FindEntry("vrLeftThumbstickDeadzonePercent");
    if (entry) config.vrLeftThumbstickDeadzonePercent =
                   std::clamp(static_cast<int>(*entry), 0, 99);
    entry = vrCfg.FindEntry("vrRightThumbstickDeadzonePercent");
    if (entry) config.vrRightThumbstickDeadzonePercent =
                   std::clamp(static_cast<int>(*entry), 0, 99);
    entry = vrCfg.FindEntry("vrHeadHeightControl");
    if (entry) config.vrHeadHeightControl = *entry;
    entry = vrCfg.FindEntry("vrRightControllerPitchDegrees");
    if (entry)
    {
        const float value = static_cast<float>(*entry);
        if (std::isfinite(value)) config.vrRightControllerPitchDegrees = std::clamp(value, -180.0f, 180.0f);
    }
    entry = vrCfg.FindEntry("vrRightControllerYawDegrees");
    if (entry)
    {
        const float value = static_cast<float>(*entry);
        if (std::isfinite(value)) config.vrRightControllerYawDegrees = std::clamp(value, -180.0f, 180.0f);
    }
    entry = vrCfg.FindEntry("vrRightControllerRollDegrees");
    if (entry)
    {
        const float value = static_cast<float>(*entry);
        if (std::isfinite(value)) config.vrRightControllerRollDegrees = std::clamp(value, -180.0f, 180.0f);
    }
    entry = vrCfg.FindEntry("vrMonoscopic");
    if (entry) config.vrMonoscopic = *entry;
    entry = vrCfg.FindEntry("vrHudDistanceMeters");
    if (entry)
    {
        const float value = static_cast<float>(*entry);
        if (std::isfinite(value)) config.vrHudDistanceMeters = std::clamp(value, 2.0f, 20.0f);
    }
    entry = vrCfg.FindEntry("vrFixedFoveation");
    if (entry) config.vrFixedFoveation = *entry;
    entry = vrCfg.FindEntry("vrLogFps");
    if (entry) config.vrLogFps = *entry;
    entry = vrCfg.FindEntry("vrMirrorEnabled");
    if (entry) config.vrMirrorEnabled = *entry;
    entry = vrCfg.FindEntry("vrMirrorEye");
    if (entry) config.vrMirrorEye = std::clamp(static_cast<int>(*entry), 0, 1);
    entry = vrCfg.FindEntry("vrCaptureEyeScreenshots");
    if (entry) config.vrCaptureEyeScreenshots = *entry;
    entry = vrCfg.FindEntry("vrOpticsAimMode");
    if (entry) config.vrOpticsAimMode = std::clamp(static_cast<int>(*entry), 0, 1);
}
} // namespace

UserConfig::UserConfig()
{
    InitDefaults();
}

void UserConfig::InitDefaults()
{
    DifficultyDesc* descs = GetDifficultyDescs();
    for (int i = 0; i < DTN; i++)
    {
        cadetDifficulty[i] = descs[i].defaultCadet;
        veteranDifficulty[i] = descs[i].defaultVeteran;
    }
    easyMode = true;
    showTitles = true;
    SetAutomaticFov();
    vrVignetteIntensity = 0.0f;
    vrVignetteScaleVersion = kVignetteScaleVersion;
    vrTurnMode = 0;
    vrSmoothTurnSpeedDegreesPerSecond = 90.0f;
    vrSnapTurnAngleDegrees = 45.0f;
    vrTransitionFrames = false;
    vrTeleportMovement = false;
    vrLeftThumbstickDeadzonePercent = 0;
    vrRightThumbstickDeadzonePercent = 0;
    vrHeadHeightControl = true;
    vrRightControllerPitchDegrees = 0.0f;
    vrRightControllerYawDegrees = 0.0f;
    vrRightControllerRollDegrees = 0.0f;
    vrMonoscopic = false;
    vrHudDistanceMeters = 8.0f;
    vrFixedFoveation = false;
    vrLogFps = true;
    vrMirrorEnabled = true;
    vrMirrorEye = 1;
    vrCaptureEyeScreenshots = true;
    vrOpticsAimMode = 0;
}

void UserConfig::LoadFromFile(const char* filepath)
{
    InitDefaults();

    ParamFile userCfg;
    LSError err = userCfg.Parse(filepath);
    if (err == LSOK)
        LoadFromParamFile(userCfg);

    // VR settings are game-wide and live beside the executable. Migrate the
    // former per-profile file on first launch, preserving its values.
    const std::string gameVrPath = GameVrConfigPath();
    bool loadedVrCfg = false;
    std::string legacyVrPath;
    bool migratedLegacyVr = false;
    ParamFile vrCfg;
    if (vrCfg.Parse(gameVrPath.c_str()) == LSOK)
    {
        loadedVrCfg = true;
        ReadVrSettings(*this, vrCfg);
    }
    else if (filepath && *filepath)
    {
        legacyVrPath = std::string(filepath);
        const size_t slash = legacyVrPath.find_last_of("/\\");
        if (slash != std::string::npos)
            legacyVrPath.resize(slash + 1);
        else
            legacyVrPath.clear();
        legacyVrPath += "vr.cfg";
        if (legacyVrPath != gameVrPath && vrCfg.Parse(legacyVrPath.c_str()) == LSOK)
        {
            loadedVrCfg = true;
            migratedLegacyVr = true;
            ReadVrSettings(*this, vrCfg);
        }
    }

    // Compatibility migration from older builds that stored VR keys inline in
    // UserInfo.cfg when neither game-folder nor per-profile vr.cfg existed.
    if (filepath && *filepath)
    {
        if (!loadedVrCfg && HasVrSettings(userCfg))
        {
            loadedVrCfg = true;
            migratedLegacyVr = true;
            ReadVrSettings(*this, userCfg);
        }
    }

    if (migratedLegacyVr)
    {
        if (SaveVRSettings() && !legacyVrPath.empty())
        {
            std::error_code ec;
            std::filesystem::remove(legacyVrPath, ec);
        }
    }
    else if (!loadedVrCfg)
        SaveVRSettings(); // create game-folder defaults on first launch
    else if (!migratedLegacyVr &&
             (!vrCfg.FindEntry("vrLeftThumbstickDeadzonePercent") ||
              !vrCfg.FindEntry("vrRightThumbstickDeadzonePercent") ||
              !vrCfg.FindEntry("vrVignetteScaleVersion") ||
              static_cast<int>(*vrCfg.FindEntry("vrVignetteScaleVersion")) < kVignetteScaleVersion))
        SaveVRSettings(); // migrate current defaults and vignette slider scaling
}

void UserConfig::SaveToFile(const char* filepath) const
{
    ParamFile userCfg;
    // Load existing to preserve other settings (identity, keybindings, etc.)
    userCfg.Parse(filepath);

    SaveToParamFile(userCfg);
    userCfg.Delete("vrVignetteIntensity");
    userCfg.Delete("vrVignetteScaleVersion");
    userCfg.Delete("vrTurnMode");
    userCfg.Delete("vrSmoothTurnSpeedDegreesPerSecond");
    userCfg.Delete("vrSnapTurnAngleDegrees");
    userCfg.Delete("vrTransitionFrames");
    userCfg.Delete("vrTeleportMovement");
    userCfg.Delete("vrLeftThumbstickDeadzonePercent");
    userCfg.Delete("vrRightThumbstickDeadzonePercent");
    userCfg.Delete("vrHeadHeightControl");
    userCfg.Delete("vrRightControllerPitchDegrees");
    userCfg.Delete("vrRightControllerYawDegrees");
    userCfg.Delete("vrRightControllerRollDegrees");
    userCfg.Delete("vrMonoscopic");
    userCfg.Delete("vrHudDistanceMeters");
    userCfg.Delete("vrFixedFoveation");
    userCfg.Delete("vrLogFps");
    userCfg.Delete("vrMirrorEnabled");
    userCfg.Delete("vrMirrorEye");
    userCfg.Delete("vrCaptureEyeScreenshots");
    userCfg.Delete("vrOpticsAimMode");
    userCfg.Save(filepath);

    SaveVRSettings();
}

bool UserConfig::SaveVRSettings() const
{
    const std::string path = GameVrConfigPath();
    ParamFile vrCfg;
    vrCfg.Parse(path.c_str());
    vrCfg.Add("vrVignetteIntensity", std::clamp(vrVignetteIntensity, 0.0f, 1.0f));
    vrCfg.Add("vrVignetteScaleVersion", kVignetteScaleVersion);
    vrCfg.Add("vrTurnMode", std::clamp(vrTurnMode, 0, 1));
    const float safeSmoothTurnSpeed =
        std::isfinite(vrSmoothTurnSpeedDegreesPerSecond) ? vrSmoothTurnSpeedDegreesPerSecond : 90.0f;
    vrCfg.Add("vrSmoothTurnSpeedDegreesPerSecond", std::clamp(safeSmoothTurnSpeed, 30.0f, 240.0f));
    const float safeSnapTurnAngle = std::isfinite(vrSnapTurnAngleDegrees) ? vrSnapTurnAngleDegrees : 45.0f;
    vrCfg.Add("vrSnapTurnAngleDegrees", std::clamp(safeSnapTurnAngle, 15.0f, 90.0f));
    vrCfg.Add("vrTransitionFrames", vrTransitionFrames);
    vrCfg.Add("vrTeleportMovement", vrTeleportMovement);
    vrCfg.Add("vrLeftThumbstickDeadzonePercent", std::clamp(vrLeftThumbstickDeadzonePercent, 0, 99));
    vrCfg.Add("vrRightThumbstickDeadzonePercent", std::clamp(vrRightThumbstickDeadzonePercent, 0, 99));
    vrCfg.Add("vrHeadHeightControl", vrHeadHeightControl);
    const float safeControllerPitch =
        std::isfinite(vrRightControllerPitchDegrees) ? vrRightControllerPitchDegrees : 0.0f;
    const float safeControllerYaw = std::isfinite(vrRightControllerYawDegrees) ? vrRightControllerYawDegrees : 0.0f;
    const float safeControllerRoll = std::isfinite(vrRightControllerRollDegrees) ? vrRightControllerRollDegrees : 0.0f;
    vrCfg.Add("vrRightControllerPitchDegrees", std::clamp(safeControllerPitch, -180.0f, 180.0f));
    vrCfg.Add("vrRightControllerYawDegrees", std::clamp(safeControllerYaw, -180.0f, 180.0f));
    vrCfg.Add("vrRightControllerRollDegrees", std::clamp(safeControllerRoll, -180.0f, 180.0f));
    vrCfg.Add("vrMonoscopic", vrMonoscopic);
    const float safeHudDistance = std::isfinite(vrHudDistanceMeters) ? vrHudDistanceMeters : 8.0f;
    vrCfg.Add("vrHudDistanceMeters", std::clamp(safeHudDistance, 2.0f, 20.0f));
    vrCfg.Add("vrFixedFoveation", vrFixedFoveation);
    vrCfg.Add("vrLogFps", vrLogFps);
    vrCfg.Add("vrMirrorEnabled", vrMirrorEnabled);
    vrCfg.Add("vrMirrorEye", std::clamp(vrMirrorEye, 0, 1));
    vrCfg.Add("vrCaptureEyeScreenshots", vrCaptureEyeScreenshots);
    vrCfg.Add("vrOpticsAimMode", std::clamp(vrOpticsAimMode, 0, 1));
    return vrCfg.Save(path.c_str()) == LSOK;
}

void UserConfig::LoadFromParamFile(const ParamFile& cfg)
{
    DifficultyDesc* descs = GetDifficultyDescs();
    for (int i = 0; i < DTN; i++)
    {
        RString name = RString("diff") + RString(descs[i].name);
        const ParamEntry* cfgEntry = cfg.FindEntry(name);
        if (cfgEntry)
        {
            // Restore both modes unconditionally: SaveToParamFile writes cadet AND veteran for
            // every flag and the difficulty UI lets either mode be edited, so gating the veteran
            // read on enabledInVeteran silently drops persisted veteran values — e.g. "enemy info"
            // (EnemyTag, enabledInVeteran=false) enabled in veteran mode reverts to default on reload.
            cadetDifficulty[i] = (*cfgEntry)[0];
            veteranDifficulty[i] = (*cfgEntry)[1];
        }
    }

    const ParamEntry* entry = cfg.FindEntry("showTitles");
    if (entry)
        showTitles = *entry;

    entry = cfg.FindEntry("easyMode");
    if (entry)
        easyMode = *entry;

    _loadedVersion = 0;
    entry = cfg.FindEntry("version");
    if (entry)
        _loadedVersion = (int)*entry;

    const ParamEntry* topEntry = cfg.FindEntry("fovTop");
    const ParamEntry* leftEntry = cfg.FindEntry("fovLeft");
    const bool hasBoth = topEntry && leftEntry;
    const float loadedTop = topEntry ? (float)*topEntry : 0.0f;
    const float loadedLeft = leftEntry ? (float)*leftEntry : 0.0f;
    const bool validPair = hasBoth && ValidFov(loadedLeft, loadedTop);
    if (validPair)
    {
        fovTop = loadedTop;
        fovLeft = loadedLeft;
    }
    _customFov = validPair;

    if (_loadedVersion >= UserInfoVersion)
    {
        _fovMigrationPending = (topEntry || leftEntry) && !validPair;
    }
    else
    {
        _fovMigrationPending = true;
    }
}

void UserConfig::SaveToParamFile(ParamFile& cfg) const
{
    DifficultyDesc* descs = GetDifficultyDescs();
    for (int i = 0; i < DTN; i++)
    {
        RString name = RString("diff") + RString(descs[i].name);
        ParamEntry* entry = cfg.AddArray(name);
        entry->Clear();
        entry->AddValue(cadetDifficulty[i]);
        entry->AddValue(veteranDifficulty[i]);
    }
    cfg.Add("showTitles", showTitles);
    cfg.Add("easyMode", easyMode);
    cfg.Add("version", _fovMigrationPending ? _loadedVersion : UserInfoVersion);
    if (_customFov)
    {
        cfg.Add("fovTop", fovTop);
        cfg.Add("fovLeft", fovLeft);
    }
    else
    {
        cfg.Delete("fovTop");
        cfg.Delete("fovLeft");
    }
}

bool UserConfig::MigrateFov(float automaticLeft, float automaticTop)
{
    if (!_fovMigrationPending)
        return false;

    if (_loadedVersion < UserInfoVersion && _customFov)
    {
        _customFov = !SameFov(fovLeft, fovTop, kDefaultFovLeft, kDefaultFovTop) &&
                     !SameFov(fovLeft, fovTop, automaticLeft, automaticTop);
    }
    if (!_customFov)
    {
        SetAutomaticFov();
        return true;
    }
    _fovMigrationPending = false;
    _loadedVersion = UserInfoVersion;
    return true;
}

void UserConfig::SetCustomFov(float left, float top)
{
    if (!ValidFov(left, top))
    {
        SetAutomaticFov();
        return;
    }
    fovLeft = left;
    fovTop = top;
    _customFov = true;
    _fovMigrationPending = false;
    _loadedVersion = UserInfoVersion;
}

void UserConfig::SetAutomaticFov()
{
    fovLeft = kDefaultFovLeft;
    fovTop = kDefaultFovTop;
    _customFov = false;
    _fovMigrationPending = false;
    _loadedVersion = UserInfoVersion;
}

void UserConfig::InitDifficulties()
{
    DifficultyDesc* descs = GetDifficultyDescs();
    for (int i = 0; i < DTN; i++)
    {
        cadetDifficulty[i] = descs[i].defaultCadet;
        veteranDifficulty[i] = descs[i].defaultVeteran;
    }
    showTitles = true;
}

bool UserConfig::IsEnabled(DifficultyType type) const
{
    if (_serverDifficultyActive)
        return _serverDifficulty[type];

    if (easyMode)
        return cadetDifficulty[type];
    else
        return veteranDifficulty[type];
}

void UserConfig::SetServerDifficulty(const bool* flags)
{
    if (!flags)
    {
        ClearServerDifficulty();
        return;
    }
    for (int i = 0; i < DTN; i++)
        _serverDifficulty[i] = flags[i];
    _serverDifficultyActive = true;
}

void UserConfig::ClearServerDifficulty()
{
    _serverDifficultyActive = false;
}
} // namespace Poseidon
