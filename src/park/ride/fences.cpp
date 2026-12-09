// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/ride/fences.hpp"

#include "core/types.hpp"
#include "park/object/placement.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>

namespace rct3::park::ride
{

    namespace
    {

        using save::model::Tile;

        /// The fence a ride is drawn with, and its colours.
        struct FenceLook
        {
            const std::string* symbol = nullptr;
            const std::string* overlay = nullptr;
            std::array<i32, 3> colours { };
        };

        Tile tile_of(const save::model::PlacementSpot* spot)
        {
            return { spot->col, spot->row };
        }

        class Builder
        {
        public:
            Builder(const FenceLook* look, u64 last_id)
                : look_(*look)
                , last_id_(last_id)
            {
            }

            /// A panel on the edge of `tile` that `turn` points its outward side at.
            void add(Tile tile, ModelTurn turn, i32 height)
            {
                save::model::PlacedObject& o = pieces_.emplace_back();
                o.id = ++last_id_;
                o.owner_ref = o.id;
                o.fixture = true;
                o.symbol = *look_.symbol;
                o.overlay = *look_.overlay;
                o.col = tile.col;
                o.row = tile.row;
                o.rotation = turn.value;
                o.colours = look_.colours;
                o.base_height = height;
                o.force_absolute_height = true; // Level at the fenced thing's height, not following the ground
            }

            [[nodiscard]] std::vector<save::model::PlacedObject> take()
            {
                return std::move(pieces_);
            }

        private:
            const FenceLook& look_;
            u64 last_id_;
            std::vector<save::model::PlacedObject> pieces_;
        };

        /// The panels round a flat ride's or a ride's base's footprint. Squares count along the model's own X and Z; `gaps` are the
        /// tiles a panel must not shut off.
        void fence_footprint(Builder* out, const save::model::PlacementSpot* spot, const object::ObjectModel* item, std::array<std::optional<Tile>, 2> gaps)
        {
            const auto [xs, zs] = item->squares;
            const bool outline = !item->fence_outline.empty();
            const auto inside = [&](i32 x, i32 z) {
                if (x < 0 || z < 0 || x >= xs || z >= zs)
                    return false;
                return !outline || item->fence_outline[static_cast<usize>(z) * static_cast<usize>(xs) + static_cast<usize>(x)];
            };

            save::model::PlacedObject placed;
            placed.col = spot->col;
            placed.row = spot->row;
            placed.rotation = spot->direction;
            for (i32 z = 0; z < zs; ++z)
            {
                for (i32 x = 0; x < xs; ++x)
                {
                    if (!inside(x, z))
                        continue;
                    const Tile tile = object::square_tile(&placed, item->squares, x, z);

                    // Each side of the square, as the step to the neighbouring square and the quarter turns from
                    // the model's turn to the edge's. A rectangle is fenced on its rim only (both sides of one a
                    // single square across); an outline wherever the neighbour is outside it.
                    struct SquareSide
                    {
                        i32 dx, dz;
                        i32 turns;
                    };
                    static constexpr std::array<SquareSide, 4> kSquareSides { SquareSide { -1, 0, 0 }, SquareSide { 0, 1, 1 }, SquareSide { 1, 0, 2 }, SquareSide { 0, -1, 3 } };
                    for (const SquareSide& side : kSquareSides)
                    {
                        if (inside(x + side.dx, z + side.dz))
                            continue;
                        const ModelTurn turn = ModelTurn::from(spot->direction).turned(side.turns);
                        const Tile beyond = object::faced_side(turn).beyond(tile);
                        if (beyond == gaps[0] || beyond == gaps[1])
                            continue;
                        out->add(tile, turn, spot->height);
                    }
                }
            }
        }

    } // namespace

    std::vector<save::model::PlacedObject> ride_fences(const save::model::Ride* ride, const ModelOf& model_of, u64 last_id)
    {
        if (ride->kind == save::model::RideKind::Special || ride->kind == save::model::RideKind::Gallery)
            return { };
        FenceLook look;
        if (!ride->override_fence_symbol.empty())
        {
            look.symbol = &ride->override_fence_symbol;
            look.overlay = &ride->override_fence_overlay;
        }
        else if (!ride->fence_symbol.empty())
        {
            look.symbol = &ride->fence_symbol;
            look.overlay = &ride->fence_overlay;
        }
        else
            return { };
        look.colours = { ride->fence_colours[0], ride->fence_colours[1], ride->fence_colours[2] };

        Builder out(&look, last_id);
        // Only the first station's entrance and exit open a gap in the ring.
        std::array<std::optional<Tile>, 2> gaps;
        if (!ride->stations.empty())
        {
            const save::model::Station& first = ride->stations.front();
            if (first.entrance_spot)
                gaps[0] = tile_of(&*first.entrance_spot);
            if (first.exit_spot)
                gaps[1] = tile_of(&*first.exit_spot);
        }
        if (ride->kind == save::model::RideKind::Flat && ride->base.spot)
        {
            if (const object::ObjectModel* item = model_of(ride->base.spot->object); item && !item->water_only)
                fence_footprint(&out, &*ride->base.spot, item, gaps);
        }
        if (ride->track)
        {
            for (const save::model::TrackPiece& piece : ride->track->pieces)
            {
                if (const object::ObjectModel* item = piece.scenery != 0 ? model_of(piece.scenery) : nullptr; item && item->fenced_round)
                {
                    const save::model::PlacementSpot spot { piece.scenery, piece.tile_x, piece.tile_z, piece.height, piece.direction };
                    fence_footprint(&out, &spot, item, gaps);
                }
            }
        }
        for (const save::model::Station& station : ride->stations)
        {
            for (const auto& spot : { station.entrance_spot, station.exit_spot })
            {
                if (!spot)
                    continue;
                const ModelTurn facing = ModelTurn::from(spot->direction);
                for (const ModelTurn side : { facing.turned(-1), facing.turned(1) })
                    out.add(tile_of(&*spot), side, spot->height);
            }
        }
        return out.take();
    }

} // namespace rct3::park::ride
