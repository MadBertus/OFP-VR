#include <PoseidonGL33/VR/ControllerModelRenderer.hpp>

#include <Poseidon/Asset/Formats/glTF/GltfLoader.hpp>
#include <Poseidon/World/Model/ModelComputation.hpp>
#include <Poseidon/World/Model/Model.hpp>
#include <Poseidon/World/Model/ShapeAdapter.hpp>
#include <PoseidonGL33/EngineGL33.hpp>

#include <Poseidon/Foundation/Framework/Log.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace
{
using namespace Poseidon;

using Mesh = Poseidon::Model::Mesh;
using ModelVector3 = Poseidon::Model::Vector3;

void AppendTriangle(Mesh& mesh, const ModelVector3& a, const ModelVector3& b, const ModelVector3& c,
                    const ModelVector3& normal)
{
    const uint32_t first = static_cast<uint32_t>(mesh.vertices.size());
    mesh.vertices.emplace_back(a, normal, Poseidon::Model::Vector2(0.0f, 0.0f));
    mesh.vertices.emplace_back(b, normal, Poseidon::Model::Vector2(0.0f, 0.0f));
    mesh.vertices.emplace_back(c, normal, Poseidon::Model::Vector2(0.0f, 0.0f));
    // The GL33 engine keeps the original Direct3D clockwise front-face rule.
    const uint32_t index = static_cast<uint32_t>(mesh.triangles.size());
    mesh.triangles.emplace_back(first, first + 2, first + 1);
    mesh.triangles.back().originalIndex = index;
}

void AppendQuad(Mesh& mesh, const std::array<ModelVector3, 4>& points, const ModelVector3& normal)
{
    const uint32_t first = static_cast<uint32_t>(mesh.vertices.size());
    for (const ModelVector3& point : points)
        mesh.vertices.emplace_back(point, normal, Poseidon::Model::Vector2(0.0f, 0.0f));
    // Reverse the outward CCW point order to match the engine's CW front face.
    const uint32_t index = static_cast<uint32_t>(mesh.triangles.size());
    mesh.triangles.emplace_back(first, first + 2, first + 1);
    mesh.triangles.back().originalIndex = index;
    mesh.triangles.emplace_back(first, first + 3, first + 2);
    mesh.triangles.back().originalIndex = index + 1;
}

void AppendBox(Mesh& mesh, float x, float y, float z, float halfX, float halfY, float halfZ)
{
    const float x0 = x - halfX, x1 = x + halfX;
    const float y0 = y - halfY, y1 = y + halfY;
    const float z0 = z - halfZ, z1 = z + halfZ;
    AppendQuad(mesh, {{{x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}}}, {0, 0, 1});
    AppendQuad(mesh, {{{x1, y0, z0}, {x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0}}}, {0, 0, -1});
    AppendQuad(mesh, {{{x1, y0, z1}, {x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1}}}, {1, 0, 0});
    AppendQuad(mesh, {{{x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0}}}, {-1, 0, 0});
    AppendQuad(mesh, {{{x0, y1, z0}, {x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}}}, {0, 1, 0});
    AppendQuad(mesh, {{{x0, y0, z1}, {x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}}}, {0, -1, 0});
}

void AppendButton(Mesh& mesh, float x, float y, float frontZ, float radius, float depth, unsigned sides = 12)
{
    const float backZ = frontZ - depth;
    for (unsigned side = 0; side < sides; ++side)
    {
        const float a0 = static_cast<float>(side) * 6.28318530718f / sides;
        const float a1 = static_cast<float>(side + 1) * 6.28318530718f / sides;
        const ModelVector3 p0(x + radius * std::cos(a0), y + radius * std::sin(a0), backZ);
        const ModelVector3 p1(x + radius * std::cos(a1), y + radius * std::sin(a1), backZ);
        const ModelVector3 p2(x + radius * std::cos(a1), y + radius * std::sin(a1), frontZ);
        const ModelVector3 p3(x + radius * std::cos(a0), y + radius * std::sin(a0), frontZ);
        const float mid = (a0 + a1) * 0.5f;
        AppendQuad(mesh, {{p0, p1, p2, p3}}, {std::cos(mid), std::sin(mid), 0.0f});
        AppendTriangle(mesh, {x, y, frontZ}, p3, p2, {0, 0, 1});
        AppendTriangle(mesh, {x, y, backZ}, p1, p0, {0, 0, -1});
    }
}

Ref<ObjectColored> MakeFallbackPart(Mesh mesh, const char* name, const Color& color)
{
    if (mesh.triangles.empty())
        return nullptr;
    mesh.materials.emplace_back("vr-controller-fallback");
    mesh.boundingBox = Poseidon::Model::ModelComputation::computeBoundingBox(mesh.vertices);
    mesh.boundingSphere = Poseidon::Model::ModelComputation::computeBoundingSphere(mesh.boundingBox);
    mesh.bCenter = mesh.boundingBox.GetCenter();
    mesh.bRadius = mesh.boundingSphere.radius;

    Poseidon::Model::Model model;
    model.sourcePath = name;
    model.sourceFormat = "VRFallback";
    model.boundingBox = mesh.boundingBox;
    model.boundingSphere = mesh.boundingSphere;
    model.geometrySphere = mesh.boundingSphere;
    model.boundingCenter = mesh.boundingBox.GetCenter();
    Poseidon::Model::LODLevel lod(0.0f);
    lod.mesh = std::move(mesh);
    model.lodLevels.push_back(std::move(lod));

    Poseidon::LODShapeWithShadow* shape = Poseidon::Model::ShapeAdapter::convertToLODShape(model);
    if (!shape)
        return nullptr;
    Ref<ObjectColored> object = new Poseidon::ObjectColored(shape, -1);
    object->SetConstantColor(Poseidon::PackedColor(color));
    return object;
}

Vector3 RotateQuaternion(const std::array<float, 4>& q, Vector3Par v)
{
    const Vector3 u(q[0], q[1], q[2]);
    return 2.0f * u.DotProduct(v) * u + (q[3] * q[3] - u.DotProduct(u)) * v + 2.0f * q[3] * u.CrossProduct(v);
}

bool CanDrawControllerScene(Poseidon::ControllerSceneKind kind)
{
    // Render controller models only while a pointer-driven UI is active.
    // Gameplay and the model viewer use different hand presentation, while
    // None means there is no UI surface for the controller ray to target.
    return kind != Poseidon::ControllerSceneKind::None && kind != Poseidon::ControllerSceneKind::Gameplay &&
           kind != Poseidon::ControllerSceneKind::Viewer;
}

std::string Lowercase(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return value;
}

std::string BundledTouchControllerAsset(const std::string& profile, const std::string& systemName, size_t hand)
{
    const std::string loweredProfile = Lowercase(profile);
    const std::string loweredSystem = Lowercase(systemName);
    const std::string side = hand == static_cast<size_t>(Poseidon::XRHand::Left) ? "left" : "right";
    std::string modelName;

    if (loweredProfile.find("/meta/touch_controller_plus") != std::string::npos ||
        loweredProfile.find("/meta/touch_plus_controller") != std::string::npos)
    {
        modelName = "meta-quest-touch-plus-" + side + ".glb";
    }
    else if (loweredProfile.find("/oculus/touch_controller") != std::string::npos)
    {
        // Virtual Desktop may map Quest 3/3S to the legacy Oculus Touch
        // interaction profile. Use the ringless Touch Plus asset when the
        // runtime identifies that headset; Quest 2 keeps its ringed Touch V3.
        const bool questThree =
            loweredSystem.find("quest 3") != std::string::npos || loweredSystem.find("quest3") != std::string::npos;
        modelName = questThree ? "meta-quest-touch-plus-" + side + ".glb" : "oculus-touch-v3-" + side + ".glb";
    }

    if (modelName.empty())
        return {};
    return (std::filesystem::current_path() / "BIN" / "VR" / "ControllerModels" / modelName).string();
}

void ConvertGltfModelBasisToCWR(Poseidon::Model::Model& model)
{
    // OpenXR poses are converted to the CWR basis by reflecting Z. The glTF
    // loader preserves vertex coordinates, so reflect the asset's local basis
    // too; otherwise the converted pose acts on a different local frame and
    // reverses the controller model's front/back direction.
    auto reflectBounds = [](Poseidon::Model::BoundingBox& bounds)
    {
        const float oldMinZ = bounds.min.z;
        bounds.min.z = -bounds.max.z;
        bounds.max.z = -oldMinZ;
    };
    auto reflectSphere = [](Poseidon::Model::BoundingSphere& sphere) { sphere.center.z = -sphere.center.z; };

    for (auto& level : model.lodLevels)
    {
        auto& mesh = level.mesh;
        for (auto& vertex : mesh.vertices)
        {
            vertex.position.z = -vertex.position.z;
            vertex.normal.z = -vertex.normal.z;
        }
        for (auto& triangle : mesh.triangles)
            std::swap(triangle.indices[1], triangle.indices[2]);
        for (auto& quad : mesh.quads)
            std::swap(quad.indices[1], quad.indices[3]);
        for (auto& frame : mesh.frames)
            for (auto& position : frame.positions)
                position.z = -position.z;

        reflectBounds(mesh.boundingBox);
        reflectSphere(mesh.boundingSphere);
        mesh.bCenter.z = -mesh.bCenter.z;
    }

    reflectBounds(model.boundingBox);
    reflectSphere(model.boundingSphere);
    reflectSphere(model.geometrySphere);
    model.boundingCenter.z = -model.boundingCenter.z;
    model.centerOfMass.z = -model.centerOfMass.z;
    model.aimingCenter.z = -model.aimingCenter.z;
    model.autoCenter.z = -model.autoCenter.z;
    model.geometryCenter.z = -model.geometryCenter.z;
}
} // namespace

