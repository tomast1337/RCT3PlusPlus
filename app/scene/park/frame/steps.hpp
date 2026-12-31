// SPDX-License-Identifier: GPL-3.0-or-later
//
// The steps a park frame runs, called in order by update_park_scene (scene/park/scene.hpp) and grouped here
// by the part of the frame they belong to, and the helpers more than one of them shares. Each step takes only
// what it reads and changes; what one step finds for a later one comes back as its result.
#pragma once

#include "core/types.hpp"
#include "render/device.hpp"
#include "scene/park/scene.hpp"
#include "simulation/animals.hpp"
#include "simulation/wild_birds.hpp"
#include "ui/interface_assets.hpp"
#include "units/units.hpp"

namespace rct3::scene::park::frame
{

    // Shared helpers.

    /// Whether a tool's panel is out at the bottom of the screen. A ride's doors are placed with none.
    [[nodiscard]] bool tool_panel_out(const ParkScene* scene);

    /// Puts the window of a ride, a stall, a person or a piece of scenery away.
    void hide_info(ParkScene* scene);

    /// One panel at a time at the bottom of the screen: puts the tool out away, with its panel. A ride's doors
    /// being placed stay out with `keep_doors`.
    void put_tools_away(ParkScene* scene, bool keep_doors = false);

    /// Whether the object is one of the park's entrances, which a click opens the park's window on.
    [[nodiscard]] bool park_entrance(const rct3::park::object::ObjectModels* models, const save::model::PlacedObject* o);

    /// The build lists' item that the park's content entry `id` names, by its place in them; none before they
    /// are read or when they lack it.
    [[nodiscard]] std::optional<usize> content_item(const save::model::ParkModel* park_model, const BuildMenus* build, u64 id);

    /// The string key of the name of the park's content entry `id`, as its build list, path style or carried item
    /// names it; empty when none is known.
    [[nodiscard]] std::string_view content_name(const save::model::ParkModel* park_model, const BuildMenus* build, const ParkFootpaths* footpaths, const rct3::park::CarriedKinds* carried, u64 id);

    /// The attraction whose saved id is `id`, as messages name their subject.
    [[nodiscard]] std::optional<rct3::park::AttractionRef> attraction_with(const save::model::RideModel* rides, u64 id);

    /// The running totals the weekly graphs are counted from: guests come in at the gates and what the
    /// attractions have taken, both since the park was opened, as the simulation counts them. Where money
    /// never runs out the park books nothing, so its takings count nought.
    [[nodiscard]] std::pair<i64, i64> week_totals(const simulation::park::ParkState* park, const simulation::SimWorld* sim);

    /// What the management windows show of the park. Its lookups borrow `scene`.
    [[nodiscard]] ui::screens::management::ManagementFacts management_facts(const ParkScene* scene);

    // Input.

    /// `given` with the commands dropped that would start something a tutorial step did not ask for; moving the
    /// camera, pausing, closing and leaving stay.
    [[nodiscard]] ParkInput tutorial_input(const ParkInput* given);

    /// Builds what has gone stale before anything reads it and lays the interface out over the screen. Returns the
    /// device pixels to each interface unit.
    [[nodiscard]] f32 lay_out_interface(render::Device* device, ParkScene* scene, ui::InterfaceAssets* assets);

    /// Lets the exit and close keys close what is on top. Returns the keys left for the interface.
    [[nodiscard]] ui::KeyboardState take_escape(ParkScene* scene, const ui::InterfaceAssets* assets, const ParkInput* input, const ui::KeyboardState* keyboard);

    /// The pointer in interface units, and whether the interface took it.
    struct InterfacePointer
    {
        ui::PointerState pointer { };
        bool over_interface = false;
    };

    /// Runs the interface for the frame, and the tutorial's guide over it.
    [[nodiscard]] InterfacePointer update_interface(render::Device* device, ParkScene* scene, ui::InterfaceAssets* assets, const config::game::GameOptions* options, const ParkInput* input, const ui::KeyboardState* keys, f32 scale, units::Seconds elapsed);

    /// While riding along: the pointer looks round from the seat, or aims and fires the DartCam.
    void ride_along_input(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options, const ParkInput* input, f32 scale, bool over_interface, units::Seconds elapsed);

    /// Moves the darts fired on, and puts the loose animals they strike to sleep.
    void fly_darts(ParkScene* scene, units::Seconds elapsed);

    /// Moves the camera by the frame's input, unless riding along, and the racer on, driven while riding along with it.
    void move_view(ParkScene* scene, const ParkInput* input, bool over, const config::game::GameOptions* options, units::Seconds elapsed);

    /// The game's commands bound to keys: pausing and the ride camera's.
    void play_commands(ParkScene* scene, const ui::InterfaceAssets* assets, const ParkInput* input);

    // The pointer over the park.

    /// Looks now and then at what a click would open, for the pointer's look.
    void pick_hover(ParkScene* scene, ui::PointerState pointer, bool over, std::optional<ui::screens::info::InfoPanel&> info, units::Seconds elapsed);

