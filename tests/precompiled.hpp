// SPDX-License-Identifier: GPL-3.0-or-later
//
// Parsed once per build mode into a precompiled header that nob loads into every test but the runner, which
// defines doctest's implementation macro before its include. Only doctest and standard headers: a test still
// includes what it uses itself.
#pragma once

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <filesystem>
#include <format>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>
