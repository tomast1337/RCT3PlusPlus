// SPDX-License-Identifier: GPL-3.0-or-later
#include "save/old_design.hpp"

#include "core/types.hpp"

#include <string_view>

namespace rct3::save
{

    namespace
    {

        constexpr usize kChecksum = 4;
        /// The longest unpacked design either game writes is under 25,000 bytes; a bound on what a file may claim.
        constexpr usize kLargestUnpacked = 32 * 1024;
        constexpr u8 kEnd = 0xFF; ///< Ends the track, the doors and the scenery
        /// Both earlier games number a maze 20; a maze stores walls in place of track.
        constexpr u8 kMazeType = 20;
        constexpr usize kDoorBytes = 6;
        constexpr usize kSceneryBytes = 22;
        constexpr usize kVehicleName = 8;

        /// Where each form keeps the fields read here.
        struct FormOffsets
        {
            usize trains = 0;
            usize ratings = 0; ///< Excitement, intensity and nausea, one byte each
            usize pieces = 0;
        };
        constexpr FormOffsets kFirstBase { .trains = 0x24, .ratings = 0x33, .pieces = 0x38 };
        constexpr FormOffsets kFirstExpansion { .trains = 0x24, .ratings = 0x33, .pieces = 0xC4 };
        constexpr FormOffsets kSecond { .trains = 0x4C, .ratings = 0x5B, .pieces = 0xA3 };
        constexpr usize kVehicleOffset = 0x74;
        constexpr usize kSizeOffset = 0x80;

    } // namespace

    const char* to_string(OldDesignError e) noexcept
    {
        switch (e)
        {
            case OldDesignError::BadPacking:
                return "its packing runs past the end of the file";
            case OldDesignError::TooShort:
                return "it ends early";
            case OldDesignError::UnknownForm:
                return "not a design either earlier game wrote";
            case OldDesignError::Maze:
                return "a maze, which has no track";
            case OldDesignError::FlatRide:
                return "a flat ride, which has no track";
            case OldDesignError::NoPieces:
                return "it has no track pieces";
        }
        return "unknown";
    }

    std::expected<std::vector<u8>, OldDesignError> unpack_old_design(std::span<const std::byte> file)
    {
        if (file.size() <= kChecksum)
            return std::unexpected(OldDesignError::TooShort);
        const std::span<const std::byte> packed = file.first(file.size() - kChecksum);
        std::vector<u8> out;
        for (usize i = 0; i < packed.size();)
        {
            const u8 control = std::to_integer<u8>(packed[i++]);
            if ((control & 0x80) != 0)
            {
                if (i >= packed.size())
                    return std::unexpected(OldDesignError::BadPacking);
                const usize count = 257u - control;
                out.insert(out.end(), count, std::to_integer<u8>(packed[i++]));
            }
            else
            {
                const usize count = usize { control } + 1;
                if (count > packed.size() - i)
                    return std::unexpected(OldDesignError::BadPacking);
                for (usize k = 0; k < count; ++k)
                    out.push_back(std::to_integer<u8>(packed[i + k]));
                i += count;
            }
            if (out.size() > kLargestUnpacked)
                return std::unexpected(OldDesignError::BadPacking);
        }
        return out;
    }

    std::expected<OldDesign, OldDesignError> read_old_design(std::span<const std::byte> file)
    {
        const auto unpacked = unpack_old_design(file);
        if (!unpacked)
            return std::unexpected(unpacked.error());
        const std::vector<u8>& d = *unpacked;
        constexpr usize kFormByte = 7;
        if (d.size() <= kFormByte)
            return std::unexpected(OldDesignError::TooShort);

        // 1. The form, and the header fields it keeps.
        OldDesign design;
        FormOffsets at;
        switch (d[kFormByte] >> 2)
        {
            case 0:
                design.game = OldGame::First;
                at = kFirstBase;
                break;
            case 1:
                design.game = OldGame::FirstExpansion;
                at = kFirstExpansion;
                break;
            case 2:
                design.game = OldGame::Second;
                at = kSecond;
                break;
            default:
                return std::unexpected(OldDesignError::UnknownForm);
        }
        if (d.size() < at.pieces || (design.game == OldGame::Second && d.size() < kSizeOffset + 2))
            return std::unexpected(OldDesignError::TooShort);
        design.ride_type = d[0];
        if (design.ride_type == kMazeType)
            return std::unexpected(OldDesignError::Maze);
        design.mode = d[6];
        design.trains = d[at.trains];
        design.cars_per_train = d[at.trains + 1];
        design.excitement = d[at.ratings];
        design.intensity = d[at.ratings + 1];
        design.nausea = d[at.ratings + 2];
        if (design.game == OldGame::Second)
        {
            const std::string_view name(reinterpret_cast<const char*>(d.data() + kVehicleOffset), kVehicleName);
            design.vehicle = std::string(name.substr(0, name.find_last_not_of(' ') + 1));
            design.width = d[kSizeOffset];
            design.length = d[kSizeOffset + 1];
        }
        else
            design.vehicle_number = d[1];

        // 2. The track, two bytes a piece up to its end marker.
        usize i = at.pieces;
        for (; i < d.size() && d[i] != kEnd; i += 2)
        {
            if (i + 1 >= d.size())
                return std::unexpected(OldDesignError::TooShort);
            design.pieces.push_back({ .type = d[i], .qualifier = d[i + 1] });
        }
        if (i >= d.size())
            return std::unexpected(OldDesignError::TooShort);
        if (design.pieces.empty())
            return std::unexpected(OldDesignError::NoPieces);
        if (design.pieces.size() == 1)
            return std::unexpected(OldDesignError::FlatRide);
        ++i;

        // 3. The second game's doors, then its scenery, counted to tell the player it is left out. A file cut short
        // here still has its whole track.
        if (design.game == OldGame::Second)
        {
            while (i < d.size() && d[i] != kEnd)
                i += kDoorBytes;
            ++i;
            while (i < d.size() && d[i] != kEnd && kSceneryBytes <= d.size() - i)
            {
                ++design.scenery;
                i += kSceneryBytes;
            }
        }
        return design;
    }

} // namespace rct3::save
