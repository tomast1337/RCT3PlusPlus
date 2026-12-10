// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/asset_index.hpp"

#include <doctest/doctest.h>

using namespace rct3::park;

TEST_CASE("a symbol in one file is found from anywhere")
{
    AssetIndex index;
    index.add("Bench:sid", "Things/Seats/Seats");
    CHECK(index.find("Bench:sid", "Elsewhere/Other") == "Things/Seats/Seats");
    CHECK_FALSE(index.find("Bench:svd", "Things/Seats/Seats"));
    CHECK_FALSE(index.find("Table:sid", "Things/Seats/Seats"));
    CHECK(index.symbol_count() == 1);
}

TEST_CASE("of several files with a symbol, the nearest wins")
{
    AssetIndex index;
    index.add("Rail:shs", "Rides/Track2/Track2");
    index.add("Rail:shs", "Rides/Track1/Track1");
    index.add("Rail:shs", "Rides/Track3/Parts/Rails");
    CHECK(index.find("Rail:shs", "Rides/Track3/Track3") == "Rides/Track3/Parts/Rails");
    CHECK(index.find("Rail:shs", "Rides/Track2/Track2") == "Rides/Track2/Track2");
    // Equally near: always the same one.
    CHECK(index.find("Rail:shs", "Other/Thing") == "Rides/Track1/Track1");
    // Hints come with either slash and in any case.
    CHECK(index.find("Rail:shs", "rides\\track2\\Track2") == "Rides/Track2/Track2");
}

TEST_CASE("of several files with a symbol, one inside the folder asked for wins")
{
    AssetIndex index;
    index.add("Post1m:svd", "Props/Golf/Post1m");
    index.add("Post1m:svd", "Props/Pier/Post1m");
    index.add("Post1m:svd", "Props/PierSmall/Post1m");
    CHECK(index.find("Post1m:svd", "Props/Main") == "Props/Golf/Post1m");
    CHECK(index.find("Post1m:svd", "Props/Main", "Props/pier/") == "Props/Pier/Post1m");
    // None inside it: the nearest as ever, not the one sharing most of the folder's name.
    CHECK(index.find("Post1m:svd", "Props/Main", "Props/Pi/") == "Props/Golf/Post1m");
}

TEST_CASE("an overlay hint is matched to the files")
{
    AssetIndex index;
    index.add("Bench:sid", "Things/Seats/Seats");
    CHECK(index.overlay("things\\SEATS\\seats") == "Things/Seats/Seats");
    CHECK_FALSE(index.overlay("Things/Seats/Missing"));
    CHECK(index.file("Things/Seats/Seats") == std::filesystem::path("Things/Seats/Seats.common.ovl"));
}

TEST_CASE("a reference names an overlay from the referring overlay's folder")
{
    CHECK(referenced_overlay("Props/Posts", "..\\Shared\\Paint\\p1") == "Shared/Paint/p1");
    CHECK(referenced_overlay("Props/Posts", "Near") == "Props/Near");
    CHECK(referenced_overlay("Props/Deep/Posts", "./../Other/./x") == "Props/Other/x");
    CHECK_FALSE(referenced_overlay("Props/Posts", "..\\..\\Outside"));
    CHECK_FALSE(referenced_overlay("Props/Posts", ""));
}

TEST_CASE("referenced overlays that are not indexed are missing")
{
    AssetIndex index;
    CHECK(index.missing_references().empty());
    const std::filesystem::path missing_file = "Nowhere/None.common.ovl";
    CHECK_FALSE(index.add_file(&missing_file));
}

TEST_CASE("a symbol is found whatever its case")
{
    AssetIndex index;
    index.add("Ramp_Left:svd", "Things/Ramps/Ramp_left");
    CHECK(index.find("Ramp_left:svd", "Things/Ramps/Stub") == "Things/Ramps/Ramp_left");
    CHECK(index.find("RAMP_LEFT:SVD", "Elsewhere") == "Things/Ramps/Ramp_left");
    index.add("ramp_left:svd", "Other/Ramps/Ramp_left");
    CHECK(index.symbol_count() == 1);
    CHECK(index.find("Ramp_Left:svd", "Other/Ramps/Stub") == "Other/Ramps/Ramp_left");
}
