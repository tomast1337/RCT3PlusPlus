// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/park/billboards.hpp"

#include "core/types.hpp"

#include <algorithm>

namespace rct3::simulation::park
{

    units::Money run_billboards(std::span<save::model::PlacedObject* const> boards, f32 elapsed, i64 month)
    {
        i64 earned = 0;
        for (save::model::PlacedObject* board : boards)
        {
            board->advert_time += elapsed;
            if (board->advert_time <= kBillboardPayEvery)
                continue;
            board->advert_time = 0;
            earned -= std::clamp(kBillboardMonthMost.value + month + earned, i64 { 0 }, kBillboardPay.value);
        }
        return units::Money { earned };
    }

} // namespace rct3::simulation::park