namespace Poseidon::GL33
{

void ControllerModelRenderer::Reset()
{
    for (auto& model : _models)
        model = nullptr;
    for (auto& model : _fallbackModels)
        model = {};
    for (auto& bytes : _loadedBytes)
        bytes.clear();
    _loadedAssetPaths = {};
    _fallbackLogged = {};
    _modelPoseLogged = {};
}

bool ControllerModelRenderer::LoadModel(size_t hand, const std::vector<uint8_t>& glb)
{
    if (hand >= _models.size() || glb.empty())
        return false;
    // Remember failed assets too, so one unsupported runtime GLB does not get
    // reparsed and logged in every eye of every frame.
    _loadedBytes[hand] = glb;

    Poseidon::Model::Model model;
    std::string error;
    if (!Poseidon::Asset::Formats::GltfLoader::LoadFromMemory(
            glb.data(), glb.size(), hand == 0 ? "openxr-left-controller.glb" : "openxr-right-controller.glb", model,
            &error))
    {
        LOG_WARN(Graphics, "OpenXR GL: could not parse {} controller GLB: {}", hand == 0 ? "left" : "right", error);
        return false;
    }

    ConvertGltfModelBasisToCWR(model);
    Poseidon::LODShapeWithShadow* shape = Poseidon::Model::ShapeAdapter::convertToLODShape(model);
    if (!shape)
    {
        LOG_WARN(Graphics, "OpenXR GL: could not convert {} controller GLB; using tracked silhouette",
                 hand == 0 ? "left" : "right");
        return false;
    }

    _models[hand] = new Poseidon::ObjectColored(shape, -1);
    _models[hand]->SetConstantColor(Poseidon::PackedColor(Poseidon::Color(1, 1, 1, 1)));
    LOG_INFO(Graphics, "OpenXR GL: converted {} static controller render model into CWR local basis",
             hand == 0 ? "left" : "right");
    LOG_INFO(Graphics,
             "OpenXR GL: {} controller model bounds after basis conversion min=({:.3f},{:.3f},{:.3f}) "
             "max=({:.3f},{:.3f},{:.3f})",
             hand == 0 ? "left" : "right", model.boundingBox.min.x, model.boundingBox.min.y, model.boundingBox.min.z,
             model.boundingBox.max.x, model.boundingBox.max.y, model.boundingBox.max.z);
    return true;
}

bool ControllerModelRenderer::LoadBundledModel(size_t hand, const std::string& path)
{
    if (hand >= _models.size() || path == _loadedAssetPaths[hand])
        return false;

    _loadedAssetPaths[hand] = path;
    _models[hand] = nullptr;
    _loadedBytes[hand].clear();
    if (path.empty())
        return false;

    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        LOG_WARN(Graphics, "OpenXR GL: no bundled controller model at {}; using 3D fallback", path);
        return false;
    }
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (bytes.empty())
    {
        LOG_WARN(Graphics, "OpenXR GL: bundled controller model {} is empty; using 3D fallback", path);
        return false;
    }

