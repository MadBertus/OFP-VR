#pragma once

#include <Poseidon/UI/Options/FlatMenuPage.hpp>

namespace Poseidon
{

/// Category selector shown after choosing VR settings from the options index.
class VRSettingsMenuPage final : public FlatMenuPage
{
  public:
    VRSettingsMenuPage() : FlatMenuPage(kCycle, kCycleSize) {}

    const char* TitleText() const override { return "VR settings"; }
    int DefaultFocusIdc() const override { return kGeneralSettingsIdc; }
    const char* ResourceClassName() const override { return "RscOptionsPageVRSettingsMenu"; }

  protected:
    bool OnNav(OptionsShell& shell, int idc) override;

  private:
    static constexpr int kGeneralSettingsIdc = 1120;
    static constexpr int kMovementSettingsIdc = 1122;
    static constexpr int kComfortSettingsIdc = 1121;
    static constexpr int kBackIdc = 1123;
    static constexpr int kCycle[] = {kGeneralSettingsIdc, kMovementSettingsIdc, kComfortSettingsIdc, kBackIdc};
    static constexpr int kCycleSize = sizeof(kCycle) / sizeof(kCycle[0]);
};

} // namespace Poseidon
