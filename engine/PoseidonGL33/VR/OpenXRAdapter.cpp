#include <PoseidonGL33/EngineGL33.hpp>
#include <PoseidonGL33/VR/ControllerModelRenderer.hpp>
#include <Poseidon/Input/InputSubsystem.hpp>
#include <Poseidon/Core/Config/UserConfig.hpp>
#include <Poseidon/Foundation/Framework/Log.hpp>
#include <Poseidon/Graphics/Core/GLClear.hpp>
#include <Poseidon/Graphics/Core/GLPipelineState.hpp>
#include <Poseidon/Graphics/Shared/PNGWriter.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <utility>
#include <vector>

namespace
{
constexpr float kHudPlaneDefaultDistance = 8.0f;
constexpr float kHudPlaneMinDistance = 2.0f;
constexpr float kHudPlaneMaxDistance = 20.0f;
// Keep the legacy screen's physical size close to the previous 2 m layout;
// moving the plane to 8 m should reduce its angular size instead of stretching
// it to fill the whole headset view again.
constexpr float kHudPlaneReferenceDistance = 2.0f;

float HudPlaneDistance()
{
    const float configured = USER_CONFIG.vrHudDistanceMeters;
    return std::isfinite(configured)
               ? std::clamp(configured, kHudPlaneMinDistance, kHudPlaneMaxDistance)
               : kHudPlaneDefaultDistance;
}

XrQuaternionf Multiply(const XrQuaternionf& a, const XrQuaternionf& b)
{
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
            a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

XrQuaternionf LocalAxisRotation(float degrees, float axisX, float axisY, float axisZ)
{
    constexpr float kDegreesToRadians = 0.01745329251994329577f;
    const float safeDegrees = std::isfinite(degrees) ? std::clamp(degrees, -180.0f, 180.0f) : 0.0f;
    const float halfAngle = safeDegrees * kDegreesToRadians * 0.5f;
    const float sine = std::sin(halfAngle);
    return {axisX * sine, axisY * sine, axisZ * sine, std::cos(halfAngle)};
}

XrQuaternionf RightControllerLocalRotationOffset()
{
    // Keep the current in-game hand calibration as the neutral pose. These
    // three angles were the user's working calibration before exposing
    // zero-centered adjustment sliders in VR settings.
    const XrQuaternionf basePitch = LocalAxisRotation(144.0f, 1.0f, 0.0f, 0.0f);
    const XrQuaternionf baseYaw = LocalAxisRotation(54.0f, 0.0f, 1.0f, 0.0f);
    const XrQuaternionf baseRoll = LocalAxisRotation(-36.0f, 0.0f, 0.0f, 1.0f);
    const XrQuaternionf baseCalibration = Multiply(Multiply(basePitch, baseYaw), baseRoll);

    // These are CWR-local axes: +X is right/pitch, +Y is up/yaw, and +Z is
    // forward/roll. Right multiplication composes the calibration in the
    // tracked controller's local basis (roll, then yaw, then pitch on vectors).
    const XrQuaternionf pitch = LocalAxisRotation(USER_CONFIG.vrRightControllerPitchDegrees, 1.0f, 0.0f, 0.0f);
    const XrQuaternionf yaw = LocalAxisRotation(USER_CONFIG.vrRightControllerYawDegrees, 0.0f, 1.0f, 0.0f);
    const XrQuaternionf roll = LocalAxisRotation(USER_CONFIG.vrRightControllerRollDegrees, 0.0f, 0.0f, 1.0f);
    const XrQuaternionf userOffset = Multiply(Multiply(pitch, yaw), roll);
    return Multiply(baseCalibration, userOffset);
}

std::array<float, 2> ApplyThumbstickDeadzone(float x, float y, int deadzonePercent)
{
    if (!std::isfinite(x)) x = 0.0f;
    if (!std::isfinite(y)) y = 0.0f;
    x = std::clamp(x, -1.0f, 1.0f);
    y = std::clamp(y, -1.0f, 1.0f);

    const float magnitude = std::sqrt(x * x + y * y);
    const float deadzone = std::clamp(deadzonePercent, 0, 99) * 0.01f;
    if (magnitude <= deadzone || magnitude <= 0.000001f)
        return {0.0f, 0.0f};

    // Rescale the range outside the radial deadzone back to 0..1, preserving
    // direction so diagonal movement and turning stay circular.
    const float clampedMagnitude = std::min(magnitude, 1.0f);
    const float scaledMagnitude = (clampedMagnitude - deadzone) / (1.0f - deadzone);
    const float scale = scaledMagnitude / magnitude;
    return {x * scale, y * scale};
}

XrQuaternionf Inverse(const XrQuaternionf& q)
{
    return {-q.x, -q.y, -q.z, q.w};
}

XrQuaternionf AverageOrientation(const XrQuaternionf& a, XrQuaternionf b)
{
    const float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (dot < 0.0f)
        b = {-b.x, -b.y, -b.z, -b.w};
    XrQuaternionf average{a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w};
    const float length = std::sqrt(average.x * average.x + average.y * average.y +
                                   average.z * average.z + average.w * average.w);
    if (length < 0.000001f)
        return a;
    average.x /= length;
    average.y /= length;
    average.z /= length;
    average.w /= length;
    return average;
}

Vector3 Rotate(const XrQuaternionf& q, const Vector3& v)
{
    const XrQuaternionf p{v.X(), v.Y(), v.Z(), 0.0f};
    const XrQuaternionf rotated = Multiply(Multiply(q, p), Inverse(q));
    return Vector3(rotated.x, rotated.y, rotated.z);
}

Vector3 ToCWR(const Vector3& v)
{
    // OpenXR uses right-handed -Z-forward; CWR uses +Z-forward, with Y up.
    return Vector3(v.X(), v.Y(), -v.Z());
}

Matrix4 OrientationFromOpenXR(const XrQuaternionf& q)
{
    Vector3 forward = ToCWR(Rotate(q, Vector3(0, 0, -1)));
    Vector3 up = ToCWR(Rotate(q, Vector3(0, 1, 0)));
    Matrix4 result(MIdentity);
    result.SetDirectionAndUp(forward, up);
    return result;
}

float PositiveTangent(float angle)
{
    const float tangent = std::tan(angle);
    return std::max(0.001f, std::fabs(tangent));
}

Poseidon::GL33::ControllerModelRenderer& GetControllerModelRenderer()
{
    static Poseidon::GL33::ControllerModelRenderer renderer;
    return renderer;
}

bool CaptureEyeImage(const Poseidon::GL33::OpenXREye& eye, const char* path)
{
    const int width = static_cast<int>(eye.width);
    const int height = static_cast<int>(eye.height);
    if (!eye.framebuffer || width <= 0 || height <= 0)
        return false;

    GLint previousReadFramebuffer = 0;
    GLint previousReadBuffer = GL_BACK;
    GLint previousPackAlignment = 4;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previousReadFramebuffer);
    glGetIntegerv(GL_READ_BUFFER, &previousReadBuffer);
    glGetIntegerv(GL_PACK_ALIGNMENT, &previousPackAlignment);

    std::vector<uint8_t> pixels(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, eye.framebuffer);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());

    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(previousReadFramebuffer));
    glReadBuffer(static_cast<GLenum>(previousReadBuffer));
    glPixelStorei(GL_PACK_ALIGNMENT, previousPackAlignment);

    // OpenGL readback starts at the lower-left; PNG rows start at the top.
    std::vector<uint8_t> topDown(pixels.size());
    const size_t rowBytes = static_cast<size_t>(width) * 4;
    for (int y = 0; y < height; ++y)
        std::copy_n(pixels.data() + static_cast<size_t>(height - 1 - y) * rowBytes,
                    rowBytes, topDown.data() + static_cast<size_t>(y) * rowBytes);
    return Poseidon::PNGWriter::WritePNG(path, width, height, 4, topDown.data());
}
} // namespace

