// SPDX-License-Identifier: GPL-3.0-or-later
//
// The park's info panel: opened on an attraction, a prop, a zoo animal, a person or the party they go round with, its pages
// written from the park as it stands, and the changes the player makes on an attraction's or a prop's page
// written into the save. A person's page writes its changes through park/people.hpp.
#pragma once

#include "config/game/options.hpp"
#include "core/types.hpp"
#include "park/attraction_objects.hpp"
#include "park/camera.hpp"
#include "render/device.hpp"
#include "save/model/world.hpp"
#include "simulation/entt.hpp"
#include "ui/interface_assets.hpp"
#include "ui/screens/info/attraction.hpp"
#include "ui/screens/info/panel.hpp"
#include "ui/screens/info/scenery.hpp"
#include "ui/screens/management/pages.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace rct3::scene::park
{

    struct ParkScene;

    /// What the info panel shows of attraction `ref`.
    [[nodiscard]] ui::screens::info::AttractionFacts facts(const ParkScene* scene, rct3::park::AttractionRef ref);

    /// The money and temperature units the info panel shows values in, as the options have them.
    [[nodiscard]] ui::screens::info::InfoUnits info_units(const ui::InterfaceAssets* assets, const config::game::GameOptions* options);

    /// The changing room (of the pools') the object `o` draws, if it draws one.
    [[nodiscard]] std::optional<usize> pool_room(const ParkScene* scene, const save::model::PlacedObject* o);

    /// The simulated changing room of `room`, if the simulation has it.
    [[nodiscard]] entt::entity room_entity(const ParkScene* scene, usize room);

    /// The simulated animal house `o` draws, or the keeper's hut beside it does, if any.
    [[nodiscard]] entt::entity animal_house_of(const ParkScene* scene, const save::model::PlacedObject* o);

    /// What the info panel shows of the prop `index`, its words in `strings`.
    [[nodiscard]] ui::screens::info::SceneryFacts prop_facts(const ParkScene* scene, save::model::PlacedObjectIndex index, const ui::StringTable* strings);

    /// Adds the pictures of what stalls sell, for their menus, to the interface's.
    void load_carried(render::Device* device, ParkScene* scene, ui::InterfaceAssets* assets);

    /// Shows the page of what the panel is open on again, as it stands now: a party, a prop, an animal, a person
    /// or an attraction.
    /// Moves the mark on a ride's graph page to where its first train is now, each frame.
    void mark_train(const ParkScene* scene, ui::screens::info::InfoPanel* panel);
    void show_info_page(ParkScene* scene, ui::screens::info::InfoPanel* panel, const ui::InterfaceAssets* assets, const config::game::GameOptions* options);
    /// Brings the attraction page shown up to date with the running park, as the game does all the time: the
    /// customers page whole, as it has no controls to lose a half-made change in; the details, finances, test
    /// results and maintenance pages' values and wordings in place, their controls left as the player has them.
    void follow_info_page(ParkScene* scene, ui::screens::info::InfoPanel* panel, const ui::InterfaceAssets* assets, const config::game::GameOptions* options);

    /// The round view of a person: looking at them from where the player looks from, turning from there.
    [[nodiscard]] rct3::park::ParkCamera person_view(const ParkScene* scene, usize shown, f32 yaw);

    /// Opens the panel on the person `shown` (of the shown people), at the tab last opened on a person if
    /// they have it.
    void open_person(ParkScene* scene, ui::screens::info::InfoPanel* panel, usize shown, const ui::InterfaceAssets* assets, const config::game::GameOptions* options);

    /// The round view of the zoo animal `animal`: its whole body, from `yaw`.
    [[nodiscard]] rct3::park::ParkCamera animal_view(const ParkScene* scene, entt::entity animal, f32 yaw);

    /// Opens the panel on the zoo animal `animal`, at the tab last opened on an animal.
    void open_animal(ParkScene* scene, ui::screens::info::InfoPanel* panel, entt::entity animal, const ui::InterfaceAssets* assets, const config::game::GameOptions* options);

    /// Opens the panel on the party shown person `shown` goes round with, at the tab last opened on a party.
    void open_party(ParkScene* scene, ui::screens::info::InfoPanel* panel, usize shown, const ui::InterfaceAssets* assets, const config::game::GameOptions* options);

    /// Opens the panel on the attraction `ref`, at `tab`, else the tab last opened, if it has one.
    void open_info(ParkScene* scene, ui::screens::info::InfoPanel* panel, rct3::park::AttractionRef ref, const ui::InterfaceAssets* assets, const config::game::GameOptions* options, std::optional<ui::screens::info::AttractionTab> tab = std::nullopt);

    /// Opens the panel on the prop `index`, with only its name showing, or on its tab `open`. A keeper's hut opens
    /// its animal house's, and a house opens on its details unless told otherwise.
    void open_prop(ParkScene* scene, ui::screens::info::InfoPanel* panel, save::model::PlacedObjectIndex index, const ui::InterfaceAssets* assets, const config::game::GameOptions* options, std::optional<ui::screens::info::SceneryTab> open = std::nullopt);

    /// Writes a change the player made on an attraction's page into the save. Nothing is shown again, so a
    /// spinner held down keeps stepping; a page that looks different after the change is set up here.
    void change_attraction(ParkScene* scene, ui::screens::info::InfoPanel* panel, rct3::park::AttractionRef ref, const ui::screens::info::InfoChange* change, const ui::InterfaceAssets* assets, const config::game::GameOptions* options);

    /// Opens the info panel on what a management window's row is about, if the park shows it.
    void open_row(ParkScene* scene, ui::screens::info::InfoPanel* panel, ui::screens::management::ManagementRow row, const ui::InterfaceAssets* assets, const config::game::GameOptions* options);

} // namespace rct3::scene::park
