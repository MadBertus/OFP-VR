#pragma once

#include <Poseidon/UI/Options/ScrollListPage.hpp>

#include <array>
#include <string>

namespace Poseidon
{

/// In-game OpenXR options, stored separately from the player's profile in
/// <game folder>/vr.cfg.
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
        int RowCount() const override { return 20; }
        const char* RowLabel(int row) const override;
        const char* RowDescription(int row) const override;
        OptionsScrollList::RowDef RowFor(int row) const override;
        int RowValue(int row) const override;
        void SetRowValue(int row, int value) override;
        OptionsScrollList::Kind RowKind(int row) const override;
        const char* SliderValueText(int row) const override;
        int SliderStep(int row) const override { return row == 18 || row == 19 ? 1 : 5; }

    private:
        mutable std::array<std::string, 9> m_sliderText;
    };

    SettingsProvider m_settings;
    OptionsScrollList::WithCloseRow m_provider{m_settings};
};

} // namespace Poseidon
