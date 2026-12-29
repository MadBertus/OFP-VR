#include <Poseidon/UI/Settings/ContextControlsConfig.hpp>

#include <Poseidon/Input/InputBinding.hpp>
#include <Poseidon/Input/InputDeviceConstants.hpp>
#include <Poseidon/Input/InputSubsystem.hpp>
#include <Poseidon/Input/UserActionDesc.hpp>
#include <Poseidon/IO/ParamFile/ParamFile.hpp>
#include <Poseidon/UI/Settings/SettingsFile.hpp>

#include <Poseidon/Foundation/Strings/RString.hpp>

#include <vector>

namespace Poseidon
{
namespace
{
constexpr int kContextControlsVersion = 12;
constexpr int kXRLeft = 0;
constexpr int kXRRight = 1;
constexpr int kGamepadButtonA = 0;
constexpr int kGamepadButtonB = 1;
constexpr int kGamepadButtonX = 2;
constexpr int kGamepadButtonY = 3;
constexpr int kGamepadButtonLB = 4;
constexpr int kGamepadButtonRB = 5;
constexpr int kGamepadButtonLT = 6;
constexpr int kGamepadButtonRT = 7;
constexpr int kGamepadButtonBack = 8;
constexpr int kGamepadButtonStart = 9;
constexpr int kGamepadButtonRightStick = 11;

constexpr int kGamepadPovUp = 0;
constexpr int kGamepadPovRight = 2;
constexpr int kGamepadPovDown = 4;
constexpr int kGamepadPovLeft = 6;

constexpr int kGamepadAxisLeftX = 0;
constexpr int kGamepadAxisLeftY = 1;
constexpr int kGamepadAxisRightX = 3;
constexpr int kGamepadAxisRightY = 4;
constexpr int kGamepadAxisLeftTrigger = 5;
constexpr int kGamepadAxisRightTrigger = 2;

const char* ContextPrefix(InputContext ctx)
{
    switch (ctx)
    {
        case InputContext::Menu:
            return "ctxMenu";
        case InputContext::Infantry:
            return "ctxInfantry";
        case InputContext::CarDriver:
            return "ctxCarDriver";
        case InputContext::TankDriver:
            return "ctxTankDriver";
        case InputContext::TankGunner:
            return "ctxTankGunner";
        case InputContext::HeliPilot:
            return "ctxHeliPilot";
        case InputContext::PlanePilot:
            return "ctxPlanePilot";
        case InputContext::ShipDriver:
            return "ctxShipDriver";
        case InputContext::Gunner:
            return "ctxGunner";
        case InputContext::Spectator:
            return "ctxSpectator";
        case InputContext::Map:
            return "ctxMap";
        case InputContext::Chat:
            return "ctxChat";
        case InputContext::Editor:
            return "ctxEditor";
        default:
            return "ctxUnknown";
    }
}

RString BindingName(InputContext ctx, const UserActionDesc& desc)
{
    return RString(ContextPrefix(ctx)) + RString(desc.name);
}

RString ModifierName(InputContext ctx, const UserActionDesc& desc)
{
    return BindingName(ctx, desc) + RString("_mod");
}

RString ScaleName(InputContext ctx, const UserActionDesc& desc)
{
    return BindingName(ctx, desc) + RString("_scale");
}

void BindAxis(InputProfile& profile, UserAction action, int axis, float scale)
{
    profile.Bind(action, InputBinding(InputCode::GamepadAx(axis), InputCode{}, ActivationMode::OnHold, scale));
}

void BindAxis(InputProfile& profile, UserAction action, int axis, InputCode modifier, float scale)
{
    profile.Bind(action, InputBinding(InputCode::GamepadAx(axis), modifier, ActivationMode::OnHold, scale));
}

void BindButton(InputProfile& profile, UserAction action, int button)
{
    profile.Bind(action, InputCode::GamepadBtn(button));
}

void BindButton(InputProfile& profile, UserAction action, int button, InputCode modifier)
{
    profile.Bind(action, InputBinding(InputCode::GamepadBtn(button), modifier));
}

void BindPov(InputProfile& profile, UserAction action, int pov)
{
    profile.Bind(action, InputCode::GamepadPov(pov));
}

void BindPov(InputProfile& profile, UserAction action, int pov, InputCode modifier)
{
    profile.Bind(action, InputBinding(InputCode::GamepadPov(pov), modifier));
}

void BindXRButton(InputProfile& profile, UserAction action, int hand, XRButton button)
{
    const InputCode code = InputCode::XRBtn(hand, static_cast<int>(button));
    if (!profile.HasBinding(action, code))
        profile.Bind(action, code);
}

void BindXRAxis(InputProfile& profile, UserAction action, int hand, XRAxis axis, float scale)
{
    const InputBinding binding(InputCode::XRAx(hand, static_cast<int>(axis)), InputCode{}, ActivationMode::OnHold,
                               scale);
    if (!profile.HasBinding(action, binding))
        profile.Bind(action, binding);
}

void RemoveXRBindings(InputProfile& profile, UserAction action)
{
    // Keep an old VR-only night-vision binding from surviving the new defaults,
    // while preserving keyboard and physical gamepad bindings for the action.
    const auto bindings = profile.GetBindingEntries(action);
    for (const InputBinding& binding : bindings)
    {
        const InputDevice device = binding.code.device();
        if (device == InputDevice::XRButton || device == InputDevice::XRAxis)
            profile.Unbind(action, binding);
    }
}

void RemoveXRButtonFromAllActions(InputProfile& profile, int hand, XRButton button)
{
    const InputCode code = InputCode::XRBtn(hand, static_cast<int>(button));
    for (int action = 0; action < UAN; ++action)
        profile.Unbind(static_cast<UserAction>(action), code);
}

// OpenXR defaults use right trigger/select for fire, right A for optics,
// right B for reload, right grip for the selected contextual action, and left
// X for weapon toggle. Keyboard and physical gamepad bindings stay independent.
void ApplyXRCombatDefaults(InputProfile& profile)
{
    RemoveXRButtonFromAllActions(profile, kXRRight, XRButton::Secondary);
    RemoveXRButtonFromAllActions(profile, kXRRight, XRButton::GripClick);
    RemoveXRBindings(profile, UAFire);
    RemoveXRBindings(profile, UAAction);
    RemoveXRBindings(profile, UAOptics);
    RemoveXRBindings(profile, UAPersonView);
    RemoveXRBindings(profile, UAReloadMagazine);
    RemoveXRBindings(profile, UAToggleWeapons);
    BindXRButton(profile, UAFire, kXRRight, XRButton::Select);
    BindXRButton(profile, UAAction, kXRRight, XRButton::GripClick);
    BindXRButton(profile, UAOptics, kXRRight, XRButton::Primary);
    BindXRButton(profile, UAReloadMagazine, kXRRight, XRButton::Secondary);
    BindXRButton(profile, UAToggleWeapons, kXRLeft, XRButton::Primary);
}

void ApplyXRMapDefaults(InputProfile& profile)
{
    RemoveXRBindings(profile, UAMapZoomIn);
    RemoveXRBindings(profile, UAMapZoomOut);
    // CWR input Y is positive down. Pushing down zooms in; pushing up zooms out.
    BindXRAxis(profile, UAMapZoomIn, kXRRight, XRAxis::ThumbstickY, 1.0f);
    BindXRAxis(profile, UAMapZoomOut, kXRRight, XRAxis::ThumbstickY, -1.0f);
}

void ApplyXRMapToggleDefaults(InputProfile& profile)
{
    RemoveXRBindings(profile, UAMap);
    // Quest Touch Y (left Secondary) opens/closes the map. The Frame D-pad
    // right receives its own OpenXR button so D-pad down remains independent.
    BindXRButton(profile, UAMap, kXRLeft, XRButton::Secondary);
    BindXRButton(profile, UAMap, kXRLeft, XRButton::DpadRight);
}

void ApplyXRInfantryDefaults(InputProfile& profile)
{
    // On foot, UAMoveLeft/Right turn the body while UATurnLeft/Right provide
    // lateral movement. Keep the left stick horizontal axis on the latter so
    // the VR stick strafes instead of competing with right-stick turning.
    RemoveXRBindings(profile, UAMoveLeft);
    RemoveXRBindings(profile, UAMoveRight);
    RemoveXRBindings(profile, UATurnLeft);
    RemoveXRBindings(profile, UATurnRight);
    RemoveXRBindings(profile, UATurbo);
    BindXRAxis(profile, UAMoveForward, kXRLeft, XRAxis::ThumbstickY, -1.0f);
    BindXRAxis(profile, UAMoveBack, kXRLeft, XRAxis::ThumbstickY, 1.0f);
    BindXRAxis(profile, UATurnLeft, kXRLeft, XRAxis::ThumbstickX, -1.0f);
    BindXRAxis(profile, UATurnRight, kXRLeft, XRAxis::ThumbstickX, 1.0f);
    BindXRButton(profile, UATurbo, kXRLeft, XRButton::ThumbstickClick);
    BindXRAxis(profile, UAAimUp, kXRRight, XRAxis::ThumbstickY, -1.0f);
    BindXRAxis(profile, UAAimDown, kXRRight, XRAxis::ThumbstickY, 1.0f);
    BindXRAxis(profile, UAAimLeft, kXRRight, XRAxis::ThumbstickX, -1.0f);
    BindXRAxis(profile, UAAimRight, kXRRight, XRAxis::ThumbstickX, 1.0f);
}

void ApplyXRDriverDefaults(InputProfile& profile)
{
    BindXRAxis(profile, UAMoveForward, kXRRight, XRAxis::Trigger, 1.0f);
    BindXRAxis(profile, UAMoveBack, kXRLeft, XRAxis::Trigger, 1.0f);
    BindXRAxis(profile, UATurnLeft, kXRLeft, XRAxis::ThumbstickX, -1.0f);
    BindXRAxis(profile, UATurnRight, kXRLeft, XRAxis::ThumbstickX, 1.0f);
}

void ApplyXRContextDefaults(InputContext ctx, InputProfile& profile)
{
    ApplyXRCombatDefaults(profile);
    ApplyXRMapToggleDefaults(profile);
    if (ctx == InputContext::Infantry)
        ApplyXRInfantryDefaults(profile);
    else if (ctx == InputContext::CarDriver || ctx == InputContext::TankDriver || ctx == InputContext::ShipDriver)
        ApplyXRDriverDefaults(profile);
    else if (ctx == InputContext::Map || ctx == InputContext::Editor)
        ApplyXRMapDefaults(profile);
}

void ApplyCommonGamepadDefaults(InputProfile& profile)
{
    BindPov(profile, UAPrevAction, kGamepadPovUp);
    BindPov(profile, UANextAction, kGamepadPovDown);
    BindButton(profile, UAAction, kGamepadButtonA);

    BindButton(profile, UAMap, kGamepadButtonBack);
    BindPov(profile, UACompass, kGamepadPovLeft);
    BindPov(profile, UAWatch, kGamepadPovRight);
    BindButton(profile, UAHelp, kGamepadButtonStart);
    BindButton(profile, UAPersonView, kGamepadButtonB);
}

void ApplyCombatGamepadDefaults(InputProfile& profile)
{
    BindButton(profile, UAFire, kGamepadButtonRT);
    BindButton(profile, UAReloadMagazine, kGamepadButtonY);
    BindButton(profile, UAToggleWeapons, kGamepadButtonX);
    BindButton(profile, UAOptics, kGamepadButtonLT);
    BindButton(profile, UALookCenter, kGamepadButtonRightStick);
}

void ApplyInfantryGamepadDefaults(InputProfile& profile)
{
    ApplyCombatGamepadDefaults(profile);

    BindAxis(profile, UAMoveForward, kGamepadAxisLeftY, -1.0f);
    BindAxis(profile, UAMoveBack, kGamepadAxisLeftY, 1.0f);
    BindAxis(profile, UAMoveLeft, kGamepadAxisLeftX, -1.0f);
    BindAxis(profile, UAMoveRight, kGamepadAxisLeftX, 1.0f);

    BindAxis(profile, UAAimUp, kGamepadAxisRightY, -1.0f);
    BindAxis(profile, UAAimDown, kGamepadAxisRightY, 1.0f);
    BindAxis(profile, UAAimLeft, kGamepadAxisRightX, -1.0f);
    BindAxis(profile, UAAimRight, kGamepadAxisRightX, 1.0f);
}

void ApplyFreelookDefaults(InputProfile& profile)
{
    InputCode lb = InputCode::GamepadBtn(kGamepadButtonLB);
    profile.Bind(UALookAround, lb);
    BindAxis(profile, UALookUp, kGamepadAxisRightY, lb, -1.0f);
    BindAxis(profile, UALookDown, kGamepadAxisRightY, lb, 1.0f);
    BindAxis(profile, UALookLeft, kGamepadAxisRightX, lb, -1.0f);
    BindAxis(profile, UALookRight, kGamepadAxisRightX, lb, 1.0f);
}

void ApplyDirectFreelookDefaults(InputProfile& profile)
{
    BindAxis(profile, UALookUp, kGamepadAxisRightY, -1.0f);
    BindAxis(profile, UALookDown, kGamepadAxisRightY, 1.0f);
    BindAxis(profile, UALookLeft, kGamepadAxisRightX, -1.0f);
    BindAxis(profile, UALookRight, kGamepadAxisRightX, 1.0f);
    BindButton(profile, UALookCenter, kGamepadButtonRightStick);
}

void ApplyDriverGamepadDefaults(InputProfile& profile)
{
    BindAxis(profile, UAMoveForward, kGamepadAxisRightTrigger, 1.0f);
    BindAxis(profile, UAMoveBack, kGamepadAxisLeftTrigger, 1.0f);
    BindAxis(profile, UATurnLeft, kGamepadAxisLeftX, -1.0f);
    BindAxis(profile, UATurnRight, kGamepadAxisLeftX, 1.0f);
    BindButton(profile, UATurbo, kGamepadButtonRB);
    BindButton(profile, UAFire, kGamepadButtonLB);
}

void ApplyContextDefaults(InputContext ctx, InputProfile& profile)
{
    ApplyCommonGamepadDefaults(profile);
    ApplyXRContextDefaults(ctx, profile);

    switch (ctx)
    {
        case InputContext::Infantry:
            ApplyInfantryGamepadDefaults(profile);
            ApplyFreelookDefaults(profile);
            break;
        case InputContext::CarDriver:
            ApplyDriverGamepadDefaults(profile);
            ApplyDirectFreelookDefaults(profile);
            break;
        case InputContext::TankDriver:
        case InputContext::ShipDriver:
            ApplyDriverGamepadDefaults(profile);
            ApplyDirectFreelookDefaults(profile);
            break;
        case InputContext::Map:
        case InputContext::Menu:
            BindButton(profile, UAMapZoomIn, kGamepadButtonRB);
            BindButton(profile, UAMapZoomOut, kGamepadButtonLB);
            break;
        default:
            break;
    }
}

bool IsKeyboardMouseBinding(const InputBinding& binding)
{
    if (!binding.code.valid())
        return true;
    const int device = InputBindingDevice(binding.code.toLegacy());
    return device == INPUT_DEVICE_KEYBOARD || device == INPUT_DEVICE_MOUSE || device == INPUT_DEVICE_MOUSE_AXIS;
}

void AddMapWheelToEmptySlot(InputProfile& profile, UserAction action, InputCode wheel)
{
    std::vector<InputBinding> bindings = profile.GetBindingEntries(action);
    if (bindings.empty() || profile.HasBinding(action, wheel))
        return;

    int visibleCount = 0;
    for (InputBinding& binding : bindings)
    {
        if (!IsKeyboardMouseBinding(binding))
            continue;
        if (visibleCount == 2)
            break;
        ++visibleCount;
        if (!binding.code.valid())
        {
            binding = InputBinding(wheel);
            profile.ClearBindings(action);
            for (const InputBinding& replacement : bindings)
                profile.Bind(action, replacement);
            return;
        }
    }

    if (visibleCount == 1)
        profile.Bind(action, wheel);
}
} // namespace

void ContextControlsConfig::LoadDefaults()
{
    for (int i = 0; i < ContextCount; ++i)
    {
        profiles[i].LoadDefaults();
        ApplyContextDefaults(static_cast<InputContext>(i), profiles[i]);
    }
}

bool ContextControlsConfig::Load(const std::string& path)
{
    ParamFile cfg;
    if (!ReadSettingsFile(path, cfg))
        return false;

    int version = 0;
    if (auto* e = cfg.FindEntry("contextControlsVersion"))
        version = (int)*e;

    // A file written before newer actions existed has no entries for them. Seed
    // each profile with defaults first so those actions come up bound, then let
    // the file override the actions it does list.
    const bool seedDefaults = version < kContextControlsVersion;
    migratedOnLoad = seedDefaults;

    UserActionDesc* descs = InputSubsystem::GetUserActionDesc();
    for (int c = 0; c < ContextCount; ++c)
    {
        InputContext ctx = static_cast<InputContext>(c);
        InputProfile& profile = profiles[c];
        profile.ClearAll();
        if (seedDefaults)
        {
            profile.LoadDefaults();
            ApplyContextDefaults(ctx, profile);
        }
        for (int a = 0; a < UAN; ++a)
        {
            const ParamEntry* entry = cfg.FindEntry(BindingName(ctx, descs[a]));
            if (!entry)
                continue;
            profile.ClearBindings(static_cast<UserAction>(a));

            const ParamEntry* modEntry = cfg.FindEntry(ModifierName(ctx, descs[a]));
            const ParamEntry* scaleEntry = cfg.FindEntry(ScaleName(ctx, descs[a]));
            const int n = entry->GetSize();
            for (int i = 0; i < n; ++i)
            {
                InputCode code = InputCode::FromLegacy((int)(*entry)[i]);
                if (!code.valid())
                {
                    // Preserve an empty positional slot (a cleared primary that
                    // keeps its alt): gameplay skips it, the controls page shows a dash.
                    profile.Bind(static_cast<UserAction>(a), InputBinding{});
                    continue;
                }

                int modRaw = -1;
                if (modEntry && i < modEntry->GetSize())
                    modRaw = (int)(*modEntry)[i];
                InputCode modifier = modRaw >= 0 ? InputCode::FromLegacy(modRaw) : InputCode{};

                float scale = 1.0f;
                if (scaleEntry && i < scaleEntry->GetSize())
                    scale = (float)(*scaleEntry)[i];

                profile.Bind(static_cast<UserAction>(a), InputBinding(code, modifier, ActivationMode::OnHold, scale));
            }
        }

        if (version < 4)
        {
            AddMapWheelToEmptySlot(profile, UAMapZoomIn, InputCode::MouseWheelDown());
            AddMapWheelToEmptySlot(profile, UAMapZoomOut, InputCode::MouseWheelUp());
        }
    }

    // Version 5 profiles can contain complete per-action entries. Reapply the
    // new XR controller defaults after their old bindings are loaded, preserving
    // keyboard and physical gamepad entries as separate profile inputs.
    if (version < 6)
        for (int c = 0; c < ContextCount; ++c)
            ApplyXRContextDefaults(static_cast<InputContext>(c), profiles[c]);

    // Version 7 removes legacy controller-based NVG toggles. Keep the action
    // available on keyboard/gamepad; only remove OpenXR button/axis entries.
    if (version < 7)
        for (int c = 0; c < ContextCount; ++c)
            RemoveXRBindings(profiles[c], UANightVision);

    // Version 8 moves right A from Action to optics. Rewrite only XR entries,
    // retaining keyboard and physical gamepad bindings for both actions.
    if (version < 8)
        for (int c = 0; c < ContextCount; ++c)
            ApplyXRCombatDefaults(profiles[c]);

    // Version 9 moves reload to right B, reserves right grip for the selected
    // contextual action, and adds right-stick Y map/editor zoom. Rewrite only
    // XR entries so saved keyboard, mouse, and physical gamepad bindings stay.
    if (version < 9)
        for (int c = 0; c < ContextCount; ++c)
        {
            const InputContext ctx = static_cast<InputContext>(c);
            ApplyXRCombatDefaults(profiles[c]);
            if (ctx == InputContext::Map || ctx == InputContext::Editor)
                ApplyXRMapDefaults(profiles[c]);
        }

    // Version 10 maps left Quest Y / Frame D-pad-right to the map and makes
    // right-stick down zoom in. Rewrite only XR bindings, preserving desktop
    // and physical gamepad mappings from the user's saved profiles.
    if (version < 10)
        for (int c = 0; c < ContextCount; ++c)
        {
            const InputContext ctx = static_cast<InputContext>(c);
            ApplyXRMapToggleDefaults(profiles[c]);
            if (ctx == InputContext::Map || ctx == InputContext::Editor)
                ApplyXRMapDefaults(profiles[c]);
        }

    // Version 11 reserves Quest Y / Frame D-pad-right for Map. Move the
    // weapon-toggle default to Quest X (left Primary) so one press has one
    // action on Touch controllers.
    if (version < 11)
        for (int c = 0; c < ContextCount; ++c)
        {
            InputProfile& profile = profiles[c];
            RemoveXRBindings(profile, UAToggleWeapons);
            BindXRButton(profile, UAToggleWeapons, kXRLeft, XRButton::Primary);
        }

    // Version 12 maps horizontal left-stick movement to on-foot strafe and
    // reserves left-stick click as a held run modifier. Keep all non-XR
    // bindings from the user's saved profiles.
    if (version < 12)
        ApplyXRInfantryDefaults(profiles[static_cast<int>(InputContext::Infantry)]);

    return true;
}

bool ContextControlsConfig::Save(const std::string& path) const
{
    ParamFile cfg;
    cfg.Add("contextControlsVersion", kContextControlsVersion);

    UserActionDesc* descs = InputSubsystem::GetUserActionDesc();
    for (int c = 0; c < ContextCount; ++c)
    {
        InputContext ctx = static_cast<InputContext>(c);
        const InputProfile& profile = profiles[c];
        for (int a = 0; a < UAN; ++a)
        {
            const auto& entries = profile.GetBindingEntries(static_cast<UserAction>(a));
            if (entries.empty())
                continue;

            ParamEntry* codes = cfg.AddArray(BindingName(ctx, descs[a]));
            codes->Clear();
            ParamEntry* mods = cfg.AddArray(ModifierName(ctx, descs[a]));
            mods->Clear();
            ParamEntry* scales = cfg.AddArray(ScaleName(ctx, descs[a]));
            scales->Clear();

            for (const InputBinding& binding : entries)
            {
                codes->AddValue(binding.code.toLegacy());
                mods->AddValue(binding.modifier.valid() ? binding.modifier.toLegacy() : -1);
                scales->AddValue(binding.scale);
            }
        }
    }

    return WriteSettingsFile(path, cfg);
}
} // namespace Poseidon
