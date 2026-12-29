#pragma once

namespace Poseidon
{

/// Create/repair the game-folder VR settings resource and merge it into Res.
/// Call this after the base or mod resource set has been loaded.
void MergeVRSettingsResource();

} // namespace Poseidon
