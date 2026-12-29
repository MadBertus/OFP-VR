#pragma once

#include <Poseidon/Graphics/Core/Engine.hpp>
#include <Poseidon/Graphics/Rendering/RenderFlags.hpp>

#include <algorithm>

namespace Poseidon::VR
{

inline constexpr int kVRTransitionAlphaOverlaySpec = static_cast<int>(render::MergeLegacy(
    render::LegacySpec{render::Routing::None, render::Material::None,
                       render::Backend::NoZBuf | render::Backend::IsAlpha}));

// Draw a full-eye black frame through the head-locked screen-space path. The
// alpha envelope is selected by World so transitions can fade around the
// actual snap turn or teleport while preserving both eye render targets.
inline void DrawTransitionBlackout(Engine& engine, const MipInfo& whiteMip, float alpha)
{
    alpha = std::clamp(alpha, 0.0f, 1.0f);
    if (alpha <= 0.001f)
        return;

    const float width = static_cast<float>(engine.Width2D());
    const float height = static_cast<float>(engine.Height2D());
    if (width <= 0.0f || height <= 0.0f)
        return;

    Vertex2DPixel quad[4];
    const float x[4] = {0.0f, width, width, 0.0f};
    const float y[4] = {0.0f, 0.0f, height, height};
    const PackedColor color(Color(0.0f, 0.0f, 0.0f, alpha));
    for (int i = 0; i < 4; ++i)
    {
        quad[i].x = x[i];
        quad[i].y = y[i];
        quad[i].u = 0.5f;
        quad[i].v = 0.5f;
        quad[i].color = color;
    }
    engine.DrawPoly(whiteMip, quad, 4, Rect2DPixel(0.0f, 0.0f, width, height), kVRTransitionAlphaOverlaySpec);
}

} // namespace Poseidon::VR
