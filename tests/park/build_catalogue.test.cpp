// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/build_catalogue.hpp"

#include "../ovl/record_file.hpp"
#include "core/types.hpp"

#include <doctest/doctest.h>

using namespace rct3::park;

TEST_CASE("rides go in the list of their attraction kind")
{
    CHECK(ride_list(0) == BuildList::TransportRides);
    CHECK(ride_list(21) == BuildList::TransportRides);
    CHECK(ride_list(1) == BuildList::GentleRides);
    CHECK(ride_list(2) == BuildList::WaterRides);
    for (const u32 coaster : { 3u, 15u, 16u, 17u })
        CHECK(ride_list(coaster) == BuildList::Coasters);
    CHECK(ride_list(4) == BuildList::ThrillRides);
    CHECK(ride_list(5) == BuildList::OtherRides);
    CHECK(ride_list(6) == BuildList::JuniorRides);
    CHECK(ride_list(19) == BuildList::PoolRides);
    for (const u32 none : { 7u, 10u, 14u, 18u, 20u, 22u })
        CHECK_FALSE(ride_list(none).has_value());
}

TEST_CASE("shops go in the list of their attraction kind")
{
    CHECK(shop_list(7) == BuildList::FoodShops);
    CHECK(shop_list(8) == BuildList::DrinkShops);
    CHECK(shop_list(9) == BuildList::Stalls);
    for (const u32 facility : { 11u, 12u, 13u, 14u })
        CHECK(shop_list(facility) == BuildList::Facilities);
    CHECK_FALSE(shop_list(10).has_value());
    CHECK_FALSE(shop_list(3).has_value());
}

TEST_CASE("scenery goes in the list of its category")
{
    CHECK(scenery_list(2) == BuildList::Trees);
    CHECK(scenery_list(4) == BuildList::Fences);
    CHECK(scenery_list(35) == BuildList::Walls);
    CHECK(scenery_list(31) == BuildList::PathExtras);
    CHECK(scenery_list(44) == BuildList::Props);
    CHECK(scenery_list(22) == BuildList::ParkEntrances);
    CHECK(scenery_list(28) == BuildList::RideEvents);
    CHECK(scenery_list(41) == BuildList::Fireworks);
    CHECK(scenery_list(43) == BuildList::GroundSurfaces);
    CHECK(scenery_list(24) == BuildList::RideDoors); // Entrances and exits, in no menu
    CHECK(scenery_list(25) == BuildList::RideDoors);
    for (const u32 none : { 11u, 18u, 23u, 27u, 39u })
        CHECK_FALSE(scenery_list(none).has_value());
}

TEST_CASE("a stall is offered in its shop list")
{
    using namespace rct3::test;
    Pool pool;
    pool.add("Fizz:sta");
    pool.add("FizzName:txt");
    pool.add("FizzIcon:gsi");
    std::vector<std::byte> bytes;
    put(&bytes, { 8, 0, 0, 0 });
    bytes.resize(0x30, std::byte { 0 });
    const auto overlay = make_record_overlay(1, &pool, "Fizz:sta", bytes, { { 4, "FizzName:txt" }, { 0xC, "FizzIcon:gsi" } });
    std::vector<BuildItem> items;
    add_build_items(&overlay, "Style/Made/Style", &items);
    REQUIRE(items.size() == 1);
    CHECK(items[0].list == BuildList::DrinkShops);
    CHECK(items[0].kind == BuildKind::Shop);
    CHECK(items[0].symbol == "Fizz");
    CHECK(items[0].overlay == "Style/Made/Style");
    CHECK(items[0].name_text == "FizzName");
    CHECK(items[0].icon == "FizzIcon");
    CHECK(items[0].scenery == "Fizz"); // It names none, so the one of its own name
}

TEST_CASE("a park offers what it made available and invented")
{
    rct3::save::model::RequiredContent content;
    const auto entry = [](std::string stem, std::string symbol, bool available, bool invented, bool hidden) {
        rct3::save::model::AssetRequirement r;
        r.overlay_stem = std::move(stem);
        r.symbol = std::move(symbol);
        r.available = available;
        r.invented = invented;
        r.hidden = hidden;
        return r;
    };
    content.entries = { entry("Style/Made/style", "Fizz", true, true, false), entry("Style/Made/style", "Later", true, false, false), entry("Style/Made/style", "Gone", true, true, true) };
    const BuildOffer offer(&content);
    CHECK(offer.known());
    const auto item = [](std::string symbol) {
        BuildItem i;
        i.overlay = "Style/Made/Style";
        i.symbol = std::move(symbol);
        return i;
    };
    const auto build_item = item("Fizz");
    CHECK(offer.offers(&build_item));
    const auto build_item_2 = item("fizz");
    CHECK(offer.offers(&build_item_2));
    const auto build_item_3 = item("Later");
    CHECK_FALSE(offer.offers(&build_item_3));
    const auto build_item_4 = item("Gone");
    CHECK_FALSE(offer.offers(&build_item_4));
    const auto build_item_5 = item("Later");
    const auto build_item_7 = item("Unlisted");
    CHECK(offer.offers(&build_item_7));                             // Added later, as the expansions' items are to older parks
    CHECK(offer.state(&build_item_5) == BuildOffer::State::Hidden); // Only attractions are invented

    const BuildOffer open;
    CHECK_FALSE(open.known());
    const auto build_item_6 = item("Unlisted");
    CHECK(open.offers(&build_item_6));
}