bool EngineGL33::ToggleStereoMode()
{
    if (!_sdlWindow || !_glContext)
        return false;
    _xrOriginPoseValid = false;
    if (!_openXR.Toggle(_sdlWindow, static_cast<SDL_GLContext>(_glContext)))
        return false;
    _xrDesktopMirrorBlackened = false;
    _xrEyeCapturePending = _openXR.IsRequested() && USER_CONFIG.vrCaptureEyeScreenshots;
    _xrEyeCaptureMask = 0;
    if (_xrEyeCapturePending)
    {
        ++_xrEyeCaptureSerial;
        LOG_INFO(Graphics, "OpenXR GL: queued paired eye screenshot capture {}", _xrEyeCaptureSerial);
    }
    return true;
}

bool EngineGL33::QueueStereoEyeScreenshotCapture()
{
    if (!_openXR.IsRequested())
        return false;

    _xrEyeCapturePending = true;
    _xrEyeCaptureMask = 0;
    ++_xrEyeCaptureSerial;
    LOG_INFO(Graphics, "OpenXR GL: F12 queued paired eye screenshot capture {}", _xrEyeCaptureSerial);
    return true;
}

void EngineGL33::DrawVRControllerModels(const Matrix4& cameraTransform, const Poseidon::XRInputSource& input,
                                        const Poseidon::ControllerUiScene& scene)
{
    Poseidon::XRInputSource renderedInput = input;
    if (_xrOriginPoseValid)
    {
        const XrQuaternionf originInverse = Inverse(_xrOriginPose.orientation);
        for (size_t hand = 0; hand < renderedInput.hands.size(); ++hand)
        {
            XrPosef modelPose{};
            if (!_openXR.GetControllerRenderModelPose(static_cast<Poseidon::XRHand>(hand), modelPose))
                continue;

            const XrVector3f stageDelta{modelPose.position.x - _xrOriginPose.position.x,
                                        modelPose.position.y - _xrOriginPose.position.y,
                                        modelPose.position.z - _xrOriginPose.position.z};
            const Vector3 relativePosition = ToCWR(Rotate(originInverse,
                Vector3(stageDelta.x, stageDelta.y, stageDelta.z)));
            const XrQuaternionf relativeOrientation = Multiply(originInverse, modelPose.orientation);
            XrQuaternionf cwrModelOrientation{-relativeOrientation.x, -relativeOrientation.y,
                                              relativeOrientation.z, relativeOrientation.w};
            auto& target = renderedInput.hands[hand];
            target.renderModelPoseValid = true;
            target.renderModelPosition = {relativePosition.X(), relativePosition.Y(), relativePosition.Z()};
            target.renderModelOrientation = {cwrModelOrientation.x, cwrModelOrientation.y,
                                             cwrModelOrientation.z, cwrModelOrientation.w};
            if (_xrEyeCapturePending && _xrCurrentStereoEye == 0)
            {
                const XrQuaternionf gripOrientation{target.gripOrientation[0], target.gripOrientation[1],
                                                    target.gripOrientation[2], target.gripOrientation[3]};
                const XrQuaternionf modelOrientation{target.renderModelOrientation[0],
                                                     target.renderModelOrientation[1],
                                                     target.renderModelOrientation[2],
                                                     target.renderModelOrientation[3]};
                const Vector3 modelDelta(target.renderModelPosition[0] - target.gripPosition[0],
                                         target.renderModelPosition[1] - target.gripPosition[1],
                                         target.renderModelPosition[2] - target.gripPosition[2]);
                const Vector3 modelDeltaInGrip = Rotate(Inverse(gripOrientation), modelDelta);
                const XrQuaternionf modelRotationInGrip = Multiply(Inverse(gripOrientation), modelOrientation);
                LOG_INFO(Graphics,
                         "OpenXR capture controller {} model-relative-to-grip P=({:.3f},{:.3f},{:.3f}) Q=({:.3f},{:.3f},{:.3f},{:.3f})",
                         hand, modelDeltaInGrip.X(), modelDeltaInGrip.Y(), modelDeltaInGrip.Z(),
                         modelRotationInGrip.x, modelRotationInGrip.y, modelRotationInGrip.z,
                         modelRotationInGrip.w);
                LOG_INFO(Graphics,
                         "OpenXR capture controller {} gripP=({:.3f},{:.3f},{:.3f}) gripQ=({:.3f},{:.3f},{:.3f},{:.3f}) modelP=({:.3f},{:.3f},{:.3f}) modelQ=({:.3f},{:.3f},{:.3f},{:.3f})",
                         hand, target.gripPosition[0], target.gripPosition[1], target.gripPosition[2],
                         target.gripOrientation[0], target.gripOrientation[1], target.gripOrientation[2],
                         target.gripOrientation[3], target.renderModelPosition[0], target.renderModelPosition[1],
                         target.renderModelPosition[2], target.renderModelOrientation[0],
                         target.renderModelOrientation[1], target.renderModelOrientation[2],
                         target.renderModelOrientation[3]);
            }
        }
    }
    GetControllerModelRenderer().Draw(*this, _openXR, cameraTransform, renderedInput, scene);
}

