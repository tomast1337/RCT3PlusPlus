// SPDX-License-Identifier: GPL-3.0-or-later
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

namespace rct3::scene::park::frame
{

    namespace
    {

        constexpr i32 kFahrenheit = 1; ///< The temperature units option's choice for Fahrenheit

    } // namespace

    void follow_park_bar(ParkScene* scene, ui::InterfaceAssets* assets, const config::game::GameOptions* options, ui::screens::park_view::ParkBar* bar)
    {
        ui::Desktop& desktop = *scene->desktop;
        if (const auto asked = bar->take_speed())
            simulation::actions::ask(scene->actions, scene->sim, simulation::actions::SetSpeed { .speed = *asked });
        if (const auto mode = bar->take_day_mode())
            simulation::actions::ask(scene->actions, scene->sim, simulation::actions::SetDayMode { .mode = *mode });
        if (bar->objective_button().take_click())
            open_management_window(desktop, ui::screens::management::ManagementTopic::Objectives, 0, management_facts(scene), *assets->strings, assets->palette, info_units(*assets, *options));
        if (bar->take_finances())
            open_management_window(desktop, ui::screens::management::ManagementTopic::Finances, 0, management_facts(scene), *assets->strings, assets->palette, info_units(*assets, *options));
        if (bar->rating_button().take_click())
            open_management_window(desktop, ui::screens::management::ManagementTopic::ParkOperations, ui::screens::management::kRatingTab, management_facts(scene), *assets->strings, assets->palette, info_units(*assets, *options));
        if (const std::vector<entt::entity> loose = loose_animals(*scene); bar->escaped_button().take_click() && !loose.empty())
            ride_animal(*scene, *assets, loose.front(), AnimalEye::DartCam);
    }

    void show_park_bar(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options, ui::screens::park_view::ParkBar* bar)
    {
        ui::screens::park_view::ParkBarUnits units;
        units.currency = ui::currency(*assets->strings, options->choice(config::game::GameOption::Currency));
        units.fahrenheit = options->choice(config::game::GameOption::TemperatureUnits) == kFahrenheit;
        // The game writes its times with am and pm in English only.
        units.twelve_hour = assets->fonts.language == ui::kDefaultLanguage;
        const auto& ledger = scene->park_model.finance.ledger;
        ui::screens::park_view::ParkBarValues values = ui::screens::park_view::park_bar_values(scene->park, scene->day_clock.time, *assets->strings, units, ledger.size() > 1 ? std::optional(-ledger[1].raw_sum()) : std::nullopt);
        // The player chooses how the day goes in a sandbox, whatever its money.
        if (scene->game.sandbox)
            values.day_mode = scene->day_clock.mode;
        values.animals_loose = !loose_animals(*scene).empty();
        bar->show(values);
    }

} // namespace rct3::scene::park::frame
