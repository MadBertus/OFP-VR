#include <PoseidonGL33/EngineGL33.hpp>
#include <PoseidonGL33/VR/OpenXRAdapterMath.hpp>
#include <PoseidonGL33/VR/OpenXRAdapterSettings.hpp>

#include <Poseidon/Core/Config/UserConfig.hpp>
#include <Poseidon/Foundation/Framework/Log.hpp>
#include <Poseidon/Input/InputSubsystem.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <utility>

// Maps sampled OpenXR actions, poses, and pointer activity into engine input.
using OpenXRAdapterMath::Inverse;
using OpenXRAdapterMath::Multiply;
using OpenXRAdapterMath::PositiveTangent;
using OpenXRAdapterMath::Rotate;
using OpenXRAdapterMath::ToCWR;
using OpenXRAdapterSettings::HudPlaneDistance;
using OpenXRAdapterSettings::kHudPlaneReferenceDistance;

namespace
{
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
    // Preserve the established in-game hand calibration as the neutral pose;
    // user sliders add a local adjustment around that working baseline.
    const XrQuaternionf basePitch = LocalAxisRotation(144.0f, 1.0f, 0.0f, 0.0f);
    const XrQuaternionf baseYaw = LocalAxisRotation(54.0f, 0.0f, 1.0f, 0.0f);
    const XrQuaternionf baseRoll = LocalAxisRotation(-36.0f, 0.0f, 0.0f, 1.0f);
    const XrQuaternionf baseCalibration = Multiply(Multiply(basePitch, baseYaw), baseRoll);

    // Right multiplication composes the adjustment in the tracked controller's
    // local basis: roll, then yaw, then pitch on vectors.
    const XrQuaternionf pitch = LocalAxisRotation(USER_CONFIG.vrRightControllerPitchDegrees, 1.0f, 0.0f, 0.0f);
    const XrQuaternionf yaw = LocalAxisRotation(USER_CONFIG.vrRightControllerYawDegrees, 0.0f, 1.0f, 0.0f);
    const XrQuaternionf roll = LocalAxisRotation(USER_CONFIG.vrRightControllerRollDegrees, 0.0f, 0.0f, 1.0f);
    const XrQuaternionf userOffset = Multiply(Multiply(pitch, yaw), roll);
    return Multiply(baseCalibration, userOffset);
}