void EngineGL33::ResetVRControllerModels()
{
    GetControllerModelRenderer().Reset();
}

void EngineGL33::UpdateXRInput()
{
    Poseidon::InputSubsystem& input = Poseidon::InputSubsystem::Instance();
    Poseidon::XRInputSource state{};
    static bool rightMenuWasDown = false;
    static bool rightMenuHoldTriggered = false;
    static std::chrono::steady_clock::time_point rightMenuDownAt{};
    const auto now = std::chrono::steady_clock::now();
    if (_openXR.SyncActions())
    {
        const auto& sampled = _openXR.GetInputState();
        state.active = sampled.active;
        const XrQuaternionf rightControllerOffset = RightControllerLocalRotationOffset();
        for (size_t hand = 0; hand < state.hands.size(); ++hand)
        {
            const auto& source = sampled.hands[hand];
            auto& target = state.hands[hand];
            target.active = source.active;
            target.gripPoseValid = source.gripPoseValid;
            target.aimPoseValid = source.aimPoseValid;
            target.buttons[static_cast<size_t>(Poseidon::XRButton::Select)] = source.select;
            target.buttons[static_cast<size_t>(Poseidon::XRButton::Menu)] = source.menu;
            target.buttons[static_cast<size_t>(Poseidon::XRButton::Primary)] = source.primary;
            target.buttons[static_cast<size_t>(Poseidon::XRButton::Secondary)] = source.secondary;
            target.buttons[static_cast<size_t>(Poseidon::XRButton::ThumbstickClick)] = source.thumbstickClick;
            target.axes[static_cast<size_t>(Poseidon::XRAxis::Trigger)] = source.trigger;
            target.axes[static_cast<size_t>(Poseidon::XRAxis::Squeeze)] = source.squeeze;
            const int deadzonePercent = hand == static_cast<size_t>(Poseidon::XRHand::Left)
                                            ? USER_CONFIG.vrLeftThumbstickDeadzonePercent
                                            : USER_CONFIG.vrRightThumbstickDeadzonePercent;
            const auto stick = ApplyThumbstickDeadzone(source.thumbstickX, -source.thumbstickY, deadzonePercent);
            target.axes[static_cast<size_t>(Poseidon::XRAxis::ThumbstickX)] = stick[0];
            target.axes[static_cast<size_t>(Poseidon::XRAxis::ThumbstickY)] = stick[1];

            const XrPosef* poses[] = {&source.gripPose, &source.aimPose};
            std::array<float, 3>* positions[] = {&target.gripPosition, &target.aimPosition};
            std::array<float, 4>* orientations[] = {&target.gripOrientation, &target.aimOrientation};
            const bool valid[] = {source.gripPoseValid, source.aimPoseValid};
            for (size_t poseIndex = 0; poseIndex < 2; ++poseIndex)
            {
                if (!valid[poseIndex])
                    continue;
                XrVector3f delta{poses[poseIndex]->position.x, poses[poseIndex]->position.y,
                                 poses[poseIndex]->position.z};
                XrQuaternionf rotation = poses[poseIndex]->orientation;
                if (_xrOriginPoseValid)
                {
                    delta.x -= _xrOriginPose.position.x;
                    delta.y -= _xrOriginPose.position.y;
                    delta.z -= _xrOriginPose.position.z;
                    const Vector3 relativePosition =
                        Rotate(Inverse(_xrOriginPose.orientation), Vector3(delta.x, delta.y, delta.z));
                    delta = {relativePosition.X(), relativePosition.Y(), relativePosition.Z()};
                    rotation = Multiply(Inverse(_xrOriginPose.orientation), rotation);
                }
                const Vector3 cwrPosition = ToCWR(Vector3(delta.x, delta.y, delta.z));
                (*positions[poseIndex]) = {cwrPosition.X(), cwrPosition.Y(), cwrPosition.Z()};
                // Quaternion vector components are axial; reflecting OpenXR's
                // Z-forward axis into CWR maps x/y signs while preserving z.
                XrQuaternionf cwrOrientation{-rotation.x, -rotation.y, rotation.z, rotation.w};
                if (hand == static_cast<size_t>(Poseidon::XRHand::Right))
                    cwrOrientation = Multiply(cwrOrientation, rightControllerOffset);
                (*orientations[poseIndex]) = {cwrOrientation.x, cwrOrientation.y,
                                              cwrOrientation.z, cwrOrientation.w};
            }
        }

        // Select the UI hand from recent controller activity. Grip is an
        // explicit override; otherwise button/axis use and hand movement let
        // either controller take over naturally. Keep the prior selection
        // when both hands are equally active.
        static size_t activeUiHand = static_cast<size_t>(Poseidon::XRHand::Right);
        static std::array<XrPosef, 2> previousUiAimPose{};
        static std::array<bool, 2> previousUiAimPoseValid{};
        static std::array<bool, 2> previousGripDown{};
        float activity[2]{};
        std::array<bool, 2> gripDown{};
        for (size_t hand = 0; hand < sampled.hands.size(); ++hand)
        {
            const auto& source = sampled.hands[hand];
            if (!source.active)
                continue;

            gripDown[hand] = source.squeeze > 0.55f;
            if (gripDown[hand])
                activity[hand] += 3.0f;
            if (source.trigger > 0.20f || source.select || source.menu || source.primary || source.secondary)
                activity[hand] += 2.0f;
            const float stickMagnitude = std::sqrt(source.thumbstickX * source.thumbstickX +
                                                   source.thumbstickY * source.thumbstickY);
            if (stickMagnitude > 0.25f)
                activity[hand] += 1.5f;

            if (source.aimPoseValid)
            {
                if (previousUiAimPoseValid[hand])
                {
                    const XrVector3f& oldPosition = previousUiAimPose[hand].position;
                    const XrVector3f& newPosition = source.aimPose.position;
                    const float dx = newPosition.x - oldPosition.x;
                    const float dy = newPosition.y - oldPosition.y;
                    const float dz = newPosition.z - oldPosition.z;
                    const float movement = std::sqrt(dx * dx + dy * dy + dz * dz);
                    const XrQuaternionf& oldOrientation = previousUiAimPose[hand].orientation;
                    const XrQuaternionf& newOrientation = source.aimPose.orientation;
                    const float dot = std::fabs(oldOrientation.x * newOrientation.x +
                                                oldOrientation.y * newOrientation.y +
                                                oldOrientation.z * newOrientation.z +
                                                oldOrientation.w * newOrientation.w);
                    const float rotationChange = 1.0f - std::clamp(dot, 0.0f, 1.0f);
                    activity[hand] += std::min(1.0f, movement * 4.0f) +
                                      std::min(1.0f, rotationChange * 8.0f);
                }
                previousUiAimPose[hand] = source.aimPose;
                previousUiAimPoseValid[hand] = true;
            }
            else
            {
                previousUiAimPoseValid[hand] = false;
            }
        }

        const bool leftGripDown = gripDown[static_cast<size_t>(Poseidon::XRHand::Left)];
        const bool rightGripDown = gripDown[static_cast<size_t>(Poseidon::XRHand::Right)];
        if (leftGripDown != rightGripDown)
        {
            activeUiHand = leftGripDown ? static_cast<size_t>(Poseidon::XRHand::Left)
                                        : static_cast<size_t>(Poseidon::XRHand::Right);
        }
        else if (leftGripDown && rightGripDown)
        {
            const bool leftJustPressed = leftGripDown &&
                !previousGripDown[static_cast<size_t>(Poseidon::XRHand::Left)];
            const bool rightJustPressed = rightGripDown &&
                !previousGripDown[static_cast<size_t>(Poseidon::XRHand::Right)];
            if (leftJustPressed != rightJustPressed)
                activeUiHand = leftJustPressed ? static_cast<size_t>(Poseidon::XRHand::Left)
                                               : static_cast<size_t>(Poseidon::XRHand::Right);
        }
        else if (activity[0] > activity[1] + 0.15f)
        {
            activeUiHand = static_cast<size_t>(Poseidon::XRHand::Left);
        }
        else if (activity[1] > activity[0] + 0.15f)
        {
            activeUiHand = static_cast<size_t>(Poseidon::XRHand::Right);
        }
        for (size_t hand = 0; hand < gripDown.size(); ++hand)
            previousGripDown[hand] = gripDown[hand];

        state.uiActiveHand = static_cast<Poseidon::XRHand>(activeUiHand);

        // Raycast the active controller's aim pose against the same 8 m,
        // head-locked plane used by screen-space UI. The legacy cursor's
        // normalized screen coordinates span [-1, 1], matching the plane's
        // full logical width and height.
        const auto& active = state.hands[activeUiHand];
        const auto& rawActive = sampled.hands[activeUiHand];
        if (state.active && active.active && active.aimPoseValid && _xrOriginPoseValid)
        {
            // UI and map pointing follows the controller's OpenXR aim pose.
            // The configurable right-hand correction is for the in-game hand
            // and weapon grip; applying it here rotates the interaction ray
            // away from the visible controller model.
            XrQuaternionf uiAimRotation = rawActive.aimPose.orientation;
            uiAimRotation = Multiply(Inverse(_xrOriginPose.orientation), uiAimRotation);
            const XrQuaternionf uiAimQ{-uiAimRotation.x, -uiAimRotation.y,
                                       uiAimRotation.z, uiAimRotation.w};
            const XrQuaternionf headDelta = Multiply(Inverse(_xrOriginPose.orientation), _xrEyes[0].pose.orientation);
            const XrQuaternionf headRelative = {-headDelta.x, -headDelta.y, headDelta.z, headDelta.w};
            const XrQuaternionf headInverse = Inverse(headRelative);
            const XrVector3f headStage{
                (_xrEyes[0].pose.position.x + _xrEyes[1].pose.position.x) * 0.5f - _xrOriginPose.position.x,
                (_xrEyes[0].pose.position.y + _xrEyes[1].pose.position.y) * 0.5f - _xrOriginPose.position.y,
                (_xrEyes[0].pose.position.z + _xrEyes[1].pose.position.z) * 0.5f - _xrOriginPose.position.z};
            const Vector3 headPos = ToCWR(Rotate(Inverse(_xrOriginPose.orientation),
                                                  Vector3(headStage.x, headStage.y, headStage.z)));
            const Vector3 aimPos(active.aimPosition[0], active.aimPosition[1], active.aimPosition[2]);
            const Vector3 localPos = Rotate(headInverse, aimPos - headPos);
            const Vector3 localDir = Rotate(headInverse, Rotate(uiAimQ, Vector3(0, 0, 1)));
            if (localDir.Z() > 0.05f)
            {
                const float distance = (HudPlaneDistance() - localPos.Z()) / localDir.Z();
                if (distance > 0.0f)
                {
                    const float planeX = localPos.X() + localDir.X() * distance;
                    const float planeY = localPos.Y() + localDir.Y() * distance;
                    const float horizontalTangent = std::max(0.001f,
                        (PositiveTangent(_xrEyes[0].fov.angleLeft) + PositiveTangent(_xrEyes[0].fov.angleRight) +
                         PositiveTangent(_xrEyes[1].fov.angleLeft) + PositiveTangent(_xrEyes[1].fov.angleRight)) * 0.5f);
                    const float verticalTangent = std::max(0.001f,
                        (PositiveTangent(_xrEyes[0].fov.angleUp) + PositiveTangent(_xrEyes[0].fov.angleDown) +
                         PositiveTangent(_xrEyes[1].fov.angleUp) + PositiveTangent(_xrEyes[1].fov.angleDown)) * 0.5f);
                    // The head-locked HUD retains the full-screen plane's
                    // physical size at kHudPlaneReferenceDistance. Its half
                    // extents are distance * (tan(left) + tan(right)) / 2;
                    // Convert the plane intersection to the full logical
                    // screen range. The mouse system applies the active UI
                    // safe-area clamp after this assignment.
                    const float planeHalfWidth = kHudPlaneReferenceDistance * horizontalTangent * 0.5f;
                    const float planeHalfHeight = kHudPlaneReferenceDistance * verticalTangent * 0.5f;
                    state.uiPointerX = std::clamp(planeX / planeHalfWidth, -1.0f, 1.0f);
                    state.uiPointerY = std::clamp(-planeY / planeHalfHeight, -1.0f, 1.0f);
                    state.uiPointerValid = true;
                    const Vector3 rayEndInHead = localPos + localDir * distance;
                    const Vector3 rayEnd = headPos + Rotate(headRelative, rayEndInHead);
                    state.uiAimRayStart = {aimPos.X(), aimPos.Y(), aimPos.Z()};
                    state.uiAimRayEnd = {rayEnd.X(), rayEnd.Y(), rayEnd.Z()};
                    state.uiAimRayValid = true;
                    static bool loggedPointer = false;
                    if (!loggedPointer)
                    {
                        LOG_INFO(Graphics, "OpenXR GL: right-hand UI ray active at ({:.3f}, {:.3f})",
                                 state.uiPointerX, state.uiPointerY);
                        loggedPointer = true;
                    }
                }
            }
        }

        // A short right-controller Menu tap is the same as Escape. Holding it
        // for 550 ms instead emits one person-view toggle and suppresses Escape.
        const size_t rightHandIndex = static_cast<size_t>(Poseidon::XRHand::Right);
        const bool rightMenuDown = state.active && state.hands[rightHandIndex].active &&
                                   state.hands[rightHandIndex].buttons[static_cast<size_t>(Poseidon::XRButton::Menu)];
        if (rightMenuDown && !rightMenuWasDown)
        {
            rightMenuDownAt = now;
            rightMenuHoldTriggered = false;
        }
        if (rightMenuDown && !rightMenuHoldTriggered &&
            now - rightMenuDownAt >= std::chrono::milliseconds(550))
        {
            state.rightMenuLongPressPressed = true;
            rightMenuHoldTriggered = true;
        }
        if (!rightMenuDown && rightMenuWasDown)
        {
            if (!rightMenuHoldTriggered)
                state.rightMenuEscapePressed = true;
            rightMenuHoldTriggered = false;
        }
        rightMenuWasDown = rightMenuDown;
    }
    else
    {
        rightMenuWasDown = false;
        rightMenuHoldTriggered = false;
    }
    input.SetXRInputSource(std::move(state));
}

