// SPDX-License-Identifier: GPL-3.0-or-later
#include "audio/ride_sounds.hpp"
#include "core/types.hpp"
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
#include "scene/picture_browsing.hpp"
#include "scene/pool_tools.hpp"
#include "scene/track/building.hpp"
#include "scene/track/trains.hpp"
#include "scene/zoo_animals.hpp"
#include "simulation/actions/zoo.hpp"
#include "simulation/animals.hpp"
#include "simulation/challenges.hpp"
#include "simulation/components.hpp"
#include "simulation/fence_wear.hpp"
#include "simulation/guests.hpp"
#include "simulation/holding.hpp"
#include "simulation/import_park.hpp"
#include "simulation/item_setup.hpp"
#include "simulation/parties.hpp"
#include "simulation/rides.hpp"
#include "simulation/staff/patrol.hpp"
#include "simulation/stalls.hpp"
#include "simulation/swimming.hpp"
#include "simulation/systems.hpp"
#include "simulation/toys.hpp"
#include "simulation/tuning.hpp"
#include "simulation/weather_cycle.hpp"
#include "strings/ascii.hpp"
#include "strings/unicode.hpp"
#include "ui/screens/build/pools.hpp"
#include "ui/screens/info/attraction.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <array>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace rct3::scene::park::frame
{

    void follow_info_window(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options, const ParkInput* input, ui::PointerState pointer, bool over, ui::screens::info::InfoPanel* info)
    {
        const ui::Desktop& desktop = *scene->desktop;
        mark_train(scene, info);
        // A double click on a ride's round view rides along on it, as the ride camera key does; on an
        // animal's, AnimalCam goes with it.
        const bool view_double = info->take_view_double_click() && !scene->riding_along();
        if (view_double && scene->shown && scene->shown->kind == rct3::park::AttractionRef::Kind::Ride)
            ride_cam(scene, assets, scene->shown->ride());
        else if (view_double && scene->shown_animal)
            ride_animal(scene, assets, *scene->shown_animal, AnimalEye::Follow);
        // Pressing the park puts open colours away without picking.
        if ((pointer.down || input->right) && !over && info->painting())
            info->close_palette();
        // A stroke paints the patrol area while the left button is held over the park; its page shows the area
        // again when the stroke ends.
        const ui::Rect view = desktop.root().rect();
        if (paint_patrol(scene, pointer.position, { view.width(), view.height() }, pointer.down && !input->right && !input->middle && (scene->patrol_stroke || !over)))
            show_info_page(scene, info, assets, options);
        // A toy's window goes once the toy wears through, and shows it again as it wears or is played with.
        if (scene->shown_animal && !scene->sim.registry.valid(*scene->shown_animal))
            hide_info(scene);
        else if (const auto* toy = scene->shown_animal ? scene->sim.registry.try_get<simulation::Toy>(*scene->shown_animal) : nullptr)
            if (toy->condition.value != scene->shown_toy.condition.value || (toy->player != entt::null) != scene->shown_toy.played_with)
                show_info_page(scene, info, assets, options);
        // An animal's window shows what it does again once it goes into or out of its crate, or gets out, and
        // shows guests' thoughts about it and its adopters as they change.
        if (const auto* shown = scene->shown_animal ? scene->sim.registry.try_get<simulation::Animal>(*scene->shown_animal) : nullptr)
            if (scene->shown_animal_doing != animal_doing(&scene->sim.registry, *scene->shown_animal, shown))
                show_info_page(scene, info, assets, options);
    }

    void info_window_actions(render::Device* device, ParkScene* scene, ui::InterfaceAssets* assets, const config::game::GameOptions* options, ui::screens::info::InfoPanel* info, units::Seconds elapsed)
    {
        // An attraction's page follows the running park. Any page shows again once a crash closed its ride.
        scene->since_info_page += elapsed;
        if (scene->shown && std::exchange(scene->shown_closed, false))
        {
            scene->since_info_page = { };
            show_info_page(scene, info, assets, options);
        }
        else if (scene->shown && scene->simulate && scene->since_info_page >= kLivePageInterval)
        {
            scene->since_info_page = { };
            follow_info_page(scene, info, assets, options);
        }
        const auto action = info->take_action();
        if (action && scene->shown_prop && *action < scene->prop_tabs.size() && scene->prop_tabs[*action] == ui::screens::info::SceneryTab::Destroy)
        {
            // Pulled down and paid for, as in the game; the panel goes with it (show_changed_scenery).
            ask_delete_props(scene, std::span(&*scene->shown_prop, 1));
        }
        // Moving a prop or placing more of it puts the other tools away, as a pick from a list does, and the panel.
        if (action && scene->shown_prop && *action < scene->prop_tabs.size() && (scene->prop_tabs[*action] == ui::screens::info::SceneryTab::Move || scene->prop_tabs[*action] == ui::screens::info::SceneryTab::Copy))
        {
            if (start_picked_placing(scene, *scene->shown_prop, scene->prop_tabs[*action] == ui::screens::info::SceneryTab::Move ? Pick::Move : Pick::Copy))
            {
                stop_enclosing(scene);
                stop_pooling(scene);
                track::close_track_building(scene);
                close_footpath_panel(scene);
                stop_land_tools(scene);
                stop_deleting(scene);
                stop_structure_tools(scene);
                scene->shown_prop.reset();
                info->hide();
            }
        }
        // A changing room's construction tab opens the pool panel, to build on at its complex.
        if (action && scene->shown_prop && *action < scene->prop_tabs.size() && scene->prop_tabs[*action] == ui::screens::info::SceneryTab::RoomConstruction)
            if (const auto pools = scene->desktop->root().find_as<ui::screens::build::PoolPanel>("pool_panel"); !pools || !pools->showing())
            {
                const ui::screens::info::InfoUnits units = info_units(assets, options);
                toggle_pool_panel(device, scene, assets, &units.currency);
            }
        if (action && scene->shown_person && *action < scene->person_tabs.size() && scene->person_tabs[*action] == ui::screens::info::PersonTab::Party)
            open_party(scene, info, *scene->shown_person, assets, options);
        if (action && scene->shown && *action < scene->shown_tabs.size() && scene->shown_tabs[*action] == ui::screens::info::AttractionTab::Construction)
            scene->construct_requested = *scene->shown;
        // The fence, entrance and exit buttons each open a panel of looks beside the window.
        const auto look_of = [](const ui::screens::info::InfoChange& c) -> std::optional<LookOf> {
            using enum ui::screens::info::AttractionControl;
            if (c.id == ui::screens::info::control_id(Fence))
                return LookOf::Fence;
            if (c.id == ui::screens::info::control_id(Entrance))
                return LookOf::Entrance;
            if (c.id == ui::screens::info::control_id(Exit))
                return LookOf::Exit;
            return std::nullopt;
        };
        // A tracked ride's entrance or exit goes beside its station, a flat ride's round its ground, placed as its
        // kind's item has it; a flat ride takes its own item, whose size it stands on.
        const auto start_door = [&](save::model::RideIndex ride, bool exit) {
            const auto items = loaded_items(&scene->build);
            std::string overlay = scene->rides.rides.at(ride.value).base.overlay_path;
            std::ranges::replace(overlay, '\\', '/');
            // A theme's flat rides share its overlay; the symbol, before its type tag, tells them apart.
            const std::string_view symbol = scene->rides.rides[ride.value].base.symbol;
            const std::string_view name = symbol.substr(0, symbol.find(':'));
            const auto in_overlay = [&](const rct3::park::BuildItem& i) { return !i.entrance.empty() && strings::equals_ignoring_case(i.overlay, overlay); };
            auto kind = std::ranges::find_if(items, [&](const rct3::park::BuildItem& i) { return in_overlay(i) && strings::equals_ignoring_case(i.symbol, name); });
            if (kind == items.end())
                kind = std::ranges::find_if(items, in_overlay);
            const auto any = std::ranges::find_if(items, [](const rct3::park::BuildItem& i) { return !i.entrance.empty(); });
            const auto item = kind != items.end() || scene->rides.rides[ride.value].kind == save::model::RideKind::Flat ? kind : any;
            if (item == items.end())
                return false;
            // In the look the ride's doors have, where a theme gives it.
            rct3::park::BuildItem doors = *item;
            const std::vector<save::model::Station>& stations = scene->rides.rides[ride.value].stations;
            for (const bool exits : { false, true })
            {
                const u64 id = stations.empty() ? 0 : exits ? stations.front().exit : stations.front().entrance;
                const auto placed = id == 0 ? scene->objects.end() : std::ranges::find(scene->objects, id, &save::model::PlacedObject::id);
                if (placed == scene->objects.end())
                    continue;
                const std::vector<rct3::park::ride::DoorStyle> styles = rct3::park::ride::door_styles(items);
                if (const auto style = rct3::park::ride::style_of(styles, placed->symbol, placed->overlay, exits ? rct3::park::ride::DoorEnd::Exit : rct3::park::ride::DoorEnd::Entrance))
                {
                    const rct3::park::ride::DoorStyle& own = styles[*style];
                    doors.entrance = own.symbol;
                    doors.exit = own.exit_symbol;
                    doors.door_overlay = own.overlay;
                    doors.entrance_icon = own.icon;
                    doors.exit_icon = own.exit_icon;
                    break;
                }
            }
            return start_door_placing(scene, ride, &doors, track::station_pieces(scene, ride, assets), exit);
        };
        // A closed circuit goes on to its doors, the entrance first, while its window shows, as in the game; a flat
        // ride already placing its doors shows their looks beside it.
        const RidePlacing& placing = scene->placing;
        if (const auto ride = std::exchange(scene->doors_requested, std::nullopt); ride && placing.placed == rct3::park::AttractionRef::of(*ride) && (placing.step == RidePlacing::Step::Entrance || placing.step == RidePlacing::Step::Exit))
            scene->ride_looks.ride = *ride;
        else if (ride && ride->value < scene->rides.rides.size())
        {
            const auto& stations = scene->rides.rides[ride->value].stations;
            const bool entrance = !stations.empty() && stations.front().entrance_spot.has_value();
            if ((!entrance || stations.front().exit_spot == std::nullopt) && start_door(*ride, entrance))
            {
                stop_land_tools(scene);
                scene->ride_looks.ride = *ride;
            }
        }
        // Pressed again, a button puts its panel away; another opens its own in its place. A door's starts
        // placing one too.
        if (const auto change = info->take_change(); change && scene->shown && scene->shown->kind == rct3::park::AttractionRef::Kind::Ride && look_of(*change))
        {
            const save::model::RideIndex ride = scene->shown->ride();
            const LookOf of = *look_of(*change);
            const bool again = scene->ride_looks.ride == ride && scene->ride_looks.of == of;
            put_tools_away(scene);
            if (!again)
            {
                scene->ride_looks.ride = ride;
                scene->ride_looks.of = of;
                if (of != LookOf::Fence)
                    (void)start_door(ride, of == LookOf::Exit);
            }
            scene->info_after_actions = true;
        }
        else if (change && scene->shown && change->id == ui::screens::info::control_id(ui::screens::info::AttractionControl::Demolish))
            ask_demolish(scene, &*assets->strings, &assets->palette, { *scene->shown });
        else if (change && scene->shown && scene->shown->kind == rct3::park::AttractionRef::Kind::Ride && change->id == ui::screens::info::control_id(ui::screens::info::AttractionControl::SaveDesign))
            scene->designs.asked = scene->shown->ride();
        // A pool ride's join button opens the pool panel on its paths page, the window staying, as in the game.
        else if (change && scene->shown && change->id == ui::screens::info::control_id(ui::screens::info::AttractionControl::JoinPool))
        {
            const ui::screens::info::InfoUnits units = info_units(assets, options);
            toggle_pool_panel(device, scene, assets, &units.currency, ui::screens::build::PoolPage::Paths);
        }
        else if (change && scene->shown)
        {
            change_attraction(scene, info, *scene->shown, &*change, assets, options);
            // Longer trains fit fewer times round the track, so the page shows the new limits; a new name, once
            // applied, and the graph's series show.
            scene->info_after_actions = scene->info_after_actions || change->id == ui::screens::info::control_id(ui::screens::info::AttractionControl::Name);
            if (change->id == ui::screens::info::control_id(ui::screens::info::AttractionControl::Trains) || change->id == ui::screens::info::control_id(ui::screens::info::AttractionControl::Cars) || change->id == ui::screens::info::control_id(ui::screens::info::AttractionControl::CarKind) || (change->id >= ui::screens::info::control_id(ui::screens::info::AttractionControl::SpeedSeries) && change->id <= ui::screens::info::control_id(ui::screens::info::AttractionControl::LateralSeries)))
                show_info_page(scene, info, assets, options);
        }
        else if (change && scene->shown_prop && (change->id == ui::screens::info::kPassportStampsControl || change->id == ui::screens::info::kPassportGiftControl) && scene->sim.registry.ctx().contains<simulation::PassportRules>())
        {
            // The rules are the park's, whichever post's window sets them.
            const auto gifts = simulation::passport_gifts(&scene->carried);
            if (change->id == ui::screens::info::kPassportStampsControl)
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::SetPassportRules { .stamps = static_cast<u32>(std::clamp<i32>(change->value, 1, static_cast<i32>(simulation::kTuning.surroundings.most_stamps))) });
            else if (change->value >= 0 && std::cmp_less(change->value, gifts.size()))
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::SetPassportRules { .gift = gifts[static_cast<usize>(change->value)]->symbol });
            scene->info_after_actions = true;
        }
        else if (change && scene->shown_prop && change->id == ui::screens::info::kAdvertPictureControl)
            open_picture_browser(scene, assets, scene->objects[scene->shown_prop->value].id);
        else if (const entt::entity spot = change && scene->shown_prop ? simulation::set_up_item(&scene->sim.registry, scene->objects[scene->shown_prop->value].id) : entt::null; spot != entt::null)
        {
            // A photo spot looks out from its path, from eye height just in front of where it stands, clear of its
            // own model; the view and its picture are taken from there.
            const save::model::PlacedObject& o = scene->objects[scene->shown_prop->value];
            const auto& item = scene->sim.registry.get<const simulation::PathItem>(spot);
            simulation::ItemSetup setup = scene->sim.registry.get<const simulation::ItemSetup>(spot);
            const auto model = scene->models.find(rct3::park::object::model_ref(&o));
            const glm::vec3 at = glm::vec3(rct3::park::object::placed_transform(&o, model == scene->models.end() ? nullptr : &model->second, &scene->grid, &scene->fitted)[3]);
            const glm::vec3 out = at - scene->sim.paths.centre(item.node);
            const f32 yaw = glm::length(glm::vec2(out.x, out.z)) > 0.01f ? std::atan2(out.x, out.z) : item.heading;
            constexpr f32 kInFrontOfSpot = 1.0f;
            const glm::vec3 ahead { std::sin(yaw) * std::cos(rct3::park::kMinPitch), -std::sin(rct3::park::kMinPitch), std::cos(yaw) * std::cos(rct3::park::kMinPitch) };
            const rct3::park::ParkCamera view { .target = at + glm::vec3(0, rct3::park::kEyeAboveGround, 0) + ahead * (kInFrontOfSpot + rct3::park::kMinDistance), .yaw = yaw, .pitch = rct3::park::kMinPitch, .distance = rct3::park::kMinDistance };
            if (change->id == ui::screens::info::kSpotViewControl)
                scene->camera = view;
            else if (change->id == ui::screens::info::kSpotPictureControl)
            {
                const ui::screens::info::SceneryFacts f = prop_facts(scene, *scene->shown_prop, &*assets->strings);
                scene->photos.push_back({ view, std::format("{}_", strings::to_utf8(ui::screens::info::item_name(&f, &*assets->strings))) });
            }
            else
            {
                if (change->id == ui::screens::info::kItemNameControl)
                    setup.name = strings::to_utf8(change->text);
                else if (change->id == ui::screens::info::kSpeakerVolumeControl)
                    setup.volume = static_cast<u8>(std::clamp<i32>(change->value, 1, simulation::kLoudestSpeaker));
                else if (change->id == ui::screens::info::kSpeakerMusicControl)
                    setup.music = audio::tune_file(static_cast<usize>(std::max(change->value, 0)), scene->tunes);
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::SetUpItem { .object = o.id, .setup = setup });
                scene->info_after_actions = true;
            }
        }
        else if (const entt::entity home = change && scene->shown_prop ? animal_house_of(scene, &scene->objects[scene->shown_prop->value]) : entt::null; home != entt::null)
        {
            const auto& house = scene->sim.registry.get<const simulation::AnimalHouse>(home);
            if (change->id == ui::screens::info::kHouseLocateControl)
                scene->camera.target = house.troughs;
            else if (change->id == ui::screens::info::kHouseCallKeeperControl)
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::CallKeeper { .house = house.object });
            else if (change->id == ui::screens::info::kHouseScheduleControl && change->value >= 0 && change->value <= std::to_underlying(simulation::FeedingSchedule::Often))
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::FeedAnimals { .house = house.object, .schedule = static_cast<simulation::FeedingSchedule>(change->value) });
        }
        else if (const auto room = change && scene->shown_prop ? pool_room(scene, &scene->objects[scene->shown_prop->value]) : std::nullopt)
        {
            const save::model::PlacedObject& o = scene->objects[scene->shown_prop->value];
            const save::model::Tile at { scene->pools.rooms[*room].col, scene->pools.rooms[*room].row };
            // The whole complex is opened or closed, takes the ticket price, the name and the wave settings, all
            // its rooms alike; each room is inspected on its own, as each ride is. The window shows the change
            // once it applies.
            using simulation::actions::PoolEdit;
            namespace info_ids = ui::screens::info;
            constexpr std::array<std::pair<i32, PoolEdit>, 9> kEdits { { { info_ids::kPoolTicketControl, PoolEdit::Ticket },
                                                                         { info_ids::kPoolFluidControl, PoolEdit::Fluid },
                                                                         { info_ids::kPoolWaveHeightControl, PoolEdit::WaveHeight },
                                                                         { info_ids::kPoolWaveLengthControl, PoolEdit::WaveLength },
                                                                         { info_ids::kPoolWaveOnControl, PoolEdit::WaveOn },
                                                                         { info_ids::kPoolWaveEveryControl, PoolEdit::WaveEvery },
                                                                         { info_ids::kPoolNameControl, PoolEdit::Name },
                                                                         { info_ids::kPoolMechanicControl, PoolEdit::Mechanic },
                                                                         { info_ids::kPoolInspectionControl, PoolEdit::Inspection } } };
            const auto edit = std::ranges::find(kEdits, change->id, &std::pair<i32, PoolEdit>::first);
            if (change->id == ui::screens::info::kPoolDeleteRoomControl)
            {
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::RemovePoolRoom { .room = at });
                scene->shown_prop.reset();
                info->hide();
            }
            else if (change->id == ui::screens::info::kPoolDeleteComplexControl)
                ask_sell_pool_complex(scene, &*assets->strings, &assets->palette, *room);
            else if (change->id == ui::screens::info::kPoolLocateControl)
            {
                const auto model = scene->models.find(rct3::park::object::model_ref(&o));
                scene->camera.target = glm::vec3(rct3::park::object::placed_transform(&o, model == scene->models.end() ? nullptr : &model->second, &scene->grid, &scene->fitted)[3]);
            }
            else if (edit != kEdits.end())
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::ChangePoolComplex { .room = at, .edit = edit->second, .value = change->value, .text = strings::to_utf8(change->text) });
            else
                open_prop(scene, info, *scene->shown_prop, assets, options, scene->prop_tab);
        }
        else if (change && scene->shown_animal && scene->sim.registry.valid(*scene->shown_animal) && scene->sim.registry.all_of<simulation::Toy>(*scene->shown_animal))
        {
            if (change->id == ui::screens::info::animal_control(ui::screens::info::AnimalControl::Locate))
                scene->camera.target = scene->sim.registry.get<simulation::Pose>(*scene->shown_animal).position;
            else if (change->id == ui::screens::info::animal_control(ui::screens::info::AnimalControl::Remove))
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::RemoveToy { .toy = *scene->shown_animal });
        }
        else if (change && scene->shown_animal && scene->sim.registry.valid(*scene->shown_animal) && scene->sim.registry.all_of<simulation::Animal>(*scene->shown_animal))
        {
            // A blank name keeps the old one, as a person's does.
            if (change->id == ui::screens::info::animal_control(ui::screens::info::AnimalControl::Name))
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::RenameAnimal { .animal = *scene->shown_animal, .name = strings::to_utf8(change->text) });
            else if (change->id == ui::screens::info::animal_control(ui::screens::info::AnimalControl::Locate))
                scene->camera.target = scene->sim.registry.get<simulation::Pose>(*scene->shown_animal).position;
            else if (change->id == ui::screens::info::animal_control(ui::screens::info::AnimalControl::Camera))
                ride_animal(scene, assets, *scene->shown_animal, AnimalEye::Follow);
            else if (change->id == ui::screens::info::animal_control(ui::screens::info::AnimalControl::Release))
                ask_release(scene, &*assets->strings, &assets->palette, *scene->shown_animal);
            else if (change->id == ui::screens::info::animal_control(ui::screens::info::AnimalControl::Sell))
            {
                const ui::screens::info::InfoUnits units = info_units(assets, options);
                ask_sell_animal(scene, assets, &units.currency, *scene->shown_animal);
            }
            else if (change->id == ui::screens::info::animal_control(ui::screens::info::AnimalControl::Move))
                (void)pick_up_animal(scene, *scene->shown_animal); // Its window shows it in its crate on the next frame
            else if (change->id == ui::screens::info::animal_control(ui::screens::info::AnimalControl::Fee))
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::SetAdoptionFee { .animal = *scene->shown_animal, .fee = { change->value } });
        }
        else if (change && !scene->shown_party.empty())
        {
            if (const auto member = static_cast<usize>(change->id); member < scene->shown_party.size())
                open_person(scene, info, scene->shown_party[member], assets, options);
        }
        else if (change && scene->shown_person)
        {
            if (change->id == ui::screens::info::person_control(ui::screens::info::PersonControl::PickUp))
            {
                // Only those walking in the park; riders are left be.
                if (const entt::entity guest = scene->shown_people[*scene->shown_person].guest; !pick_up_person(scene, *scene->shown_person) && (guest == entt::null || !scene->sim.registry.valid(guest) || scene->sim.registry.any_of<simulation::Left, simulation::Outside>(guest)))
                    simulation::park::post(&scene->park.messages, { .text_key = std::string(simulation::actions::kOutsideParkKey) });
            }
            else if (const ShownPerson& p = scene->shown_people[*scene->shown_person]; change->id == ui::screens::info::person_control(ui::screens::info::PersonControl::Sack) && p.staff && p.saved < scene->people.staff.size())
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::FireStaff { .worker = scene->people.staff[p.saved].person.id });
            else if (change_person(scene, *scene->shown_person, &*change))
            {
                show_info_page(scene, info, assets, options);
                if (change->id == ui::screens::info::person_control(ui::screens::info::PersonControl::Name))
                    name_cheats(scene, assets, options, *scene->shown_person, change->text);
            }
        }
    }

    void info_window_picks(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options, ui::screens::info::InfoPanel* info)
    {
        const auto paint = info->take_paint();
        if (paint && scene->shown_person)
            paint_person(scene, *scene->shown_person, paint->pot, paint->colour);
        if (paint && scene->shown_prop)
        {
            // Pot k paints the k-th slot the prop takes; free, as in the game.
            const auto scenery_facts = prop_facts(scene, *scene->shown_prop, &*assets->strings);
            const std::vector<usize> slots = ui::screens::info::scenery_paint_slots(&scenery_facts);
            if (paint->pot < slots.size())
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::PaintObject { .object = scene->objects[scene->shown_prop->value].id, .slot = slots[paint->pot], .colour = static_cast<i32>(paint->colour) });
        }
        if (const auto tab = info->take_picked(); tab && scene->shown_prop)
        {
            if (*tab < scene->prop_tabs.size())
            {
                scene->prop_tab = scene->prop_tabs[*tab];
                if (pool_room(scene, &scene->objects[scene->shown_prop->value]))
                    scene->room_tab = scene->prop_tab;
                show_info_page(scene, info, assets, options);
            }
        }
        else if (tab && scene->shown_animal)
        {
            if (*tab < ui::screens::info::kAnimalTabs.size())
            {
                scene->animal_tab = ui::screens::info::kAnimalTabs[*tab].tab;
                show_info_page(scene, info, assets, options);
            }
        }
        else if (tab && !scene->shown_party.empty())
        {
            if (*tab < ui::screens::info::kPartyTabs.size())
            {
                scene->party_tab = ui::screens::info::kPartyTabs[*tab].tab;
                show_info_page(scene, info, assets, options);
            }
        }
        else if (tab && scene->shown_person)
        {
            if (*tab < scene->person_tabs.size())
            {
                scene->person_tab = scene->person_tabs[*tab];
                show_info_page(scene, info, assets, options);
            }
        }
        else if (tab && *tab < scene->shown_tabs.size())
        {
            scene->info_tab = scene->shown_tabs[*tab];
            scene->info_section = 0;
            show_info_page(scene, info, assets, options);
        }
        if (const auto section = info->take_section())
        {
            scene->info_section = *section;
            show_info_page(scene, info, assets, options);
        }
        const auto choice = info->take_choice();
        if (const auto room = choice && scene->shown_prop ? pool_room(scene, &scene->objects[scene->shown_prop->value]) : std::nullopt)
        {
            // The whole complex opened or closed, all its rooms alike; then shown again for the flag's new look, once
            // the change applies.
            const std::vector<ui::screens::info::StateChoice> states = ui::screens::info::state_choices(ui::screens::info::AttractionKind::Stall);
            if (choice->choice < states.size())
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::ChangePoolComplex { .room = { scene->pools.rooms[*room].col, scene->pools.rooms[*room].row }, .edit = simulation::actions::PoolEdit::Open, .value = states[choice->choice].state == save::model::AttractionState::Open ? 1 : 0 });
            open_prop(scene, info, *scene->shown_prop, assets, options, scene->prop_tab);
        }
        if (const entt::entity speaker = choice && scene->shown_prop ? simulation::set_up_item(&scene->sim.registry, scene->objects[scene->shown_prop->value].id) : entt::null; speaker != entt::null)
        {
            // Switched on or off as a stall opens and closes; shown again for the flag's new look once that applies.
            const std::vector<ui::screens::info::StateChoice> states = ui::screens::info::state_choices(ui::screens::info::AttractionKind::Stall);
            simulation::ItemSetup setup = scene->sim.registry.get<const simulation::ItemSetup>(speaker);
            if (choice->choice < states.size())
            {
                setup.playing = states[choice->choice].state == save::model::AttractionState::Open;
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::SetUpItem { .object = scene->objects[scene->shown_prop->value].id, .setup = setup });
                scene->prop_after_actions = true;
            }
        }
        if (choice && scene->shown)
        {
            // Put in the state picked, then shown again for the state tab's new look.
            const ui::screens::info::AttractionFacts f = facts(scene, *scene->shown);
            const std::vector<ui::screens::info::StateChoice> states = state_choices(scene, *scene->shown);
            if (const save::model::AttractionCommon* common = attraction_common(scene, *scene->shown); common != nullptr && choice->choice < states.size())
            {
                const save::model::AttractionState state = states[choice->choice].state;
                scene->refusal.clear();
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::SetAttractionState { .attraction = common->id, .state = state });
                scene->info_after_actions = true;
                open_info(scene, info, *scene->shown, assets, options);
            }
        }
        if (info->take_closed())
        {
            scene->shown.reset();
            scene->shown_person.reset();
            scene->shown_prop.reset();
            scene->shown_animal.reset();
            scene->shown_party.clear();
        }
    }

    void open_requested(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options, std::optional<ui::screens::info::InfoPanel&> info)
    {
        if (const auto asked = std::exchange(scene->rename_requested, std::nullopt))
        {
            const ui::screens::info::InfoChange rename { .id = ui::screens::info::person_control(ui::screens::info::PersonControl::Name), .text = asked->second };
            if (change_person(scene, asked->first, &rename))
                name_cheats(scene, assets, options, asked->first, asked->second);
        }
        for (const usize arrived : std::exchange(scene->named_arrivals, { }))
            if (arrived < scene->shown_people.size() && !scene->shown_people[arrived].staff && scene->shown_people[arrived].saved < scene->people.guests.size())
                name_cheats(scene, assets, options, arrived, strings::to_utf16(scene->people.guests[scene->shown_people[arrived].saved].person.name));
        if (const auto asked = std::exchange(scene->info_requested, std::nullopt); asked && info)
            open_info(scene, &*info, *asked, assets, options);
        if (const auto asked = std::exchange(scene->person_requested, std::nullopt); asked && info && *asked < scene->shown_people.size())
            open_person(scene, &*info, *asked, assets, options);
        if (const auto asked = std::exchange(scene->animal_requested, std::nullopt); asked && info)
            open_animal(scene, &*info, *asked, assets, options);
        if (const auto asked = std::exchange(scene->prop_requested, std::nullopt); asked && info)
            if (const auto found = std::ranges::find(scene->objects, *asked, &save::model::PlacedObject::id); found != scene->objects.end())
                open_prop(scene, &*info, save::model::PlacedObjectIndex { static_cast<usize>(found - scene->objects.begin()) }, assets, options);
        // The Construction tab has no page: it opens the panel that builds the ride's track. One asked for as the
        // last was closed waits until that has gone.
        const auto old_panel = scene->desktop->root().find("placing/body/construction");
        if (const auto asked = old_panel && old_panel->closing() ? std::nullopt : std::exchange(scene->construct_requested, std::nullopt); asked && asked->kind == rct3::park::AttractionRef::Kind::Ride)
        {
            // An open ride's track stays as it is; testing or closed, it may be changed.
            if (asked->index < scene->rides.rides.size() && scene->rides.rides[asked->index].base.state == save::model::AttractionState::Open)
            {
                scene->refusal = "CannotEditTrackedRideWhileOpen";
                if (info && scene->shown)
                    open_info(scene, &*info, *scene->shown, assets, options);
            }
            else if (const auto overlay = track::ride_track_overlay(scene, asked->ride()))
            {
                if (track::open_track_building(scene, asked->ride(), *overlay, assets))
                {
                    close_footpath_panel(scene); // One tool panel at the bottom left at a time
                    stop_land_tools(scene);
                    stop_deleting(scene);
                }
            }
        }
    }

} // namespace rct3::scene::park::frame