TEST_CASE("an attraction made available but not invented is locked, and an entry listed twice takes the most")
{
    rct3::save::model::RequiredContent content;
    const auto entry = [](std::string symbol, bool invented, bool hidden) {
        rct3::save::model::AssetRequirement r;
        r.kind = rct3::save::model::AssetKind::Attraction;
        r.overlay_stem = "Style/Made/style";
        r.symbol = std::move(symbol);
        r.available = true;
        r.invented = invented;
        r.hidden = hidden;
        return r;
    };
    content.entries = { entry("Later", false, false), entry("Secret", false, true), entry("Twice", false, false), entry("Twice", true, false) };
    const BuildOffer offer(&content);
    const auto item = [](std::string symbol) {
        BuildItem i;
        i.overlay = "Style/Made/Style";
        i.symbol = std::move(symbol);
        return i;
    };
    const auto build_item = item("Later");
    CHECK(offer.state(&build_item) == BuildOffer::State::Locked);
    const auto build_item_2 = item("Later");
    CHECK_FALSE(offer.offers(&build_item_2));
    const auto build_item_3 = item("Secret");
    CHECK(offer.state(&build_item_3) == BuildOffer::State::Hidden);
    const auto build_item_4 = item("Twice");
    CHECK(offer.state(&build_item_4) == BuildOffer::State::Offered);
}

TEST_CASE("a species gives an animal item for each animal, under the species")
{
    using namespace rct3::test;
    Pool pool;
    const u32 shelter = pool.add("burrow");
    pool.add("wombat:was");
    pool.add("WombatName:txt");
    pool.add("WombatIcon:gsi");
    pool.add("BigWombat:txt");
    const u32 at = pool.base();
    std::vector<std::byte> bytes;
    put(&bytes, { 0, 0, 0, 0, 0, 0, at + 0x40, 0, 0, 0, 0, 0, shelter, 0, bits(2.0f) });
    bytes.resize(0x40 + 0x34, std::byte { 0 });
    std::vector<std::byte> price;
    put(&price, { 900, bits(0.5f) });
    std::copy(price.begin(), price.end(), bytes.begin() + 0x40 + 0x14);
    const auto overlay = make_record_overlay(5, &pool, "wombat:was", bytes, { { 8, "WombatName:txt" }, { 0x10, "WombatIcon:gsi" }, { 0x40 + 0x1C, "BigWombat:txt" } });
    std::vector<BuildItem> items;
    add_build_items(&overlay, "Wild/Animals", &items);
    REQUIRE(items.size() == 1);
    const BuildItem& a = items[0];
    CHECK(a.list == BuildList::Animals);
    CHECK(a.kind == BuildKind::Animal);
    CHECK(a.symbol == "wombat");
    CHECK(a.name_text == "BigWombat");
    CHECK(a.icon == "WombatIcon"); // the animal has none of its own
    CHECK(a.group_text == "WombatName");
    CHECK(a.price.value == 900);
    CHECK(a.rarity == doctest::Approx(0.5f));
    CHECK(a.strength == doctest::Approx(2.0f));
    CHECK(a.needs == "burrow");
}

TEST_CASE("a park offers the species it unlocked, and every fence, shelter and toy")
{
    rct3::save::model::RequiredContent content;
    rct3::save::model::AssetRequirement open;
    open.kind = rct3::save::model::AssetKind::AnimalSpecies;
    open.overlay_stem = "Wild/Animals";
    open.symbol = "wombat";
    open.unlocked = true;
    rct3::save::model::AssetRequirement shut = open;
    shut.symbol = "koala";
    shut.unlocked = false;
    content.entries = { open, shut };
    const BuildOffer offer(&content);
    const auto item = [](BuildKind kind, std::string symbol) {
        BuildItem i;
        i.kind = kind;
        i.overlay = "Wild/Animals";
        i.symbol = std::move(symbol);
        return i;
    };
    const auto build_item = item(BuildKind::Animal, "Wombat");
    CHECK(offer.offers(&build_item));
    const auto build_item_2 = item(BuildKind::Animal, "koala");
    CHECK_FALSE(offer.offers(&build_item_2));
    const auto build_item_3 = item(BuildKind::EnclosureFence, "Rope");
    CHECK(offer.offers(&build_item_3));
    const auto build_item_4 = item(BuildKind::Shelter, "Den");
    CHECK(offer.offers(&build_item_4));
    const auto build_item_5 = item(BuildKind::AnimalToy, "Hoop");
    CHECK(offer.offers(&build_item_5));
    // A park that records no species offers them all.
    const auto build_item_6 = item(BuildKind::Animal, "koala");
    const rct3::save::model::RequiredContent required_content;
    CHECK(BuildOffer(&required_content).offers(&build_item_6));
}