void EngineGL33::SetXRHaptics(float left, float right, float durationSeconds)
{
    _openXR.ApplyHaptics(Poseidon::XRHand::Left, left, durationSeconds);
    _openXR.ApplyHaptics(Poseidon::XRHand::Right, right, durationSeconds);
}

bool EngineGL33::BeginStereoFrame(std::array<Poseidon::StereoEyeView, 2>& views)
{
    if (!_openXR.BeginFrame(_xrEyes))
        return false;
    if (!_openXR.ShouldRender())
    {
        _openXR.EndFrame();
        return false;
    }

    if (!_xrOriginPoseValid)
    {
        _xrOriginPose = _xrEyes[0].pose;
        _xrOriginPose.orientation = AverageOrientation(_xrEyes[0].pose.orientation,
                                                       _xrEyes[1].pose.orientation);
        // Anchor the game camera at the midpoint between the physical eye
        // views, then keep each eye's full ±IPD offset around that center.
        _xrOriginPose.position.x = (_xrEyes[0].pose.position.x + _xrEyes[1].pose.position.x) * 0.5f;
        _xrOriginPose.position.y = (_xrEyes[0].pose.position.y + _xrEyes[1].pose.position.y) * 0.5f;
        _xrOriginPose.position.z = (_xrEyes[0].pose.position.z + _xrEyes[1].pose.position.z) * 0.5f;
        _xrOriginPoseValid = true;
        LOG_INFO(Graphics,
                 "OpenXR GL: LOCAL tracking origin anchored at eye midpoint P=({:.4f},{:.4f},{:.4f}) Q=({:.5f},{:.5f},{:.5f},{:.5f}); no physical floor offset is applied",
                 _xrOriginPose.position.x, _xrOriginPose.position.y, _xrOriginPose.position.z,
                 _xrOriginPose.orientation.x, _xrOriginPose.orientation.y,
                 _xrOriginPose.orientation.z, _xrOriginPose.orientation.w);
    }

    const XrQuaternionf originInverse = Inverse(_xrOriginPose.orientation);
    const XrQuaternionf centerOrientation = AverageOrientation(_xrEyes[0].pose.orientation,
                                                                _xrEyes[1].pose.orientation);
    const XrQuaternionf hudHeadInverse = Inverse(centerOrientation);
    const XrVector3f hudHeadPosition{
        (_xrEyes[0].pose.position.x + _xrEyes[1].pose.position.x) * 0.5f,
        (_xrEyes[0].pose.position.y + _xrEyes[1].pose.position.y) * 0.5f,
        (_xrEyes[0].pose.position.z + _xrEyes[1].pose.position.z) * 0.5f};
    const float hudDistance = HudPlaneDistance();
    XrFovf monoscopicRenderFov{
        (_xrEyes[0].fov.angleLeft + _xrEyes[1].fov.angleLeft) * 0.5f,
        (_xrEyes[0].fov.angleRight + _xrEyes[1].fov.angleRight) * 0.5f,
        (_xrEyes[0].fov.angleUp + _xrEyes[1].fov.angleUp) * 0.5f,
        (_xrEyes[0].fov.angleDown + _xrEyes[1].fov.angleDown) * 0.5f};
    if (USER_CONFIG.vrMonoscopic)
    {
        // A monoscopic camera has no scene depth to reproject, so submit its
        // centered image as a finite world-space quad. OpenXR's compositor
        // then projects that one plane separately from each physical eye,
        // providing the correct binocular offset without inventing scene depth.
        // Build the quad from the union of both eye frusta at the HUD distance:
        // asymmetric FOVs and eye separation must not crop either eye's image.
        float minX = 0.0f;
        float maxX = 0.0f;
        float minY = 0.0f;
        float maxY = 0.0f;
        bool haveBounds = false;
        for (const auto& eye : _xrEyes)
        {
            const Vector3 eyeDelta(eye.pose.position.x - hudHeadPosition.x,
                                   eye.pose.position.y - hudHeadPosition.y,
                                   eye.pose.position.z - hudHeadPosition.z);
            const Vector3 eyeLocal = Rotate(hudHeadInverse, eyeDelta);
            const float eyeLeft = PositiveTangent(eye.fov.angleLeft);
            const float eyeRight = PositiveTangent(eye.fov.angleRight);
            const float eyeUp = PositiveTangent(eye.fov.angleUp);
            const float eyeDown = PositiveTangent(eye.fov.angleDown);
            const float eyeMinX = eyeLocal.X() - hudDistance * eyeLeft;
            const float eyeMaxX = eyeLocal.X() + hudDistance * eyeRight;
            const float eyeMinY = eyeLocal.Y() - hudDistance * eyeDown;
            const float eyeMaxY = eyeLocal.Y() + hudDistance * eyeUp;
            if (!haveBounds)
            {
                minX = eyeMinX;
                maxX = eyeMaxX;
                minY = eyeMinY;
                maxY = eyeMaxY;
                haveBounds = true;
            }
            else
            {
                minX = std::min(minX, eyeMinX);
                maxX = std::max(maxX, eyeMaxX);
                minY = std::min(minY, eyeMinY);
                maxY = std::max(maxY, eyeMaxY);
            }
        }

        // This 1% edge guard avoids a sampling seam at the union frustum edge.
        // It expands only the submitted plane, not either eye's world frustum.
        constexpr float kQuadEdgeGuard = 1.01f;
        const float quadCenterX = (minX + maxX) * 0.5f;
        const float quadCenterY = (minY + maxY) * 0.5f;
        const float halfWidth = (maxX - minX) * 0.5f * kQuadEdgeGuard;
        const float halfHeight = (maxY - minY) * 0.5f * kQuadEdgeGuard;
        minX = quadCenterX - halfWidth;
        maxX = quadCenterX + halfWidth;
        minY = quadCenterY - halfHeight;
        maxY = quadCenterY + halfHeight;
        monoscopicRenderFov.angleLeft = -std::atan(std::max(0.001f, -minX / hudDistance));
        monoscopicRenderFov.angleRight = std::atan(std::max(0.001f, maxX / hudDistance));
        monoscopicRenderFov.angleDown = -std::atan(std::max(0.001f, -minY / hudDistance));
        monoscopicRenderFov.angleUp = std::atan(std::max(0.001f, maxY / hudDistance));
        const float quadWidth = std::max(0.1f, maxX - minX);
        const float quadHeight = std::max(0.1f, maxY - minY);
        const Vector3 quadOffset = Rotate(centerOrientation, Vector3(quadCenterX, quadCenterY, -hudDistance));
        XrPosef monoQuadPose{};
        monoQuadPose.orientation = centerOrientation;
        monoQuadPose.position = {hudHeadPosition.x + quadOffset.X(),
                                 hudHeadPosition.y + quadOffset.Y(),
                                 hudHeadPosition.z + quadOffset.Z()};
        _openXR.SetMonoscopicQuadLayer(monoQuadPose, quadWidth, quadHeight);
        static bool loggedMonoQuad = false;
        if (!loggedMonoQuad)
        {
            LOG_INFO(Graphics,
                     "OpenXR GL: monoscopic image submitted as a finite quad at {:.2f} m, size=({:.2f},{:.2f}) m, eye-plane bounds X=({:.3f},{:.3f}) Y=({:.3f},{:.3f})",
                     hudDistance, quadWidth, quadHeight, minX, maxX, minY, maxY);
            loggedMonoQuad = true;
        }
    }
    else
    {
        _openXR.ClearMonoscopicQuadLayer();
    }
    for (size_t eye = 0; eye < views.size(); ++eye)
    {
        const auto& xr = _xrEyes[eye];
        XrPosef renderPose = xr.pose;
        XrFovf renderFov = xr.fov;
        if (USER_CONFIG.vrMonoscopic)
        {
            renderPose.orientation = centerOrientation;
            renderPose.position = hudHeadPosition;
            renderFov = monoscopicRenderFov;
        }
        // Express the tracked orientation delta in the activation camera's
        // local basis so the game camera can compose it as base * relative.
        const XrQuaternionf deltaRotation = Multiply(originInverse, renderPose.orientation);
        Matrix4 relative = OrientationFromOpenXR(deltaRotation);
        const Vector3 stageDelta(renderPose.position.x - _xrOriginPose.position.x,
                                 renderPose.position.y - _xrOriginPose.position.y,
                                 renderPose.position.z - _xrOriginPose.position.z);
        const Vector3 cameraLocalDelta = ToCWR(Rotate(originInverse, stageDelta));
        relative.SetPosition(cameraLocalDelta);

        auto& view = views[eye];
        view.pose = relative;
        view.left = PositiveTangent(renderFov.angleLeft);
        view.right = PositiveTangent(renderFov.angleRight);
        view.up = PositiveTangent(renderFov.angleUp);
        view.down = PositiveTangent(renderFov.angleDown);
        view.width = static_cast<int>(xr.width);
        view.height = static_cast<int>(xr.height);

        static bool loggedStereoProjection = false;
        if (!loggedStereoProjection && eye == views.size() - 1)
        {
            LOG_INFO(Graphics,
                     "OpenXR GL: stereo projection L eye tangents=({:.4f},{:.4f},{:.4f},{:.4f}) R eye tangents=({:.4f},{:.4f},{:.4f},{:.4f}) eyeSize={}x{}",
                     PositiveTangent(_xrEyes[0].fov.angleLeft), PositiveTangent(_xrEyes[0].fov.angleRight),
                     PositiveTangent(_xrEyes[0].fov.angleUp), PositiveTangent(_xrEyes[0].fov.angleDown),
                     PositiveTangent(_xrEyes[1].fov.angleLeft), PositiveTangent(_xrEyes[1].fov.angleRight),
                     PositiveTangent(_xrEyes[1].fov.angleUp), PositiveTangent(_xrEyes[1].fov.angleDown),
                     view.width, view.height);
            loggedStereoProjection = true;
        }

        // Render the screen-sized legacy HUD on a head-locked plane 8 m ahead.
        // Preserve the physical screen size from the previous 2 m placement,
        // so the menu occupies one quarter of its old angular width and height.
        const Vector3 eyeDelta(renderPose.position.x - hudHeadPosition.x,
                               renderPose.position.y - hudHeadPosition.y,
                               renderPose.position.z - hudHeadPosition.z);
        const Vector3 eyeLocal = ToCWR(Rotate(hudHeadInverse, eyeDelta));
        const XrFovf& hudFov = USER_CONFIG.vrMonoscopic ? renderFov : xr.fov;
        const float left = PositiveTangent(hudFov.angleLeft);
        const float right = PositiveTangent(hudFov.angleRight);
        const float up = PositiveTangent(hudFov.angleUp);
        const float down = PositiveTangent(hudFov.angleDown);
        const float horizontalSum = std::max(0.001f, left + right);
        const float verticalSum = std::max(0.001f, up + down);
        const float leftHorizontalSum =
            PositiveTangent(_xrEyes[0].fov.angleLeft) + PositiveTangent(_xrEyes[0].fov.angleRight);
        const float rightHorizontalSum =
            PositiveTangent(_xrEyes[1].fov.angleLeft) + PositiveTangent(_xrEyes[1].fov.angleRight);
        const float leftVerticalSum =
            PositiveTangent(_xrEyes[0].fov.angleUp) + PositiveTangent(_xrEyes[0].fov.angleDown);
        const float rightVerticalSum =
            PositiveTangent(_xrEyes[1].fov.angleUp) + PositiveTangent(_xrEyes[1].fov.angleDown);
        const float centeredHorizontalSum = USER_CONFIG.vrMonoscopic
                                                ? horizontalSum
                                                : std::max(0.001f, (leftHorizontalSum + rightHorizontalSum) * 0.5f);
        const float centeredVerticalSum = USER_CONFIG.vrMonoscopic
                                              ? verticalSum
                                              : std::max(0.001f, (leftVerticalSum + rightVerticalSum) * 0.5f);
        const float planeScale = kHudPlaneReferenceDistance / hudDistance;
        _xrHudProjectionScale[eye][0] = planeScale * centeredHorizontalSum / horizontalSum;
        _xrHudProjectionScale[eye][1] = planeScale * centeredVerticalSum / verticalSum;
        _xrHudProjectionOffset[eye][0] = (left - right) / horizontalSum -
                                         eyeLocal.X() * 2.0f / (hudDistance * horizontalSum);
        _xrHudProjectionOffset[eye][1] = (down - up) / verticalSum -
                                         eyeLocal.Y() * 2.0f / (hudDistance * verticalSum);
    }
    static bool loggedHudPlane = false;
    if (!loggedHudPlane)
    {
        LOG_INFO(Graphics, "OpenXR GL: HUD plane distance={:.1f} m (clamped range {:.1f}-{:.1f}), reference={:.1f} m, scale left=({:.4f},{:.4f}) right=({:.4f},{:.4f}), offsets left=({:.4f},{:.4f}) right=({:.4f},{:.4f}), mono={}",
                 hudDistance, kHudPlaneMinDistance, kHudPlaneMaxDistance, kHudPlaneReferenceDistance,
                 _xrHudProjectionScale[0][0], _xrHudProjectionScale[0][1],
                 _xrHudProjectionScale[1][0], _xrHudProjectionScale[1][1],
                 _xrHudProjectionOffset[0][0], _xrHudProjectionOffset[0][1],
                 _xrHudProjectionOffset[1][0], _xrHudProjectionOffset[1][1], USER_CONFIG.vrMonoscopic);
        loggedHudPlane = true;
    }
    return true;
}