    const bool loaded = LoadModel(hand, bytes);
    LOG_INFO(Graphics, "OpenXR GL: {} bundled {} controller model ({} bytes)", loaded ? "loaded" : "could not load",
             hand == 0 ? "left" : "right", bytes.size());
    return loaded;
}

void ControllerModelRenderer::BuildFallbackModel(size_t hand)
{
    if (hand >= _fallbackModels.size() || _fallbackModels[hand].shell)
        return;

    Mesh shell;
    Mesh grip;
    Mesh controls;

    // A compact, ringless Quest Touch Plus silhouette: the hand grip, broad
    // controller head, thumb controls, and trigger are separate shaded meshes.
    // This works when a PC OpenXR runtime does not expose proprietary GLBs.
    AppendBox(shell, 0.0f, 0.012f, 0.022f, 0.034f, 0.041f, 0.031f);
    AppendBox(shell, 0.0f, -0.052f, 0.002f, 0.021f, 0.058f, 0.021f);
    AppendBox(shell, 0.0f, -0.104f, 0.004f, 0.018f, 0.010f, 0.018f);

    // A dark inset on the grip adds volume and keeps the lower handle legible
    // against bright terrain and the sky in the headset.
    AppendBox(grip, 0.0f, -0.054f, 0.0235f, 0.016f, 0.040f, 0.0035f);
    AppendBox(grip, 0.0f, -0.054f, -0.0205f, 0.016f, 0.040f, 0.0035f);

    const float handed = hand == static_cast<size_t>(Poseidon::XRHand::Left) ? -1.0f : 1.0f;
    // Trigger guard and trigger blade on the forward face.
    AppendBox(controls, -0.019f, 0.018f, 0.057f, 0.003f, 0.019f, 0.004f);
    AppendBox(controls, 0.019f, 0.018f, 0.057f, 0.003f, 0.019f, 0.004f);
    AppendBox(controls, 0.0f, -0.002f, 0.057f, 0.019f, 0.003f, 0.004f);
    AppendBox(controls, 0.0f, 0.020f, 0.063f, 0.006f, 0.017f, 0.004f);

    // Touch layout: thumbstick toward the outer edge, two face buttons inward.
    AppendButton(controls, handed * -0.019f, 0.040f, 0.058f, 0.010f, 0.008f, 16);
    AppendButton(controls, handed * 0.020f, 0.040f, 0.058f, 0.0065f, 0.007f);
    AppendButton(controls, handed * 0.020f, 0.020f, 0.058f, 0.0065f, 0.007f);
    AppendBox(controls, handed * 0.018f, 0.005f, 0.058f, 0.008f, 0.002f, 0.003f);

    _fallbackModels[hand].shell = MakeFallbackPart(
        std::move(shell), hand == 0 ? "vr-touch-left-shell" : "vr-touch-right-shell", Color(0.52f, 0.55f, 0.60f, 1.0f));
    _fallbackModels[hand].grip = MakeFallbackPart(
        std::move(grip), hand == 0 ? "vr-touch-left-grip" : "vr-touch-right-grip", Color(0.20f, 0.23f, 0.27f, 1.0f));
    _fallbackModels[hand].controls =
        MakeFallbackPart(std::move(controls), hand == 0 ? "vr-touch-left-controls" : "vr-touch-right-controls",
                         Color(0.14f, 0.16f, 0.19f, 1.0f));
    if (_fallbackModels[hand].shell && !_fallbackLogged[hand])
    {
        LOG_INFO(Graphics,
                 "OpenXR GL: runtime supplied no controller GLB; using procedural 3D Quest Touch fallback for {} hand",
                 hand == 0 ? "left" : "right");
        _fallbackLogged[hand] = true;
    }
}

