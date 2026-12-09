// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/land_buying.hpp"

#include "core/types.hpp"

#include <utility>

namespace rct3::park
{

    LandBought buy_land(save::model::TerrainGrid* grid, std::span<const save::model::Tile> tiles, LandBuy what, units::Money price, std::optional<units::Money> cash)
    {
        const save::model::Ownership on_sale = what == LandBuy::Land ? save::model::Ownership::ForSale : save::model::Ownership::ForSaleRights;
        LandBought out;
        for (const save::model::Tile t : tiles)
        {
            if (!grid->contains(t.col, t.row))
                continue;
            save::model::TerrainCell& cell = grid->at(t.col, t.row);
            if (cell.ownership() != on_sale)
                continue;
            if (cash && *cash - out.spent < price)
            {
                out.short_of_cash = true;
                continue;
            }
            cell.flags = static_cast<u8>((cell.flags & ~std::to_underlying(save::model::TileFlag::ForSale)) | std::to_underlying(save::model::TileFlag::Owned));
            out.spent += price;
            ++out.tiles;
        }
        return out;
    }

} // namespace rct3::park
