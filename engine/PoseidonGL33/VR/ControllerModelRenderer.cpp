#include <PoseidonGL33/VR/ControllerModelRenderer.hpp>

#include <Poseidon/Asset/Formats/glTF/GltfLoader.hpp>
#include <Poseidon/World/Model/Model.hpp>
#include <Poseidon/World/Model/ShapeAdapter.hpp>
#include <PoseidonGL33/EngineGL33.hpp>

#include <Poseidon/Foundation/Framework/Log.hpp>

#include <algorithm>
#include <cmath>

namespace
{
using namespace Poseidon;

Vector3 RotateQuaternion(const std::array<float, 4>& q, Vector3Par v)
{
    const Vector3 u(q[0], q[1], q[2]);
    return 2.0f * u.DotProduct(v) * u + (q[3] * q[3] - u.DotProduct(u)) * v +
           2.0f * q[3] * u.CrossProduct(v);
}

bool IsMenuScene(Poseidon::ControllerSceneKind kind)
{
    return kind != Poseidon::ControllerSceneKind::None && kind != Poseidon::ControllerSceneKind::Gameplay &&
           kind != Poseidon::ControllerSceneKind::Viewer;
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
    auto reflectSphere = [](Poseidon::Model::BoundingSphere& sphere)
    {
        sphere.center.z = -sphere.center.z;
    };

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
    for (auto& bytes : _loadedBytes)
        bytes.clear();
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
            glb.data(), glb.size(), hand == 0 ? "openxr-left-controller.glb" : "openxr-right-controller.glb",
            model, &error))
    {
        LOG_WARN(Graphics, "OpenXR GL: could not parse {} controller GLB: {}",
                 hand == 0 ? "left" : "right", error);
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
    _models[hand]->SetSpecial(::DisableSun);
    _models[hand]->SetConstantColor(Poseidon::PackedColor(Poseidon::Color(1, 1, 1, 1)));
    LOG_INFO(Graphics, "OpenXR GL: converted {} static controller render model into CWR local basis",
             hand == 0 ? "left" : "right");
    LOG_INFO(Graphics, "OpenXR GL: {} controller model bounds after basis conversion min=({:.3f},{:.3f},{:.3f}) max=({:.3f},{:.3f},{:.3f})",
             hand == 0 ? "left" : "right", model.boundingBox.min.x, model.boundingBox.min.y,
             model.boundingBox.min.z, model.boundingBox.max.x, model.boundingBox.max.y, model.boundingBox.max.z);
    return true;
}

void ControllerModelRenderer::DrawFallback(::EngineGL33& engine, size_t hand, const Matrix4& cameraTransform,
                                           const Poseidon::XRHandInput& input)
{
    if (!_fallbackLogged[hand])
    {
        LOG_INFO(Graphics, "OpenXR GL: using tracked {} controller silhouette",
                 hand == 0 ? "left" : "right");
        _fallbackLogged[hand] = true;
    }

    const Vector3 trackedPosition(input.gripPosition[0], input.gripPosition[1], input.gripPosition[2]);
    const Vector3 position = cameraTransform.FastTransform(trackedPosition);
    auto direction = [&](Vector3Par local)
    {
        return cameraTransform.Rotate(RotateQuaternion(input.gripOrientation, local));
    };
    const Vector3 right = direction(Vector3(1, 0, 0));
    const Vector3 down = direction(Vector3(0, -1, 0));
    const Vector3 forward = direction(Vector3(0, 0, 1));
    const Vector3 panel = position + 0.012f * forward;
    const PackedColor shell(Color(0.52f, 0.56f, 0.60f, 1.0f));
    const PackedColor grip(Color(0.20f, 0.23f, 0.27f, 1.0f));
    const PackedColor accent = hand == 0 ? PackedColor(Color(0.20f, 0.68f, 0.95f, 1.0f))
                                         : PackedColor(Color(0.95f, 0.58f, 0.20f, 1.0f));

    // Thin unlit panels form a readable controller silhouette in the user's
    // hands without introducing a world object or changing the desktop view.
    engine.Draw3D(panel, down, right, ClipAll, shell, DisableSun, nullptr, -0.027f, 0.0f, 0.027f, 0.070f);
    engine.Draw3D(panel + 0.002f * forward, down, right, ClipAll, grip, DisableSun, nullptr,
                  -0.018f, 0.064f, 0.018f, 0.145f);
    engine.Draw3D(panel + 0.004f * forward + 0.009f * right + 0.012f * down, down, right, ClipAll,
                  accent, DisableSun, nullptr, -0.010f, 0.0f, 0.010f, 0.012f);
    engine.Draw3D(panel + 0.004f * forward - 0.012f * down, down, right, ClipAll,
                  grip, DisableSun, nullptr, -0.009f, 0.026f, 0.009f, 0.045f);
}

void ControllerModelRenderer::Draw(::EngineGL33& engine, const OpenXRGL& openXR, const Matrix4& cameraTransform,
                                   const Poseidon::XRInputSource& input,
                                   const Poseidon::ControllerUiScene& scene)
{
    if (!input.active || !IsMenuScene(scene.kind))
        return;

    for (size_t hand = 0; hand < input.hands.size(); ++hand)
    {
        const Poseidon::XRHandInput& tracked = input.hands[hand];
        if (!tracked.active || (!tracked.gripPoseValid && !tracked.renderModelPoseValid))
            continue;

        const std::vector<uint8_t>& glb = openXR.GetControllerModelGlb(static_cast<Poseidon::XRHand>(hand));
        if (!glb.empty() && glb != _loadedBytes[hand])
            LoadModel(hand, glb);

        if (_models[hand])
        {
            const auto& positionSource = tracked.renderModelPoseValid ? tracked.renderModelPosition : tracked.gripPosition;
            const auto& orientationSource = tracked.renderModelPoseValid ? tracked.renderModelOrientation : tracked.gripOrientation;
            if (tracked.renderModelPoseValid && !_modelPoseLogged[hand])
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
            DrawFallback(engine, hand, cameraTransform, tracked);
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
            engine.DrawLine3D(start, end, PackedColor(Color(0.20f, 0.90f, 1.0f, 1.0f)), DisableSun, 30.0f);
        }
    }
}

} // namespace Poseidon::GL33
