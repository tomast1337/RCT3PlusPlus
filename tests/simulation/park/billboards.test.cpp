// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/park/billboards.hpp"

#include "core/types.hpp"

#include <array>
#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::simulation::park;

TEST_CASE("billboards earn each time their clock passes the pay time, within the month's most")
{
    std::array<save::model::PlacedObject, 3> placed { { { .advert_time = 59.5f }, { .advert_time = 10.0f }, { .advert_time = 60.0f } } };
    const std::array boards { &placed[0], &placed[1], &placed[2] };
    // Two pass the pay time and start again; the third waits on.
    CHECK(run_billboards(boards, 1.0f, 0) == units::Money { -2 * kBillboardPay.value });
    CHECK(placed[0].advert_time == 0.0f);
    CHECK(placed[1].advert_time == 11.0f);
    CHECK(placed[2].advert_time == 0.0f);
    // Near the month's most, the second earns only what is left, the third nothing, though both start again.
    placed = { { { .advert_time = 60.0f }, { .advert_time = 60.0f }, { .advert_time = 60.0f } } };
    CHECK(run_billboards(boards, 1.0f, -kBillboardMonthMost.value + 250) == units::Money { -250 });
    CHECK(placed[2].advert_time == 0.0f);
    CHECK(run_billboards(boards, 1.0f, 0) == units::Money { });
}
