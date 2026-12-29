#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include <Poseidon/Input/ControllerUiScene.hpp>
#include <Poseidon/VR/XRInputSource.hpp>
#include <Poseidon/World/Scene/Object.hpp>
#include <PoseidonGL33/VR/OpenXRGL.hpp>

class EngineGL33;

namespace Poseidon::GL33
{

// Draws OpenXR runtime or locally bundled controller GLB assets in UI scenes.
// A procedural tracked model is used when neither source has a usable asset.
class ControllerModelRenderer
{
  public:
    void Reset();
    void Draw(::EngineGL33& engine, const OpenXRGL& openXR, const Matrix4& cameraTransform,
              const Poseidon::XRInputSource& input, const Poseidon::ControllerUiScene& scene);

  private:
    bool LoadModel(size_t hand, const std::vector<uint8_t>& glb);
    bool LoadBundledModel(size_t hand, const std::string& path);
    void BuildFallbackModel(size_t hand);
    void DrawFallback(size_t hand, const Matrix4& cameraTransform, const Poseidon::XRHandInput& input);

    struct FallbackControllerModel
    {
        Ref<ObjectColored> shell{};
        Ref<ObjectColored> grip{};
        Ref<ObjectColored> controls{};
    };

    std::array<Ref<ObjectColored>, 2> _models{};
    std::array<FallbackControllerModel, 2> _fallbackModels{};
    std::array<std::vector<uint8_t>, 2> _loadedBytes{};
    std::array<std::string, 2> _loadedAssetPaths{};
    std::array<bool, 2> _fallbackLogged{};
    std::array<bool, 2> _modelPoseLogged{};
};

} // namespace Poseidon::GL33
