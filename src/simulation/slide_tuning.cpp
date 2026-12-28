// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/slide_tuning.hpp"

#include "assets/embedded_files.hpp"
#include "config/json_text.hpp"
#include "logging/log.hpp"

#include <algorithm>
#include <format>

namespace rct3::simulation
{

    namespace
    {
        constexpr std::string_view kTuningPath = "simulation/pool_slides.json";

        SlideTuning& current()
        {
            // Process-wide, read only once the program has started: every slide's car rides by the same numbers,
            // deep in the track step that hundreds of callers run, so they are not passed down. Parsed once from the
            // file built into the program; main puts the player's own in their place before any park runs.
            static SlideTuning tuning = [] {
                const auto file = assets::embedded_file(kTuningPath);
                const SlideTuning none { };
                auto parsed = file ? parse_slide_tuning(assets::as_text(*file), &none) : std::unexpected(std::string("not built in"));
                if (!parsed)
                    logging::logger("simulation").error("pool slides: {}", parsed.error());
                return parsed.value_or(none);
            }();
            return tuning;
        }
    } // namespace

    std::array<std::tuple<std::string_view, std::string_view, f32*>, 14> slide_tuning_fields(SlideTuning* t)
    {
        return { {
            { "setting_off", "leave", &t->leave.value },
            { "setting_off", "ease", &t->ease.value },
            { "trough", "rim", &t->rim.value },
            { "trough", "bend_reach", &t->bend_reach.value },
            { "trough", "arm", &t->arm.value },
            { "jets", "pull", &t->jet_pull.value },
            { "pool_return", "wade", &t->wade.value },
            { "pool_return", "wade_drag", &t->wade_drag.value },
            { "off_the_end", "afloat_drag", &t->afloat_drag.value },
            { "off_the_end", "afloat", &t->afloat.value },
            { "off_the_end", "sink", &t->sink.value },
            { "off_the_end", "settle", &t->settle.value },
            { "off_the_end", "wall_search", &t->wall_search.value },
            { "off_the_end", "nose", &t->nose.value },
        } };
    }

    std::expected<SlideTuning, std::string> parse_slide_tuning(std::string_view json, const SlideTuning* base)
    {
        const auto root = config::parse_json_object(json);
        if (!root)
            return std::unexpected("not a JSON object");
        SlideTuning out = *base;
        const auto fields = slide_tuning_fields(&out);
        for (const auto& [group, entries] : root->items())
        {
            if (group == "about")
                continue;
            if (!entries.is_object())
                return std::unexpected(std::format("{} is not an object", group));
            for (const auto& [name, entry] : entries.items())
            {
                const auto field = std::ranges::find_if(fields, [&](const auto& f) { return std::get<0>(f) == group && std::get<1>(f) == name; });
                if (field == fields.end())
                    return std::unexpected(std::format("no number {} {}", group, name));
                const auto& value = entry.is_object() ? entry.value("value", config::Json()) : entry;
                if (!value.is_number())
                    return std::unexpected(std::format("{} {}: the value is not a number", group, name));
                *std::get<2>(*field) = value.get<f32>();
            }
        }
        return out;
    }

    const SlideTuning& slide_tuning()
    {
        return current();
    }

    void use_slide_tuning(const SlideTuning* tuning)
    {
        current() = *tuning;
    }

} // namespace rct3::simulation
