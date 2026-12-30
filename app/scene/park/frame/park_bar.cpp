// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "save/model/park.hpp"
#include "scene/enclosure_tools.hpp"
#include "scene/park/animal_sale.hpp"
#include "scene/park/attraction_state.hpp"
#include "scene/park/camera_controls.hpp"
#include "scene/park/debug_tab.hpp"
#include "scene/park/deleting.hpp"
#include "scene/park/fireworks.hpp"
#include "scene/park/footpaths.hpp"
#include "scene/park/frame/steps.hpp"
#include "scene/park/ground.hpp"
#include "scene/park/holding.hpp"
#include "scene/park/info_panel.hpp"
#include "scene/park/management.hpp"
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
#include "ui/language.hpp"

#include <string_view>

namespace rct3::scene::park::frame
{

    namespace
    {

        constexpr i32 kFahrenheit = 1; ///< The temperature units option's choice for Fahrenheit

    } // namespace

    void follow_park_bar(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options, ui::screens::park_view::ParkBar* bar)
    {
        ui::Desktop& desktop = *scene->desktop;
        if (const auto asked = bar->take_speed())
            simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::SetSpeed { .speed = *asked });
        if (const auto mode = bar->take_day_mode())
            simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::SetDayMode { .mode = *mode });
        if (bar->objective_button().take_click())
        {
            const ui::screens::management::ManagementFacts facts = management_facts(scene);
            const ui::screens::info::InfoUnits units = info_units(assets, options);
            open_management_window(&desktop, scene->layout, ui::screens::management::ManagementTopic::Objectives, 0, &facts, &*assets->strings, &assets->palette, &units);
        }
        if (bar->take_finances())
        {
            const ui::screens::management::ManagementFacts facts = management_facts(scene);
            const ui::screens::info::InfoUnits units = info_units(assets, options);
            open_management_window(&desktop, scene->layout, ui::screens::management::ManagementTopic::Finances, 0, &facts, &*assets->strings, &assets->palette, &units);
        }
        if (bar->rating_button().take_click())
        {
            const ui::screens::management::ManagementFacts facts = management_facts(scene);
            const ui::screens::info::InfoUnits units = info_units(assets, options);
            open_management_window(&desktop, scene->layout, ui::screens::management::ManagementTopic::ParkOperations, ui::screens::management::kRatingTab, &facts, &*assets->strings, &assets->palette, &units);
        }
        if (const std::vector<entt::entity> loose = loose_animals(scene); bar->escaped_button().take_click() && !loose.empty())
            ride_animal(scene, assets, loose.front(), AnimalEye::DartCam);
        if (const auto show = bar->display_button().take_click() ? park_display_view(scene, scene->camera.yaw) : std::nullopt)
            scene->camera = *show;
    }

    void show_park_bar(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options, ui::screens::park_view::ParkBar* bar)
    {
        ui::screens::park_view::ParkBarUnits units;
        units.currency = ui::currency(&*assets->strings, options->choice(config::game::GameOption::Currency));
        units.fahrenheit = options->choice(config::game::GameOption::TemperatureUnits) == kFahrenheit;
        // The game writes its times with am and pm in English only.
        units.twelve_hour = assets->fonts.language == ui::kDefaultLanguage;
        const auto& ledger = scene->park_model.finance.ledger;
        ui::screens::park_view::ParkBarValues values = ui::screens::park_view::park_bar_values(&scene->park, scene->day_clock.time, &*assets->strings, &units, ledger.size() > 1 ? std::optional(-ledger[1].raw_sum()) : std::nullopt);
        // The player chooses how the day goes in a sandbox, whatever its money.
        if (scene->game.sandbox)
            values.day_mode = scene->day_clock.mode;
        values.animals_loose = !loose_animals(scene).empty();
        values.display_playing = !scene->fireworks.playing.empty();
        bar->show(&values);
    }

} // namespace rct3::scene::park::frame
