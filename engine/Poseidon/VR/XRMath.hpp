#pragma once

#include <array>

#include <Poseidon/Foundation/Math/Math3D.hpp>

namespace Poseidon
{
namespace VR
{

// Apply a normalized OpenXR x/y/z/w orientation to a vector. XRInputSource
// orientations are already expressed in the CWR application basis, so this
// helper only rotates the vector; it does not remap coordinates or renormalize.
inline Vector3 RotateVectorByQuaternion(const std::array<float, 4>& orientation, const Vector3& value)
{
    const float x = orientation[0];
    const float y = orientation[1];
    const float z = orientation[2];
    const float w = orientation[3];

    return Vector3((1.0f - 2.0f * (y * y + z * z)) * value.X() + 2.0f * (x * y - w * z) * value.Y() +
                       2.0f * (x * z + w * y) * value.Z(),
                   2.0f * (x * y + w * z) * value.X() + (1.0f - 2.0f * (x * x + z * z)) * value.Y() +
                       2.0f * (y * z - w * x) * value.Z(),
                   2.0f * (x * z - w * y) * value.X() + 2.0f * (y * z + w * x) * value.Y() +
                       (1.0f - 2.0f * (x * x + y * y)) * value.Z());
}

} // namespace VR
} // namespace Poseidon
