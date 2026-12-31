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
#include <utility>
#include <vector>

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
class RscOptionsPageVRComfortSettings: RscOptionsPageScrollList {};
class RscOptionsPageVRMovementSettings: RscOptionsPageScrollList {};
class RscOptionsPageVRSettingsMenu
{
    controls[]={"NavVRGeneral","NavVRMovement","NavVRComfort","NavVRBack"};
    class NavVRGeneral: OptIdxMenuItem { idc=1120; y=0.280000; text="General"; };
    class NavVRMovement: OptIdxMenuItem { idc=1122; y=0.390000; text="Movement"; };
    class NavVRComfort: OptIdxMenuItem { idc=1121; y=0.500000; text="Comfort"; };
    class NavVRBack: OptIdxMenuItem { idc=1123; y=0.610000; text="Back"; };
};

// Keep the options index at its original eight rows. VR settings opens the
// separate category page above.
class RscOptionsPageIndex
{
    // OFP-VR options index layout v4: the original list has one VR entry.
    controls[]={"NavAudio","NavDisplay","NavGraphics","NavGame","NavControls","NavDifficulty","NavCredits","NavClose"};
};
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

std::vector<std::pair<std::size_t, std::size_t>> FindResourceClassSpans(const std::string& contents,
                                                                         const std::string& className)
{
    std::vector<std::pair<std::size_t, std::size_t>> spans;
    const std::string declaration = "class " + className;
    std::size_t searchFrom = 0;
    while (true)
    {
        const std::size_t declarationStart = contents.find(declaration, searchFrom);
        if (declarationStart == std::string::npos)
            break;

        const std::size_t openBrace = contents.find('{', declarationStart + declaration.size());
        if (openBrace == std::string::npos)
            break;

        std::size_t depth = 0;
        bool quoted = false;
        bool escaped = false;
        bool lineComment = false;
        bool blockComment = false;
        std::size_t end = std::string::npos;
        for (std::size_t i = openBrace; i < contents.size(); ++i)
        {
            const char ch = contents[i];
            const char next = i + 1 < contents.size() ? contents[i + 1] : '\0';
            if (lineComment)
            {
                if (ch == '\n')
                    lineComment = false;
                continue;
            }
            if (blockComment)
            {
                if (ch == '*' && next == '/')
                {
                    blockComment = false;
                    ++i;
                }
                continue;
            }
            if (quoted)
            {
                if (escaped)
                    escaped = false;
                else if (ch == '\\')
                    escaped = true;
                else if (ch == '"')
                    quoted = false;
                continue;
            }
            if (ch == '/' && next == '/')
            {
                lineComment = true;
                ++i;
                continue;
            }
            if (ch == '/' && next == '*')
            {
                blockComment = true;
                ++i;
                continue;
            }
            if (ch == '"')
            {
                quoted = true;
                continue;
            }
            if (ch == '{')
                ++depth;
            else if (ch == '}' && --depth == 0)
            {
                end = i + 1;
                while (end < contents.size() && (contents[end] == ' ' || contents[end] == '\t' ||
                                                  contents[end] == '\r' || contents[end] == '\n'))
                    ++end;
                if (end < contents.size() && contents[end] == ';')
                    ++end;
                break;
            }
        }

        if (end == std::string::npos)
            break;
        spans.emplace_back(declarationStart, end);
        searchFrom = end;
    }
    return spans;
}

bool HasCompleteOptionsIndex(const std::string& block)
{
    // The marker makes an old, structurally complete index eligible for the
    // startup migration to the current row order and spacing.
    if (block.find("OFP-VR options index layout v4") == std::string::npos)
        return false;
    const std::size_t controlsStart = block.find("controls[]");
    if (controlsStart == std::string::npos)
        return false;
    const std::size_t controlsEnd = block.find(';', controlsStart);
    if (controlsEnd == std::string::npos)
        return false;
    const std::string controls = block.substr(controlsStart, controlsEnd - controlsStart);
    return controls.find("NavCredits") != std::string::npos && controls.find("NavClose") != std::string::npos &&
           controls.find("NavVRComfort") == std::string::npos && controls.find("NavVRMovement") == std::string::npos;
}

