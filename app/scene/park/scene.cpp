// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/park/scene.hpp"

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
#include "scene/park/ground.hpp"
#include "scene/park/holding.hpp"
#include "scene/park/info_panel.hpp"
#include "scene/park/management.hpp"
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

namespace rct3::scene::park
{

    namespace
    {

        namespace skins = ui::game_skins;

        constexpr units::TurnRate kViewTurn { 0.15f }; ///< The round view turns round its attraction at
        constexpr f32 kFocusZoomOut = 2;               ///< A message's camera looks from this many times the round view's distance (ours)
        constexpr f32 kFocusClosest = 20;              ///< But no closer, so a small stall shows with what is round it (ours)
        // Values for photos at photo spots.
        constexpr units::Radians kPhotoPitch { 0.15f }; ///< Down: near eye level
        constexpr f32 kPhotoClosest = 3;                ///< Of the eye from the party
        constexpr f32 kPhotoPersonTall = 1.8f;          ///< Framed from the feet up to this high
        /// Of the pointer between pressing and letting go, in interface units, beyond which it is no click.
        constexpr f32 kClickSlack = 4;
        constexpr i32 kFahrenheit = 1;                            ///< The temperature units option's choice for Fahrenheit
        constexpr std::string_view kTapeFence = "KeepClearFence"; ///< Closes a broken ride off until it is fixed
        constexpr std::string_view kTapeFenceOverlay = "Style\\Vanilla\\style";
        constexpr std::string_view kOk = "SMB_Label_OK";
        constexpr std::string_view kYes = "SMB_Label_Yes";
        constexpr std::string_view kNo = "SMB_Label_No";
        constexpr std::string_view kPrizeName = "prize_won"; ///< The box telling a prize won, one at a time
        constexpr std::string_view kChallengeName = "challenge_offered";
        constexpr glm::vec4 kDeleteMarkColour { 1.0f, 0.35f, 0.3f, 0.9f };

        constexpr units::Seconds kHoverPickInterval { 0.1f }; ///< Between looks at what is under the pointer, for its look

        /// The sky and the light as the day clock shows them, with a look that is fading out over them.
        void show_time_of_day(ParkScene& scene, glm::vec3 viewer)
        {
            const simulation::DayClock& day = scene.day_clock;
            const rct3::park::Daylight light = rct3::park::mixed(rct3::park::daylight(day.shown), rct3::park::daylight(day.faded), day.fade);
            scene.light = { .sun_direction = light.sun_direction, .sun = light.sun, .sky = light.sky, .ground = light.ground };
            const f32 column = rct3::park::sky::sky_column(day.shown);
            const f32 faded = rct3::park::sky::sky_column(day.faded);
            const f32 night = glm::mix(rct3::park::sky::sky_darkness(day.shown), rct3::park::sky::sky_darkness(day.faded), day.fade);
            scene.darkness = night;
            scene.sky_mesh = rct3::park::sky::sky_mesh(scene.sky, { .eye = viewer, .radius = kSkyRadius, .day = column, .faded_day = faded, .fade = day.fade, .night = night, .time = { scene.park_clock }, .tint = rct3::park::weathered(glm::vec3(1.0f), scene.weather_look, 0.6f), .overcast = scene.weather_look.gloom });
            if (!scene.horizon_band.empty())
            {
                const glm::vec4 c = glm::mix(rct3::park::sky::band_colour(scene.horizon_band, column), rct3::park::sky::band_colour(scene.horizon_band, faded), day.fade);
                scene.horizon = { c.r, c.g, c.b, c.a };
            }
            // Clouds hide the sun most and grey the sky; a stroke lights everything up.
            const rct3::park::WeatherLook& weather = scene.weather_look;
            scene.light.sun = rct3::park::weathered(scene.light.sun, weather, 1);
            scene.light.sky = rct3::park::weathered(scene.light.sky, weather, 0.5f);
            scene.light.ground = rct3::park::weathered(scene.light.ground, weather, 0.5f);
            const glm::vec3 horizon = rct3::park::weathered({ scene.horizon.r, scene.horizon.g, scene.horizon.b }, weather, 0.5f);
            scene.horizon = { horizon.r, horizon.g, horizon.b, scene.horizon.a };
            // Far land fades into the horizon's colour, sooner in rain. Chosen by eye.
            constexpr f32 kRainHaze = 2.5f;
            scene.light.haze = horizon;
            scene.light.haze_rate = scene.haze_rate * (1 + kRainHaze * weather.rain);
            scene.light.surface_detail = scene.surface_detail;
        }

    } // namespace

    namespace
    {

        constexpr f32 kRidePullPerNotch = 0.5f; ///< Of the ride camera's pull back, per wheel notch
        constexpr f32 kRidePullMost = 3;        ///< The most it pulls back, which is squared into metres

        /// Whether the object is one of the park's entrances, which a click opens the park's window on.
        bool park_entrance(const ParkScene& scene, const save::model::PlacedObject& o)
        {
            const auto model = scene.models.find(rct3::park::object::model_ref(o));
            return !o.hidden && model != scene.models.end() && model->second.category == std::to_underlying(rct3::park::ItemCategory::ParkEntrance);
        }

        /// What putting a broken path item back new costs: the price of the object it stands as.
        units::Money replace_price(const ParkScene& scene, u64 object)
        {
            const auto o = std::ranges::find(scene.objects, object, &save::model::PlacedObject::id);
            const auto model = o != scene.objects.end() ? scene.models.find(rct3::park::object::model_ref(*o)) : scene.models.end();
            return { model != scene.models.end() ? model->second.price : 0 };
        }