std::array<float, 2> ApplyThumbstickDeadzone(float x, float y, int deadzonePercent)
{
    if (!std::isfinite(x))
        x = 0.0f;
    if (!std::isfinite(y))
        y = 0.0f;
    x = std::clamp(x, -1.0f, 1.0f);
    y = std::clamp(y, -1.0f, 1.0f);

    const float magnitude = std::sqrt(x * x + y * y);
    const float deadzone = std::clamp(deadzonePercent, 0, 99) * 0.01f;
    if (magnitude <= deadzone || magnitude <= 0.000001f)
        return {0.0f, 0.0f};

    // Rescale outside the radial deadzone so diagonals keep their direction.
    const float clampedMagnitude = std::min(magnitude, 1.0f);
    const float scaledMagnitude = (clampedMagnitude - deadzone) / (1.0f - deadzone);
    const float scale = scaledMagnitude / magnitude;
    return {x * scale, y * scale};
}
} // namespace
void EngineGL33::UpdateXRInput()
{
    Poseidon::InputSubsystem& input = Poseidon::InputSubsystem::Instance();
    Poseidon::XRInputSource state{};
    static std::array<bool, 2> menuWasDown{};
    static std::array<bool, 2> menuHoldTriggered{};
    static std::array<std::chrono::steady_clock::time_point, 2> menuDownAt{};
    static bool leftCaptureTriggerWasDown = false;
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
            // Left Select is dedicated to paired eye capture in VR; keep it
            // out of the game's UI click path. The right trigger keeps normal
            // pointer/select behavior.
            target.buttons[static_cast<size_t>(Poseidon::XRButton::Select)] =
                hand == static_cast<size_t>(Poseidon::XRHand::Left) ? false : source.select;
            target.buttons[static_cast<size_t>(Poseidon::XRButton::Menu)] = source.menu;
            target.buttons[static_cast<size_t>(Poseidon::XRButton::Primary)] = source.primary;
            target.buttons[static_cast<size_t>(Poseidon::XRButton::Secondary)] = source.secondary;
            target.buttons[static_cast<size_t>(Poseidon::XRButton::ThumbstickClick)] = source.thumbstickClick;
            target.buttons[static_cast<size_t>(Poseidon::XRButton::GripClick)] = source.gripClick;
            target.buttons[static_cast<size_t>(Poseidon::XRButton::DpadRight)] = source.dpadRight;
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
                if (poseIndex == 0)
                    // Keep the unadjusted controller pose for menu models.
                    target.controllerGripOrientation = {cwrOrientation.x, cwrOrientation.y, cwrOrientation.z,
                                                        cwrOrientation.w};
                if (poseIndex == 0 && hand == static_cast<size_t>(Poseidon::XRHand::Right))
                    cwrOrientation = Multiply(cwrOrientation, rightControllerOffset);
                (*orientations[poseIndex]) = {cwrOrientation.x, cwrOrientation.y, cwrOrientation.z, cwrOrientation.w};
            }
        }

        const auto& leftTriggerSource = sampled.hands[static_cast<size_t>(Poseidon::XRHand::Left)];
        const bool leftCaptureTriggerDown =
            sampled.active && leftTriggerSource.active &&
            (leftTriggerSource.select || leftTriggerSource.trigger >= (leftCaptureTriggerWasDown ? 0.35f : 0.70f));
        if (leftCaptureTriggerDown && !leftCaptureTriggerWasDown)
            QueueStereoEyeScreenshotCapture();
        leftCaptureTriggerWasDown = leftCaptureTriggerDown;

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
            if (source.trigger > 0.20f || source.select || source.menu || source.primary || source.secondary ||
                source.thumbstickClick)
                activity[hand] += 2.0f;
            const float stickMagnitude =
                std::sqrt(source.thumbstickX * source.thumbstickX + source.thumbstickY * source.thumbstickY);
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
                    const float dot =
                        std::fabs(oldOrientation.x * newOrientation.x + oldOrientation.y * newOrientation.y +
                                  oldOrientation.z * newOrientation.z + oldOrientation.w * newOrientation.w);
                    const float rotationChange = 1.0f - std::clamp(dot, 0.0f, 1.0f);
                    activity[hand] += std::min(1.0f, movement * 4.0f) + std::min(1.0f, rotationChange * 8.0f);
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
            const bool leftJustPressed = leftGripDown && !previousGripDown[static_cast<size_t>(Poseidon::XRHand::Left)];
            const bool rightJustPressed =
                rightGripDown && !previousGripDown[static_cast<size_t>(Poseidon::XRHand::Right)];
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

        // Raycast the active controller's aim pose against the configurable,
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
            const XrQuaternionf uiAimQ{-uiAimRotation.x, -uiAimRotation.y, uiAimRotation.z, uiAimRotation.w};
            const XrQuaternionf headDelta = Multiply(Inverse(_xrOriginPose.orientation), _xrEyes[0].pose.orientation);
            const XrQuaternionf headRelative = {-headDelta.x, -headDelta.y, headDelta.z, headDelta.w};
            const XrQuaternionf headInverse = Inverse(headRelative);
            const XrVector3f headStage{
                (_xrEyes[0].pose.position.x + _xrEyes[1].pose.position.x) * 0.5f - _xrOriginPose.position.x,
                (_xrEyes[0].pose.position.y + _xrEyes[1].pose.position.y) * 0.5f - _xrOriginPose.position.y,
                (_xrEyes[0].pose.position.z + _xrEyes[1].pose.position.z) * 0.5f - _xrOriginPose.position.z};
            const Vector3 headPos =
                ToCWR(Rotate(Inverse(_xrOriginPose.orientation), Vector3(headStage.x, headStage.y, headStage.z)));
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
                    const float horizontalTangent = std::max(
                        0.001f,
                        (PositiveTangent(_xrEyes[0].fov.angleLeft) + PositiveTangent(_xrEyes[0].fov.angleRight) +
                         PositiveTangent(_xrEyes[1].fov.angleLeft) + PositiveTangent(_xrEyes[1].fov.angleRight)) *
                            0.5f);
                    const float verticalTangent = std::max(
                        0.001f, (PositiveTangent(_xrEyes[0].fov.angleUp) + PositiveTangent(_xrEyes[0].fov.angleDown) +
                                 PositiveTangent(_xrEyes[1].fov.angleUp) + PositiveTangent(_xrEyes[1].fov.angleDown)) *
                                    0.5f);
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
                    // The UI pointer is clamped to the finite screen plane.
                    // Use that same clamped point for the visible beam end;
                    // otherwise a controller aimed past a screen edge draws
                    // beyond the cursor, making the ray appear misprojected.
                    const Vector3 rayEndInHead(state.uiPointerX * planeHalfWidth, -state.uiPointerY * planeHalfHeight,
                                               HudPlaneDistance());
                    const Vector3 rayEnd = headPos + Rotate(headRelative, rayEndInHead);
                    const Vector3 planeCenter = headPos + Rotate(headRelative, Vector3(0.0f, 0.0f, HudPlaneDistance()));
                    const Vector3 planeRight = Rotate(headRelative, Vector3(1.0f, 0.0f, 0.0f));
                    const Vector3 planeDown = Rotate(headRelative, Vector3(0.0f, -1.0f, 0.0f));
                    // Store the aim-pose origin; the input stage later updates
                    // the endpoint to the final, clamped menu-cursor position.
                    state.uiAimRayStart = {aimPos.X(), aimPos.Y(), aimPos.Z()};
                    state.uiAimRayEnd = {rayEnd.X(), rayEnd.Y(), rayEnd.Z()};
                    state.uiAimPlaneCenter = {planeCenter.X(), planeCenter.Y(), planeCenter.Z()};
                    state.uiAimPlaneRight = {planeRight.X(), planeRight.Y(), planeRight.Z()};
                    state.uiAimPlaneDown = {planeDown.X(), planeDown.Y(), planeDown.Z()};
                    state.uiAimPlaneHalfWidth = planeHalfWidth;
                    state.uiAimPlaneHalfHeight = planeHalfHeight;
                    state.uiAimRayValid = true;
                    static bool loggedPointer = false;
                    if (!loggedPointer)
                    {
                        LOG_INFO(Graphics, "OpenXR GL: active-hand UI ray at ({:.3f}, {:.3f})", state.uiPointerX,
                                 state.uiPointerY);
                        loggedPointer = true;
                    }
                }
            }
        }

        // A short menu-button tap is Escape. Holding for 550 ms toggles the
        // player view instead. Quest Touch exposes this button on the left;
        // Steam Frame exposes the corresponding menu button on the right.
        for (size_t hand = 0; hand < state.hands.size(); ++hand)
        {
            const bool menuDown = state.active && state.hands[hand].active &&
                                  state.hands[hand].buttons[static_cast<size_t>(Poseidon::XRButton::Menu)];
            if (menuDown && !menuWasDown[hand])
            {
                menuDownAt[hand] = now;
                menuHoldTriggered[hand] = false;
            }
            if (menuDown && !menuHoldTriggered[hand] && now - menuDownAt[hand] >= std::chrono::milliseconds(550))
            {
                if (hand == static_cast<size_t>(Poseidon::XRHand::Left))
                    state.leftMenuLongPressPressed = true;
                else
                    state.rightMenuLongPressPressed = true;
                menuHoldTriggered[hand] = true;
            }
            if (!menuDown && menuWasDown[hand])
            {
                if (!menuHoldTriggered[hand])
                {
                    if (hand == static_cast<size_t>(Poseidon::XRHand::Left))
                        state.leftMenuEscapePressed = true;
                    else
                        state.rightMenuEscapePressed = true;
                }
                menuHoldTriggered[hand] = false;
            }
            menuWasDown[hand] = menuDown;
        }
    }
    else
    {
        menuWasDown = {};
        menuHoldTriggered = {};
        leftCaptureTriggerWasDown = false;
    }
    input.SetXRInputSource(std::move(state));
}

void EngineGL33::SetXRHaptics(float left, float right, float durationSeconds)
{
    _openXR.ApplyHaptics(Poseidon::XRHand::Left, left, durationSeconds);
    _openXR.ApplyHaptics(Poseidon::XRHand::Right, right, durationSeconds);
}
