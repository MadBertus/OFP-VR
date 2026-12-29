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
    const char* TitleText() const override;
    const char* ResourceClassName() const override { return "RscOptionsPageVRSettings"; }
    ControllerUiScene GetControllerUiScene() const override { return MenuControllerScene(); }
    void OnReshown(OptionsShell& shell) override;

  protected:
    OptionsScrollList::Provider& ProviderRef() override { return m_provider; }

  private:
    class SettingsProvider : public OptionsScrollList::Provider
    {
      public:
        // Keep this order aligned with the visible VR settings list and its
        // resource row IDs. The names replace fragile numeric row literals in
        // the settings provider implementation.
        enum Row : int
        {
            Movement,
            Turning,
            SmoothTurnSpeed,
            SnapTurnAngle,
            SmoothCrouch,
            MovementVignette,
            EyeRendering,
            UiDistance,
            FixedFoveation,
            FpsLogging,
            DesktopMirror,
            DesktopMirrorEye,
            CaptureEyeScreenshots,
            RightControllerPitch,
            RightControllerYaw,
            RightControllerRoll,
            BlackTransitions,
            OpticsAim,
            LeftStickDeadzone,
            RightStickDeadzone,
            HeightCalibration,
            Count,
        };

        int RowCount() const override { return Count; }
        const char* RowLabel(int row) const override;
        const char* RowDescription(int row) const override;
        OptionsScrollList::RowDef RowFor(int row) const override;
        int RowValue(int row) const override;
        void SetRowValue(int row, int value) override;
        OptionsScrollList::Kind RowKind(int row) const override;
        const char* SliderValueText(int row) const override;
        int SliderStep(int row) const override;

      private:
        mutable std::array<std::string, 10> m_sliderText;
    };

    SettingsProvider m_settings;
    OptionsScrollList::WithCloseRow m_provider{m_settings};
};

} // namespace Poseidon
