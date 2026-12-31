#pragma once

// Options Index — landing screen of the Options shell.
//
// Rows: Audio, Display, Graphics, Game, Controls, Difficulty, Credits / VR
// settings, and Close. VR settings opens a category page in stereo mode.
//
// Resource: RscOptionsPageIndex.  IDC 1101 (Audio), 1102 (Display),
// 1103 (Graphics), 1104 (Game), 1107 (Controls), 1108 (Difficulty),
// 1105 (Credits / VR settings), 1106 (Close).

#include <Poseidon/UI/Options/FlatMenuPage.hpp>


namespace Poseidon
{
class IndexPage : public FlatMenuPage
{
  public:
    explicit IndexPage(int preferredFocusIdc = 1101)
        : FlatMenuPage(kFlatCycle, kFlatCycleSize), m_preferredFocusIdc(preferredFocusIdc)
    {
    }

    const char* TitleText() const override;
    int DefaultFocusIdc() const override { return m_preferredFocusIdc; }
    const char* ResourceClassName() const override { return "RscOptionsPageIndex"; }

    void Mount(OptionsShell& shell) override;
    void OnReshown(OptionsShell& shell) override;

  protected:
    bool OnNav(OptionsShell& shell, int idc) override;

  private:
    // Keyboard arrow-key cycle order — matches the visible row layout in
    // RscOptionsPageIndex's controls[] array.  Entries here drive
    // FlatMenuPage::WrapFocus; rows missing from the cycle are visible
    // but unreachable by keyboard, which is why this needs to stay
    // in sync with the resource bundle when rows are added.
    static constexpr int kFlatCycle[] = {1101, 1102, 1103, 1104, 1107, 1108, 1105, 1106};
    static constexpr int kFlatCycleSize = sizeof(kFlatCycle) / sizeof(kFlatCycle[0]);
    static constexpr int kFlatNoCreditsCycle[] = {1101, 1102, 1103, 1104, 1107, 1108, 1105};
    static constexpr int kFlatNoCreditsCycleSize = sizeof(kFlatNoCreditsCycle) / sizeof(kFlatNoCreditsCycle[0]);
    int m_preferredFocusIdc;
};

} // namespace Poseidon
