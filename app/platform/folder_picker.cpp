// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/folder_picker.hpp"

#ifdef _WIN32
    #define WIN32_LEAN_AND_MEAN
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <shobjidl.h>
    #include <windows.h>
#else
    #include "core/types.hpp"

    #include <array>
    #include <cstdio>
    #include <format>
    #include <sys/wait.h>
#endif

namespace rct3::platform
{

#ifdef _WIN32
    std::expected<std::optional<std::filesystem::path>, std::string> pick_folder(const std::string* title)
    {
        // The dialog is a COM object, made on the thread that shows it.
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        IFileOpenDialog* dialog = nullptr;
        std::expected<std::optional<std::filesystem::path>, std::string> result = std::nullopt;
        if (FAILED(CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
            result = std::unexpected(std::string("the system's folder dialog cannot be opened"));
        else
        {
            DWORD options = 0;
            dialog->GetOptions(&options);
            dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
            const std::wstring wide = std::filesystem::path(std::u8string(title->begin(), title->end())).wstring();
            dialog->SetTitle(wide.c_str());
            IShellItem* item = nullptr;
            if (SUCCEEDED(dialog->Show(nullptr)) && SUCCEEDED(dialog->GetResult(&item)))
            {
                PWSTR chosen = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &chosen)))
                {
                    result = std::filesystem::path(chosen);
                    CoTaskMemFree(chosen);
                }
                item->Release();
            }
            dialog->Release();
        }
        if (SUCCEEDED(com))
            CoUninitialize();
        return result;
    }
#else
    std::expected<std::optional<std::filesystem::path>, std::string> pick_folder(const std::string* title)
    {
        // shortcut: the desktop's dialog through the programs GNOME and KDE ship (zenity goes through the desktop
        // portal where GTK is set to); talk to the portal over D-Bus ourselves if players lack both.
        std::string quoted = "'";
        for (const char c : *title)
            quoted += c == '\'' ? std::string("'\\''") : std::string(1, c);
        quoted += "'";
        const std::array commands = { std::format("zenity --file-selection --directory --title={} 2>/dev/null", quoted), std::format("kdialog --getexistingdirectory . --title {} 2>/dev/null", quoted) };
        for (const std::string& command : commands)
        {
            std::FILE* pipe = popen(command.c_str(), "r"); // c-api
            if (pipe == nullptr)
                continue;
            std::string out;
            std::array<char, 512> chunk { };
            for (usize n; (n = std::fread(chunk.data(), 1, chunk.size(), pipe)) > 0;)
                out.append(chunk.data(), n);
            const int status = pclose(pipe);    // c-api
            constexpr i32 kShellNotFound = 127; ///< What the shell exits with when it has no such program
            if (status == -1 || !WIFEXITED(status) || WEXITSTATUS(status) == kShellNotFound)
                continue;
            while (!out.empty() && (out.back() == '\n' || out.back() == '\r'))
                out.pop_back();
            if (WEXITSTATUS(status) != 0 || out.empty())
                return std::nullopt; // Cancelled
            return std::filesystem::path(out);
        }
        return std::unexpected(std::string("no folder dialog found (zenity or kdialog); type the folder's path instead"));
    }
#endif

} // namespace rct3::platform
