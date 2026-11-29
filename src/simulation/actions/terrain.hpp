// SPDX-License-Identifier: GPL-3.0-or-later
//
// Actions on the ground and its water: shaping it (the tile tools, brushes and smoothing, a step of a stroke at a
// time), painting its surface and cliffs, buying land, pouring and taking away lakes, and making and taking away
// waterfalls. Only land the park owns outright is changed. When the ground moves, the lakes settle on it, the paths
// and people on it follow, and the items standing on it are set on its new height.
#pragma once

#include "park/ground/holds.hpp"
#include "park/land_buying.hpp"
#include "save/model/world.hpp"
#include "simulation/actions/world.hpp"

#include <string_view>
#include <vector>

namespace rct3::simulation::actions
{

    /// What the player is told when water may not go, or come away, where they poured.
    inline constexpr std::string_view kWaterRefused = "Rct3pp_WaterRefused";

    /// Moves the ground of each tile of `cuts` to its corners, paid by how far the corners move.
    struct ShapeGround
    {
        std::vector<rct3::park::ground::GroundCut> cuts { };
        u64 stroke = 0; ///< The stroke it is a step of, its lakes settling from how it found them; none: from now
    };

    /// Paints `tiles` with the ground surface `surface`, or their cliffs with that cliff style; free.
    struct PaintGround
    {
        std::vector<save::model::Tile> tiles { };
        u8 surface = 0;
        bool cliff = false;
    };

    /// Buys those of `tiles` on sale as `what`, at the park's price each, while the money lasts.
    struct BuyLand
    {
        std::vector<save::model::Tile> tiles { };
        rct3::park::LandBuy what = rct3::park::LandBuy::Land;
    };

    /// Pours water on `tile` up to `level`: a lake filling what the ground there holds.
    struct PourWater
    {
        save::model::Tile tile { };
        f32 level = 0;
    };

    /// Takes away the lake on `tile`, and the waterfalls into or out of it.
    struct RemoveLake
    {
        save::model::Tile tile { };
    };

    /// Makes a waterfall from the lake on `upper` down to the one on `lower`, its spillway cut into the ground.
    struct MakeWaterfall
    {
        save::model::Tile upper { };
        save::model::Tile lower { };
    };

    /// Takes away the waterfalls whose tops are `tops`, the ground of their spillways put back.
    struct RemoveWaterfalls
    {
        std::vector<save::model::WorldPoint3> tops { };
    };

    [[nodiscard]] Outcome check(const World& world, const ShapeGround& action);
    void apply(World& world, const ShapeGround& action);
    [[nodiscard]] Outcome check(const World& world, const PaintGround& action);
    void apply(World& world, const PaintGround& action);
    [[nodiscard]] Outcome check(const World& world, const BuyLand& action);
    void apply(World& world, const BuyLand& action);
    [[nodiscard]] Outcome check(const World& world, const PourWater& action);
    void apply(World& world, const PourWater& action);
    [[nodiscard]] Outcome check(const World& world, const RemoveLake& action);
    void apply(World& world, const RemoveLake& action);
    [[nodiscard]] Outcome check(const World& world, const MakeWaterfall& action);
    void apply(World& world, const MakeWaterfall& action);
    [[nodiscard]] Outcome check(const World& world, const RemoveWaterfalls& action);
    void apply(World& world, const RemoveWaterfalls& action);

} // namespace rct3::simulation::actions
