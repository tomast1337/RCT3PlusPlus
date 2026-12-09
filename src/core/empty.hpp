// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace rct3::core
{

    /// An empty `T` that lives for the whole run, for a pointer parameter whose caller has nothing to pass.
    template<typename T> inline const T kEmpty { };

} // namespace rct3::core
