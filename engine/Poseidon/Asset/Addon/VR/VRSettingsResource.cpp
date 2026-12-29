#include <Poseidon/Asset/Addon/VR/VRSettingsResource.hpp>

#include <Poseidon/Core/Global.hpp>
#include <Poseidon/Foundation/Common/GamePaths.hpp>
#include <Poseidon/Foundation/Framework/Log.hpp>
#include <Poseidon/Foundation/Strings/RString.hpp>
#include <Poseidon/IO/Filesystem/Utf8Paths.hpp>
#include <Poseidon/IO/ParamFile/ParamFile.hpp>
#include <Poseidon/IO/ParamFileExt.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

namespace Poseidon
{
namespace
{

std::filesystem::path VrSettingsResourcePath()
{
    const std::string& gameDirectory = GamePaths::Instance().GameDir();
    const std::filesystem::path gamePath = FilesystemPathFromUtf8(gameDirectory);
    std::filesystem::path binDir = gamePath / "BIN";
    std::error_code error;
    if (!std::filesystem::exists(binDir, error))
        binDir = gamePath / "bin";
    return binDir / "vr-settings.hpp";
}

std::string PathForLog(const std::filesystem::path& path)
{
    return FilesystemPathToUtf8(path);
}

bool CreateDefaultResource(const std::filesystem::path& path)
{
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error)
    {
        LOG_WARN(Config, "VR settings UI: could not create directory {}: {}", PathForLog(path.parent_path()),
                 error.message());
        return false;
    }

    std::ofstream resource(path, std::ios::binary);
    if (!resource)
    {
        LOG_WARN(Config, "VR settings UI: could not create {}", PathForLog(path));
        return false;
    }

    // Keep this small overlay in its own game-folder HPP so users can change
    // the VR pause button and settings-page resource without editing Resource.bin.
    resource << R"VRRESOURCE(
// Created by OFP-VR when the VR settings UI is first initialized.
// This text resource is merged over Resource.bin at startup; edit this file
// to customize the added VR controls without changing the original binary.
class RscDisplayInterrupt
{
    controls[]={"Background1","Background2","Background3","Title","ButtonOptions","ButtonLoad","ButtonSave","ButtonVRSettings","ButtonRetry","ButtonAbort","ButtonContinue"};
    class ButtonVRSettings: RscActiveMenu
    {
        idc=107;
        x=0.375000;
        y=0.900000;
        w=0.150000;
        h=0.050000;
        text="VR settings";
    };
};

class RscOptionsPageVRSettings: RscOptionsPageScrollList {};
)VRRESOURCE";
    resource.flush();
    if (!resource)
    {
        LOG_WARN(Config, "VR settings UI: failed while writing {}", PathForLog(path));
        return false;
    }
    LOG_INFO(Config, "VR settings UI: created {}", PathForLog(path));
    return true;
}

bool RepairMissingResourceEntries(const std::filesystem::path& path, const std::string& contents)
{
    const bool addPauseButton = contents.find("class ButtonVRSettings") == std::string::npos;
    const bool addSettingsPage = contents.find("class RscOptionsPageVRSettings") == std::string::npos;
    if (!addPauseButton && !addSettingsPage)
        return true;

    std::ofstream resource(path, std::ios::binary | std::ios::app);
    if (!resource)
    {
        LOG_WARN(Config, "VR settings UI: could not update {}", PathForLog(path));
        return false;
    }
    if (addPauseButton)
    {
        resource << R"VRBUTTON(
// Added by OFP-VR because the VR pause button was missing.
class RscDisplayInterrupt
{
    controls[]={"Background1","Background2","Background3","Title","ButtonOptions","ButtonLoad","ButtonSave","ButtonVRSettings","ButtonRetry","ButtonAbort","ButtonContinue"};
    class ButtonVRSettings: RscActiveMenu
    {
        idc=107;
        x=0.375000;
        y=0.900000;
        w=0.150000;
        h=0.050000;
        text="VR settings";
    };
};
)VRBUTTON";
    }
    if (addSettingsPage)
        resource << "\n// Added by OFP-VR because the VR settings page resource was missing.\n"
                    "class RscOptionsPageVRSettings: RscOptionsPageScrollList {};\n";
    resource.flush();
    if (!resource)
    {
        LOG_WARN(Config, "VR settings UI: failed while updating {}", PathForLog(path));
        return false;
    }
    LOG_INFO(Config, "VR settings UI: restored missing resource entries in {}", PathForLog(path));
    return true;
}

class ScopedCurrentDirectory
{
  public:
    bool ChangeTo(const std::filesystem::path& directory)
    {
        std::error_code error;
        m_previous = std::filesystem::current_path(error);
        if (error)
            return false;

        std::filesystem::current_path(directory, error);
        if (error)
            return false;

        m_changed = true;
        return true;
    }

    bool Restore()
    {
        if (!m_changed)
            return true;

        std::error_code error;
        std::filesystem::current_path(m_previous, error);
        if (!error)
            m_changed = false;
        return !error;
    }

    ~ScopedCurrentDirectory()
    {
        if (m_changed)
        {
            std::error_code ignored;
            std::filesystem::current_path(m_previous, ignored);
        }
    }

  private:
    std::filesystem::path m_previous;
    bool m_changed = false;
};

bool ParseResourceFromItsDirectory(ParamFile& target, const std::filesystem::path& path)
{
    // ParamFile resolves #include paths from the current directory. Parse from
    // the resource's own directory so a user-edited HPP can include siblings.
    ScopedCurrentDirectory workingDirectory;
    if (!workingDirectory.ChangeTo(path.parent_path()))
        return false;

    const std::string fileName = PathForLog(path.filename());
    RString fileNameValue(fileName.c_str());
    const bool parsed = target.Parse(fileNameValue) == LSOK;
    return workingDirectory.Restore() && parsed;
}

} // namespace

void MergeVRSettingsResource()
{
    const std::filesystem::path path = VrSettingsResourcePath();
    std::error_code error;
    if (!std::filesystem::exists(path, error))
    {
        if (!CreateDefaultResource(path))
            return;
    }

    std::ifstream existing(path, std::ios::binary);
    if (!existing)
    {
        LOG_WARN(Config, "VR settings UI: could not read {}", PathForLog(path));
        return;
    }
    const std::string contents((std::istreambuf_iterator<char>(existing)), std::istreambuf_iterator<char>());
    if (!RepairMissingResourceEntries(path, contents))
        return;

    ParamFile extra;
    extra.SetBase(&Res);
    if (!ParseResourceFromItsDirectory(extra, path))
    {
        LOG_WARN(Config, "VR settings UI: could not parse {}", PathForLog(path));
        return;
    }

    Res.Update(extra);
    // Update leaves array values' _file aimed at the temporary ParamFile. Keep
    // the merged resource's backing pointer valid after `extra` is destroyed.
    Res.SetFile(&Res);
    LOG_INFO(Config, "VR settings UI resource merged from {}", PathForLog(path));
}

} // namespace Poseidon
