// SPDX-License-Identifier: GPL-3.0-or-later
//
// Coaster designs saved by the two earlier games of the series: ".td4" files from the first (its base game, or
// its expansions' longer form) and ".td6" files from the second. Their layout is documented openly, for example
// by the RCT Tech Depot pages on TD4 and TD6 files and by OpenRCT2.
//
// The whole file is run-length packed, with a four-byte checksum after the packed bytes (not checked here: hand
// edited designs often carry a stale one). A packed control byte from 0 to 127 is followed by that many plus one
// bytes, copied as they are; a byte from 128 up is followed by one byte, repeated 257 less the control byte times.
//
// Unpacked, the first byte is the ride's type and byte 7 holds, from its third bit up, which form the file takes:
// 0 the first game's base form, 1 its expansions' form, 2 the second game's. Fields used here, by offset:
//  - 0x00 ride type, numbered as its own game numbers them; 0x01 (first game) its vehicle, by number.
//  - 0x06 operating mode.
//  - Ratings (tenths), trains and cars per train: 0x33-0x35 and 0x24-0x25 in the first game's forms, 0x5B-0x5D and
//    0x4C-0x4D in the second's.
//  - 0x74 (second game) its vehicle's object name, eight characters padded with spaces; 0x80 and 0x81 the tiles
//    the design covers across and along.
//  - The track: from 0x38 (first game, base form), 0xC4 (its expansions' form) or 0xA3 (second game), two bytes a
//    piece, the piece's type and its qualifier, until a type byte of 0xFF.
// In the qualifier the top bit marks a lift chain, the next a piece built upside down, the two after a colour
// scheme, and the low four bits a station's number (two bits) or a brake's or booster's speed.
//
// After the track the second game's form lists its entrances and exits (six bytes each, until a first byte of
// 0xFF) and then the scenery placed with the design (22 bytes each, until a first byte of 0xFF). Mazes store
// walls in place of track pieces and are not read; nor are flat rides, which store one piece for the whole ride.
#pragma once

#include "core/types.hpp"

#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace rct3::save
{

    /// Which game, and which form of its files, a design comes from.
    enum class OldGame : u8
    {
        First,          ///< The first game's base form
        FirstExpansion, ///< The first game's expansions' longer form
        Second,
    };

    /// One piece of an old design's track.
    struct OldPiece
    {
        u8 type = 0;      ///< Numbered as both earlier games number track pieces
        u8 qualifier = 0; ///< See the format notes above

        [[nodiscard]] constexpr bool chain() const noexcept
        {
            return (qualifier & 0x80) != 0;
        }
        /// A brake's or booster's speed, in the earlier games' units; a station's number on station pieces.
        [[nodiscard]] constexpr u8 low_bits() const noexcept
        {
            return qualifier & 0x0F;
        }
    };

    struct OldDesign
    {
        OldGame game = OldGame::Second;
        u8 ride_type = 0;
        u8 vehicle_number = 0; ///< First game: the vehicle, by number
        std::string vehicle;   ///< Second game: the vehicle's object name, without its padding
        u8 mode = 0;
        u8 trains = 0;
        u8 cars_per_train = 0;
        u8 excitement = 0; ///< Tenths
        u8 intensity = 0;
        u8 nausea = 0;
        u8 width = 0; ///< Second game: tiles the design covers across; 0 when not known
        u8 length = 0;
        std::vector<OldPiece> pieces;
        usize scenery = 0; ///< How many scenery items the design places with its ride
    };

    enum class OldDesignError : u8
    {
        BadPacking,  ///< The run-length packing runs past the end of the file
        TooShort,    ///< The unpacked bytes end before the field or piece they should hold
        UnknownForm, ///< Byte 7 names no form either game wrote
        Maze,        ///< A maze, which stores walls rather than track
        FlatRide,    ///< A flat ride, which stores one piece for the whole ride
        NoPieces,
    };

    [[nodiscard]] const char* to_string(OldDesignError e) noexcept;

    /// The bytes of a packed design file unpacked, without its checksum.
    [[nodiscard]] std::expected<std::vector<u8>, OldDesignError> unpack_old_design(std::span<const std::byte> file);

    /// Reads a packed ".td4" or ".td6" file.
    [[nodiscard]] std::expected<OldDesign, OldDesignError> read_old_design(std::span<const std::byte> file);

} // namespace rct3::save