bool EngineGL33::BeginStereoEye(size_t eye)
{
    if (eye >= _xrEyes.size())
        return false;

    // Each eye gets its own camera transform and off-center projection. The
    // previous eye may have finished while the GL backend still considered a
    // 3D pass active; in that state BeginPass() only changes the pass label
    // and deliberately keeps the existing frame constants. Force the next
    // world draw to bootstrap a fresh frame from the camera that World sets
    // for this eye. This is especially important for the shader terrain pass,
    // which can be the first 3D draw after per-eye setup.
    BeginScreenPass();
    InvalidatePipelineCache();
    _worldViewportActive = false;

    // Resize and bind the engine's offscreen target before OpenXR snapshots
    // the current GL framebuffer in BeginEye(). Otherwise that snapshot can
    // retain the desktop-sized FBO name that ApplyPendingRenderScale deletes.
    _xrEyeFramebuffer = _xrEyes[eye].framebuffer;
    _xrCurrentStereoEye = static_cast<int>(eye);
    _xrHeadLockedOverlay = false;
    _xrEyeWidth = static_cast<int>(_xrEyes[eye].width);
    _xrEyeHeight = static_cast<int>(_xrEyes[eye].height);
    _xrPreviousWidth = _w;
    _xrPreviousHeight = _h;
    _w = _xrEyeWidth;
    _h = _xrEyeHeight;
    ApplyPendingRenderScale();
    UploadVSScreenConstants();
    BindFrameRenderTarget();
    if (!_openXR.BeginEye(eye))
    {
        _xrEyeFramebuffer = 0;
        _xrCurrentStereoEye = -1;
        _xrEyeWidth = _xrEyeHeight = 0;
        _xrHeadLockedOverlay = false;
        _w = _xrPreviousWidth;
        _h = _xrPreviousHeight;
        ApplyPendingRenderScale();
        UploadVSScreenConstants();
        BindFrameRenderTarget();
        return false;
    }

    if (USER_CONFIG.vrMonoscopic && eye == 1)
    {
        // Mono mode is one centered render presented to both eyes. Copy the
        // completed left image while both OpenXR swapchain images are still
        // acquired, avoiding a second world/UI pass with divergent state.
        GLint previousReadFramebuffer = 0;
        GLint previousDrawFramebuffer = 0;
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previousReadFramebuffer);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previousDrawFramebuffer);
        const GLboolean scissorWasEnabled = glIsEnabled(GL_SCISSOR_TEST);
        glDisable(GL_SCISSOR_TEST);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, _xrEyes[0].framebuffer);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, _xrEyes[1].framebuffer);
        glBlitFramebuffer(0, 0, static_cast<GLint>(_xrEyes[0].width), static_cast<GLint>(_xrEyes[0].height),
                          0, 0, static_cast<GLint>(_xrEyes[1].width), static_cast<GLint>(_xrEyes[1].height),
                          GL_COLOR_BUFFER_BIT, GL_LINEAR);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(previousReadFramebuffer));
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(previousDrawFramebuffer));
        if (scissorWasEnabled)
            glEnable(GL_SCISSOR_TEST);
    }
    return true;
}

