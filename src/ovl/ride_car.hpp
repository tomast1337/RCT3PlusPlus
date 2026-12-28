// SPDX-License-Identifier: GPL-3.0-or-later
//
// Ride cars: one kind of vehicle of a tracked ride, such as a coaster car or a log. Ride trains put cars
// together.
#pragma once

#include "core/types.hpp"
#include "ovl/item_record.hpp"
#include "ovl/overlay.hpp"
#include "units/units.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace rct3::ovl
{

    /// How a pool slide's car rides its trough or tube: swung up the wall in a turn, out of an open trough it may go over the rim.
    struct TroughRide
    {
        f32 damping = 0;   ///< Per second, how fast its swing dies down
        f32 centring = 0;  ///< Per second, how fast it is drawn back to the trough's middle
        f32 friction = 0;  ///< Of the car on the wall, held back as it swings by this much of the weight pressing it there
        f32 pull = 0;      ///< Of a turn's pull, the share that swings it up the wall
        bool open = false; ///< Its trough is open: swung out past the rails, it flies out. A tube's car never does
    };

    /// How a part of a car moves on the car: the word at byte 24 of its block (see RideCar::moves).
    enum class PartMotion : u32
    {
        Swings = 1,         ///< Swings both forward and back and side to side
        SwingsForward = 2,  ///< Forward and back only, about the car's right
        SwingsSideways = 3, ///< Side to side only, about the car's forward
        Spins = 4,          ///< Round the car's up
    };

    /// How a part of a car swings or spins on it, from its block of the record.
    struct PartMoves
    {
        PartMotion motion = PartMotion::Swings;
        units::PerSecond damping { };               ///< How fast its motion dies down
        units::PerSecond centring { };              ///< How fast it is drawn back to rest
        std::optional<units::TurnRate> fastest { }; ///< The fastest it turns, where it is held to one
        units::Share pull { };                      ///< Of the car's speeding up and slowing, the share it feels
        f32 spring = 0;                             ///< How hard it is pulled back to rest, the further the harder
        f32 friction = 0;                           ///< Of the weight on its bearing, the share holding it back as it turns
        /// The furthest it turns from rest, where it is held to that; 0 keeps it at rest
        std::optional<units::Radians> furthest { };
        units::Mass weight { };     ///< Its own
        units::Share gravity { 1 }; ///< Of gravity, the share that turns it: all of it but in some later cars
    };

    struct RideCar
    {
        std::string_view name;         ///< Name string stored in the item. Empty in some version 4 and 5 files.
        std::string_view display_name; ///< English name string stored next to it
        /// How riders sit in the car, in its low byte, the same for cars of one kind of ride: as the cars'
        /// shapes show, 0 in stand-up coaster cars, 3 in lie-down ones, 4 on bikes, 11 behind a lap bar, 13
        /// with feet dangling under inverted cars (see park::person::rider_motions). 35 leaves it to the ride. Higher
        /// bits are set in some later cars; their meaning is unconfirmed.
        u32 kind = 0;
        std::string_view visual; ///< "svd" item that draws the car
        f32 mass = 0;            ///< Kilograms, empty, its body's (byte 16) and its moving parts' together: 40 a body slide's mat, 300 a raft blasted up by jets
        /// "svd" item of the part of the car that spins or swings on it, such as a spinning tub or a hanging
        /// seat; empty when the car is one piece. The two line up where each has a bone named "pivot".
        std::string_view part;
        /// "svd" item of the second moving part, at byte 216 of version 4 and 5 records; empty where it has none.
        std::string_view second_part;
        /// How its moving parts move, nothing where it has none: the first from the block at byte 20 (`part` the
        /// item that draws it), the second from the same fields in the block at byte 216 of version 4 and 5 records.
        /// Each block holds the part's "svd" reference, its motion, its weight (`mass` for the first), damping and
        /// centring a second, its fastest turn in radians a second (-1 none), pull share, spring, friction, and its
        /// furthest turn in radians (-1 none). A car with no moving part holds 0 for its motion. Some cars name a
        /// motion and no item: the whole car moves.
        std::array<std::optional<PartMoves>, 2> moves { };
        /// Of a car whose part spins, the ways round it may stop at a station, evenly spaced round from facing ahead:
        /// the word at byte 260 in later cars (byte 9 of the record 2 or more), one in earlier ones.
        u32 spin_stops = 1;
        /// Its spinning part slows to a stop at a station wherever it faces, rather than turning to one of its stops,
        /// as a rapids ride's raft that spins whole does: the word at byte 60 is not 0.
        bool spin_settles = false;
        /// Its spinning part is held from spinning on a lift chain: the word at byte 60 is not 0 in earlier cars, bit
        /// 0x10 of the word at byte 272 is set in later ones.
        bool spin_held_on_chains = false;
        /// Its swinging part only hangs on a lift chain, on brakes and at a station, unswung by the car's motion: bit
        /// 0x20 of the word at byte 272, in later cars.
        bool swing_held_at_stops = false;
        /// "svd" items of the wheels: front right, front left, rear right, rear left; empty where it has none.
        std::array<std::string_view, 4> wheels;
        /// By wheel, whether its piece is drawn turned half round about the car's up, as where one side's wheel
        /// piece also serves the other side (the word after each wheel's reference is not 0).
        std::array<bool, 4> wheels_turned { };
        /// "svd" items of the front and rear axles, which may carry the wheels; empty where it has none.
        std::array<std::string_view, 2> axles;
        /// Of the visual's animations, by number, the ones a rowing boat rows by: straight on with both oars,
        /// turning to its left and turning to its right (as the car's model has its +X to its right). None where
        /// it has none, as in every car but rowing boats.
        std::array<std::optional<i32>, 3> rowing { };
        /// Of the visual's animations, by number, the ones its cars stop at a station by: doors opening, restraints
        /// opening, restraints closing and doors closing. None where it has none: a car without doors or restraints
        /// lets its riders off at once.
        std::array<std::optional<i32>, 4> station_motions { };
        /// Every reference in the record, in file order. Besides the visual it holds further "svd" items for
        /// parts of the car, such as seats and wheels.
        std::vector<ItemReference> references;
        /// The whole record: 240 bytes in version 1 files, 292 in version 4 and 336 in version 5. Starting at
        /// byte 16 it is mostly single-precision numbers and -1 markers. Their meanings are unconfirmed.
        std::span<const std::byte> record;
        /// Of a car that rides an open trough and can fly out of it (bit 0x200 of the word at byte 272, set in the
        /// pool slides' cars and the dinghy slide's), its swing in it; nothing for every other car.
        std::optional<TroughRide> trough;
    };

    struct RideCarItem
    {
        std::string_view name;      ///< Symbol name without the tag
        std::optional<RideCar> car; ///< Nothing when the record does not fit its block
    };

    /// Ride cars of one part of an overlay: pointer symbols tagged "ric". Views in the result point into the
    /// overlay's bytes.
    [[nodiscard]] std::vector<RideCarItem> read_ride_cars(const Overlay* overlay, const Part* part);

} // namespace rct3::ovl
