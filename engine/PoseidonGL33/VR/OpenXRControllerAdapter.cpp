#include <PoseidonGL33/EngineGL33.hpp>
#include <PoseidonGL33/VR/ControllerModelRenderer.hpp>
#include <PoseidonGL33/VR/OpenXRAdapterMath.hpp>

#include <Poseidon/Foundation/Framework/Log.hpp>

#include <cstddef>

// Converts controller-model poses into the CWR basis and submits their meshes
// plus the active-hand aim ray through the shared renderer.
using OpenXRAdapterMath::Inverse;
using OpenXRAdapterMath::Multiply;
using OpenXRAdapterMath::Rotate;
using OpenXRAdapterMath::ToCWR;

namespace
{
Poseidon::GL33::ControllerModelRenderer& GetControllerModelRenderer()
{
    static Poseidon::GL33::ControllerModelRenderer renderer;
    return renderer;
}
} // namespace
void EngineGL33::DrawVRControllerModels(const Matrix4& cameraTransform, const Poseidon::XRInputSource& input,
                                        const Poseidon::ControllerUiScene& scene)
{
    Poseidon::XRInputSource renderedInput = input;
    if (_xrOriginPoseValid)
    {
        const XrQuaternionf originInverse = Inverse(_xrOriginPose.orientation);
        for (size_t hand = 0; hand < renderedInput.hands.size(); ++hand)
        {
            auto& target = renderedInput.hands[hand];
            const auto& runtimeModelGlb = _openXR.GetControllerModelGlb(static_cast<Poseidon::XRHand>(hand));
            XrPosef modelPose{};
            if (!runtimeModelGlb.empty() &&
                _openXR.GetControllerRenderModelPose(static_cast<Poseidon::XRHand>(hand), modelPose))
            {
                const XrVector3f stageDelta{modelPose.position.x - _xrOriginPose.position.x,
                                            modelPose.position.y - _xrOriginPose.position.y,
                                            modelPose.position.z - _xrOriginPose.position.z};
                const Vector3 relativePosition =
                    ToCWR(Rotate(originInverse, Vector3(stageDelta.x, stageDelta.y, stageDelta.z)));
                const XrQuaternionf relativeOrientation = Multiply(originInverse, modelPose.orientation);
                XrQuaternionf cwrModelOrientation{-relativeOrientation.x, -relativeOrientation.y, relativeOrientation.z,
                                                  relativeOrientation.w};
                target.renderModelPoseValid = true;
                target.renderModelPosition = {relativePosition.X(), relativePosition.Y(), relativePosition.Z()};
                target.renderModelOrientation = {cwrModelOrientation.x, cwrModelOrientation.y, cwrModelOrientation.z,
                                                 cwrModelOrientation.w};
                // Keep a runtime GLB in its physical controller pose. The
                // calibrated grip pose is deliberately for the in-game hand
                // and weapon only; applying that large weapon-facing rotation
                // to the controller model makes it start at the wrong angle and
                // exaggerates every tracked turn.
                if (_xrEyeCapturePending && _xrCurrentStereoEye == 0)
                {
                    const XrQuaternionf gripOrientation{target.gripOrientation[0], target.gripOrientation[1],
                                                        target.gripOrientation[2], target.gripOrientation[3]};
                    const XrQuaternionf modelOrientation{
                        target.renderModelOrientation[0], target.renderModelOrientation[1],
                        target.renderModelOrientation[2], target.renderModelOrientation[3]};
                    const Vector3 modelDelta(target.renderModelPosition[0] - target.gripPosition[0],
                                             target.renderModelPosition[1] - target.gripPosition[1],
                                             target.renderModelPosition[2] - target.gripPosition[2]);
                    const Vector3 modelDeltaInGrip = Rotate(Inverse(gripOrientation), modelDelta);
                    const XrQuaternionf modelRotationInGrip = Multiply(Inverse(gripOrientation), modelOrientation);
                    LOG_INFO(Graphics,
                             "OpenXR capture controller {} model-relative-to-grip P=({:.3f},{:.3f},{:.3f}) "
                             "Q=({:.3f},{:.3f},{:.3f},{:.3f})",
                             hand, modelDeltaInGrip.X(), modelDeltaInGrip.Y(), modelDeltaInGrip.Z(),
                             modelRotationInGrip.x, modelRotationInGrip.y, modelRotationInGrip.z,
                             modelRotationInGrip.w);
                    LOG_INFO(
                        Graphics,
                        "OpenXR capture controller {} gripP=({:.3f},{:.3f},{:.3f}) gripQ=({:.3f},{:.3f},{:.3f},{:.3f}) "
                        "modelP=({:.3f},{:.3f},{:.3f}) modelQ=({:.3f},{:.3f},{:.3f},{:.3f})",
                        hand, target.gripPosition[0], target.gripPosition[1], target.gripPosition[2],
                        target.gripOrientation[0], target.gripOrientation[1], target.gripOrientation[2],
                        target.gripOrientation[3], target.renderModelPosition[0], target.renderModelPosition[1],
                        target.renderModelPosition[2], target.renderModelOrientation[0],
                        target.renderModelOrientation[1], target.renderModelOrientation[2],
                        target.renderModelOrientation[3]);
                }
            }
            else
            {
                // Bundled and procedural models have no runtime-specific model
                // origin. Keep their orientation tied to the raw tracked grip;
                // the separate calibrated grip orientation is only for the
                // in-game hand and weapon pose.
                target.renderModelPoseValid = false;
            }
        }
    }

    // Keep the beam rooted in OpenXR's aim pose. A render-model origin can be
    // several centimetres from the aim pose and its forward axis is asset
    // specific; deriving the beam from the model had made it miss the cursor.
    GetControllerModelRenderer().Draw(*this, _openXR, cameraTransform, renderedInput, scene);
}

void EngineGL33::ResetVRControllerModels()
{
    GetControllerModelRenderer().Reset();
}