void EngineGL33::EndStereoEye(size_t eye)
{
    if (eye >= _xrEyes.size() || !_openXR.IsFrameOpen())
        return;

    // Complete gamma/debug overlays while this eye's image is still acquired.
    BackToFront();
    if (_xrEyeCapturePending)
    {
        std::error_code directoryError;
        std::filesystem::create_directories("logs", directoryError);
        char path[128]{};
        std::snprintf(path, sizeof(path), "logs/vr-eye-pair-%04u-%s.png", _xrEyeCaptureSerial,
                      eye == 0 ? "left" : "right");
        const bool captured = !directoryError && CaptureEyeImage(_xrEyes[eye], path);
        if (captured)
        {
            _xrEyeCaptureMask |= static_cast<uint8_t>(1u << eye);
            LOG_INFO(Graphics, "OpenXR GL: saved {} eye screenshot {} ({}x{})", eye == 0 ? "left" : "right",
                     path, _xrEyes[eye].width, _xrEyes[eye].height);
        }
        else
        {
            LOG_WARN(Graphics, "OpenXR GL: failed to save {} eye screenshot {}", eye == 0 ? "left" : "right", path);
        }
        if (_xrEyeCaptureMask == 0x3)
        {
            _xrEyeCapturePending = false;
            LOG_INFO(Graphics, "OpenXR GL: paired eye screenshot capture {} complete", _xrEyeCaptureSerial);
        }
    }
    // Keep a configurable desktop mirror while VR is active. This copy is a
    // convenience preview only; the OpenXR projection layer uses its own eye
    // poses, FOVs, and full-resolution swapchains.
    const size_t mirrorEye = USER_CONFIG.vrMirrorEye == 0 ? 0u : 1u;
    if (USER_CONFIG.vrMirrorEnabled && eye == mirrorEye && _sdlWindow &&
        _xrEyes[mirrorEye].framebuffer != 0)
    {
        int mirrorWidth = _xrPreviousWidth;
        int mirrorHeight = _xrPreviousHeight;
        SDL_GetWindowSizeInPixels(_sdlWindow, &mirrorWidth, &mirrorHeight);
        const int eyeWidth = static_cast<int>(_xrEyes[mirrorEye].width);
        const int eyeHeight = static_cast<int>(_xrEyes[mirrorEye].height);
        if (mirrorWidth > 0 && mirrorHeight > 0 && eyeWidth > 0 && eyeHeight > 0)
        {
            // A single-eye swapchain can be square while the desktop window is
            // widescreen. Fit the image into the monitor instead of stretching
            // the world horizontally; black bars keep the mirror's pixel aspect.
            const float scale = std::min(static_cast<float>(mirrorWidth) / eyeWidth,
                                         static_cast<float>(mirrorHeight) / eyeHeight);
            const int outputWidth = std::max(1, static_cast<int>(eyeWidth * scale + 0.5f));
            const int outputHeight = std::max(1, static_cast<int>(eyeHeight * scale + 0.5f));
            const int outputX = (mirrorWidth - outputWidth) / 2;
            const int outputY = (mirrorHeight - outputHeight) / 2;

            glBindFramebuffer(GL_READ_FRAMEBUFFER, _xrEyes[mirrorEye].framebuffer);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
            const GLboolean scissorWasEnabled = glIsEnabled(GL_SCISSOR_TEST);
            glDisable(GL_SCISSOR_TEST);
            Poseidon::render::pipeline::SetClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            Poseidon::render::clear::WithMask(GL_COLOR_BUFFER_BIT);
            glBlitFramebuffer(0, 0, eyeWidth, eyeHeight, outputX, outputY,
                              outputX + outputWidth, outputY + outputHeight,
                              GL_COLOR_BUFFER_BIT, GL_LINEAR);
            if (scissorWasEnabled)
                glEnable(GL_SCISSOR_TEST);
            SDL_GL_SwapWindow(_sdlWindow);
            _xrDesktopMirrorBlackened = false;
        }
    }
    else if (!USER_CONFIG.vrMirrorEnabled && !_xrDesktopMirrorBlackened && _sdlWindow)
    {
        // The stereo frame suppresses the normal desktop BackToFront swap.
        // When mirroring is switched off, clear the last mirrored image once
        // so the desktop does not keep showing a stale eye frame.
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        const GLboolean scissorWasEnabled = glIsEnabled(GL_SCISSOR_TEST);
        glDisable(GL_SCISSOR_TEST);
        Poseidon::render::pipeline::SetClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        Poseidon::render::clear::WithMask(GL_COLOR_BUFFER_BIT);
        if (scissorWasEnabled)
            glEnable(GL_SCISSOR_TEST);
        SDL_GL_SwapWindow(_sdlWindow);
        _xrDesktopMirrorBlackened = true;
        LOG_INFO(Graphics, "OpenXR desktop eye mirror disabled; cleared the desktop window");
    }
    // Keep eye 0 acquired until eye 1 has copied its finished mono image.
    // EndStereoFrame releases it once both views are ready.
    _openXR.EndEye(eye, !(USER_CONFIG.vrMonoscopic && eye == 0));
    _xrEyeFramebuffer = 0;
    _xrCurrentStereoEye = -1;
    _xrHeadLockedOverlay = false;
    _w = _xrPreviousWidth;
    _h = _xrPreviousHeight;
    UploadVSScreenConstants();
    _xrEyeWidth = _xrEyeHeight = 0;
    _xrStereoFramePresented = true;
}

