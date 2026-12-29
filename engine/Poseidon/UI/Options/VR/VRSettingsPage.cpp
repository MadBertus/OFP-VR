#include <Poseidon/UI/Options/VR/VRSettingsPage.hpp>

#include <Poseidon/Core/Config/UserConfig.hpp>
#include <Poseidon/Core/Global.hpp>
#include <Poseidon/Core/resincl.hpp>
#include <Poseidon/UI/Locale/Stringtable/Stringtable.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace Poseidon
{
namespace
{
constexpr const char* kVrOffOn[] = {"Off", "On"};
constexpr const char* kVrSmoothSnap[] = {"Smooth", "Snap turn"};
constexpr const char* kVrSmoothTeleport[] = {"Smooth", "Teleport"};
constexpr const char* kVrStereoMono[] = {"Stereo", "Mono"};
constexpr const char* kVrLeftRight[] = {"Left", "Right"};
constexpr const char* kVrOpticsAim[] = {"Right hand", "Head"};

int DegreeToSlider(float degrees, float minimum, float maximum)
{
    if (!std::isfinite(degrees) || maximum <= minimum)
        return 50;
    const float normalized = (std::clamp(degrees, minimum, maximum) - minimum) / (maximum - minimum);
    return std::clamp(static_cast<int>(std::lround(normalized * 100.0f)), 0, 100);
}

float SliderToDegree(int value, float minimum, float maximum)
{
    const float normalized = std::clamp(value, 0, 100) / 100.0f;
    return minimum + normalized * (maximum - minimum);
}
} // namespace

const char* VRSettingsPage::TitleText() const
{
    return "VR settings";
}

void VRSettingsPage::OnReshown(OptionsShell& shell)
{
    m_provider.SetCloseTexts(LocalizeString("STR_DISP_CLOSE"), LocalizeString("STR_DISP_MAIN_OPT_CLOSE_DESC"));
    ScrollListPage::OnReshown(shell);
}

const char* VRSettingsPage::SettingsProvider::RowLabel(int row) const
{
    static constexpr std::array<const char*, Count> labels = {"Movement",
                                                              "Turning",
                                                              "Smooth turn speed",
                                                              "Snap turn angle",
                                                              "Smooth crouch",
                                                              "Movement vignette",
                                                              "Eye rendering",
                                                              "UI distance",
                                                              "Fixed foveation",
                                                              "VR FPS logging",
                                                              "Desktop mirror",
                                                              "Desktop mirror eye",
                                                              "Capture eye screenshots",
                                                              "Right ctrl pitch offset",
                                                              "Right ctrl yaw offset",
                                                              "Right ctrl roll offset",
                                                              "Black transitions",
                                                              "Irons/scope aim",
                                                              "Left stick deadzone",
                                                              "Right stick deadzone",
                                                              "Height calibration"};
    return row >= 0 && row < Count ? labels[row] : "";
}

const char* VRSettingsPage::SettingsProvider::RowDescription(int row) const
{
    static constexpr std::array<const char*, Count> descriptions = {
        "Smooth movement by default, or collision-checked teleport with the left stick.",
        "Choose smooth rotation or snap turns on the right stick.",
        "Smooth right-stick turning speed in degrees per second, from 30 to 240.",
        "Degrees rotated for each snap turn when snap turning is selected.",
        "Use the right stick click and vertical movement to smoothly adjust headset height from 0.2 to 2.2 m.",
        "Radial edge vignette scales with movement; 100% covers about 90% of the eye at full movement.",
        "Render separate views for both eyes or one centered view.",
        "Distance in meters for the head-locked game UI.",
        "Use centered fixed foveation when supported by the headset.",
        "Write periodic VR frame-rate readings to the game log.",
        "Show an OpenXR eye view in the desktop window.",
        "Choose which eye is shown in the desktop window.",
        "Capture both eye images when entering VR; the left trigger can also request a pair.",
        "Pitch offset in degrees from the default right-hand calibration; zero keeps the current calibration.",
        "Yaw offset in degrees from the default right-hand calibration; zero keeps the current calibration.",
        "Roll offset in degrees from the default right-hand calibration; zero keeps the current calibration.",
        "Briefly fade to black during snap turns and after choosing a teleport destination.",
        "Right hand moves and scales the sight overlay toward the barrel, or the head keeps it centered and aligns the "
        "barrel.",
        "Radial deadzone for left thumbstick input, from 0% to 99% in 1% steps.",
        "Radial deadzone for right thumbstick input, from 0% to 99% in 1% steps.",
        "Offset the tracked VR view height from -5.0 m to +5.0 m in 0.2 m steps; 0.0 m keeps the default calibration."};
    return row >= 0 && row < Count ? descriptions[row] : "";
}

int VRSettingsPage::SettingsProvider::SliderStep(int row) const
{
    if (row == SmoothTurnSpeed || row == SnapTurnAngle || row == LeftStickDeadzone || row == RightStickDeadzone)
        return 1;
    return row == HeightCalibration ? 2 : 5;
}

OptionsScrollList::RowDef VRSettingsPage::SettingsProvider::RowFor(int row) const
{
    switch (row)
    {
        case Movement:
            return {501, kVrSmoothTeleport, 2};
        case Turning:
            return {511, kVrSmoothSnap, 2};
        case SmoothTurnSpeed:
            return {521, nullptr, -1};
        case SnapTurnAngle:
            return {531, nullptr, -1};
        case SmoothCrouch:
            return {541, kVrOffOn, 2};
        case MovementVignette:
            return {551, nullptr, -1};
        case EyeRendering:
            return {561, kVrStereoMono, 2};
        case UiDistance:
            return {571, nullptr, -1};
        case FixedFoveation:
            return {581, kVrOffOn, 2};
        case FpsLogging:
            return {591, kVrOffOn, 2};
        case DesktopMirror:
            return {601, kVrOffOn, 2};
        case DesktopMirrorEye:
            return {611, kVrLeftRight, 2};
        case CaptureEyeScreenshots:
            return {621, kVrOffOn, 2};
        case RightControllerPitch:
            return {631, nullptr, -1};
        case RightControllerYaw:
            return {641, nullptr, -1};
        case RightControllerRoll:
            return {651, nullptr, -1};
        case BlackTransitions:
            return {661, kVrOffOn, 2};
        case OpticsAim:
            return {671, kVrOpticsAim, 2};
        case LeftStickDeadzone:
            return {681, nullptr, -1};
        case RightStickDeadzone:
            return {691, nullptr, -1};
        case HeightCalibration:
            return {701, nullptr, -1};
        default:
            return {-1, nullptr, 0};
    }
}

int VRSettingsPage::SettingsProvider::RowValue(int row) const
{
    const UserConfig& cfg = USER_CONFIG;
    switch (row)
    {
        case Movement:
            return cfg.vrTeleportMovement ? 1 : 0;
        case Turning:
            return cfg.vrTurnMode;
        case SmoothTurnSpeed:
            return DegreeToSlider(cfg.vrSmoothTurnSpeedDegreesPerSecond, 30.0f, 240.0f);
        case SnapTurnAngle:
            return DegreeToSlider(cfg.vrSnapTurnAngleDegrees, 15.0f, 90.0f);
        case SmoothCrouch:
            return cfg.vrHeadHeightControl ? 1 : 0;
        case MovementVignette:
            return std::clamp(static_cast<int>(std::lround(cfg.vrVignetteIntensity * 100.0f)), 0, 100);
        case EyeRendering:
            return cfg.vrMonoscopic ? 1 : 0;
        case UiDistance:
            return std::clamp(static_cast<int>(std::lround((cfg.vrHudDistanceMeters - 2.0f) / 18.0f * 100.0f)), 0, 100);
        case FixedFoveation:
            return cfg.vrFixedFoveation ? 1 : 0;
        case FpsLogging:
            return cfg.vrLogFps ? 1 : 0;
        case DesktopMirror:
            return cfg.vrMirrorEnabled ? 1 : 0;
        case DesktopMirrorEye:
            return cfg.vrMirrorEye;
        case CaptureEyeScreenshots:
            return cfg.vrCaptureEyeScreenshots ? 1 : 0;
        case RightControllerPitch:
            return DegreeToSlider(cfg.vrRightControllerPitchDegrees, -180.0f, 180.0f);
        case RightControllerYaw:
            return DegreeToSlider(cfg.vrRightControllerYawDegrees, -180.0f, 180.0f);
        case RightControllerRoll:
            return DegreeToSlider(cfg.vrRightControllerRollDegrees, -180.0f, 180.0f);
        case BlackTransitions:
            return cfg.vrTransitionFrames ? 1 : 0;
        case OpticsAim:
            return cfg.vrOpticsAimMode;
        case LeftStickDeadzone:
            return std::clamp(cfg.vrLeftThumbstickDeadzonePercent, 0, 99);
        case RightStickDeadzone:
            return std::clamp(cfg.vrRightThumbstickDeadzonePercent, 0, 99);
        case HeightCalibration:
        {
            const float height = std::isfinite(cfg.vrHeightCalibrationMeters)
                                     ? std::clamp(cfg.vrHeightCalibrationMeters, -5.0f, 5.0f)
                                     : 0.0f;
            const int steps = std::clamp(static_cast<int>(std::lround((height + 5.0f) * 5.0f)), 0, 50);
            return steps * 2;
        }
        default:
            return 0;
    }
}

void VRSettingsPage::SettingsProvider::SetRowValue(int row, int value)
{
    UserConfig& cfg = USER_CONFIG;
    switch (row)
    {
        case Movement:
            cfg.vrTeleportMovement = value != 0;
            break;
        case Turning:
            cfg.vrTurnMode = std::clamp(value, 0, 1);
            break;
        case SmoothTurnSpeed:
            cfg.vrSmoothTurnSpeedDegreesPerSecond = SliderToDegree(value, 30.0f, 240.0f);
            break;
        case SnapTurnAngle:
            cfg.vrSnapTurnAngleDegrees = SliderToDegree(value, 15.0f, 90.0f);
            break;
        case SmoothCrouch:
            cfg.vrHeadHeightControl = value != 0;
            break;
        case MovementVignette:
            cfg.vrVignetteIntensity = std::clamp(value, 0, 100) / 100.0f;
            break;
        case EyeRendering:
            cfg.vrMonoscopic = value != 0;
            break;
        case UiDistance:
        {
            const int stepped = std::clamp(static_cast<int>(std::lround(value / 5.0)) * 5, 0, 100);
            cfg.vrHudDistanceMeters = 2.0f + (stepped / 100.0f) * 18.0f;
            break;
        }
        case FixedFoveation:
            cfg.vrFixedFoveation = value != 0;
            break;
        case FpsLogging:
            cfg.vrLogFps = value != 0;
            break;
        case DesktopMirror:
            cfg.vrMirrorEnabled = value != 0;
            break;
        case DesktopMirrorEye:
            cfg.vrMirrorEye = std::clamp(value, 0, 1);
            break;
        case CaptureEyeScreenshots:
            cfg.vrCaptureEyeScreenshots = value != 0;
            break;
        case RightControllerPitch:
            cfg.vrRightControllerPitchDegrees = SliderToDegree(value, -180.0f, 180.0f);
            break;
        case RightControllerYaw:
            cfg.vrRightControllerYawDegrees = SliderToDegree(value, -180.0f, 180.0f);
            break;
        case RightControllerRoll:
            cfg.vrRightControllerRollDegrees = SliderToDegree(value, -180.0f, 180.0f);
            break;
        case BlackTransitions:
            cfg.vrTransitionFrames = value != 0;
            break;
        case OpticsAim:
            cfg.vrOpticsAimMode = std::clamp(value, 0, 1);
            break;
        case LeftStickDeadzone:
            cfg.vrLeftThumbstickDeadzonePercent = std::clamp(value, 0, 99);
            break;
        case RightStickDeadzone:
            cfg.vrRightThumbstickDeadzonePercent = std::clamp(value, 0, 99);
            break;
        case HeightCalibration:
        {
            const int slider = std::clamp(static_cast<int>(std::lround(value / 2.0f)) * 2, 0, 100);
            cfg.vrHeightCalibrationMeters = -5.0f + slider * 0.1f;
            break;
        }
        default:
            return;
    }
    cfg.SaveVRSettings();
}

OptionsScrollList::Kind VRSettingsPage::SettingsProvider::RowKind(int row) const
{
    if (row == SmoothTurnSpeed || row == SnapTurnAngle || row == MovementVignette || row == UiDistance ||
        (row >= RightControllerPitch && row <= RightControllerRoll) || row == LeftStickDeadzone ||
        row == RightStickDeadzone || row == HeightCalibration)
        return OptionsScrollList::KindSlider;
    if (row == Movement || row == Turning || row == EyeRendering || row == DesktopMirrorEye || row == OpticsAim)
        return OptionsScrollList::KindStepper;
    return OptionsScrollList::KindBoolean;
}

const char* VRSettingsPage::SettingsProvider::SliderValueText(int row) const
{
    char text[32]{};
    int textSlot = -1;
    if (row == MovementVignette)
    {
        std::snprintf(text, sizeof(text), "%d%%", RowValue(row));
        textSlot = 0;
    }
    else if (row == UiDistance)
    {
        std::snprintf(text, sizeof(text), "%.1f m", USER_CONFIG.vrHudDistanceMeters);
        textSlot = 1;
    }
    else if (row >= RightControllerPitch && row <= RightControllerRoll)
    {
        const float value = row == RightControllerPitch ? USER_CONFIG.vrRightControllerPitchDegrees
                            : row == RightControllerYaw ? USER_CONFIG.vrRightControllerYawDegrees
                                                        : USER_CONFIG.vrRightControllerRollDegrees;
        std::snprintf(text, sizeof(text), "%+.0f deg", value);
        textSlot = row - RightControllerPitch + 2;
    }
    else if (row == SnapTurnAngle)
    {
        std::snprintf(text, sizeof(text), "%.0f deg", USER_CONFIG.vrSnapTurnAngleDegrees);
    }
    else if (row == SmoothTurnSpeed)
    {
        std::snprintf(text, sizeof(text), "%.0f deg/s", USER_CONFIG.vrSmoothTurnSpeedDegreesPerSecond);
    }
    else if (row == LeftStickDeadzone || row == RightStickDeadzone)
    {
        std::snprintf(text, sizeof(text), "%d%%", RowValue(row));
        textSlot = row - LeftStickDeadzone + 7;
    }
    else if (row == HeightCalibration)
    {
        std::snprintf(text, sizeof(text), "%+.1f m", USER_CONFIG.vrHeightCalibrationMeters);
        textSlot = 9;
    }
    else
        return nullptr;
    if (row == SnapTurnAngle)
        textSlot = 5;
    else if (row == SmoothTurnSpeed)
        textSlot = 6;
    m_sliderText[textSlot] = text;
    return m_sliderText[textSlot].c_str();
}

} // namespace Poseidon
