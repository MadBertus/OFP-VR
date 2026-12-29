#include <Poseidon/UI/Options/OptionsShell.hpp>
#include <Poseidon/UI/Options/IndexPage.hpp>
#include <Poseidon/UI/Options/NotebookTheme.hpp>
#include <Poseidon/UI/Options/VRSettingsPage.hpp>

#include <Poseidon/Core/Config/UserConfig.hpp>
#include <Poseidon/Core/Global.hpp>
#include <Poseidon/Core/resincl.hpp>
#include <Poseidon/World/World.hpp>

#include <Poseidon/UI/Locale/Stringtable/Stringtable.hpp>

#include <SDL3/SDL_keycode.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>
#include <Poseidon/Foundation/Strings/RString.hpp>

// Defined at global scope in World/World.cpp.  Avoid pulling in
// optionsUICommon.hpp / displayUI.hpp here, which would drag in the
// whole display-tree and break this TU's lighter-weight build.
void ShowCinemaBorder(bool show);

namespace Poseidon
{
void StartRandomCutscene(RString);
}

namespace Poseidon
{

OptionsShell::OptionsShell(ControlsContainer* parent, bool enableSimulation, bool credits)
    : OptionsShell(parent, enableSimulation, credits, std::make_unique<IndexPage>())
{
}

OptionsShell::OptionsShell(ControlsContainer* parent, bool enableSimulation, bool credits,
                           std::unique_ptr<OptionsPage> initialPage)
    : Display(parent), _credits(credits)
{
    _enableSimulation = enableSimulation;
    Load("RscOptionsShell");
    PushPage(initialPage ? std::move(initialPage) : std::make_unique<IndexPage>());
    _langUiCbToken = RegisterLanguageChangedCallback(
        [this]()
        {
            if (auto* page = TopPage())
                page->OnReshown(*this);
            RefreshTitle();
        });
}

OptionsShell::OptionsShell(ControlsContainer* parent) : OptionsShell(parent, true, true) {}

OptionsShell::~OptionsShell()
{
    TeardownShell();
}

ControlObjectContainer* OptionsShell::GetNotebook()
{
    return dynamic_cast<ControlObjectContainer*>(GetCtrl(105));
}

bool OptionsShell::FocusNotebookCtrl(int idc)
{
    auto* notebook = GetNotebook();
    if (notebook)
    {
        IControl* ctrl = notebook->GetCtrl(idc);
        if (!ctrl || !ctrl->IsVisible() || !ctrl->IsEnabled())
            return false;
        FocusCtrl(idc);
        return GetFocusedNotebookIdc() == idc;
    }

    for (int mountedIdc : m_debugNotebookIdcs)
    {
        if (mountedIdc == idc)
        {
            _debugFocusedNotebookIdc = idc;
            return true;
        }
    }
    return false;
}

int OptionsShell::GetFocusedNotebookIdc()
{
    auto* notebook = GetNotebook();
    return notebook ? notebook->GetFocusedIdc() : _debugFocusedNotebookIdc;
}

void OptionsShell::DebugSetNotebookMountedIdcs(std::initializer_list<int> idcs)
{
    m_debugNotebookIdcs.assign(idcs.begin(), idcs.end());
    if (_debugFocusedNotebookIdc >= 0)
    {
        bool stillMounted = false;
        for (int mountedIdc : m_debugNotebookIdcs)
        {
            if (mountedIdc == _debugFocusedNotebookIdc)
            {
                stillMounted = true;
                break;
            }
        }
        if (!stillMounted)
            _debugFocusedNotebookIdc = -1;
    }
}

void OptionsShell::DebugClearNotebookMountedIdcs()
{
    m_debugNotebookIdcs.clear();
    _debugFocusedNotebookIdc = -1;
}

void OptionsShell::RefreshTitle()
{
    const char* text = LocalizeString("STR_DISP_OPTIONS_TITLE");
    if (auto* page = TopNonModalPage())
        text = page->TitleText();
    if (auto* t = dynamic_cast<CStatic*>(GetCtrl(100)))
        t->SetText(RString(text));
}

void OptionsShell::PushPage(std::unique_ptr<OptionsPage> page)
{
    if (!page)
        return;
    // Hide the underlying page's controls regardless of modal-ness.
    // For non-modal transitions, this is the obvious "the new page
    // takes the screen" behaviour.  For modals it also matters: modal
    // buttons share the notebook surface with the underlying page's
    // transparent click overlays (slot Hover / chevron / bar zones),
    // and overlapping rows otherwise win the hit-test in declaration
    // order — which is why clicking a modal button sometimes only
    // hovers/highlights it but doesn't activate (the click resolved
    // to the underlying slot's overlay, never reached the modal IDC).
    // Hiding makes click dispatch unambiguous and matches the semantic
    // that a modal owns input.  The visible modal panel is opaque so
    // the user still sees a frame and label; the laptop chrome and
    // scene around it stay visible because they're not part of the
    // page's mounted controls.
    if (auto* prev = TopPage())
        ShowPageControls(prev, false);

    OptionsPage* p = page.get();
    m_stack.push_back(std::move(page));
    p->Mount(*this);
    ApplyNotebookTheme(p);
    int focusIdc = p->DefaultFocusIdc();
    if (focusIdc >= 0)
        FocusNotebookCtrl(focusIdc);
    p->OnReshown(*this);
    RefreshTitle();
}

void OptionsShell::PopPage()
{
    if (m_stack.empty())
    {
        BeginCloseAnim(IDC_CANCEL);
        return;
    }
    auto top = std::move(m_stack.back());
    m_stack.pop_back();
    top->Unmount(*this);
    top.reset();

    // PushPage hides the previous page's controls in all cases (modal
    // or not — see comment there).  Symmetric re-show on pop.
    if (auto* now = TopPage())
    {
        ShowPageControls(now, true);
        // Default focus first, OnReshown last — the latter is the place
        // pages override focus to remember per-page state (e.g.
        // FlatMenuPage's last-nav-idc memory).  Without this order the
        // default would trample the remembered focus.
        int focusIdc = now->DefaultFocusIdc();
        if (focusIdc >= 0)
            FocusNotebookCtrl(focusIdc);
        now->OnReshown(*this);
        RefreshTitle();
    }
    else
    {
        BeginCloseAnim(IDC_CANCEL);
    }
}

OptionsPage* OptionsShell::TopPage()
{
    return m_stack.empty() ? nullptr : m_stack.back().get();
}

OptionsPage* OptionsShell::TopNonModalPage()
{
    for (auto it = m_stack.rbegin(); it != m_stack.rend(); ++it)
    {
        if (!(*it)->IsModal())
            return it->get();
    }
    return nullptr;
}

void OptionsShell::ShowPageControls(OptionsPage* page, bool show)
{
    if (!page)
        return;
    auto* nb = GetNotebook();
    if (!nb)
        return;
    for (int idc : page->MountedIdcs())
    {
        if (auto* c = nb->GetCtrl(idc))
            c->ShowCtrl(show);
    }
    if (show)
        ApplyNotebookTheme(page);
}

void OptionsShell::ApplyNotebookTheme(OptionsPage* page)
{
    if (!page)
        return;
    auto* nb = GetNotebook();
    if (!nb)
        return;

    PackedColor textColor;
    bool hasTextColor = NotebookTheme::ResourceColor("RscObjNotebookText", "color", textColor);
    PackedColor buttonColor;
    bool hasButtonColor = NotebookTheme::ResourceColor("RscObjNotebookButton", "color", buttonColor);
    PackedColor buttonActiveColor;
    bool hasButtonActiveColor = NotebookTheme::ResourceColor("RscObjNotebookButton", "colorActive", buttonActiveColor);

    for (int idc : page->MountedIdcs())
    {
        IControl* c = nb->GetCtrl(idc);
        if (auto* active = dynamic_cast<C3DActiveText*>(c))
        {
            if (hasButtonColor)
            {
                active->SetColor(buttonColor);
                PackedColor focusBg = active->GetFocusBgColor();
                if (focusBg.A8() > 0)
                    active->SetFocusBgColor(NotebookTheme::ApplyRgbKeepingAlpha(focusBg, buttonColor));
            }
            if (hasButtonActiveColor)
                active->SetActiveColor(buttonActiveColor);
        }
        else if (auto* text = dynamic_cast<C3DStatic*>(c))
        {
            if (hasTextColor)
                text->SetColor(textColor);
        }
    }
}

void OptionsShell::TeardownShell()
{
    if (_langUiCbToken >= 0)
    {
        UnregisterLanguageChangedCallback(_langUiCbToken);
        _langUiCbToken = -1;
    }
    while (!m_stack.empty())
    {
        auto top = std::move(m_stack.back());
        m_stack.pop_back();
        top->Unmount(*this);
        top.reset();
    }
    DebugClearNotebookMountedIdcs();
}

Control* OptionsShell::OnCreateCtrl(int type, int idc, const ParamEntry& cls)
{
    if (auto* page = TopPage())
    {
        if (Control* ctrl = page->OnCreateControl(*this, type, idc, cls))
            return ctrl;
    }
    return Display::OnCreateCtrl(type, idc, cls);
}

void OptionsShell::OnButtonClicked(int idc)
{
    if (auto* page = TopPage())
    {
        if (page->OnButtonClicked(*this, idc))
            return;
    }
    // Intercept the dialog-exit IDCs the base ControlsContainer would
    // turn into an immediate Exit(idc).  Defer the Exit until the
    // notebook close animation has finished — see BeginCloseAnim.
    if (idc == IDC_OK || idc == IDC_CANCEL)
    {
        BeginCloseAnim(idc);
        return;
    }
    Display::OnButtonClicked(idc);
}

void OptionsShell::BeginCloseAnim(int exitIdc)
{
    // If we're already mid-close (defensive — could happen if a page
    // forwards a second Cancel during the animation), don't restart it.
    if (_exitWhenClose >= 0)
        return;
    auto* nb = dynamic_cast<ControlObjectContainerAnim*>(GetCtrl(IDC_OPTIONS_NOTEBOOK));
    if (!nb)
    {
        // No notebook (or it's the non-animated container variant).
        // Fall back to immediate exit so Cancel still closes the screen.
        Exit(exitIdc);
        return;
    }
    _exitWhenClose = exitIdc;
    nb->Close();
}

void OptionsShell::OnCtrlClosed(int idc)
{
    if (idc == IDC_OPTIONS_NOTEBOOK)
    {
        Exit(_exitWhenClose);
        return;
    }
    Display::OnCtrlClosed(idc);
}

void OptionsShell::OnChildDestroyed(int idd, int exit)
{
    Display::OnChildDestroyed(idd, exit);

    // Mirror DisplayOptions::OnChildDestroyed: when the credits
    // cutscene's DisplayIntro tears down, drop the credits world and
    // restart the main-menu background cutscene.  Without this the
    // credits world map (with its right-side panel overlay) stays mounted
    // behind the laptop after Esc.
    if (idd == IDD_INTRO)
    {
        GWorld->DestroyMap(IDC_OK);
        ::ShowCinemaBorder(true);
        Poseidon::StartRandomCutscene(Glob.header.worldname);
    }
}

bool OptionsShell::OnKeyDown(unsigned nChar, unsigned nRepCnt, unsigned nFlags)
{
    if (auto* page = TopPage())
    {
        if (page->OnKeyDown(*this, nChar))
            return true;
    }
    return Display::OnKeyDown(nChar, nRepCnt, nFlags);
}

bool OptionsShell::DoControllerUiAction(ControllerUiAction action)
{
    // Y (Delete) clears the focused binding, reusing the keyboard clear path.
    // Only the bindings list advertises CtrlDelete, so this is dispatched there.
    if (action == ControllerUiAction::Delete)
    {
        if (auto* page = TopPage())
            return page->OnKeyDown(*this, SDLK_DELETE);
        return false;
    }
    return Display::DoControllerUiAction(action);
}

ControllerUiScene OptionsShell::GetControllerUiScene() const
{
    if (m_stack.empty())
        return Display::GetControllerUiScene();
    return m_stack.back()->GetControllerUiScene();
}

void OptionsShell::OnSimulate(EntityAI* vehicle)
{
    // Page first so scroll-list pages can drain the cursor wheel
    // before Display::OnSimulate forwards it to the notebook (whose
    // OnMouseZChanged would otherwise dolly the camera).
    if (auto* page = TopPage())
        page->OnSimulate(*this);
    Display::OnSimulate(vehicle);
}

void OptionsShell::Destroy()
{
    TeardownShell();
    Display::Destroy();
    // In production the shell is a child of the main menu (or in-game
    // Interrupt display) — Display::Destroy returns control to the
    // parent.  Esc / Close click route through Exit(IDC_CANCEL) →
    // Destroy → here, which is what DisplayOptions does.
}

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
}

