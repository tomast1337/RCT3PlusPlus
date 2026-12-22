// SPDX-License-Identifier: GPL-3.0-or-later
//
// The category every placeable item names in its description, telling what kind of thing it is. Only the
// values checked against the game's items have names here; the rest are kept as numbers.
#pragma once

#include "core/types.hpp"

#include <cstddef>
#include <cstdint>

namespace rct3::park
{

    enum class ItemCategory : u32
    {
        Tree = 0,
        Shrub = 2,
        Flowers = 3,
        PathLamp = 6, ///< Lamps and railings along a path's side
        Fence = 4,    ///< Fences and queue railings, along a tile's edges
        Wall = 5,     ///< Building walls, arches and drapes
        SmallScenery = 7,
        MediumScenery = 8,
        Animatronic = 10,
        SupportColumn = 12, ///< The middle of a support column; the next five are its other parts
        SupportCap = 17,    ///< The last of the support parts
        TrackPiece = 18,
        PathPiece = 19,
        ParkEntrance = 20,
        Leftover = 21,   ///< Litter, sick and animal food lying about
        GuestSpawn = 22, ///< Where guests walk in from
        Ride = 23,
        RideEntrance = 24,
        RideExit = 25,
        KeepClear = 26, ///< The fence kept clear round a ride
        Stall = 27,
        RideEvent = 28,
        Fireworks = 29,
        LitterBin = 30,
        Bench = 31,
        Sign = 32,
        PathFeature = 33, ///< Information points, speakers, fountains and the like
        Floor = 34,       ///< Building floors, which roof what is under them
        Roof = 35,
        WallCorner = 36,
        Effect = 44,         ///< Fire, mist and smoke
        EnclosureFence = 45, ///< A piece of an animal enclosure's fence
        EnclosureView = 46,  ///< A viewing window set in one
    };

    /// Whether the ground under an item of `category` may be levelled as it is placed: not under trees, track, or
    /// what stands by a path.
    [[nodiscard]] constexpr bool levels_ground(u32 category) noexcept
    {
        switch (static_cast<ItemCategory>(category))
        {
            case ItemCategory::Tree:
            case ItemCategory::PathLamp:
            case ItemCategory::TrackPiece:
            case ItemCategory::LitterBin:
            case ItemCategory::Bench:
            case ItemCategory::Sign:
            case ItemCategory::PathFeature:
                return false;
            default:
                return true;
        }
    }

    /// What a path feature (ItemCategory::PathFeature) is for, by the setting its item's data names.
    enum class PathFeature : u8
    {
        None,
        Vista,        ///< A view point, a photo point or an information point
        Speaker,      ///< A loudspeaker playing music
        PassportPost, ///< A stamp machine
        Fountain,     ///< Jumping fountains across the path
        WaterCannon,  ///< A cannon guests fire at those passing
    };

    /// Whether an item of `category` is a prop the player clicks on to look at by itself, rather than part of
    /// a path, a ride, the supports under them, or something lying about.
    [[nodiscard]] constexpr bool is_prop(u32 category) noexcept
    {
        const auto in = [&](ItemCategory low, ItemCategory high) { return category >= static_cast<u32>(low) && category <= static_cast<u32>(high); };
        return !in(ItemCategory::SupportColumn, ItemCategory::PathPiece) && !in(ItemCategory::Leftover, ItemCategory::Stall) && category != static_cast<u32>(ItemCategory::Effect);
    }

    /// The kinds of thing the graphics options give a detail level and a draw distance of their own, in the order
    /// the options list them.
    enum class DetailKind : u8
    {
        People,
        Animals,
        Vegetation,
        Fences,
        Buildings,
        Paths, ///< Path pieces and what stands on them: bins, benches, signs, lamps, litter
        Scenery,
        Supports,
        Track,
        Rides, ///< Rides with their entrances and exits
    };
    inline constexpr usize kDetailKinds = 10;

    /// The kind an item of `category` counts as for its detail level and draw distance. Our own grouping, by what
    /// each category holds; anything not named is scenery.
    [[nodiscard]] constexpr DetailKind detail_kind(u32 category) noexcept
    {
        using C = ItemCategory;
        if (category <= static_cast<u32>(C::Flowers)) // Trees to flowers, the unnamed one between too
            return DetailKind::Vegetation;
        switch (static_cast<C>(category))
        {
            case C::Fence:
            case C::KeepClear:
                return DetailKind::Fences;
            case C::Wall:
            case C::Floor:
            case C::Roof:
            case C::WallCorner:
            case C::Stall:
                return DetailKind::Buildings;
            case C::PathPiece:
            case C::Leftover:
            case C::LitterBin:
            case C::Bench:
            case C::Sign:
            case C::PathFeature:
                return DetailKind::Paths;
            case C::TrackPiece:
                return DetailKind::Track;
            case C::Ride:
            case C::RideEntrance:
            case C::RideExit:
            case C::RideEvent:
                return DetailKind::Rides;
            default:
                return category >= static_cast<u32>(C::SupportColumn) && category <= static_cast<u32>(C::SupportCap) ? DetailKind::Supports : DetailKind::Scenery;
        }
    }

} // namespace rct3::park
