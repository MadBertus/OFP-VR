#include <Poseidon/UI/Options/GamepadPage.hpp>

#include <Poseidon/UI/Options/PressButtonPage.hpp>

#include <Poseidon/Input/InputBinding.hpp>
#include <Poseidon/Input/InputContext.hpp>
#include <Poseidon/Input/InputDeviceConstants.hpp>
#include <Poseidon/Input/InputProfile.hpp>
#include <Poseidon/Input/InputSubsystem.hpp>
#include <Poseidon/Input/KeyInput.hpp>
#include <Poseidon/UI/Settings/ContextControlsConfig.hpp>
#include <Poseidon/UI/Locale/Stringtable/Stringtable.hpp>
#include <memory>
#include <iterator>
#include <utility>
#include <vector>
#include <Poseidon/Foundation/Strings/RString.hpp>

namespace Poseidon
{

namespace
{
constexpr int kGamepadButtonLB = 4;

struct ContextList
{
    const InputContext* data = nullptr;
    int count = 0;
};

ContextList ContextsForCategory(ControlsCategory cat)
{
    static constexpr InputContext onFoot[] = {InputContext::Infantry};
    static constexpr InputContext vehicles[] = {InputContext::CarDriver, InputContext::TankDriver,
                                                InputContext::ShipDriver};
    static constexpr InputContext pilot[] = {InputContext::HeliPilot, InputContext::PlanePilot};
    static constexpr InputContext gunner[] = {InputContext::TankGunner, InputContext::Gunner};
    static constexpr InputContext common[] = {
        InputContext::Menu,       InputContext::Infantry,  InputContext::CarDriver,  InputContext::TankDriver,
        InputContext::TankGunner, InputContext::HeliPilot, InputContext::PlanePilot, InputContext::ShipDriver,
        InputContext::Gunner,     InputContext::Spectator, InputContext::Map,        InputContext::Chat,
        InputContext::Editor,
    };

    switch (cat)
    {
        case ControlsCategoryOnFoot:
            return {onFoot, static_cast<int>(std::size(onFoot))};
        case ControlsCategoryVehicles:
            return {vehicles, static_cast<int>(std::size(vehicles))};
        case ControlsCategoryPilot:
            return {pilot, static_cast<int>(std::size(pilot))};
        case ControlsCategoryGunner:
            return {gunner, static_cast<int>(std::size(gunner))};
        case ControlsCategoryCommon:
            return {common, static_cast<int>(std::size(common))};
        default:
            return {onFoot, static_cast<int>(std::size(onFoot))};
    }
}

bool IsGamepadCode(int packedCode)
{
    const int device = InputBindingDevice(packedCode);
    return device == INPUT_DEVICE_STICK || device == INPUT_DEVICE_STICK_AXIS || device == INPUT_DEVICE_STICK_POV;
}

bool IsControllerCode(int packedCode)
{
    const int device = InputBindingDevice(packedCode);
    return IsGamepadCode(packedCode) || device == static_cast<int>(InputDevice::XRButton) ||
           device == static_cast<int>(InputDevice::XRAxis);
}

bool IsFreelookDirection(UserAction action)
{
    return action == UALookLeft || action == UALookRight || action == UALookUp || action == UALookDown ||
           action == UALookLeftUp || action == UALookRightUp || action == UALookLeftDown || action == UALookRightDown;
}

void ReplaceGamepadBindings(InputProfile& profile, UserAction action, const std::vector<InputBinding>& replacements)
{
    std::vector<InputBinding> bindings;
    for (const InputBinding& binding : profile.GetBindingEntries(action))
    {
        if (!IsGamepadCode(binding.code.toLegacy()))
            bindings.push_back(binding);
    }
    bindings.insert(bindings.end(), replacements.begin(), replacements.end());

    profile.ClearBindings(action);
    for (const InputBinding& binding : bindings)
        profile.Bind(action, binding);
}

void ReplaceControllerBindings(InputProfile& profile, UserAction action,
                               const std::vector<InputBinding>& replacements)
{
    std::vector<InputBinding> bindings;
    for (const InputBinding& binding : profile.GetBindingEntries(action))
        if (!IsControllerCode(binding.code.toLegacy()))
            bindings.push_back(binding);
    bindings.insert(bindings.end(), replacements.begin(), replacements.end());
    profile.ClearBindings(action);
    for (const InputBinding& binding : bindings)
        profile.Bind(action, binding);
}

void BindAxisPair(InputProfile& profile, UserAction negativeY, UserAction positiveY, UserAction negativeX,
                  UserAction positiveX, int xAxis, int yAxis, InputCode modifier = InputCode{})
{
    ReplaceGamepadBindings(profile, negativeY,
                           {InputBinding(InputCode::GamepadAx(yAxis), modifier, ActivationMode::OnHold, -1.0f)});
    ReplaceGamepadBindings(profile, positiveY,
                           {InputBinding(InputCode::GamepadAx(yAxis), modifier, ActivationMode::OnHold, 1.0f)});
    ReplaceGamepadBindings(profile, negativeX,
                           {InputBinding(InputCode::GamepadAx(xAxis), modifier, ActivationMode::OnHold, -1.0f)});
    ReplaceGamepadBindings(profile, positiveX,
                           {InputBinding(InputCode::GamepadAx(xAxis), modifier, ActivationMode::OnHold, 1.0f)});
}

int XRAxisPairBase(int packedCode)
{
    if (InputBindingDevice(packedCode) != static_cast<int>(InputDevice::XRAxis))
        return -1;
    const int value = InputBindingValue(packedCode);
    const int axis = value & 0xff;
    if (axis != static_cast<int>(XRAxis::ThumbstickX) && axis != static_cast<int>(XRAxis::ThumbstickY))
        return -1;
    return (value & 0xff00) | static_cast<int>(XRAxis::ThumbstickX);
}

void ReplaceXRAxisPair(InputProfile& profile, UserAction negativeY, UserAction positiveY, UserAction negativeX,
                       UserAction positiveX, int hand, InputCode modifier = InputCode{})
{
    const InputCode xAxis = InputCode::XRAx(hand, static_cast<int>(XRAxis::ThumbstickX));
    const InputCode yAxis = InputCode::XRAx(hand, static_cast<int>(XRAxis::ThumbstickY));
    auto replace = [&](UserAction action, InputCode code, float scale)
    {
        std::vector<InputBinding> bindings;
        for (const InputBinding& binding : profile.GetBindingEntries(action))
            if (InputBindingDevice(binding.code.toLegacy()) != static_cast<int>(InputDevice::XRAxis))
                bindings.push_back(binding);
        bindings.emplace_back(code, modifier, ActivationMode::OnHold, scale);
        profile.ClearBindings(action);
        for (const InputBinding& binding : bindings)
            profile.Bind(action, binding);
    };
    replace(negativeY, yAxis, -1.0f);
    replace(positiveY, yAxis, 1.0f);
    replace(negativeX, xAxis, -1.0f);
    replace(positiveX, xAxis, 1.0f);
}

int AxisPairBase(int packedCode)
{
    if (InputBindingDevice(packedCode) != INPUT_DEVICE_STICK_AXIS)
        return -1;
    int axis = InputBindingValue(packedCode);
    if (axis == 0 || axis == 1)
        return 0;
    if (axis == 3 || axis == 4)
        return 3;
    return (axis % 2 == 0) ? axis : axis - 1;
}

const char* AxisPairLabel(int base)
{
    if (base == 0)
        return "LS";
    if (base == 3)
        return "RS";
    return "";
}

const char* AxisPairLabelFor(const InputProfile& profile, UserAction action, int fallback)
{
    for (const InputBinding& binding : profile.GetBindingEntries(action))
    {
        const int packed = binding.code.toLegacy();
        if (InputBindingDevice(packed) == INPUT_DEVICE_STICK_AXIS)
        {
            const char* label = AxisPairLabel(AxisPairBase(packed));
            if (*label)
                return label;
        }
        else if (InputBindingDevice(packed) == static_cast<int>(InputDevice::XRAxis))
        {
            const int hand = (InputBindingValue(packed) >> 8) & 0xff;
            const int axis = InputBindingValue(packed) & 0xff;
            if (axis == static_cast<int>(XRAxis::ThumbstickX) || axis == static_cast<int>(XRAxis::ThumbstickY))
                return hand == 0 ? "XR Left Stick" : "XR Right Stick";
        }
    }
    return AxisPairLabel(fallback);
}

InputContext PrimaryContextForCategory(ControlsCategory cat)
{
    ContextList contexts = ContextsForCategory(cat);
    return contexts.count > 0 ? contexts.data[0] : InputContext::Infantry;
}

bool IsMovementGroup(UserAction action, ControlsCategory category)
{
    return category == ControlsCategoryOnFoot && action == UAMoveForward;
}

bool IsAimGroup(UserAction action, ControlsCategory category)
{
    return (category == ControlsCategoryOnFoot || category == ControlsCategoryGunner) && action == UAAimRight;
}

bool IsFreelookGroup(UserAction action)
{
    return action == UALookAround;
}

bool UsesDirectFreelook(ControlsCategory category)
{
    return category == ControlsCategoryVehicles;
}
} // namespace

const char* GamepadPage::TitleText() const
{
    return LocalizeString("STR_DISP_OPT_CTL_GAMEPAD");
}

const char* GamepadPage::DeviceNoun() const
{
    return "Controller";
}

bool GamepadPage::DeviceFilter(int packedCode) const
{
    if (packedCode < 0)
        return false;
    const int device = InputBindingDevice(packedCode);
    return IsControllerCode(packedCode);
}

bool GamepadPage::IsActionVisible(UserAction action, ControlsCategory category) const
{
    return IsActionVisibleOnGamepad(action, category);
}

const char* GamepadPage::ActionLabelOverride(UserAction action, ControlsCategory category) const
{
    if (IsMovementGroup(action, category))
        return LocalizeString("STR_DISP_OPT_CTL_GAMEPAD_GROUP_MOVEMENT");
    if (IsAimGroup(action, category))
        return LocalizeString("STR_DISP_OPT_CTL_GAMEPAD_GROUP_AIM");
    if (IsFreelookGroup(action))
        return LocalizeString("STR_DISP_OPT_CTL_GAMEPAD_GROUP_FREELOOK");
    return nullptr;
}

const char* GamepadPage::BindingDisplayOverride(UserAction action, ControlsCategory category, int slot) const
{
    const bool grouped = IsMovementGroup(action, category) || IsAimGroup(action, category) || IsFreelookGroup(action);
    if (!grouped)
        return nullptr;

    if (slot != 0)
        return "";
    const InputProfile& profile = InputSubsystem::Instance().GetProfile(PrimaryContextForCategory(category));
    if (IsMovementGroup(action, category))
        return AxisPairLabelFor(profile, UAMoveLeft, 0);
    if (IsAimGroup(action, category))
        return AxisPairLabelFor(profile, UAAimRight, 3);
    if (action == UALookAround)
        return UsesDirectFreelook(category) ? "RS" : "LB+RS";
    return nullptr;
}

bool GamepadPage::ApplyCaptureOverride(ControlsCategory category, UserAction action, int, int packedCode, int modifier)
{
    const int xrPairBase = XRAxisPairBase(packedCode);
    if (xrPairBase >= 0)
    {
        const int hand = (xrPairBase >> 8) & 0xff;
        auto& sub = InputSubsystem::Instance();
        ContextList contexts = ContextsForCategory(category);
        for (int i = 0; i < contexts.count; ++i)
        {
            InputProfile& profile = sub.GetProfile(contexts.data[i]);
            if (IsMovementGroup(action, category))
                ReplaceXRAxisPair(profile, UAMoveForward, UAMoveBack, UAMoveLeft, UAMoveRight, hand);
            else if (IsAimGroup(action, category))
                ReplaceXRAxisPair(profile, UAAimUp, UAAimDown, UAAimLeft, UAAimRight, hand);
            else if (IsFreelookGroup(action))
                ReplaceXRAxisPair(profile, UALookUp, UALookDown, UALookLeft, UALookRight, hand);
            else
                return false;
        }
        return true;
    }

    const int baseAxis = AxisPairBase(packedCode);
    if (baseAxis < 0)
        return IsMovementGroup(action, category) || IsAimGroup(action, category) || IsFreelookGroup(action);

    auto& sub = InputSubsystem::Instance();
    ContextList contexts = ContextsForCategory(category);
    for (int i = 0; i < contexts.count; ++i)
    {
        InputProfile& profile = sub.GetProfile(contexts.data[i]);
        if (IsMovementGroup(action, category))
        {
            BindAxisPair(profile, UAMoveForward, UAMoveBack, UAMoveLeft, UAMoveRight, baseAxis, baseAxis + 1);
        }
        else if (IsAimGroup(action, category))
        {
            BindAxisPair(profile, UAAimUp, UAAimDown, UAAimLeft, UAAimRight, baseAxis, baseAxis + 1);
        }
        else if (IsFreelookGroup(action))
        {
            InputCode mod;
            if (modifier >= INPUT_DEVICE_STICK)
                mod = InputCode::FromLegacy(modifier);
            else if (!UsesDirectFreelook(category))
                mod = InputCode::GamepadBtn(kGamepadButtonLB);

            std::vector<InputBinding> around;
            if (mod.valid())
                around.push_back(InputBinding(mod));
            ReplaceGamepadBindings(profile, UALookAround, around);
            BindAxisPair(profile, UALookUp, UALookDown, UALookLeft, UALookRight, baseAxis, baseAxis + 1, mod);
        }
        else
        {
            return false;
        }
    }
    return true;
}

bool GamepadPage::ResetCategoryOverride(ControlsCategory category)
{
    ContextControlsConfig defaults;
    defaults.LoadDefaults();

    auto& sub = InputSubsystem::Instance();
    ContextList contexts = ContextsForCategory(category);
    const UserAction* actions = GetControlsCategoryActions(category);
    for (int c = 0; c < contexts.count; ++c)
    {
        InputContext ctx = contexts.data[c];
        InputProfile& dst = sub.GetProfile(ctx);
        const InputProfile& src = defaults.profiles[static_cast<int>(ctx)];

        for (int a = 0; actions[a] != UAN; ++a)
        {
            UserAction action = actions[a];
            std::vector<InputBinding> replacements;
            for (const InputBinding& binding : src.GetBindingEntries(action))
                if (IsControllerCode(binding.code.toLegacy()))
                    replacements.push_back(binding);
            ReplaceControllerBindings(dst, action, replacements);
        }
    }
    return true;
}

std::unique_ptr<OptionsPage> GamepadPage::MakeCaptureModal(UserAction, std::string actionLabel, std::string slotName,
                                                           SaveCallback onSave, ConflictCallback onConflict)
{
    return std::make_unique<PressButtonPage>(std::move(actionLabel), std::move(slotName), std::move(onSave),
                                             std::move(onConflict));
}

} // namespace Poseidon