const char* VRSettingsPage::TitleText() const
{
    return "VR settings";
}

void VRSettingsPage::OnReshown(OptionsShell& shell)
{
    m_provider.SetCloseTexts(LocalizeString("STR_DISP_CLOSE"),
                             LocalizeString("STR_DISP_MAIN_OPT_CLOSE_DESC"));
    ScrollListPage::OnReshown(shell);
}

const char* VRSettingsPage::SettingsProvider::RowLabel(int row) const
{
    static constexpr const char* labels[] = {
        "Movement", "Turning", "Smooth turn speed", "Snap turn angle", "Smooth crouch",
        "Movement vignette", "Eye rendering", "UI distance", "Fixed foveation", "VR FPS logging",
        "Desktop mirror", "Desktop mirror eye", "Capture eye screenshots",
        "Right ctrl pitch offset", "Right ctrl yaw offset", "Right ctrl roll offset", "Black transitions",
        "Irons/scope aim", "Left stick deadzone", "Right stick deadzone"};
    return row >= 0 && row < 20 ? labels[row] : "";
}

const char* VRSettingsPage::SettingsProvider::RowDescription(int row) const
{
    static constexpr const char* descriptions[] = {
        "Smooth movement by default, or collision-checked teleport with the left stick.",
        "Choose smooth rotation or snap turns on the right stick.",
        "Smooth right-stick turning speed in degrees per second, from 30 to 240.",
        "Degrees rotated for each snap turn when snap turning is selected.",
        "Use the right stick click and vertical movement to smoothly adjust headset height from 0.2 to 2.2 m.",
        "Radial edge vignette scales with movement; 100% covers about 60% of the eye at full movement.",
        "Render separate views for both eyes or one centered view.",
        "Distance in meters for the head-locked game UI.",
        "Use centered fixed foveation when supported by the headset.",
        "Write periodic VR frame-rate readings to the game log.",
        "Show an OpenXR eye view in the desktop window.",
        "Choose which eye is shown in the desktop window.",
        "Capture both eye images after entering VR.",
        "Pitch offset in degrees from the default right-hand calibration; zero keeps the current calibration.",
        "Yaw offset in degrees from the default right-hand calibration; zero keeps the current calibration.",
        "Roll offset in degrees from the default right-hand calibration; zero keeps the current calibration.",
        "Briefly fade to black during snap turns and after choosing a teleport destination.",
        "Right hand moves and scales the sight overlay toward the barrel, or the head keeps it centered and aligns the barrel.",
        "Radial deadzone for left thumbstick input, from 0% to 99% in 1% steps.",
        "Radial deadzone for right thumbstick input, from 0% to 99% in 1% steps."};
    return row >= 0 && row < 20 ? descriptions[row] : "";
}

