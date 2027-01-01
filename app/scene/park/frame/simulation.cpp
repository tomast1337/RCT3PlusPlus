// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/hash.hpp"
#include "core/types.hpp"
#include "park/enclosures.hpp"
#include "park/object/pick.hpp"
#include "parkfile/saved_park.hpp"
#include "physics/ground.hpp"
#include "physics/world.hpp"
#include "profiling/profiler.hpp"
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
#include "scene/park/refresh.hpp"
#include "scene/park/ride_camera.hpp"
#include "scene/park/setup.hpp"
#include "scene/park/view.hpp"
#include "scene/pool_tools.hpp"
#include "scene/track/building.hpp"
#include "scene/track/laying.hpp"
#include "scene/track/trains.hpp"
#include "scene/zoo_animals.hpp"
#include "simulation/animals.hpp"
#include "simulation/boat.hpp"
#include "simulation/challenges.hpp"
#include "simulation/components.hpp"
#include "simulation/crash.hpp"
#include "simulation/enjoyment.hpp"
#include "simulation/fence_wear.hpp"
#include "simulation/guests.hpp"
#include "simulation/holding.hpp"
#include "simulation/import_park.hpp"
#include "simulation/parties.hpp"
#include "simulation/ride_events.hpp"
#include "simulation/rides.hpp"
#include "simulation/staff/patrol.hpp"
#include "simulation/stalls.hpp"
#include "simulation/swimming.hpp"
#include "simulation/systems.hpp"
#include "simulation/weather_cycle.hpp"
#include "strings/ascii.hpp"
#include "ui/animal_names.hpp"
#include "ui/thought_text.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <future>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace rct3::scene::park::frame
{

    namespace
    {

        // Values for photos at photo spots.
        constexpr units::Radians kPhotoPitch { 0.15f }; ///< Down: near eye level
        constexpr f32 kPhotoClosest = 3;                ///< Of the eye from the party
        constexpr f32 kPhotoPersonTall = 1.8f;          ///< Framed from the feet up to this high

        // Rides opened by an action have their trains made ready on the tick it applies at, so every machine
        // readies them alike, whatever its frames.
        void apply_park_actions(render::Device* device, ParkScene* scene, ui::InterfaceAssets* assets, const config::game::GameOptions* options, simulation::actions::World* action_world)
        {
            const ui::Desktop& desktop = *scene->desktop;
            // Attractions built and pulled down change the objects the build beside the frame reads.
            if (!scene->actions.waiting.empty())
                wait_for_build(scene);
            read_pool_ride_platforms(scene, assets);
            simulation::actions::apply_due(&scene->actions, action_world);
            show_changed_people(scene);
            // A billboard's window names the picture it shows, so it shows again once another is put on.
            const bool shown_painted = scene->shown_prop && scene->shown_prop->value < scene->objects.size() && std::ranges::contains(scene->actions.changed.painted_objects, scene->objects[scene->shown_prop->value].id);
            show_changed_looks(device, scene, assets);
            if (auto info = desktop.root().find_as<ui::screens::info::InfoPanel>(kInfoName); info && shown_painted)
                show_info_page(scene, &*info, assets, options);
            show_changed_scenery(device, scene, assets);
            show_changed_paths(device, scene, assets);
            show_changed_ground(device, scene, assets);
            track::show_changed_trains(device, scene, assets);
            show_changed_park(device, scene, assets);
            show_changed_pools(device, scene, assets);
            show_changed_zoo(device, scene, assets);
            // Tracked rides put to test or opened: their trains made ready, as the game does, and run round a whole
            // circuit, a shuttle's track, or an unfinished one to its end, where they crash. While the panel builds an
            // unfinished track, a test of it runs a ghost instead (scene/track/building.hpp); closing the panel readies it again.
            for (const save::model::RideIndex ride : std::exchange(scene->readying, { }))
            {
                const auto& course = ride.value < scene->courses.size() ? scene->courses[ride.value] : std::nullopt;
                const save::model::Ride& r = scene->rides.rides[ride.value];
                const auto coaster = course ? simulation::coaster_of(&*course, &r) : std::nullopt;
                // Laid but not run, its lift towers' cars stand at their feet all the same.
                if (assets->install && r.base.state == save::model::AttractionState::Closed && course && !course->lifts.empty() && ride.value < scene->track_rules.size() && scene->track_rules[ride.value].lift_car && std::ranges::none_of(scene->car_spots, [&](const rct3::park::ride::CarSpot& s) { return s.ride == ride; }))
                    add_ride_cars(device, scene, &*assets->install, ride, 1, RideCarsAdded::LiftsOnly);
                // Boats sail off a dock that is only station, which no train could run round.
                const bool boats = (r.mode == save::model::OperatingMode::Boat || r.mode == save::model::OperatingMode::WaterTransport) && course && std::ranges::contains(course->kinds, rct3::park::track::CourseKind::Station);
                const bool on_foot = course && (!course->climbs.empty() || r.mode == save::model::OperatingMode::Aquarium || (r.mode == save::model::OperatingMode::MiniGolf && !course->holes.empty()));
                if (!assets->install || r.base.demolished || r.base.state == save::model::AttractionState::Closed || (r.mode == save::model::OperatingMode::MiniGolf && !on_foot) || (!coaster && !boats && !on_foot))
                    continue;
                const bool ghosted = coaster && !coaster->closed && coaster->shuttle == simulation::Shuttle::None && scene->building.ride == ride;
                // A lazy river has no trains: swimmers float round it; nor has a slide climbed on foot, nor a walk-through.
                // Another's are asked for (its kind's first when it has none) and it joins the paths once given
                // them (track::show_changed_trains), as the park's actions apply.
                const bool trains = r.mode != save::model::OperatingMode::LazyRiver && (coaster || boats);
                if (trains)
                {
                    track::ready_trains(scene, &*assets->install, ride);
                    track::ask_trains(scene, &*assets->install, ride, r.train_count.value_or(0), r.cars_per_train.value_or(0));
                }
                if (std::vector<save::model::RideIndex>& joining = trains ? scene->readied : scene->placing.unjoined; !ghosted && (ride.value >= scene->ride_entities.size() || scene->ride_entities[ride.value] == entt::null) && !std::ranges::contains(joining, ride))
                    joining.push_back(ride);
                if (auto info = desktop.root().find_as<ui::screens::info::InfoPanel>(kInfoName); info && scene->shown == rct3::park::AttractionRef::of(ride))
                    show_info_page(scene, &*info, assets, options);
            }
            show_changed_attractions(device, scene, assets);
            show_changed_demolished(scene, assets);
            track::show_changed_track(scene, assets);
            // Rides, stalls and facilities placed join the paths on the tick a path reaches them, on every machine alike.
            join_placed_rides(device, scene, assets);
        }

        /// The pools, what crashed trains' wrecks fly into, and the lifeguards in their chairs, taken in again when
        /// they change.
        void take_in_surroundings(ParkScene* scene)
        {
            // The pools taken in again once built on, or their rooms opened, closed, priced or given another fluid or
            // other waves.
            usize pools = core::kFnv64Offset;
            const auto mix = [&](i64 v) { pools = (pools ^ static_cast<usize>(v)) * core::kFnv64Prime; };
            for (const rct3::park::pools::PoolSquare& s : scene->pools.squares)
                for (const i64 v : { i64 { s.col }, i64 { s.row }, i64 { std::to_underlying(s.kind) }, i64 { s.surface } })
                    mix(v);
            for (const rct3::park::pools::PoolRoom& room : scene->pools.rooms)
                for (const i64 v : { i64 { room.col }, i64 { room.row }, i64 { room.side.value }, room.ticket, i64 { room.open }, i64 { room.fluid }, static_cast<i64>(std::llround(room.waves.height * 100)), static_cast<i64>(std::llround(room.waves.frequency.value * 100)), static_cast<i64>(std::llround(room.waves.on.value)), static_cast<i64>(std::llround(room.waves.every.value)) })
                    mix(v);
            mix(static_cast<i64>(scene->pools.extras.size() + scene->scenery_pool_extras.size()));
            if (std::exchange(scene->pools_seen, pools) != pools)
            {
                simulation::import_pools(&scene->sim, &scene->pools, scene->scenery_pool_extras);
                scene->machine_waves = rct3::park::pools::machine_waves(&scene->pools, scene->scenery_pool_extras, &scene->grid);
            }
            // What a crashed train's wrecks fly over and into: the ground, and the scenery, stalls and flat rides
            // standing in the park, each as the box it is clicked in, and the water.
            // shortcut: wrecks fly through the tracked rides, their own and others', with their stations and
            // fences, and through pools' water; upgrade if they should hit other rides' track or splash in pools.
            const auto stands = [scene](const rct3::park::object::PickBox& box) {
                const save::model::PlacedObject& o = scene->objects[box.object_index];
                const auto owner = scene->attractions.find(o.id);
                const bool tracked = owner != scene->attractions.end() && owner->second.kind == rct3::park::AttractionRef::Kind::Ride && owner->second.index < scene->rides.rides.size() && scene->rides.rides[owner->second.index].track;
                return !o.hidden && !o.fixture && !tracked;
            };
            scene->sim.registry.ctx().insert_or_assign(
                simulation::WreckSurroundings {
                    .ground = [scene](glm::vec2 p) { return scene->grid.height_at(p.x, p.y).value_or(0.0f); },
                    .struck =
                        [scene, stands](glm::vec3 p) {
                            if (scene->pick_boxes_of != scene->objects.size())
                                place_objects(scene);
                            return std::ranges::any_of(scene->pick_boxes, [&](const rct3::park::object::PickBox& box) {
                                if (glm::any(glm::lessThan(p, box.park_low)) || glm::any(glm::greaterThan(p, box.park_high)))
                                    return false;
                                const glm::vec3 local(box.back * glm::vec4(p, 1));
                                return stands(box) && glm::all(glm::greaterThanEqual(local, box.low)) && glm::all(glm::lessThanEqual(local, box.high));
                            });
                        },
                    .bodies = {
                        .ground = [scene](glm::vec3 low, glm::vec3 high, std::vector<physics::Triangle>* out) { physics::ground_triangles(&scene->grid, low, high, out); },
                        .standing =
                            [scene, stands](glm::vec3 low, glm::vec3 high, std::vector<physics::Triangle>* out) {
                                if (scene->pick_boxes_of != scene->objects.size())
                                    place_objects(scene);
                                // Each face of a box, corners by bits (x, y, z), as two triangles.
                                constexpr std::array<std::array<u8, 3>, 12> kFaces { { { 0, 2, 6 }, { 0, 6, 4 }, { 1, 7, 3 }, { 1, 5, 7 }, { 0, 4, 5 }, { 0, 5, 1 }, { 2, 3, 7 }, { 2, 7, 6 }, { 0, 1, 3 }, { 0, 3, 2 }, { 4, 6, 7 }, { 4, 7, 5 } } };
                                for (const rct3::park::object::PickBox& box : scene->pick_boxes)
                                {
                                    if (glm::any(glm::lessThan(high, box.park_low)) || glm::any(glm::greaterThan(low, box.park_high)) || !stands(box))
                                        continue;
                                    const glm::mat4 placed = glm::inverse(box.back);
                                    std::array<glm::vec3, 8> corners { };
                                    for (usize k = 0; k < corners.size(); ++k)
                                        corners[k] = glm::vec3(placed * glm::vec4((k & 1) != 0 ? box.high.x : box.low.x, (k & 2) != 0 ? box.high.y : box.low.y, (k & 4) != 0 ? box.high.z : box.low.z, 1));
                                    for (const auto& [a, b, c] : kFaces)
                                        out->push_back({ .a = corners[a], .b = corners[b], .c = corners[c] });
                                }
                            },
                        .water =
                            [scene](glm::vec2 p) -> std::optional<f32> {
                                const auto* water = scene->sim.registry.ctx().find<simulation::WaterTiles>();
                                if (water == nullptr)
                                    return std::nullopt;
                                const glm::ivec2 tile = water->tile_of(p);
                                return water->at(tile.x, tile.y);
                            },
                    },
                });
            // One lifeguard sits in each lifeguard chair, come with it and gone with it, as the game has them.
            // shortcut: a sacked lifeguard's chair gets a new one when the chairs next change; match the game once
            // what it does with the empty chair is known.
            if (scene->chairs_changed && scene->anchors.size() == scene->objects.size() && scene->places.transforms.size() == scene->objects.size() && items_loaded(&scene->build))
            {
                scene->chairs_changed = false;
                std::unordered_set<std::string_view> chair_symbols;
                std::unordered_map<std::string_view, rct3::park::pools::PoolExtraFit> extra_fits;
                for (const rct3::park::BuildItem& item : scene->build.items.get())
                    if (!item.pool_extra.empty())
                    {
                        const rct3::park::pools::PoolExtraFit fit = rct3::park::pools::pool_extra_fit(item.pool_extra);
                        extra_fits.emplace(item.symbol, fit);
                        if (fit.lifeguard)
                            chair_symbols.insert(item.symbol);
                    }
                // The extras a park from the game placed stand as scenery, not in `pools`; its swimmers use them too.
                scene->scenery_pool_extras.clear();
                for (const save::model::PlacedObject& o : scene->objects)
                    if (const auto fit = extra_fits.find(o.symbol); fit != extra_fits.end() && !o.hidden && !std::ranges::contains(scene->pool_pieces, o.id))
                        scene->scenery_pool_extras.push_back({ .symbol = o.symbol, .overlay = o.overlay, .col = o.col, .row = o.row, .side = rct3::park::ModelTurn::from(o.rotation).facing(), .fit = fit->second });
                const save::model::TerrainGrid& g = scene->grid;
                const auto tile_of = [&g](glm::vec3 p) { return glm::ivec2 { static_cast<i32>(std::floor((p.x - g.origin_x) / g.tile_size_x)), static_cast<i32>(std::floor((p.z - g.origin_z) / g.tile_size_z)) }; };
                std::vector<usize> chairs;
                for (usize i = 0; i < scene->objects.size(); ++i)
                    if (!scene->objects[i].hidden && chair_symbols.contains(scene->objects[i].symbol))
                        chairs.push_back(i);
                auto& r = scene->sim.registry;
                std::vector<entt::entity> lifeguards;
                for (const auto [e, staff] : r.view<const simulation::Staff>(entt::exclude<simulation::Stride>).each())
                    if (staff.role == simulation::StaffRole::Other)
                        lifeguards.push_back(e);
                const auto seated = [&](entt::entity e, usize chair) { return tile_of(r.get<simulation::Pose>(e).position) == glm::ivec2 { scene->objects[chair].col, scene->objects[chair].row }; };
                for (const entt::entity e : lifeguards)
                {
                    if (std::ranges::any_of(chairs, [&](usize c) { return seated(e, c); }))
                        continue;
                    if (const auto shown = std::ranges::find(scene->shown_people, e, &ShownPerson::guest); shown != scene->shown_people.end())
                    {
                        const auto i = static_cast<usize>(shown - scene->shown_people.begin());
                        if (auto panel = scene->desktop->root().find_as<ui::screens::info::InfoPanel>(kInfoName); panel && scene->shown_person == i)
                            panel->hide();
                        fire(scene, i);
                    }
                    else
                        r.destroy(e);
                }
                // Saved lifeguards too: their saved heading is wherever they were looking about at the time.
                for (const usize c : chairs)
                {
                    // Facing out over the front of the chair, which its model has along -Z.
                    const glm::mat4& m = scene->places.transforms[c];
                    const units::Radians facing { std::atan2(-m[2][0], -m[2][2]) };
                    if (const auto sitter = std::ranges::find_if(lifeguards, [&](entt::entity e) { return r.valid(e) && seated(e, c); }); sitter != lifeguards.end())
                    {
                        auto& pose = r.get<simulation::Pose>(*sitter);
                        pose.heading = pose.was_heading = facing;
                    }
                    else
                        (void)simulation::add_lifeguard(&scene->sim, scene->anchors[c], facing);
                }
            }
        }

        /// What the simulation changed into what the scene shows and the save keeps.
        void show_simulated_state(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options)
        {
            // What is broken looks it, and looks whole again once mended.
            rct3::park::object::Broken broken = scene->broken_panels;
            for (const auto [e, item] : scene->sim.registry.view<const simulation::PathItem>().each())
                if (item.broken && item.object != 0)
                    broken.insert(item.object);
            if (broken != scene->broken_objects)
            {
                scene->broken_objects = std::move(broken);
                objects_changed(scene);
            }
            // Photos of the player's guests at photo spots: from in front of them, framing their party.
            if (auto* photos = scene->sim.registry.ctx().find<simulation::Photos>())
            {
                const auto& r = scene->sim.registry;
                const bool wanted = options->flag(config::game::GameOption::AllPhotos) && options->flag(config::game::GameOption::PhotoSpotPhotos);
                for (const simulation::Photo& photo : std::exchange(photos->taken, { }))
                {
                    // shortcut: photos past a few waiting are dropped, rather than stalling frame after frame; queue them over time if parks take many at once.
                    if (!wanted || !r.valid(photo.guest) || scene->photos.size() >= 4)
                        continue;
                    std::vector<glm::vec3> points;
                    const auto frame = [&](entt::entity e) {
                        // One left behind as the others went home may be in the park alone, the others removed.
                        if (!r.valid(e) || !r.all_of<simulation::Pose>(e))
                            return;
                        const glm::vec3 at = r.get<simulation::Pose>(e).position;
                        points.push_back(at);
                        points.push_back(at + glm::vec3(0, kPhotoPersonTall, 0));
                    };
                    if (const auto* member = r.try_get<simulation::Member>(photo.guest))
                        std::ranges::for_each(r.get<simulation::Party>(member->party).members, frame);
                    else
                        frame(photo.guest);
                    const f32 yaw = r.get<simulation::Pose>(photo.guest).heading.value + glm::pi<f32>();
                    const std::string& name = r.get<simulation::Visitor>(photo.guest).name;
                    scene->photos.push_back({ rct3::park::framed(points, yaw, kPhotoPitch.value, kPhotoClosest), std::format("{} at photo spot_", name.empty() ? "Guest" : name) });
                }
            }
            // Their money, mood and stay into the saved guests, for their windows and the guest list to show.
            for (const ShownPerson& p : scene->shown_people)
            {
                if (p.staff || p.saved >= scene->people.guests.size() || !scene->sim.registry.valid(p.guest))
                    continue;
                save::model::Guest& kept = scene->people.guests[p.saved];
                if (const auto* wallet = scene->sim.registry.try_get<simulation::Wallet>(p.guest))
                    kept.cash = parkfile::kept_cash(wallet);
                if (const auto* favourite = scene->sim.registry.try_get<simulation::Favourite>(p.guest); favourite != nullptr && favourite->saved != 0)
                {
                    kept.favourite_ride = { favourite->saved };
                    kept.favourite_ride_rating = favourite->score;
                }
                if (const auto* mood = scene->sim.registry.try_get<simulation::Mood>(p.guest))
                {
                    kept.mood_now.happiness = mood->happiness.value;
                    kept.mood_now.energy = mood->energy.value;
                    kept.mood_now.nausea = mood->nausea.value;
                    kept.mood_now.sunburn = mood->sunburn.value;
                }
                if (const auto* visitor = scene->sim.registry.try_get<simulation::Visitor>(p.guest))
                    kept.counters.stay_steps = static_cast<i32>(static_cast<f32>(std::max<i64>(static_cast<i64>(scene->sim.tick) - visitor->arrived, 0)) * simulation::kTickSeconds / save::model::kStayStepSeconds);
            }
            // New thoughts go into the people's saved thoughts, newest first, for their windows to show.
            for (ShownPerson& p : scene->shown_people)
            {
                const auto* thoughts = p.guest == entt::null || !scene->sim.registry.valid(p.guest) || p.saved >= (p.staff ? scene->people.staff.size() : scene->people.guests.size()) ? nullptr : scene->sim.registry.try_get<simulation::Thoughts>(p.guest);
                if (thoughts == nullptr || thoughts->had == p.thoughts_seen)
                    continue;
                save::model::Person& person = p.staff ? scene->people.staff[p.saved].person : scene->people.guests[p.saved].person;
                auto& slots = person.thoughts;
                for (usize k = std::min<usize>(thoughts->had - p.thoughts_seen, thoughts->recent.size()); k-- > 0;)
                {
                    const simulation::Thought& t = thoughts->recent[k];
                    const auto newest = std::ranges::max(slots, { }, &save::model::Thought::time).time;
                    const auto* about = scene->sim.registry.valid(t.about) ? scene->sim.registry.try_get<simulation::Attraction>(t.about) : nullptr;
                    std::shift_right(slots.begin(), slots.end(), 1);
                    // A thought about a path item or a ride event is about the placed object it stands as.
                    const auto* item = about == nullptr && scene->sim.registry.valid(t.about) ? scene->sim.registry.try_get<simulation::PathItem>(t.about) : nullptr;
                    const auto* event = scene->sim.registry.valid(t.about) ? scene->sim.registry.try_get<simulation::RideEvent>(t.about) : nullptr;
                    u64 object = 0;
                    if (about != nullptr)
                        object = about->saved;
                    else if (item != nullptr)
                        object = item->object;
                    else if (event != nullptr)
                        object = event->object;
                    slots[0] = { .about = { object }, .id = std::to_underlying(t.kind), .time = std::optional { newest ? *newest + 1 : 0.0f }, .variant = static_cast<i32>(t.variant) };
                    // A guest's thought about a ride or stall joins that attraction's own list, which its window
                    // shows: the newest kept, as many as a saved park keeps. Thoughts about one's party (rct3++'s
                    // own kinds, numbered past the game's) say nothing of the ride.
                    std::vector<save::model::ThoughtEntry>* list = nullptr;
                    if (about != nullptr && about->saved != 0 && !p.staff && std::to_underlying(t.kind) < std::to_underlying(simulation::ThoughtKind::WaitingForFriends))
                    {
                        if (const auto ride = std::ranges::find(scene->rides.rides, about->saved, [](const save::model::Ride& r) { return r.base.id; }); ride != scene->rides.rides.end())
                            list = &ride->thoughts;
                        else if (const auto stall = std::ranges::find(scene->rides.stalls, about->saved, [](const save::model::Stall& s) { return s.base.id; }); stall != scene->rides.stalls.end())
                            list = &stall->thoughts;
                    }
                    if (list != nullptr)
                    {
                        const f32 latest = list->empty() ? 0.0f : std::ranges::max(*list, { }, &save::model::ThoughtEntry::time).time;
                        list->push_back({ .guest = person.id, .thought = std::to_underlying(t.kind), .time = latest + 1, .variant = t.variant });
                        if (list->size() > save::model::kThoughtsKept)
                            list->erase(std::ranges::min_element(*list, { }, &save::model::ThoughtEntry::time));
                    }
                    // shortcut: the message names what they thought about but cannot take the view to the
                    // person; add it once messages open people.
                    if (std::string key = ui::thought_text_key(&*assets->strings, slots[0].id, slots[0].variant); person.thoughts_to_console && !key.empty())
                        simulation::park::post(&scene->park.messages, { .text_key = std::move(key), .subject = about != nullptr && about->saved != 0 ? std::optional(about->saved) : std::nullopt });
                }
                p.thoughts_seen = thoughts->had;
            }
            // The staff's mood into the saved staff, for their windows to show.
            for (const ShownPerson& p : scene->shown_people)
                if (const auto* staff = p.staff && p.saved < scene->people.staff.size() && scene->sim.registry.valid(p.guest) ? scene->sim.registry.try_get<simulation::Staff>(p.guest) : nullptr)
                    simulation::actions::copy_mood(staff, &scene->people.staff[p.saved]);
            // A train that stalled in testing is told to the player.
            for (usize i = 0; i < scene->ride_entities.size() && i < scene->rides.rides.size(); ++i)
                if (auto* stalls = scene->ride_entities[i] != entt::null ? scene->sim.registry.try_get<simulation::TrainStalls>(scene->ride_entities[i]) : nullptr)
                    for (const glm::vec3& at : std::exchange(stalls->found, { }))
                        track::tell_stall(scene, assets, &scene->rides.rides[i], at);
        }

    } // namespace

    void run_simulation(render::Device* device, ParkScene* scene, ui::InterfaceAssets* assets, const config::game::GameOptions* options, glm::vec3 viewer, units::Seconds elapsed)
    {
        const ui::Desktop& desktop = *scene->desktop;
        // The park runs at the speed picked, and stops while paused: its day and calendar, its messages' ages and
        // its simulation all go by its ticks, so a park plays the same however its frames fall.
        // What the player asked applies at the start of the next tick, before the frame's time is counted, and
        // also when no tick runs, so building while paused works.
        if (!scene->actions.waiting.empty() && scene->object_build.valid())
            scene->object_build.wait(); // The build beside the frame reads the objects actions change
        if (!scene->actions.waiting.empty() && scene->people_build.valid())
            scene->people_build.wait(); // And the people, who follow the ground
        simulation::actions::World action_world = park::action_world(scene);
        apply_park_actions(device, scene, assets, options, &action_world);
        if (!scene->actions.told.empty())
            scene->refusal = scene->actions.told.back();
        scene->actions.told.clear();
        scene->prizes.append_range(std::exchange(scene->actions.boxed, { }));
        if (std::exchange(scene->info_after_actions, false))
            if (auto info = desktop.root().find_as<ui::screens::info::InfoPanel>(kInfoName))
                show_info_page(scene, &*info, assets, options);
        if (std::exchange(scene->prop_after_actions, false) && scene->shown_prop)
            if (auto info = desktop.root().find_as<ui::screens::info::InfoPanel>(kInfoName))
                open_prop(scene, &*info, *scene->shown_prop, assets, options, scene->prop_tab);
        const f32 frame_seconds = elapsed.value * simulation::time_factor(scene->park.speed);
        scene->thunder = rct3::park::advance_weather_look(&scene->weather_look, scene->park.weather, scene->park.speed.paused ? 0.0f : elapsed.value, &scene->weather_dice);
        if (scene->rain_strength)
            scene->weather_look.rain = *scene->rain_strength;
        // Nothing runs until the build lists are read: research, fences, animals, themes and lifeguard chairs
        // need them, and the park should not run on without them for however long reading them takes.
        const bool listed = !scene->build.items.valid() || scene->build.items.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
        // A long frame runs at most a few seconds of ticks, so the park catches up rather than stalls; the time
        // past that is dropped, from the calendar as from the simulation.
        constexpr f32 kMostSeconds = 2;
        if (listed)
            scene->sim_time = std::min(scene->sim_time + frame_seconds, kMostSeconds);
        // The animals and their keepers walk the enclosures' tiles.
        const save::model::TerrainGrid& g = scene->grid;
        const auto tile_of = [&g](glm::vec2 p) { return glm::ivec2 { static_cast<i32>(std::floor((p.x - g.origin_x) / g.tile_size_x)), static_cast<i32>(std::floor((p.y - g.origin_z) / g.tile_size_z)) }; };
        const simulation::AnimalGround animal_ground {
            .height = [&g](glm::vec2 p) { return g.height_at(p.x, p.y).value_or(0.0f); },
            .enclosure =
                [&](glm::vec2 p) {
                    const glm::ivec2 t = tile_of(p);
                    return scene->enclosures.at(t.x, t.y);
                },
            .walkable =
                [&](glm::vec2 p) {
                    const glm::ivec2 t = tile_of(p);
                    const auto i = static_cast<usize>(t.y * scene->enclosures.cols + t.x);
                    return scene->animal_walkable.size() != scene->enclosures.tiles.size() || !scene->enclosures.at(t.x, t.y) || scene->animal_walkable[i];
                },
            .somewhere = [&](std::optional<i32> which, random::RandomState& dice) -> std::optional<glm::vec2> {
                // Outside every enclosure, nothing marks where animals may walk.
                const auto open = [&](usize i) { return scene->enclosures.tiles[i] == which && (!which || scene->animal_walkable.size() != scene->enclosures.tiles.size() || scene->animal_walkable[i]); };
                u64 tiles = 0;
                for (usize i = 0; i < scene->enclosures.tiles.size(); ++i)
                    tiles += open(i) ? 1 : 0;
                if (tiles == 0)
                    return std::nullopt;
                for (u64 i = 0, pick = random::below(&dice, tiles); i < scene->enclosures.tiles.size(); ++i)
                    if (open(i) && pick-- == 0)
                    {
                        const auto col = static_cast<f32>(i % static_cast<usize>(scene->enclosures.cols)) + static_cast<f32>(random::unit(&dice));
                        const auto row = static_cast<f32>(i / static_cast<usize>(scene->enclosures.cols)) + static_cast<f32>(random::unit(&dice));
                        return glm::vec2 { g.origin_x + col * g.tile_size_x, g.origin_z + row * g.tile_size_z };
                    }
                return std::nullopt;
            },
            .breeding = [&](std::string_view species) -> std::optional<simulation::AnimalBreeding> {
                if (!items_loaded(&scene->build))
                    return std::nullopt;
                for (const rct3::park::BuildItem& item : scene->build.items.get())
                    if (item.kind == rct3::park::BuildKind::Animal && item.breeding && strings::equals_ignoring_case(item.symbol, species))
                    {
                        const ovl::animal::AnimalBreeding& b = *item.breeding;
                        return simulation::AnimalBreeding { .contentment = { static_cast<f32>(b.contentment) / units::kPercent }, .room = item.care.space, .rest = { static_cast<f32>(b.rest_months) * simulation::kAnimalMonth.value }, .litter = b.litter, .pregnancy = { static_cast<f32>(b.pregnant_months) * simulation::kAnimalMonth.value } };
                    }
                return std::nullopt;
            },
            .tiles = [&](i32 which) { return rct3::park::enclosure_size(&scene->enclosures, which); },
            .name =
                [&](const simulation::Animal& young, std::optional<const simulation::Animal&> father) {
                    if (father)
                        return ui::son_name(&*assets->strings, father->name, father->generation);
                    return ui::new_animal_name(&*assets->strings, young.species, young.male ? ovl::animal::AnimalAge::YoungMale : ovl::animal::AnimalAge::YoungFemale, &scene->looks);
                },
            .grid = { .origin = { g.origin_x, g.origin_z }, .size = { g.tile_size_x, g.tile_size_z }, .cols = scene->enclosures.cols, .rows = scene->enclosures.rows },
        };
        const simulation::BirdGround birds = bird_ground(scene);
        bool fences_worn = false;
        usize born = 0;
        if (scene->simulate)
            take_in_surroundings(scene);
        for (; scene->sim_time >= simulation::kTickSeconds; scene->sim_time -= simulation::kTickSeconds)
        {
            apply_park_actions(device, scene, assets, options, &action_world);
            const TickNews news = run_park_tick(scene, assets, options, &animal_ground, &birds);
            born += news.born;
            fences_worn = news.fences_worn || fences_worn;
        }
        if (fences_worn && fence_wear_changed(scene))
            objects_changed(scene);
        if (born > 0)
            animals_changed(device, scene);
        if (scene->simulate)
            show_simulated_state(scene, assets, options);
        profiling::section("Cars", [&] { place_cars(scene, viewer, rct3::park::view_projection(&scene->camera, aspect(device), scene->seat, scene->seat_across), elapsed, options, &*assets->strings); });
    }

} // namespace rct3::scene::park::frame
