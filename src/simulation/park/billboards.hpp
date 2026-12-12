// SPDX-License-Identifier: GPL-3.0-or-later
//
// Billboards: each one standing in the park earns it a little now and then for the advert it shows, whichever advert
// that is, up to a most a month for all of them together. The money comes in on the ledger's billboards line.
#pragma once

#include "core/types.hpp"
#include "save/model/world.hpp"
#include "units/units.hpp"

#include <span>

namespace rct3::simulation::park
{

    /// Calendar units a billboard stands between one payment and the next.
    inline constexpr f32 kBillboardPayEvery = 60;
    /// What a billboard earns each time.
    inline constexpr units::Money kBillboardPay { 200 };
    /// The most the park's billboards earn together in a month.
    inline constexpr units::Money kBillboardMonthMost { 15000 };

    /// Moves the advert clocks of `boards` on by `elapsed` calendar units. One whose clock passes kBillboardPayEvery
    /// starts it again and earns kBillboardPay, cut short so the month's billboard income stays within
    /// kBillboardMonthMost: `month` is the income so far, as the ledger keeps it (negative). Returns what they
    /// earned, negative as the ledger books income.
    [[nodiscard]] units::Money run_billboards(std::span<save::model::PlacedObject* const> boards, f32 elapsed, i64 month);

} // namespace rct3::simulation::park
