#pragma once

#include <Poseidon/Core/Config/UserConfig.hpp>

#include <algorithm>
#include <cmath>

/// Shared, settings-backed values used by the OpenXR GL frame and input paths.
namespace OpenXRAdapterSettings
{

inline constexpr float kHudPlaneDefaultDistance = 6.5f;
inline constexpr float kHudPlaneMinDistance = 2.0f;
inline constexpr float kHudPlaneMaxDistance = 20.0f;
// Preserve the legacy screen's physical size as the configurable HUD distance
// changes. Moving the plane farther away reduces its angular size.
inline constexpr float kHudPlaneReferenceDistance = 2.0f;

inline float HudPlaneDistance()
{
    const float configured = USER_CONFIG.vrHudDistanceMeters;
    return std::isfinite(configured) ? std::clamp(configured, kHudPlaneMinDistance, kHudPlaneMaxDistance)
                                     : kHudPlaneDefaultDistance;
}

} // namespace OpenXRAdapterSettings