bool NormalizeOptionsIndexResource(std::string& contents)
{
    const auto spans = FindResourceClassSpans(contents, "RscOptionsPageIndex");
    if (spans.empty())
        return false;

    bool needsCanonicalIndex = spans.size() > 1;
    if (!needsCanonicalIndex)
    {
        const auto [begin, end] = spans.front();
        needsCanonicalIndex = !HasCompleteOptionsIndex(contents.substr(begin, end - begin));
    }
    if (!needsCanonicalIndex)
        return false;

    // Older startup repairs appended a second RscOptionsPageIndex definition
    // or kept the VR category buttons in the top-level list. Keep unrelated
    // HPP content intact and replace only those generated index definitions.
    for (auto it = spans.rbegin(); it != spans.rend(); ++it)
        contents.erase(it->first, it->second - it->first);
    contents += R"VRINDEX(
class RscOptionsPageIndex
{
    // OFP-VR options index layout v4: the original list has one VR entry.
    controls[]={"NavAudio","NavDisplay","NavGraphics","NavGame","NavControls","NavDifficulty","NavCredits","NavClose"};
};
)VRINDEX";
    return true;
}

bool RepairMissingResourceEntries(const std::filesystem::path& path, const std::string& contents)
{
    const bool addPauseButton = contents.find("class ButtonVRSettings") == std::string::npos;
    const bool addSettingsPage = contents.find("class RscOptionsPageVRSettings:") == std::string::npos;
    const bool addComfortPage = contents.find("class RscOptionsPageVRComfortSettings") == std::string::npos;
    const bool addMovementPage = contents.find("class RscOptionsPageVRMovementSettings") == std::string::npos;
    const bool addSettingsMenuPage = contents.find("class RscOptionsPageVRSettingsMenu") == std::string::npos;
    const auto indexSpans = FindResourceClassSpans(contents, "RscOptionsPageIndex");
    const bool normalizeIndex = indexSpans.size() > 1 ||
                                (indexSpans.size() == 1 &&
                                 !HasCompleteOptionsIndex(contents.substr(indexSpans.front().first,
                                                                          indexSpans.front().second -
                                                                              indexSpans.front().first)));
    if (!addPauseButton && !addSettingsPage && !addComfortPage && !addMovementPage && !addSettingsMenuPage &&
        !normalizeIndex)
        return true;

    std::string updated = contents;
    if (addPauseButton)
    {
        updated += R"VRBUTTON(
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
        updated += "\n// Added by OFP-VR because the VR settings page resource was missing.\n"
                   "class RscOptionsPageVRSettings: RscOptionsPageScrollList {};\n";
    if (addComfortPage)
        updated += "\n// Added by OFP-VR for comfort-focused VR options.\n"
                   "class RscOptionsPageVRComfortSettings: RscOptionsPageScrollList {};\n";
    if (addMovementPage)
        updated += "\n// Added by OFP-VR for movement-focused VR options.\n"
                   "class RscOptionsPageVRMovementSettings: RscOptionsPageScrollList {};\n";
    if (addSettingsMenuPage)
        updated += R"VRINDEX(
// Added by OFP-VR to group the VR settings pages behind one options entry.
class RscOptionsPageVRSettingsMenu
{
    controls[]={"NavVRGeneral","NavVRMovement","NavVRComfort","NavVRBack"};
    class NavVRGeneral: OptIdxMenuItem { idc=1120; y=0.280000; text="General"; };
    class NavVRMovement: OptIdxMenuItem { idc=1122; y=0.390000; text="Movement"; };
    class NavVRComfort: OptIdxMenuItem { idc=1121; y=0.500000; text="Comfort"; };
    class NavVRBack: OptIdxMenuItem { idc=1123; y=0.610000; text="Back"; };
};
)VRINDEX";
    NormalizeOptionsIndexResource(updated);

    std::ofstream resource(path, std::ios::binary | std::ios::trunc);
    if (!resource)
    {
        LOG_WARN(Config, "VR settings UI: could not update {}", PathForLog(path));
        return false;
    }
    resource.write(updated.data(), static_cast<std::streamsize>(updated.size()));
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
