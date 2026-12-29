// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/layout.hpp"

#include "assets/embedded_files.hpp"
#include "config/json_text.hpp"
#include "core/types.hpp"
#include "logging/log.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace rct3::ui
{

    std::expected<InterfaceLayout, std::string> parse_layout(std::string_view json, InterfaceLayout base)
    {
        using namespace screens::park_view;
        constexpr std::string_view kGap = "gap";
        constexpr f32 kGapSteps = 0.5f;

        const auto root = config::parse_json_object(json);
        if (!root)
            return std::unexpected("not a JSON object");
        for (const auto& [section, part] : root->items())
        {
            if (section == "about")
                continue;
            // A name the layout lacks is an error, so a misspelt one is not quietly left out.
            if (section != "tool_row" && section != "loading")
                return std::unexpected(std::format("no part named {}", section));
            if (!part.is_object())
                return std::unexpected(std::format("{} is not a group of settings", section));
            for (const auto& [name, value] : part.items())
            {
                if (name == "about")
                    continue;
                if (section == "loading")
                {
                    f32* into = nullptr;
                    screens::loading_screen::each_measure(&base.loading, [&](std::string_view n, f32* measure) {
                        if (n == name)
                            into = measure;
                    });
                    if (into == nullptr)
                        return std::unexpected(std::format("no setting named {}.{}", section, name));
                    // Each measure is written { "value": 16, "about": ... }, or as the bare number.
                    const config::Json* number = &value;
                    if (value.is_object() && value.contains("value"))
                        number = &value["value"];
                    if (!number->is_number() || !(number->get<f32>() >= 0) || !std::isfinite(number->get<f32>()))
                        return std::unexpected(std::format("{}.{} is not a number of 0 or more", section, name));
                    *into = number->get<f32>();
                }
                else if (name == "edge")
                {
                    if (value == "bottom")
                        base.tool_row.edge = ToolRowEdge::Bottom;
                    else if (value == "left")
                        base.tool_row.edge = ToolRowEdge::Left;
                    else
                        return std::unexpected("tool_row.edge is not \"bottom\" or \"left\"");
                }
                else if (name == "buttons")
                {
                    if (!value.is_array())
                        return std::unexpected("tool_row.buttons is not a list of names");
                    ToolRowLayout row { .edge = base.tool_row.edge };
                    std::array<bool, kParkToolCount> listed { };
                    usize count = 0;
                    f32 gap = 0;
                    for (const auto& entry : value)
                    {
                        if (!entry.is_string())
                            return std::unexpected("tool_row.buttons is not a list of names");
                        const std::string& button = entry.get_ref<const std::string&>();
                        if (button == kGap)
                        {
                            gap += kGapSteps;
                            continue;
                        }
                        const auto found = std::ranges::find(kParkToolNames, button);
                        if (found == kParkToolNames.end())
                            return std::unexpected(std::format("tool_row.buttons: no button named {}", button));
                        const auto tool = static_cast<usize>(found - kParkToolNames.begin());
                        if (listed[tool])
                            return std::unexpected(std::format("tool_row.buttons names {} twice", button));
                        listed[tool] = true;
                        row.order[count] = static_cast<ParkTool>(tool);
                        row.gap_before[count] = gap;
                        gap = 0;
                        ++count;
                    }
                    // Every tool stays reachable: a row without one would lock its windows away.
                    if (count != kParkToolCount)
                        return std::unexpected(std::format("tool_row.buttons leaves out {}", kParkToolNames[static_cast<usize>(std::ranges::find(listed, false) - listed.begin())]));
                    if (gap != 0)
                        return std::unexpected("tool_row.buttons ends with a gap");
                    base.tool_row = row;
                }
                else
                    return std::unexpected(std::format("no setting named {}.{}", section, name));
            }
        }
        return base;
    }

    const InterfaceLayout& builtin_layout()
    {
        // Parsed once: the embedded file never changes while the program runs.
        static const InterfaceLayout layout = [] {
            const auto file = assets::embedded_file("ui/layout.json");
            if (!file)
            {
                logging::logger("ui").error("layout: not built in");
                return InterfaceLayout { };
            }
            auto parsed = parse_layout(assets::as_text(*file), InterfaceLayout { });
            if (!parsed)
            {
                logging::logger("ui").error("layout: {}", parsed.error());
                return InterfaceLayout { };
            }
            return *parsed;
        }();
        return layout;
    }

} // namespace rct3::ui