void ControllerModelRenderer::DrawFallback(size_t hand, const Matrix4& cameraTransform,
                                           const Poseidon::XRHandInput& input)
{
    BuildFallbackModel(hand);
    auto& fallback = _fallbackModels[hand];
    if (!fallback.shell)
        return;

    // Procedural geometry has no runtime render-model origin. Anchor it to the
    // calibrated grip pose, just like bundled controller GLBs.
    const auto& orientationSource = input.gripOrientation;
    const Vector3 trackedPosition(input.gripPosition[0], input.gripPosition[1], input.gripPosition[2]);
    const Vector3 position = cameraTransform.FastTransform(trackedPosition);
    const Vector3 localForward = RotateQuaternion(orientationSource, Vector3(0, 0, 1));
    const Vector3 localUp = RotateQuaternion(orientationSource, Vector3(0, 1, 0));
    Matrix4 transform(MIdentity);
    transform.SetDirectionAndUp(cameraTransform.Rotate(localForward), cameraTransform.Rotate(localUp));
    transform.SetPosition(position);

    for (ObjectColored* object : {fallback.shell.GetRef(), fallback.grip.GetRef(), fallback.controls.GetRef()})
    {
        if (!object)
            continue;
        object->SetTransform(transform);
        object->Draw(0, ClipAll, *object);
    }
}

