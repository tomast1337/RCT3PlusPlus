// SPDX-License-Identifier: GPL-3.0-or-later
//
// Coaster designs of the two earlier games (save/old_design.hpp) built from this game's track pieces.
//
// Each old piece type is known here by its shape as the earlier games build it: the slope and bank it starts and
// ends with, how far it turns, and where it leaves off measured from where it starts (tiles ahead and to the side,
// and the height it climbs). A piece of the ride's own track that starts and ends the same way and leaves off at
// the same place, within a small margin, stands in for it. Where several do, the one that does the same job wins
// (a station for a station, brakes for brakes, a lift for a lift chain), then the plainer one. Pieces whose ride's
// track has nothing of their shape are left out.
//
// Old coaster types become the closest kind of tracked ride this game has, chosen by what each coaster is, with a
// few vehicles telling apart kinds that shared one type in the earlier games.
#pragma once

#include "core/types.hpp"
#include "park/track/pieces.hpp"
#include "park/track/rules.hpp"
#include "save/model/design.hpp"
#include "save/model/rides.hpp"
#include "save/model/world.hpp"
#include "save/old_design.hpp"

#include <filesystem>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace rct3::park::track
{

    /// Whether an old piece's shape is known here.
    enum class OldShapeKnown : u8
    {
        Yes,
        NoShape, ///< A piece of no coaster's track: a golf hole, a tower's section, a launched freefall's
    };

    /// The job an old piece does on its ride besides its shape, which picks among pieces of the same shape.
    enum class OldUse : u8
    {
        Plain,
        Station,
        Brakes,
        BlockBrake,
        Photo,
        Booster,
        Enclosed, ///< A covered piece, as a tunnel
        Lift,     ///< A lift of its own: a cable or tyres, or a curved chain lift
        Feature,  ///< Water splashes, rapids and the like: laid as the plain piece of its shape
    };

    /// One end of an old piece, in the steps of pieces.hpp.
    struct OldEnd
    {
        i8 slope = 0;
        i8 bank = 0;
    };

    struct OldShape
    {
        u8 type = 0;
        std::string_view name { }; ///< For reports, in English
        OldShapeKnown known = OldShapeKnown::Yes;
        OldEnd entry { };
        OldEnd exit { };
        i8 heading_in = 0; ///< 1 when it starts along a diagonal, an eighth right of its frame's ahead
        i8 turn = 0;       ///< Eighths of a turn from start to end, positive to the right
        i8 ahead = 0;      ///< Half tiles from where it starts to where it leaves off, ahead in its frame ...
        i8 right = 0;      ///< ... and to the right
        i16 rise = 0;      ///< From its start to its end, in the earlier games' units: 32 to a tile's width
        OldUse use = OldUse::Plain;
    };

    /// The shape of the old piece type `type`.
    [[nodiscard]] const OldShape& old_shape(u8 type) noexcept;

    /// Why an old piece is not built.
    enum class OldMiss : u8
    {
        NoShape,      ///< As OldShapeKnown::NoShape
        NoPiece,      ///< The ride's track has no piece that starts and ends the same way
        Misfit,       ///< The ride's track has such pieces, but none leaves off where this one does
        AfterUnknown, ///< It follows a NoShape piece, whose end is not known, so where it starts is not either
    };

    [[nodiscard]] const char* to_string(OldMiss miss) noexcept;

    struct OldPieceMiss
    {
        usize index = 0; ///< In the old design's track
        u8 type = 0;
        OldMiss why = OldMiss::NoPiece;
    };

    /// An old design's track in this game's pieces.
    struct ImportedTrack
    {
        /// Laid from the first piece on, as a saved design's track holds them, up to the first piece that could not
        /// be built: only a whole run of pieces from the start can be laid.
        std::vector<save::model::TrackPiece> pieces;
        /// Every old piece not built, the whole track looked over: past one, the next are matched as if it had been.
        std::vector<OldPieceMiss> missed;
        usize matched = 0;     ///< Old pieces with a counterpart, all along the track
        usize stand_ins = 0;   ///< Of those, Feature pieces laid as plain pieces of their shape
        usize lost_chains = 0; ///< Of those, chain lift pieces matched by a piece with no chain
        bool closed = false;   ///< Every piece laid, and the last ends where the first starts
    };

    /// `old` built from `catalogue`, the pieces of a ride of `rules`, as shape_for_ride shaped them, laid from tile 0,
    /// 0 on level ground of `grid`'s tile size.
    [[nodiscard]] ImportedTrack import_old_track(std::span<const save::OldPiece> old, const PieceCatalogue* catalogue, const TrackRules* rules, const save::model::TerrainGrid* grid);

    /// The kind of tracked ride (its symbol without the tag, as the build lists name it) an old design becomes;
    /// none for a type with no counterpart here.
    [[nodiscard]] std::optional<std::string_view> old_ride_kind(const save::OldDesign* design) noexcept;

    /// Whether `file` is named as the earlier games name their designs (".td4", ".td6", in any case).
    [[nodiscard]] bool old_design_file(const std::filesystem::path* file);

    /// A summary of `design` for a list of designs, for the ride kind old_ride_kind gives it: its ratings and its
    /// size, without a picture or a price (neither is known before its track is built).
    [[nodiscard]] save::model::DesignSummary old_design_summary(const save::OldDesign* design, std::string_view kind);

} // namespace rct3::park::track
