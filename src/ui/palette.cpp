// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/palette.hpp"

#include "assets/embedded_files.hpp"
#include "config/json_text.hpp"
#include "logging/log.hpp"

#include <array>
#include <charconv>
#include <format>
#include <optional>

namespace rct3::ui
{

    namespace
    {

        /// The colour "#rrggbb" or "#rrggbbaa" names, alpha 255 without its pair; nothing for other text.
        std::optional<Color> read_hex(std::string_view text)
        {
            if ((text.size() != 7 && text.size() != 9) || text[0] != '#')
                return std::nullopt;
            std::array<u8, 4> bytes { 0, 0, 0, 255 };
            for (usize i = 1; i < text.size(); i += 2)
            {
                const char* first = text.data() + i;
                const auto [end, ec] = std::from_chars(first, first + 2, bytes.at(i / 2), 16);
                if (ec != std::errc { } || end != first + 2)
                    return std::nullopt;
            }
            return Color { bytes[0], bytes[1], bytes[2], bytes[3] };
        }

    } // namespace

    std::expected<Palette, std::string> parse_palette(std::string_view json, Palette base)
    {
        const auto root = config::parse_json_object(json);
        if (!root)
            return std::unexpected("not a JSON object");
        for (const auto& [section, group] : root->items())
        {
            if (section == "about")
                continue;
            if (!group.is_object())
                return std::unexpected(std::format("{} is not a group of colours", section));
            for (const auto& [name, entry] : group.items())
            {
                if (name == "about")
                    continue;
                // A name the palette lacks is an error, so a misspelt colour is not quietly left out.
                Color* into = nullptr;
                each_palette_colour(&base, [&](std::string_view s, std::string_view n, Color* c) {
                    if (s == section && n == name)
                        into = c;
                });
                if (into == nullptr)
                    return std::unexpected(std::format("no colour named {}.{}", section, name));
                // Each colour is written { "value": "#rrggbb", "about": ... }, or as the bare text.
                std::optional<Color> colour;
                if (entry.is_string())
                    colour = read_hex(entry.get<std::string>());
                else if (entry.is_object() && entry.contains("value") && entry["value"].is_string())
                    colour = read_hex(entry["value"].get<std::string>());
                if (!colour)
                    return std::unexpected(std::format("{}.{} is not \"#rrggbb\" or \"#rrggbbaa\"", section, name));
                *into = *colour;
            }
        }
        return base;
    }

    const Palette& builtin_palette()
    {
        // Parsed once: the embedded file never changes while the program runs.
        static const Palette palette = [] {
            const auto file = assets::embedded_file("ui/palette.json");
            if (!file)
            {
                logging::logger("ui").error("palette: not built in");
                return Palette { };
            }
            auto parsed = parse_palette(assets::as_text(*file), Palette { });
            if (!parsed)
            {
                logging::logger("ui").error("palette: {}", parsed.error());
                return Palette { };
            }
            return *parsed;
        }();
        return palette;
    }

} // namespace rct3::ui