void EngineGL33::SetXRHeadLockedOverlay(bool enabled)
{
    const bool active = enabled && _xrCurrentStereoEye >= 0;
    if (_xrHeadLockedOverlay == active)
        return;

    // Screen-space geometry is queued. Commit it with the projection that
    // was active when it was queued before changing the shared screen UBO;
    // otherwise optics/HUD draws inherit whichever projection is active at
    // the end of the frame.
    FlushAndFreeAllQueues(_queueNo, true);
    _xrHeadLockedOverlay = active;
    _xrOverlayOffsetX = 0.0f;
    _xrOverlayOffsetY = 0.0f;
    _xrOverlayScale = 1.0f;
    UploadVSScreenConstants();
}

void EngineGL33::SetXRHeadLockedOverlayTransform(float offsetX, float offsetY, float scale)
{
    if (!_xrHeadLockedOverlay || _xrCurrentStereoEye < 0)
        return;
    offsetX = std::isfinite(offsetX) ? std::clamp(offsetX, -0.95f, 0.95f) : 0.0f;
    offsetY = std::isfinite(offsetY) ? std::clamp(offsetY, -0.95f, 0.95f) : 0.0f;
    scale = std::isfinite(scale) ? std::clamp(scale, 0.12f, 1.0f) : 1.0f;
    if (std::fabs(offsetX - _xrOverlayOffsetX) < 0.0001f &&
        std::fabs(offsetY - _xrOverlayOffsetY) < 0.0001f &&
        std::fabs(scale - _xrOverlayScale) < 0.0001f)
        return;
    FlushAndFreeAllQueues(_queueNo, true);
    _xrOverlayOffsetX = offsetX;
    _xrOverlayOffsetY = offsetY;
    _xrOverlayScale = scale;
    UploadVSScreenConstants();
}

void EngineGL33::EndStereoFrame()
{
    if (_openXR.IsFrameOpen())
        _openXR.EndFrame();

    // The eye pass uses an eye-sized AA target. Restore the desktop-sized
    // target after both eyes have been submitted so returning to flat mode
    // never stretches that eye target across the monitor.
    if (!_xrEyeFramebuffer)
    {
        ApplyPendingRenderScale();
        BindFrameRenderTarget();
    }
}
