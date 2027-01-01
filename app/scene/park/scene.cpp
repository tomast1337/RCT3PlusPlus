// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/park/scene.hpp"

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "park/item_category.hpp"
#include "park/object/models.hpp"
#include "park/object/placement.hpp"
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
#include "scene/park/patrol.hpp"
#include "scene/park/people.hpp"
#include "scene/park/questions.hpp"
#include "scene/park/ride_camera.hpp"
#include "scene/park/setup.hpp"
#include "scene/park/view.hpp"
#include "scene/park/water.hpp"
#include "scene/pool_tools.hpp"
#include "scene/track/building.hpp"
#include "scene/track/trains.hpp"
#include "scene/zoo_animals.hpp"
#include "simulation/animals.hpp"
#include "simulation/challenges.hpp"
#include "simulation/components.hpp"
#include "simulation/fence_wear.hpp"
#include "simulation/guests.hpp"
#include "simulation/holding.hpp"
#include "simulation/parties.hpp"
#include "simulation/rides.hpp"
#include "simulation/staff/patrol.hpp"
#include "simulation/stalls.hpp"
#include "simulation/swimming.hpp"
#include "simulation/tuning.hpp"
#include "simulation/weather_cycle.hpp"
#include "ui/widgets/dropdown.hpp"
#include "ui/widgets/edit_box.hpp"
#include "ui/widgets/label.hpp"
#include "ui/widgets/list_box.hpp"
#include "ui/widgets/slider.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <future>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace rct3::scene::park
{

    save::model::AttractionCommon* attraction_common(ParkScene* scene, rct3::park::AttractionRef ref)
    {
        if (ref.kind == rct3::park::AttractionRef::Kind::Stall)
            return ref.index < scene->rides.stalls.size() ? &scene->rides.stalls[ref.index].base : nullptr;
        return ref.index < scene->rides.rides.size() ? &scene->rides.rides[ref.index].base : nullptr;
    }

    std::optional<const save::model::PlacedObject&> placed_object(const ParkScene* scene, u64 id)
    {
        if (const auto place = scene->object_places.find(id); place != scene->object_places.end() && place->second < scene->objects.size() && scene->objects[place->second].id == id)
            return scene->objects[place->second];
        if (const auto o = std::ranges::find(scene->objects, id, &save::model::PlacedObject::id); o != scene->objects.end())
            return *o;
        return std::nullopt;
    }

    bool clickable_prop(const ParkScene* scene, const save::model::PlacedObject* o)
    {
        if (scene->attractions.contains(o->id) || o->fixture)
            return false;
        const auto model = scene->models.find(rct3::park::object::model_ref(o));
        return model != scene->models.end() && rct3::park::is_prop(model->second.category) && rct3::park::object::on_owned_land(o, model->second.squares, &scene->grid);
    }

    bool typing(const ParkScene* scene)
    {
        // A label has the focus only while its text is selected for copying, and Control+C is a game key too. A list
        // picks by the letter typed, and a list, slider or drop-down steps by the arrows: one key, one effect, until
        // a press elsewhere takes the focus.
        const ui::Widget* focus = scene->desktop ? core::as_pointer(scene->desktop->keyboard_focus()) : nullptr;
        return dynamic_cast<const ui::widgets::EditBox*>(focus) != nullptr || dynamic_cast<const ui::widgets::Label*>(focus) != nullptr || dynamic_cast<const ui::widgets::ListBox*>(focus) != nullptr || dynamic_cast<const ui::widgets::Slider*>(focus) != nullptr || dynamic_cast<const ui::widgets::Dropdown*>(focus) != nullptr;
    }

    bool ripple_at(ParkScene* scene, ui::Point at, ui::Point size)
    {
        if (size.x <= 0 || size.y <= 0)
            return false;
        const glm::vec2 ndc { 2 * at.x / size.x - 1, 1 - 2 * at.y / size.y };
        return ripple_park_water(&scene->water, rct3::park::view_ray(&scene->camera, size.x / size.y, ndc), &scene->grid);
    }

    simulation::actions::World action_world(ParkScene* scene)
    {
        static const std::vector<rct3::park::BuildItem> kNothingListed;
        static const std::vector<std::string> kNoTricks;
        const bool listed = items_loaded(&scene->build);
        return { .sim = scene->sim,
                 .park = scene->park,
                 .model = scene->park_model,
                 .rides = scene->rides,
                 .research = scene->research,
                 .research_items = scene->research_items,
                 .ledger_month = scene->ledger_month,
                 .day_clock = scene->day_clock,
                 .carried = scene->carried,
                 .unjoined_stalls = scene->placing.unjoined_stalls,
                 .track_rules = scene->track_rules,
                 .courses = scene->courses,
                 .pools = scene->pools,
                 .building = scene->building.ride,
                 .readying = scene->readying,
                 .shows = scene->shows,
                 .people = scene->people,
                 .staff_walkers = scene->staff_walkers,
                 .wardrobe = scene->wardrobe,
                 .costumes_given = scene->costumes_given,
                 .simulating = scene->simulate,
                 .objects = scene->objects,
                 .changed = scene->actions.changed,
                 .grid = scene->grid,
                 .enclosures = scene->enclosures,
                 .train_kinds = scene->train_kinds,
                 .car_fits = scene->car_fits,
                 .models = scene->models,
                 .placed = scene->placed,
                 .bins = scene->bins,
                 .signs = scene->signs,
                 .adverts = scene->adverts,
                 .sandbox = scene->game.sandbox,
                 .paths = scene->footpaths.paths,
                 .water = scene->footpaths.water,
                 .waterfalls = scene->footpaths.waterfalls,
                 .stroke = scene->land.shaping,
                 .path_styles = scene->footpaths.styles,
                 .pool_extras = scene->scenery_pool_extras,
                 .build_items = listed ? scene->build.items.get() : kNothingListed,
                 .show_tricks = scene->placing.trick_names ? *scene->placing.trick_names : kNoTricks,
                 .track_catalogues = scene->building.catalogues,
                 .platform_names = scene->building.platform_names };
    }

    void update_park_scene(render::Device* device, ParkScene* scene, ui::InterfaceAssets* assets, const config::game::GameOptions* options, const ParkInput* given_input, const ui::KeyboardState* keyboard, units::Seconds elapsed)
    {
        const ParkInput limited_input = scene->desktop->limit ? frame::tutorial_input(given_input) : ParkInput { };
        const ParkInput* input = scene->desktop->limit ? &limited_input : given_input;
        const f32 scale = frame::lay_out_interface(device, scene, assets);
        ui::Desktop& desktop = *scene->desktop;
        const ui::KeyboardState keys = frame::take_escape(scene, assets, input, keyboard);
        const auto [pointer, over_interface] = frame::update_interface(device, scene, assets, options, input, &keys, scale, elapsed);
        // Riding along, the park takes no clicks: the whole screen counts as interface.
        const bool over = over_interface || scene->riding_along();
        frame::ride_along_input(scene, assets, options, input, scale, over_interface, elapsed);
        frame::fly_darts(scene, elapsed);
        frame::move_view(scene, input, over, options, elapsed);
        auto info = desktop.root().find_as<ui::screens::info::InfoPanel>(kInfoName);
        frame::pick_hover(scene, pointer, over, info, elapsed);
        if (info)
        {
            const profiling::Scope zone("InfoPanel");
            frame::follow_info_window(scene, assets, options, input, pointer, over, &*info);
            frame::use_park_tools(device, scene, assets, input, pointer, over, elapsed);
            frame::click_park(device, scene, assets, options, input, pointer, over, &*info);
            frame::info_window_actions(device, scene, assets, options, &*info, elapsed);
            frame::info_window_picks(scene, assets, options, &*info);
        }
        frame::open_requested(scene, assets, options, info);
        frame::update_track_tool(device, scene, assets, options, input, pointer, over, elapsed);
        const glm::vec3 viewer = frame::refresh_view_and_objects(device, scene, assets, elapsed);
        frame::advance_park_effects(device, scene, options, viewer, elapsed);
        frame::place_people_and_animals(device, scene, viewer, elapsed);
        auto bar = desktop.root().find_as<ui::screens::park_view::ParkBar>(kBarName);
        if (bar)
            frame::follow_park_bar(scene, assets, options, &*bar);
        frame::play_commands(scene, assets, input);
        profiling::section("Simulation", [&] { frame::run_simulation(device, scene, assets, options, viewer, elapsed); });
        profiling::section("Daylight", [&] { frame::show_time_of_day(scene, viewer); });

        const profiling::Scope zone("Bar");
        if (bar)
            frame::show_park_bar(scene, assets, options, &*bar);
        frame::follow_message_drawer(scene, assets, options, info);
        frame::follow_tool_row(device, scene, assets, options, info);
        frame::share_bottom_panels(scene, info);
        frame::refresh_enclosures(device, scene, assets);
        frame::update_overlays(device, scene, assets, options, elapsed);
        frame::follow_management_windows(scene, assets, options, info);
        profiling::section("Footpaths", [&] { update_footpaths(device, scene, assets, options); });
        profiling::section("Supports", [&] { refresh_supports(scene, assets); });
        follow_footpaths(scene, elapsed);
        frame::answer_questions(scene, assets);
        frame::show_prize_boxes(scene, assets, options);
    }

    bool take_park_leave(ParkScene* scene)
    {
        return std::exchange(scene->leave, false);
    }

    bool take_park_alert(ParkScene* scene)
    {
        return std::exchange(scene->message_alert, false);
    }

    rct3::park::object::LevelScales level_scales(const config::game::GameOptions* options)
    {
        static_assert(config::game::kDetailPairs.size() == rct3::park::kDetailKinds); // In the same order
        rct3::park::object::LevelScales scales;
        for (usize i = 0; i < scales.size(); ++i)
            scales[i] = { .detail = options->get(config::game::kDetailPairs[i].detail), .distance = options->get(config::game::kDetailPairs[i].distance), .walls_coarse_beyond = options->get(config::game::GameOption::ImposterDistance) };
        return scales;
    }

    render::Color park_background(const ParkScene* scene)
    {
        return scene->horizon;
    }

    ui::CursorKind park_scene_cursor(const ParkScene* scene)
    {
        ui::ParkPointer pointer;
        pointer.interface = scene->desktop->cursor();
        pointer.turning = scene->turning;
        pointer.panning = scene->dragging;
        pointer.zooming = scene->zooming;
        pointer.over_pickable = scene->hover_pickable;
        // While the path panel shows its controls, a click on the ground starts a path there.
        if (auto paths = scene->desktop->root().find_as<const ui::screens::build::FootpathPanel>(kFootpathPanelName); paths && paths->showing() && paths->page() == ui::screens::build::FootpathPage::Controls)
            pointer.tool = ui::PointerTool::Path;
        return ui::park_cursor(pointer);
    }

    std::vector<std::byte> save_park(const ParkScene* scene)
    {
        parkfile::SavedPark saved;
        saved.base = scene->base;
        saved.rides = scene->rides;
        // What was pulled down only keeps its place while the park is shown.
        std::erase_if(saved.rides.rides, [](const save::model::Ride& r) { return r.base.demolished; });
        std::erase_if(saved.rides.stalls, [](const save::model::Stall& s) { return s.base.demolished; });
        // What each attraction has taken goes into its totals, which the simulation counts afresh from when loaded.
        for (const auto [e, a] : scene->sim.registry.view<simulation::Attraction>().each())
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
        saved.objects = parkfile::kept_objects(scene->objects, scene->own_objects, &scene->placed, scene->footpaths.paths, &saved.rides);
        if (auto summary = save::read_summary(scene->base))
            saved.summary = std::move(*summary);
        // shortcut: the picture stays the original park's and the day is the week's first; draw the park and
        // count days when the calendar does.
        saved.summary.year = static_cast<i32>(scene->park.date.year) + 1;
        saved.summary.month = scene->park.date.month;
        saved.summary.day = scene->park.date.week * 7 + 1;
        saved.summary.minutes = static_cast<i32>(scene->day_clock.time * 24 * 60);
        saved.summary.guests = scene->park.guests;
        saved.grid = scene->grid;
        saved.paths = scene->footpaths.paths;
        saved.bins = scene->bins;
        saved.signs = scene->signs;
        const simulation::park::ParkState& park = scene->park;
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
                           .weather_warmth = park.weather_warmth,
                           .forecast_warmth = park.forecast_warmth,
                           .day_time = scene->day_clock.time,
                           .climate = park.climate,
                           .weather_hold = park.weather_hold,
                           .wind = park.wind,
                           .wind_change = park.wind_change,
                           .ledger = scene->park_model.finance.ledger,
                           .max_loan = scene->park_model.finance.max_loan,
                           .interest_rate_percent = scene->park_model.finance.interest_rate_percent,
                           .ledger_month = scene->ledger_month,
                           .cumulative = scene->park_model.finance.cumulative };
        {
            parkfile::SavedProgress& p = saved.progress;
            const save::model::Finance& m = scene->park_model.finance;
            p.cash_less_loan = m.cash_less_loan;
            p.company_value = m.company_value;
            p.expenditure = m.expenditure;
            p.income = m.income;
            p.park_value = m.park_value;
            p.share_price = m.share_price;
            p.weekly_profit = m.weekly_profit;
            const save::model::Park& g = scene->park_model.park;
            p.park_rating = g.park_rating;
            p.guests_in_park = g.guests_in_park;
            p.adults_in_park = g.adults_in_park;
            p.teenagers_in_park = g.teenagers_in_park;
            p.children_in_park = g.children_in_park;
            p.guest_intake = g.guest_intake;
            p.publicity_level = g.publicity_level;
            const auto [intake, income] = frame::week_totals(&scene->park, &scene->sim);
            p.week_intake = intake - scene->week_began.intake;
            p.week_income = income - scene->week_began.income;
            p.week_cash = scene->week_began.cash;
        }
        saved.camera = scene->camera;
        std::unordered_map<entt::entity, i32> looks;
        for (const ShownPerson& p : scene->shown_people)
        {
            if (p.guest != entt::null)
                looks.emplace(p.guest, static_cast<i32>(p.saved));
        }
        saved.people = parkfile::keep_people(&scene->sim, scene->people, &looks);
        saved.simulation = parkfile::keep_simulation(&scene->sim, { scene->sim_time });
        saved.simulation->wages_seen = scene->wages_seen;
        saved.simulation->supplies_seen = scene->supplies_seen;
        saved.simulation->receipts_seen = scene->receipts_seen;
        saved.simulation->vandalism_seen = scene->vandalism_seen;
        saved.simulation->vandalism_warnings_seen = scene->vandalism_warnings_seen;
        saved.simulation->awards_month = scene->awards_month;
        saved.simulation->goals_day = scene->goals_day;
        saved.simulation->research_time = scene->research_time;
        saved.simulation->themes_judged = scene->themes_judged;
        saved.simulation->wind_wait = scene->park.wind_wait;
        saved.simulation->sites_due = scene->sites_due;
        saved.world = parkfile::write_park_file(&scene->sim);
        saved.queues = parkfile::keep_queues(&scene->sim);
        saved.runs = parkfile::keep_runs(&scene->sim);
        saved.campaigns = scene->park_model.campaigns;
        saved.standing = parkfile::SavedStanding { .awards = scene->park_model.awards, .messages = { park.messages.list.begin(), park.messages.list.end() }, .last_serial = park.messages.last_serial, .entrance_fee = scene->park_model.finance.entrance_fee, .rating_bonus = park.rating_bonus };
        saved.displays = park_displays_to_save(&scene->fireworks);
        saved.flights = scene->recorder.flights;
        saved.adverts = scene->adverts;
        saved.litter = parkfile::keep_litter(&scene->sim);
        saved.no_queue_signs.assign(scene->led_signs.hidden.begin(), scene->led_signs.hidden.end());
        saved.shows = scene->shows;
        if (saved.shows)
            std::erase_if(*saved.shows, [&](const save::model::RideShow& show) { return !std::ranges::contains(saved.rides.rides, show.ride, [](const save::model::Ride& r) { return r.base.id; }); });
        saved.waterfalls = scene->footpaths.waterfalls;
        saved.day_mode = scene->day_clock.mode;
        saved.animals = parkfile::keep_animals(&scene->sim, scene->enclosures);
        saved.pools = scene->pools; // Even none, so the game's pools stay sold
        // Each room keeps how it has run, and its complex's dirt in the game's parks' measure.
        for (const auto [e, door] : scene->sim.registry.view<const simulation::PoolDoor>().each())
            for (rct3::park::pools::PoolRoom& room : saved.pools->rooms)
                if (room.col == door.col && room.row == door.row)
                {
                    const auto& r = scene->sim.registry;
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
        for (const auto [e, item] : scene->sim.registry.view<const simulation::PathItem>().each())
            if (item.broken && item.object != 0)
                saved.broken_items.push_back(item.object);
        for (const auto [e, bed] : scene->sim.registry.view<const simulation::FlowerBed>().each())
            saved.flower_beds.push_back({ .object_ref = bed.object, .water = bed.water });
        if (!scene->park_model.objectives.objectives.empty())
            saved.goals = parkfile::SavedGoals { .objectives = scene->park_model.objectives };
        saved.research = scene->research;
        saved.cheats_used = scene->park.cheats_used;
        return parkfile::write_saved_park(&saved);
    }

} // namespace rct3::scene::park