OptionsScrollList::RowDef VRSettingsPage::SettingsProvider::RowFor(int row) const
{
    switch (row)
    {
        case 0: return {501, kVrSmoothTeleport, 2};
        case 1: return {511, kVrSmoothSnap, 2};
        case 2: return {521, nullptr, -1};
        case 3: return {531, nullptr, -1};
        case 4: return {541, kVrOffOn, 2};
        case 5: return {551, nullptr, -1};
        case 6: return {561, kVrStereoMono, 2};
        case 7: return {571, nullptr, -1};
        case 8: return {581, kVrOffOn, 2};
        case 9: return {591, kVrOffOn, 2};
        case 10: return {601, kVrOffOn, 2};
        case 11: return {611, kVrLeftRight, 2};
        case 12: return {621, kVrOffOn, 2};
        case 13: return {631, nullptr, -1};
        case 14: return {641, nullptr, -1};
        case 15: return {651, nullptr, -1};
        case 16: return {661, kVrOffOn, 2};
        case 17: return {671, kVrOpticsAim, 2};
        case 18: return {681, nullptr, -1};
        case 19: return {691, nullptr, -1};
        default: return {-1, nullptr, 0};
    }
}

int VRSettingsPage::SettingsProvider::RowValue(int row) const
{
    const UserConfig& cfg = USER_CONFIG;
    switch (row)
    {
        case 0: return cfg.vrTeleportMovement ? 1 : 0;
        case 1: return cfg.vrTurnMode;
        case 2: return DegreeToSlider(cfg.vrSmoothTurnSpeedDegreesPerSecond, 30.0f, 240.0f);
        case 3: return DegreeToSlider(cfg.vrSnapTurnAngleDegrees, 15.0f, 90.0f);
        case 4: return cfg.vrHeadHeightControl ? 1 : 0;
        case 5: return std::clamp(static_cast<int>(std::lround(cfg.vrVignetteIntensity * 100.0f)), 0, 100);
        case 6: return cfg.vrMonoscopic ? 1 : 0;
        case 7:
            return std::clamp(static_cast<int>(std::lround((cfg.vrHudDistanceMeters - 2.0f) / 18.0f * 100.0f)),
                              0, 100);
        case 8: return cfg.vrFixedFoveation ? 1 : 0;
        case 9: return cfg.vrLogFps ? 1 : 0;
        case 10: return cfg.vrMirrorEnabled ? 1 : 0;
        case 11: return cfg.vrMirrorEye;
        case 12: return cfg.vrCaptureEyeScreenshots ? 1 : 0;
        case 13: return DegreeToSlider(cfg.vrRightControllerPitchDegrees, -180.0f, 180.0f);
        case 14: return DegreeToSlider(cfg.vrRightControllerYawDegrees, -180.0f, 180.0f);
        case 15: return DegreeToSlider(cfg.vrRightControllerRollDegrees, -180.0f, 180.0f);
        case 16: return cfg.vrTransitionFrames ? 1 : 0;
        case 17: return cfg.vrOpticsAimMode;
        case 18: return std::clamp(cfg.vrLeftThumbstickDeadzonePercent, 0, 99);
        case 19: return std::clamp(cfg.vrRightThumbstickDeadzonePercent, 0, 99);
        default: return 0;
    }
}

