// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/galleries.hpp"

#include "simulation/animal_looks.hpp"
#include "simulation/animals.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace rct3::simulation
{

    units::Share enclosure_rating(const EnclosureLook* look)
    {
        const auto& k = kGalleryRates;
        const EnclosureSite& site = look->site;
        if (look->animals <= 0 || site.tiles <= 0)
            return { };
        const auto tiles = static_cast<f32>(site.tiles);
        const f32 size = std::min(1.0f, tiles / k.roomy);
        const f32 planted = std::min(1.0f, static_cast<f32>(site.plants) / (tiles * kAnimalCareRates.plants_per_tile));
        const f32 water = std::min(1.0f, static_cast<f32>(site.water) / (tiles * k.watery));
        const f32 level = std::min(1.0f, static_cast<f32>(site.level) / tiles);
        const f32 room = look->room_wanted > 0 ? std::min(1.0f, tiles / look->room_wanted) : 1.0f;
        const f32 habitat = k.size_weight.value * size + k.plants_weight.value * planted + k.water_weight.value * water + k.ground_weight.value * level + k.room_weight.value * room;
        // Half the show is there being animals at all, the rest how many; sick ones still draw a crowd, if less of one.
        const f32 lively = 0.5f + 0.5f * std::min(1.0f, static_cast<f32>(look->animals) / static_cast<f32>(k.lively));
        const f32 well = 1 - k.sickly.value * (1 - look->health.value);
        return { std::clamp(habitat * lively * well, 0.0f, 1.0f) };
    }

    void rate_galleries(SimWorld* world, std::span<const EnclosureSite> sites)
    {
        auto& r = world->registry;
        if (r.view<const Gallery>().empty())
            return;
        std::vector<EnclosureLook> looks(sites.size());
        for (usize i = 0; i < sites.size(); ++i)
            looks[i].site = sites[i];
        std::vector<f32> health(sites.size(), 0.0f);
        for (const auto [e, animal] : r.view<const Animal>().each())
        {
            if (!animal.enclosure || static_cast<usize>(*animal.enclosure) >= looks.size() || animal.job == AnimalJob::Crated)
                continue;
            const auto at = static_cast<usize>(*animal.enclosure);
            ++looks[at].animals;
            health[at] += animal.health.value;
            if (const auto* care = r.try_get<const AnimalCare>(e))
                looks[at].room_wanted += static_cast<f32>(care->space);
        }
        for (usize i = 0; i < looks.size(); ++i)
            if (looks[i].animals > 0)
                looks[i].health = { health[i] / static_cast<f32>(looks[i].animals) };
        for (const auto [e, gallery] : r.view<Gallery>().each())
        {
            const bool known = gallery.enclosure && static_cast<usize>(*gallery.enclosure) < looks.size();
            gallery.excitement = known ? enclosure_rating(&looks[static_cast<usize>(*gallery.enclosure)]) : units::Share { };
            gallery.animals_health = known ? looks[static_cast<usize>(*gallery.enclosure)].health : units::Share { 1 };
        }
    }

    units::Money gallery_worth(const Gallery* gallery)
    {
        // Any animals at all are worth a look, and more the better the enclosure: up to more than a ride as exciting.
        const f32 seen = kGalleryRates.any_animals.value + gallery->excitement.value;
        return { gallery->excitement.value > 0 ? std::lround(kTuning.arrivals.ride_worth.value * seen) : 0 };
    }

    usize watching(const entt::registry* r, entt::entity gallery)
    {
        return static_cast<usize>(std::ranges::count_if(r->view<const Errand>().each(), [&](const auto& each) {
            const Errand& errand = std::get<1>(each);
            return errand.kind == ErrandKind::Buying && errand.target == gallery;
        }));
    }

    void watch_animals(entt::registry* r, entt::entity guest, entt::entity gallery, f32 now)
    {
        const auto& k = kGalleryRates;
        Gallery& g = r->get<Gallery>(gallery);
        auto& happiness = r->get<Mood>(guest).happiness.value;
        happiness = clamp01(happiness + k.cheer.value * (g.excitement.value - k.boring.value) / (1 - k.boring.value));
        // They look at one of the animals in it, which may give them a thought about it and win it an adopter; with
        // none out to see, the gallery bores them.
        std::vector<entt::entity> seen;
        for (const auto [e, animal] : r->view<const Animal>(entt::exclude<Held>).each())
            if (g.enclosure && animal.enclosure == g.enclosure && animal.job != AnimalJob::Crated && animal.job != AnimalJob::AwaitingPickup && !animal.escaped)
                seen.push_back(e);
        if (seen.empty())
            think(r, guest, ThoughtKind::AnimalIsBoring, gallery, now);
        else
            (void)look_at_animal(r, guest, seen[random::below(&r->get<Dice>(guest).state, seen.size())], &kAnimalLookRates.gallery, now);
        ++g.watched;
        g.pleased += !seen.empty() && g.animals_health.value >= k.unwell.value && g.excitement.value >= k.boring.value ? 1 : 0;
    }

    void inspect_enclosure(entt::registry* r, entt::entity inspector, entt::entity gallery, f32 now)
    {
        const std::optional<i32> in = r->get<const Gallery>(gallery).enclosure;
        if (!in)
            return;
        std::vector<entt::entity> seen;
        i32 dung = 0;
        for (const auto [e, animal] : r->view<const Animal>().each())
            if (animal.enclosure == in)
            {
                dung -= kAnimalRates.dung_limit;
                if (animal.job != AnimalJob::Crated && animal.job != AnimalJob::AwaitingPickup && !animal.escaped && !r->all_of<Held>(e))
                    seen.push_back(e);
            }
        for (const auto [d, heap] : r->view<const Dung>().each())
            dung += heap.enclosure == in ? 1 : 0;
        random::RandomState& dice = r->get<Dice>(inspector).state;
        if (dung > 0 && random::chance(&dice, 0.5))
        {
            tell(r, inspector, Finding::TooMuchDung, gallery, now);
            return;
        }
        if (seen.empty())
            return;
        const entt::entity e = seen[random::below(&dice, seen.size())];
        const auto* care = r->try_get<const AnimalCare>(e);
        if (care == nullptr)
            return;
        if (care->cramped)
            tell(r, inspector, Finding::EnclosureTooSmall, e, now);
        else if (care->crowded)
            tell(r, inspector, Finding::EnclosureOvercrowded, e, now);
        else if (r->get<const Animal>(e).loneliness.value >= kAnimalCareRates.lonely_told.value)
            tell(r, inspector, Finding::AnimalLonely, e, now);
        else if (care->annoyed)
            tell(r, inspector, Finding::AnimalAntiSocial, e, now);
    }

} // namespace rct3::simulation
