#include <Poseidon/UI/Options/VR/VRSettingsPage.hpp>

#include <Poseidon/Core/Config/UserConfig.hpp>
#include <Poseidon/Core/Global.hpp>
#include <Poseidon/Core/resincl.hpp>
#include <Poseidon/UI/Locale/Stringtable/Stringtable.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>

namespace Poseidon
{
namespace
{
constexpr const char* kVrOffOn[] = {"Off", "On"};
constexpr const char* kVrSmoothSnap[] = {"Smooth", "Snap turn"};
constexpr const char* kVrSmoothTeleport[] = {"Smooth", "Teleport"};
constexpr const char* kVrStereoMono[] = {"Stereo", "Mono"};
constexpr const char* kVrFovModes[] = {"Headset", "Game"};
constexpr const char* kVrLeftRight[] = {"Left", "Right"};
constexpr const char* kVrMirrorEyes[] = {"Left", "Right", "Both"};
constexpr const char* kVrDebugScreenshots[] = {"Off", "On with Transparency", "On"};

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

VRSettingsPage::VRSettingsPage(Group group) : m_group(group), m_settings(group) {}

const char* VRSettingsPage::TitleText() const
{
    switch (m_group)
    {
        case Group::Comfort:
            return "VR comfort settings";
        case Group::Movement:
            return "VR movement settings";
        default:
            return "VR settings";
    }
}

void VRSettingsPage::OnReshown(OptionsShell& shell)
{
    m_provider.SetCloseTexts(LocalizeString("STR_DISP_CLOSE"), LocalizeString("STR_DISP_MAIN_OPT_CLOSE_DESC"));
    ScrollListPage::OnReshown(shell);
}

const char* VRSettingsPage::SettingsProvider::RowLabel(int row) const
{
    row = SettingForRow(row);
    static constexpr std::array<const char*, Count> labels = {"Movement",
                                                              "Turning",
                                                              "Smooth turn speed",
                                                              "Snap turn angle",
                                                              "Smooth crouch",
                                                              "Movement vignette",
                                                              "Vignette threshold",
                                                              "Eye rendering",
                                                              "UI distance",
                                                              "Fixed foveation",
                                                              "VR FPS logging",
                                                              "Desktop mirror",
                                                              "Desktop mirror eye",
                                                              "Debug screenshots",
                                                              "Right ctrl pitch offset",
                                                              "Right ctrl yaw offset",
                                                              "Right ctrl roll offset",
                                                              "Black transitions",
                                                              "Dominant eye",
                                                              "Left stick deadzone",
                                                              "Right stick deadzone",
                                                              "Height calibration",
                                                              "FOV mode"};
    return row >= 0 && row < Count ? labels[row] : "";
}

const char* VRSettingsPage::SettingsProvider::RowDescription(int row) const
{
    row = SettingForRow(row);
    static constexpr std::array<const char*, Count> descriptions = {
        "Smooth movement by default, or collision-checked teleport with the left stick.",
        "Choose smooth rotation or snap turns on the right stick.",
        "Smooth right-stick turning speed in degrees per second, from 30 to 240.",
        "Degrees rotated for each snap turn when snap turning is selected.",
        "Use the right stick click and vertical movement to smoothly adjust headset height from 0.2 to 2.2 m.",
        "Radial edge vignette scales with movement; 100% covers about 90% of the eye at full movement.",
        "Movement threshold before the vignette appears. 0% preserves the current response; higher values require "
        "stronger stick input or faster movement, up to 80%.",
        "Render separate views for both eyes or one centered view.",
        "Distance in meters for the head-locked game UI.",
        "Use centered fixed foveation when supported by the headset.",
        "Write periodic VR frame-rate readings to the game log.",
        "Show an OpenXR eye view in the desktop window.",
        "Choose Left or Right for a single-eye desktop preview, or Both for a side-by-side preview.",
        "Left trigger saves both eyes. Transparency keeps alpha; On writes opaque RGB. Enabled mode also captures a "
        "pair when VR starts.",
        "Pitch offset in degrees from the default right-hand calibration; zero keeps the current calibration.",
        "Yaw offset in degrees from the default right-hand calibration; zero keeps the current calibration.",
        "Roll offset in degrees from the default right-hand calibration; zero keeps the current calibration.",
        "Briefly fade to black during snap turns and after choosing a teleport destination.",
        "Eye used for right-hand-based infantry irons and scopes. Mounted vehicle optics render to both eyes.",
        "Radial deadzone for left thumbstick input, from 0% to 99% in 1% steps.",
        "Radial deadzone for right thumbstick input, from 0% to 99% in 1% steps.",
        "Offset the tracked VR view height from -5.0 m to +5.0 m in 0.2 m steps; 0.0 m keeps the default calibration.",
        "Headset uses the runtime's normal view FOV. Game applies camera and cutscene FOV plus weapon optic zoom."};
    return row >= 0 && row < Count ? descriptions[row] : "";
}

int VRSettingsPage::SettingsProvider::SliderStep(int row) const
{
    row = SettingForRow(row);
    if (row == SmoothTurnSpeed || row == SnapTurnAngle || row == VignetteSensitivity ||
        row == LeftStickDeadzone || row == RightStickDeadzone)
        return 1;
    return row == HeightCalibration ? 2 : 5;
}

int VRSettingsPage::SettingsProvider::RowCount() const
{
    switch (m_group)
    {
        case Group::Comfort:
            return 8;
        case Group::Movement:
            return 7;
        default:
            return 8;
    }
}

int VRSettingsPage::SettingsProvider::SettingForRow(int row) const
{
    static constexpr int generalRows[] = {DominantEye, HeightCalibration, UiDistance, FixedFoveation, FpsLogging,
                                          DesktopMirror, DesktopMirrorEye, DebugScreenshots};
    static constexpr int comfortRows[] = {MovementVignette, VignetteSensitivity, BlackTransitions, FovMode,
                                          EyeRendering, RightControllerPitch, RightControllerYaw, RightControllerRoll};
    static constexpr int movementRows[] = {Movement, Turning, SmoothTurnSpeed, SnapTurnAngle, SmoothCrouch,
                                           LeftStickDeadzone, RightStickDeadzone};
    if (m_group == Group::Comfort)
        return row >= 0 && row < static_cast<int>(std::size(comfortRows)) ? comfortRows[row] : -1;
    if (m_group == Group::Movement)
        return row >= 0 && row < static_cast<int>(std::size(movementRows)) ? movementRows[row] : -1;
    return row >= 0 && row < static_cast<int>(std::size(generalRows)) ? generalRows[row] : -1;
}

OptionsScrollList::RowDef VRSettingsPage::SettingsProvider::RowFor(int row) const
{
    row = SettingForRow(row);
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
        case VignetteSensitivity:
            return {556, nullptr, -1};
        case EyeRendering:
            return {561, kVrStereoMono, 2};
        case FovMode:
            return {711, kVrFovModes, 2};
        case UiDistance:
            return {571, nullptr, -1};
        case FixedFoveation:
            return {581, kVrOffOn, 2};
        case FpsLogging:
            return {591, kVrOffOn, 2};
        case DesktopMirror:
            return {601, kVrOffOn, 2};
        case DesktopMirrorEye:
            return {611, kVrMirrorEyes, 3};
        case DebugScreenshots:
            return {621, kVrDebugScreenshots, 3};
        case RightControllerPitch:
            return {631, nullptr, -1};
        case RightControllerYaw:
            return {641, nullptr, -1};
        case RightControllerRoll:
            return {651, nullptr, -1};
        case BlackTransitions:
            return {661, kVrOffOn, 2};
        case DominantEye:
            return {671, kVrLeftRight, 2};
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
    row = SettingForRow(row);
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
        case VignetteSensitivity:
            return std::clamp(static_cast<int>(std::lround(cfg.vrVignetteSensitivity * 125.0f)), 0, 100);
        case EyeRendering:
            return cfg.vrMonoscopic ? 1 : 0;
        case FovMode:
            return std::clamp(cfg.vrFovMode, 0, 1);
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
        case DebugScreenshots:
            return std::clamp(cfg.vrDebugScreenshotMode, 0, 2);
        case RightControllerPitch:
            return DegreeToSlider(cfg.vrRightControllerPitchDegrees, -180.0f, 180.0f);
        case RightControllerYaw:
            return DegreeToSlider(cfg.vrRightControllerYawDegrees, -180.0f, 180.0f);
        case RightControllerRoll:
            return DegreeToSlider(cfg.vrRightControllerRollDegrees, -180.0f, 180.0f);
        case BlackTransitions:
            return cfg.vrTransitionFrames ? 1 : 0;
        case DominantEye:
            return std::clamp(cfg.vrDominantEye, 0, 1);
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
    row = SettingForRow(row);
    if (row < 0)
        return;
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
        case VignetteSensitivity:
            cfg.vrVignetteSensitivity = std::clamp(value, 0, 100) / 125.0f;
            break;
        case EyeRendering:
            cfg.vrMonoscopic = value != 0;
            break;
        case FovMode:
            cfg.vrFovMode = std::clamp(value, 0, 1);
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
            cfg.vrMirrorEye = std::clamp(value, 0, 2);
            break;
        case DebugScreenshots:
            cfg.vrDebugScreenshotMode = std::clamp(value, 0, 2);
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
        case DominantEye:
            cfg.vrDominantEye = std::clamp(value, 0, 1);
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
    row = SettingForRow(row);
    if (row == SmoothTurnSpeed || row == SnapTurnAngle || row == MovementVignette ||
        row == VignetteSensitivity || row == UiDistance ||
        (row >= RightControllerPitch && row <= RightControllerRoll) || row == LeftStickDeadzone ||
        row == RightStickDeadzone || row == HeightCalibration)
        return OptionsScrollList::KindSlider;
    if (row == Movement || row == Turning || row == EyeRendering || row == FovMode || row == DesktopMirrorEye ||
        row == DebugScreenshots || row == DominantEye)
        return OptionsScrollList::KindStepper;
    return OptionsScrollList::KindBoolean;
}

const char* VRSettingsPage::SettingsProvider::SliderValueText(int row) const
{
    const int setting = SettingForRow(row);
    if (setting < 0)
        return nullptr;
    char text[32]{};
    int textSlot = -1;
    if (setting == MovementVignette)
    {
        std::snprintf(text, sizeof(text), "%d%%", RowValue(row));
        textSlot = 0;
    }
    else if (setting == VignetteSensitivity)
    {
        std::snprintf(text, sizeof(text), "%d%%", static_cast<int>(std::lround(RowValue(row) * 0.8f)));
        textSlot = 1;
    }
    else if (setting == UiDistance)
    {
        std::snprintf(text, sizeof(text), "%.1f m", USER_CONFIG.vrHudDistanceMeters);
        textSlot = 1;
    }
    else if (setting >= RightControllerPitch && setting <= RightControllerRoll)
    {
        const float value = setting == RightControllerPitch ? USER_CONFIG.vrRightControllerPitchDegrees
                            : setting == RightControllerYaw ? USER_CONFIG.vrRightControllerYawDegrees
                                                            : USER_CONFIG.vrRightControllerRollDegrees;
        std::snprintf(text, sizeof(text), "%+.0f deg", value);
        textSlot = setting - RightControllerPitch + 2;
    }
    else if (setting == SnapTurnAngle)
    {
        std::snprintf(text, sizeof(text), "%.0f deg", USER_CONFIG.vrSnapTurnAngleDegrees);
    }
    else if (setting == SmoothTurnSpeed)
    {
        std::snprintf(text, sizeof(text), "%.0f deg/s", USER_CONFIG.vrSmoothTurnSpeedDegreesPerSecond);
    }
    else if (setting == LeftStickDeadzone || setting == RightStickDeadzone)
    {
        std::snprintf(text, sizeof(text), "%d%%", RowValue(row));
        textSlot = setting - LeftStickDeadzone + 7;
    }
    else if (setting == HeightCalibration)
    {
        std::snprintf(text, sizeof(text), "%+.1f m", USER_CONFIG.vrHeightCalibrationMeters);
        textSlot = 9;
    }
    else
        return nullptr;
    if (setting == SnapTurnAngle)
        textSlot = 5;
    else if (setting == SmoothTurnSpeed)
        textSlot = 6;
    m_sliderText[textSlot] = text;
    return m_sliderText[textSlot].c_str();
}

} // namespace Poseidon