void ControllerModelRenderer::Draw(::EngineGL33& engine, const OpenXRGL& openXR, const Matrix4& cameraTransform,
                                   const Poseidon::XRInputSource& input, const Poseidon::ControllerUiScene& scene)
{
    if (!input.active || !CanDrawControllerScene(scene.kind))
        return;

    for (size_t hand = 0; hand < input.hands.size(); ++hand)
    {
        const Poseidon::XRHandInput& tracked = input.hands[hand];
        if (!tracked.active || (!tracked.gripPoseValid && !tracked.renderModelPoseValid))
            continue;

        const std::vector<uint8_t>& glb = openXR.GetControllerModelGlb(static_cast<Poseidon::XRHand>(hand));
        if (!glb.empty())
        {
            if (glb != _loadedBytes[hand] || !_loadedAssetPaths[hand].empty())
            {
                _loadedAssetPaths[hand].clear();
                _models[hand] = nullptr;
                LoadModel(hand, glb);
            }
        }
        else
        {
            const std::string assetPath = BundledTouchControllerAsset(
                openXR.GetActiveInteractionProfile(static_cast<Poseidon::XRHand>(hand)), openXR.GetSystemName(), hand);
            if (assetPath != _loadedAssetPaths[hand])
                LoadBundledModel(hand, assetPath);
        }

        if (_models[hand])
        {
            // A runtime model pose belongs only to the matching runtime GLB.
            // Bundled models use the calibrated grip pose even if a runtime
            // exposes a render-model space without returning a usable GLB.
            const bool useRuntimeModelPose = !glb.empty() && tracked.renderModelPoseValid;
            const auto& positionSource = useRuntimeModelPose ? tracked.renderModelPosition : tracked.gripPosition;
            // The calibrated grip orientation rotates the in-game hand and
            // weapon into their corrected firing pose. A controller model is
            // already authored in physical controller space, so keep it on
            // the uncalibrated tracked orientation to match the real device.
            const auto& orientationSource =
                useRuntimeModelPose ? tracked.renderModelOrientation : tracked.controllerGripOrientation;
            if (useRuntimeModelPose && !_modelPoseLogged[hand])
            {
                LOG_INFO(Graphics, "OpenXR GL: using runtime glTF-origin pose for {} controller model",
                         hand == 0 ? "left" : "right");
                _modelPoseLogged[hand] = true;
            }
            const Vector3 trackedPosition(positionSource[0], positionSource[1], positionSource[2]);
            const Vector3 position = cameraTransform.FastTransform(trackedPosition);
            const Vector3 localForward = RotateQuaternion(orientationSource, Vector3(0, 0, 1));
            const Vector3 localUp = RotateQuaternion(orientationSource, Vector3(0, 1, 0));
            Matrix4 transform(MIdentity);
            transform.SetDirectionAndUp(cameraTransform.Rotate(localForward), cameraTransform.Rotate(localUp));
            transform.SetPosition(position);
            _models[hand]->SetTransform(transform);
            _models[hand]->Draw(0, ClipAll, *_models[hand]);
        }
        else if (tracked.gripPoseValid)
        {
            DrawFallback(hand, cameraTransform, tracked);
        }
    }

    if (input.uiAimRayValid)
    {
        const Vector3 localStart(input.uiAimRayStart[0], input.uiAimRayStart[1], input.uiAimRayStart[2]);
        const Vector3 localEnd(input.uiAimRayEnd[0], input.uiAimRayEnd[1], input.uiAimRayEnd[2]);
        const Vector3 start = cameraTransform.FastTransform(localStart);
        const Vector3 end = cameraTransform.FastTransform(localEnd);
        if ((end - start).SquareSize() > 0.0001f)
        {
            // Draw the same active-hand aim ray that drives the head-locked UI
            // cursor, so the player can see why a menu/map point is targeted.
            // DrawLine3D defaults to 3 projected pixels; make the controller
            // ray 30 pixels wide for VR visibility without changing its range.
            // The controller beam is a UI affordance. Do not let terrain or
            // world objects hide it between the controller and HUD plane.
            engine.DrawLine3D(start, end, PackedColor(Color(0.20f, 0.90f, 1.0f, 1.0f)), NoZBuf | DisableSun, 30.0f);
        }
    }
}

} // namespace Poseidon::GL33
