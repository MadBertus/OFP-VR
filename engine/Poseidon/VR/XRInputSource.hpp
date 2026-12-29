#pragma once

#include <array>

namespace Poseidon
{

enum class XRHand : unsigned char
{
    Left = 0,
    Right = 1,
};

enum class XRButton : unsigned char
{
    Select = 0,
    Menu,
    Primary,
    Secondary,
    ThumbstickClick,
    GripClick,
    DpadRight,
    Count,
};

enum class XRAxis : unsigned char
{
    Trigger = 0,
    Squeeze,
    ThumbstickX,
    ThumbstickY,
    Count,
};

struct XRHandInput
{
    bool active = false;
    bool gripPoseValid = false;
    bool aimPoseValid = false;
    std::array<bool, static_cast<unsigned>(XRButton::Count)> buttons{};
    std::array<float, static_cast<unsigned>(XRAxis::Count)> axes{};
    // OpenXR pose in the CWR application basis, relative to the runtime's
    // LOCAL reference space. Quaternion order is x, y, z, w.
    std::array<float, 3> gripPosition{};
    // Raw tracked grip orientation. Runtime model-origin offsets are rebased
    // onto the calibrated gripOrientation below before drawing controller
    // models, so the model and animated hand share a pose.
    std::array<float, 4> controllerGripOrientation{0.0f, 0.0f, 0.0f, 1.0f};
    std::array<float, 4> gripOrientation{0.0f, 0.0f, 0.0f, 1.0f};
    std::array<float, 3> aimPosition{};
    std::array<float, 4> aimOrientation{0.0f, 0.0f, 0.0f, 1.0f};
    // Optional OpenXR render-model-space pose. This is the glTF asset origin,
    // which can differ from the controller grip/aim action spaces.
    bool renderModelPoseValid = false;
    std::array<float, 3> renderModelPosition{};
    std::array<float, 4> renderModelOrientation{0.0f, 0.0f, 0.0f, 1.0f};
    std::array<bool, static_cast<unsigned>(XRButton::Count)> pressed{};
};

struct XRInputSource
{
    bool active = false;
    std::array<XRHandInput, 2> hands{};
    XRHand uiActiveHand = XRHand::Right;
    bool uiPointerValid = false;
    float uiPointerX = 0.0f; // normalized screen coordinates: [-1, 1]
    float uiPointerY = 0.0f; // normalized screen coordinates: [-1, 1]
    bool uiAimRayValid = false;
    std::array<float, 3> uiAimRayStart{}; // CWR coordinates relative to the XR origin
    std::array<float, 3> uiAimRayEnd{};   // CWR coordinates relative to the XR origin
    // Head-locked UI plane basis used to reconstruct the endpoint from the
    // final legacy cursor coordinates after its safe-area clamp is applied.
    std::array<float, 3> uiAimPlaneCenter{};
    std::array<float, 3> uiAimPlaneRight{};
    std::array<float, 3> uiAimPlaneDown{};
    float uiAimPlaneHalfWidth = 0.0f;
    float uiAimPlaneHalfHeight = 0.0f;
    bool rightMenuEscapePressed = false;   // tap-release pulse from the right controller Menu button
    bool rightMenuLongPressPressed = false; // one-shot view toggle after a held right Menu button
    bool leftMenuEscapePressed = false;    // Quest Touch left Menu button: tap-release Escape pulse
    bool leftMenuLongPressPressed = false; // Quest Touch left Menu button: held view-toggle pulse
};

} // namespace Poseidon
