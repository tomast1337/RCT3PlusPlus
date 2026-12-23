// SPDX-License-Identifier: GPL-3.0-or-later
#include "config/option_effects.hpp"

#include "core/types.hpp"

#include <doctest/doctest.h>

using namespace rct3::config;
using namespace rct3::config::game;

TEST_CASE("the options nothing reads yet are the ones not acted on")
{
    const auto inert = inert_options();
    CHECK(inert.count() + acted_on_options().size() == kGameOptionCount);
    CHECK_FALSE(inert.test(static_cast<usize>(GameOption::Fullscreen)));
    CHECK_FALSE(inert.test(static_cast<usize>(GameOption::MusicVolume)));
    CHECK_FALSE(inert.test(static_cast<usize>(GameOption::Refraction)));
    CHECK_FALSE(inert.test(static_cast<usize>(GameOption::AnimalDetail)));
    CHECK_FALSE(inert.test(static_cast<usize>(GameOption::Bloom)));
    CHECK_FALSE(inert.test(static_cast<usize>(GameOption::LaserOcclusion)));
    CHECK_FALSE(inert.test(static_cast<usize>(GameOption::ImposterDistance)));
    CHECK(inert.test(static_cast<usize>(GameOption::CompressTextures)));
}
