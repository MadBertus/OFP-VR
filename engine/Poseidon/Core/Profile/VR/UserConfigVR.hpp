#pragma once

namespace Poseidon
{
class ParamFile;
class UserConfig;

namespace Profile::VR
{
/// Set OpenXR defaults before loading any persisted vr.cfg values.
void InitializeDefaults(UserConfig& config);

/// Load game-folder settings and migrate older per-profile or inline settings.
void LoadSettings(UserConfig& config, const char* profileConfigPath, const ParamFile& profileConfig);

/// Remove legacy inline VR settings before the player profile is saved.
void RemoveLegacySettings(ParamFile& profileConfig);

/// Persist only VR settings to the game-folder vr.cfg.
bool SaveSettings(const UserConfig& config);
} // namespace Profile::VR
} // namespace Poseidon
