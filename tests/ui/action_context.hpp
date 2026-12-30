// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the tests' actions work on: the tests are the program that owns their action tables (ui/actions.hpp).
#pragma once

#include "core/types.hpp"

namespace rct3::ui
{

    struct ActionContext
    {
        i32 runs = 0;
    };

} // namespace rct3::ui
