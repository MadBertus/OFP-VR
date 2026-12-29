#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include <Poseidon/Input/ControllerUiScene.hpp>
#include <Poseidon/VR/XRInputSource.hpp>
#include <Poseidon/World/Scene/Object.hpp>
#include <PoseidonGL33/VR/OpenXRGL.hpp>

class EngineGL33;

namespace Poseidon::GL33
{

// Draws static OpenXR controller GLB assets in UI scenes. A small tracked
// silhouette is used when the runtime has no render-model asset or its GLB
// cannot be converted by ShapeAdapter.
class ControllerModelRenderer
{
public:
    void Reset();
    void Draw(::EngineGL33& engine, const OpenXRGL& openXR, const Matrix4& cameraTransform,
              const Poseidon::XRInputSource& input, const Poseidon::ControllerUiScene& scene);

private:
    bool LoadModel(size_t hand, const std::vector<uint8_t>& glb);
    void DrawFallback(::EngineGL33& engine, size_t hand, const Matrix4& cameraTransform,
                      const Poseidon::XRHandInput& input);

    std::array<Ref<ObjectColored>, 2> _models{};
    std::array<std::vector<uint8_t>, 2> _loadedBytes{};
    std::array<bool, 2> _fallbackLogged{};
    std::array<bool, 2> _modelPoseLogged{};
};

} // namespace Poseidon::GL33
