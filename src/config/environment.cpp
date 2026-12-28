// SPDX-License-Identifier: GPL-3.0-or-later
#include "config/environment.hpp"

#include "config/flag.hpp"
#include "core/types.hpp"

#include <algorithm>
#include <cstdlib>

namespace rct3::config
{

    namespace
    {

        constexpr std::array<EnvVarInfo, kEnvVarCount> kEnvVars = { {
            { EnvVar::GamePath, "RCT3PP_GAME_PATH", "Root folder of the installed original game (the one that contains gui/ and Style/)" },
            { EnvVar::Validation, "RCT3PP_VALIDATION", "Enable the graphics API's validation layer (1/0)" },
            { EnvVar::FallbackFont, "RCT3PP_FALLBACK_FONT", "TrueType font for characters the game fonts lack (default: the one `./nob fetch` downloads)" },
            { EnvVar::DataFolder, "RCT3PP_DATA", "Folder for the user's configuration, screenshots and music, instead of the default one" },
            { EnvVar::GameSaves, "RCT3PP_GAME_SAVES", "The original game's folder of the player's games (RCT3 in its Documents), when it is not found by itself" },
            { EnvVar::DiscordAppId, "RCT3PP_DISCORD_APP_ID", "The Discord application id the player's activity is shown under, in place of the built-in one (none: Discord shows nothing)" },
            { EnvVar::DataHome, "XDG_DATA_HOME", "Holds rct3pp/, the user's data folder, on Linux and other free systems (default ~/.local/share)", true },
            { EnvVar::ConfigHome, "XDG_CONFIG_HOME", "Holds user-dirs.dirs, which names the user's music folder, on Linux and other free systems (default ~/.config)", true },
            { EnvVar::Home, "HOME", "The user's home folder, for the default data folder", true },
            { EnvVar::AppData, "APPDATA", "Holds rct3pp/, the user's data folder, on Windows", true },
            { EnvVar::LcAll, "LC_ALL", "The locale; picks the interface language when the settings do not", true },
            { EnvVar::LcMessages, "LC_MESSAGES", "The locale for messages, when LC_ALL is not set", true },
            { EnvVar::Lang, "LANG", "The locale, when neither LC_ALL nor LC_MESSAGES is set", true },
            { EnvVar::RuntimeDir, "XDG_RUNTIME_DIR", "Where the Discord client's socket is looked for first, on Linux", true },
            { EnvVar::TempDir, "TMPDIR", "Where the Discord client's socket is looked for when it is not in XDG_RUNTIME_DIR, on Linux", true },
        } };

        // The table is indexed by EnvVar, so its order must follow the enum.
        static_assert([] {
            for (usize i = 0; i < kEnvVars.size(); ++i)
            {
                if (static_cast<usize>(kEnvVars[i].var) != i)
                    return false;
            }
            return true;
        }());

        constexpr usize index(EnvVar var)
        {
            return static_cast<usize>(var);
        }

    } // namespace

    std::span<const EnvVarInfo> env_vars()
    {
        return kEnvVars;
    }

    std::string_view env_name(EnvVar var)
    {
        return index(var) < kEnvVars.size() ? kEnvVars[index(var)].name : std::string_view { };
    }

    Environment Environment::from_process()
    {
        Environment env;
        for (const EnvVarInfo& info : kEnvVars)
        {
            const char* value = std::getenv(std::string(info.name).c_str());
            if (value != nullptr && *value != '\0')
                env.values_[index(info.var)] = value;
        }
        return env;
    }

    Environment Environment::from_values(std::initializer_list<std::pair<EnvVar, std::string_view>> values)
    {
        Environment env;
        for (const auto& [var, value] : values)
        {
            if (index(var) < kEnvVarCount && !value.empty())
                env.values_[index(var)] = std::string(value);
        }
        return env;
    }

    std::optional<std::string_view> Environment::get(EnvVar var) const
    {
        if (index(var) >= kEnvVarCount || !values_[index(var)])
            return std::nullopt;
        return *values_[index(var)];
    }

    std::optional<std::filesystem::path> Environment::path(EnvVar var) const
    {
        const auto value = get(var);
        if (!value)
            return std::nullopt;
        return std::filesystem::path(*value);
    }

    bool Environment::flag(EnvVar var) const
    {
        const auto value = get(var);
        return value && flag_value(*value);
    }

} // namespace rct3::config
