// SPDX-License-Identifier: GPL-3.0-or-later
//
// Actions on the park's paths and queues: laying them, a piece at a time as the path window's controls and its
// routes do or a stroke of ground paths at once, and taking them away. A style is named as the park's paths name
// it, and costs what the park's styles say: a piece as park/footpath_builder.hpp prices it, paid back by the same
// rule when it is taken away. A new path and the object drawing it when raised are given ids past every one the
// park has. What guests use on a path (bins, benches, signs, lamps) goes with it when its tile is left with none.
#pragma once

#include "park/footpath_builder.hpp"
#include "park/path/route.hpp"
#include "save/model/world.hpp"
#include "simulation/actions/world.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace rct3::simulation::actions
{

    /// Lays the next pieces of `trail`, a trail of the path window laying `style`: for each of `steps` the trail
    /// turns and slopes as it says and lays the piece it then leads to, cutting the ground when it is to, or walks
    /// over the same piece already there for nothing. Each piece is paid for on its own, and the run stops at the
    /// first that does not fit or that the park cannot pay for. Refused when the first does not fit or the park
    /// cannot pay for all of them, as each step's piece was priced.
    struct LayPath
    {
        rct3::park::FootpathBuilder trail { };
        std::string style { };
        std::vector<rct3::park::path::RouteStep> steps { }; ///< One for a click, a route's for a route
    };

    /// Lays a path of `style` on the ground of every tile of `area` a stroke may lay one on (park/path/drag.hpp),
    /// all paid for at once.
    struct PaintPaths
    {
        std::vector<save::model::Tile> area { };
        std::string style { };
    };

    /// Told when the paths to take away all stand on land the park does not own.
    inline constexpr std::string_view kPathNotOwnedKey = "Rct3pp_Paths_NotOwned";

    /// Takes the paths saved under `paths` away, paying back what laying each cost, with what guests use on the
    /// tiles they leave bare, paying what taking that away costs; those gone already are passed over.
    struct RemovePaths
    {
        std::vector<u64> paths { };
    };

    [[nodiscard]] Outcome check(const World* world, const LayPath* action);
    void apply(World* world, const LayPath* action);
    [[nodiscard]] Outcome check(const World* world, const PaintPaths* action);
    void apply(World* world, const PaintPaths* action);
    [[nodiscard]] Outcome check(const World* world, const RemovePaths* action);
    void apply(World* world, const RemovePaths* action);

} // namespace rct3::simulation::actions
