// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/guest_moods.hpp"

#include "assets/embedded_files.hpp"
#include "config/json_text.hpp"
#include "core/types.hpp"
#include "logging/log.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

namespace rct3::simulation
{

    std::expected<MoodTuning, std::string> parse_mood_tuning(std::string_view json, const MoodTuning* base)
    {
        const auto root = config::parse_json_object(json);
        if (!root)
            return std::unexpected("not a JSON object");
        MoodTuning out = *base;
        // Each value is an object with its number under "value", beside notes on what it does and its unit.
        const auto read = [&](std::string_view name, f32* to) -> bool {
            const auto found = root->find(name);
            if (found == root->end())
                return true;
            if (!found->is_object() || !found->contains("value") || !(*found)["value"].is_number())
                return false;
            *to = (*found)["value"].get<f32>();
            return true;
        };
        // The file gives how often as once in so many seconds.
        const auto every_of = [](units::Frequency f) { return f.value > 0 ? static_cast<f32>(1 / f.value) : 0.0f; };
        f32 stay_every = every_of(out.stay);
        f32 fed_up_every = every_of(out.fed_up_leave);
        f32 worn_out_every = every_of(out.worn_out_leave);
        f32 wish = static_cast<f32>(out.wish.value);
        f32 wish_queue = static_cast<f32>(out.wish_queue);
        // Rates are given as the seconds they take over the whole scale.
        const auto over_of = [](units::PerSecond r) { return r.value > 0 ? 1 / r.value : 0.0f; };
        f32 sit_chance = static_cast<f32>(out.sit_chance.value);
        f32 rest_over = over_of(out.rest);
        f32 tiring_over = over_of(out.tiring);
        f32 stand_over = over_of(out.stand);
        f32 settle_over = over_of(out.sitting_settle);
        f32 drop_every = every_of(out.drop);
        const std::array<std::pair<std::string_view, f32*>, 40> values { {
            { "step", &out.step.value },
            { "settling", &out.settling.value },
            { "hunger_from", &out.hunger_from.value },
            { "hunger", &out.hunger.value },
            { "starving_from", &out.starving_from.value },
            { "starving", &out.starving.value },
            { "thirst_from", &out.thirst_from.value },
            { "thirst", &out.thirst.value },
            { "parched_from", &out.parched_from.value },
            { "parched", &out.parched.value },
            { "bladder_from", &out.bladder_from.value },
            { "bladder", &out.bladder.value },
            { "nausea_from", &out.nausea_from.value },
            { "nausea", &out.nausea.value },
            { "sunburn_from", &out.sunburn_from.value },
            { "sunburn", &out.sunburn.value },
            { "queue_after", &out.queue_after.value },
            { "queue", &out.queue.value },
            { "stay_from", &out.stay_from.value },
            { "stay_every", &stay_every },
            { "fed_up", &out.fed_up.value },
            { "fed_up_every", &fed_up_every },
            { "worn_out", &out.worn_out.value },
            { "worn_out_every", &worn_out_every },
            { "wish", &wish },
            { "wish_reach", &out.wish_reach.value },
            { "wish_queue", &wish_queue },
            { "rested", &out.rested.value },
            { "tiring_over", &tiring_over },
            { "tired", &out.tired.value },
            { "sit_chance", &sit_chance },
            { "bench_reach", &out.bench_reach.value },
            { "sit", &out.sit.value },
            { "rest_over", &rest_over },
            { "stand_over", &stand_over },
            { "chatting", &out.chatting },
            { "sitting_settle_over", &settle_over },
            { "carry", &out.carry.value },
            { "drop_every", &drop_every },
            { "guard_calm", &out.guard_calm },
        } };
        for (const auto& [name, to] : values)
            if (!read(name, to))
                return std::unexpected(std::format("{} has no number value", name));
        const auto every = [](f32 seconds) { return seconds > 0 ? units::Frequency::every({ seconds }) : units::Frequency { }; };
        out.stay = every(stay_every);
        out.fed_up_leave = every(fed_up_every);
        out.worn_out_leave = every(worn_out_every);
        out.wish = { wish };
        out.wish_queue = static_cast<usize>(std::max(wish_queue, 0.0f));
        for (const auto& [name, share] : { std::pair { "rested", out.rested.value }, std::pair { "tired", out.tired.value }, std::pair { "sit_chance", sit_chance } })
            if (!(share >= 0 && share <= 1))
                return std::unexpected(std::format("{} is not between 0 and 1", name));
        out.sit_chance = { sit_chance };
        const auto over = [](f32 seconds) { return seconds > 0 ? units::PerSecond::over({ seconds }) : units::PerSecond { }; };
        out.rest = over(rest_over);
        out.tiring = over(tiring_over);
        out.stand = over(stand_over);
        out.sitting_settle = over(settle_over);
        out.drop = every(drop_every);
        return out;
    }

    const MoodTuning& builtin_mood_tuning()
    {
        // Parsed once: the embedded file never changes while the program runs.
        static const MoodTuning tuning = [] {
            const MoodTuning none { };
            const auto file = assets::embedded_file("simulation/guest_moods.json");
            auto parsed = file ? parse_mood_tuning(assets::as_text(*file), &none) : std::unexpected(std::string("not built in"));
            if (!parsed)
                logging::logger("simulation").error("guest moods: {}", parsed.error());
            return parsed.value_or(none);
        }();
        return tuning;
    }

} // namespace rct3::simulation