TEST_CASE("a park offers scenery by its kind: what research invents once invented, the rest when available")
{
    using rct3::save::model::AssetKind;
    using rct3::save::model::AssetRequirement;
    const auto item = [](std::string symbol, u32 category, i32 price, bool names_category = false) {
        BuildItem i;
        i.overlay = "Style/Plain/Style";
        i.symbol = std::move(symbol);
        i.type = category;
        i.price = rct3::units::Money { price };
        i.names_category = names_category;
        return i;
    };
    const BuildItem bench = item("Bench", 31, 1500);
    const BuildItem gate = item("Gate", 20, 0);         // a park entrance, which costs nothing
    const BuildItem support = item("Column", 12, 1000); // not put up for its looks
    const BuildItem named = item("Statue", 7, 1500, true);
    const BuildItem sign = item("Sign", 32, 1800);
    CHECK(rct3::park::researchable(&bench));
    CHECK_FALSE(rct3::park::researchable(&gate));
    CHECK_FALSE(rct3::park::researchable(&support));
    CHECK_FALSE(rct3::park::researchable(&named));

    rct3::save::model::RequiredContent content;
    for (const BuildItem* i : { &bench, &gate, &support, &named })
        content.entries.push_back({ .kind = AssetKind::Scenery, .overlay_stem = i->overlay, .symbol = i->symbol, .available = true });
    // Invented and hidden, as the game's fireworks are in every park: hidden says nothing.
    content.entries.push_back({ .kind = AssetKind::Scenery, .overlay_stem = sign.overlay, .symbol = sign.symbol, .available = true, .hidden = true, .invented = true });
    const BuildOffer offer(&content);
    CHECK(offer.state(&bench) == BuildOffer::State::Locked);
    CHECK(offer.offers(&gate));
    CHECK(offer.offers(&support));
    CHECK(offer.offers(&named));
    CHECK(offer.offers(&sign));
    const auto build_item = item("Unlisted", 7, 1500);
    CHECK(offer.offers(&build_item));

    content.entries[0].invented = true;
    CHECK(BuildOffer(&content).offers(&bench));
    content.entries[0].available = false;
    content.entries[2].available = false;
    CHECK(BuildOffer(&content).state(&bench) == BuildOffer::State::Hidden);
    CHECK(BuildOffer(&content).state(&support) == BuildOffer::State::Hidden);
}

TEST_CASE("a park offers path styles it invented, and the plain ones when available")
{
    using rct3::save::model::AssetKind;
    rct3::save::model::RequiredContent content;
    content.entries.push_back({ .kind = AssetKind::PathType, .symbol = "Tarmac", .available = true });
    content.entries.push_back({ .kind = AssetKind::PathType, .symbol = "Plain", .available = true });
    content.entries.push_back({ .kind = AssetKind::QueueType, .symbol = "Gold", .available = true, .invented = true });
    content.entries.push_back({ .kind = AssetKind::PathType, .symbol = "Dirt", .available = false, .invented = true });
    const BuildOffer offer(&content);
    CHECK_FALSE(offer.offers_path("tarmac", false));
    CHECK(offer.offers_path("Plain", true));
    CHECK(offer.offers_path("Gold", false));
    CHECK_FALSE(offer.offers_path("Dirt", false));
    CHECK(offer.offers_path("Unlisted", false));
}

TEST_CASE("items of an overlay that gives only its theme's number take the theme's name")
{
    std::vector<BuildItem> items(4);
    items[0].style_index = 3;
    items[0].style = "Moon";
    items[0].style_title = "Lunar";
    items[1].style_index = 3;
    items[2].style_index = 5;
    std::vector<BuildItem> named = items;
    name_styles(&named);
    CHECK(named[1].style == "Moon");
    CHECK(named[1].style_title == "Lunar");
    CHECK(named[2].style.empty());
    CHECK(named[3].style.empty());
}

TEST_CASE("a park offering one list of rides hides the other rides and shops, not its scenery")
{
    BuildOffer offer;
    offer.offer_rides_of(BuildList::Coasters);
    const auto item = [](BuildList list) {
        BuildItem i;
        i.overlay = "Invented/Item";
        i.symbol = "Item";
        i.list = list;
        return i;
    };
    const auto build_item = item(BuildList::Coasters);
    CHECK(offer.state(&build_item) == BuildOffer::State::Offered);
    const auto build_item_2 = item(BuildList::ThrillRides);
    CHECK(offer.state(&build_item_2) == BuildOffer::State::Hidden);
    const auto build_item_3 = item(BuildList::FoodShops);
    CHECK(offer.state(&build_item_3) == BuildOffer::State::Hidden);
    const auto build_item_4 = item(BuildList::Trees);
    CHECK(offer.state(&build_item_4) == BuildOffer::State::Offered);
}
