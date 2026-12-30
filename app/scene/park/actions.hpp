// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the park's interface can be told to do by name from the layout file (ui/actions.hpp): "park.leave" asks
// whether to leave the park, "park.toggle_map" opens or shuts the maps, "park.toggle_paths" the path panel.
#pragma once

#include "render/device.hpp"
#include "scene/park/scene.hpp"
#include "ui/actions.hpp"
#include "ui/interface_assets.hpp"

namespace rct3::ui
{

    /// What the park's actions get as their call's context, for as long as the frame runs them.
    struct ActionContext
    {
        render::Device* device = nullptr;
        scene::park::ParkScene* scene = nullptr;
        InterfaceAssets* assets = nullptr;
        const config::game::GameOptions* options = nullptr;
    };

} // namespace rct3::ui

namespace rct3::scene::park
{

    void add_park_actions(ui::ActionTable* table);

} // namespace rct3::scene::park
