// SPDX-License-Identifier: GPL-3.0-or-later
//
// Animal enclosures on the park's tiles (save::model::EnclosureMap): marking areas into them or out, and the fence
// round each. An enclosure is one connected area of tiles (joined by their sides) with one kind of fence:
// after every change, areas with the same fence that touch become one enclosure, and an enclosure cut in two
// becomes two. Areas with different fences stay apart, each fenced on its own side.
//
// A fence runs along every side of an enclosure's tile that faces a tile not of the enclosure, inside the
// enclosure, leaning with the ground as the fence round the park does. Each tile takes one piece for the sides
// it fences: a straight panel for one side (two for opposite sides), a corner piece for two sides that meet,
// an end piece for three and a closed pen for all four; a post fills each inside corner of the area. Where the
// ground at a piece's sides steps from the tile across, the piece takes its taller look so no gap shows under it,
// and an inside corner's post over such a step is left out. Where a safari ride's track crosses the fence near the
// ground, the fence's gate piece stands on that side instead, and the tile's other sides take pieces as if the gated
// side were open.
#pragma once

#include "core/function_ref.hpp"
#include "core/types.hpp"
#include "park/boundary_fence.hpp"
#include "save/model/world.hpp"
#include "units/units.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::park
{

    /// The overlay the pieces of fence kind `fence` ("Wood") are in.
    /// shortcut: named as the install lays out its fences, as are the pieces (`fence` + "Edge", ...); read the
    /// fence's own record when a mod names them otherwise.
    [[nodiscard]] std::string fence_overlay(std::string_view fence);

    /// The ground at a fence steps where a corner it stands on is further than this from the touching corner of the
    /// tile across.
    inline constexpr units::Distance kFenceStep { 0.1f };

    /// A track crossing between tiles this high over the lower ground of the two makes a gate; one higher passes over
    /// the fence.
    inline constexpr units::Distance kGateReach { 2 };

    /// Marks in `crossed` (by tile of `map`, Side bits; sized to the map when smaller) the sides between tiles where
    /// the track along `points` crosses within kGateReach of the ground.
    void mark_crossings(std::vector<u8>& crossed, const save::model::EnclosureMap& map, const save::model::TerrainGrid& grid, std::span<const glm::vec3> points);

    /// The fences of every enclosure in `map`, over `grid`, gates on the sides `crossed` marks (as mark_crossings
    /// does; empty for none). New objects take ids after `last_id`.
    [[nodiscard]] BoundaryFence enclosure_fences(const save::model::EnclosureMap& map, const save::model::TerrainGrid& grid, std::span<const u8> crossed, u64 last_id);

    /// How enclosure fence piece `piece` leans with the ground under it as it is now.
    [[nodiscard]] glm::vec2 fence_piece_lean(const save::model::TerrainGrid& grid, const save::model::PlacedObject& piece);

    /// Makes the tiles from `a` to `b` an enclosure fenced with `fence`: those `takeable` allows and in no
    /// enclosure yet; the rest are left as they are. A map with no grid yet takes `grid`'s size. Returns the
    /// place in the map of the enclosure the new tiles ended up in, none when none were taken.
    std::optional<i32> enclose(save::model::EnclosureMap& map, const save::model::TerrainGrid& grid, save::model::Tile a, save::model::Tile b, const std::string& fence, std::function_ref<bool(save::model::Tile)> takeable);

    /// Takes the tiles from `a` to `b` that `removable` allows out of their enclosures.
    void unenclose(save::model::EnclosureMap& map, save::model::Tile a, save::model::Tile b, std::function_ref<bool(save::model::Tile)> removable);

    /// What a kind of fence costs, a length at a time.
    struct FencePrice
    {
        units::Money build { };
        units::Money refund { }; ///< Paid back as a length comes down; negative
    };

    /// What going from enclosures `before` to `after` costs: the price of every length of fence put up, and
    /// the refund of every length taken down.
    [[nodiscard]] units::Money fence_cost(const save::model::EnclosureMap& before, const save::model::EnclosureMap& after, std::function_ref<FencePrice(std::string_view fence)> price);

    /// The enclosure all `span` tiles from `corner` are in; none when they are not all in the same one.
    [[nodiscard]] std::optional<i32> enclosure_under(const save::model::EnclosureMap& map, save::model::Tile corner, std::array<i32, 2> span) noexcept;

    /// Whether the fence on `tile` is straight panels, along one side or two opposite: the pieces that wear and
    /// break. Corners, ends and posts are sturdier.
    [[nodiscard]] bool panelled(const save::model::EnclosureMap& map, save::model::Tile tile);

    /// How worn fence piece `piece` of `map` (one enclosure_fences built) looks: its tile's wear for a panel, sound for
    /// the sturdier pieces.
    [[nodiscard]] save::model::FenceWear piece_wear(const save::model::EnclosureMap& map, const save::model::PlacedObject& piece);

    /// How many tiles enclosure `region` has; with none, how many are in no enclosure.
    [[nodiscard]] i32 enclosure_size(const save::model::EnclosureMap& map, std::optional<i32> region) noexcept;

} // namespace rct3::park
