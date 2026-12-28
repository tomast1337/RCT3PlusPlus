// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/bird_rates.hpp"

#include "assets/embedded_files.hpp"
#include "config/json_text.hpp"
#include "logging/log.hpp"

#include <format>
#include <type_traits>

namespace rct3::simulation
{

    std::expected<BirdRates, std::string> parse_bird_rates(std::string_view json)
    {
        const auto root = config::parse_json_object(json);
        if (!root)
            return std::unexpected("not a JSON object");
        BirdRates rates;
        std::string problem;
        // Each value is written { "value": N, "unit": ..., "about": ... }, or as the bare number.
        each_bird_rate(&rates, [&]<typename T>(std::string_view section, std::string_view name, T* into) {
            const auto group = root->find(section);
            if (!problem.empty() || group == root->end() || !group->is_object() || !group->contains(name))
                return;
            const config::Json& entry = (*group)[std::string(name)];
            const config::Json& number = entry.is_object() ? entry.value("value", config::Json { }) : entry;
            if (!number.is_number())
            {
                problem = std::format("{}.{} is not a number", section, name);
                return;
            }
            if constexpr (requires { T::kUnit; })
                into->value = number.get<f32>();
            else
                *into = number.get<T>();
        });
        if (!problem.empty())
            return std::unexpected(problem);
        return rates;
    }

    const BirdRates& builtin_bird_rates()
    {
        // Parsed once: the embedded file never changes while the program runs.
        static const BirdRates rates = [] {
            const auto file = assets::embedded_file("simulation/wild_life.json");
            auto parsed = file ? parse_bird_rates(assets::as_text(*file)) : std::unexpected(std::string("not built in"));
            if (!parsed)
                logging::logger("simulation").error("wild life: {}", parsed.error());
            return parsed.value_or(BirdRates { });
        }();
        return rates;
    }

} // namespace rct3::simulation
