#include <Poseidon/UI/Options/VR/VRSettingsMenuPage.hpp>

#include <Poseidon/UI/Options/OptionsShell.hpp>
#include <Poseidon/UI/Options/VR/VRSettingsPage.hpp>

#include <memory>

namespace Poseidon
{

bool VRSettingsMenuPage::OnNav(OptionsShell& shell, int idc)
{
    switch (idc)
    {
        case kGeneralSettingsIdc:
            shell.PushPage(std::make_unique<VRSettingsPage>());
            return true;
        case kMovementSettingsIdc:
            shell.PushPage(std::make_unique<VRMovementSettingsPage>());
            return true;
        case kComfortSettingsIdc:
            shell.PushPage(std::make_unique<VRComfortSettingsPage>());
            return true;
        default:
            return false;
    }
}

} // namespace Poseidon