    /// The tools out follow the pointer: a person held, path strokes, placing, the land, pool and enclosure
    /// tools, the area delete tool and the structure tools.
    void use_park_tools(render::Device* device, ParkScene* scene, const ui::InterfaceAssets* assets, const ParkInput* input, ui::PointerState pointer, bool over, units::Seconds elapsed);

    /// Left and right clicks on the park: they open windows, place, delete and draw waves.
    void click_park(const render::Device* device, ParkScene* scene, ui::InterfaceAssets* assets, const config::game::GameOptions* options, const ParkInput* input, ui::PointerState pointer, bool over, ui::screens::info::InfoPanel* info);

    /// The track building panel follows the pointer and the keys.
    void update_track_tool(render::Device* device, ParkScene* scene, ui::InterfaceAssets* assets, const config::game::GameOptions* options, const ParkInput* input, ui::PointerState pointer, bool over, units::Seconds elapsed);

    // The window of a ride, a stall, a person, an animal or a piece of scenery.

    /// The window follows what it shows, and the park's pointer closes its colours and paints a patrol area.
    void follow_info_window(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options, const ParkInput* input, ui::PointerState pointer, bool over, ui::screens::info::InfoPanel* info);

    /// What the window's tabs and controls asked.
    void info_window_actions(render::Device* device, ParkScene* scene, ui::InterfaceAssets* assets, const config::game::GameOptions* options, ui::screens::info::InfoPanel* info, units::Seconds elapsed);

    /// The colours, tabs, sections and states picked in the window, and its closing.
    void info_window_picks(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options, ui::screens::info::InfoPanel* info);

    /// Opens the windows and the track building other parts of the scene asked for.
    void open_requested(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options, std::optional<ui::screens::info::InfoPanel&> info);

    // The simulation.

    /// Applies what the player asked and runs the park's ticks for the frame's time, then shows what they changed.
    void run_simulation(render::Device* device, ParkScene* scene, ui::InterfaceAssets* assets, const config::game::GameOptions* options, glm::vec3 viewer, units::Seconds elapsed);

    /// What a tick of the park's simulation brought that the frame acts on once its ticks have run.
    struct TickNews
    {
        usize born = 0;           ///< Animals born
        bool fences_worn = false; ///< An enclosure fence wore to its next look
    };

    /// One tick of the park: its calendar, research, ratings, goals and, while it runs, its simulation.
    [[nodiscard]] TickNews run_park_tick(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options, const simulation::AnimalGround* animal_ground, const simulation::BirdGround* birds);

    // The world shown.

    /// Pools' railings and the round view follow what changed, and the objects in view are built for the eye.
    /// Returns the eye.
    [[nodiscard]] glm::vec3 refresh_view_and_objects(render::Device* device, ParkScene* scene, const ui::InterfaceAssets* assets, units::Seconds elapsed);

    /// The scene's clocks, fireworks, particles, water and lens move on, and the graphics options are taken in.
    void advance_park_effects(render::Device* device, ParkScene* scene, const config::game::GameOptions* options, glm::vec3 viewer, units::Seconds elapsed);

    /// The people, the zoo animals and the wild birds placed for the frame.
    void place_people_and_animals(render::Device* device, ParkScene* scene, glm::vec3 viewer, units::Seconds elapsed);

    /// The sky and the light as the day clock shows them, with a look that is fading out over them.
    void show_time_of_day(ParkScene* scene, glm::vec3 viewer);

    /// The enclosures' fences, gates and walkable tiles built again once stale.
    void refresh_enclosures(render::Device* device, ParkScene* scene, const ui::InterfaceAssets* assets);

    /// What is drawn over the park: the view lines, height and highlight labels, money floating up, and the map.
    void update_overlays(render::Device* device, ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options, units::Seconds elapsed);

    // The screens over the park.

    /// What the player asked of the bar at the top: pausing, the speed, the options and the save.
    void follow_park_bar(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options, ui::screens::park_view::ParkBar* bar);

    /// The bar shows the park's cash, guests, rating, date and weather.
    void show_park_bar(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options, ui::screens::park_view::ParkBar* bar);

    /// The messages' drawer: new messages shown, and the one clicked looked at.
    void follow_message_drawer(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options, std::optional<ui::screens::info::InfoPanel&> info);

    /// The row of tools at the bottom and the panels it opens.
    void follow_tool_row(render::Device* device, ParkScene* scene, ui::InterfaceAssets* assets, const config::game::GameOptions* options, std::optional<ui::screens::info::InfoPanel&> info);

    /// The window of a ride, a stall, a person or a piece of scenery shares its place with the tools' panels: the one
    /// that opens puts the other away.
    void share_bottom_panels(ParkScene* scene, std::optional<ui::screens::info::InfoPanel&> info);

    /// The staff, finance, research and park windows: what they show and what the player asked in them.
    void follow_management_windows(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options, std::optional<ui::screens::info::InfoPanel&> info);

    /// The questions put to the player, answered.
    void answer_questions(ParkScene* scene, const ui::InterfaceAssets* assets);

    /// Prizes won and challenges offered, told in a box each.
    void show_prize_boxes(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options);

} // namespace rct3::scene::park::frame
