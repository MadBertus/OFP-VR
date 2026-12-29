#pragma once

#include <PoseidonGL33/EngineGL33.hpp>

#include <algorithm>
#include <cmath>

/// Small coordinate and quaternion helpers shared by the OpenXR GL adapters.
/// OpenXR owns the tracking-space poses; these helpers convert them into the
/// CWR application basis without exposing runtime details to the world layer.
namespace OpenXRAdapterMath
{

inline XrQuaternionf Multiply(const XrQuaternionf& a, const XrQuaternionf& b)
{
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

inline XrQuaternionf Inverse(const XrQuaternionf& q)
{
    return {-q.x, -q.y, -q.z, q.w};
}

inline XrQuaternionf AverageOrientation(const XrQuaternionf& a, XrQuaternionf b)
{
    const float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (dot < 0.0f)
        b = {-b.x, -b.y, -b.z, -b.w};
    XrQuaternionf average{a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w};
    const float length =
        std::sqrt(average.x * average.x + average.y * average.y + average.z * average.z + average.w * average.w);
    if (length < 0.000001f)
        return a;
    average.x /= length;
    average.y /= length;
    average.z /= length;
    average.w /= length;
    return average;
}

inline Vector3 Rotate(const XrQuaternionf& q, const Vector3& v)
{
    const XrQuaternionf p{v.X(), v.Y(), v.Z(), 0.0f};
    const XrQuaternionf rotated = Multiply(Multiply(q, p), Inverse(q));
    return Vector3(rotated.x, rotated.y, rotated.z);
}

inline Vector3 ToCWR(const Vector3& v)
{
    // OpenXR uses right-handed -Z-forward; CWR uses +Z-forward, with Y up.
    return Vector3(v.X(), v.Y(), -v.Z());
}

inline float PositiveTangent(float angle)
{
    const float tangent = std::tan(angle);
    return std::max(0.001f, std::fabs(tangent));
}

} // namespace OpenXRAdapterMath
