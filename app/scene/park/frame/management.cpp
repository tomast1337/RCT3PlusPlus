// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/park/management.hpp"

#include "career/career_file.hpp"
#include "config/game/saves.hpp"
#include "core/hash.hpp"
#include "core/maybe.hpp"
#include "core/types.hpp"
#include "logging/log.hpp"
#include "ovl/overlay.hpp"
#include "park/animal_walk.hpp"
#include "park/chain_lifts.hpp"
#include "park/daylight.hpp"
#include "park/edge_walls.hpp"
#include "park/enclosures.hpp"
#include "park/item_category.hpp"
#include "park/object/models.hpp"
#include "park/object/pick.hpp"
#include "park/object/placement.hpp"
#include "park/person/motions.hpp"
#include "park/ride/placement.hpp"
#include "park/sky/look.hpp"
#include "park/tile_shaping.hpp"
#include "parkfile/park_file.hpp"
#include "parkfile/saved_park.hpp"
#include "profiling/profiler.hpp"
#include "save/model/park.hpp"
#include "save/model/people.hpp"
#include "save/model/rides.hpp"
#include "save/model/world.hpp"
#include "scene/enclosure_tools.hpp"
#include "scene/park/animal_sale.hpp"
#include "scene/park/attraction_state.hpp"
#include "scene/park/camera_controls.hpp"
#include "scene/park/debug_tab.hpp"
#include "scene/park/deleting.hpp"
#include "scene/park/footpaths.hpp"
#include "scene/park/frame/steps.hpp"
#include "scene/park/ground.hpp"
#include "scene/park/holding.hpp"
#include "scene/park/info_panel.hpp"
#include "scene/park/map_view.hpp"
#include "scene/park/patrol.hpp"
#include "scene/park/people.hpp"
#include "scene/park/questions.hpp"
#include "scene/park/refresh.hpp"
#include "scene/park/ride_camera.hpp"
#include "scene/park/setup.hpp"
#include "scene/park/view.hpp"
#include "scene/park/water.hpp"
#include "scene/pool_tools.hpp"
#include "scene/track/building.hpp"
#include "scene/track/laying.hpp"
#include "scene/track/trains.hpp"
#include "scene/zoo_animals.hpp"
#include "simulation/animals.hpp"
#include "simulation/awards.hpp"
#include "simulation/boat.hpp"
#include "simulation/challenges.hpp"
#include "simulation/components.hpp"
#include "simulation/enjoyment.hpp"
#include "simulation/fence_wear.hpp"
#include "simulation/fireworks.hpp"
#include "simulation/galleries.hpp"
#include "simulation/guests.hpp"
#include "simulation/holding.hpp"
#include "simulation/import_park.hpp"
#include "simulation/opinion.hpp"
#include "simulation/park/campaigns.hpp"
#include "simulation/parties.hpp"
#include "simulation/rides.hpp"
#include "simulation/staff/care.hpp"
#include "simulation/staff/patrol.hpp"
#include "simulation/stalls.hpp"
#include "simulation/swimming.hpp"
#include "simulation/systems.hpp"
#include "simulation/toys.hpp"
#include "simulation/tuning.hpp"
#include "simulation/vip.hpp"
#include "simulation/weather_cycle.hpp"
#include "strings/ascii.hpp"
#include "strings/unicode.hpp"
#include "ui/animal_names.hpp"
#include "ui/extra_skins.hpp"
#include "ui/game_style.hpp"
#include "ui/language.hpp"
#include "ui/screens/build/delete_area.hpp"
#include "ui/screens/build/pools.hpp"
#include "ui/screens/info/attraction.hpp"
#include "ui/screens/park_view/messages.hpp"
#include "ui/screens/park_view/ride_camera.hpp"
#include "ui/screens/park_view/tool_menus.hpp"
#include "ui/screens/park_view/tool_row.hpp"
#include "ui/screens/tutorial/guide.hpp"
#include "ui/string_format.hpp"
#include "ui/thought_text.hpp"
#include "ui/widgets/edit_box.hpp"
#include "ui/widgets/label.hpp"
#include "ui/widgets/question_box.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <future>
#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace rct3::scene::park::frame
{

    namespace
    {

        /// What putting a broken path item back new costs: the price of the object it stands as.
        units::Money replace_price(const ParkScene* scene, u64 object)
        {
            const auto o = std::ranges::find(scene->objects, object, &save::model::PlacedObject::id);
            const auto model = o != scene->objects.end() ? scene->models.find(rct3::park::object::model_ref(*o)) : scene->models.end();
            return { model != scene->models.end() ? model->second.price : 0 };
        }

    } // namespace

    std::optional<usize> content_item(const ParkScene* scene, u64 id)
    {
        const auto entry = std::ranges::find(scene->park_model.content.entries, id, &save::model::AssetRequirement::id);
        if (entry == scene->park_model.content.entries.end())
            return std::nullopt;
        const auto catalogue = loaded_items(&scene->build);
        const auto item = std::ranges::find_if(catalogue, [&](const rct3::park::BuildItem& b) { return strings::equals_ignoring_case(b.symbol, entry->symbol) && strings::equals_ignoring_case(b.overlay, entry->overlay_stem); });
        return item != catalogue.end() ? std::optional(static_cast<usize>(item - catalogue.begin())) : std::nullopt;
    }

    std::string_view content_name(const ParkScene* scene, u64 id)
    {
        if (const auto item = content_item(scene, id))
            return loaded_items(&scene->build)[*item].name_text;
        const auto entry = std::ranges::find(scene->park_model.content.entries, id, &save::model::AssetRequirement::id);
        if (entry == scene->park_model.content.entries.end() || (entry->kind != save::model::AssetKind::PathType && entry->kind != save::model::AssetKind::QueueType))
            return { };
        const auto style = std::ranges::find_if(scene->footpaths.styles, [&](const rct3::park::path::PathStyle& s) { return s.queue == (entry->kind == save::model::AssetKind::QueueType) && strings::equals_ignoring_case(s.name, entry->symbol); });
        return style != scene->footpaths.styles.end() ? std::string_view(style->name_text) : std::string_view { };
    }

    ui::screens::management::ManagementFacts management_facts(const ParkScene* scene)
    {
        const auto broken = simulation::replacement(scene->sim, [&](u64 object) { return replace_price(scene, object); });
        return {
            .park = &scene->park_model,
            .state = &scene->park,
            .people = &scene->people,
            .rides = &scene->rides,
            .broken_items = broken.items,
            .replace_cost = broken.cost,
            .goals = scene->goal_readings,
            .animal_houses = !scene->sim.registry.view<simulation::AnimalHouse>().empty(),
            .staff_looks = scene->staff_looks,
            .zero_time = scene->park.zero_time,
            .research = &scene->research,
            .research_left = scene->research_items ? std::optional(std::span<const simulation::ResearchItem>(*scene->research_items)) : std::nullopt,
            .research_name = [scene](u64 id) { return content_name(scene, id); },
            .species_name =
                [scene](std::string_view species) {
                    const auto catalogue = loaded_items(&scene->build);
                    const auto item = std::ranges::find_if(catalogue, [&](const rct3::park::BuildItem& b) { return b.kind == rct3::park::BuildKind::Animal && strings::equals_ignoring_case(b.symbol, species); });
                    return item != catalogue.end() ? std::string_view(item->group_text) : std::string_view { };
                },
            .theme_title =
                [scene](i32 theme) {
                    const auto catalogue = loaded_items(&scene->build);
                    const auto item = std::ranges::find_if(catalogue, [&](const rct3::park::BuildItem& b) { return b.style_index == theme && !b.style_title.empty(); });
                    return item != catalogue.end() ? strings::to_utf16(item->style_title) : std::u16string { };
                },
            .takings =
                [scene](u64 id) {
                    ui::screens::management::AttractionTakings t;
                    for (const auto [e, a] : scene->sim.registry.view<simulation::Attraction>().each())
                        if (id != 0 && a.saved == id)
                            t = { .income = t.income + a.income, .customers = t.customers + a.customers };
                    return t;
                },
            .campaign = scene->campaign,
        };
    }

} // namespace rct3::scene::park::frame