        /// The build lists' item that the park's content entry `id` names, by its place in them; none before they
        /// are read or when they lack it.
        std::optional<usize> content_item(const ParkScene& scene, u64 id)
        {
            const auto entry = std::ranges::find(scene.park_model.content.entries, id, &save::model::AssetRequirement::id);
            if (entry == scene.park_model.content.entries.end() || !scene.build.items.valid() || scene.build.items.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return std::nullopt;
            const std::vector<rct3::park::BuildItem>& catalogue = scene.build.items.get();
            const auto item = std::ranges::find_if(catalogue, [&](const rct3::park::BuildItem& b) { return strings::equals_ignoring_case(b.symbol, entry->symbol) && strings::equals_ignoring_case(b.overlay, entry->overlay_stem); });
            return item != catalogue.end() ? std::optional(static_cast<usize>(item - catalogue.begin())) : std::nullopt;
        }

        /// The string key of the name of the park's content entry `id`, as its build list or path style names it;
        /// empty when neither is known.
        std::string_view content_name(const ParkScene& scene, u64 id)
        {
            if (const auto item = content_item(scene, id))
                return scene.build.items.get()[*item].name_text;
            const auto entry = std::ranges::find(scene.park_model.content.entries, id, &save::model::AssetRequirement::id);
            if (entry == scene.park_model.content.entries.end() || (entry->kind != save::model::AssetKind::PathType && entry->kind != save::model::AssetKind::QueueType))
                return { };
            const auto style = std::ranges::find_if(scene.footpaths.styles, [&](const rct3::park::path::PathStyle& s) { return s.queue == (entry->kind == save::model::AssetKind::QueueType) && strings::equals_ignoring_case(s.name, entry->symbol); });
            return style != scene.footpaths.styles.end() ? std::string_view(style->name_text) : std::string_view { };
        }

        ui::screens::management::ManagementFacts management_facts(const ParkScene& scene)
        {
            const auto broken = simulation::replacement(scene.sim, [&](u64 object) { return replace_price(scene, object); });
            return {
                .park = &scene.park_model,
                .state = &scene.park,
                .people = &scene.people,
                .rides = &scene.rides,
                .broken_items = broken.items,
                .replace_cost = broken.cost,
                .goals = scene.goal_readings,
                .animal_houses = !scene.sim.registry.view<simulation::AnimalHouse>().empty(),
                .staff_looks = scene.staff_looks,
                .zero_time = scene.park.zero_time,
                .research = &scene.research,
                .research_left = scene.research_items ? std::optional(std::span<const simulation::ResearchItem>(*scene.research_items)) : std::nullopt,
                .research_name = [&scene](u64 id) { return content_name(scene, id); },
                .species_name =
                    [&scene](std::string_view species) {
                        if (!scene.build.items.valid() || scene.build.items.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                            return std::string_view { };
                        const std::vector<rct3::park::BuildItem>& catalogue = scene.build.items.get();
                        const auto item = std::ranges::find_if(catalogue, [&](const rct3::park::BuildItem& b) { return b.kind == rct3::park::BuildKind::Animal && strings::equals_ignoring_case(b.symbol, species); });
                        return item != catalogue.end() ? std::string_view(item->group_text) : std::string_view { };
                    },
                .takings =
                    [&scene](u64 id) {
                        ui::screens::management::AttractionTakings t;
                        for (const auto [e, a] : scene.sim.registry.view<simulation::Attraction>().each())
                            if (id != 0 && a.saved == id)
                                t = { .income = t.income + a.income, .customers = t.customers + a.customers };
                        return t;
                    },
                .campaign = scene.campaign,
            };
        }

        /// Marks the simulated rides and stalls that do not fit the scenery round them, for the park's inspector.
        // shortcut: judged as the park opens and each month, so a ride or stall placed since waits till then; judge
        // on placing too if players notice.
        void judge_themes(ParkScene& scene)
        {
            const std::vector<u64> off = simulation::off_theme_attractions(scene.rides, scene.objects, scene.build.items.get());
            for (auto [e, attraction] : scene.sim.registry.view<simulation::Attraction>().each())
                attraction.off_theme = attraction.saved != 0 && std::ranges::contains(off, attraction.saved);
            scene.themes_judged = true;
        }

        /// The attraction whose saved id is `id`, as messages name their subject.
        std::optional<rct3::park::AttractionRef> attraction_with(const ParkScene& scene, u64 id)
        {
            using Kind = rct3::park::AttractionRef::Kind;
            if (const auto ride = std::ranges::find(scene.rides.rides, id, [](const save::model::Ride& r) { return r.base.id; }); ride != scene.rides.rides.end())
                return rct3::park::AttractionRef { Kind::Ride, static_cast<usize>(ride - scene.rides.rides.begin()) };
            if (const auto stall = std::ranges::find(scene.rides.stalls, id, [](const save::model::Stall& s) { return s.base.id; }); stall != scene.rides.stalls.end())
                return rct3::park::AttractionRef { Kind::Stall, static_cast<usize>(stall - scene.rides.stalls.begin()) };
            return std::nullopt;
        }

        /// What the pointer is on: an attraction, a person of the shown people, a prop of the objects or a zoo
        /// animal, in its crate or out.
        struct Picked
        {
            std::optional<rct3::park::AttractionRef> attraction;
            std::optional<usize> person;
            std::optional<save::model::PlacedObjectIndex> prop;
            std::optional<entt::entity> animal;
        };

        /// What is under the pointer at `at`, in interface units on a screen of `size`: the nearest of an
        /// attraction, a prop and a person.
        Picked picked_at(const ParkScene& scene, ui::Point at, ui::Point size)
        {
            if (size.x <= 0 || size.y <= 0)
                return { };
            const glm::vec2 ndc { 2 * at.x / size.x - 1, 1 - 2 * at.y / size.y };
            const rct3::park::Ray ray = rct3::park::view_ray(scene.camera, size.x / size.y, ndc);
            // What is hidden cannot be clicked.
            if (scene.pick_boxes_of != scene.objects.size())
                place_objects(scene);
            const auto object = rct3::park::object::pick_object(ray, scene.pick_boxes, scene.grid, [&](usize i) {
                const save::model::PlacedObject& o = scene.objects[i];
                return scene.show_scenery && !o.hidden && (scene.attractions.contains(o.id) || o.fixture || clickable_prop(scene, o) || park_entrance(scene, o));
            });
            std::vector<glm::mat4> placements;
            if (scene.show_people)
            {
                placements.reserve(scene.shown_people.size());
                for (const ShownPerson& p : scene.shown_people)
                    placements.push_back(scene.simulate && p.guest != entt::null ? glm::translate(glm::mat4(1.0f), standing_at(scene, p)) : p.pose.world);
            }
            const auto person = rct3::park::object::pick_person(ray, placements, scene.grid);
            // An animal is hit in the box round its body at rest, a crate in about the crate's.
            std::optional<entt::entity> animal;
            f32 animal_distance = rct3::park::object::ground_hit(ray, scene.grid).value_or(rct3::park::kFar);
            const auto hit_animal = [&](entt::entity e, const glm::mat4& world, glm::vec3 low, glm::vec3 high) {
                const glm::mat4 back = glm::inverse(world);
                const rct3::park::Ray local { glm::vec3(back * glm::vec4(ray.origin, 1.0f)), glm::vec3(back * glm::vec4(ray.direction, 0.0f)) };
                if (const auto t = rct3::park::object::box_hit(local, low, high); t && *t < animal_distance)
                {
                    animal_distance = *t;
                    animal = e;
                }
            };
            if (scene.show_scenery)
            {
                const DrawnAnimals& drawn = scene.drawn_animals;
                for (usize i = 0; i < drawn.placed.size() && i < drawn.placed_animals.size(); ++i)
                    hit_animal(drawn.placed_animals[i], drawn.placed[i].world, drawn.placed[i].body->low, drawn.placed[i].body->high);
                constexpr glm::vec3 kCrateHalf { 0.8f, 1.6f, 0.8f };
                for (const entt::entity e : drawn.crated)
                    if (const auto* pose = scene.sim.registry.try_get<simulation::Pose>(e))
                        hit_animal(e, glm::translate(glm::mat4(1.0f), pose->position), { -kCrateHalf.x, 0, -kCrateHalf.z }, kCrateHalf);
                // A toy, in about its size; it opens its own window as an animal does.
                constexpr glm::vec3 kToyHalf { 0.5f, 0.8f, 0.5f };
                for (const auto [e, toy, pose] : scene.sim.registry.view<const simulation::Toy, const simulation::Pose>().each())
                    hit_animal(e, glm::translate(glm::mat4(1.0f), pose.position), { -kToyHalf.x, 0, -kToyHalf.z }, kToyHalf);
            }
            // Scenery's boxes are loose round its models, so an animal seen through one takes the click; only a
            // nearer attraction or person keeps it.
            const bool attraction_first = object && object->distance < animal_distance && scene.attractions.contains(scene.objects[object->index].id);
            if (animal && (!person || animal_distance < person->distance) && !attraction_first)
                return { .animal = animal };
            if (person && (!object || person->distance < object->distance))
                return { .attraction = std::nullopt, .person = person->index, .prop = std::nullopt };
            // A fence the park built takes the click and does nothing with it, as in the game; a changing room
            // opens its panel.
            if (!object || (scene.objects[object->index].fixture && !pool_room(scene, scene.objects[object->index])))
                return { };
            const auto owner = scene.attractions.find(scene.objects[object->index].id);
            if (owner != scene.attractions.end())
                return { .attraction = owner->second, .person = std::nullopt, .prop = std::nullopt };
            return { .attraction = std::nullopt, .person = std::nullopt, .prop = save::model::PlacedObjectIndex { object->index } };
        }

        /// The people as the map draws them.
        rct3::park::MapPeople map_people(const ParkScene& scene)
        {
            rct3::park::MapPeople shown;
            shown.people.reserve(scene.shown_people.size());
            for (const ShownPerson& p : scene.shown_people)
                shown.people.push_back({ { p.pose.world[3].x, p.pose.world[3].z }, p.staff });
            for (const auto [_, patrol] : scene.sim.registry.view<const simulation::staff::Patrol>().each())
                shown.patrol_tiles.insert(shown.patrol_tiles.end(), patrol.tiles.begin(), patrol.tiles.end());
            return shown;
        }

        /// The running totals the weekly graphs are counted from: guests come in at the gates and what the
        /// attractions have taken, both since the park was opened, as the simulation counts them. Where money
        /// never runs out the park books nothing, so its takings count nought.
        std::pair<i64, i64> week_totals(const ParkScene& scene)
        {
            i64 intake = 0;
            if (const auto* gate = scene.sim.registry.ctx().find<simulation::Turnstile>())
                for (const u32 n : gate->in)
                    intake += n;
            i64 income = 0;
            if (scene.park.cash)
                for (const auto [e, attraction] : scene.sim.registry.view<const simulation::Attraction>().each())
                    income += attraction.income.value;
            return { intake, income };
        }

        /// Whether a tool's panel is out at the bottom of the screen. A ride's doors are placed with none.
        bool tool_panel_out(const ParkScene& scene)
        {
            const bool placing = scene.placing.item && (scene.placing.step == RidePlacing::Step::Ride || scene.placing.step == RidePlacing::Step::Scenery);
            const bool land = scene.land.tool == LandTools::Tool::Shape || scene.land.tool == LandTools::Tool::Paint || scene.land.tool == LandTools::Tool::Buy;
            return scene.building.ride || placing || land || footpath_panel_open(scene) || pool_panel_open(scene) || scene.deleting.tool == DeleteTools::Tool::Area || scene.structures.tool != StructureTools::Tool::None;
        }

        /// Puts the window of a ride, a stall, a person or a piece of scenery away.
        void hide_info(ParkScene& scene)
        {
            if (auto info = scene.desktop->root().find_as<ui::screens::info::InfoPanel>(kInfoName); info && info->visible)
                info->hide();
            scene.shown.reset();
            scene.shown_person.reset();
            scene.shown_prop.reset();
            scene.shown_animal.reset();
            scene.shown_party.clear();
        }

        /// One panel at a time at the bottom of the screen: puts the tool out away, with its panel. A ride's doors
        /// being placed stay out with `keep_doors`.
        void put_tools_away(ParkScene& scene, bool keep_doors = false)
        {
            track::close_track_building(scene);
            if (!keep_doors || scene.placing.step == RidePlacing::Step::Ride || scene.placing.step == RidePlacing::Step::Scenery)
                stop_ride_placing(scene);
            close_footpath_panel(scene);
            stop_land_tools(scene);
            stop_deleting(scene);
            stop_structure_tools(scene);
            stop_pooling(scene);
            stop_enclosing(scene);
            scene.ride_looks.ride.reset();
        }
    } // namespace

    save::model::AttractionCommon* attraction_common(ParkScene& scene, rct3::park::AttractionRef ref)
    {
        if (ref.kind == rct3::park::AttractionRef::Kind::Stall)
            return ref.index < scene.rides.stalls.size() ? &scene.rides.stalls[ref.index].base : nullptr;
        return ref.index < scene.rides.rides.size() ? &scene.rides.rides[ref.index].base : nullptr;
    }

    bool clickable_prop(const ParkScene& scene, const save::model::PlacedObject& o)
    {
        if (scene.attractions.contains(o.id) || o.fixture)
            return false;
        const auto model = scene.models.find(rct3::park::object::model_ref(o));
        return model != scene.models.end() && rct3::park::is_prop(model->second.category) && rct3::park::object::on_owned_land(o, model->second.squares, scene.grid);
    }

    bool typing(const ParkScene& scene)
    {
        // A label has the focus only while its text is selected for copying, and Control+C is a game key too.
        const ui::Widget* focus = scene.desktop ? core::as_pointer(scene.desktop->keyboard_focus()) : nullptr;
        return dynamic_cast<const ui::widgets::EditBox*>(focus) != nullptr || dynamic_cast<const ui::widgets::Label*>(focus) != nullptr;
    }

    bool ripple_at(ParkScene& scene, ui::Point at, ui::Point size)
    {
        if (size.x <= 0 || size.y <= 0)
            return false;
        const glm::vec2 ndc { 2 * at.x / size.x - 1, 1 - 2 * at.y / size.y };
        return ripple_park_water(scene.water, rct3::park::view_ray(scene.camera, size.x / size.y, ndc), scene.grid);
    }

    simulation::actions::World action_world(ParkScene& scene)
    {
        static const std::vector<rct3::park::BuildItem> kNothingListed;
        static const std::vector<std::string> kNoTricks;
        const bool listed = scene.build.items.valid() && scene.build.items.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
        return { .sim = scene.sim,
                 .park = scene.park,
                 .model = scene.park_model,
                 .rides = scene.rides,
                 .research = scene.research,
                 .research_items = scene.research_items,
                 .ledger_month = scene.ledger_month,
                 .day_clock = scene.day_clock,
                 .carried = scene.carried,
                 .unjoined_stalls = scene.placing.unjoined_stalls,
                 .track_rules = scene.track_rules,
                 .courses = scene.courses,
                 .pools = scene.pools,
                 .building = scene.building.ride,
                 .readying = scene.readying,
                 .shows = scene.shows,
                 .people = scene.people,
                 .staff_walkers = scene.staff_walkers,
                 .wardrobe = scene.wardrobe,
                 .costumes_given = scene.costumes_given,
                 .simulating = scene.simulate,
                 .objects = scene.objects,
                 .changed = scene.actions.changed,
                 .grid = scene.grid,
                 .enclosures = scene.enclosures,
                 .train_kinds = scene.train_kinds,
                 .car_fits = scene.car_fits,
                 .models = scene.models,
                 .placed = scene.placed,
                 .bins = scene.bins,
                 .signs = scene.signs,
                 .sandbox = scene.game.sandbox,
                 .paths = scene.footpaths.paths,
                 .water = scene.footpaths.water,
                 .waterfalls = scene.footpaths.waterfalls,
                 .stroke = scene.land.shaping,
                 .path_styles = scene.footpaths.styles,
                 .pool_extras = scene.scenery_pool_extras,
                 .build_items = listed ? scene.build.items.get() : kNothingListed,
                 .show_tricks = scene.placing.trick_names ? *scene.placing.trick_names : kNoTricks,
                 .track_catalogues = scene.building.catalogues,
                 .platform_names = scene.building.platform_names };
    }

    void update_park_scene(render::Device& device, ParkScene& scene, ui::InterfaceAssets& assets, const config::game::GameOptions& options, const ParkInput& given_input, const ui::KeyboardState& keyboard, units::Seconds elapsed)
    {
        // While a tutorial step limits the controls, keys that would start something it did not ask for are
        // dropped; moving the camera, pausing, closing and leaving stay.
        ParkInput limited_input;
        if (scene.desktop->limit)
        {
            limited_input = given_input;
            std::erase_if(limited_input.commands, [](ui::PlayCommand c) {
                using enum ui::PlayCommand;
                return std::ranges::contains(std::array { NextCoasterCamType, NextRideCamera, PreviousRideCamera, NextRide, PreviousRide, ToggleRideCamera, FlattenTerrainSmooth, FlattenTerrain, UndoPlacing }, c);
            });
        }
        const ParkInput& input = scene.desktop->limit ? limited_input : given_input;
        // The ground is built before the models that give the rides' and stalls' paving its size are read.
        if (scene.footpaths.pavings_stale)
            profiling::section("Ground", [&] { rebuild_ground(device, scene, assets); });
        profiling::section("LedSigns", [&] { update_led_signs(device, scene, assets); });
        const f32 scale = scale_for(device, scene);
        const render::Extent extent = device.extent();
        ui::Desktop& desktop = *scene.desktop;
        desktop.layout({ 0, 0, static_cast<f32>(extent.width) / scale, static_cast<f32>(extent.height) / scale });

        // Escape closes what is on top, one thing a press: a person held is put down and a ride left; then the window
        // on top (an item list empties its search first), the open menu, a path trail going on, the tool out with
        // its panel, and the window of a ride or a person. With nothing left it asks to leave, as the guide's quit
        // does, and with that question open it answers it. A window being typed in takes the key itself.
        const bool asking = desktop.root().find(kQuestionName).has_value();
        ui::KeyboardState keys = keyboard;
        const auto is_escape = [](const ui::KeyPress& k) { return k.key == ui::Key::Escape; };
        if (!asking && std::ranges::any_of(keys.presses, is_escape))
        {
            const auto window_of = [&](ui::Widget* w) {
                while (w != nullptr && w->parent() != nullptr && w->parent() != &desktop.root())
                    w = w->parent();
                return w != nullptr && w->name() != kGuideName ? dynamic_cast<ui::widgets::Window*>(w) : nullptr;
            };
            ui::widgets::Window* top = nullptr;
            const auto children = desktop.root().children();
            for (auto it = children.rbegin(); it != children.rend() && top == nullptr; ++it)
                if (auto* window = window_of(it->get()); window != nullptr && window->visible && !window->closing())
                    top = window;
            const auto focus = desktop.keyboard_focus();
            auto tools = desktop.root().find_as<ui::screens::park_view::ToolRow>(kToolsName);
            const bool tool_out = ride_placing(scene) || scene.building.ride || scene.structures.tool != StructureTools::Tool::None || scene.deleting.tool != DeleteTools::Tool::None || scene.pooling.item || scene.enclosing.item || land_tool(scene) || tool_panel_out(scene);
            bool taken = true;
            if (scene.holding)
                hold_person(scene, { }, { }, Hold::GiveBack);
            else if (scene.riding_along())
                stop_riding(scene);
            else if (focus && window_of(&*focus) != nullptr)
                taken = false; // Left in for the window typed in
            else if (top != nullptr)
                top->on_key({ .key = ui::Key::Escape });
            else if (tools && tools->open_menu())
                tools->close_menu();
            else if (drop_footpath_trail(scene))
                ;
            else if (tool_out)
                put_tools_away(scene);
            else if (auto info = desktop.root().find_as<ui::screens::info::InfoPanel>(kInfoName); info && info->visible)
                hide_info(scene);
            else
                ask_leave(scene, *assets.strings, assets.palette);
            if (taken)
                std::erase_if(keys.presses, is_escape);
        }

        // A stall's window shows what it sells by name and picture once those are read.
        if (!scene.carried_read && scene.shown && scene.shown->kind == rct3::park::AttractionRef::Kind::Stall)
        {
            load_carried(device, scene, assets);
            if (auto info = desktop.root().find_as<ui::screens::info::InfoPanel>(kInfoName))
                show_info_page(scene, *info, assets, options);
        }

        ui::PointerState pointer = input.pointer;
        pointer.position = { pointer.position.x / scale, pointer.position.y / scale };
        scene.current_fonts = &ui::fonts_for(device, assets, desktop.root().rect().width());
        const bool over_interface = profiling::section("Interface", [&] { return desktop.update(pointer, keys, { elapsed, scene.current_fonts }); });
        if (auto guide = desktop.root().find_as<ui::screens::tutorial::TutorialGuide>(kGuideName))
        {
            // What the player built: objects, and each ride's track pieces.
            usize built = scene.objects.size();
            for (const save::model::Ride& r : scene.rides.rides)
                built += r.track ? r.track->pieces.size() : 0;
            guide->lead(desktop, built);
            // The usual view: the normal mode, looking half way down.
            if (guide->take_normal_camera())
            {
                scene.tutorial_camera = true;
                scene.camera.pitch = glm::quarter_pi<f32>();
            }
        }
        else
            desktop.limit.reset();
        // Riding along, the park takes no clicks: the whole screen counts as interface.
        const bool over = over_interface || scene.riding_along();
        if (auto panel = scene.riding_along() ? desktop.root().find_as<ui::screens::park_view::RideCameraPanel>(kRideCameraName) : std::nullopt)
        {
            const glm::vec2 moved(input.pointer.position.x - scene.last_pointer.x, input.pointer.position.y - scene.last_pointer.y);
            panel->pointer_moved(glm::length(moved) / scale);
            // Dragging over the view looks round from the seat, the way the pointer goes; a drag begun on the panel
            // does not. In the DartCam the pointer aims the sights instead, the farther from the middle of the view
            // the farther off the animal, and holding the right button narrows them.
            const bool dartcam = scene.riding_animal && scene.animal_eye == AnimalEye::DartCam;
            const glm::vec2 screen(desktop.root().rect().width() * scale, desktop.root().rect().height() * scale);
            const f32 pitch = options.flag(config::game::GameOption::InvertRideCameraY) ? -1.0f : 1.0f;
            if (!input.pointer.down)
                scene.ride_dragging = false;
            else if (!over_interface && !scene.ride_dragging)
            {
                scene.ride_dragging = true;
                // A click over the DartCam's view fires a dart where its sights are.
                if (dartcam && scene.seat)
                {
                    scene.darts.push_back({ .at = glm::vec3((*scene.seat)[3]), .velocity = glm::normalize(glm::vec3((*scene.seat)[2])) * kDartSpeed.value, .left = kDartLife });
                    ++scene.darts_fired;
                }
            }
            else if (scene.ride_dragging && !dartcam)
                scene.ride_turn = rct3::park::look_round_limited(scene.ride_turn + glm::vec2(-moved.x / screen.x, -pitch * moved.y / screen.y) * rct3::park::kRideLookPerScreen);
            if (dartcam && screen.x > 0 && screen.y > 0)
            {
                const glm::vec2 off = (glm::vec2(input.pointer.position.x, input.pointer.position.y) - screen / 2.0f) / (screen / 2.0f);
                scene.ride_turn = glm::clamp(glm::vec2(-off.x, -pitch * off.y), -1.0f, 1.0f) * kDartCamAim.value;
                scene.dartcam_zoom = std::clamp(scene.dartcam_zoom + (input.right ? 1.0f : -1.0f) * elapsed.value / kDartCamZooming.value, 0.0f, 1.0f);
            }
            if (!over_interface)
                scene.ride_pull = std::clamp(scene.ride_pull - input.pointer.wheel.y * kRidePullPerNotch, 0.0f, kRidePullMost);
            scene.last_pointer = input.pointer.position;
            // The DartCam's animal once in a crate or home again: on to the next loose one, else back.
            if (const std::vector<entt::entity> loose = dartcam ? loose_animals(scene) : std::vector<entt::entity> { }; dartcam && !std::ranges::contains(loose, *scene.riding_animal) && !loose.empty() && std::ranges::contains(scene.drawn_animals.placed_animals, loose.front()))
                ride_animal(scene, assets, loose.front(), AnimalEye::DartCam);
            else if ((dartcam && !std::ranges::contains(loose, *scene.riding_animal)) || (scene.riding_person && *scene.riding_person >= scene.shown_people.size()) || (scene.riding_animal && !std::ranges::contains(scene.drawn_animals.placed_animals, *scene.riding_animal)))
                stop_riding(scene);
            if (const auto action = panel->take_action())
                ride_action(scene, assets, *action);
        }
        // Darts fly on, falling a little, till they strike the ground or a loose animal, which falls asleep; one
        // that strikes nothing is gone after a while. Only loose animals take a dart; others it passes by.
        if (!scene.darts.empty())
        {
            const std::vector<entt::entity> loose = loose_animals(scene);
            const DrawnAnimals& drawn = scene.drawn_animals;
            std::erase_if(scene.darts, [&](Dart& dart) {
                const glm::vec3 from = dart.at;
                dart.velocity.y -= kDartFall * elapsed.value;
                dart.at += dart.velocity * elapsed.value;
                const f32 length = glm::distance(from, dart.at);
                const rct3::park::Ray ray { from, length > 0 ? (dart.at - from) / length : glm::vec3(0, -1, 0) };
                f32 nearest = scene.grid.height_at(dart.at.x, dart.at.z).value_or(-rct3::park::kFar) >= dart.at.y ? length : length + 1;
                std::optional<entt::entity> struck;
                for (usize i = 0; i < drawn.placed.size() && i < drawn.placed_animals.size(); ++i)
                {
                    if (!std::ranges::contains(loose, drawn.placed_animals[i]))
                        continue;
                    const glm::mat4 back = glm::inverse(drawn.placed[i].world);
                    const rct3::park::Ray local { glm::vec3(back * glm::vec4(ray.origin, 1.0f)), glm::vec3(back * glm::vec4(ray.direction, 0.0f)) };
                    if (const auto t = rct3::park::object::box_hit(local, drawn.placed[i].body->low, drawn.placed[i].body->high); t && *t <= nearest)
                    {
                        nearest = *t;
                        struck = drawn.placed_animals[i];
                    }
                }
                if (nearest > length)
                    return (dart.left -= elapsed).value <= 0;
                fire_park_particles(scene.particles, "Dust", ray.origin + ray.direction * nearest, glm::vec3(0, 1, 0));
                if (struck)
                    simulation::actions::ask(scene.actions, scene.sim, simulation::actions::TranquiliseAnimal { .animal = *struck });
                return true;
            });
        }
        if (!scene.riding_along())
            profiling::section("Camera", [&] { move_camera(scene, input, over, options, elapsed); });
        scene.zooming = input.zoom_in_key == input.zoom_out_key ? 0 : (input.zoom_in_key ? 1 : -1);
        auto info = desktop.root().find_as<ui::screens::info::InfoPanel>(kInfoName);
        // What a click would open, for the pointer's look; not looked at every frame, as picking walks the park.
        scene.since_hover_pick += elapsed;
        if (over || !pointer.present || !info || scene.turning || scene.dragging)
            scene.hover_pickable = false;
        else if (scene.since_hover_pick >= kHoverPickInterval)
        {
            const profiling::Scope zone("HoverPick");
            const ui::Rect screen = desktop.root().rect();
            const Picked picked = picked_at(scene, pointer.position, { screen.width(), screen.height() });
            scene.hover_pickable = picked.person || picked.attraction || picked.prop || picked.animal;
            scene.since_hover_pick = { };
        }
        if (info)
        {
            const profiling::Scope zone("InfoPanel");
            mark_train(scene, *info);
            // A double click on a ride's round view rides along on it, as the ride camera key does; on an
            // animal's, AnimalCam goes with it.
            const bool view_double = info->take_view_double_click() && !scene.riding_along();
            if (view_double && scene.shown && scene.shown->kind == rct3::park::AttractionRef::Kind::Ride)
                ride_cam(scene, assets, scene.shown->ride());
            else if (view_double && scene.shown_animal)
                ride_animal(scene, assets, *scene.shown_animal, AnimalEye::Follow);
            // Pressing the park puts open colours away without picking.
            if ((pointer.down || input.right) && !over && info->painting())
                info->close_palette();
            // A stroke paints the patrol area while the left button is held over the park; its page shows the area
            // again when the stroke ends.
            const ui::Rect view = desktop.root().rect();
            if (paint_patrol(scene, pointer.position, { view.width(), view.height() }, pointer.down && !input.right && !input.middle && (scene.patrol_stroke || !over)))
                show_info_page(scene, *info, assets, options);
            // A toy's window goes once the toy wears through, and shows it again as it wears or is played with.
            if (scene.shown_animal && !scene.sim.registry.valid(*scene.shown_animal))
                hide_info(scene);
            else if (const auto* toy = scene.shown_animal ? scene.sim.registry.try_get<simulation::Toy>(*scene.shown_animal) : nullptr)
                if (toy->condition.value != scene.shown_toy.condition.value || (toy->player != entt::null) != scene.shown_toy.played_with)
                    show_info_page(scene, *info, assets, options);
            // An animal's window shows what it does again once it goes into or out of its crate, or gets out, and
            // shows guests' thoughts about it and its adopters as they change.
            if (const auto* shown = scene.shown_animal ? scene.sim.registry.try_get<simulation::Animal>(*scene.shown_animal) : nullptr)
                if (scene.shown_animal_doing != animal_doing(scene.sim.registry, *scene.shown_animal, *shown))
                    show_info_page(scene, *info, assets, options);
            // A person picked up hangs over what the pointer is on; a right click puts them back.
            hold_person(scene, pointer.position, { view.width(), view.height() }, input.right && !over ? Hold::GiveBack : Hold::Carry);
            // A stroke over the ground while the path panel shows its controls lays paths on every tile it spans.
            const bool going = !scene.footpaths.brush.empty() || scene.footpaths.slope_press.has_value();
            footpath_drag(scene, pointer.position, { view.width(), view.height() }, { .down = pointer.down && !input.middle && (going || !over), .over_interface = over, .shift = input.shift, .control = input.control, .cancel = input.right });
            // The tools below work with the left button alone.
            const ToolInput tool_input { .down = pointer.down && !input.right && !input.middle, .over_interface = over, .shift = input.shift };
            update_ride_looks(device, scene, assets);
            update_ride_placing(device, scene, assets, pointer.position, { view.width(), view.height() }, tool_input, input.commands);
            update_land_tools(device, scene, assets, pointer.position, { view.width(), view.height() }, tool_input, elapsed);
            update_enclosing(device, scene, assets, pointer.position, { view.width(), view.height() }, tool_input);
            update_pooling(device, scene, assets, pointer.position, { view.width(), view.height() }, tool_input, typing(scene) ? std::span<const ui::PlayCommand> { } : std::span(input.commands));
            // The area delete tool marks the tiles a drag spans; its panel clears them or deletes what stands there.
            DeleteTools& deleting = scene.deleting;
            const bool area = deleting.tool == DeleteTools::Tool::Area;
            const auto tile = area && !over ? ground_tile(scene, pointer.position, { view.width(), view.height() }) : std::nullopt;
            if (area && pointer.down && !input.right && !input.middle && (deleting.dragging || tile))
            {
                if (!deleting.dragging)
                    deleting.corner = tile;
                deleting.dragging = true;
                if (tile)
                    deleting.other = tile;
            }
            else
                deleting.dragging = false;
            if (auto panel = desktop.root().find_as<ui::screens::build::DeleteAreaPanel>(kDeleteAreaName); panel && area)
            {
                panel->set_marked(deleting.corner.has_value());
                const auto asked = panel->take_action();
                if (asked == ui::screens::build::DeleteAreaAction::Delete && deleting.corner && deleting.other)
                    delete_area(scene, assets, *deleting.corner, *deleting.other);
                if (asked)
                {
                    deleting.corner.reset();
                    deleting.other.reset();
                }
            }
            std::optional<std::array<i32, 4>> marks;
            if (area && deleting.corner && deleting.other)
                marks = std::array { std::min(deleting.corner->col, deleting.other->col), std::min(deleting.corner->row, deleting.other->row), std::max(deleting.corner->col, deleting.other->col), std::max(deleting.corner->row, deleting.other->row) };
            else if (tile)
                marks = std::array { tile->col, tile->row, tile->col, tile->row };
            if (marks != deleting.drawn)
            {
                rct3::park::TerrainMesh mesh;
                if (marks)
                    rct3::park::tile_marks(mesh, scene.grid, (*marks)[0], (*marks)[1], (*marks)[2], (*marks)[3], rct3::park::TilePart::Whole, kDeleteMarkColour);
                set_view_lines(device, scene.delete_marks, mesh);
                deleting.drawn = marks;
            }
            update_structure_tools(device, scene, assets, pointer.position, { view.width(), view.height() }, tool_input, input.commands);
            // What the delete menu's tool takes at `at`: an attraction is asked about first; a changing room, a prop
            // or a path goes at once, and the tool stays out.
            const auto delete_under = [&](ui::Point at, ui::Point size) {
                const Picked picked = picked_at(scene, at, size);
                if (picked.attraction)
                    ask_demolish(scene, *assets.strings, assets.palette, { *picked.attraction });
                else if (const auto room = picked.prop ? pool_room(scene, scene.objects[picked.prop->value]) : std::nullopt)
                    simulation::actions::ask(scene.actions, scene.sim, simulation::actions::RemovePoolRoom { .room = { scene.pools.rooms[*room].col, scene.pools.rooms[*room].row } });
                else if (picked.prop)
                    ask_delete_props(scene, std::span(&*picked.prop, 1));
                else if (const auto path = footpath_at(scene, at, size))
                    remove_footpaths(scene, assets, std::span(&*path, 1));
                // What was taken stays among the objects, hidden: the tools out see its room free again.
                scene.placing.solids_of.reset();
                scene.footpaths.solids_of.reset();
            };
            // A click is the left button pressed and let go over the park without the pointer going far.
            if (pointer.down && !scene.press && !over && !input.right && !input.middle)
            {
                scene.press = pointer.position;
                scene.stroke.clear();
            }
            // While pressed, the pointer's way over a pool's water, for the waves it may draw there.
            if (pointer.down && scene.press && view.width() > 0 && view.height() > 0)
            {
                const glm::vec2 ndc { 2 * pointer.position.x / view.width() - 1, 1 - 2 * pointer.position.y / view.height() };
                const rct3::park::Ray ray = rct3::park::view_ray(scene.camera, view.width() / view.height(), ndc);
                if (const auto hit = rct3::park::water::water_hit(ray, scene.water.surface))
                    if (const glm::vec3 at = ray.origin + ray.direction * *hit; rct3::park::pools::on_pool_water(scene.pools, scene.grid, { at.x, at.z }))
                        scene.stroke.push_back({ at.x, at.z, scene.clock });
            }
            if (!pointer.down && scene.press)
            {
                const ui::Point from = *std::exchange(scene.press, std::nullopt);
                const bool still = std::abs(pointer.position.x - from.x) <= kClickSlack && std::abs(pointer.position.y - from.y) <= kClickSlack;
                const ui::Rect screen = desktop.root().rect();
                // While the path panel shows its controls, a click on the ground picks where the path starts.
                // While painting a patrol area, the left button paints and does not pick.
                if (scene.holding)
                    hold_person(scene, pointer.position, { screen.width(), screen.height() }, still && !over ? Hold::PutDown : Hold::Carry);
                else if (painting_patrol(scene) || land_tool(scene) || scene.deleting.tool == DeleteTools::Tool::Area || scene.structures.tool == StructureTools::Tool::Grab || scene.enclosing.item || scene.pooling.item)
                    ;
                else if (!still && scene.deleting.tool == DeleteTools::Tool::None && scene.structures.tool == StructureTools::Tool::None && !ride_placing(scene) && !scene.building.ride)
                {
                    // With no tool out, a line or a circle drawn on a pool's water makes waves or a whirlpool there.
                    if (auto wave = rct3::park::pools::drawn_wave(scene.pools, scene.grid, scene.stroke, scene.park_clock))
                    {
                        constexpr usize kMostDrawn = rct3::park::pools::kMaxPoolWaves / 2; ///< Chosen by eye: the rest are the machines'
                        if (scene.drawn_waves.size() >= kMostDrawn)
                            scene.drawn_waves.erase(scene.drawn_waves.begin());
                        scene.drawn_waves.push_back(*wave);
                    }
                }
                else if (still && !over && scene.deleting.tool == DeleteTools::Tool::One)
                    delete_under(pointer.position, { screen.width(), screen.height() });
                else if (still && !over && (structure_tools_click(scene) || ride_placing_click(device, scene, assets) || track::track_building_click(scene, assets, pointer.position, { screen.width(), screen.height() })))
                    ;
                else if (still && !over && !footpath_click(scene, pointer.position, { screen.width(), screen.height() }, input.control) && !footpath_panel_open(scene) && !scene.building.ride)
                {
                    // Not with the path panel or track building out: a click they did not take would open a window
                    // in their place and put them away.
                    const Picked picked = picked_at(scene, pointer.position, { screen.width(), screen.height() });
                    // A crate is opened by a click on it, with no window, and one round a darted animal is picked up
                    // to carry home; an animal out of it opens its window.
                    const auto* clicked = picked.animal ? scene.sim.registry.try_get<simulation::Animal>(*picked.animal) : nullptr;
                    if (clicked != nullptr && clicked->job == simulation::AnimalJob::Crated)
                        simulation::actions::ask(scene.actions, scene.sim, simulation::actions::OpenCrate { .animal = *picked.animal });
                    else if (clicked != nullptr && clicked->job == simulation::AnimalJob::AwaitingPickup)
                        (void)pick_up_animal(scene, *picked.animal);
                    else if (picked.animal)
                        open_animal(scene, *info, *picked.animal, assets, options);
                    else if (picked.person)
                        open_person(scene, *info, *picked.person, assets, options);
                    else if (picked.attraction)
                        open_info(scene, *info, *picked.attraction, assets, options);
                    else if (picked.prop)
                    {
                        // An entrance opens the park's window, and its own panel too on the park's land.
                        const save::model::PlacedObject& o = scene.objects[picked.prop->value];
                        if (park_entrance(scene, o))
                            open_management_window(desktop, ui::screens::management::ManagementTopic::ParkOperations, 0, management_facts(scene), *assets.strings, assets.palette, info_units(assets, options));
                        // A changing room's window opens on the tab last open in one.
                        if (pool_room(scene, o))
                            open_prop(scene, *info, *picked.prop, assets, options, scene.room_tab.value_or(ui::screens::info::SceneryTab::RoomDetails));
                        else if (clickable_prop(scene, o))
                            open_prop(scene, *info, *picked.prop, assets, options);
                    }
                    else
                        ripple_at(scene, pointer.position, { screen.width(), screen.height() });
                }
            }
            if (input.right || input.middle)
                scene.press.reset();
            // A right click deletes what is under the pointer with the tools that build or place things one by one, as
            // the delete menu's tools do, and with the structure and land tools; the tool stays out. Escape puts
            // any away.
            if (input.right && !scene.right_press && !over)
                scene.right_press = pointer.position;
            else if (!input.right && scene.right_press)
            {
                const ui::Point from = *std::exchange(scene.right_press, std::nullopt);
                const ui::Rect screen = desktop.root().rect();
                // Only a still click: a right drag moves the camera and leaves the tool out, as in the game.
                const bool still = std::abs(pointer.position.x - from.x) <= kClickSlack && std::abs(pointer.position.y - from.y) <= kClickSlack;
                if (!still)
                    ;
                else if (scene.pooling.item)
                {
                    // A pool tool takes up the pool square pointed at first.
                    if (!over && !delete_pool_square(scene, pointer.position, { screen.width(), screen.height() }))
                        delete_under(pointer.position, { screen.width(), screen.height() });
                }
                else if (ride_placing(scene) || scene.deleting.tool != DeleteTools::Tool::None || scene.enclosing.item || scene.structures.tool != StructureTools::Tool::None)
                {
                    if (!over)
                        delete_under(pointer.position, { screen.width(), screen.height() });
                }
                else if (land_tool(scene))
                {
                    // A waterfall pointed at goes first.
                    if (!over && !delete_waterfall(scene, pointer.position, { screen.width(), screen.height() }))
                        delete_under(pointer.position, { screen.width(), screen.height() });
                }
                else if (!over)
                    (void)footpath_sell(scene, pointer.position, { screen.width(), screen.height() });
            }
            // An attraction's page follows the running park. Any page shows again once a crash closed its ride.
            scene.since_info_page += elapsed;
            if (scene.shown && std::exchange(scene.shown_closed, false))
            {
                scene.since_info_page = { };
                show_info_page(scene, *info, assets, options);
            }
            else if (scene.shown && scene.simulate && scene.since_info_page >= kLivePageInterval)
            {
                scene.since_info_page = { };
                follow_info_page(scene, *info, assets, options);
            }
            const auto action = info->take_action();
            if (action && scene.shown_prop && *action < scene.prop_tabs.size() && scene.prop_tabs[*action] == ui::screens::info::SceneryTab::Destroy)
            {
                // Pulled down and paid for, as in the game; the panel goes with it (show_changed_scenery).
                ask_delete_props(scene, std::span(&*scene.shown_prop, 1));
            }
            // Moving a prop or placing more of it puts the other tools away, as a pick from a list does, and the panel.
            if (action && scene.shown_prop && *action < scene.prop_tabs.size() && (scene.prop_tabs[*action] == ui::screens::info::SceneryTab::Move || scene.prop_tabs[*action] == ui::screens::info::SceneryTab::Copy))
            {
                if (start_picked_placing(scene, *scene.shown_prop, scene.prop_tabs[*action] == ui::screens::info::SceneryTab::Move ? Pick::Move : Pick::Copy))
                {
                    stop_enclosing(scene);
                    stop_pooling(scene);
                    track::close_track_building(scene);
                    close_footpath_panel(scene);
                    stop_land_tools(scene);
                    stop_deleting(scene);
                    stop_structure_tools(scene);
                    scene.shown_prop.reset();
                    info->hide();
                }
            }
            // A changing room's construction tab opens the pool panel, to build on at its complex.
            if (action && scene.shown_prop && *action < scene.prop_tabs.size() && scene.prop_tabs[*action] == ui::screens::info::SceneryTab::RoomConstruction)
                if (const auto pools = scene.desktop->root().find_as<ui::screens::build::PoolPanel>("pool_panel"); !pools || !pools->showing())
                    toggle_pool_panel(device, scene, assets, info_units(assets, options).currency);
            if (action && scene.shown_person && *action < scene.person_tabs.size() && scene.person_tabs[*action] == ui::screens::info::PersonTab::Party)
                open_party(scene, *info, *scene.shown_person, assets, options);
            if (action && scene.shown && *action < scene.shown_tabs.size() && scene.shown_tabs[*action] == ui::screens::info::AttractionTab::Construction)
                scene.construct_requested = *scene.shown;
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
                const auto items = scene.build.items.valid() && scene.build.items.wait_for(std::chrono::seconds(0)) == std::future_status::ready ? std::span(scene.build.items.get()) : std::span<const rct3::park::BuildItem> { };
                std::string overlay = scene.rides.rides.at(ride.value).base.overlay_path;
                std::ranges::replace(overlay, '\\', '/');
                // A theme's flat rides share its overlay; the symbol, before its type tag, tells them apart.
                const std::string_view symbol = scene.rides.rides[ride.value].base.symbol;
                const std::string_view name = symbol.substr(0, symbol.find(':'));
                const auto in_overlay = [&](const rct3::park::BuildItem& i) { return !i.entrance.empty() && strings::equals_ignoring_case(i.overlay, overlay); };
                auto kind = std::ranges::find_if(items, [&](const rct3::park::BuildItem& i) { return in_overlay(i) && strings::equals_ignoring_case(i.symbol, name); });
                if (kind == items.end())
                    kind = std::ranges::find_if(items, in_overlay);
                const auto any = std::ranges::find_if(items, [](const rct3::park::BuildItem& i) { return !i.entrance.empty(); });
                const auto item = kind != items.end() || scene.rides.rides[ride.value].kind == save::model::RideKind::Flat ? kind : any;
                if (item == items.end())
                    return false;
                // In the look the ride's doors have, where a theme gives it.
                rct3::park::BuildItem doors = *item;
                const std::vector<save::model::Station>& stations = scene.rides.rides[ride.value].stations;
                for (const bool exits : { false, true })
                {
                    const u64 id = stations.empty() ? 0 : exits ? stations.front().exit : stations.front().entrance;
                    const auto placed = id == 0 ? scene.objects.end() : std::ranges::find(scene.objects, id, &save::model::PlacedObject::id);
                    if (placed == scene.objects.end())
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
                return start_door_placing(scene, ride, doors, track::station_pieces(scene, ride, assets), exit);
            };
            // A closed circuit goes on to its doors, the entrance first, while its window shows, as in the game.
            if (const auto ride = std::exchange(scene.doors_requested, std::nullopt); ride && ride->value < scene.rides.rides.size())
            {
                const auto& stations = scene.rides.rides[ride->value].stations;
                const bool entrance = !stations.empty() && stations.front().entrance_spot.has_value();
                if ((!entrance || stations.front().exit_spot == std::nullopt) && start_door(*ride, entrance))
                {
                    stop_land_tools(scene);
                    scene.ride_looks.ride = *ride;
                }
            }
            // Pressed again, a button puts its panel away; another opens its own in its place. A door's starts
            // placing one too.
            if (const auto change = info->take_change(); change && scene.shown && scene.shown->kind == rct3::park::AttractionRef::Kind::Ride && look_of(*change))
            {
                const save::model::RideIndex ride = scene.shown->ride();
                const LookOf of = *look_of(*change);
                const bool again = scene.ride_looks.ride == ride && scene.ride_looks.of == of;
                put_tools_away(scene);
                if (!again)
                {
                    scene.ride_looks.ride = ride;
                    scene.ride_looks.of = of;
                    if (of != LookOf::Fence)
                        (void)start_door(ride, of == LookOf::Exit);
                }
                scene.info_after_actions = true;
            }
            else if (change && scene.shown && change->id == ui::screens::info::control_id(ui::screens::info::AttractionControl::Demolish))
                ask_demolish(scene, *assets.strings, assets.palette, { *scene.shown });
            else if (change && scene.shown && scene.shown->kind == rct3::park::AttractionRef::Kind::Ride && change->id == ui::screens::info::control_id(ui::screens::info::AttractionControl::SaveDesign))
                scene.designs.asked = scene.shown->ride();
            // A pool ride's join button opens the pool panel on its paths page, the window staying, as in the game.
            else if (change && scene.shown && change->id == ui::screens::info::control_id(ui::screens::info::AttractionControl::JoinPool))
                toggle_pool_panel(device, scene, assets, info_units(assets, options).currency, ui::screens::build::PoolPage::Paths);
            else if (change && scene.shown)
            {
                change_attraction(scene, *info, *scene.shown, *change, assets, options);
                // Longer trains fit fewer times round the track, so the page shows the new limits; a new name, once
                // applied, and the graph's series show.
                scene.info_after_actions = scene.info_after_actions || change->id == ui::screens::info::control_id(ui::screens::info::AttractionControl::Name);
                if (change->id == ui::screens::info::control_id(ui::screens::info::AttractionControl::Trains) || change->id == ui::screens::info::control_id(ui::screens::info::AttractionControl::Cars) || change->id == ui::screens::info::control_id(ui::screens::info::AttractionControl::CarKind) || (change->id >= ui::screens::info::control_id(ui::screens::info::AttractionControl::SpeedSeries) && change->id <= ui::screens::info::control_id(ui::screens::info::AttractionControl::LateralSeries)))
                    show_info_page(scene, *info, assets, options);
            }
            else if (change && scene.shown_prop && (change->id == ui::screens::info::kPassportStampsControl || change->id == ui::screens::info::kPassportGiftControl) && scene.sim.registry.ctx().contains<simulation::PassportRules>())
            {
                // The rules are the park's, whichever post's window sets them.
                const auto gifts = simulation::passport_gifts(scene.carried);
                if (change->id == ui::screens::info::kPassportStampsControl)
                    simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SetPassportRules { .stamps = static_cast<u32>(std::clamp<i32>(change->value, 1, static_cast<i32>(simulation::kTuning.surroundings.most_stamps))) });
                else if (change->value >= 0 && std::cmp_less(change->value, gifts.size()))
                    simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SetPassportRules { .gift = gifts[static_cast<usize>(change->value)]->symbol });
                scene.info_after_actions = true;
            }
            else if (const entt::entity home = change && scene.shown_prop ? animal_house_of(scene, scene.objects[scene.shown_prop->value]) : entt::null; home != entt::null)
            {
                const auto& house = scene.sim.registry.get<const simulation::AnimalHouse>(home);
                if (change->id == ui::screens::info::kHouseLocateControl)
                    scene.camera.target = house.troughs;
                else if (change->id == ui::screens::info::kHouseCallKeeperControl)
                    simulation::actions::ask(scene.actions, scene.sim, simulation::actions::CallKeeper { .house = house.object });
                else if (change->id == ui::screens::info::kHouseScheduleControl && change->value >= 0 && change->value <= std::to_underlying(simulation::FeedingSchedule::Often))
                    simulation::actions::ask(scene.actions, scene.sim, simulation::actions::FeedAnimals { .house = house.object, .schedule = static_cast<simulation::FeedingSchedule>(change->value) });
            }
            else if (const auto room = change && scene.shown_prop ? pool_room(scene, scene.objects[scene.shown_prop->value]) : std::nullopt)
            {
                const save::model::PlacedObject& o = scene.objects[scene.shown_prop->value];
                const save::model::Tile at { scene.pools.rooms[*room].col, scene.pools.rooms[*room].row };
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
                    simulation::actions::ask(scene.actions, scene.sim, simulation::actions::RemovePoolRoom { .room = at });
                    scene.shown_prop.reset();
                    info->hide();
                }
                else if (change->id == ui::screens::info::kPoolDeleteComplexControl)
                    ask_sell_pool_complex(scene, *assets.strings, assets.palette, *room);
                else if (change->id == ui::screens::info::kPoolLocateControl)
                {
                    const auto model = scene.models.find(rct3::park::object::model_ref(o));
                    scene.camera.target = glm::vec3(rct3::park::object::placed_transform(o, model == scene.models.end() ? nullptr : &model->second, scene.grid, scene.fitted)[3]);
                }
                else if (edit != kEdits.end())
                    simulation::actions::ask(scene.actions, scene.sim, simulation::actions::ChangePoolComplex { .room = at, .edit = edit->second, .value = change->value, .text = strings::to_utf8(change->text) });
                else
                    open_prop(scene, *info, *scene.shown_prop, assets, options, scene.prop_tab);
            }
            else if (change && scene.shown_animal && scene.sim.registry.valid(*scene.shown_animal) && scene.sim.registry.all_of<simulation::Toy>(*scene.shown_animal))
            {
                if (change->id == ui::screens::info::animal_control(ui::screens::info::AnimalControl::Locate))
                    scene.camera.target = scene.sim.registry.get<simulation::Pose>(*scene.shown_animal).position;
                else if (change->id == ui::screens::info::animal_control(ui::screens::info::AnimalControl::Remove))
                    simulation::actions::ask(scene.actions, scene.sim, simulation::actions::RemoveToy { .toy = *scene.shown_animal });
            }
            else if (change && scene.shown_animal && scene.sim.registry.valid(*scene.shown_animal) && scene.sim.registry.all_of<simulation::Animal>(*scene.shown_animal))
            {
                // A blank name keeps the old one, as a person's does.
                if (change->id == ui::screens::info::animal_control(ui::screens::info::AnimalControl::Name))
                    simulation::actions::ask(scene.actions, scene.sim, simulation::actions::RenameAnimal { .animal = *scene.shown_animal, .name = strings::to_utf8(change->text) });
                else if (change->id == ui::screens::info::animal_control(ui::screens::info::AnimalControl::Locate))
                    scene.camera.target = scene.sim.registry.get<simulation::Pose>(*scene.shown_animal).position;
                else if (change->id == ui::screens::info::animal_control(ui::screens::info::AnimalControl::Camera))
                    ride_animal(scene, assets, *scene.shown_animal, AnimalEye::Follow);
                else if (change->id == ui::screens::info::animal_control(ui::screens::info::AnimalControl::Release))
                    ask_release(scene, *assets.strings, assets.palette, *scene.shown_animal);
                else if (change->id == ui::screens::info::animal_control(ui::screens::info::AnimalControl::Sell))
                    ask_sell_animal(scene, assets, info_units(assets, options).currency, *scene.shown_animal);
                else if (change->id == ui::screens::info::animal_control(ui::screens::info::AnimalControl::Move))
                    (void)pick_up_animal(scene, *scene.shown_animal); // Its window shows it in its crate on the next frame
                else if (change->id == ui::screens::info::animal_control(ui::screens::info::AnimalControl::Fee))
                    simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SetAdoptionFee { .animal = *scene.shown_animal, .fee = { change->value } });
            }
            else if (change && !scene.shown_party.empty())
            {
                if (const auto member = static_cast<usize>(change->id); member < scene.shown_party.size())
                    open_person(scene, *info, scene.shown_party[member], assets, options);
            }
            else if (change && scene.shown_person)
            {
                if (change->id == ui::screens::info::person_control(ui::screens::info::PersonControl::PickUp))
                {
                    // Only those walking in the park; riders are left be.
                    if (!pick_up_person(scene, *scene.shown_person) && (scene.shown_people[*scene.shown_person].guest == entt::null || scene.sim.registry.all_of<simulation::Left>(scene.shown_people[*scene.shown_person].guest)))
                        simulation::park::post(scene.park.messages, { .text_key = "Pincer_NotOwned" });
                }
                else if (const ShownPerson& p = scene.shown_people[*scene.shown_person]; change->id == ui::screens::info::person_control(ui::screens::info::PersonControl::Sack) && p.staff && p.saved < scene.people.staff.size())
                    simulation::actions::ask(scene.actions, scene.sim, simulation::actions::FireStaff { .worker = scene.people.staff[p.saved].person.id });
                else if (change_person(scene, *scene.shown_person, *change))
                {
                    show_info_page(scene, *info, assets, options);
                    if (change->id == ui::screens::info::person_control(ui::screens::info::PersonControl::Name))
                        name_cheats(scene, assets, options, *scene.shown_person, change->text);
                }
            }
            const auto paint = info->take_paint();
            if (paint && scene.shown_person)
                paint_person(scene, *scene.shown_person, paint->pot, paint->colour);
            if (paint && scene.shown_prop)
            {
                // Pot k paints the k-th slot the prop takes; free, as in the game.
                const std::vector<usize> slots = ui::screens::info::scenery_paint_slots(prop_facts(scene, *scene.shown_prop, *assets.strings));
                if (paint->pot < slots.size())
                    simulation::actions::ask(scene.actions, scene.sim, simulation::actions::PaintObject { .object = scene.objects[scene.shown_prop->value].id, .slot = slots[paint->pot], .colour = static_cast<i32>(paint->colour) });
            }
            if (const auto tab = info->take_picked(); tab && scene.shown_prop)
            {
                if (*tab < scene.prop_tabs.size())
                {
                    scene.prop_tab = scene.prop_tabs[*tab];
                    if (pool_room(scene, scene.objects[scene.shown_prop->value]))
                        scene.room_tab = scene.prop_tab;
                    show_info_page(scene, *info, assets, options);
                }
            }
            else if (tab && scene.shown_animal)
            {
                if (*tab < ui::screens::info::kAnimalTabs.size())
                {
                    scene.animal_tab = ui::screens::info::kAnimalTabs[*tab].tab;
                    show_info_page(scene, *info, assets, options);
                }
            }
            else if (tab && !scene.shown_party.empty())
            {
                if (*tab < ui::screens::info::kPartyTabs.size())
                {
                    scene.party_tab = ui::screens::info::kPartyTabs[*tab].tab;
                    show_info_page(scene, *info, assets, options);
                }
            }
            else if (tab && scene.shown_person)
            {
                if (*tab < scene.person_tabs.size())
                {
                    scene.person_tab = scene.person_tabs[*tab];
                    show_info_page(scene, *info, assets, options);
                }
            }
            else if (tab && *tab < scene.shown_tabs.size())
            {
                scene.info_tab = scene.shown_tabs[*tab];
                scene.info_section = 0;
                show_info_page(scene, *info, assets, options);
            }
            if (const auto section = info->take_section())
            {
                scene.info_section = *section;
                show_info_page(scene, *info, assets, options);
            }
            const auto choice = info->take_choice();
            if (const auto room = choice && scene.shown_prop ? pool_room(scene, scene.objects[scene.shown_prop->value]) : std::nullopt)
            {
                // The whole complex opened or closed, all its rooms alike; then shown again for the flag's new look, once
                // the change applies.
                const std::vector<ui::screens::info::StateChoice> states = ui::screens::info::state_choices(ui::screens::info::AttractionKind::Stall);
                if (choice->choice < states.size())
                    simulation::actions::ask(scene.actions, scene.sim, simulation::actions::ChangePoolComplex { .room = { scene.pools.rooms[*room].col, scene.pools.rooms[*room].row }, .edit = simulation::actions::PoolEdit::Open, .value = states[choice->choice].state == save::model::AttractionState::Open ? 1 : 0 });
                open_prop(scene, *info, *scene.shown_prop, assets, options, scene.prop_tab);
            }
            if (choice && scene.shown)
            {
                // Put in the state picked, then shown again for the state tab's new look.
                const ui::screens::info::AttractionFacts f = facts(scene, *scene.shown);
                const std::vector<ui::screens::info::StateChoice> states = state_choices(scene, *scene.shown);
                if (save::model::AttractionCommon* common = attraction_common(scene, *scene.shown); common != nullptr && choice->choice < states.size())
                {
                    const save::model::AttractionState state = states[choice->choice].state;
                    scene.refusal.clear();
                    simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SetAttractionState { .attraction = common->id, .state = state });
                    scene.info_after_actions = true;
                    open_info(scene, *info, *scene.shown, assets, options);
                }
            }
            if (info->take_closed())
            {
                scene.shown.reset();
                scene.shown_person.reset();
                scene.shown_prop.reset();
                scene.shown_animal.reset();
                scene.shown_party.clear();
            }
        }
        if (const auto asked = std::exchange(scene.rename_requested, std::nullopt); asked && change_person(scene, asked->first, ui::screens::info::InfoChange { .id = ui::screens::info::person_control(ui::screens::info::PersonControl::Name), .text = asked->second }))
            name_cheats(scene, assets, options, asked->first, asked->second);
        if (const auto asked = std::exchange(scene.info_requested, std::nullopt); asked && info)
            open_info(scene, *info, *asked, assets, options);
        if (const auto asked = std::exchange(scene.person_requested, std::nullopt); asked && info && *asked < scene.shown_people.size())
            open_person(scene, *info, *asked, assets, options);
        if (const auto asked = std::exchange(scene.animal_requested, std::nullopt); asked && info)
            open_animal(scene, *info, *asked, assets, options);
        if (const auto asked = std::exchange(scene.prop_requested, std::nullopt); asked && info)
            if (const auto found = std::ranges::find(scene.objects, *asked, &save::model::PlacedObject::id); found != scene.objects.end())
                open_prop(scene, *info, save::model::PlacedObjectIndex { static_cast<usize>(found - scene.objects.begin()) }, assets, options);
        // The Construction tab has no page: it opens the panel that builds the ride's track. One asked for as the
        // last was closed waits until that has gone.
        const auto old_panel = scene.desktop->root().find("placing/body/construction");
        if (const auto asked = old_panel && old_panel->closing() ? std::nullopt : std::exchange(scene.construct_requested, std::nullopt); asked && asked->kind == rct3::park::AttractionRef::Kind::Ride)
        {
            // An open ride's track stays as it is; testing or closed, it may be changed.
            if (asked->index < scene.rides.rides.size() && scene.rides.rides[asked->index].base.state == save::model::AttractionState::Open)
            {
                scene.refusal = "CannotEditTrackedRideWhileOpen";
                if (info && scene.shown)
                    open_info(scene, *info, *scene.shown, assets, options);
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
        profiling::section("TrackBuilding", [&] {
            const ui::Rect screen = desktop.root().rect();
            track::update_track_building(device, scene, assets, options.choice(config::game::GameOption::Currency), info_units(assets, options).distance, pointer.position, { screen.width(), screen.height() }, { .over_interface = over, .shift = input.shift }, input.commands, elapsed);
        });
        // A slide built up to a pool, or taken away, opens or closes its railing there.
        if (!scene.pools.squares.empty() && pool_openings(scene) != scene.pool_openings)
            pools_changed(device, scene, assets);
        scene.view_camera.yaw += kViewTurn.value * elapsed.value;
        if (scene.shown_person && *scene.shown_person < scene.shown_people.size())
            scene.view_camera = person_view(scene, *scene.shown_person, scene.view_camera.yaw);
        if (scene.shown_animal)
            scene.view_camera = animal_view(scene, *scene.shown_animal, scene.view_camera.yaw);
        const glm::vec3 viewer = rct3::park::eye(scene.camera, scene.seat);
        profiling::section("Objects", [&] { refresh_objects(device, scene, viewer, elapsed); });
        if (scene.billboards_eye != viewer)
        {
            const profiling::Scope zone("Billboards");
            for (ObjectChunk& chunk : scene.object_chunks)
                for (ShownObjects* shown : { &chunk.steady, &chunk.finer, &chunk.coarser })
                    rct3::park::object::face_billboards(shown->billboards, viewer);
            scene.billboards_eye = viewer;
        }
        scene.clock += elapsed.value;
        const units::Seconds park_time { elapsed.value * simulation::time_factor(scene.park.speed) };
        scene.park_clock += park_time.value;
        scene.people_clock += park_time.value / simulation::current_guest_slowdown(scene.sim);
        scene.chain_shifts.resize(scene.rides.rides.size());
        for (usize i = 0; i < scene.chain_shifts.size(); ++i)
            scene.chain_shifts[i] = rct3::park::chain_shift(scene.chain_shifts[i], scene.rides.rides[i].options.lift_speed.value, park_time.value);
        update_park_fireworks(scene, park_time);
        advance_park_particles(scene.particles, park_time, viewer, static_cast<usize>(options.get(config::game::GameOption::ParticleBudget)));
        // The software backend draws no screen-wide effects (glow, shafts in the air, occlusion, drops on the lens)
        // and no mirrored scene: its water mirrors only the sky's colour.
        const bool software = device.backend() == render::Backend::Software;
        scene.water.look = water_look(options);
        scene.water.look.reflection = scene.water.look.reflection && !software;
        scene.shadows = options.choice(config::game::GameOption::Shadows);
        // Nor a second shadow map to blend: its shadows step with the sun.
        scene.blend_shadows = options.flag(config::game::GameOption::BlendShadows) && !software;
        scene.blend_band = options.get(config::game::GameOption::DetailBlendBand);
        scene.level_scales = level_scales(options);
        scene.bloom = options.flag(config::game::GameOption::Bloom) && !software;
        scene.light_shafts = options.flag(config::game::GameOption::LightShafts) && !software;
        scene.ambient_occlusion = options.flag(config::game::GameOption::AmbientOcclusion) && !software;
        scene.surface_detail = options.choice(config::game::GameOption::SurfaceDetail);
        if (const auto detail = static_cast<rct3::park::WaterfallDetail>(options.choice(config::game::GameOption::WaterfallDetail)); detail != scene.waterfalls.detail)
        {
            scene.waterfalls.detail = detail;
            refresh_park_waterfalls(device, scene.waterfalls, scene.footpaths.waterfalls, scene.water.surface);
        }
        advance_park_water(scene.water, park_time);
        rct3::park::pools::drop_spent_waves(scene.drawn_waves, scene.park_clock);
        rct3::park::pools::drop_spent_waves(scene.rings, scene.park_clock);
        scene.water.pool_waves = scene.machine_waves;
        scene.water.pool_waves.insert(scene.water.pool_waves.end(), scene.drawn_waves.begin(), scene.drawn_waves.end());
        scene.water.pool_waves.insert(scene.water.pool_waves.end(), scene.rings.begin(), scene.rings.end());
        profiling::section("LensWater", [&] {
            using save::model::WeatherType;
            const WeatherType w = scene.park.weather;
            std::optional<std::pair<usize, u32>> splashes;
            if (scene.riding && *scene.riding < scene.car_waters.size())
                splashes = std::pair { *scene.riding, scene.car_waters[*scene.riding].splashes };
            const LensSurroundings around {
                .view_projection = rct3::park::view_projection(scene.camera, aspect(device), scene.seat, scene.seat_across),
                .eye = viewer,
                .aspect = aspect(device),
                .under_water = scene.water.eye_in.has_value(),
                .rain = w == WeatherType::LightRain  ? 1
                    : w == WeatherType::HeavyRain    ? 2
                    : w == WeatherType::Thunderstorm ? 3
                                                     : 0,
                .wind = scene.park.wind,
                .car_splashes = splashes,
            };
            // As the game has it, drops are drawn only where refraction is.
            advance_park_lens(scene.lens, around, options.flag(config::game::GameOption::WaterDroplets) && options.flag(config::game::GameOption::Refraction) && !software, elapsed);
        });
        profiling::section("People", [&] { refresh_people(scene, viewer, rct3::park::view_projection(scene.camera, aspect(device), scene.seat, scene.seat_across), elapsed); });
        profiling::section("ZooAnimals", [&] { place_animals(scene, viewer); });
        profiling::section("WildBirds", [&] { place_wild_birds(scene); });
        auto bar = desktop.root().find_as<ui::screens::park_view::ParkBar>(kBarName);
        if (bar)
        {
            if (const auto asked = bar->take_speed())
                simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SetSpeed { .speed = *asked });
            if (const auto mode = bar->take_day_mode())
                simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SetDayMode { .mode = *mode });
            if (bar->objective_button().take_click())
                open_management_window(desktop, ui::screens::management::ManagementTopic::Objectives, 0, management_facts(scene), *assets.strings, assets.palette, info_units(assets, options));
            if (bar->take_finances())
                open_management_window(desktop, ui::screens::management::ManagementTopic::Finances, 0, management_facts(scene), *assets.strings, assets.palette, info_units(assets, options));
            if (bar->rating_button().take_click())
                open_management_window(desktop, ui::screens::management::ManagementTopic::ParkOperations, ui::screens::management::kRatingTab, management_facts(scene), *assets.strings, assets.palette, info_units(assets, options));
            if (const std::vector<entt::entity> loose = loose_animals(scene); bar->escaped_button().take_click() && !loose.empty())
                ride_animal(scene, assets, loose.front(), AnimalEye::DartCam);
        }
        for (const ui::PlayCommand c : input.commands)
        {
            if (c == ui::PlayCommand::TogglePause)
                simulation::actions::ask(scene.actions, scene.sim, simulation::actions::TogglePause { });
            // The ride camera key leaves, or rides along on the ride whose window is open.
            else if (c == ui::PlayCommand::ToggleRideCamera && scene.riding_along())
                stop_riding(scene);
            else if (c == ui::PlayCommand::ToggleRideCamera && scene.shown && scene.shown->kind == rct3::park::AttractionRef::Kind::Ride)
                ride_cam(scene, assets, scene.shown->ride());
            else if (c == ui::PlayCommand::NextRideCamera)
                ride_action(scene, assets, ui::screens::park_view::RideCameraAction::NextCamera);
            else if (c == ui::PlayCommand::PreviousRideCamera)
                ride_action(scene, assets, ui::screens::park_view::RideCameraAction::PreviousCamera);
            else if (c == ui::PlayCommand::NextRide)
                ride_action(scene, assets, ui::screens::park_view::RideCameraAction::NextTrain);
            else if (c == ui::PlayCommand::PreviousRide)
                ride_action(scene, assets, ui::screens::park_view::RideCameraAction::PreviousTrain);
            else if (c == ui::PlayCommand::NextCoasterCamType)
                ride_action(scene, assets, ui::screens::park_view::RideCameraAction::ChangeType);
        }
        profiling::section("Simulation", [&] {
            // The park runs at the speed picked, and stops while paused: its day and calendar, its messages' ages and
            // its simulation all go by its ticks, so a park plays the same however its frames fall.
            // What the player asked applies at the start of the next tick, before the frame's time is counted, and
            // also when no tick runs, so building while paused works.
            if (!scene.actions.waiting.empty() && scene.object_build.valid())
                scene.object_build.wait(); // The build beside the frame reads the objects actions change
            if (!scene.actions.waiting.empty() && scene.people_build.valid())
                scene.people_build.wait(); // And the people, who follow the ground
            simulation::actions::World action_world = park::action_world(scene);
            // Rides opened by an action have their trains made ready on the tick it applies at, so every machine
            // readies them alike, whatever its frames.
            const auto apply_actions = [&] {
                // Attractions built and pulled down change the objects the build beside the frame reads.
                if (!scene.actions.waiting.empty())
                    wait_for_build(scene);
                read_pool_ride_platforms(scene, assets);
                simulation::actions::apply_due(scene.actions, action_world);
                show_changed_people(scene);
                show_changed_looks(device, scene, assets);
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
                for (const save::model::RideIndex ride : std::exchange(scene.readying, { }))
                {
                    const auto& course = ride.value < scene.courses.size() ? scene.courses[ride.value] : std::nullopt;
                    const save::model::Ride& r = scene.rides.rides[ride.value];
                    const auto coaster = course ? simulation::coaster_of(*course, r) : std::nullopt;
                    // Laid but not run, its lift towers' cars stand at their feet all the same.
                    if (assets.install && r.base.state == save::model::AttractionState::Closed && course && !course->lifts.empty() && ride.value < scene.track_rules.size() && scene.track_rules[ride.value].lift_car && std::ranges::none_of(scene.car_spots, [&](const rct3::park::ride::CarSpot& s) { return s.ride == ride; }))
                        add_ride_cars(device, scene, *assets.install, ride, 1, RideCarsAdded::LiftsOnly);
                    // Boats sail off a dock that is only station, which no train could run round.
                    const bool boats = (r.mode == save::model::OperatingMode::Boat || r.mode == save::model::OperatingMode::WaterTransport) && course && std::ranges::contains(course->kinds, rct3::park::track::CourseKind::Station);
                    const bool on_foot = course && (!course->climbs.empty() || r.mode == save::model::OperatingMode::Aquarium);
                    if (!assets.install || r.base.demolished || r.base.state == save::model::AttractionState::Closed || r.mode == save::model::OperatingMode::MiniGolf || (!coaster && !boats && !on_foot))
                        continue;
                    const bool ghosted = coaster && !coaster->closed && coaster->shuttle == simulation::Shuttle::None && scene.building.ride == ride;
                    // A lazy river has no trains: swimmers float round it; nor has a slide climbed on foot, nor a walk-through.
                    // Another's are asked for (its kind's first when it has none) and it joins the paths once given
                    // them (track::show_changed_trains), as the park's actions apply.
                    const bool trains = r.mode != save::model::OperatingMode::LazyRiver && (coaster || boats);
                    if (trains)
                    {
                        track::ready_trains(scene, *assets.install, ride);
                        track::ask_trains(scene, *assets.install, ride, r.train_count.value_or(0), r.cars_per_train.value_or(0));
                    }
                    if (std::vector<save::model::RideIndex>& joining = trains ? scene.readied : scene.placing.unjoined; !ghosted && (ride.value >= scene.ride_entities.size() || scene.ride_entities[ride.value] == entt::null) && !std::ranges::contains(joining, ride))
                        joining.push_back(ride);
                    if (auto info = desktop.root().find_as<ui::screens::info::InfoPanel>(kInfoName); info && scene.shown == rct3::park::AttractionRef::of(ride))
                        show_info_page(scene, *info, assets, options);
                }
                show_changed_attractions(device, scene, assets);
                show_changed_demolished(scene, assets);
                track::show_changed_track(scene, assets);
                // Rides, stalls and facilities placed join the paths on the tick a path reaches them, on every machine alike.
                join_placed_rides(device, scene, assets);
            };
            apply_actions();
            if (!scene.actions.told.empty())
                scene.refusal = scene.actions.told.back();
            scene.actions.told.clear();
            scene.prizes.append_range(std::exchange(scene.actions.boxed, { }));
            if (std::exchange(scene.info_after_actions, false))
                if (auto info = desktop.root().find_as<ui::screens::info::InfoPanel>(kInfoName))
                    show_info_page(scene, *info, assets, options);
            if (std::exchange(scene.prop_after_actions, false) && scene.shown_prop)
                if (auto info = desktop.root().find_as<ui::screens::info::InfoPanel>(kInfoName))
                    open_prop(scene, *info, *scene.shown_prop, assets, options, scene.prop_tab);
            const f32 frame_seconds = elapsed.value * simulation::time_factor(scene.park.speed);
            scene.thunder = rct3::park::advance_weather_look(scene.weather_look, scene.park.weather, scene.park.speed.paused ? 0.0f : elapsed.value, scene.weather_dice);
            if (scene.rain_strength)
                scene.weather_look.rain = *scene.rain_strength;
            // Nothing runs until the build lists are read: research, fences, animals, themes and lifeguard chairs
            // need them, and the park should not run on without them for however long reading them takes.
            const bool listed = !scene.build.items.valid() || scene.build.items.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
            // A long frame runs at most a few seconds of ticks, so the park catches up rather than stalls; the time
            // past that is dropped, from the calendar as from the simulation.
            constexpr f32 kMostSeconds = 2;
            if (listed)
                scene.sim_time = std::min(scene.sim_time + frame_seconds, kMostSeconds);
            // The animals and their keepers walk the enclosures' tiles.
            const save::model::TerrainGrid& g = scene.grid;
            const auto tile_of = [&g](glm::vec2 p) { return glm::ivec2 { static_cast<i32>(std::floor((p.x - g.origin_x) / g.tile_size_x)), static_cast<i32>(std::floor((p.y - g.origin_z) / g.tile_size_z)) }; };
            const simulation::AnimalGround animal_ground {
                .height = [&g](glm::vec2 p) { return g.height_at(p.x, p.y).value_or(0.0f); },
                .enclosure =
                    [&](glm::vec2 p) {
                        const glm::ivec2 t = tile_of(p);
                        return scene.enclosures.at(t.x, t.y);
                    },
                .walkable =
                    [&](glm::vec2 p) {
                        const glm::ivec2 t = tile_of(p);
                        const auto i = static_cast<usize>(t.y * scene.enclosures.cols + t.x);
                        return scene.animal_walkable.size() != scene.enclosures.tiles.size() || !scene.enclosures.at(t.x, t.y) || scene.animal_walkable[i];
                    },
                .somewhere = [&](std::optional<i32> which, random::RandomState& dice) -> std::optional<glm::vec2> {
                    // Outside every enclosure, nothing marks where animals may walk.
                    const auto open = [&](usize i) { return scene.enclosures.tiles[i] == which && (!which || scene.animal_walkable.size() != scene.enclosures.tiles.size() || scene.animal_walkable[i]); };
                    u64 tiles = 0;
                    for (usize i = 0; i < scene.enclosures.tiles.size(); ++i)
                        tiles += open(i) ? 1 : 0;
                    if (tiles == 0)
                        return std::nullopt;
                    for (u64 i = 0, pick = random::below(dice, tiles); i < scene.enclosures.tiles.size(); ++i)
                        if (open(i) && pick-- == 0)
                        {
                            const auto col = static_cast<f32>(i % static_cast<usize>(scene.enclosures.cols)) + static_cast<f32>(random::unit(dice));
                            const auto row = static_cast<f32>(i / static_cast<usize>(scene.enclosures.cols)) + static_cast<f32>(random::unit(dice));
                            return glm::vec2 { g.origin_x + col * g.tile_size_x, g.origin_z + row * g.tile_size_z };
                        }
                    return std::nullopt;
                },
                .breeding = [&](std::string_view species) -> std::optional<simulation::AnimalBreeding> {
                    if (!scene.build.items.valid() || scene.build.items.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                        return std::nullopt;
                    for (const rct3::park::BuildItem& item : scene.build.items.get())
                        if (item.kind == rct3::park::BuildKind::Animal && item.breeding && strings::equals_ignoring_case(item.symbol, species))
                        {
                            const ovl::animal::AnimalBreeding& b = *item.breeding;
                            return simulation::AnimalBreeding { .contentment = { static_cast<f32>(b.contentment) / units::kPercent }, .room = item.care.space, .rest = { static_cast<f32>(b.rest_months) * simulation::kAnimalMonth.value }, .litter = b.litter, .pregnancy = { static_cast<f32>(b.pregnant_months) * simulation::kAnimalMonth.value } };
                        }
                    return std::nullopt;
                },
                .tiles = [&](i32 which) { return rct3::park::enclosure_size(scene.enclosures, which); },
                .name =
                    [&](const simulation::Animal& young, std::optional<const simulation::Animal&> father) {
                        if (father)
                            return ui::son_name(*assets.strings, father->name, father->generation);
                        return ui::new_animal_name(*assets.strings, young.species, young.male ? ovl::animal::AnimalAge::YoungMale : ovl::animal::AnimalAge::YoungFemale, scene.looks);
                    },
            };
            const simulation::BirdGround birds = bird_ground(scene);
            // How strong a species or a fence is, from the build lists once they are read.
            const auto strength = [&scene](std::string_view symbol) {
                const auto& items = scene.build.items;
                if (!items.valid() || items.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                    return 0.0f;
                const auto found = std::ranges::find_if(items.get(), [&](const rct3::park::BuildItem& i) { return (i.kind == rct3::park::BuildKind::EnclosureFence || i.kind == rct3::park::BuildKind::Animal) && i.symbol == symbol; });
                return found != items.get().end() ? found->strength : 0.0f;
            };
            bool fences_worn = false;
            usize born = 0;
            if (scene.simulate)
            {
                // The pools taken in again once built on, or their rooms opened, closed, priced or given another fluid or
                // other waves.
                usize pools = core::kFnv64Offset;
                const auto mix = [&](i64 v) { pools = (pools ^ static_cast<usize>(v)) * core::kFnv64Prime; };
                for (const rct3::park::pools::PoolSquare& s : scene.pools.squares)
                    for (const i64 v : { i64 { s.col }, i64 { s.row }, i64 { std::to_underlying(s.kind) }, i64 { s.surface } })
                        mix(v);
                for (const rct3::park::pools::PoolRoom& room : scene.pools.rooms)
                    for (const i64 v : { i64 { room.col }, i64 { room.row }, i64 { room.side.value }, room.ticket, i64 { room.open }, i64 { room.fluid }, static_cast<i64>(std::llround(room.waves.height * 100)), static_cast<i64>(std::llround(room.waves.frequency.value * 100)), static_cast<i64>(std::llround(room.waves.on.value)), static_cast<i64>(std::llround(room.waves.every.value)) })
                        mix(v);
                mix(static_cast<i64>(scene.pools.extras.size() + scene.scenery_pool_extras.size()));
                if (std::exchange(scene.pools_seen, pools) != pools)
                {
                    simulation::import_pools(scene.sim, scene.pools, scene.scenery_pool_extras);
                    scene.machine_waves = rct3::park::pools::machine_waves(scene.pools, scene.scenery_pool_extras, scene.grid);
                }
                // What a crashed train's wrecks fly over and into: the ground, and the scenery, stalls and flat rides
                // standing in the park, each as the box it is clicked in.
                // shortcut: wrecks fly through the tracked rides, their own and others', with their stations and
                // fences; upgrade if they should hit other rides' track.
                scene.sim.registry.ctx().insert_or_assign(
                    simulation::WreckSurroundings {
                        .ground = [&scene](glm::vec2 p) { return scene.grid.height_at(p.x, p.y).value_or(0.0f); },
                        .struck =
                            [&scene](glm::vec3 p) {
                                if (scene.pick_boxes_of != scene.objects.size())
                                    place_objects(scene);
                                return std::ranges::any_of(scene.pick_boxes, [&](const rct3::park::object::PickBox& box) {
                                    if (glm::any(glm::lessThan(p, box.park_low)) || glm::any(glm::greaterThan(p, box.park_high)))
                                        return false;
                                    const save::model::PlacedObject& o = scene.objects[box.object_index];
                                    const auto owner = scene.attractions.find(o.id);
                                    const bool tracked = owner != scene.attractions.end() && owner->second.kind == rct3::park::AttractionRef::Kind::Ride && owner->second.index < scene.rides.rides.size() && scene.rides.rides[owner->second.index].track;
                                    const glm::vec3 local(box.back * glm::vec4(p, 1));
                                    return !o.hidden && !o.fixture && !tracked && glm::all(glm::greaterThanEqual(local, box.low)) && glm::all(glm::lessThanEqual(local, box.high));
                                });
                            },
                    });
                // One lifeguard sits in each lifeguard chair, come with it and gone with it, as the game has them.
                // shortcut: a sacked lifeguard's chair gets a new one when the chairs next change; match the game once
                // what it does with the empty chair is known.
                if (scene.chairs_changed && scene.anchors.size() == scene.objects.size() && scene.places.transforms.size() == scene.objects.size() && scene.build.items.valid() && scene.build.items.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
                {
                    scene.chairs_changed = false;
                    std::unordered_set<std::string_view> chair_symbols;
                    std::unordered_map<std::string_view, rct3::park::pools::PoolExtraFit> extra_fits;
                    for (const rct3::park::BuildItem& item : scene.build.items.get())
                        if (!item.pool_extra.empty())
                        {
                            const rct3::park::pools::PoolExtraFit fit = rct3::park::pools::pool_extra_fit(item.pool_extra);
                            extra_fits.emplace(item.symbol, fit);
                            if (fit.lifeguard)
                                chair_symbols.insert(item.symbol);
                        }
                    // The extras a park from the game placed stand as scenery, not in `pools`; its swimmers use them too.
                    scene.scenery_pool_extras.clear();
                    for (const save::model::PlacedObject& o : scene.objects)
                        if (const auto fit = extra_fits.find(o.symbol); fit != extra_fits.end() && !o.hidden && !std::ranges::contains(scene.pool_pieces, o.id))
                            scene.scenery_pool_extras.push_back({ .symbol = o.symbol, .overlay = o.overlay, .col = o.col, .row = o.row, .side = rct3::park::ModelTurn::from(o.rotation).facing(), .fit = fit->second });
                    const save::model::TerrainGrid& g = scene.grid;
                    const auto tile_of = [&g](glm::vec3 p) { return glm::ivec2 { static_cast<i32>(std::floor((p.x - g.origin_x) / g.tile_size_x)), static_cast<i32>(std::floor((p.z - g.origin_z) / g.tile_size_z)) }; };
                    std::vector<usize> chairs;
                    for (usize i = 0; i < scene.objects.size(); ++i)
                        if (!scene.objects[i].hidden && chair_symbols.contains(scene.objects[i].symbol))
                            chairs.push_back(i);
                    auto& r = scene.sim.registry;
                    std::vector<entt::entity> lifeguards;
                    for (const auto [e, staff] : r.view<const simulation::Staff>(entt::exclude<simulation::Stride>).each())
                        if (staff.role == simulation::StaffRole::Other)
                            lifeguards.push_back(e);
                    const auto seated = [&](entt::entity e, usize chair) { return tile_of(r.get<simulation::Pose>(e).position) == glm::ivec2 { scene.objects[chair].col, scene.objects[chair].row }; };
                    for (const entt::entity e : lifeguards)
                    {
                        if (std::ranges::any_of(chairs, [&](usize c) { return seated(e, c); }))
                            continue;
                        if (const auto shown = std::ranges::find(scene.shown_people, e, &ShownPerson::guest); shown != scene.shown_people.end())
                        {
                            const auto i = static_cast<usize>(shown - scene.shown_people.begin());
                            if (auto panel = scene.desktop->root().find_as<ui::screens::info::InfoPanel>(kInfoName); panel && scene.shown_person == i)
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
                        const glm::mat4& m = scene.places.transforms[c];
                        const units::Radians facing { std::atan2(-m[2][0], -m[2][2]) };
                        if (const auto sitter = std::ranges::find_if(lifeguards, [&](entt::entity e) { return r.valid(e) && seated(e, c); }); sitter != lifeguards.end())
                        {
                            auto& pose = r.get<simulation::Pose>(*sitter);
                            pose.heading = pose.was_heading = facing;
                        }
                        else
                            (void)simulation::add_lifeguard(scene.sim, scene.anchors[c], facing);
                    }
                }
            }
            for (; scene.sim_time >= simulation::kTickSeconds; scene.sim_time -= simulation::kTickSeconds)
            {
                apply_actions();
                constexpr f32 game_seconds = simulation::kTickSeconds;
                simulation::advance(scene.day_clock, game_seconds);
                const f32 before = scene.park.time;
                const i32 weeks = simulation::park::pass_time(scene.park, game_seconds);
                simulation::park::step_campaigns(scene.park, scene.park_model.finance, scene.ledger_month, scene.park_model.campaigns, before);
                simulation::advance_weather(scene.park, scene.park.time - before, scene.sim.gameplay, options.flag(config::game::GameOption::DisableWeather));
                // Research, once the build lists say what each item is. It goes by the calendar, so that a calendar set
                // on by hand takes research with it.
                if (scene.build.items.valid() && scene.build.items.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
                {
                    const std::vector<rct3::park::BuildItem>& catalogue = scene.build.items.get();
                    if (!scene.research_items)
                    {
                        read_path_styles(scene.footpaths, assets);
                        scene.research_items = simulation::research_items(scene.park_model.content, catalogue, scene.footpaths.styles);
                    }
                    const usize had = scene.research.invented.size();
                    simulation::step_research(scene.research, scene.park.time - scene.research_time.value_or(scene.park.time), *scene.research_items, scene.park, scene.park_model.finance, scene.ledger_month, scene.sim.gameplay);
                    // Each new invention can be built from now on, and the player is told.
                    for (usize i = had; i < scene.research.invented.size(); ++i)
                    {
                        const auto entry = std::ranges::find(scene.park_model.content.entries, scene.research.invented[i], &save::model::AssetRequirement::id);
                        if (entry == scene.park_model.content.entries.end())
                            continue;
                        entry->invented = true;
                        using save::model::AssetKind;
                        const auto item = content_item(scene, entry->id);
                        const std::string_view key = entry->kind == AssetKind::Scenery ? simulation::kInventedSceneryKey : entry->kind == AssetKind::PathType ? simulation::kInventedPathKey : entry->kind == AssetKind::QueueType ? simulation::kInventedQueueKey : simulation::kInventedKey;
                        // Named as its build list names it.
                        const std::u16string_view name = assets.strings->get_ignoring_case(content_name(scene, entry->id));
                        simulation::park::post(scene.park.messages, { .text_key = std::string(key), .subject_name = name.empty() ? entry->symbol : strings::to_utf8(name), .build_item = item });
                    }
                    if (scene.research.invented.size() != had)
                        scene.build.offer = rct3::park::BuildOffer(scene.park_model.content);
                    // shortcut: an open list shows the progress it had when opened; refresh it if players watch it grow.
                    scene.build.researching = std::nullopt;
                    if (const auto progress = simulation::research_progress(scene.research, *scene.research_items))
                    {
                        if (const auto item = content_item(scene, progress->id))
                            scene.build.researching = std::pair { *item, progress->done };
                    }
                }
                scene.research_time = scene.park.time;
                // Each new week rates the park again; weeks run through in one frame are rated once.
                if (weeks > 0)
                {
                    // While the park runs, its own litter and lost guests count, and much litter is told to the player.
                    const std::optional<i32> old = scene.simulate ? std::optional(simulation::old_litter(scene.sim)) : std::nullopt;
                    profiling::section("Rating", [&] {
                        simulation::park::RatingInput in = simulation::park::rating_input(scene.people, scene.rides, scene.park_model.awards, scene.park.time);
                        if (old)
                        {
                            in.old_litter = *old;
                            in.lost_guests = static_cast<i32>(std::ranges::distance(scene.sim.registry.view<const simulation::Lost, const simulation::Visitor>()));
                        }
                        simulation::park::rate_week(scene.park, in);
                    });
                    if (old >= kLitterWarning)
                        simulation::park::post(scene.park.messages, { .text_key = "Thought_PI_Park_Litter1" });
                    {
                        // The week's figures for the park's graphs.
                        std::array<i32, 3> ages { };
                        for (const auto [e, visitor] : scene.sim.registry.view<const simulation::Visitor>(entt::exclude<simulation::Left>).each())
                            ++ages[static_cast<usize>(visitor.age)];
                        const auto [intake, income] = week_totals(scene);
                        const i64 cash = scene.park.cash.value_or(units::Money { }).value;
                        auto& began = scene.week_began;
                        simulation::park::close_week(
                            scene.park_model,
                            {
                                .rating = static_cast<i32>(std::lround(scene.park.rating.value_or(0) * simulation::park::kMaxRating)),
                                .guests = scene.park.guests,
                                .adults = ages[static_cast<usize>(simulation::AgeGroup::Adult)],
                                .teenagers = ages[static_cast<usize>(simulation::AgeGroup::Teen)],
                                .children = ages[static_cast<usize>(simulation::AgeGroup::Child)],
                                .intake = static_cast<i32>(intake - began.intake),
                                .cash_less_loan = units::Money { cash } - scene.park.loan,
                                .income = units::Money { income - began.income },
                                .profit = units::Money { cash - began.cash },
                                .park_value = simulation::park::park_value(scene.park.guests, scene.rides),
                                .publicity = scene.park.publicity + simulation::park::campaigns_publicity(scene.park_model.campaigns),
                            });
                        began = { .intake = intake, .income = income, .cash = cash };
                    }
                    // Awards, as each month begins, from the park as it runs. The month the park opens in is not judged.
                    const bool new_month = scene.awards_month && scene.park.date.month != *scene.awards_month;
                    scene.awards_month = scene.park.date.month;
                    if (new_month && scene.simulate && scene.park_model.has_awards)
                    {
                        const entt::registry& r = scene.sim.registry;
                        const save::model::Finance& money = scene.park_model.finance;
                        simulation::AwardFigures f {
                            .guests = scene.park.guests,
                            .rating = static_cast<i32>(std::lround(scene.park.rating.value_or(0) * simulation::park::kMaxRating)),
                            .money = scene.park.cash.has_value(),
                            .fee_charged = scene.park.cash.has_value() && !money.unlimited() && !money.entrance_fee_fixed(),
                            .entrance_fee = { money.entrance_fee },
                            .fair_fee = simulation::fair_entrance_fee(scene.sim),
                            .old_litter = simulation::old_litter(scene.sim),
                        };
                        for (const entt::entity guest : r.view<const simulation::Thoughts, const simulation::Mood>())
                        {
                            std::vector<simulation::ThoughtKind> had;
                            for (const simulation::Thought& t : r.get<const simulation::Thoughts>(guest).recent)
                                if (!std::ranges::contains(had, t.kind))
                                    had.push_back(t.kind);
                            for (const simulation::ThoughtKind kind : had)
                                ++f.thoughts[kind];
                        }
                        std::vector<std::string_view> foods;
                        for (const auto [e, attraction, shop] : r.view<const simulation::Attraction, const simulation::Shop>().each())
                        {
                            ++f.stalls;
                            f.toilets += shop.product == simulation::Product::Toilet ? 1 : 0;
                            if (shop.product != simulation::Product::Food)
                                continue;
                            ++f.food_stalls;
                            // Kinds of food by the kind of stall selling it.
                            const auto stall = std::ranges::find(scene.rides.stalls, attraction.saved, [](const save::model::Stall& s) { return s.base.id; });
                            if (stall != scene.rides.stalls.end() && !std::ranges::contains(foods, std::string_view(stall->base.symbol)))
                                foods.push_back(stall->base.symbol);
                        }
                        f.food_kinds = static_cast<i32>(foods.size());
                        for (usize i = 0; i < scene.rides.rides.size(); ++i)
                        {
                            if (scene.rides.rides[i].base.demolished)
                                continue;
                            const save::model::Assessment& a = scene.rides.rides[i].assessment;
                            f.thrilling += a.valid && a.excitement > 5 && a.intensity > 5 ? 1 : 0;
                            const simulation::RideGroup group = i < scene.ride_groups.size() ? scene.ride_groups[i] : simulation::RideGroup::Other;
                            f.coasters += group == simulation::RideGroup::Coaster ? 1 : 0;
                            f.water_rides += group == simulation::RideGroup::Water ? 1 : 0;
                        }
                        for (const auto [e, upkeep] : r.view<const simulation::Upkeep>(entt::exclude<simulation::PoolDoor>).each())
                        {
                            f.downtime.push_back(upkeep.downtime_share() * units::kPercent);
                            f.reliability += upkeep.reliability.value * units::kPercent;
                            const auto* attraction = r.try_get<const simulation::Attraction>(e);
                            f.running += attraction != nullptr && attraction->open && !attraction->testing && !upkeep.broken ? 1 : 0;
                        }
                        // Rides whose last crash the park still remembers.
                        f.crashed = static_cast<i32>(std::ranges::count_if(scene.rides.rides, [](const save::model::Ride& ride) { return ride.base.time_since_crash.has_value(); }));
                        f.coaster_dangers = scene.park_model.awards.dangerous_coaster_events.value_or(0);
                        f.pool_dangers = scene.park_model.awards.dangerous_pool_events.value_or(0);
                        const bool listed = scene.build.items.valid() && scene.build.items.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
                        if (listed)
                        {
                            f.themed = simulation::themed_attractions(scene.rides, scene.objects, scene.build.items.get());
                            judge_themes(scene);
                        }
                        const std::span<const rct3::park::BuildItem> catalogue = listed ? std::span<const rct3::park::BuildItem>(scene.build.items.get()) : std::span<const rct3::park::BuildItem> { };
                        for (const auto [e, animal] : r.view<const simulation::Animal>().each())
                        {
                            if (animal.job == simulation::AnimalJob::Crated)
                                continue;
                            // The catalogue lists each kind's adult male, adult female, young male and young female in turn.
                            f32 rarity = 0;
                            usize nth = (animal.adult ? 0 : 2) + (animal.male ? 0 : 1);
                            for (const rct3::park::BuildItem& item : catalogue)
                                if (item.kind == rct3::park::BuildKind::Animal && strings::equals_ignoring_case(item.symbol, animal.species) && nth-- == 0)
                                {
                                    rarity = item.rarity;
                                    break;
                                }
                            f.animals.push_back({ .rarity = rarity, .health = animal.health.value, .young = !animal.adult });
                        }
                        if (!f.downtime.empty())
                            f.reliability /= static_cast<f32>(f.downtime.size());
                        std::array<bool, 4> kinds { };
                        for (const auto [e, staff] : r.view<const simulation::Staff>().each())
                        {
                            ++f.staff;
                            if (const auto role = std::to_underlying(staff.role); role < kinds.size())
                                kinds[role] = true;
                        }
                        f.every_staff_kind = std::ranges::all_of(kinds, std::identity { });
                        for (const i32 kind : simulation::award_month(scene.park_model.awards, f, scene.sim.gameplay))
                        {
                            const auto slot = static_cast<usize>(kind);
                            if (slot < scene.park_model.awards.prize_money.size())
                                simulation::park::book(scene.park, scene.park_model.finance, scene.ledger_month, units::Money { -scene.park_model.awards.prize_money[slot] }, simulation::park::LedgerLine::PrizeMoney, simulation::park::Charge::Always);
                            simulation::park::post(scene.park.messages, { .text_key = std::string(simulation::award_message(kind)), .award = kind });
                        }
                    }
                }
                // The scenario's goals, checked as each day begins.
                if (const auto day = static_cast<i64>(std::floor(scene.park.time / (save::model::GameClock::kUnitsPerWeek / 7))); day != scene.goals_day)
                {
                    const i64 days_passed = scene.goals_day ? day - *scene.goals_day : 0;
                    scene.goals_day = day;
                    std::vector<simulation::GoalRide> goal_rides;
                    for (usize i = 0; i < scene.ride_groups.size() && i < scene.rides.rides.size(); ++i)
                        if (!scene.rides.rides[i].base.demolished)
                            goal_rides.push_back({ scene.ride_groups[i], &scene.rides.rides[i] });
                    f32 health = 0;
                    i32 animals = 0;
                    std::vector<simulation::GoalAnimal> goal_animals;
                    for (const auto [e, animal] : scene.sim.registry.view<const simulation::Animal>().each())
                    {
                        health += animal.health.value;
                        ++animals;
                        goal_animals.push_back({ .species = animal.species, .born_here = animal.origin == simulation::AnimalOrigin::Bred });
                    }
                    // The ledger moved on to this month, so that the period before it is last month's.
                    save::model::Finance& money = scene.park_model.finance;
                    (void)simulation::park::ledger_month(money, scene.ledger_month, scene.park.date);
                    const save::model::LedgerPeriod last_month = money.ledger.size() > 1 ? money.ledger[1] : save::model::LedgerPeriod { };
                    // The rides and stalls of each theme, counted only while a challenge running asks for them.
                    save::model::ObjectiveSet& goals = scene.park_model.objectives;
                    const auto running = std::ranges::find(goals.challenges, save::model::ChallengeState::Running, &save::model::Challenge::state);
                    std::vector<i32> themed;
                    if (running != goals.challenges.end() && std::ranges::any_of(goals.conditions, [&](const save::model::Condition& c) { return c.theme && c.challenge == running->challenge_id; }) && scene.build.items.valid() && scene.build.items.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
                    {
                        const std::map<std::string, i32, std::less<>> by_name = simulation::themed_attractions(scene.rides, scene.objects, scene.build.items.get());
                        for (const rct3::park::BuildItem& item : scene.build.items.get())
                            if (const auto n = by_name.find(item.style); item.style_index && *item.style_index >= 0 && n != by_name.end())
                            {
                                themed.resize(std::max(themed.size(), static_cast<usize>(*item.style_index) + 1));
                                themed[static_cast<usize>(*item.style_index)] = n->second;
                            }
                    }
                    // The pools' swimmers, each counted at the complex whose room let them in; only clean water counts.
                    const auto& reg = scene.sim.registry;
                    std::map<entt::entity, i32> swimming;
                    for (const auto [g, swimmer, errand] : reg.view<const simulation::Swimmer, const simulation::Errand>().each())
                        if (reg.valid(errand.target) && reg.all_of<simulation::PoolDoor>(errand.target))
                            ++swimming[reg.get<simulation::PoolDoor>(errand.target).pool];
                    i32 pool_guests = 0;
                    for (const auto [pool, n] : swimming)
                        if (const auto* water = reg.valid(pool) ? reg.try_get<simulation::SwimPool>(pool) : nullptr; water != nullptr && simulation::dirt_step(*water) == 0)
                            pool_guests = std::max(pool_guests, n);
                    // The plants standing in the park, counted only while a goal asks for them.
                    std::array<i32, 3> plants { };
                    if (std::ranges::contains(goals.conditions, save::model::ConditionKind::SceneryItems, &save::model::Condition::kind))
                        for (const save::model::PlacedObject& o : scene.objects)
                            if (const auto model = scene.models.find(rct3::park::object::model_ref(o)); !o.hidden && scene.grid.contains(o.col, o.row) && model != scene.models.end())
                                switch (static_cast<rct3::park::ItemCategory>(model->second.category))
                                {
                                    case rct3::park::ItemCategory::Tree:
                                        ++plants[0];
                                        break;
                                    case rct3::park::ItemCategory::Shrub:
                                        ++plants[1];
                                        break;
                                    case rct3::park::ItemCategory::Flowers:
                                        ++plants[2];
                                        break;
                                    default:
                                        break;
                                }
                    // Those each gallery had as the park was loaded, and those since.
                    // shortcut: a gallery pulled down takes its visitors with it; keep a park total when goals need it.
                    i64 gallery_visitors = 0;
                    for (const save::model::Ride& ride : scene.rides.rides)
                        gallery_visitors += ride.kind == save::model::RideKind::Gallery && !ride.base.demolished ? ride.base.total_guests : 0;
                    for (const auto [e, a, gallery] : scene.sim.registry.view<const simulation::Attraction, const simulation::Gallery>().each())
                        gallery_visitors += a.customers;
                    const simulation::ParkFigures figures {
                        .park_value = { simulation::park::park_value(scene.park.guests, scene.rides).value },
                        .guests = scene.park.guests,
                        .rating = static_cast<i32>(std::lround(scene.park.rating.value_or(0) * simulation::park::kMaxRating)),
                        .loan = scene.park.loan,
                        .last_month = last_month,
                        .animal_health = animals > 0 ? static_cast<i32>(std::floor(health / static_cast<f32>(animals) * units::kPercent)) : 0,
                        .dung = static_cast<i32>(scene.sim.registry.view<const simulation::Dung>().size()),
                        .rides = goal_rides,
                        .themed = themed,
                        .pool_guests = pool_guests,
                        .plants = plants,
                        .animals = goal_animals,
                        .this_month = money.ledger.empty() ? save::model::LedgerPeriod { } : money.ledger.front(),
                        .months_before = money.cumulative.value_or(save::model::LedgerPeriod { }),
                        .galleries = static_cast<i32>(std::ranges::count_if(scene.rides.rides, [](const save::model::Ride& r) { return r.kind == save::model::RideKind::Gallery && !r.base.demolished; })),
                        .gallery_visitors = gallery_visitors,
                    };
                    scene.goal_readings.clear();
                    for (const save::model::Condition& c : scene.park_model.objectives.conditions)
                        scene.goal_readings.push_back(simulation::read_goal(c, figures));
                    if (const auto won = simulation::check_goals(scene.park_model.objectives, figures, scene.park.time, scene.park.messages))
                    {
                        for (const i32 prize : *won)
                        {
                            if (prize == 0)
                                continue;
                            simulation::give_prize(scene.park, scene.park_model.finance, scene.ledger_month, scene.grid, scene.research, prize);
                            scene.prizes.emplace_back(simulation::prize_message(prize));
                            scene.map.stale = true; // Land put on sale shows on the map
                            // A level won, every guest out on the paths jumps for joy.
                            if (prize >= simulation::kApprenticePrize)
                            {
                                ++scene.levels_won;
                                // In a career, the scenario is done at that level.
                                if (!scene.game.career.empty())
                                {
                                    const auto status = static_cast<career::ScenarioStatus>(static_cast<i32>(career::ScenarioStatus::Apprentice) + prize - simulation::kApprenticePrize);
                                    const auto now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
                                    if (auto changed = career::change_career(
                                            scene.game.career,
                                            [&](career::Career& c) {
                                                if (const auto s = std::ranges::find(c.scenarios, scene.game.scenario, &career::ScenarioProgress::id); s != c.scenarios.end())
                                                    career::complete(c, static_cast<usize>(s - c.scenarios.begin()), status, now);
                                            });
                                        !changed)
                                        logging::logger("park").warning("careers: {}", changed.error());
                                }
                                for (const entt::entity guest : scene.sim.registry.view<simulation::Stride, simulation::Mood>())
                                    scene.sim.registry.emplace_or_replace<simulation::Gesture>(guest, simulation::GestureKind::Cheer, simulation::kTuning.gestures.shown);
                            }
                        }
                    }
                    // The scenario's challenges: offered in turn, and judged while one runs. One met gives its prizes,
                    // told with its completion text.
                    if (const auto met = simulation::step_challenges(goals, figures, static_cast<f32>(days_passed) * simulation::kChallengeDay, scene.park.messages))
                    {
                        const save::model::Challenge& c = goals.challenges[*met];
                        simulation::give_challenge_prizes(scene.park, scene.park_model.finance, scene.ledger_month, scene.research, goals, c);
                        const std::u16string_view done = assets.strings->get_ignoring_case(c.completion_key);
                        scene.challenge_notes.push_back(std::u16string(done.empty() ? assets.strings->get("Challenge_DefaultCompletionText") : done) + u"\n\n" + ui::screens::management::challenge_prizes_text(c, ui::screens::management::PrizesTold::Won, *assets.strings, info_units(assets, options)));
                        simulation::park::post(scene.park.messages, { .text_key = "Challenge_DefaultCompletionText" });
                    }
                }
                simulation::park::age(scene.park.messages, game_seconds);
                tick_park_fireworks(scene);
                if (!scene.simulate)
                    continue;
                scene.sim.registry.ctx().insert_or_assign(simulation::park::guest_weather(scene.park));
                scene.sim.registry.ctx().insert_or_assign(simulation::Daylight { scene.day_clock.time });
                if (!scene.fireworks.playing.empty())
                {
                    // shortcut: the guests see the first display playing only; the watching step reads each display's shots next.
                    const particles::ShotKind kind = particles::main_kind(scene.fireworks.displays[scene.fireworks.playing.front().display]);
                    const simulation::ThoughtKind thought = kind == particles::ShotKind::WaterJet ? simulation::ThoughtKind::WaterShowGood : kind == particles::ShotKind::Laser ? simulation::ThoughtKind::LasersGood : simulation::ThoughtKind::GreatFireworks;
                    scene.sim.registry.ctx().insert_or_assign(simulation::FireworkShow { .centre = scene.fireworks.playing.front().centre, .dark = simulation::is_night(scene.day_clock.time), .thought = thought });
                }
                else
                    scene.sim.registry.ctx().erase<simulation::FireworkShow>();
                const i64 fee = scene.park_model.has_finance ? scene.park_model.finance.entrance_fee : 0;
                simulation::Draw draw { .entrance_fee = { fee }, .pool_squares = static_cast<u32>(scene.footpaths.pools.size()), .rating = scene.park.rating, .guest_cash = { scene.park_model.has_finance ? scene.park_model.finance.average_guest_cash : 0 }, .guest_bank = { scene.park_model.has_finance ? scene.park_model.finance.average_guest_bank_funds : 0 } };
                draw.free_rides = scene.park_model.has_finance && scene.park_model.finance.free_rides();
                // Running campaigns draw parties of their own, some with coupons, and so does a challenge's publicity as
                // a plain advertising campaign would.
                if (scene.park.time < scene.park_model.objectives.publicity_until)
                    draw.advertised += simulation::park::campaign_pull(save::model::CampaignKind::Advertising);
                for (const save::model::Campaign& c : scene.park_model.campaigns)
                {
                    const f32 pull = simulation::park::campaign_pull(c.kind);
                    draw.advertised += pull;
                    if (c.kind == save::model::CampaignKind::ParkVouchers)
                        draw.entry_coupons += pull;
                    else if (c.kind == save::model::CampaignKind::AttractionVouchers)
                    {
                        draw.ride_coupons += pull;
                        draw.coupon_ride = c.attraction;
                    }
                }
                scene.sim.registry.ctx().insert_or_assign(draw);
                if (auto* passports = scene.sim.registry.ctx().find<simulation::PassportRules>())
                    passports->park_cash = scene.park.cash;
                // Each enclosure's tiles and plants, looked over every few seconds as plants come and go.
                if (scene.sim.tick >= scene.sites_due)
                {
                    constexpr u64 kSitesEvery = 40;
                    scene.sites_due = scene.sim.tick + kSitesEvery;
                    scene.enclosure_sites.assign(scene.enclosures.fences.size(), { });
                    for (const std::optional<i32>& t : scene.enclosures.tiles)
                        if (t && static_cast<usize>(*t) < scene.enclosure_sites.size())
                            ++scene.enclosure_sites[static_cast<usize>(*t)].tiles;
                    for (const save::model::PlacedObject& o : scene.objects)
                    {
                        const std::optional<i32> in = o.hidden ? std::nullopt : scene.enclosures.at(o.col, o.row);
                        if (!in || static_cast<usize>(*in) >= scene.enclosure_sites.size())
                            continue;
                        const auto model = scene.models.find(rct3::park::object::model_key(o));
                        if (model != scene.models.end() && model->second.category <= std::to_underlying(rct3::park::ItemCategory::Flowers))
                            ++scene.enclosure_sites[static_cast<usize>(*in)].plants;
                    }
                    // Its water and how level its ground lies, for those looking in through its galleries.
                    if (!scene.sim.registry.view<const simulation::Gallery>().empty())
                    {
                        constexpr f32 kLevel = 0.5f; ///< Chosen by eye: corners this close in height read as flat ground
                        const simulation::WaterTiles water = simulation::water_tiles(scene.grid, scene.footpaths.water.bodies);
                        for (i32 row = 0; row < scene.grid.height; ++row)
                            for (i32 col = 0; col < scene.grid.width; ++col)
                            {
                                const std::optional<i32> in = scene.enclosures.at(col, row);
                                if (!in || static_cast<usize>(*in) >= scene.enclosure_sites.size())
                                    continue;
                                simulation::EnclosureSite& site = scene.enclosure_sites[static_cast<usize>(*in)];
                                const auto [low, high] = std::ranges::minmax(scene.grid.at(col, row).corners);
                                site.level += high - low < kLevel ? 1 : 0;
                                site.water += water.at(col, row) ? 1 : 0;
                            }
                        simulation::rate_galleries(scene.sim, scene.enclosure_sites);
                        // The window shows a gallery's excitement as a ride's, out of ten.
                        for (const auto [e, a, gallery] : scene.sim.registry.view<const simulation::Attraction, const simulation::Gallery>().each())
                            if (const auto ride = std::ranges::find(scene.rides.rides, a.saved, [](const save::model::Ride& r) { return r.base.id; }); a.saved != 0 && ride != scene.rides.rides.end())
                            {
                                ride->assessment = { .valid = true, .excitement = gallery.excitement.value * 10 };
                                // Satisfaction, as a whole percent: of those who watched since loading, those pleased.
                                if (gallery.watched > 0)
                                    ride->base.satisfaction = static_cast<f32>(gallery.pleased) * units::kPercent / static_cast<f32>(gallery.watched);
                            }
                    }
                    // What guests think of each ride and stall goes on its save, for the windows and lists: it starts
                    // from what the save kept, then follows the guests.
                    for (const auto [e, a] : scene.sim.registry.view<const simulation::Attraction>().each())
                    {
                        if (a.saved == 0 || !scene.sim.registry.any_of<simulation::CycleRide, simulation::Shop>(e))
                            continue;
                        const auto ride = std::ranges::find(scene.rides.rides, a.saved, [](const save::model::Ride& r) { return r.base.id; });
                        const auto stall = std::ranges::find(scene.rides.stalls, a.saved, [](const save::model::Stall& s) { return s.base.id; });
                        save::model::AttractionCommon* common = ride != scene.rides.rides.end() ? &ride->base : stall != scene.rides.stalls.end() ? &stall->base : nullptr;
                        if (common == nullptr)
                            continue;
                        const auto& opinion = scene.sim.registry.get_or_emplace<simulation::Opinion>(e, simulation::Opinion { .popularity = common->popularity, .satisfaction = common->satisfaction });
                        common->popularity = opinion.popularity;
                        common->satisfaction = opinion.satisfaction;
                    }
                }
                profiling::section("Guests", [&] {
                    simulation::step(scene.sim);
                    born += simulation::step_animals(scene.sim, animal_ground, { simulation::kTickSeconds }, scene.park.messages);
                    simulation::step_toys(scene.sim, animal_ground, { simulation::kTickSeconds });
                    simulation::step_adoptions(scene.sim, { simulation::kTickSeconds });
                    simulation::step_animal_care(scene.sim, scene.enclosure_sites, { simulation::kTickSeconds }, scene.park.messages);
                    fences_worn = simulation::step_fence_wear(scene.sim, scene.enclosures, animal_ground, strength, { simulation::kTickSeconds }, scene.park.messages) || fences_worn;
                    simulation::step_wild_birds(scene.sim, birds, { simulation::kTickSeconds });
                });
                // A coaster's lap just run becomes its graphs, and its test results.
                for (usize i = 0; i < scene.ride_entities.size() && i < scene.rides.rides.size(); ++i)
                    if (scene.ride_entities[i] != entt::null && simulation::take_lap(scene.sim, scene.ride_entities[i], scene.rides.rides[i]))
                        scene.info_after_actions = scene.info_after_actions || (scene.shown == rct3::park::AttractionRef::of(save::model::RideIndex { i }) && (scene.info_tab == ui::screens::info::AttractionTab::Tests || scene.info_tab == ui::screens::info::AttractionTab::Graphs));
                // The scenario's VIPs: told of, let in, looking round and judging the park as they go.
                std::map<std::string_view, i32, std::less<>> theme_of; // Of each themed item, by symbol
                const auto themed = [&](glm::vec3 at, i32 theme, i32 reach) {
                    if (theme_of.empty() && scene.build.items.valid() && scene.build.items.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
                        for (const rct3::park::BuildItem& item : scene.build.items.get())
                            if (item.style_index)
                                theme_of.try_emplace(item.symbol, *item.style_index);
                    const save::model::TerrainGrid& g = scene.grid;
                    if (g.tile_size_x <= 0 || g.tile_size_z <= 0)
                        return 0;
                    const glm::ivec2 tile { static_cast<i32>(std::floor((at.x - g.origin_x) / g.tile_size_x)), static_cast<i32>(std::floor((at.z - g.origin_z) / g.tile_size_z)) };
                    // shortcut: the theme numbers of a VIP goal are taken to be the build catalogue's; check them
                    // against a level whose VIP wants a theme if themed areas are never found.
                    return static_cast<i32>(std::ranges::count_if(scene.objects, [&](const save::model::PlacedObject& o) {
                        const auto found = theme_of.find(o.symbol);
                        return found != theme_of.end() && found->second == theme && std::abs(o.col - tile.x) <= reach && std::abs(o.row - tile.y) <= reach;
                    }));
                };
                const auto name = [&](u8 who) { return strings::to_utf8(assets.strings->get(simulation::vip_name_key(who))); };
                simulation::advance_vips(scene.sim, scene.park_model.objectives, scene.park.time, game_seconds, scene.park.messages, { .name = name, .themed = themed });
                // What guests bought at stalls counts to the challenge running.
                auto& sales = scene.sim.registry.ctx().emplace<simulation::Sales>();
                for (const simulation::Sales::Sale& sale : sales.sold)
                {
                    const auto* attraction = scene.sim.registry.try_get<const simulation::Attraction>(sale.stall);
                    const auto* shop = scene.sim.registry.try_get<const simulation::Shop>(sale.stall);
                    if (attraction == nullptr || shop == nullptr)
                        continue;
                    const auto stall = std::ranges::find(scene.rides.stalls, attraction->saved, [](const save::model::Stall& st) { return st.base.id; });
                    simulation::count_sale(scene.park_model.objectives, stall != scene.rides.stalls.end() ? std::string_view(stall->base.symbol) : std::string_view { }, sale.ware < shop->menu.size() ? std::string_view(shop->menu[sale.ware].symbol) : std::string_view { });
                }
                sales.sold.clear();
                // The guests in the park now, coming in at the gate and going home, for the bar and the rating.
                const auto inside = scene.sim.registry.view<const simulation::Visitor>(entt::exclude<simulation::Left>);
                scene.park.guests = static_cast<i32>(std::ranges::distance(inside.begin(), inside.end()));
                // Each thing broken costs the park some rating, and bad runs of it are told to the player.
                if (const auto* vandalism = scene.sim.registry.ctx().find<simulation::Vandalism>())
                {
                    const auto broken = static_cast<f32>(vandalism->broken - scene.vandalism_seen);
                    if (scene.park.rating)
                        *scene.park.rating = std::max(0.0f, *scene.park.rating - kVandalismPenalty * broken / static_cast<f32>(simulation::park::kMaxRating));
                    scene.vandalism_seen = vandalism->broken;
                    for (; scene.vandalism_warnings_seen < vandalism->warnings; ++scene.vandalism_warnings_seen)
                        simulation::park::post(scene.park.messages, { .text_key = "Thought_PI_Park_Vandalism1" });
                }
                if (!scene.themes_judged && scene.build.items.valid() && scene.build.items.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
                    judge_themes(scene);
                // The animals the park came with, given their species' care once the build lists say it; those kept
                // in our save have theirs. shortcut: each animal's appetite and sociability are drawn afresh rather
                // than read from the original park; read them if players see animals change on loading. Every
                // meat-eater, kept in our save or not, learns its prey from its species, and every animal its danger.
                if (!scene.animals_cared && scene.build.items.valid() && scene.build.items.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
                {
                    auto& r = scene.sim.registry;
                    for (const auto [e, animal] : r.view<const simulation::Animal>().each())
                    {
                        auto& care = r.get_or_emplace<simulation::AnimalCare>(e);
                        const auto item = std::ranges::find_if(scene.build.items.get(), [&](const rct3::park::BuildItem& i) { return i.kind == rct3::park::BuildKind::Animal && i.symbol == animal.species; });
                        if (item == scene.build.items.get().end())
                            continue;
                        if (!item->prey.empty())
                            r.get_or_emplace<simulation::Hunter>(e).prey = item->prey; // Keeping a chase a save carried on
                        r.emplace_or_replace<simulation::Danger>(e, simulation::Danger { .by_age = item->danger });
                        if (care.house.empty() && care.space == 0)
                            care = simulation::care_for(item->care, item->needs, scene.sim.gameplay);
                        care.rarity = item->rarity;
                    }
                    scene.animals_cared = true;
                }
                // What the park's inspector found wrong, each told about the attraction or worker they found it at,
                // or about the guests.
                if (auto* findings = scene.sim.registry.ctx().find<simulation::Findings>())
                {
                    using enum simulation::Finding;
                    constexpr std::array<std::string_view, 34> kKeys { // By Finding
                                                                       "Thought_PI_Stall_TooExpensive1",
                                                                       "Thought_PI_Stall_TooCheap1",
                                                                       "Thought_PI_Ride_LongQueueTime1",
                                                                       "Thought_PI_Ride_NoPathToEntrance1",
                                                                       "Thought_PI_General_NoMaintenanceManNear1",
                                                                       "Thought_PI_Vista_InappropriateStyle1",
                                                                       "Thought_PI_Staff_Lazy1",
                                                                       "Thought_PI_Staff_Unhappy1",
                                                                       "Thought_PI_PoolDirty1",
                                                                       "Thought_PI_PoolVeryDirty1",
                                                                       "Thought_PI_Guests_Hungry1",
                                                                       "Thought_PI_Guests_Thirsty1",
                                                                       "Thought_PI_Guests_Tired1",
                                                                       "Thought_PI_Guests_Toilet1",
                                                                       "Thought_PI_NoMechanicsCanReachRide1",
                                                                       "Thought_PI_MechanicBadZones1",
                                                                       "Thought_PI_Park_Breakdowns1",
                                                                       "Thought_PI_Staff_NoPathToGetTo1",
                                                                       "Thought_PI_NoKeepersCanReachShelter1",
                                                                       "Thought_PI_AnimalKeepersBadZones1",
                                                                       "Thought_PI_AnimalHungryFoodTroughsEmpty1",
                                                                       "Thought_PI_TooMuchDung1",
                                                                       "Thought_PI_DangerousFlume1",
                                                                       "Thought_PI_DangerousDivingBoard1",
                                                                       "StaffMessage_WantsToResign",
                                                                       "StaffMessage_Resigned",
                                                                       "Thought_PI_AnimalNeedsHouse1",
                                                                       "Thought_PI_HouseFullyOccupied1",
                                                                       "Thought_PI_AnimalCannotReachHouse1",
                                                                       "Thought_PI_AnimalLonely1",
                                                                       "Thought_PI_AnimalAntiSocial1",
                                                                       "Thought_PI_EnclosureTooSmall1",
                                                                       "Thought_PI_EnclosureOvercrowded1",
                                                                       "Thought_PI_AnimalKeeperCantReachHut1"
                    };
                    std::vector<entt::entity> quitting;
                    const auto& r = scene.sim.registry;
                    for (const auto& [finding, at] : findings->found)
                    {
                        simulation::park::ParkMessage message { .text_key = std::string(kKeys[std::to_underlying(finding)]) };
                        if (const auto* attraction = r.valid(at) ? r.try_get<simulation::Attraction>(at) : nullptr)
                        {
                            const bool stall = r.all_of<simulation::Shop>(at);
                            if (finding == NoPath && stall)
                                message.text_key = "Thought_PI_Stall_NoPathToGetTo1";
                            if (attraction->saved != 0)
                                message.subject = attraction->saved;
                            // A pool's changing room, by the pool complex's name.
                            if (const auto* door = r.try_get<simulation::PoolDoor>(at))
                                if (const auto room = std::ranges::find_if(scene.pools.rooms, [&](const auto& room) { return room.col == door->col && room.row == door->row; }); room != scene.pools.rooms.end())
                                    message.subject_name = room->complex_name;
                            message.panel = ui::screens::info::message_panel(finding == TooDear || finding == TooCheap ? ui::screens::info::AttractionTab::Items : (finding == NoMechanic || finding == NoMechanicCanReach || finding == BadZones) && !stall ? ui::screens::info::AttractionTab::Maintenance : ui::screens::info::AttractionTab::Mode);
                        }
                        // shortcut: a worker is named but cannot be gone to from the message; add it once messages open people.
                        else if (const auto shown = std::ranges::find(scene.shown_people, at, &ShownPerson::guest); r.valid(at) && shown != scene.shown_people.end() && shown->staff && shown->saved < scene.people.staff.size())
                        {
                            message.subject_name = strings::to_utf8(ui::screens::info::person_name({ .staff = &scene.people.staff[shown->saved] }, *assets.strings));
                            if (finding == Quit)
                                quitting.push_back(at);
                        }
                        // An animal by its name, an animal house by its scenery item's.
                        else if (const auto* animal = r.valid(at) ? r.try_get<simulation::Animal>(at) : nullptr)
                            message.subject_name = animal->name;
                        else if (const auto* house = r.valid(at) ? r.try_get<simulation::AnimalHouse>(at) : nullptr)
                        {
                            const auto placed = std::ranges::find(scene.objects, house->object, &save::model::PlacedObject::id);
                            if (placed != scene.objects.end() && scene.build.items.valid() && scene.build.items.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
                                if (const auto item = std::ranges::find(scene.build.items.get(), placed->symbol, &rct3::park::BuildItem::symbol); item != scene.build.items.get().end())
                                    message.subject_name = strings::to_utf8(assets.strings->get(item->name_text));
                        }
                        else if (r.valid(at))
                            continue; // Gone since
                        simulation::park::post(scene.park.messages, std::move(message));
                    }
                    findings->found.clear();
                    // A worker who quits goes as one sacked does, their window with them.
                    for (const entt::entity e : quitting)
                        if (const auto shown = std::ranges::find(scene.shown_people, e, &ShownPerson::guest); shown != scene.shown_people.end())
                        {
                            const auto i = static_cast<usize>(shown - scene.shown_people.begin());
                            if (auto panel = scene.desktop->root().find_as<ui::screens::info::InfoPanel>(kInfoName); panel && scene.shown_person == i)
                                panel->hide();
                            fire(scene, i);
                        }
                }
                // Staff are paid from the park's cash, and the player hears of rides breaking down and being fixed.
                if (const auto* payroll = scene.sim.registry.ctx().find<simulation::Payroll>())
                {
                    simulation::park::book(scene.park, scene.park_model.finance, scene.ledger_month, units::Money { payroll->paid.value - scene.wages_seen }, simulation::park::LedgerLine::StaffWages, simulation::park::Charge::Always);
                    scene.wages_seen = payroll->paid.value;
                }
                // So are pools' cleaning fluids and stalls' stock, and what guests pay for rides, shops and entry
                // goes into it, each on its own line. A line nothing moved on stays as it was, unshown if the park
                // file never had it.
                const auto* supplies = scene.sim.registry.ctx().find<simulation::Supplies>();
                const auto* receipts = scene.sim.registry.ctx().find<simulation::Receipts>();
                for (usize line = 0; line < simulation::park::kLedgerLines; ++line)
                    if (const i64 cost = (supplies ? supplies->paid[line].value - scene.supplies_seen.paid[line].value : 0) - (receipts ? receipts->paid[line].value - scene.receipts_seen.paid[line].value : 0); cost != 0)
                        simulation::park::book(scene.park, scene.park_model.finance, scene.ledger_month, units::Money { cost }, static_cast<simulation::park::LedgerLine>(line), simulation::park::Charge::Always);
                // Adopters' fees, each on its species' spending too.
                if (auto* adopted = scene.sim.registry.ctx().find<simulation::AdoptionIncome>())
                    for (const auto& paid : std::exchange(adopted->paid, { }))
                        simulation::park::book(scene.park, scene.park_model.finance, scene.ledger_month, units::Money { -paid.fee.value }, simulation::park::LedgerLine::AnimalAdoptions, simulation::park::Charge::Always, paid.species);
                if (supplies)
                    scene.supplies_seen = *supplies;
                if (receipts)
                    scene.receipts_seen = *receipts;
                // The loan's interest and the open rides' running costs come out of it whether it can pay or not.
                {
                    auto& charges = scene.sim.registry.ctx().emplace<simulation::Charges>();
                    charges.loan = scene.park.loan;
                    charges.rate = scene.park_model.finance.interest_rate_percent;
                    simulation::park::book(scene.park, scene.park_model.finance, scene.ledger_month, std::exchange(charges.interest, { }), simulation::park::LedgerLine::LoanInterest, simulation::park::Charge::Always);
                    simulation::park::book(scene.park, scene.park_model.finance, scene.ledger_month, std::exchange(charges.running, { }), simulation::park::LedgerLine::RideRunningCosts, simulation::park::Charge::Always);
                }
                // The rides' upkeep into the saved rides, for their windows to show.
                for (usize i = 0; i < scene.ride_entities.size() && i < scene.rides.rides.size(); ++i)
                {
                    const auto* upkeep = scene.ride_entities[i] != entt::null ? scene.sim.registry.try_get<simulation::Upkeep>(scene.ride_entities[i]) : nullptr;
                    if (upkeep == nullptr)
                        continue;
                    save::model::Ride& ride = scene.rides.rides[i];
                    ride.breakdown.reliability = upkeep->reliability.value * units::kPercent;
                    ride.breakdown.current = static_cast<save::model::BreakdownKind>(std::to_underlying(upkeep->kind));
                    ride.breakdown.last = static_cast<save::model::BreakdownKind>(std::to_underlying(upkeep->last));
                    ride.base.time_since_inspection = upkeep->since_inspection;
                    ride.breakdown.downtime_windows = upkeep->downtime;
                    ride.breakdown.saved_downtime_percent.reset();
                    using enum save::model::RepairStatus;
                    ride.base.repair_status = !upkeep->broken ? Fine : upkeep->mechanic == entt::null ? MechanicCalled : MechanicOnTheWay;
                    ride.base.mechanic_asked = upkeep->called;
                    ride.base.flags = upkeep->broken ? ride.base.flags | save::model::AttractionCommon::kBrokenDown : ride.base.flags & ~save::model::AttractionCommon::kBrokenDown;
                }
                // A crash closes its ride, counts as dangerous for the awards, and is remembered a while.
                for (usize i = 0; i < scene.ride_entities.size() && i < scene.rides.rides.size(); ++i)
                {
                    const auto* wrecks = scene.ride_entities[i] != entt::null ? scene.sim.registry.try_get<simulation::Wrecks>(scene.ride_entities[i]) : nullptr;
                    if (wrecks == nullptr)
                        continue;
                    save::model::Ride& ride = scene.rides.rides[i];
                    ride.base.time_since_crash = wrecks->since;
                    // Each wreck goes up in flames and smoke as it blows up.
                    for (usize t = 0; t < wrecks->trains.size(); ++t)
                        for (usize k = 0; k < wrecks->trains[t].size(); ++k)
                        {
                            const simulation::Wreck& wreck = wrecks->trains[t][k];
                            const auto key = std::tuple { scene.ride_entities[i], t, k };
                            if (wreck.state == simulation::WreckState::Flying)
                                scene.wrecks_blown.erase(key);
                            else if (wreck.state == simulation::WreckState::Burning && scene.wrecks_blown.insert(key).second)
                                for (const std::string_view effect : { "CoasterExplosion", "CoasterSmoke" })
                                    fire_park_particles(scene.particles, effect, wreck.at, glm::vec3(0, 1, 0));
                        }
                    auto& [crashes, dangers, injured] = scene.crashes_seen[scene.ride_entities[i]];
                    if (wrecks->crashes == crashes)
                        continue;
                    crashes = wrecks->crashes;
                    const u32 hurt = wrecks->injured - std::exchange(injured, wrecks->injured);
                    simulation::park::post(scene.park.messages, { .text_key = hurt > 0 ? "Thought_PI_Ride_Crashed_Injuries1" : "Thought_PI_Ride_Crashed1", .subject = ride.base.id, .number = hurt });
                    ride.base.state = save::model::AttractionState::Closed;
                    scene.shown_closed = scene.shown_closed || (scene.shown && scene.shown->kind == rct3::park::AttractionRef::Kind::Ride && scene.shown->index == i);
                    auto& events = scene.park_model.awards.dangerous_coaster_events;
                    events = events.value_or(0) + static_cast<i32>(wrecks->dangers - dangers);
                    dangers = wrecks->dangers;
                }
                // Each hard landing off a pool slide or a diving board is dangerous for the awards too.
                if (auto* pool = scene.sim.registry.ctx().find<simulation::PoolDangers>(); pool != nullptr && pool->landings > 0)
                {
                    auto& events = scene.park_model.awards.dangerous_pool_events;
                    events = events.value_or(0) + static_cast<i32>(std::exchange(pool->landings, 0));
                }
                for (const auto [e, upkeep, attraction] : scene.sim.registry.view<const simulation::Upkeep, const simulation::Attraction>().each())
                {
                    const auto at = std::ranges::find(scene.ride_entities, e);
                    const auto index = static_cast<usize>(at - scene.ride_entities.begin());
                    // Stalls and cash machines break with time and have no maintenance page: their messages open
                    // the window, and the window shows the state.
                    const bool stall = upkeep.break_in.has_value();
                    // Named once shown, as the window names them.
                    const auto tell = [&](std::string_view key) {
                        if (stall)
                            simulation::park::post(scene.park.messages, { .text_key = std::string(key), .subject = attraction.saved != 0 ? std::optional(attraction.saved) : std::nullopt, .panel = ui::screens::info::message_panel(ui::screens::info::AttractionTab::View) });
                        else
                            simulation::park::post(scene.park.messages, { .text_key = std::string(key), .subject = index < scene.rides.rides.size() ? std::optional(scene.rides.rides[index].base.id) : std::nullopt, .panel = ui::screens::info::message_panel(ui::screens::info::AttractionTab::Maintenance), .field_key = std::string(ui::screens::info::breakdown_key(static_cast<save::model::BreakdownKind>(std::to_underlying(upkeep.kind)))) });
                    };
                    const auto* shop = scene.sim.registry.try_get<simulation::Shop>(e);
                    const bool cash = shop != nullptr && shop->product == simulation::Product::CashMachine;
                    const auto unreliable = std::ranges::find(scene.unreliable_rides, e);
                    if ((upkeep.reliability.value < kLowReliability) != (unreliable != scene.unreliable_rides.end()))
                    {
                        if (unreliable == scene.unreliable_rides.end())
                        {
                            scene.unreliable_rides.push_back(e);
                            tell("RideReliabilityLow");
                        }
                        else
                            scene.unreliable_rides.erase(unreliable);
                    }
                    const auto told = std::ranges::find(scene.broken_rides, e, &BrokenRide::ride);
                    if (upkeep.broken && told != scene.broken_rides.end() && (told->unrepaired.value += game_seconds) >= kStillBrokenReminder.value)
                    {
                        told->unrepaired = { };
                        tell(!stall ? "RideStillBrokenMessage" : cash ? "CashMachineStillBrokenMessage" : "FoodStallStillBrokenMessage");
                    }
                    // A broken stall's or cash machine's state into the saved one, for its window to show.
                    if (stall && (upkeep.broken || told != scene.broken_rides.end()))
                    {
                        const auto mine = [&](const save::model::AttractionCommon& base) { return base.id == attraction.saved; };
                        const auto s = std::ranges::find_if(scene.rides.stalls, mine, &save::model::Stall::base);
                        const auto c = std::ranges::find_if(scene.rides.rides, mine, &save::model::Ride::base);
                        if (save::model::AttractionCommon* base = s != scene.rides.stalls.end() ? &s->base : c != scene.rides.rides.end() ? &c->base : nullptr)
                        {
                            using enum save::model::RepairStatus;
                            base->repair_status = !upkeep.broken ? Fine : upkeep.mechanic == entt::null ? MechanicCalled : MechanicOnTheWay;
                            base->flags = upkeep.broken ? base->flags | save::model::AttractionCommon::kBrokenDown : base->flags & ~save::model::AttractionCommon::kBrokenDown;
                        }
                    }
                    if (upkeep.broken == (told != scene.broken_rides.end()))
                        continue;
                    if (upkeep.broken)
                        scene.broken_rides.push_back({ e });
                    else
                        scene.broken_rides.erase(told);
                    // Its window, if open, shows it broken down or mended.
                    if (auto panel = scene.desktop->root().find_as<ui::screens::info::InfoPanel>(kInfoName); panel && panel->visible && scene.shown && scene.shown == attraction_with(scene, attraction.saved))
                        show_info_page(scene, *panel, assets, options);
                    if (stall)
                    {
                        tell(!upkeep.broken ? "RideFixedMessage" : cash ? "CashMachineBrokenMessage" : "FoodStallBrokenMessage");
                        continue;
                    }
                    // Each kind of breakdown has its own message, in the order the kinds are numbered.
                    constexpr std::array<std::string_view, 9> kBroken = { "RideBrokenMessage", "RideBrokenMessageEmergencyStop", "RideBrokenMessageRestraintsFailOpen", "RideBrokenMessageRestraintsFailClose", "RideBrokenMessageDoorsFailOpen", "RideBrokenMessageDoorsFailClose", "RideBrokenMessageStuckLeavingStation", "RideBrokenMessageBrakesFail", "RideBrokenMessageControlFail" };
                    const auto kind = static_cast<usize>(std::to_underlying(upkeep.kind));
                    tell(!upkeep.broken ? "RideFixedMessage" : kind < kBroken.size() ? kBroken[kind] : kBroken[0]);
                    // A broken ride is taped off and gets its own fence back once fixed: the tape panels stand where
                    // the fence's do, so each panel only changes its model.
                    if (index >= scene.rides.rides.size())
                        continue;
                    save::model::Ride& ride = scene.rides.rides[index];
                    ride.override_fence_symbol = upkeep.broken ? kTapeFence : "";
                    ride.override_fence_overlay = upkeep.broken ? kTapeFenceOverlay : "";
                    const save::model::PlacedObject look { .symbol = ride.override_fence_symbol.empty() ? ride.fence_symbol : ride.override_fence_symbol, .overlay = ride.override_fence_symbol.empty() ? ride.fence_overlay : ride.override_fence_overlay };
                    // shortcut: a ride with no fence of its own stays unfenced while broken; add panels for it if
                    // such rides turn up outside old saves.
                    const auto fence = scene.ride_fence_pieces.find(ride.base.id);
                    if (fence == scene.ride_fence_pieces.end() || fence->second.empty() || (!look.symbol.empty() && !load_object_model(scene, scene.placing.models, assets, look)))
                        continue;
                    wait_for_build(scene);
                    for (save::model::PlacedObject& panel : scene.objects)
                    {
                        if (!std::ranges::contains(fence->second, panel.id))
                            continue;
                        panel.hidden = look.symbol.empty(); // Fixed, with no fence of its own
                        if (look.symbol.empty())
                            continue;
                        panel.symbol = look.symbol;
                        panel.overlay = look.overlay;
                    }
                    objects_changed(scene);
                }
            }
            if (fences_worn && fence_wear_changed(scene))
                objects_changed(scene);
            if (born > 0)
                animals_changed(device, scene);
            if (scene.simulate)
            {
                // What is broken looks it, and looks whole again once mended.
                rct3::park::object::Broken broken = scene.broken_panels;
                for (const auto [e, item] : scene.sim.registry.view<const simulation::PathItem>().each())
                    if (item.broken && item.object != 0)
                        broken.insert(item.object);
                if (broken != scene.broken_objects)
                {
                    scene.broken_objects = std::move(broken);
                    objects_changed(scene);
                }
                // Photos of the player's guests at photo spots: from in front of them, framing their party.
                if (auto* photos = scene.sim.registry.ctx().find<simulation::Photos>())
                {
                    const auto& r = scene.sim.registry;
                    const bool wanted = options.flag(config::game::GameOption::AllPhotos) && options.flag(config::game::GameOption::PhotoSpotPhotos);
                    for (const simulation::Photo& photo : std::exchange(photos->taken, { }))
                    {
                        // shortcut: photos past a few waiting are dropped, rather than stalling frame after frame; queue them over time if parks take many at once.
                        if (!wanted || !r.valid(photo.guest) || scene.photos.size() >= 4)
                            continue;
                        std::vector<glm::vec3> points;
                        const auto frame = [&](entt::entity e) {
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
                        scene.photos.push_back({ rct3::park::framed(points, yaw, kPhotoPitch.value, kPhotoClosest), std::format("{} at photo spot_", name.empty() ? "Guest" : name) });
                    }
                }
                // Their money and mood into the saved guests, for their windows and the guest list to show.
                for (const ShownPerson& p : scene.shown_people)
                {
                    if (p.staff || p.saved >= scene.people.guests.size() || !scene.sim.registry.valid(p.guest))
                        continue;
                    save::model::Guest& kept = scene.people.guests[p.saved];
                    if (const auto* wallet = scene.sim.registry.try_get<simulation::Wallet>(p.guest))
                        kept.cash = parkfile::kept_cash(*wallet);
                    if (const auto* favourite = scene.sim.registry.try_get<simulation::Favourite>(p.guest); favourite != nullptr && favourite->saved != 0)
                    {
                        kept.favourite_ride = { favourite->saved };
                        kept.favourite_ride_rating = favourite->score;
                    }
                    if (const auto* mood = scene.sim.registry.try_get<simulation::Mood>(p.guest))
                    {
                        kept.mood_now.happiness = mood->happiness.value;
                        kept.mood_now.energy = mood->energy.value;
                        kept.mood_now.nausea = mood->nausea.value;
                    }
                }
                // New thoughts go into the people's saved thoughts, newest first, for their windows to show.
                for (ShownPerson& p : scene.shown_people)
                {
                    const auto* thoughts = p.guest == entt::null || !scene.sim.registry.valid(p.guest) || p.saved >= (p.staff ? scene.people.staff.size() : scene.people.guests.size()) ? nullptr : scene.sim.registry.try_get<simulation::Thoughts>(p.guest);
                    if (thoughts == nullptr || thoughts->had == p.thoughts_seen)
                        continue;
                    save::model::Person& person = p.staff ? scene.people.staff[p.saved].person : scene.people.guests[p.saved].person;
                    auto& slots = person.thoughts;
                    for (usize k = std::min<usize>(thoughts->had - p.thoughts_seen, thoughts->recent.size()); k-- > 0;)
                    {
                        const simulation::Thought& t = thoughts->recent[k];
                        const auto newest = std::ranges::max(slots, { }, &save::model::Thought::time).time;
                        const auto* about = scene.sim.registry.valid(t.about) ? scene.sim.registry.try_get<simulation::Attraction>(t.about) : nullptr;
                        std::shift_right(slots.begin(), slots.end(), 1);
                        // A thought about a path item is about the placed object it stands as.
                        const auto* item = about == nullptr && scene.sim.registry.valid(t.about) ? scene.sim.registry.try_get<simulation::PathItem>(t.about) : nullptr;
                        slots[0] = { .about = { about != nullptr ? about->saved : item != nullptr ? item->object : 0 }, .id = std::to_underlying(t.kind), .time = std::optional { newest ? *newest + 1 : 0.0f }, .variant = static_cast<i32>(t.variant) };
                        // shortcut: the message names what they thought about but cannot take the view to the
                        // person; add it once messages open people.
                        if (std::string key = ui::thought_text_key(*assets.strings, slots[0].id, slots[0].variant); person.thoughts_to_console && !key.empty())
                            simulation::park::post(scene.park.messages, { .text_key = std::move(key), .subject = about != nullptr && about->saved != 0 ? std::optional(about->saved) : std::nullopt });
                    }
                    p.thoughts_seen = thoughts->had;
                }
                // The staff's mood into the saved staff, for their windows to show.
                for (const ShownPerson& p : scene.shown_people)
                    if (const auto* staff = p.staff && p.saved < scene.people.staff.size() && scene.sim.registry.valid(p.guest) ? scene.sim.registry.try_get<simulation::Staff>(p.guest) : nullptr)
                        simulation::actions::copy_mood(*staff, scene.people.staff[p.saved]);
                // A train that stalled in testing is told to the player.
                for (usize i = 0; i < scene.ride_entities.size() && i < scene.rides.rides.size(); ++i)
                    if (auto* stalls = scene.ride_entities[i] != entt::null ? scene.sim.registry.try_get<simulation::TrainStalls>(scene.ride_entities[i]) : nullptr)
                        for (const glm::vec3& at : std::exchange(stalls->found, { }))
                            track::tell_stall(scene, assets, scene.rides.rides[i], at);
            }
            profiling::section("Cars", [&] { place_cars(scene, viewer, rct3::park::view_projection(scene.camera, aspect(device), scene.seat, scene.seat_across), elapsed, options, *assets.strings); });
        });
        profiling::section("Daylight", [&] { show_time_of_day(scene, viewer); });

        const profiling::Scope zone("Bar");
        if (bar)
        {
            ui::screens::park_view::ParkBarUnits units;
            units.currency = ui::currency(*assets.strings, options.choice(config::game::GameOption::Currency));
            units.fahrenheit = options.choice(config::game::GameOption::TemperatureUnits) == kFahrenheit;
            // The game writes its times with am and pm in English only.
            units.twelve_hour = assets.fonts.language == ui::kDefaultLanguage;
            const auto& ledger = scene.park_model.finance.ledger;
            ui::screens::park_view::ParkBarValues values = ui::screens::park_view::park_bar_values(scene.park, scene.day_clock.time, *assets.strings, units, ledger.size() > 1 ? std::optional(-ledger[1].raw_sum()) : std::nullopt);
            // The player chooses how the day goes in a sandbox, whatever its money.
            if (scene.game.sandbox)
                values.day_mode = scene.day_clock.mode;
            values.animals_loose = !loose_animals(scene).empty();
            bar->show(values);
        }
        if (auto messages = desktop.root().find_as<ui::screens::park_view::MessageDrawer>(kMessagesName))
        {
            // shortcut: only rides and stalls can be gone to, not people or path items; add them when a message names one.
            // Saved parks keep messages without their subject's name, so it is filled in from the attraction.
            ui::screens::park_view::name_subjects(scene.park.messages, scene.rides.rides, scene.rides.stalls, *assets.strings);
            std::vector<ui::screens::park_view::DrawerMessage> shown = ui::screens::park_view::drawer_messages(scene.park.messages, *assets.strings, messages->style());
            // A message about an attraction shows the attraction's own icon, the one it has in the build lists, and
            // the camera when it has none.
            const auto items = scene.build.items.valid() && scene.build.items.wait_for(std::chrono::seconds(0)) == std::future_status::ready ? std::span(scene.build.items.get()) : std::span<const rct3::park::BuildItem> { };
            for (usize i = 0; i < shown.size(); ++i)
            {
                // An invention shows the item's icon and leads to it in its build list.
                if (const auto& b = scene.park.messages.list[i].build_item; b && *b < items.size())
                {
                    if (!items[*b].icon.empty())
                        shown[i].icon = items[*b].icon;
                    shown[i].clickable = true;
                    continue;
                }
                // A display's shows the fireworks, while they last.
                if (scene.park.messages.list[i].text_key == kDisplayMessage)
                {
                    shown[i].icon = "Firework_Icon";
                    shown[i].clickable = !scene.fireworks.playing.empty();
                    continue;
                }
                const auto& subject = scene.park.messages.list[i].subject;
                const auto ref = subject ? attraction_with(scene, *subject) : std::nullopt;
                if (!ref)
                    continue;
                std::string overlay = ref->kind == rct3::park::AttractionRef::Kind::Stall ? scene.rides.stalls[ref->index].base.overlay_path : scene.rides.rides[ref->index].base.overlay_path;
                std::ranges::replace(overlay, '\\', '/');
                const auto item = std::ranges::find_if(items, [&](const rct3::park::BuildItem& it) { return !it.icon.empty() && strings::equals_ignoring_case(it.overlay, overlay); });
                if (item != items.end())
                    shown[i].icon = item->icon;
                shown[i].clickable = true;
            }
            messages->show(shown);
            scene.message_alert = scene.message_alert || messages->take_alert();
            const auto serial = messages->take_clicked();
            const auto message = serial ? std::ranges::find(scene.park.messages.list, *serial, &simulation::park::ParkMessage::serial) : scene.park.messages.list.end();
            // An award's icon opens the park's awards, as the game does.
            if (const auto show = message != scene.park.messages.list.end() && message->text_key == kDisplayMessage ? park_display_view(scene, scene.camera.yaw) : std::nullopt)
                scene.camera = *show;
            else if (message != scene.park.messages.list.end() && message->award)
                open_management_window(desktop, ui::screens::management::ManagementTopic::ParkOperations, ui::screens::management::kAwardsTab, management_facts(scene), *assets.strings, assets.palette, info_units(assets, options));
            // An invention's opens its build list with it marked, from the menu item that opens that list.
            else if (const auto tools = desktop.root().find_as<ui::screens::park_view::ToolRow>(kToolsName); message != scene.park.messages.list.end() && message->build_item && *message->build_item < items.size() && tools)
            {
                for (auto t = std::to_underlying(ui::screens::park_view::ToolItem::DeleteOne); t <= std::to_underlying(ui::screens::park_view::ToolItem::GuestPayments); ++t)
                {
                    const auto item = static_cast<ui::screens::park_view::ToolItem>(t);
                    if (ui::screens::build::build_list(item) == items[*message->build_item].list && open_build_list(scene.build, desktop.root(), item, tools->item(item), *tools, *assets.strings, assets.palette, ui::currency(*assets.strings, options.choice(config::game::GameOption::Currency)), message->build_item))
                        break;
                }
            }
            // One that points out a spot takes the view there.
            else if (message != scene.park.messages.list.end() && message->place)
            {
                scene.camera.target = *message->place;
                scene.camera.distance = std::min(scene.camera.distance, kFocusClosest * kFocusZoomOut);
                scene.camera = rct3::park::on_ground(scene.camera, scene.grid);
            }
            // An attraction's takes the view to it and opens the info panel on it.
            else if (const auto ref = message != scene.park.messages.list.end() && message->subject ? attraction_with(scene, *message->subject) : std::nullopt; ref && info)
            {
                // At the tab the message names; one the attraction lacks opens its view.
                open_info(scene, *info, *ref, assets, options, ui::screens::info::message_tab(message->panel.value_or(-1)));
                // The middle of the whole attraction, the same on every click, as in the game.
                const glm::vec3 at = scene.view_camera.target;
                // Close enough to make it out, never further out than the player was.
                scene.camera.target = { at.x, scene.camera.target.y, at.z };
                scene.camera.distance = std::min(scene.camera.distance, std::max(scene.view_camera.distance * kFocusZoomOut, kFocusClosest));
                scene.camera = rct3::park::on_ground(scene.camera, scene.grid);
                // It shows in the middle of what the drawer leaves of the screen, not behind the drawer: the view
                // slides on along the ground until it does, found by the secant method from no slide.
                const ui::Rect screen = desktop.root().rect();
                const f32 want = (messages->rect().y1 + screen.y1) / 2;
                const auto off = [&](f32 slide) {
                    const glm::vec4 clip = rct3::park::view_projection(rct3::park::panned(scene.camera, 0, slide), screen.width() / screen.height()) * glm::vec4(at, 1.0f);
                    return clip.w > 0 ? (1 - clip.y / clip.w) / 2 * screen.height() - want : 0.0f;
                };
                f32 before = 0;
                f32 slide = 1;
                for (i32 i = 0; i < 4 && screen.height() > 0; ++i)
                {
                    const f32 a = off(before);
                    const f32 b = off(slide);
                    if (std::abs(b - a) < 1e-3f)
                        break;
                    before = std::exchange(slide, slide - b * (slide - before) / (b - a));
                }
                scene.camera = rct3::park::on_ground(rct3::park::panned(scene.camera, 0, slide), scene.grid);
            }
        }
        if (auto tools = desktop.root().find_as<ui::screens::park_view::ToolRow>(kToolsName))
        {
            // A menu opening puts the tool out away, and an item list goes with the menu it came from. The view
            // menu's switches are for use while building, so it leaves the tool out.
            if (const auto menu = tools->open_menu(); menu != scene.menu_shown)
            {
                close_build_list(desktop.root());
                if (menu && *menu != ui::screens::park_view::ParkTool::View)
                {
                    put_tools_away(scene);
                    hide_info(scene);
                }
                scene.menu_shown = menu;
            }
            const std::optional<ui::screens::park_view::ParkTool> pressed = tools->take_pressed();
            if (pressed == ui::screens::park_view::ParkTool::Leave)
                ask_leave(scene, *assets.strings, assets.palette);
            else if (pressed == ui::screens::park_view::ParkTool::Map)
            {
                put_tools_away(scene);
                hide_info(scene);
                toggle_park_map(scene.map, desktop, *assets.strings, assets.palette);
            }
            else if (pressed == ui::screens::park_view::ParkTool::Paths)
            {
                tools->close_menu();
                track::close_track_building(scene); // One tool panel at the bottom left at a time
                stop_ride_placing(scene);
                stop_land_tools(scene);
                stop_deleting(scene);
                stop_structure_tools(scene);
                stop_pooling(scene);
                toggle_footpath_panel(device, scene, assets, options);
            }
            if (const auto item = tools->take_item())
            {
                if (*item == ui::screens::park_view::ToolItem::ShapeGround || *item == ui::screens::park_view::ToolItem::PaintGround || *item == ui::screens::park_view::ToolItem::Water || *item == ui::screens::park_view::ToolItem::Waterfalls)
                {
                    track::close_track_building(scene);
                    stop_ride_placing(scene);
                    close_footpath_panel(scene);
                    stop_deleting(scene);
                    stop_structure_tools(scene);
                    stop_pooling(scene);
                    using enum LandTools::Tool;
                    toggle_land_tool(scene, *item == ui::screens::park_view::ToolItem::ShapeGround ? Shape : (*item == ui::screens::park_view::ToolItem::PaintGround ? Paint : (*item == ui::screens::park_view::ToolItem::Water ? Water : Waterfall)), assets);
                }
                else if (*item == ui::screens::park_view::ToolItem::DeleteOne || *item == ui::screens::park_view::ToolItem::DeleteArea)
                {
                    track::close_track_building(scene);
                    stop_ride_placing(scene);
                    close_footpath_panel(scene);
                    stop_land_tools(scene);
                    stop_structure_tools(scene);
                    stop_pooling(scene);
                    const auto tool = *item == ui::screens::park_view::ToolItem::DeleteOne ? DeleteTools::Tool::One : DeleteTools::Tool::Area;
                    const bool out = scene.deleting.tool == tool;
                    stop_deleting(scene);
                    if (!out)
                        scene.deleting.tool = tool;
                    if (!out && tool == DeleteTools::Tool::Area)
                        desktop.root().add<ui::screens::build::DeleteAreaPanel>(std::string(kDeleteAreaName), skins::delete_area_panel_style(), *assets.strings);
                }
                else if (*item == ui::screens::park_view::ToolItem::StructureGrab || *item == ui::screens::park_view::ToolItem::StructureList)
                {
                    track::close_track_building(scene);
                    stop_ride_placing(scene);
                    close_footpath_panel(scene);
                    stop_land_tools(scene);
                    stop_deleting(scene);
                    stop_pooling(scene);
                    toggle_structure_tool(scene, *item == ui::screens::park_view::ToolItem::StructureGrab ? StructureTools::Tool::Grab : StructureTools::Tool::Place, assets);
                }
                else if (*item == ui::screens::park_view::ToolItem::Pools)
                {
                    // The pools button opens the pool panel, as in the game, not a list.
                    track::close_track_building(scene);
                    stop_ride_placing(scene);
                    close_footpath_panel(scene);
                    stop_land_tools(scene);
                    stop_deleting(scene);
                    stop_structure_tools(scene);
                    stop_enclosing(scene);
                    close_build_list(desktop.root());
                    toggle_pool_panel(device, scene, assets, ui::currency(*assets.strings, options.choice(config::game::GameOption::Currency)));
                }
                else if (*item == ui::screens::park_view::ToolItem::People)
                    scene.show_people = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::Scenery)
                {
                    scene.show_scenery = tools->switched_on(*item);
                    ++scene.still_changes;
                }
                else if (*item == ui::screens::park_view::ToolItem::SeeThroughGround)
                    scene.see_through_ground = !tools->switched_on(*item); // Switched on, the ground shows whole
                else if (*item == ui::screens::park_view::ToolItem::Grid)
                    scene.show_grid = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::Contours)
                    scene.show_contours = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::AnimalTiles)
                    scene.show_animal_tiles = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::PathHeights)
                    scene.show_path_heights = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::RideHeights)
                    scene.show_ride_heights = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::Money)
                    scene.show_money = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::GuestPayments)
                    scene.show_guest_payments = tools->switched_on(*item);
                else if (*item == ui::screens::park_view::ToolItem::Supports)
                {
                    scene.show_supports = tools->switched_on(*item);
                    scene.levels = { };
                    scene.since_rebuild = kObjectRebuildInterval;
                }
                else if (*item == ui::screens::park_view::ToolItem::Options || *item == ui::screens::park_view::ToolItem::About || *item == ui::screens::park_view::ToolItem::Save || *item == ui::screens::park_view::ToolItem::Load)
                {
                    put_tools_away(scene);
                    hide_info(scene);
                    scene.window_requests.push_back(*item);
                }
                else if (const auto topic = ui::screens::management::management_topic(*item))
                    toggle_management_window(desktop, *topic, management_facts(scene), *assets.strings, assets.palette, info_units(assets, options));
                else
                    open_build_list(scene.build, desktop.root(), *item, tools->item(*item), *tools, *assets.strings, assets.palette, ui::currency(*assets.strings, options.choice(config::game::GameOption::Currency)));
            }
            // A ride's window names it after its kind, looked up by the kind's symbol; some kinds' files give their
            // name under another key, so once the items are read each such kind's name is kept under its symbol too.
            if (!scene.build.kinds_named && scene.build.items.valid() && scene.build.items.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
            {
                scene.build.kinds_named = true;
                for (const rct3::park::BuildItem& item : scene.build.items.get())
                {
                    const std::string own = std::format("{}Name", item.symbol);
                    if (const auto name = assets.strings->get(item.name_text); !name.empty() && assets.strings->get_ignoring_case(own).empty())
                        assets.strings->add(own, std::u16string(name));
                }
                // A ride's window opened before then named it from the kind's name it could not yet find.
                if (info && info->visible)
                    show_info_page(scene, *info, assets, options);
            }
            // The saved designs are read once the folders are known: the player's own, in our folder and in the
            // game's, then the install's.
            // shortcut: read once a park; a design saved meanwhile shows in the next park.
            if (!scene.build.designs.valid() && assets.install && scene.saves.data)
            {
                std::vector<std::filesystem::path> folders { scene.saves.data->folder(config::UserFolder::Coasters) };
                if (const auto name = config::game::game_saves_folder(config::UserFolder::Coasters); scene.saves.game_saves && name)
                    folders.push_back(*scene.saves.game_saves / *name);
                folders.push_back(assets.install->find("Coaster Designs").value_or(std::filesystem::path { }));
                start_design_scan(scene.build, std::move(folders));
            }
            if (const auto picked = update_build_menus(scene.build, desktop.root(), scene.park.cash))
            {
                bool building = false;
                if (start_pooling(scene, *picked))
                {
                    stop_enclosing(scene);
                    stop_ride_placing(scene);
                    track::close_track_building(scene);
                    close_footpath_panel(scene);
                    stop_land_tools(scene);
                    stop_deleting(scene);
                    stop_structure_tools(scene);
                }
                else if (start_enclosing(scene, *picked))
                {
                    stop_pooling(scene);
                    stop_ride_placing(scene);
                    track::close_track_building(scene);
                    close_footpath_panel(scene);
                    stop_land_tools(scene);
                    stop_deleting(scene);
                    stop_structure_tools(scene);
                }
                else if (start_ride_placing(scene, *picked))
                {
                    stop_enclosing(scene);
                    stop_pooling(scene);
                    track::close_track_building(scene);
                    close_footpath_panel(scene);
                    stop_land_tools(scene);
                    stop_deleting(scene);
                    stop_structure_tools(scene);
                    building = picked->kind != rct3::park::BuildKind::Scenery;
                }
                else if (track::new_tracked_ride(scene, *picked, assets))
                {
                    stop_enclosing(scene);
                    stop_pooling(scene);
                    stop_ride_placing(scene);
                    close_footpath_panel(scene);
                    stop_land_tools(scene);
                    stop_deleting(scene);
                    stop_structure_tools(scene);
                    building = true;
                }
                // Building a ride puts the build menus away, as in the game; scenery keeps its list out for the
                // next piece.
                if (building)
                {
                    close_build_list(desktop.root());
                    if (auto tools = desktop.root().find_as<ui::screens::park_view::ToolRow>(kToolsName); tools && tools->open_menu() && (*tools->open_menu() == ui::screens::park_view::ParkTool::Rides || *tools->open_menu() == ui::screens::park_view::ParkTool::Shops || *tools->open_menu() == ui::screens::park_view::ParkTool::Scenery || *tools->open_menu() == ui::screens::park_view::ParkTool::Paths))
                        tools->close_menu();
                }
            }
        }
        // The window of a ride, a stall, a person or a piece of scenery shares its place with the tools' panels: the
        // one that opens puts the other away. The doors of a ride just placed go on being placed beside its window.
        if (info)
        {
            if (info->visible && tool_panel_out(scene))
            {
                if (scene.info_shown)
                    hide_info(scene);
                else
                    put_tools_away(scene, true);
            }
            scene.info_shown = info->visible;
        }
        // The enclosures' gates swing apart from the fixed fence, by their motions ...Close and ...Open, each held at
        // its end. Those over a step in the ground stand still in their taller look.
        // shortcut: a swinging gate stands upright where the ground leans; lean it as the fixed pieces do if gates
        // on slopes show it.
        if (std::exchange(scene.fences_stale, false))
            enclosures_changed(scene, assets);
        // Which enclosure tiles animals may walk on, from what stands in the enclosures: their own houses and toys
        // are walked into, and a safari ride's track is walked over where it lies low.
        if (std::exchange(scene.walk_stale, false) && !scene.enclosures.tiles.empty())
        {
            std::unordered_set<u64> safari_pieces;
            for (usize i = 0; i < scene.rides.rides.size() && i < scene.track_rules.size(); ++i)
                if (scene.track_rules[i].crosses_enclosures && !scene.rides.rides[i].base.demolished && scene.rides.rides[i].track)
                    for (const save::model::TrackPiece& p : scene.rides.rides[i].track->pieces)
                        safari_pieces.insert(p.scenery);
            // shortcut: only what stands on an enclosure's tile counts; take in items over several tiles reaching in
            // from outside if animals are seen walking through them.
            std::vector<save::model::PlacedObject> standing;
            std::vector<save::model::PlacedObject> safari;
            for (const save::model::PlacedObject& o : scene.objects)
                if (!o.hidden && scene.enclosures.at(o.col, o.row) && !o.overlay.starts_with("Enclosures/"))
                    (safari_pieces.contains(o.id) ? safari : standing).push_back(o);
            rct3::park::animal_walkable(scene.animal_walkable, scene.enclosures, scene.grid, rct3::park::path::solid_tiles(standing, scene.models, scene.grid), rct3::park::path::solid_tiles(safari, scene.models, scene.grid), scene.footpaths.paths, scene.footpaths.water.bodies);
            scene.animal_tiles.stale = true;
        }
        if (std::exchange(scene.gates_stale, false))
        {
            std::erase_if(scene.boned_rides, [&](const ParkScene::BonedRide& b) { return b.ride == entt::null && b.gate && scene.objects[b.object.value].hidden; });
            for (usize k = 0; k < scene.objects.size(); ++k)
            {
                const save::model::PlacedObject& o = scene.objects[k];
                const auto model = scene.models.find(rct3::park::object::model_ref(o));
                if (o.hidden || !o.symbol.ends_with("Gate") || model == scene.models.end() || !model->second.rig || scene.stepped_panels.contains(o.id) || !std::ranges::contains(scene.enclosure_panels, o.id) || std::ranges::contains(scene.boned_rides, save::model::PlacedObjectIndex { k }, &ParkScene::BonedRide::object))
                    continue;
                const auto& names = model->second.animation_names;
                const auto opening = std::ranges::find_if(names, [](const std::string& n) { return n.ends_with("Open"); });
                const auto shutting = std::ranges::find_if(names, [](const std::string& n) { return n.ends_with("Close"); });
                if (opening == names.end() || shutting == names.end())
                    continue;
                const auto open = static_cast<usize>(opening - names.begin());
                const auto shut = static_cast<usize>(shutting - names.begin());
                ParkScene::BonedRide& boned = scene.boned_rides.emplace_back();
                boned.object = save::model::PlacedObjectIndex { k };
                boned.placed = rct3::park::object::placed_transform(o, &model->second, scene.grid, scene.fitted);
                auto [meshes, bones] = rct3::park::boned_meshes(o, model->second, scene.grid);
                boned.mesh = std::move(meshes);
                boned.bones = std::move(bones);
                boned.first_seat = scene.seat_carriers.size();
                boned.reach = scene.grid.tile_size_x;
                boned.gate = { shut, open, open, shut };
                add_textures(device, scene, boned.mesh.mesh.batches);
            }
            scene.levels = { };
            scene.since_rebuild = kObjectRebuildInterval;
        }
        update_view_lines(device, scene);
        if (auto heights = desktop.root().find_as<ui::widgets::WorldLabels>(kHeightsName))
        {
            const ui::Rect view = desktop.root().rect();
            heights->labels = height_labels(scene, { view.width(), view.height() }, info_units(assets, options).distance);
            // While the park bar's highlights are on, the people the player picked have their name and what
            // they are doing floating over them.
            if (const auto bar = desktop.root().find_as<ui::screens::park_view::ParkBar>(kBarName); bar && bar->highlights() && view.width() > 0 && view.height() > 0)
            {
                constexpr units::Distance kHighlightLift { 2.4f }; ///< Chosen by eye: over their feet, clear of their head
                const glm::mat4 camera = rct3::park::view_projection(scene.camera, view.width() / view.height());
                for (const ShownPerson& p : scene.shown_people)
                {
                    const ui::screens::info::PersonFacts f { .guest = p.staff ? nullptr : &scene.people.guests[p.saved], .staff = p.staff ? &scene.people.staff[p.saved] : nullptr, .people = &scene.people, .rides = &scene.rides };
                    if (!f.person()->highlight)
                        continue;
                    const glm::vec4 clip = camera * (p.pose.world * glm::vec4(0, kHighlightLift.value, 0, 1));
                    const glm::vec2 ndc = glm::vec2(clip) / clip.w;
                    if (clip.w > 0 && std::abs(ndc.x) <= 1 && std::abs(ndc.y) <= 1)
                        heights->labels.push_back({ { (ndc.x + 1) / 2 * view.width(), (1 - ndc.y) / 2 * view.height() }, ui::screens::info::person_name(f, *assets.strings) + u"\n" + ui::screens::info::person_doing(f, *assets.strings) });
                }
            }
        }
        if (auto money = desktop.root().find_as<ui::widgets::MoneyFloaters>(kMoneyName))
        {
            const ui::Rect view = desktop.root().rect();
            money->floats = money_floats(scene, { view.width(), view.height() }, ui::currency(*assets.strings, options.choice(config::game::GameOption::Currency)), elapsed);
        }
        if (const auto picked = update_park_map(device, scene.map, desktop, scene.grid, scene.camera, aspect(device), [&] { return map_people(scene); }, elapsed))
        {
            scene.camera.target = { picked->x, scene.camera.target.y, picked->y };
            scene.camera = rct3::park::on_ground(scene.camera, scene.grid);
        }
        // What the staff window shows of each worker that the save does not hold: their clothes and patrol.
        scene.staff_looks.assign(scene.people.staff.size(), { });
        for (const ShownPerson& p : scene.shown_people)
        {
            if (!p.staff || p.saved >= scene.staff_looks.size())
                continue;
            ui::screens::management::StaffLook& look = scene.staff_looks[p.saved];
            look.colours = { p.pose.look.colours.at(ui::screens::info::kUpperPalette), p.pose.look.colours.at(ui::screens::info::kUpperPalette + 1) };
            if (const auto* patrol = scene.sim.registry.valid(p.guest) ? scene.sim.registry.try_get<simulation::staff::Patrol>(p.guest) : nullptr)
                look.patrol_tiles = patrol->tiles.size();
            look.painting_patrol = p.guest != entt::null && p.guest == shown_staff(scene) && scene.painting_patrol;
        }
        const ui::screens::management::ManagementFacts facts = management_facts(scene);
        const ManagementAsks asks = update_management_windows(desktop, facts, *assets.strings, info_units(assets, options));
        if (asks.activated_row && info)
            open_row(scene, *info, *asks.activated_row, assets, options);
        if (asks.export_ledger && scene.saves.data)
        {
            // A new file each time, beside those written before.
            auto folder = scene.saves.data->make_folder(config::UserFolder::Exports);
            std::filesystem::path path;
            for (i32 n = 1; folder && (path.empty() || std::filesystem::exists(path)); ++n)
                path = *folder / std::format("ledger_{}.csv", n);
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            out << ui::screens::management::ledger_csv(facts, *assets.strings);
            if (folder && out)
                simulation::park::post(scene.park.messages, { .text_key = "Rct3pp_Finance_Exported", .subject_name = path.string() });
            else
                logging::logger("ui").warning("ledger: writing {} failed", folder ? path.string() : folder.error());
        }
        // A worker hired is handed to the pointer once the park takes them on (show_changed_people).
        if (asks.staff.hire)
            simulation::actions::ask(scene.actions, scene.sim, simulation::actions::HireStaff { .kind = *asks.staff.hire });
        // The staff window names workers by their place in the park's staff; the scene by the person shown.
        const auto shown_worker = [&](usize staff) -> std::optional<usize> {
            const auto p = std::ranges::find_if(scene.shown_people, [&](const ShownPerson& p) { return p.staff && p.saved == staff; });
            return p != scene.shown_people.end() ? std::optional(static_cast<usize>(p - scene.shown_people.begin())) : std::nullopt;
        };
        // A worker's patrol button in the list opens their details, where painting their area is done.
        if (asks.staff.change && asks.staff.change->what.id == ui::screens::info::person_control(ui::screens::info::PersonControl::PatrolPaint))
            scene.person_tab = ui::screens::info::PersonTab::General;
        if (const auto who = asks.staff.open ? shown_worker(*asks.staff.open) : std::nullopt; who && info)
            open_person(scene, *info, *who, assets, options);
        if (const auto who = asks.staff.centre ? shown_worker(*asks.staff.centre) : std::nullopt)
        {
            const glm::vec3 at = scene.shown_people[*who].pose.world[3];
            scene.camera.target = { at.x, scene.camera.target.y, at.z };
            scene.camera = rct3::park::on_ground(scene.camera, scene.grid);
        }
        if (const auto paint = asks.staff.paint; paint && shown_worker(paint->staff))
            paint_person(scene, *shown_worker(paint->staff), paint->pot, paint->colour);
        if (const auto change = asks.staff.change; change && shown_worker(change->staff))
        {
            const usize who = *shown_worker(change->staff);
            if (change->what.id == ui::screens::info::person_control(ui::screens::info::PersonControl::Sack))
                simulation::actions::ask(scene.actions, scene.sim, simulation::actions::FireStaff { .worker = scene.people.staff.at(change->staff).person.id });
            else
            {
                // The info panel's changes go to the worker it shows; this one is shown for the change alone,
                // unless the patrol button opened their panel for painting.
                const auto kept = std::exchange(scene.shown_person, who);
                const bool changed = change_person(scene, who, change->what);
                if (change->what.id != ui::screens::info::person_control(ui::screens::info::PersonControl::PatrolPaint))
                    scene.shown_person = kept;
                if (changed && info && scene.shown_person == who)
                    show_info_page(scene, *info, assets, options);
            }
        }
        // Each listed ride that may take the state takes it; the others stay as they are.
        for (const ui::screens::management::ManagementRow& r : asks.listed)
        {
            if (r.kind == ui::screens::management::ManagementRow::Kind::Ride && r.index < scene.rides.rides.size())
                simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SetAttractionState { .attraction = scene.rides.rides[r.index].base.id, .state = *asks.state_all, .tell = false });
            else if (r.kind == ui::screens::management::ManagementRow::Kind::Stall && r.index < scene.rides.stalls.size())
                simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SetAttractionState { .attraction = scene.rides.stalls[r.index].base.id, .state = *asks.state_all, .tell = false });
        }
        if (asks.park_open)
            simulation::actions::ask(scene.actions, scene.sim, simulation::actions::OpenPark { .open = *asks.park_open });
        // Each press goes to the next entrance, round to the first.
        if (asks.centre_entrance)
        {
            std::vector<usize> entrances;
            for (usize i = 0; i < scene.objects.size(); ++i)
                if (park_entrance(scene, scene.objects[i]))
                    entrances.push_back(i);
            if (!entrances.empty())
            {
                const save::model::PlacedObject& o = scene.objects[entrances[scene.entrance_centred++ % entrances.size()]];
                const glm::vec2 middle = rct3::park::object::footprint_middle(o, scene.models.at(rct3::park::object::model_key(o)).squares);
                scene.camera.target = { scene.grid.origin_x + middle.x * scene.grid.tile_size_x, scene.camera.target.y, scene.grid.origin_z + middle.y * scene.grid.tile_size_z };
                scene.camera = rct3::park::on_ground(scene.camera, scene.grid);
            }
        }
        if (asks.buy_land || asks.buy_rights)
            buy_land_tool(scene, asks.buy_rights ? rct3::park::LandBuy::Rights : rct3::park::LandBuy::Land, assets);
        if (asks.borrow)
            simulation::actions::ask(scene.actions, scene.sim, simulation::actions::LoanStep { .move = *asks.borrow ? simulation::park::LoanMove::Borrow : simulation::park::LoanMove::Repay });
        if (asks.loan)
            simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SetLoan { .to = *asks.loan });
        if (asks.research_budget)
            simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SetResearchBudget { .per_month = *asks.research_budget });
        if (asks.campaign_kind)
            scene.campaign.kind = *asks.campaign_kind;
        if (asks.start_campaign)
            simulation::actions::ask(scene.actions, scene.sim, simulation::actions::StartCampaign { .order = *asks.start_campaign });
        if (asks.research_focus)
            simulation::actions::ask(scene.actions, scene.sim, simulation::actions::FocusResearch { .item = *asks.research_focus });
        if (const auto& p = asks.research_priority)
            simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SetResearchPriority { .area = p->first, .weight = p->second });
        // Every broken path item back new at once, at the full price of each: the dear way, a handyman's the free one.
        if (asks.replace_broken && facts.broken_items > 0)
            simulation::actions::ask(scene.actions, scene.sim, simulation::actions::ReplaceBrokenItems { });
        profiling::section("Footpaths", [&] { update_footpaths(device, scene, assets, options); });
        profiling::section("Supports", [&] { refresh_supports(scene, assets); });
        follow_footpaths(scene, elapsed);
        if (auto guide = desktop.root().find_as<ui::screens::tutorial::TutorialGuide>(kGuideName); guide && guide->take_quit())
            ask_leave(scene, *assets.strings, assets.palette);
        if (auto question = desktop.root().find_as<ui::widgets::QuestionBox>(kQuestionName))
        {
            if (const auto answer = question->take_answer())
                scene.leave = scene.leave || *answer == 0;
        }
        if (auto question = desktop.root().find_as<ui::widgets::QuestionBox>(kSellPoolName))
        {
            if (const auto answer = question->take_answer(); answer && *answer == 0)
                if (const auto room = std::exchange(scene.pool_complex_asked, std::nullopt); room && *room < scene.pools.rooms.size())
                {
                    simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SellPoolComplex { .room = { scene.pools.rooms[*room].col, scene.pools.rooms[*room].row } });
                    if (auto info = desktop.root().find_as<ui::screens::info::InfoPanel>(kInfoName); info && scene.shown_prop)
                    {
                        scene.shown_prop.reset();
                        info->hide();
                    }
                }
        }
        if (auto question = desktop.root().find_as<ui::widgets::QuestionBox>(kSellAnimalName))
        {
            if (const auto answer = question->take_answer(); answer && *answer == 0)
                if (const auto animal = std::exchange(scene.animal_sale_asked, std::nullopt))
                    simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SellAnimal { .animal = *animal });
        }
        if (auto question = desktop.root().find_as<ui::widgets::QuestionBox>(kLakeName))
        {
            if (const auto answer = question->take_answer(); answer && *answer == 0)
                if (const auto tile = std::exchange(scene.land.lake_asked, std::nullopt))
                    remove_lake(scene, *tile);
        }
        if (auto question = desktop.root().find_as<ui::widgets::QuestionBox>(kFloodName))
        {
            if (const auto answer = question->take_answer(); answer && *answer == 0)
                remove_falls(scene, std::exchange(scene.land.falls_asked, { }));
        }
        if (auto question = desktop.root().find_as<ui::widgets::QuestionBox>(kReleaseName))
        {
            if (const auto answer = question->take_answer(); answer && *answer == 0)
                if (const auto animal = std::exchange(scene.release_asked, std::nullopt))
                    simulation::actions::ask(scene.actions, scene.sim, simulation::actions::ReleaseAnimal { .animal = *animal });
        }
        if (auto question = desktop.root().find_as<ui::widgets::QuestionBox>(kDemolishName))
        {
            if (const auto answer = question->take_answer(); answer && *answer == 0)
                for (const rct3::park::AttractionRef ref : std::exchange(scene.demolish_asked, { }))
                    demolish(scene, assets, ref);
        }
        // Prizes won are told in a box each, as the player closes the one before.
        if (auto box = desktop.root().find_as<ui::widgets::QuestionBox>(kPrizeName))
            (void)box->take_answer();
        else if (!scene.left_out.empty())
        {
            std::u16string groups;
            for (const std::string_view key : std::exchange(scene.left_out, { }))
                groups += u"\n- " + std::u16string(assets.strings->get(key));
            const std::array<ui::FormatArg, 1> args { { { u"groups", groups } } };
            const ui::widgets::QuestionBoxStyle style = skins::question_box_style(assets.palette);
            desktop.root().add<ui::widgets::QuestionBox>(std::string(kPrizeName), style, ui::format_string(assets.strings->get("Rct3pp_LeftOut"), args), std::vector<ui::widgets::QuestionAnswer> { { std::u16string(assets.strings->get(kOk)), style.confirm_icon } });
        }
        else if (!scene.prizes.empty())
        {
            const ui::widgets::QuestionBoxStyle style = skins::question_box_style(assets.palette);
            desktop.root().add<ui::widgets::QuestionBox>(std::string(kPrizeName), style, std::u16string(assets.strings->get(scene.prizes.front())), std::vector<ui::widgets::QuestionAnswer> { { std::u16string(assets.strings->get(kOk)), style.confirm_icon } });
            scene.prizes.erase(scene.prizes.begin());
        }
        else if (!scene.challenge_notes.empty())
        {
            const ui::widgets::QuestionBoxStyle style = skins::question_box_style(assets.palette);
            desktop.root().add<ui::widgets::QuestionBox>(std::string(kPrizeName), style, std::move(scene.challenge_notes.front()), std::vector<ui::widgets::QuestionAnswer> { { std::u16string(assets.strings->get(kOk)), style.confirm_icon } });
            scene.challenge_notes.erase(scene.challenge_notes.begin());
        }
        // A challenge offered asks in a box of its own: take it on, put it off (only once) or turn it down. Closing
        // the box gives the last answer.
        save::model::ObjectiveSet& goals = scene.park_model.objectives;
        const std::optional<usize> offered = simulation::challenge_offered(goals);
        std::vector<simulation::ChallengeAnswer> answers { simulation::ChallengeAnswer::Accept };
        if (offered && simulation::may_postpone(goals.challenges[*offered]))
            answers.push_back(simulation::ChallengeAnswer::Postpone);
        answers.push_back(simulation::ChallengeAnswer::Decline);
        if (auto box = desktop.root().find_as<ui::widgets::QuestionBox>(kChallengeName))
        {
            if (const auto answer = box->take_answer(); answer && offered && *answer < answers.size())
            {
                simulation::answer_challenge(goals, *offered, answers[*answer]);
                // Taken on, some challenges give a hint.
                if (const std::u16string_view hint = assets.strings->get_ignoring_case(goals.challenges[*offered].acceptance_key); answers[*answer] == simulation::ChallengeAnswer::Accept && !hint.empty())
                    scene.challenge_notes.emplace_back(hint);
            }
        }
        else if (offered && !desktop.root().find_as<ui::widgets::QuestionBox>(kPrizeName))
        {
            const ui::widgets::QuestionBoxStyle style = skins::question_box_style(assets.palette);
            std::u16string asked = std::u16string(assets.strings->get("ChallengeWindow_NewChallenge")) + u"\n\n" + ui::screens::management::challenge_text(goals, *offered, *assets.strings, info_units(assets, options)) + u"\n\n" + std::u16string(assets.strings->get("ChallengeWindow_DoYouAccept"));
            if (!simulation::may_postpone(goals.challenges[*offered]))
                asked += u"\n" + std::u16string(assets.strings->get("ChallengeWindow_PostponeOnce"));
            std::vector<ui::widgets::QuestionAnswer> named;
            for (const simulation::ChallengeAnswer a : answers)
                named.push_back(a == simulation::ChallengeAnswer::Accept ? ui::widgets::QuestionAnswer { std::u16string(assets.strings->get(kYes)), style.confirm_icon } : a == simulation::ChallengeAnswer::Postpone ? ui::widgets::QuestionAnswer { std::u16string(assets.strings->get("ChallengeWindow_Postpone")), { } } : ui::widgets::QuestionAnswer { std::u16string(assets.strings->get(kNo)), style.cancel_icon });
            desktop.root().add<ui::widgets::QuestionBox>(std::string(kChallengeName), style, std::move(asked), named);
        }
    }

    bool take_park_leave(ParkScene& scene)
    {
        return std::exchange(scene.leave, false);
    }

    bool take_park_alert(ParkScene& scene)
    {
        return std::exchange(scene.message_alert, false);
    }

    rct3::park::object::LevelScales level_scales(const config::game::GameOptions& options)
    {
        static_assert(config::game::kDetailPairs.size() == rct3::park::kDetailKinds); // In the same order
        rct3::park::object::LevelScales scales;
        for (usize i = 0; i < scales.size(); ++i)
            scales[i] = { .detail = options.get(config::game::kDetailPairs[i].detail), .distance = options.get(config::game::kDetailPairs[i].distance) };
        return scales;
    }

    render::Color park_background(const ParkScene& scene)
    {
        return scene.horizon;
    }

    ui::CursorKind park_scene_cursor(const ParkScene& scene)
    {
        ui::ParkPointer pointer;
        pointer.interface = scene.desktop->cursor();
        pointer.turning = scene.turning;
        pointer.panning = scene.dragging;
        pointer.zooming = scene.zooming;
        pointer.over_pickable = scene.hover_pickable;
        // While the path panel shows its controls, a click on the ground starts a path there.
        if (auto paths = scene.desktop->root().find_as<const ui::screens::build::FootpathPanel>(kFootpathPanelName); paths && paths->showing() && paths->page() == ui::screens::build::FootpathPage::Controls)
            pointer.tool = ui::PointerTool::Path;
        return ui::park_cursor(pointer);
    }

    std::vector<std::byte> save_park(const ParkScene& scene)
    {
        parkfile::SavedPark saved;
        saved.base = scene.base;
        saved.rides = scene.rides;
        // What was pulled down only keeps its place while the park is shown.
        std::erase_if(saved.rides.rides, [](const save::model::Ride& r) { return r.base.demolished; });
        std::erase_if(saved.rides.stalls, [](const save::model::Stall& s) { return s.base.demolished; });
        // What each attraction has taken goes into its totals, which the simulation counts afresh from when loaded.
        for (const auto [e, a] : scene.sim.registry.view<simulation::Attraction>().each())
        {
            const auto fold = [&](save::model::AttractionCommon& c) {
                if (a.saved != 0 && c.id == a.saved)
                {
                    c.total_profit += a.income;
                    c.total_guests += a.customers;
                }
            };
            std::ranges::for_each(saved.rides.rides, [&](save::model::Ride& r) { fold(r.base); });
            std::ranges::for_each(saved.rides.stalls, [&](save::model::Stall& s) { fold(s.base); });
        }
        saved.objects = parkfile::kept_objects(scene.objects, scene.own_objects, scene.placed, scene.footpaths.paths, saved.rides);
        if (auto summary = save::read_summary(scene.base))
            saved.summary = std::move(*summary);
        // shortcut: the picture stays the original park's and the day is the week's first; draw the park and
        // count days when the calendar does.
        saved.summary.year = static_cast<i32>(scene.park.date.year) + 1;
        saved.summary.month = scene.park.date.month;
        saved.summary.day = scene.park.date.week * 7 + 1;
        saved.summary.minutes = static_cast<i32>(scene.day_clock.time * 24 * 60);
        saved.summary.guests = scene.park.guests;
        saved.grid = scene.grid;
        saved.paths = scene.footpaths.paths;
        saved.bins = scene.bins;
        saved.signs = scene.signs;
        const simulation::park::ParkState& park = scene.park;
        saved.progress = { .cash = park.cash,
                           .loan = park.loan,
                           .rating = park.rating,
                           .rating_parts = park.rating_parts,
                           .time = park.time,
                           .zero_time = park.zero_time,
                           .date = park.date,
                           .weather = park.weather,
                           .forecast = park.forecast,
                           .temperature = park.temperature,
                           .day_time = scene.day_clock.time,
                           .climate = park.climate,
                           .weather_hold = park.weather_hold,
                           .wind = park.wind,
                           .wind_change = park.wind_change,
                           .ledger = scene.park_model.finance.ledger,
                           .max_loan = scene.park_model.finance.max_loan,
                           .interest_rate_percent = scene.park_model.finance.interest_rate_percent,
                           .ledger_month = scene.ledger_month };
        {
            parkfile::SavedProgress& p = saved.progress;
            const save::model::Finance& m = scene.park_model.finance;
            p.cash_less_loan = m.cash_less_loan;
            p.company_value = m.company_value;
            p.expenditure = m.expenditure;
            p.income = m.income;
            p.park_value = m.park_value;
            p.share_price = m.share_price;
            p.weekly_profit = m.weekly_profit;
            const save::model::Park& g = scene.park_model.park;
            p.park_rating = g.park_rating;
            p.guests_in_park = g.guests_in_park;
            p.adults_in_park = g.adults_in_park;
            p.teenagers_in_park = g.teenagers_in_park;
            p.children_in_park = g.children_in_park;
            p.guest_intake = g.guest_intake;
            p.publicity_level = g.publicity_level;
            const auto [intake, income] = week_totals(scene);
            p.week_intake = intake - scene.week_began.intake;
            p.week_income = income - scene.week_began.income;
            p.week_cash = scene.week_began.cash;
        }
        saved.camera = scene.camera;
        std::unordered_map<entt::entity, i32> looks;
        for (const ShownPerson& p : scene.shown_people)
        {
            if (p.guest != entt::null)
                looks.emplace(p.guest, static_cast<i32>(p.saved));
        }
        saved.people = parkfile::keep_people(scene.sim, scene.people, looks);
        saved.simulation = parkfile::keep_simulation(scene.sim, { scene.sim_time });
        saved.simulation->wages_seen = scene.wages_seen;
        saved.simulation->supplies_seen = scene.supplies_seen;
        saved.simulation->receipts_seen = scene.receipts_seen;
        saved.simulation->vandalism_seen = scene.vandalism_seen;
        saved.simulation->vandalism_warnings_seen = scene.vandalism_warnings_seen;
        saved.simulation->awards_month = scene.awards_month;
        saved.simulation->goals_day = scene.goals_day;
        saved.simulation->research_time = scene.research_time;
        saved.simulation->themes_judged = scene.themes_judged;
        saved.simulation->wind_wait = scene.park.wind_wait;
        saved.simulation->sites_due = scene.sites_due;
        saved.world = parkfile::write_park_file(scene.sim);
        saved.queues = parkfile::keep_queues(scene.sim);
        saved.runs = parkfile::keep_runs(scene.sim);
        saved.campaigns = scene.park_model.campaigns;
        saved.displays = park_display_states(scene.fireworks);
        saved.litter = parkfile::keep_litter(scene.sim);
        saved.no_queue_signs.assign(scene.led_signs.hidden.begin(), scene.led_signs.hidden.end());
        saved.shows = scene.shows;
        if (saved.shows)
            std::erase_if(*saved.shows, [&](const save::model::RideShow& show) { return !std::ranges::contains(saved.rides.rides, show.ride, [](const save::model::Ride& r) { return r.base.id; }); });
        saved.waterfalls = scene.footpaths.waterfalls;
        saved.day_mode = scene.day_clock.mode;
        saved.animals = parkfile::keep_animals(scene.sim, scene.enclosures);
        saved.pools = scene.pools; // Even none, so the game's pools stay sold
        // Each room keeps how it has run, and its complex's dirt in the game's parks' measure.
        for (const auto [e, door] : scene.sim.registry.view<const simulation::PoolDoor>().each())
            for (rct3::park::pools::PoolRoom& room : saved.pools->rooms)
                if (room.col == door.col && room.row == door.row)
                {
                    const auto& r = scene.sim.registry;
                    if (const auto* attraction = r.try_get<const simulation::Attraction>(e))
                    {
                        room.saved.guests = attraction->customers;
                        room.saved.takings = attraction->income;
                    }
                    if (const auto* upkeep = r.try_get<const simulation::Upkeep>(e))
                    {
                        room.saved.broken = upkeep->broken;
                        room.saved.since_inspection = upkeep->since_inspection;
                        const auto row = std::ranges::find(simulation::kInspectionSeconds, upkeep->inspect_every);
                        room.saved.inspect_every = static_cast<i32>(row != simulation::kInspectionSeconds.end() ? row - simulation::kInspectionSeconds.begin() : simulation::kRoomInspection);
                    }
                    if (const auto* tank = r.try_get<const simulation::PoolTank>(e))
                        room.saved.fluid_left = tank->left;
                    if (const auto* pool = r.valid(door.pool) ? r.try_get<const simulation::SwimPool>(door.pool) : nullptr)
                        room.dirt = pool->dirt.value * static_cast<f32>(pool->water.size()) * simulation::kTuning.pools.saved_dirt;
                }
        for (const auto [e, item] : scene.sim.registry.view<const simulation::PathItem>().each())
            if (item.broken && item.object != 0)
                saved.broken_items.push_back(item.object);
        for (const auto [e, bed] : scene.sim.registry.view<const simulation::FlowerBed>().each())
            saved.flower_beds.push_back({ .object_ref = bed.object, .water = bed.water });
        if (!scene.park_model.objectives.objectives.empty())
            saved.goals = parkfile::SavedGoals { .objectives = scene.park_model.objectives };
        saved.research = scene.research;
        saved.cheats_used = scene.park.cheats_used;
        return parkfile::write_saved_park(saved);
    }

} // namespace rct3::scene::park