void VRSettingsPage::SettingsProvider::SetRowValue(int row, int value)
{
    UserConfig& cfg = USER_CONFIG;
    switch (row)
    {
        case 0: cfg.vrTeleportMovement = value != 0; break;
        case 1: cfg.vrTurnMode = std::clamp(value, 0, 1); break;
        case 2: cfg.vrSmoothTurnSpeedDegreesPerSecond = SliderToDegree(value, 30.0f, 240.0f); break;
        case 3: cfg.vrSnapTurnAngleDegrees = SliderToDegree(value, 15.0f, 90.0f); break;
        case 4: cfg.vrHeadHeightControl = value != 0; break;
        case 5: cfg.vrVignetteIntensity = std::clamp(value, 0, 100) / 100.0f; break;
        case 6: cfg.vrMonoscopic = value != 0; break;
        case 7:
        {
            const int stepped = std::clamp(static_cast<int>(std::lround(value / 5.0)) * 5, 0, 100);
            cfg.vrHudDistanceMeters = 2.0f + (stepped / 100.0f) * 18.0f;
            break;
        }
        case 8: cfg.vrFixedFoveation = value != 0; break;
        case 9: cfg.vrLogFps = value != 0; break;
        case 10: cfg.vrMirrorEnabled = value != 0; break;
        case 11: cfg.vrMirrorEye = std::clamp(value, 0, 1); break;
        case 12: cfg.vrCaptureEyeScreenshots = value != 0; break;
        case 13: cfg.vrRightControllerPitchDegrees = SliderToDegree(value, -180.0f, 180.0f); break;
        case 14: cfg.vrRightControllerYawDegrees = SliderToDegree(value, -180.0f, 180.0f); break;
        case 15: cfg.vrRightControllerRollDegrees = SliderToDegree(value, -180.0f, 180.0f); break;
        case 16: cfg.vrTransitionFrames = value != 0; break;
        case 17: cfg.vrOpticsAimMode = std::clamp(value, 0, 1); break;
        case 18: cfg.vrLeftThumbstickDeadzonePercent = std::clamp(value, 0, 99); break;
        case 19: cfg.vrRightThumbstickDeadzonePercent = std::clamp(value, 0, 99); break;
        default: return;
    }
    cfg.SaveVRSettings();
}

