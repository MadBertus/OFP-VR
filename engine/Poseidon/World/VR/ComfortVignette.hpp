#pragma once

#include <Poseidon/Graphics/Core/Engine.hpp>
#include <Poseidon/Graphics/Rendering/RenderFlags.hpp>

#include <algorithm>
#include <cmath>

namespace Poseidon::VR
{

inline constexpr int kVRAlphaOverlaySpec = static_cast<int>(render::MergeLegacy(
    render::LegacySpec{render::Routing::None, render::Material::None,
                       render::Backend::NoZBuf | render::Backend::IsAlpha}));

// Render a head-locked radial tunnel over one eye. `strength` is the product
// of the user's comfort setting and normalized locomotion speed. The visible
// center aperture shrinks with movement, while the peripheral mask feathers
// out toward the eye boundary.
inline void DrawComfortVignette(Engine& engine, const MipInfo& whiteMip, float strength)
{
    strength = std::clamp(strength, 0.0f, 1.0f);
    if (strength <= 0.001f)
        return;

    const int width = engine.Width2D();
    const int height = engine.Height2D();
    if (width <= 0 || height <= 0)
        return;

    const float viewWidth = static_cast<float>(width);
    const float viewHeight = static_cast<float>(height);
    const float centerX = viewWidth * 0.5f;
    const float centerY = viewHeight * 0.5f;
    const float outerRadius = std::hypot(centerX, centerY) + 1.0f;

    // At full setting and full locomotion speed, darken about 60% of the eye
    // image while leaving a clear central aperture. Defining the aperture by
    // image area keeps the target coverage stable across eye aspect ratios.
    constexpr float maxCoverage = 0.60f;
    constexpr float pi = 3.14159265358979323846f;
    const float coverage = maxCoverage * strength;
    const float clearArea = (1.0f - coverage) * viewWidth * viewHeight;
    const float innerRadius = std::sqrt(clearArea / pi);
    // Keep the feather close to the visible aperture. A single gradient from
    // the aperture to the farthest corner only ever reaches full opacity at
    // the corners, so it reads in the headset as a uniform screen dim. The
    // second ring below holds full opacity from this edge to the eye border.
    const float featherWidth = std::max(24.0f, std::min(viewWidth, viewHeight) * 0.10f);
    const float featherRadius = std::min(outerRadius, innerRadius + featherWidth);

    const PackedColor clearColor(Color(0.0f, 0.0f, 0.0f, 0.0f));
    const PackedColor edgeColor(Color(0.0f, 0.0f, 0.0f, 0.95f * strength));
    constexpr int segmentCount = 96;
    constexpr float fullTurn = 6.2831853071795864769f;
    const Rect2DPixel eyeClip(0.0f, 0.0f, viewWidth, viewHeight);

    for (int segment = 0; segment < segmentCount; ++segment)
    {
        const float angle0 = fullTurn * static_cast<float>(segment) / segmentCount;
        const float angle1 = fullTurn * static_cast<float>(segment + 1) / segmentCount;
        const float cos0 = std::cos(angle0);
        const float sin0 = std::sin(angle0);
        const float cos1 = std::cos(angle1);
        const float sin1 = std::sin(angle1);

        Vertex2DPixel feather[4];
        feather[0].x = centerX + cos0 * innerRadius;
        feather[0].y = centerY + sin0 * innerRadius;
        feather[0].color = clearColor;
        feather[1].x = centerX + cos0 * featherRadius;
        feather[1].y = centerY + sin0 * featherRadius;
        feather[1].color = edgeColor;
        feather[2].x = centerX + cos1 * featherRadius;
        feather[2].y = centerY + sin1 * featherRadius;
        feather[2].color = edgeColor;
        feather[3].x = centerX + cos1 * innerRadius;
        feather[3].y = centerY + sin1 * innerRadius;
        feather[3].color = clearColor;
        for (Vertex2DPixel& vertex : feather)
        {
            vertex.u = 0.5f;
            vertex.v = 0.5f;
        }
        // Vertex alpha must select the blend pass explicitly. The default 2D
        // spec is opaque, which writes the black mask across its entire fan
        // and makes the vignette look like a uniform darkening overlay.
        engine.DrawPoly(whiteMip, feather, 4, eyeClip, kVRAlphaOverlaySpec);

        Vertex2DPixel mask[4];
        mask[0].x = feather[1].x;
        mask[0].y = feather[1].y;
        mask[0].color = edgeColor;
        mask[1].x = centerX + cos0 * outerRadius;
        mask[1].y = centerY + sin0 * outerRadius;
        mask[1].color = edgeColor;
        mask[2].x = centerX + cos1 * outerRadius;
        mask[2].y = centerY + sin1 * outerRadius;
        mask[2].color = edgeColor;
        mask[3].x = feather[2].x;
        mask[3].y = feather[2].y;
        mask[3].color = edgeColor;
        for (Vertex2DPixel& vertex : mask)
        {
            vertex.u = 0.5f;
            vertex.v = 0.5f;
        }
        engine.DrawPoly(whiteMip, mask, 4, eyeClip, kVRAlphaOverlaySpec);
    }
}

} // namespace Poseidon::VR
