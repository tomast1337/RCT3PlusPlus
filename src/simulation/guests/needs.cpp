// SPDX-License-Identifier: GPL-3.0-or-later
//
// Step 2 of a tick of the guests: their needs and moods.
#include "core/types.hpp"
#include "simulation/components.hpp"
#include "simulation/guest_moods.hpp"
#include "simulation/guests.hpp"
#include "simulation/guests/steps.hpp"
#include "simulation/rides.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>

namespace rct3::simulation::guests
{
    void meet_needs(SimWorld* world, std::optional<Workers&> workers, Weather weather, bool sun, f32 dt)
    {
        entt::registry& r = world->registry;
        const PathNetwork& paths = world->paths;
        // Under cover (roof), or in the shade (roof or trees): on a ride under cover, or on a path tile.
        enum class Over : u8
        {
            Cover,
            Shade,
        };
        const auto under = [&](entt::entity guest, Over over) {
            const auto* errand = r.try_get<Errand>(guest);
            if (errand != nullptr && errand->kind == ErrandKind::Riding)
            {
                const auto* ride = r.valid(errand->target) ? r.try_get<CycleRide>(errand->target) : nullptr;
                return ride != nullptr && ride->cover.value >= kTuning.weather.covered.value;
            }
            const auto* stride = r.try_get<Stride>(guest);
            if (stride == nullptr || stride->from.value >= paths.nodes().size())
                return false;
            const PathNode& node = paths.nodes()[stride->from.value];
            return over == Over::Shade ? node.shaded : node.covered;
        };
        // Out of the rain: under an umbrella, or under cover.
        const auto sheltered = [&](entt::entity guest) { return r.all_of<Umbrella>(guest) || under(guest, Over::Cover); };
        const MoodTuning& k = world->moods;
        // Each amount is per happiness step; taken a share of one at a time, as they are smooth over a step's time.
        const f32 steps = k.step.value > 0 ? dt / k.step.value : 0.0f;
        f32 thirst = 1;
        for (const tuning::ThirstBand& band : kTuning.needs.thirst_bands)
            if (weather.temperature.value >= band.from.value)
                thirst = static_cast<f32>(band.faster.value);
        const auto view = r.view<Needs, Mood>();
        std::vector<entt::entity>& guests = world->buffers.needy;
        sorted(view, &guests);
        share(workers, guests.size(), [&](usize begin, usize end) {
            for (usize i = begin; i < end; ++i)
            {
                auto [needs, mood] = view.get<Needs, Mood>(guests[i]);
                mood.nausea.value = clamp01(mood.nausea.value - kTuning.sickness.settle.value * dt / (eating(&r, guests[i]) ? kTuning.sickness.full_stomach.value : 1));
                needs.thirst.value = clamp01(needs.thirst.value + kTuning.needs.thirst.value * thirst * dt);
                needs.hunger.value = clamp01(needs.hunger.value + kTuning.needs.hunger.value * dt);
                // A bite now and then of what they bought, until it is gone.
                if (auto* carried = r.try_get<Carried>(guests[i]); carried != nullptr && carried->bites > 0 && (carried->since.value += dt) >= kTuning.eating.bite.value)
                {
                    f32& need = carried->food ? needs.hunger.value : needs.thirst.value;
                    need = clamp01(need - carried->fill.value);
                    carried->since.value = 0;
                    --carried->bites;
                }
                if (weather.rain && !sheltered(guests[i]))
                    mood.wet.value = clamp01(mood.wet.value + kTuning.weather.wetting.value * (weather.storm ? 2 : 1) * dt);
                else
                    mood.wet.value = clamp01(mood.wet.value - kTuning.weather.drying.value * dt);
                // The sun heats those out in it; shade, a cooler day and getting wet cool them.
                const f32 sweat = sun && !under(guests[i], Over::Shade) ? kTuning.weather.sweat.value * (1 + kTuning.weather.heat_per_degree.value * (weather.temperature.value - kTuning.weather.hot.value)) : -kTuning.weather.cooling.value;
                mood.heat.value = clamp01(mood.heat.value + (sweat - (mood.wet.value > 0 ? kTuning.weather.cooling.value : 0)) * dt);
                // The sun on a warm day burns those out in it, slower under sun cream; out of it the burn eases.
                if (const f32 past = weather.temperature.value - kTuning.weather.burning.value; weather.sunny && past > 0 && !under(guests[i], Over::Shade))
                {
                    const auto* cream = r.try_get<SunCream>(guests[i]);
                    mood.sunburn.value = clamp01(mood.sunburn.value + kTuning.weather.burn.value * past / (cream != nullptr ? cream->spf : 1) * dt);
                }
                else
                    mood.sunburn.value = clamp01(mood.sunburn.value - kTuning.weather.burn_easing.value * dt);
                needs.bladder.value = clamp01(needs.bladder.value + kTuning.needs.bladder.value * dt);
                // Swimming eases the wish to swim over a stay; out of the pool it grows as they like pools.
                if (const auto* errand = r.try_get<Errand>(guests[i]); errand != nullptr && errand->kind == ErrandKind::Swimming)
                    needs.swim.value = clamp01(needs.swim.value - dt / kTuning.pools.stay.value);
                else if (const auto* taste = r.try_get<Taste>(guests[i]))
                    needs.swim.value = clamp01(needs.swim.value + kTuning.pools.longing.value * taste->pools.value * dt);
                mood.energy.value = clamp01(mood.energy.value - kTuning.needs.tiring.value * dt);
                // Each need or feeling takes its own amount, set by its level, and the amounts add up; the larger
                // hunger and thirst amounts replace the smaller. Rain and heat by themselves take nothing.
                const auto by_level = [](f32 level, units::Share from, units::Share loss, units::Share high_from, units::Share high_loss) {
                    if (level >= high_from.value)
                        return high_loss.value;
                    return level >= from.value ? loss.value : 0.0f;
                };
                f32 loss = by_level(needs.hunger.value, k.hunger_from, k.hunger, k.starving_from, k.starving) + by_level(needs.thirst.value, k.thirst_from, k.thirst, k.parched_from, k.parched);
                if (needs.bladder.value >= k.bladder_from.value)
                    loss += k.bladder.value;
                if (mood.nausea.value >= k.nausea_from.value)
                    loss += k.nausea.value;
                if (mood.sunburn.value >= k.sunburn_from.value)
                    loss += k.sunburn.value;
                if (const auto* errand = r.try_get<Errand>(guests[i]); errand != nullptr && errand->kind == ErrandKind::Queueing && errand->queued.value >= k.queue_after.value)
                    loss += k.queue.value;
                mood.happiness.value = clamp01(mood.happiness.value - loss * steps);
                const f32 settle = k.settling.value * steps;
                mood.happiness.value += std::clamp(kTuning.needs.neutral.value - mood.happiness.value, -settle, settle);
            }
        });
    }

} // namespace rct3::simulation::guests
