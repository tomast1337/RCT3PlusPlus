// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/park/management.hpp"

#include "core/types.hpp"
#include "logging/log.hpp"
#include "park/object/models.hpp"
#include "park/object/placement.hpp"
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
#include "scene/park/patrol.hpp"
#include "scene/park/people.hpp"
#include "scene/park/questions.hpp"
#include "scene/park/ride_camera.hpp"
#include "scene/park/setup.hpp"
#include "scene/park/view.hpp"
#include "scene/pool_tools.hpp"
#include "scene/track/building.hpp"
#include "scene/track/trains.hpp"
#include "scene/zoo_animals.hpp"
#include "simulation/actions/pools.hpp"
#include "simulation/animals.hpp"
#include "simulation/challenges.hpp"
#include "simulation/components.hpp"
#include "simulation/fence_wear.hpp"
#include "simulation/guests.hpp"
#include "simulation/holding.hpp"
#include "simulation/parties.hpp"
#include "simulation/research.hpp"
#include "simulation/rides.hpp"
#include "simulation/staff/patrol.hpp"
#include "simulation/stalls.hpp"
#include "simulation/swimming.hpp"
#include "simulation/systems.hpp"
#include "simulation/weather_cycle.hpp"
#include "strings/ascii.hpp"
#include "strings/unicode.hpp"
#include "ui/screens/info/animal.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace rct3::scene::park::frame
{

    namespace
    {

        /// What putting a broken path item back new costs: the price of the object it stands as.
        units::Money replace_price(std::span<const save::model::PlacedObject> objects, const rct3::park::object::ObjectModels* models, u64 object)
        {
            const auto o = std::ranges::find(objects, object, &save::model::PlacedObject::id);
            const auto model = o != objects.end() ? models->find(rct3::park::object::model_ref(&*o)) : models->end();
            return { model != models->end() ? model->second.price : 0 };
        }

    } // namespace

    std::optional<usize> content_item(const save::model::ParkModel* park_model, const BuildMenus* build, u64 id)
    {
        const auto entry = std::ranges::find(park_model->content.entries, id, &save::model::AssetRequirement::id);
        if (entry == park_model->content.entries.end())
            return std::nullopt;
        const auto catalogue = loaded_items(build);
        const auto item = std::ranges::find_if(catalogue, [&](const rct3::park::BuildItem& b) { return strings::equals_ignoring_case(b.symbol, entry->symbol) && strings::equals_ignoring_case(b.overlay, entry->overlay_stem); });
        return item != catalogue.end() ? std::optional(static_cast<usize>(item - catalogue.begin())) : std::nullopt;
    }

    std::string_view content_name(const save::model::ParkModel* park_model, const BuildMenus* build, const ParkFootpaths* footpaths, const rct3::park::CarriedKinds* carried, u64 id)
    {
        if (const auto item = content_item(park_model, build, id))
            return loaded_items(build)[*item].name_text;
        if (id >= simulation::kTrickResearchIds && id - simulation::kTrickResearchIds < park_model->content.tricks.size())
            return park_model->content.tricks[id - simulation::kTrickResearchIds].name; // A string key, as the show window shows it
        const auto entry = std::ranges::find(park_model->content.entries, id, &save::model::AssetRequirement::id);
        if (entry != park_model->content.entries.end() && entry->kind == save::model::AssetKind::CarriedItem)
        {
            const auto kind = std::ranges::find_if(carried->items, [&](const rct3::park::CarriedKind& k) { return strings::equals_ignoring_case(k.symbol, entry->symbol); });
            return kind != carried->items.end() ? std::string_view(kind->name_text) : std::string_view { };
        }
        if (entry == park_model->content.entries.end() || (entry->kind != save::model::AssetKind::PathType && entry->kind != save::model::AssetKind::QueueType))
            return { };
        const auto style = std::ranges::find_if(footpaths->styles, [&](const rct3::park::path::PathStyle& s) { return s.queue == (entry->kind == save::model::AssetKind::QueueType) && strings::equals_ignoring_case(s.name, entry->symbol); });
        return style != footpaths->styles.end() ? std::string_view(style->name_text) : std::string_view { };
    }

    ui::screens::management::ManagementFacts management_facts(const ParkScene* scene)
    {
        const auto broken = simulation::replacement(&scene->sim, [&](u64 object) { return replace_price(scene->objects, &scene->models, object); });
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
            .research_name = [scene](u64 id) { return content_name(&scene->park_model, &scene->build, &scene->footpaths, &scene->carried, id); },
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
            .animals_in_park =
                [scene](std::string_view species) {
                    i64 n = 0;
                    for (const auto [e, animal] : scene->sim.registry.view<const simulation::Animal>().each())
                        n += strings::equals_ignoring_case(animal.species, species) ? 1 : 0;
                    return n;
                },
            .takings =
                [scene](u64 id) {
                    ui::screens::management::AttractionTakings t;
                    for (const auto [e, a] : scene->sim.registry.view<simulation::Attraction>().each())
                        if (id != 0 && a.saved == id)
                            t = { .income = t.income + a.income, .customers = t.customers + a.customers };
                    return t;
                },
            .pools =
                [scene]() {
                    // One row a complex, by its first room, with the takings of all its rooms and the swimmers in it.
                    // shortcut: a complex with no changing room is left out, as only rooms keep a complex's name and
                    // number; list it once complexes are kept apart from their rooms.
                    const auto& r = scene->sim.registry;
                    std::vector<ui::screens::management::ListedPool> pools;
                    for (usize i = 0; i < scene->pools.rooms.size(); ++i)
                    {
                        std::vector<usize> rooms = rct3::park::pools::pool_complex_rooms(&scene->pools, i);
                        if (rooms.empty())
                            rooms = { i };
                        if (rooms.front() != i)
                            continue;
                        const rct3::park::pools::PoolRoom& room = scene->pools.rooms[i];
                        ui::screens::management::ListedPool& p = pools.emplace_back(ui::screens::management::ListedPool { .name = strings::to_utf16(room.complex_name), .number = room.complex_number, .open = room.open, .room = i });
                        for (const usize k : rooms)
                        {
                            const entt::entity e = room_entity(scene, k);
                            if (const auto* a = e != entt::null ? r.try_get<simulation::Attraction>(e) : nullptr)
                                p.takings = { .income = p.takings.income + a->income, .customers = p.takings.customers + a->customers };
                        }
                        const entt::entity e = room_entity(scene, i);
                        const auto* door = e != entt::null ? r.try_get<simulation::PoolDoor>(e) : nullptr;
                        for (const auto [g, swimmer, errand] : r.view<const simulation::Swimmer, const simulation::Errand>().each())
                            p.people += door != nullptr && r.valid(errand.target) && r.all_of<simulation::PoolDoor>(errand.target) && r.get<simulation::PoolDoor>(errand.target).pool == door->pool;
                    }
                    return pools;
                },
            .animals =
                [scene]() {
                    std::vector<ui::screens::management::ListedAnimal> animals;
                    for (const auto [e, animal] : scene->sim.registry.view<const simulation::Animal>().each())
                    {
                        animals.push_back({ .name = strings::to_utf16(animal.name), .doing = ui::screens::info::animal_doing(&animal), .species = animal.species, .health = animal.health, .pregnant = animal.due.has_value() && animal.litter > 0, .entity = entt::to_integral(e) });
                    }
                    return animals;
                },
            .campaign = scene->campaign,
        };
    }

    void follow_management_windows(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options, std::optional<ui::screens::info::InfoPanel&> info)
    {
        ui::Desktop& desktop = *scene->desktop;
        // What the staff window shows of each worker that the save does not hold: their clothes and patrol.
        scene->staff_looks.assign(scene->people.staff.size(), { });
        for (const ShownPerson& p : scene->shown_people)
        {
            if (!p.staff || p.saved >= scene->staff_looks.size())
                continue;
            ui::screens::management::StaffLook& look = scene->staff_looks[p.saved];
            look.colours = { p.pose.look.colours.at(ui::screens::info::kUpperPalette), p.pose.look.colours.at(ui::screens::info::kUpperPalette + 1) };
            if (const auto* patrol = scene->sim.registry.valid(p.guest) ? scene->sim.registry.try_get<simulation::staff::Patrol>(p.guest) : nullptr)
                look.patrol_tiles = patrol->tiles.size();
            look.painting_patrol = p.guest != entt::null && p.guest == shown_staff(scene) && scene->painting_patrol;
        }
        const ui::screens::management::ManagementFacts facts = management_facts(scene);
        const ui::screens::info::InfoUnits units = info_units(assets, options);
        const ManagementAsks asks = update_management_windows(&desktop, &facts, &*assets->strings, &units);
        if (asks.activated_row && info)
            open_row(scene, &*info, *asks.activated_row, assets, options);
        if (asks.export_ledger && scene->saves.data)
        {
            // A new file each time, beside those written before.
            auto folder = scene->saves.data->make_folder(config::UserFolder::Exports);
            std::filesystem::path path;
            for (i32 n = 1; folder && (path.empty() || std::filesystem::exists(path)); ++n)
                path = *folder / std::format("ledger_{}.csv", n);
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            out << ui::screens::management::ledger_csv(&facts, &*assets->strings);
            if (folder && out)
                simulation::park::post(&scene->park.messages, { .text_key = "Rct3pp_Finance_Exported", .subject_name = path.string() });
            else
                logging::logger("ui").warning("ledger: writing {} failed", folder ? path.string() : folder.error());
        }
        // A worker hired is handed to the pointer once the park takes them on (show_changed_people).
        if (asks.staff.hire)
            simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::HireStaff { .kind = *asks.staff.hire });
        // The staff window names workers by their place in the park's staff; the scene by the person shown.
        const auto shown_worker = [&](usize staff) -> std::optional<usize> {
            const auto p = std::ranges::find_if(scene->shown_people, [&](const ShownPerson& p) { return p.staff && p.saved == staff; });
            return p != scene->shown_people.end() ? std::optional(static_cast<usize>(p - scene->shown_people.begin())) : std::nullopt;
        };
        // A worker's patrol button in the list opens their details, where painting their area is done.
        if (asks.staff.change && asks.staff.change->what.id == ui::screens::info::person_control(ui::screens::info::PersonControl::PatrolPaint))
            scene->person_tab = ui::screens::info::PersonTab::General;
        if (const auto who = asks.staff.open ? shown_worker(*asks.staff.open) : std::nullopt; who && info)
            open_person(scene, &*info, *who, assets, options);
        if (const auto who = asks.staff.centre ? shown_worker(*asks.staff.centre) : std::nullopt)
        {
            const glm::vec3 at = scene->shown_people[*who].pose.world[3];
            scene->camera.target = { at.x, scene->camera.target.y, at.z };
            scene->camera = rct3::park::on_ground(scene->camera, &scene->grid);
        }
        if (const auto paint = asks.staff.paint; paint && shown_worker(paint->staff))
            paint_person(scene, *shown_worker(paint->staff), paint->pot, paint->colour);
        if (const auto change = asks.staff.change; change && shown_worker(change->staff))
        {
            const usize who = *shown_worker(change->staff);
            if (change->what.id == ui::screens::info::person_control(ui::screens::info::PersonControl::Sack))
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::FireStaff { .worker = scene->people.staff.at(change->staff).person.id });
            else
            {
                // The info panel's changes go to the worker it shows; this one is shown for the change alone,
                // unless the patrol button opened their panel for painting.
                const auto kept = std::exchange(scene->shown_person, who);
                const bool changed = change_person(scene, who, &change->what);
                if (change->what.id != ui::screens::info::person_control(ui::screens::info::PersonControl::PatrolPaint))
                    scene->shown_person = kept;
                if (changed && info && scene->shown_person == who)
                    show_info_page(scene, &*info, assets, options);
            }
        }
        // Each listed ride that may take the state takes it; the others stay as they are.
        for (const ui::screens::management::ManagementRow& r : asks.listed)
        {
            if (r.kind == ui::screens::management::ManagementRow::Kind::Ride && r.index < scene->rides.rides.size())
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::SetAttractionState { .attraction = scene->rides.rides[r.index].base.id, .state = *asks.state_all, .tell = false });
            else if (r.kind == ui::screens::management::ManagementRow::Kind::Stall && r.index < scene->rides.stalls.size())
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::SetAttractionState { .attraction = scene->rides.stalls[r.index].base.id, .state = *asks.state_all, .tell = false });
            // A changing room opens or closes its whole complex, as its own flag does.
            else if (r.kind == ui::screens::management::ManagementRow::Kind::Pool && r.index < scene->pools.rooms.size())
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::ChangePoolComplex { .room = { scene->pools.rooms[r.index].col, scene->pools.rooms[r.index].row }, .edit = simulation::actions::PoolEdit::Open, .value = *asks.state_all == save::model::AttractionState::Open ? 1 : 0 });
        }
        if (asks.park_open)
            simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::OpenPark { .open = *asks.park_open });
        // Each press goes to the next entrance, round to the first.
        if (asks.centre_entrance)
        {
            std::vector<usize> entrances;
            for (usize i = 0; i < scene->objects.size(); ++i)
                if (park_entrance(&scene->models, &scene->objects[i]))
                    entrances.push_back(i);
            if (!entrances.empty())
            {
                const save::model::PlacedObject& o = scene->objects[entrances[scene->entrance_centred++ % entrances.size()]];
                const glm::vec2 middle = rct3::park::object::footprint_middle(&o, scene->models.at(rct3::park::object::model_key(&o)).squares);
                scene->camera.target = { scene->grid.origin_x + middle.x * scene->grid.tile_size_x, scene->camera.target.y, scene->grid.origin_z + middle.y * scene->grid.tile_size_z };
                scene->camera = rct3::park::on_ground(scene->camera, &scene->grid);
            }
        }
        if (asks.buy_land || asks.buy_rights)
            buy_land_tool(scene, asks.buy_rights ? rct3::park::LandBuy::Rights : rct3::park::LandBuy::Land, assets);
        if (asks.borrow)
            simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::LoanStep { .move = *asks.borrow ? simulation::park::LoanMove::Borrow : simulation::park::LoanMove::Repay });
        if (asks.loan)
            simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::SetLoan { .to = *asks.loan });
        if (asks.entrance_fee)
            simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::SetEntranceFee { .fee = *asks.entrance_fee });
        if (asks.research_budget)
            simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::SetResearchBudget { .per_month = *asks.research_budget });
        if (asks.campaign_kind)
            scene->campaign.kind = *asks.campaign_kind;
        if (asks.start_campaign)
            simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::StartCampaign { .order = *asks.start_campaign });
        if (asks.research_focus)
            simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::FocusResearch { .item = *asks.research_focus });
        if (const auto& p = asks.research_priority)
            simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::SetResearchPriority { .area = p->first, .weight = p->second });
        // Every broken path item back new at once, at the full price of each: the dear way, a handyman's the free one.
        if (asks.replace_broken && facts.broken_items > 0)
            simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::ReplaceBrokenItems { });
    }

} // namespace rct3::scene::park::frame
