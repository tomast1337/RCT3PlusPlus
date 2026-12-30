// SPDX-License-Identifier: GPL-3.0-or-later
//
// The park map window in a played park: what it draws, gathered when the park loads, its pictures on the
// device, and the window itself, opened and closed by the tool row's Map button. The ground's picture is
// drawn the first time the window opens, so parks load no slower for it.
//
// The park scene only opens the window, hands it the camera and the people each frame, and moves its camera
// to wherever the player clicks or drags on the map.
#pragma once

#include "config/game/install.hpp"
#include "core/types.hpp"
#include "park/attraction_objects.hpp"
#include "park/camera.hpp"
#include "park/ground/textures.hpp"
#include "park/object/mesh.hpp"
#include "park/park_map.hpp"
#include "render/device.hpp"
#include "save/model/rides.hpp"
#include "save/model/world.hpp"
#include "ui/desktop.hpp"
#include "ui/layout.hpp"
#include "ui/string_table.hpp"
#include "units/units.hpp"

#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace rct3::scene::park
{

    struct ParkMap
    {
        rct3::park::MapFeatures features;
        std::optional<rct3::park::MapGround> ground; ///< Drawn when the window first opens
        rct3::park::MapLayers layers = rct3::park::all_map_layers();
        render::TextureHandle picture;
        render::TextureHandle people;
        bool stale = true;                          ///< The picture no longer shows the layers picked
        std::optional<units::Seconds> since_people; ///< Since the people's picture was drawn; none to draw it at once
    };

    /// What a park's map shows: its paths, water, scenery and attractions by kind, and the ground in the
    /// colours of its surfaces' pictures in `images`. The kinds of stalls and facilities are read from the
    /// overlays that hold them, under `install`.
    [[nodiscard]] ParkMap park_map(const save::model::TerrainGrid* grid, std::span<const save::model::PathTile> paths, const save::model::WaterLayer* water, std::span<const save::model::PlacedObject> objects, const rct3::park::object::ObjectModels* models, const rct3::park::object::Fitted* fitted, const rct3::park::AttractionObjects* attractions, const save::model::RideModel* rides, const rct3::park::ground::GroundImages* images, const config::game::GameInstall* install);

    /// Opens the map window, or closes it when it is open.
    void toggle_park_map(ParkMap* map, ui::Desktop* desktop, const ui::InterfaceLayout* layout, const ui::StringTable* strings, const ui::Palette* palette);

    /// Brings the open window up to date: its pictures, the people (`people` is asked only when they are
    /// drawn again) and the camera, seen in a view `aspect` times as wide as it is tall. Returns the park
    /// point (x, z) the player picked on the map since the last frame, if any.
    [[nodiscard]] std::optional<glm::vec2> update_park_map(render::Device* device, ParkMap* map, ui::Desktop* desktop, const save::model::TerrainGrid* grid, const rct3::park::ParkCamera* camera, f32 aspect, const std::function<rct3::park::MapPeople()>& people, units::Seconds elapsed);

    void destroy_park_map(render::Device* device, ParkMap* map);

} // namespace rct3::scene::park