OptionsScrollList::Kind VRSettingsPage::SettingsProvider::RowKind(int row) const
{
    if (row == 2 || row == 3 || row == 5 || row == 7 || (row >= 13 && row <= 15) || row == 18 || row == 19)
        return OptionsScrollList::KindSlider;
    if (row == 0 || row == 1 || row == 6 || row == 11 || row == 17)
        return OptionsScrollList::KindStepper;
    return OptionsScrollList::KindBoolean;
}

const char* VRSettingsPage::SettingsProvider::SliderValueText(int row) const
{
    char text[32]{};
    int textSlot = -1;
    if (row == 5)
    {
        std::snprintf(text, sizeof(text), "%d%%", RowValue(row));
        textSlot = 0;
    }
    else if (row == 7)
    {
        std::snprintf(text, sizeof(text), "%.1f m", USER_CONFIG.vrHudDistanceMeters);
        textSlot = 1;
    }
    else if (row >= 13 && row <= 15)
    {
        const float value = row == 13 ? USER_CONFIG.vrRightControllerPitchDegrees
                           : row == 14 ? USER_CONFIG.vrRightControllerYawDegrees
                                       : USER_CONFIG.vrRightControllerRollDegrees;
        std::snprintf(text, sizeof(text), "%+.0f deg", value);
        textSlot = row - 11;
    }
    else if (row == 3)
    {
        std::snprintf(text, sizeof(text), "%.0f deg", USER_CONFIG.vrSnapTurnAngleDegrees);
    }
    else if (row == 2)
    {
        std::snprintf(text, sizeof(text), "%.0f deg/s", USER_CONFIG.vrSmoothTurnSpeedDegreesPerSecond);
    }
    else if (row == 18 || row == 19)
    {
        std::snprintf(text, sizeof(text), "%d%%", RowValue(row));
        textSlot = row - 11;
    }
    else
        return nullptr;
    if (row == 3)
        textSlot = 5;
    else if (row == 2)
        textSlot = 6;
    m_sliderText[textSlot] = text;
    return m_sliderText[textSlot].c_str();
}

} // namespace Poseidon
