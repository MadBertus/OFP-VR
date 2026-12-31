#pragma once

#include <Poseidon/UI/Options/ScrollListPage.hpp>

#include <array>
#include <string>

namespace Poseidon
{

/// OpenXR settings page. Values are persisted in <game folder>/vr.cfg.
class VRSettingsPage : public ScrollListPage
{
  public:
    enum class Group
    {
        General,
        Comfort,
        Movement,
    };

    explicit VRSettingsPage(Group group = Group::General);
    const char* TitleText() const override;
    const char* ResourceClassName() const override
    {
        switch (m_group)
        {
            case Group::Comfort:
                return "RscOptionsPageVRComfortSettings";
            case Group::Movement:
                return "RscOptionsPageVRMovementSettings";
            default:
                return "RscOptionsPageVRSettings";
        }
    }
    ControllerUiScene GetControllerUiScene() const override { return MenuControllerScene(); }
    void OnReshown(OptionsShell& shell) override;

  protected:
    OptionsScrollList::Provider& ProviderRef() override { return m_provider; }

  private:
    class SettingsProvider : public OptionsScrollList::Provider
    {
      public:
        explicit SettingsProvider(Group group) : m_group(group) {}

        // Logical setting IDs map to the shared resource controls. SettingForRow
        // selects the subset displayed by each settings page.
        enum Row : int
        {
            Movement,
            Turning,
            SmoothTurnSpeed,
            SnapTurnAngle,
            SmoothCrouch,
            MovementVignette,
            VignetteSensitivity,
            EyeRendering,
            UiDistance,
            FixedFoveation,
            FpsLogging,
            DesktopMirror,
            DesktopMirrorEye,
            DebugScreenshots,
            RightControllerPitch,
            RightControllerYaw,
            RightControllerRoll,
            BlackTransitions,
            DominantEye,
            LeftStickDeadzone,
            RightStickDeadzone,
            HeightCalibration,
            FovMode,
            Count,
        };

        int RowCount() const override;
        const char* RowLabel(int row) const override;
        const char* RowDescription(int row) const override;
        OptionsScrollList::RowDef RowFor(int row) const override;
        int RowValue(int row) const override;
        void SetRowValue(int row, int value) override;
        OptionsScrollList::Kind RowKind(int row) const override;
        const char* SliderValueText(int row) const override;
        int SliderStep(int row) const override;

      private:
        int SettingForRow(int row) const;

        Group m_group;
        mutable std::array<std::string, 10> m_sliderText;
    };

    Group m_group;
    SettingsProvider m_settings;
    OptionsScrollList::WithCloseRow m_provider{m_settings};
};

class VRComfortSettingsPage final : public VRSettingsPage
{
  public:
    VRComfortSettingsPage() : VRSettingsPage(Group::Comfort) {}
};

class VRMovementSettingsPage final : public VRSettingsPage
{
  public:
    VRMovementSettingsPage() : VRSettingsPage(Group::Movement) {}
};

} // namespace Poseidon
