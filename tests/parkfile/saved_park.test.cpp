// SPDX-License-Identifier: GPL-3.0-or-later
#include "parkfile/saved_park.hpp"

#include "core/types.hpp"
#include "parkfile/binary.hpp"
#include "random/generator.hpp"
#include "simulation/animal_looks.hpp"
#include "simulation/import_park.hpp"
#include "simulation/parties.hpp"
#include "simulation/race.hpp"
#include "simulation/rides.hpp"
#include "simulation/staff/patrol.hpp"
#include "simulation/swimming.hpp"
#include "simulation/toys.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <doctest/doctest.h>
#include <optional>
#include <tuple>

using namespace rct3;

namespace
{
    parkfile::SavedPark small_park()
    {
        parkfile::SavedPark park;
        park.base = { std::byte { 1 }, std::byte { 2 }, std::byte { 3 } };
        park.summary.park_name = "Example Park";
        park.summary.preview = { 9, 8, 7, 6 };
        park.grid.width = 2;
        park.grid.height = 1;
        park.grid.cells.resize(2);
        park.paths.emplace_back().col = 5;
        save::model::PlacedObject& o = park.objects.emplace_back();
        o.id = 42;
        o.symbol = "bench";
        o.base_height = 3;
        o.height_adjust = 0.5f;
        o.colours = { 1, 2, 3 };
        o.advert = save::model::kOwnAdvert + 2; // A billboard, with its picture and its clock to its next pay
        o.advert_time = 37.5f;
        park.rides.stalls.emplace_back();
        park.progress.cash = units::Money { 123456 };
        park.progress.date.year = 2;
        park.progress.forecast = save::model::WeatherType::Unknown;
        park.progress.day_time = 0.25f;
        park.progress.climate = 6;
        park.progress.weather_hold = 33;
        park.progress.forecast_warmth = units::Degrees { 24 };
        park.progress.wind_change = -0.1f;
        park.progress.max_loan = 400'000; // Loan terms kept without goals
        park.progress.interest_rate_percent = 2.5f;
        park.camera.target = { 1, 2, 3 };
        return park;
    }
} // namespace

TEST_CASE("a saved park reads back as written")
{
    const auto saved_park = small_park();
    const auto bytes = parkfile::write_saved_park(&saved_park);
    REQUIRE(parkfile::is_park_file(bytes));
    const auto read = parkfile::read_saved_park(bytes);
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));
    CHECK(read->base.size() == 3);
    CHECK(read->summary.park_name == "Example Park");
    CHECK(read->summary.preview == std::vector<u8> { 9, 8, 7, 6 });
    CHECK(read->grid.width == 2);
    CHECK(read->grid.cells.size() == 2);
    CHECK(read->paths.at(0).col == 5);
    CHECK(read->objects.at(0).id == 42);
    CHECK(read->objects.at(0).symbol == "bench");
    CHECK(read->objects.at(0).base_height == 3);
    CHECK(read->objects.at(0).height_adjust == 0.5f);
    CHECK(read->objects.at(0).colours == std::array<i32, 3> { 1, 2, 3 });
    CHECK(read->objects.at(0).advert == save::model::kOwnAdvert + 2);
    CHECK(read->objects.at(0).advert_time == 37.5f);
    CHECK(read->rides.stalls.size() == 1);
    CHECK(read->progress.cash == units::Money { 123456 });
    CHECK(read->progress.date.year == 2);
    CHECK(read->progress.day_time == 0.25f);
    CHECK(read->progress.max_loan == 400'000);
    CHECK(read->progress.interest_rate_percent == 2.5f);
    CHECK(read->progress.climate == 6); // The weather goes on where it was
    CHECK(read->progress.weather_hold == 33);
    REQUIRE(read->progress.forecast_warmth);
    CHECK(read->progress.forecast_warmth->value == 24);
    CHECK(read->progress.wind_change == -0.1f);
    CHECK(read->camera.target == glm::vec3 { 1, 2, 3 });
    CHECK_FALSE(read->people); // As in saves made before people were kept
    CHECK(read->no_queue_signs.empty());
    CHECK(parkfile::write_saved_park(&*read) == bytes);

    parkfile::SavedPark hidden = *read;
    hidden.no_queue_signs = { 7, 9 };
    const auto again = parkfile::read_saved_park(parkfile::write_saved_park(&hidden));
    REQUIRE(again);
    CHECK(again->no_queue_signs == std::vector<save::model::ObjectId> { 7, 9 });
    CHECK_FALSE(again->shows); // None kept: read again from the original park

    hidden.shows = { { .ride = 4, .tricks = { { .name = "PonyShowIdle", .seconds = 4 }, { .name = "PonyShowHop", .seconds = 12, .invented = true } }, .order = { 1, 1 } } };
    const auto shown = parkfile::read_saved_park(parkfile::write_saved_park(&hidden));
    REQUIRE(shown);
    REQUIRE(shown->shows);
    REQUIRE(shown->shows->size() == 1);
    CHECK(shown->shows->front().tricks.at(1).name == "PonyShowHop");
    CHECK(shown->shows->front().tricks.at(1).invented);
    CHECK(shown->shows->front().order == std::vector<u32> { 1, 1 });
    CHECK_FALSE(shown->goals); // None kept: they start again from the original park

    hidden.goals.emplace();
    hidden.goals->objectives.objectives = { { .difficulty = 1, .prize_id = 5, .success = true } };
    hidden.goals->objectives.conditions = { { .kind = save::model::ConditionKind::ParkGuests, .completed = true, .value = 250 } };
    // A challenge put off once, waiting to be offered again, and one still counting down to its first offer.
    hidden.goals->objectives.challenges = { { .challenge_id = 1, .state = save::model::ChallengeState::Postponed, .times_postponed = 1, .start_condition = 2, .offer_in = 0, .offer_days = { 20, 30 }, .postponed_for = 123.5f }, { .challenge_id = 2, .start_condition = 0, .offer_in = 266.5f, .offer_days = { 20, 30 }, .postponed_for = 360, .linked_coasters = false } };
    const auto goals = parkfile::read_saved_park(parkfile::write_saved_park(&hidden));
    REQUIRE(goals);
    REQUIRE(goals->goals);
    CHECK(goals->goals->objectives.objectives.at(0).success);
    CHECK(goals->goals->objectives.conditions.at(0).value == 250);
    const auto& challenges = goals->goals->objectives.challenges;
    REQUIRE(challenges.size() == 2);
    CHECK(challenges[0].state == save::model::ChallengeState::Postponed);
    CHECK(challenges[0].times_postponed == 1);
    CHECK(challenges[0].start_condition == 2);
    CHECK(challenges[0].postponed_for == 123.5f);
    CHECK(challenges[1].state == save::model::ChallengeState::Waiting);
    CHECK(challenges[1].offer_in == 266.5f);
    CHECK(challenges[1].offer_days == std::array { 20, 30 });
    CHECK_FALSE(challenges[1].linked_coasters);
    CHECK(goals->broken_items.empty());
    CHECK_FALSE(goals->research); // None kept: research starts again from the original park

    hidden.research = simulation::Research { .budget = { 20000 }, .spent = { 667 }, .boost = { 50000 }, .current = 12, .previous = 9, .priorities = { 0.5f, 1.0f }, .since_part = 3.5f, .invented = { 9 }, .invented_at = { 1234.5f }, .focus = 12, .set_aside = { { .id = 7, .spent = units::Money { 400 } } } };
    const auto research = parkfile::read_saved_park(parkfile::write_saved_park(&hidden));
    REQUIRE(research);
    REQUIRE(research->research);
    CHECK(research->research->budget == units::Money { 20000 });
    CHECK(research->research->spent == units::Money { 667 });
    CHECK(research->research->boost == units::Money { 50000 });
    CHECK(research->research->current == 12);
    CHECK(research->research->previous == 9);
    CHECK(research->research->priorities == std::vector<f32> { 0.5f, 1.0f });
    CHECK(research->research->since_part == doctest::Approx(3.5f));
    CHECK(research->research->invented == std::vector<u64> { 9 });
    CHECK(research->research->invented_at == std::vector<f32> { 1234.5f });
    CHECK(research->research->focus == 12);
    REQUIRE(research->research->set_aside.size() == 1);
    CHECK(research->research->set_aside[0].spent == units::Money { 400 });

    hidden.broken_items = { 42, 43 };
    const auto broken = parkfile::read_saved_park(parkfile::write_saved_park(&hidden));
    REQUIRE(broken);
    CHECK(broken->broken_items == std::vector<u64> { 42, 43 });
    CHECK_FALSE(broken->waterfalls); // None kept: read again from the original park

    hidden.waterfalls.emplace(); // All the park's waterfalls deleted
    const auto dry = parkfile::read_saved_park(parkfile::write_saved_park(&hidden));
    REQUIRE(dry);
    REQUIRE(dry->waterfalls);
    CHECK(dry->waterfalls->empty());
    hidden.waterfalls->push_back({ .lip_left = { 1, 9, 2 }, .lip_right = { 1, 9, 6 }, .bottom = { 5, 3, 4 }, .flow = { 1, 0, 0 } });
    const auto falls = parkfile::read_saved_park(parkfile::write_saved_park(&hidden));
    REQUIRE(falls);
    REQUIRE(falls->waterfalls);
    REQUIRE(falls->waterfalls->size() == 1);
    CHECK(falls->waterfalls->front().bottom.y == 3.0f);
    CHECK(falls->flower_beds.empty());

    hidden.flower_beds = { { .object_ref = 42, .water = 7.5f } };
    const auto beds = parkfile::read_saved_park(parkfile::write_saved_park(&hidden));
    REQUIRE(beds);
    REQUIRE(beds->flower_beds.size() == 1);
    CHECK(beds->flower_beds.front().object_ref == 42);
    CHECK(beds->flower_beds.front().water == 7.5f);
}

TEST_CASE("a saved park keeps its money and park history, the ledger's month and all-time animal lines, and the week so far")
{
    parkfile::SavedPark park = small_park();
    park.progress.ledger = { { .ride_tickets = -4200, .staff_wages = 900 }, { .shop_stock = 150 } };
    park.progress.ledger_month = 17;
    park.progress.cumulative = save::model::LedgerPeriod { .animal_spending = save::model::AnimalSpending { .purchase_sale = 5'000 }, .species_spending = { { .species = "MadeUpBird", .spending = { .food = -300 } } } };
    park.progress.company_value = { .samples = { 5.0f, 4.0f, 3.0f }, .capacity = 64 };
    park.progress.weekly_profit = { .samples = { -12.5f }, .capacity = 64 };
    park.progress.guest_intake = { .samples = { 0.0f, 31.0f }, .capacity = 64 };
    park.progress.week_intake = 6;
    park.progress.week_income = 750;
    park.progress.week_cash = 99'000;
    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE(read);
    const parkfile::SavedProgress& p = read->progress;
    REQUIRE(p.ledger.size() == 2);
    CHECK(p.ledger[0].ride_tickets == -4200);
    CHECK(p.ledger[0].staff_wages == 900);
    CHECK(p.ledger[1].shop_stock == 150);
    CHECK(p.ledger_month == 17);
    REQUIRE(p.cumulative);
    REQUIRE(p.cumulative->animal_spending);
    CHECK(p.cumulative->animal_spending->purchase_sale == 5'000);
    REQUIRE(p.cumulative->species_spending.size() == 1);
    CHECK(p.cumulative->species_spending[0].species == "MadeUpBird");
    CHECK(p.cumulative->species_spending[0].spending.food == -300);
    CHECK(p.company_value.samples == std::vector { 5.0f, 4.0f, 3.0f });
    CHECK(p.company_value.capacity == 64);
    CHECK(p.weekly_profit.samples == std::vector { -12.5f });
    CHECK(p.guest_intake.samples == std::vector { 0.0f, 31.0f });
    CHECK(p.park_value.empty()); // A series the park never had stays empty
    CHECK(p.week_intake == 6);
    CHECK(p.week_income == 750);
    CHECK(p.week_cash == 99'000);
}

TEST_CASE("a saved park keeps its day mode")
{
    parkfile::SavedPark park = small_park();
    const auto old = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE(old);
    CHECK_FALSE(old->day_mode); // As in saves made before the mode was kept
    park.day_mode = simulation::DayMode::AlwaysNight;
    const auto night = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE(night);
    CHECK(night->day_mode == simulation::DayMode::AlwaysNight);
    park.day_mode = static_cast<simulation::DayMode>(7);
    const auto odd = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE(odd);
    CHECK(odd->day_mode == simulation::DayMode::ParkHours);
}

TEST_CASE("a park where a cheat was used still says so once saved and loaded")
{
    parkfile::SavedPark park = small_park();
    const auto honest = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE(honest);
    CHECK_FALSE(honest->cheats_used);
    park.cheats_used = true;
    const auto cheated = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE(cheated);
    CHECK(cheated->cheats_used);
}

TEST_CASE("a saved park keeps its running campaigns")
{
    parkfile::SavedPark park = small_park();
    const auto none = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE(none);
    CHECK(none->campaigns.empty());
    park.campaigns = { { .kind = save::model::CampaignKind::AttractionVouchers, .attraction = 41, .start = 900, .end = 1260 }, { .kind = save::model::CampaignKind::Advertising, .start = 990, .end = 1080 } };
    const auto running = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE(running);
    REQUIRE(running->campaigns.size() == 2);
    CHECK(running->campaigns[0].kind == save::model::CampaignKind::AttractionVouchers);
    CHECK(running->campaigns[0].attraction == std::optional<u64>(41));
    CHECK(running->campaigns[0].end == doctest::Approx(1260));
    CHECK(running->campaigns[1].kind == save::model::CampaignKind::Advertising);
    CHECK_FALSE(running->campaigns[1].attraction.has_value());
}

TEST_CASE("a saved park keeps the awards won, the danger that bars the safety awards, the messages, the entrance fee and the rating bonus")
{
    parkfile::SavedPark park = small_park();
    const auto older = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE(older);
    CHECK_FALSE(older->standing.has_value()); // Stand as the original park has them
    parkfile::SavedStanding standing { .entrance_fee = 1250, .rating_bonus = 36 };
    standing.awards.earned = { { 3 }, { }, { 7, 30 } };
    standing.awards.prize_money = { 500, -200 };
    standing.awards.dangerous_coaster_events = 2;
    standing.messages.push_back({ .serial = 4, .text_key = "Award_Fine", .age = units::Seconds { 30 }, .award = 30 });
    standing.messages.push_back({ .serial = 5, .text_key = "Thought_PI_Ride_Crashed1", .subject = 77, .subject_name = "Big Dipper", .place = glm::vec3 { 1, 2, 3 } });
    standing.last_serial = 5;
    park.standing = standing;
    const auto kept = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE(kept);
    REQUIRE(kept->standing.has_value());
    const parkfile::SavedStanding& back = *kept->standing;
    CHECK(back.awards.earned == std::vector<std::vector<i32>> { { 3 }, { }, { 7, 30 } });
    CHECK(back.awards.prize_money == std::vector<i32> { 500, -200 });
    CHECK(back.awards.dangerous_coaster_events == std::optional<i32>(2));
    CHECK_FALSE(back.awards.dangerous_pool_events.has_value());
    REQUIRE(back.messages.size() == 2);
    CHECK(back.messages[0].award == std::optional<i32>(30));
    CHECK(back.messages[0].age.value == 30);
    CHECK(back.messages[1].subject == std::optional<u64>(77));
    CHECK(back.messages[1].subject_name == "Big Dipper");
    CHECK(back.messages[1].place == std::optional(glm::vec3 { 1, 2, 3 }));
    CHECK(back.last_serial == 5);
    CHECK(back.entrance_fee == 1250);
    CHECK(back.rating_bonus == 36);
}

TEST_CASE("a saved park keeps its firework displays, with those the player made, and where each stands in its day")
{
    parkfile::SavedPark park = small_park();
    const auto older = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE(older);
    CHECK_FALSE(older->displays.has_value()); // Stand as the original park has them
    // A display the player made: a launcher placed in the park, a firework and a laser on the timeline.
    particles::Display made { .name = "Night Sky", .music_file = "tune.wav", .months = 0b111, .start_minutes = 21 * 60 };
    made.launchers.push_back({ .item = "Launcher", .placed = 42 });
    made.shots.push_back({ .kind = particles::ShotKind::Firework, .effect = "Peony", .seconds = 2.5f, .lane = 1 });
    made.shots.push_back({ .kind = particles::ShotKind::Laser, .effect = "Fan", .seconds = 4.0f, .lane = 2, .laser = particles::Laser { .name = "Fan", .seconds = 3.0f, .beams = 5 } });
    made.state = { .played_today = true, .playing_at = 12.5f };
    park.displays = std::vector<particles::Display> { made, { .state = { .played_today = true, .posted_message = true } }, { .show = 9 } };
    const auto kept = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE(kept);
    REQUIRE(kept->displays.has_value());
    REQUIRE(kept->displays->size() == 3);
    const particles::Display& back = (*kept->displays)[0];
    CHECK(back.name == "Night Sky");
    CHECK(back.music_file == "tune.wav");
    CHECK(back.months == 0b111u);
    CHECK(back.start_minutes == 21 * 60);
    REQUIRE(back.launchers.size() == 1);
    CHECK(back.launchers[0].placed == std::optional<u64>(42));
    REQUIRE(back.shots.size() == 2);
    CHECK(back.shots[0].effect == "Peony");
    CHECK(back.shots[0].seconds == 2.5f);
    CHECK(back.shots[1].lane == 2);
    REQUIRE(back.shots[1].laser.has_value());
    CHECK(back.shots[1].laser->beams == 5);
    CHECK(back.state.played_today);
    CHECK(back.state.playing_at == std::optional(12.5f));
    CHECK((*kept->displays)[1].state.posted_message);
    CHECK_FALSE((*kept->displays)[1].state.playing_at.has_value());
    CHECK_FALSE((*kept->displays)[2].state.played_today);
    CHECK((*kept->displays)[2].show == 9u); // A show ride's own
}

TEST_CASE("a saved park keeps its camera flights, with those the player recorded")
{
    parkfile::SavedPark park = small_park();
    const auto older = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE(older);
    CHECK_FALSE(older->flights.has_value()); // Read again from the original park
    const park::CameraFlight recorded {
        .id = 7,
        .name = "Round the lake",
        .speed = 1.5f,
        .points = { { .position = { 1, 2, 3 }, .target = { 4, 5, 6 } }, { .position = { 7, 8, 9 }, .target = { 1, 1, 1 }, .control = { 2, 2, 2 }, .time = 3.5f } },
    };
    park.flights = std::vector<park::CameraFlight> { recorded, { .name = "Empty", .flags = 0 } };
    const auto kept = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE(kept);
    REQUIRE(kept->flights.has_value());
    CHECK(*kept->flights == *park.flights);
    park.flights = std::vector<park::CameraFlight> { }; // The player deleted them all: none come back
    const auto none = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE(none);
    CHECK(none->flights == std::optional(std::vector<park::CameraFlight> { }));
}

TEST_CASE("a saved park keeps the pictures its billboards show")
{
    parkfile::SavedPark park = small_park();
    const auto older = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE(older);
    CHECK_FALSE(older->adverts.has_value()); // Read again from the original park
    park.adverts = save::model::AdvertList { .brands = { "Brand_1" }, .pictures = { "My Pictures\\Park\\logo.png", "" } };
    const auto kept = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE(kept);
    REQUIRE(kept->adverts.has_value());
    CHECK(kept->adverts->brands == park.adverts->brands);
    CHECK(kept->adverts->pictures == park.adverts->pictures);
}

TEST_CASE("a cut or changed saved park is refused")
{
    const auto small = small_park();
    auto bytes = parkfile::write_saved_park(&small);
    CHECK_FALSE(parkfile::read_saved_park(std::span(bytes).first(bytes.size() - 1)));
    // The first chunk's layout hash, just after its header.
    bytes[16 + 16] ^= std::byte { 1 };
    CHECK_FALSE(parkfile::read_saved_park(bytes));
    CHECK_FALSE(parkfile::is_park_file(std::vector<std::byte>(4)));
}

TEST_CASE("a unit is laid out as its bare number, so parks saved before it was wrapped still load")
{
    CHECK(parkfile::detail::layout_hash<units::Share>() == parkfile::detail::layout_hash<f32>());
    CHECK(parkfile::detail::layout_hash<units::Money>() == parkfile::detail::layout_hash<i64>());
    CHECK(parkfile::detail::layout_hash<std::optional<units::Seconds>>() == parkfile::detail::layout_hash<std::optional<f32>>());
}

namespace
{
    struct Kept
    {
        std::optional<i32> place { };
        std::optional<units::Seconds> since { };
        std::optional<i32> flagged { };
    };
} // namespace

template<> inline constexpr auto parkfile::detail::kKeptAsMinusOne<Kept> = std::tuple { &Kept::place, &Kept::since };

TEST_CASE("a member named to be kept as -1 for none is kept as the plain number, and reads back as it was")
{
    struct Plain
    {
        i32 place = -1;
        f32 since = -1;
        std::optional<i32> flagged { };
    };
    CHECK(parkfile::detail::layout_hash<Kept>() == parkfile::detail::layout_hash<Plain>());
    const auto round_trip = [](const Kept& kept) {
        parkfile::detail::Writer w;
        parkfile::detail::put(&w, kept);
        const auto bytes = w.take();
        parkfile::detail::Reader r(bytes);
        const auto plain = std::pair { r.number<i32>(), r.number<f32>() };
        CHECK(r.number<u8>() == (kept.flagged ? 1 : 0));
        parkfile::detail::Reader again(bytes);
        Kept read { .place = 99, .since = units::Seconds { 99 }, .flagged = 99 };
        parkfile::detail::get(&again, read);
        CHECK(again.ok());
        CHECK(again.left() == 0);
        return std::pair { plain, read };
    };

    const auto [none_plain, none] = round_trip({ });
    CHECK(none_plain == std::pair { -1, -1.0f });
    CHECK_FALSE(none.place);
    CHECK_FALSE(none.since);
    CHECK_FALSE(none.flagged);

    const auto [some_plain, some] = round_trip({ .place = 0, .since = units::Seconds { 2.5f }, .flagged = -1 });
    CHECK(some_plain == std::pair { 0, 2.5f });
    CHECK(some.place == 0);
    CHECK(some.since == units::Seconds { 2.5f });
    CHECK(some.flagged == -1);

    // None of these can be below zero, so any such number in a file reads as none.
    parkfile::detail::Writer w;
    w.number(i32 { -5 });
    w.number(-0.5f);
    w.number(u8 { 0 });
    const auto bytes = w.take();
    parkfile::detail::Reader r(bytes);
    Kept odd { .place = 1, .since = units::Seconds { 1 } };
    parkfile::detail::get(&r, odd);
    CHECK_FALSE(odd.place);
    CHECK_FALSE(odd.since);
}

TEST_CASE("a save keeps the park's objects and those the player built, platforms too, not those loading makes")
{
    std::vector<save::model::PlacedObject> objects(11);
    for (usize i = 0; i < objects.size(); ++i)
        objects[i].id = 10 + i;
    // 10 and 11 are the park's; 12 a support made on loading; 13 a path's deck; 14 a track piece; 15 a flat
    // ride and 16 its entrance; 17 a tree the player planted; 18 a stall; 19 one grown beyond the edge; 20 the
    // track piece's platform model, owned by its platform record 30.
    objects[10].owner_ref = 30;
    std::vector<save::model::PathTile> paths(1);
    paths[0].elevation.emplace().scenery_ref = 13;
    save::model::RideModel rides;
    save::model::TrackPiece& piece = rides.rides.emplace_back().track.emplace().pieces.emplace_back();
    piece.scenery = 14;
    piece.platform = save::model::TrackPlatform { .id = 30 };
    save::model::Ride& flat = rides.rides.emplace_back();
    flat.base.spot = save::model::PlacementSpot { .object = 15 };
    flat.stations.emplace_back().entrance_spot = save::model::PlacementSpot { .object = 16 };
    rides.stalls.emplace_back().base.spot = save::model::PlacementSpot { .object = 18 };
    const std::unordered_set<u64> placed { 17 };
    const auto kept = parkfile::kept_objects(objects, 2, &placed, paths, &rides);
    REQUIRE(kept.size() == 9);
    CHECK(kept[0].id == 10);
    CHECK(kept[1].id == 11);
    CHECK(kept[2].id == 13);
    CHECK(kept[3].id == 14);
    CHECK(kept[4].id == 15);
    CHECK(kept[5].id == 16);
    CHECK(kept[6].id == 17);
    CHECK(kept[7].id == 18);
    CHECK(kept[8].id == 20);
}

TEST_CASE("a save keeps each ride's music, fence, and the styles of its entrance and exit")
{
    parkfile::SavedPark park = small_park();
    save::model::Ride& ride = park.rides.rides.emplace_back();
    ride.music = "Tea Party.wma";
    ride.fence_symbol = "Picket";
    ride.fence_overlay = "Style/Themed/Garden/Garden";
    ride.stations.push_back({ .entrance = 50, .exit = 51, .entrance_spot = save::model::PlacementSpot { .object = 50 }, .exit_spot = save::model::PlacementSpot { .object = 51 } });
    // Its doors' styles are those of the objects placed for them.
    park.objects.push_back({ .id = 50, .symbol = "GardenEntrance", .overlay = "Style/Themed/Garden/Garden" });
    park.objects.push_back({ .id = 51, .symbol = "CastleExit", .overlay = "Style/Themed/Castle/Castle" });
    const std::unordered_set<u64> none_placed;
    park.objects = parkfile::kept_objects(park.objects, 1, &none_placed, park.paths, &park.rides);

    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));
    REQUIRE(read->rides.rides.size() == 1);
    const save::model::Ride& back = read->rides.rides.front();
    CHECK(back.music == "Tea Party.wma");
    CHECK(back.fence_symbol == "Picket");
    CHECK(back.fence_overlay == "Style/Themed/Garden/Garden");
    const auto door = [&](u64 id) { return std::ranges::find(read->objects, id, &save::model::PlacedObject::id); };
    REQUIRE(door(back.stations.at(0).entrance) != read->objects.end());
    REQUIRE(door(back.stations.at(0).exit) != read->objects.end());
    CHECK(door(back.stations[0].entrance)->symbol == "GardenEntrance");
    CHECK(door(back.stations[0].exit)->symbol == "CastleExit");
    CHECK(door(back.stations[0].exit)->overlay == "Style/Themed/Castle/Castle");
}

TEST_CASE("a save keeps where a flat ride is in its cycle, who sits in which seat, and its cars thrown off the track")
{
    parkfile::SavedPark park = small_park();
    save::model::Ride& ride = park.rides.rides.emplace_back();
    ride.ride_state = 3;
    ride.state_time = { 12.5f };
    ride.riders = { { .guest = 77, .seat = 5 } };
    save::model::Car& car = ride.trains.emplace_back().cars.emplace_back();
    car.crash = save::model::CarCrash::Flying;
    car.wreck = save::model::Car::Wreck { .position = { 1, 2, 3 }, .velocity = { 4, 5, 6 }, .spin = { 0, 1, 0 }, .left = { 2.5f }, .landings = 1 };

    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));
    const save::model::Ride& back = read->rides.rides.at(0);
    CHECK(back.ride_state == 3);
    CHECK(back.state_time.value == 12.5f);
    REQUIRE(back.riders.size() == 1);
    CHECK(back.riders[0].guest == 77);
    CHECK(back.riders[0].seat == 5);
    const save::model::Car& kept = back.trains.at(0).cars.at(0);
    CHECK(kept.crash == save::model::CarCrash::Flying);
    REQUIRE(kept.wreck);
    CHECK(kept.wreck->position == car.wreck->position);
    CHECK(kept.wreck->velocity == car.wreck->velocity);
    CHECK(kept.wreck->spin == car.wreck->spin);
    CHECK(kept.wreck->left.value == 2.5f);
    CHECK(kept.wreck->landings == 1);
    // And again, the same.
    CHECK(parkfile::write_saved_park(&*read) == parkfile::write_saved_park(&park));
}

TEST_CASE("a save keeps what guests thought of each ride and stall, and each station's last queue wait")
{
    parkfile::SavedPark park = small_park();
    save::model::Ride& ride = park.rides.rides.emplace_back();
    ride.thoughts = { { .guest = 4, .thought = 42, .time = 8306.5f, .variant = 70583 }, { .guest = 5, .thought = 17, .time = 8321.25f, .variant = 9 } };
    ride.stations.emplace_back().queue_time = { 6.25f };
    park.rides.stalls.emplace_back().thoughts = { { .guest = 6, .thought = 30, .time = 12, .variant = 3 } };

    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));
    const save::model::Ride& back = read->rides.rides.at(0);
    REQUIRE(back.thoughts.size() == 2);
    CHECK(back.thoughts[1].guest == 5);
    CHECK(back.thoughts[1].thought == 17);
    CHECK(back.thoughts[1].time == 8321.25f);
    CHECK(back.thoughts[1].variant == 9);
    CHECK(back.stations.at(0).queue_time.value == 6.25f);
    REQUIRE(read->rides.stalls.back().thoughts.size() == 1);
    CHECK(read->rides.stalls.back().thoughts[0].thought == 30);
    // And again, the same.
    CHECK(parkfile::write_saved_park(&*read) == parkfile::write_saved_park(&park));
}

TEST_CASE("a save keeps a ride's low friction tick, a stall thought's item, a kart's row and the values kept for later")
{
    parkfile::SavedPark park = small_park();
    save::model::Ride& ride = park.rides.rides.emplace_back();
    ride.options.low_friction = true;
    ride.base.since_mechanic_sent = { 30.5f };
    ride.base.raw_fixable_flags = 4;
    ride.options.departure_interval = 20;
    ride.car_light_colours = save::model::RideColours { 7, 18, 28 };
    save::model::TrackPiece& piece = ride.track.emplace().pieces.emplace_back();
    piece.tunnel_light_colour = -63744; // Red
    piece.raw_spiral_lift_distance = 4.25f;
    save::model::Train& kart = ride.trains.emplace_back();
    kart.racing = save::model::Train::Racing { .coming_in_row = 1, .raw_slow_on_corner_timer = 0.25f, .raw_stationary_timer = 2 };
    kart.raw_wide_water = std::array<f32, 6> { 1, 0.5f, 0.25f, 0.125f, -1, 2 };
    kart.raw_reversed = true;
    kart.cars.emplace_back().raw_water_waves = { 1, 0.5f, 0.25f };
    park.rides.stalls.back().thoughts = { { .guest = 6, .thought = 26, .time = 12, .variant = 0, .about = 301 } };

    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));
    const save::model::Ride& back = read->rides.rides.at(0);
    CHECK(back.options.low_friction);
    CHECK(back.base.since_mechanic_sent.value == 30.5f);
    CHECK(back.base.raw_fixable_flags == 4);
    CHECK(back.options.departure_interval == 20);
    CHECK(back.car_light_colours == ride.car_light_colours);
    CHECK(back.track->pieces.at(0).tunnel_light_colour == -63744);
    CHECK(back.track->pieces[0].raw_spiral_lift_distance == std::optional(4.25f));
    REQUIRE(back.trains.at(0).racing);
    CHECK(back.trains[0].racing->coming_in_row == std::optional<u8>(1));
    CHECK(back.trains[0].racing->raw_stationary_timer == 2);
    CHECK(back.trains[0].raw_wide_water == kart.raw_wide_water);
    CHECK(back.trains[0].raw_reversed);
    CHECK(back.trains[0].cars.at(0).raw_water_waves == kart.cars[0].raw_water_waves);
    CHECK(read->rides.stalls.back().thoughts.at(0).about == 301);
    // And again, the same.
    CHECK(parkfile::write_saved_park(&*read) == parkfile::write_saved_park(&park));
}

TEST_CASE("a save keeps a clothing item's stock for each sex")
{
    parkfile::SavedPark park = small_park();
    park.rides.stalls.back().items.push_back({ .price = { 900 }, .stock_by_sex = { { .sex = 0, .available = { true, false } }, { .sex = 1, .available = { false, true, true } } } });

    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));
    const auto& stock = read->rides.stalls.back().items.at(0).stock_by_sex;
    REQUIRE(stock.size() == 2);
    CHECK(stock[1].sex == 1);
    CHECK(stock[1].available == std::vector<bool> { false, true, true });
    CHECK(parkfile::write_saved_park(&*read) == parkfile::write_saved_park(&park));
}

TEST_CASE("a save keeps the guests and staff, and loading puts them back")
{
    using namespace simulation;
    SimWorld world;
    auto& r = world.registry;
    save::model::PeopleModel model;
    model.guests.resize(2);
    model.guests[0].in_park = true;
    model.staff.resize(1);
    // Ann is drawn as the second saved guest; Bob arrived since and is walking in; Cy has left.
    const entt::entity ann = r.create();
    r.emplace<Visitor>(ann, Visitor { .name = "Ann" });
    r.emplace<Pose>(ann, Pose { .position = { 1, 0, 2 }, .heading = { 0.5f } });
    r.emplace<Needs>(ann, Needs { .hunger = { 0.25f } });
    r.emplace<Mood>(ann, Mood { .sunburn = { 0.625f } });
    r.emplace<SunCream>(ann, SunCream { 15 });
    r.emplace<Wallet>(ann, Wallet { .cash = { 500 }, .bank = { 4000 }, .spent = { 300 }, .spent_rides = { 300 } });
    r.emplace<Taste>(ann, 0.1f, 0.7f);
    r.emplace<Passport>(ann, Passport { .stamps = { { .post = 9, .colour = 3, .at = { 0.25f, 0.75f } } }, .gift = true });
    r.emplace<ParkMap>(ann);
    const entt::entity bob = r.create();
    r.emplace<Visitor>(bob, Visitor { .name = "Bob" });
    r.emplace<Pose>(bob);
    r.emplace<Needs>(bob);
    r.emplace<Mood>(bob);
    r.emplace<Wallet>(bob);
    r.emplace<Outside>(bob); // Still on the road in from a spawn point
    r.emplace<Umbrella>(bob);
    const entt::entity cy = r.create();
    r.emplace<Visitor>(cy);
    r.emplace<Pose>(cy);
    r.emplace<Needs>(cy);
    r.emplace<Mood>(cy);
    r.emplace<Wallet>(cy);
    r.emplace<Left>(cy);
    const entt::entity party = r.create();
    r.emplace<Party>(party, Party { .leader = bob, .members = { ann, bob } });
    r.emplace<Member>(ann, party);
    r.emplace<Member>(bob, party);
    const entt::entity sweeper = r.create();
    r.emplace<Staff>(sweeper, Staff { .role = StaffRole::Handyman, .busy = { 3 }, .wage = { 900 }, .training = 1, .laziness = { 0.25f }, .load = { 0.5f }, .job = StaffJob::Sweep, .job_length = { 5 }, .mended = 5, .think = { 12.5f }, .miserable = 3 });
    r.emplace<Pose>(sweeper, Pose { .position = { 3, 0, 4 } });
    r.emplace<staff::Patrol>(sweeper, staff::Patrol { { { 1, 2 }, { 3, 4 } }, 7 });

    r.ctx().emplace<PassportRules>(PassportRules { .stamps_for_gift = 7, .gift = "Badge:cid", .gift_cost = { 150 } });

    parkfile::SavedPark park = small_park();
    const std::unordered_map<entt::entity, i32> looks { { ann, 1 }, { sweeper, 0 } };
    park.people = parkfile::keep_people(&world, model, &looks);
    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));
    REQUIRE(read->people);
    const parkfile::SavedPeople& people = *read->people;
    // The park's passport gift, as the player set it.
    REQUIRE(people.passport);
    CHECK(people.passport->stamps_for_gift == 7);
    CHECK(people.passport->gift == "Badge:cid");
    CHECK(people.passport->gift_cost == units::Money { 150 });
    CHECK_FALSE(people.model.guests[0].in_park);
    CHECK(people.model.guests[1].in_park);
    REQUIRE(people.guests.size() == 2);
    REQUIRE(people.staff.size() == 1);
    CHECK(people.staff[0].look == 0);
    CHECK(people.staff[0].role == StaffRole::Handyman);
    CHECK(people.staff[0].wage == 900);
    CHECK(people.staff[0].training == 1);
    CHECK(people.staff[0].laziness == 0.25f);
    REQUIRE(people.staff[0].patrol);
    CHECK(people.staff[0].patrol->tiles == std::vector<glm::ivec2> { { 1, 2 }, { 3, 4 } });
    CHECK(people.staff[0].patrol->zone == 7);
    // How far they are towards quitting, their next thought and what they mended.
    CHECK(people.staff[0].mended == 5);
    CHECK(people.staff[0].think.value == 12.5f);
    CHECK(people.staff[0].miserable == 3);
    CHECK(people.staff[0].job == StaffJob::Sweep);
    CHECK(people.staff[0].busy.value == 3);
    CHECK(people.staff[0].job_length.value == 5);
    CHECK(people.staff[0].load.value == 0.5f);
    CHECK(people.staff[0].ride == 0);

    SimWorld loaded;
    auto& l = loaded.registry;
    const auto guests = parkfile::place_guests(&loaded, &people);
    REQUIRE(guests.size() == 2);
    const usize first = people.guests[0].look == 1 ? 0 : 1; // Ann's place
    const entt::entity ann2 = guests[first];
    const entt::entity bob2 = guests[1 - first];
    CHECK(l.get<Visitor>(ann2).name == "Ann");
    CHECK(l.get<Pose>(ann2).position == glm::vec3 { 1, 0, 2 });
    CHECK(l.get<Pose>(ann2).heading.value == 0.5f);
    CHECK(l.get<Needs>(ann2).hunger.value == 0.25f);
    // Her sunburn, and the sun cream she has on.
    CHECK(l.get<Mood>(ann2).sunburn.value == 0.625f);
    REQUIRE(l.all_of<SunCream>(ann2));
    CHECK(l.get<SunCream>(ann2).spf == 15);
    CHECK(l.get<Wallet>(ann2).cash.value == 500);
    CHECK(l.get<Wallet>(ann2).bank.value == 4000);
    CHECK(l.get<Wallet>(ann2).spent_rides.value == 300);
    CHECK(l.get<Taste>(ann2).most.value == 0.7f);
    REQUIRE(l.all_of<Passport>(ann2));
    REQUIRE(l.get<Passport>(ann2).stamps.size() == 1);
    CHECK(l.get<Passport>(ann2).stamps[0].post == 9);
    CHECK(l.get<Passport>(ann2).stamps[0].colour == 3);
    CHECK(l.get<Passport>(ann2).stamps[0].at == glm::vec2 { 0.25f, 0.75f });
    CHECK(l.get<Passport>(ann2).gift);
    CHECK_FALSE(l.all_of<Passport>(bob2));
    // Ann's map, Bob's umbrella.
    CHECK(l.all_of<ParkMap>(ann2));
    CHECK_FALSE(l.all_of<Umbrella>(ann2));
    CHECK(l.all_of<Umbrella>(bob2));
    CHECK_FALSE(l.all_of<ParkMap>(bob2));
    CHECK_FALSE(l.all_of<SunCream>(bob2));
    CHECK(l.get<Visitor>(bob2).name == "Bob");
    REQUIRE(l.all_of<Outside>(bob2));
    CHECK(l.get<Outside>(bob2).way == Outside::Way::In);
    CHECK_FALSE(l.all_of<Outside>(ann2));
    CHECK_FALSE(people.guests[1 - first].look);
    // As start_guests leaves them, walking.
    for (const entt::entity e : guests)
        l.emplace<Errand>(e);
    parkfile::place_parties(&loaded, &people, guests);
    REQUIRE(l.all_of<Member>(ann2));
    const auto& together = l.get<Party>(l.get<Member>(ann2).party);
    CHECK(together.leader == bob2);
    CHECK(l.get<Errand>(ann2).kind == ErrandKind::Following);
    // No paths to walk on here, so the sweeper is not placed.
    CHECK(parkfile::place_staff(&loaded, &people) == std::vector<entt::entity> { entt::null });
}

TEST_CASE("a save keeps the keeper's tool in hand and the inspector's rounds")
{
    using namespace save::model;
    simulation::SimWorld world;
    PeopleModel model;
    model.staff.resize(2);
    model.staff[0].work = KeeperWork { .enclosure_id = 2, .holding = KeeperTool::Container };
    model.staff[1].work = InspectorWork { .task = 5, .task_gap = units::Seconds { 2.5f }, .evaluated = { { .id = 40 }, { .id = 41 } } };
    parkfile::SavedPark park = small_park();
    const std::unordered_map<entt::entity, i32> looks;
    park.people = parkfile::keep_people(&world, model, &looks);
    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));
    REQUIRE(read->people);
    const auto& staff = read->people->model.staff;
    REQUIRE(staff.size() == 2);
    const auto* keeper = std::get_if<KeeperWork>(&staff[0].work);
    REQUIRE(keeper != nullptr);
    CHECK(keeper->enclosure_id == 2);
    CHECK(keeper->holding == KeeperTool::Container);
    const auto* rounds = std::get_if<InspectorWork>(&staff[1].work);
    REQUIRE(rounds != nullptr);
    CHECK(rounds->task == 5);
    CHECK(rounds->task_gap.value == 2.5f);
    REQUIRE(rounds->evaluated.size() == 2);
    CHECK(rounds->evaluated[1].id == 41);
}

TEST_CASE("a save keeps its swimmers in the pool of their changing room")
{
    using namespace simulation;
    SimWorld world;
    auto& r = world.registry;
    const auto room_at = [](entt::registry& in, i32 col) {
        const entt::entity room = in.create();
        in.emplace<PoolDoor>(room, PoolDoor { .col = col, .row = 3 });
        return room;
    };
    room_at(r, 1);
    const entt::entity room = room_at(r, 2);
    const entt::entity dee = r.create();
    r.emplace<Visitor>(dee);
    r.emplace<Pose>(dee, Pose { .position = { 5, -1, 6 } });
    r.emplace<Needs>(dee);
    r.emplace<Mood>(dee);
    r.emplace<Wallet>(dee);
    r.emplace<Errand>(dee, Errand { .kind = ErrandKind::Swimming, .target = room });
    r.emplace<Swimmer>(dee, Swimmer { .changed = true, .left = { 42 }, .goal = { 5, -1, 7 }, .in_water = true, .spot = std::optional { 2 }, .place = std::optional { 1 }, .use = PoolUse::Lounge, .waited = { 3 } });

    parkfile::SavedPark park = small_park();
    const std::unordered_map<entt::entity, i32> no_looks;
    park.people = parkfile::keep_people(&world, { }, &no_looks);
    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));
    SimWorld loaded;
    auto& l = loaded.registry;
    room_at(l, 1);
    const entt::entity room2 = room_at(l, 2);
    const auto guests = parkfile::place_guests(&loaded, &*read->people);
    REQUIRE(guests.size() == 1);
    l.emplace<Errand>(guests[0]); // As start_guests leaves them, walking
    CHECK(parkfile::place_swimmers(&loaded, &*read->people, guests) == 1);
    CHECK(l.get<Errand>(guests[0]).kind == ErrandKind::Swimming);
    CHECK(l.get<Errand>(guests[0]).target == room2);
    CHECK(l.get<Pose>(guests[0]).position == glm::vec3 { 5, -1, 6 });
    REQUIRE(l.all_of<Swimmer>(guests[0]));
    const Swimmer& swimmer = l.get<Swimmer>(guests[0]);
    CHECK(swimmer.changed);
    CHECK(swimmer.left.value == 42);
    CHECK(swimmer.goal == glm::vec3 { 5, -1, 7 });
    CHECK(swimmer.in_water);
    CHECK(swimmer.spot == 2);
    CHECK(swimmer.place == 1);
    CHECK(swimmer.use == PoolUse::Lounge);
    CHECK(swimmer.waited.value == 3);
}

TEST_CASE("a loaded swimmer heads for no slide, the one they were saved heading for being another entity once loaded")
{
    using namespace simulation;
    SimWorld world;
    auto& r = world.registry;
    const entt::entity room = r.create();
    r.emplace<PoolDoor>(room, PoolDoor { .col = 2, .row = 3 });
    const entt::entity slide = r.create();
    const entt::entity dee = r.create();
    r.emplace<Visitor>(dee);
    r.emplace<Pose>(dee);
    r.emplace<Needs>(dee);
    r.emplace<Mood>(dee);
    r.emplace<Wallet>(dee);
    r.emplace<Errand>(dee, Errand { .kind = ErrandKind::Swimming, .target = room });
    r.emplace<Swimmer>(dee, Swimmer { .changed = true, .left = { 42 }, .slide = slide, .room = room });

    parkfile::SavedPark park = small_park();
    const std::unordered_map<entt::entity, i32> no_looks;
    park.people = parkfile::keep_people(&world, { }, &no_looks);
    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));
    SimWorld loaded;
    auto& l = loaded.registry;
    // The saved slide's number now names something else.
    for (i32 i = 0; i < 3; ++i)
        static_cast<void>(l.create());
    const entt::entity room2 = l.create();
    l.emplace<PoolDoor>(room2, PoolDoor { .col = 2, .row = 3 });
    const auto guests = parkfile::place_guests(&loaded, &*read->people);
    REQUIRE(guests.size() == 1);
    l.emplace<Errand>(guests[0]);
    CHECK(parkfile::place_swimmers(&loaded, &*read->people, guests) == 1);
    const Swimmer& swimmer = l.get<Swimmer>(guests[0]);
    CHECK(swimmer.slide == entt::null);
    CHECK(swimmer.room == entt::null);
    CHECK(swimmer.left.value == 42);
}

TEST_CASE("a save keeps the enclosures with their fences' wear, animal houses with their keepers, animals and dung")
{
    using namespace simulation;
    SimWorld world;
    auto& r = world.registry;
    const entt::entity sweeper = r.create();
    r.emplace<Staff>(sweeper, Staff { .role = StaffRole::Handyman });
    r.emplace<Pose>(sweeper);
    const simulation::AnimalHouse animal_house { .object = 7, .enclosure = std::optional { 0 }, .troughs = { 2, 0, 2 }, .food = { 0.5f } };
    const entt::entity keeper = add_animal_house(&world, &animal_house, { 1, 0, 1 });
    const simulation::Animal yak_record { .species = "yak", .name = "Yak", .enclosure = std::optional { 0 } };
    const entt::entity yak = add_animal(&world, &yak_record, { 3, 0, 1 });
    r.get<Animal>(yak).hunger = { 0.25f };
    r.get<Animal>(yak).empty_troughs = 2;
    r.emplace<AnimalCare>(yak, AnimalCare { .house = "YakHouse", .space = 4, .appetite = 15, .nature_kept = true, .neglected = { 90 }, .warned = true, .out_of_reach = 1 });
    const entt::entity dung = r.create();
    r.emplace<Dung>(dung, Dung { 0 });
    r.emplace<Pose>(dung, Pose { .position = { 2, 0, 3 } });
    r.get<KeeperDuty>(keeper) = { .house = r.get<KeeperDuty>(keeper).house, .job = KeeperJob::Clearing, .goal = { 2, 0, 3 }, .target = dung, .busy = { 4 } };
    save::model::EnclosureMap map { .cols = 2, .rows = 1, .tiles = { std::optional { 0 }, std::nullopt }, .fences = { "Wood" }, .wear = { save::model::FenceWear::Broken, save::model::FenceWear::Sound } };

    parkfile::SavedPark park = small_park();
    const std::unordered_map<entt::entity, i32> no_looks;
    park.people = parkfile::keep_people(&world, { }, &no_looks);
    park.animals = parkfile::keep_animals(&world, map);
    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));
    REQUIRE(read->animals);
    CHECK(std::ranges::equal(read->animals->enclosures.tiles, std::vector<std::optional<i32>> { 0, std::nullopt }));
    CHECK(read->animals->enclosures.fences == std::vector<std::string> { "Wood" });
    CHECK(read->animals->enclosures.wear_at(0, 0) == save::model::FenceWear::Broken);

    SimWorld loaded;
    auto& l = loaded.registry;
    const auto staff = parkfile::place_staff(&loaded, &*read->people);
    parkfile::place_animals(&loaded, &*read->animals, staff);
    const auto keepers = l.view<const Staff, const KeeperDuty>();
    REQUIRE(std::ranges::distance(keepers) == 1);
    const entt::entity keeper2 = keepers.front();
    CHECK(l.get<Pose>(keeper2).position == r.get<Pose>(keeper).position);
    const AnimalHouse& house = l.get<AnimalHouse>(l.get<KeeperDuty>(keeper2).house);
    CHECK(house.object == 7);
    CHECK(house.food.value == 0.5f);
    const auto animals = l.view<const Animal, const Pose>();
    REQUIRE(std::ranges::distance(animals) == 1);
    CHECK(animals.get<const Animal>(animals.front()).name == "Yak");
    CHECK(animals.get<const Animal>(animals.front()).hunger.value == 0.25f);
    CHECK(animals.get<const Animal>(animals.front()).empty_troughs == 2);
    const AnimalCare& care = l.get<AnimalCare>(animals.front());
    CHECK(care.appetite == 15);
    CHECK(care.nature_kept);
    CHECK(care.neglected.value == 90);
    CHECK(care.warned);
    CHECK(care.out_of_reach == 1);
    CHECK(animals.get<const Pose>(animals.front()).position == glm::vec3 { 3, 0, 1 });
    CHECK(l.view<const Dung>().size() == 1);
    // The keeper goes on clearing the same dung.
    const KeeperDuty& duty = l.get<KeeperDuty>(keeper2);
    CHECK(duty.job == KeeperJob::Clearing);
    CHECK(duty.goal == glm::vec3 { 2, 0, 3 });
    CHECK(duty.target == l.view<const Dung>().front());
    CHECK(duty.busy.value == 4);
}

TEST_CASE("a save keeps an animal's toys, the thoughts guests had about it and its adopters")
{
    using namespace simulation;
    SimWorld world;
    auto& r = world.registry;
    const simulation::Animal yak_record { .species = "yak", .name = "Yak", .enclosure = std::optional { 0 } };
    const entt::entity yak = add_animal(&world, &yak_record, { 3, 0, 1 });
    r.emplace<AnimalThoughts>(yak, AnimalThoughts { .recent = { { .kind = ThoughtKind::AnimalLooksLike, .guest = "Ann B", .like = "Bob C" } } });
    r.emplace<Adoption>(yak, Adoption { .fee = { 250 }, .adopters = { { .name = "Ann B", .signed_at = { 200 } } } });
    const simulation::Toy ball_toy { .symbol = "Ball", .overlay = "Items", .wear = { 0.1f }, .condition = { 0.6f }, .enclosure = std::optional { 0 } };
    const entt::entity ball = add_toy(&world, &ball_toy, { 2, 0, 2 });
    r.get<Toy>(ball).player = yak;

    parkfile::SavedPark park = small_park();
    const std::unordered_map<entt::entity, i32> no_looks;
    park.people = parkfile::keep_people(&world, { }, &no_looks);
    park.animals = parkfile::keep_animals(&world, { });
    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));
    REQUIRE(read->animals);

    SimWorld loaded;
    auto& l = loaded.registry;
    parkfile::place_animals(&loaded, &*read->animals, parkfile::place_staff(&loaded, &*read->people));
    const auto animals = l.view<const Animal>();
    REQUIRE(std::ranges::distance(animals) == 1);
    const entt::entity yak2 = animals.front();
    REQUIRE(l.all_of<AnimalThoughts, Adoption>(yak2));
    const AnimalThoughts& thoughts = l.get<AnimalThoughts>(yak2);
    REQUIRE(thoughts.recent.size() == 1);
    CHECK(thoughts.recent[0].kind == ThoughtKind::AnimalLooksLike);
    CHECK(thoughts.recent[0].guest == "Ann B");
    CHECK(thoughts.recent[0].like == "Bob C");
    const Adoption& adoption = l.get<Adoption>(yak2);
    CHECK(adoption.fee.value == 250);
    REQUIRE(adoption.adopters.size() == 1);
    CHECK(adoption.adopters[0].name == "Ann B");
    CHECK(adoption.adopters[0].signed_at.value == 200);
    const auto toys = l.view<const Toy, const Pose>();
    REQUIRE(std::ranges::distance(toys) == 1);
    const Toy& toy = toys.get<const Toy>(toys.front());
    CHECK(toy.symbol == "Ball");
    CHECK(toy.condition.value == doctest::Approx(0.6f));
    CHECK(toy.enclosure == std::optional { 0 });
    CHECK(toy.player == yak2);
    CHECK(toys.get<const Pose>(toys.front()).position == glm::vec3 { 2, 0, 2 });
}

TEST_CASE("a save keeps the house a keeper is filling the troughs of")
{
    using namespace simulation;
    SimWorld world;
    auto& r = world.registry;
    const simulation::AnimalHouse animal_house { .object = 7, .enclosure = std::optional { 0 }, .troughs = { 2, 0, 2 } };
    const entt::entity keeper = add_animal_house(&world, &animal_house, { 1, 0, 1 });
    const simulation::AnimalHouse house { .object = 8, .enclosure = std::optional { 0 }, .troughs = { 3, 0, 3 } };
    const entt::entity other = r.get<KeeperDuty>(add_animal_house(&world, &house, { 3, 0, 1 })).house;
    r.get<KeeperDuty>(keeper) = { .house = r.get<KeeperDuty>(keeper).house, .job = KeeperJob::Filling, .goal = { 3, 0, 3 }, .target = other, .busy = { 2 } };
    parkfile::SavedPark park = small_park();
    const std::unordered_map<entt::entity, i32> no_looks;
    park.people = parkfile::keep_people(&world, { }, &no_looks);
    park.animals = parkfile::keep_animals(&world, { });
    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));
    SimWorld loaded;
    auto& l = loaded.registry;
    parkfile::place_animals(&loaded, &*read->animals, parkfile::place_staff(&loaded, &*read->people));
    const auto filling = std::ranges::find_if(l.view<const KeeperDuty>(), [&](entt::entity k) { return l.get<const KeeperDuty>(k).job == KeeperJob::Filling; });
    REQUIRE(filling != l.view<const KeeperDuty>().end());
    CHECK(l.get<AnimalHouse>(l.get<const KeeperDuty>(*filling).target).object == 8);
}

TEST_CASE("a save keeps the animals' families, ages, pregnancies and births under way")
{
    using namespace simulation;
    SimWorld world;
    auto& r = world.registry;
    const simulation::Animal animal { .species = "zebu", .name = "Zack", .male = true };
    const entt::entity father = add_animal(&world, &animal, { 1, 0, 1 });
    const simulation::Animal mother_zebu { .species = "zebu", .name = "Zoe", .due = units::Seconds { 30 }, .litter = 2, .mate = father, .rest = units::Seconds { 5 }, .missed_house = 2 };
    const entt::entity mother = add_animal(&world, &mother_zebu, { 2, 0, 1 });
    r.get<Animal>(mother).job = AnimalJob::Birthing;
    const simulation::Animal calf { .species = "zebu", .name = "Zack Jr", .adult = false, .male = true, .mother = mother, .father = father, .generation = 2, .age = units::Seconds { 40 }, .grows_up = units::Seconds { 90 }, .origin = AnimalOrigin::Bred };
    (void)add_animal(&world, &calf, { 3, 0, 1 });
    r.destroy(father);
    parkfile::SavedPark park = small_park();
    park.animals = parkfile::keep_animals(&world, { });
    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));
    SimWorld loaded;
    auto& l = loaded.registry;
    parkfile::place_animals(&loaded, &*read->animals, { });
    const auto named = [&](std::string_view name) {
        const auto view = l.view<const Animal>();
        const auto found = std::ranges::find_if(view, [&](entt::entity e) { return view.get<const Animal>(e).name == name; });
        REQUIRE(found != view.end());
        return *found;
    };
    const entt::entity zoe = named("Zoe");
    const Animal& her = l.get<const Animal>(zoe);
    REQUIRE(her.due.has_value());
    CHECK(her.due->value == 30);
    CHECK(her.litter == 2);
    CHECK(her.rest.value == 5);
    CHECK(her.missed_house == 2);
    CHECK(her.job == AnimalJob::Birthing);
    CHECK(her.mate == entt::null); // He has left the park
    const Animal& young = l.get<const Animal>(named("Zack Jr"));
    CHECK(young.mother == zoe);
    CHECK(young.father == entt::null);
    CHECK(young.generation == 2);
    CHECK(young.origin == AnimalOrigin::Bred);
    CHECK(her.origin == AnimalOrigin::Bought);
    CHECK(young.age.value == 40);
    CHECK(young.grows_up->value == 90);
}

TEST_CASE("a save keeps a chase under way and the bodies of killed animals, sinking")
{
    using namespace simulation;
    SimWorld world;
    auto& r = world.registry;
    const simulation::Animal animal { .species = "lion", .name = "Leo" };
    const entt::entity lion = add_animal(&world, &animal, { 1, 0, 1 });
    const simulation::Animal stripes { .species = "zebra", .name = "Stripes" };
    const entt::entity zebra = add_animal(&world, &stripes, { 5, 0, 1 });
    r.emplace<Hunter>(lion, Hunter { .prey = { "zebra" }, .quarry = zebra });
    const entt::entity body = r.create();
    r.emplace<Carcass>(body, Carcass { .species = "gnu", .adult = false, .male = true, .left = units::Seconds { 300 }, .sunk = units::Distance { 0.5f } });
    r.emplace<Pose>(body, Pose { .position = { 3, 0.25f, 2 }, .heading = units::Radians { 1.5f } });
    parkfile::SavedPark park = small_park();
    park.animals = parkfile::keep_animals(&world, { });
    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));
    SimWorld loaded;
    auto& l = loaded.registry;
    parkfile::place_animals(&loaded, &*read->animals, { });
    const auto named = [&](std::string_view name) {
        const auto view = l.view<const Animal>();
        const auto found = std::ranges::find_if(view, [&](entt::entity e) { return view.get<const Animal>(e).name == name; });
        REQUIRE(found != view.end());
        return *found;
    };
    REQUIRE(l.all_of<Hunter>(named("Leo")));
    CHECK(l.get<Hunter>(named("Leo")).quarry == named("Stripes"));
    CHECK_FALSE(l.all_of<Hunter>(named("Stripes")));
    const auto bodies = l.view<const Carcass, const Pose>();
    REQUIRE(std::ranges::distance(bodies) == 1);
    const entt::entity kept = bodies.front();
    const Carcass& carcass = l.get<const Carcass>(kept);
    CHECK(carcass.species == "gnu");
    CHECK_FALSE(carcass.adult);
    CHECK(carcass.male);
    CHECK(carcass.left.value == 300);
    CHECK(carcass.sunk.value == 0.5f);
    CHECK(l.get<const Pose>(kept).position == glm::vec3 { 3, 0.25f, 2 });
    CHECK(l.get<const Pose>(kept).heading.value == 1.5f);
    // Till its species names its prey, the lion keeps after the zebra.
    l.get<Animal>(named("Leo")).job = l.get<Animal>(named("Stripes")).job = AnimalJob::Idle;
    simulation::park::ParkMessages messages;
    const simulation::AnimalGround animal_ground;
    (void)step_animals(&loaded, &animal_ground, { 0.25f }, &messages);
    CHECK(l.get<Hunter>(named("Leo")).quarry == named("Stripes"));
}

TEST_CASE("a save keeps the pools, their extras and changing rooms")
{
    parkfile::SavedPark park = small_park();
    park.pools = park::pools::PoolMap { { { .col = 3, .row = 4, .kind = park::pools::PoolKind::Jacuzzi, .surface = 6, .depth = 3 } },
                                        { { .symbol = "Lamp", .overlay = "Pools/Own", .col = 3, .row = 4, .side = rct3::park::Side { 2 }, .refund = units::Money { -5 }, .fit = { .side = true, .step = 1 } } },
                                        { { .symbol = "Hut", .overlay = "Style/Own", .col = 2, .row = 4, .side = rct3::park::Side { 1 }, .ticket = 250, .open = true, .complex_number = 4, .saved = { .id = 77, .guests = 40, .takings = { 8000 }, .broken = true, .inspect_every = 0, .since_inspection = units::Seconds { 75 }, .fluid_left = { 0.25f }, .build_time = units::Seconds { 1234.5f }, .popularity = 61, .satisfaction = 48, .intervals = { { .guests = 7, .income = { 700 } } } } } } };
    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));
    REQUIRE(read->pools);
    REQUIRE(read->pools->squares.size() == 1);
    const park::pools::PoolSquare& s = read->pools->squares[0];
    CHECK((s.col == 3 && s.row == 4 && s.kind == park::pools::PoolKind::Jacuzzi && s.surface == 6 && s.depth == 3));
    REQUIRE(read->pools->extras.size() == 1);
    const park::pools::PoolExtra& e = read->pools->extras[0];
    CHECK((e.symbol == "Lamp" && e.overlay == "Pools/Own" && e.side == park::Side { 2 } && e.refund.value == -5 && e.fit.side && e.fit.step == 1 && !e.fit.wall));
    REQUIRE(read->pools->rooms.size() == 1);
    const park::pools::PoolRoom& r = read->pools->rooms[0];
    CHECK((r.symbol == "Hut" && r.overlay == "Style/Own" && r.col == 2 && r.row == 4 && r.side == park::Side { 1 } && r.ticket == 250 && r.open && r.complex_number == 4));
    // How the room has run, so a park taken from the game keeps it past its first save.
    CHECK(r.saved.guests == 40);
    CHECK(r.saved.takings.value == 8000);
    CHECK(r.saved.broken);
    CHECK(r.saved.inspect_every == 0);
    REQUIRE(r.saved.since_inspection.has_value());
    CHECK(r.saved.since_inspection->value == doctest::Approx(75));
    CHECK(r.saved.fluid_left.value == doctest::Approx(0.25f));
    CHECK(r.saved.id == 77);
    CHECK(r.saved.build_time.value == doctest::Approx(1234.5f));
    CHECK(r.saved.popularity == doctest::Approx(61));
    CHECK(r.saved.satisfaction == doctest::Approx(48));
    REQUIRE(r.saved.intervals.size() == 1);
    CHECK((r.saved.intervals[0].guests == 7 && r.saved.intervals[0].income.value == 700));
    // A room never inspected comes back never inspected.
    park.pools->rooms[0].saved.since_inspection.reset();
    const auto never = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(never, (never ? "" : never.error()));
    CHECK_FALSE(never->pools->rooms[0].saved.since_inspection.has_value());
    const parkfile::SavedPark plain = small_park();
    CHECK_FALSE(parkfile::read_saved_park(parkfile::write_saved_park(&plain))->pools);
}

TEST_CASE("a save keeps a person's switches and a ride's call for a mechanic")
{
    parkfile::SavedPark park = small_park();
    save::model::PeopleModel model;
    model.guests.resize(1);
    model.guests[0].person.thoughts_to_console = true;
    model.staff.resize(1);
    model.staff[0].person.highlight = true;
    const simulation::SimWorld world;
    const std::unordered_map<entt::entity, i32> no_looks;
    park.people = parkfile::keep_people(&world, model, &no_looks);
    park.rides.rides.resize(1);
    park.rides.rides[0].base.mechanic_asked = true;
    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));
    REQUIRE(read->people);
    CHECK(read->people->model.guests[0].person.thoughts_to_console);
    CHECK_FALSE(read->people->model.guests[0].person.highlight);
    CHECK(read->people->model.staff[0].person.highlight);
    REQUIRE(read->rides.rides.size() == 1);
    CHECK(simulation::upkeep_of(&read->rides.rides[0]).called);
}

TEST_CASE("a save keeps the litter on the paths, and loading lays it again")
{
    using namespace simulation;
    SimWorld world;
    const auto tile = world.paths.add({ 2, 1, 0 });
    world.registry.emplace<Litter>(world.registry.create(), Litter { .node = tile, .kind = 1, .age = { 40 } });
    world.registry.emplace<Litter>(world.registry.create(), Litter { .node = tile, .age = { 5 }, .vomit = true });

    parkfile::SavedPark park = small_park();
    CHECK_FALSE(parkfile::read_saved_park(parkfile::write_saved_park(&park))->litter); // As in saves made before litter was kept
    park.litter = parkfile::keep_litter(&world);
    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));
    REQUIRE(read->litter);
    REQUIRE(read->litter->size() == 2);

    SimWorld loaded;
    const auto again = loaded.paths.add({ 2, 1, 0 });
    CHECK(parkfile::place_litter(&loaded, *read->litter) == 2);
    std::vector<std::tuple<u8, f32, bool>> lying;
    for (const auto [e, litter] : loaded.registry.view<const Litter>().each())
    {
        CHECK(litter.node == again);
        lying.emplace_back(litter.kind, litter.age.value, litter.vomit);
    }
    std::ranges::sort(lying);
    CHECK(lying == std::vector<std::tuple<u8, f32, bool>> { { 0, 5.0f, true }, { 1, 40.0f, false } });

    // Swept clean, it stays clean: an empty list is kept, not the original park's litter.
    park.litter.emplace();
    const auto swept = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE(swept);
    CHECK(swept->litter);
    CHECK(swept->litter->empty());
}

TEST_CASE("a save keeps who waits in a ride's queue, in order, and how long they have")
{
    using namespace simulation;
    const auto make_world = [](SimWorld& world) {
        world.paths.add({ 0, 0, 0 });
        const auto queue = world.paths.add({ 1, 0, 0 }, true);
        const entt::entity ride = world.registry.create();
        world.registry.emplace<CycleRide>(ride, CycleRide { .line = { queue } });
        world.registry.emplace<Attraction>(ride, Attraction { .kind = AttractionKind::Ride, .name = "Teacups", .saved = 77 });
        return std::pair { ride, queue };
    };
    SimWorld world;
    auto& r = world.registry;
    const auto [ride, queue] = make_world(world);
    std::vector<entt::entity> waiting;
    for (const char* name : { "Ann", "Bob" })
    {
        const entt::entity g = waiting.emplace_back(r.create());
        r.emplace<Visitor>(g, Visitor { .name = name });
        r.emplace<Pose>(g, Pose { .position = world.paths.centre(queue) });
        r.emplace<Needs>(g);
        r.emplace<Mood>(g);
        r.emplace<Wallet>(g);
    }
    parkfile::SavedPark park = small_park();
    const std::unordered_map<entt::entity, i32> no_looks;
    park.people = parkfile::keep_people(&world, { }, &no_looks);
    // The one the save numbers second got there first, though both stand on the one tile: loading, which lines
    // up those on a tile as it numbers them, would have it the other way round.
    const bool ann_first = park.people->guests.at(0).visitor.name == "Ann";
    const entt::entity front = waiting[ann_first ? 1 : 0];
    const entt::entity back = waiting[ann_first ? 0 : 1];
    r.emplace<Errand>(front, Errand { .kind = ErrandKind::Queueing, .target = ride, .queued = { 90 } });
    r.emplace<Errand>(back, Errand { .kind = ErrandKind::Queueing, .target = ride, .queued = { 30 } });
    r.get<CycleRide>(ride).queue = { front, back };
    park.queues = parkfile::keep_queues(&world);
    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));
    REQUIRE(read->queues.size() == 1);
    CHECK(read->queues[0].ride == 77);

    SimWorld loaded;
    const auto [again, _] = make_world(loaded);
    const auto guests = parkfile::place_guests(&loaded, &*read->people);
    start_guests(&loaded);
    CHECK(parkfile::place_queues(&loaded, read->queues, guests) == 2);
    // Guests are numbered as the save goes through them, so they are told by name.
    const auto& line = loaded.registry.get<CycleRide>(again).queue;
    REQUIRE(line.size() == 2);
    CHECK(loaded.registry.get<Visitor>(line[0]).name == r.get<Visitor>(front).name);
    CHECK(loaded.registry.get<Errand>(line[0]).queued == units::Seconds { 90 });
    CHECK(loaded.registry.get<Visitor>(line[1]).name == r.get<Visitor>(back).name);
    CHECK(loaded.registry.get<Errand>(line[1]).queued == units::Seconds { 30 });
}

TEST_CASE("a save keeps a mechanic at work on a ride, and one on the way is sent again")
{
    using namespace simulation;
    const auto make_world = [](SimWorld& world) {
        world.paths.add({ 0, 0, 0 });
        const entt::entity ride = world.registry.create();
        world.registry.emplace<Attraction>(ride, Attraction { .kind = AttractionKind::Ride, .name = "Teacups", .saved = 77 });
        world.registry.emplace<Upkeep>(ride, Upkeep { .broken = true });
        return ride;
    };
    SimWorld world;
    auto& r = world.registry;
    const entt::entity ride = make_world(world);
    const entt::entity fixing = r.create();
    r.emplace<Staff>(fixing, Staff { .role = StaffRole::Mechanic, .busy = { 6 }, .ride = ride, .job = StaffJob::Fix, .job_length = { 8 } });
    r.emplace<Pose>(fixing);
    r.get<Upkeep>(ride).mechanic = fixing;
    const entt::entity walking = r.create();
    r.emplace<Staff>(walking, Staff { .role = StaffRole::Mechanic, .ride = ride });
    r.emplace<Pose>(walking);

    parkfile::SavedPark park = small_park();
    const std::unordered_map<entt::entity, i32> no_looks;
    park.people = parkfile::keep_people(&world, { }, &no_looks);
    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));

    SimWorld loaded;
    const entt::entity ride2 = make_world(loaded);
    const auto staff = parkfile::place_staff(&loaded, &*read->people);
    REQUIRE(staff.size() == 2);
    auto& l = loaded.registry;
    const bool first_fixing = l.get<Staff>(staff[0]).busy.value > 0;
    const Staff& fixer = l.get<Staff>(staff[first_fixing ? 0 : 1]);
    const Staff& sent = l.get<Staff>(staff[first_fixing ? 1 : 0]);
    CHECK(fixer.ride == ride2);
    CHECK(fixer.job == StaffJob::Fix);
    CHECK(fixer.busy.value == 6);
    CHECK(fixer.job_length.value == 8);
    CHECK(l.get<Upkeep>(ride2).mechanic == staff[first_fixing ? 0 : 1]);
    CHECK(sent.ride == entt::null);

    // With the ride gone, the job is dropped.
    SimWorld bare;
    bare.paths.add({ 0, 0, 0 });
    for (const entt::entity e : parkfile::place_staff(&bare, &*read->people))
    {
        CHECK(bare.registry.get<Staff>(e).busy.value == 0);
        CHECK(bare.registry.get<Staff>(e).job == StaffJob::None);
    }
}

TEST_CASE("a save keeps where a ride is in its cycle, its trains on the track and their riders")
{
    using namespace simulation;
    const auto make_world = [](SimWorld& world, usize trains) {
        const auto exit = world.paths.add({ 0, 0, 0 });
        const entt::entity ride = world.registry.create();
        world.registry.emplace<CycleRide>(ride, CycleRide { .exit = exit });
        world.registry.emplace<Attraction>(ride, Attraction { .kind = AttractionKind::Ride, .name = "Coaster", .saved = 77 });
        Coaster track; // Set field by field, as some of its fields have no default to leave out
        track.distance = { 0, 100 };
        track.height = { 0, 0 };
        Trains fleet { .trains = std::vector<Coaster>(trains, track), .riders = std::vector<std::vector<entt::entity>>(trains) };
        world.registry.emplace<Trains>(ride, std::move(fleet));
        return ride;
    };
    SimWorld world;
    auto& r = world.registry;
    const entt::entity ride = make_world(world, 2);
    const entt::entity rider = r.create();
    r.emplace<Visitor>(rider, Visitor { .name = "Ann" });
    r.emplace<Pose>(rider);
    r.emplace<Needs>(rider);
    r.emplace<Mood>(rider);
    r.emplace<Wallet>(rider);
    r.emplace<Errand>(rider, Errand { .kind = ErrandKind::Riding, .target = ride });
    auto& cycle = r.get<CycleRide>(ride);
    cycle.phase = RidePhase::Running;
    cycle.in_phase = { 12 };
    cycle.since_departure = units::Seconds { 20 };
    cycle.per_hour = 600;
    auto& fleet = r.get<Trains>(ride);
    fleet.trains[1].running = true;
    fleet.trains[1].at = 40;
    fleet.trains[1].speed = 15;
    fleet.trains[1].travelled = 140;
    fleet.trains[1].turned = 0b101; // Its first and third cars face back along the track
    fleet.riders[1] = { rider };

    parkfile::SavedPark park = small_park();
    const std::unordered_map<entt::entity, i32> no_looks;
    park.people = parkfile::keep_people(&world, { }, &no_looks);
    park.runs = parkfile::keep_runs(&world);
    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));
    REQUIRE(read->runs.size() == 1);

    SimWorld loaded;
    const entt::entity again = make_world(loaded, 2);
    const auto guests = parkfile::place_guests(&loaded, &*read->people);
    start_guests(&loaded);
    CHECK(parkfile::place_runs(&loaded, read->runs, guests) == 1);
    auto& l = loaded.registry;
    const auto& cycle2 = l.get<CycleRide>(again);
    CHECK(cycle2.phase == RidePhase::Running);
    CHECK(cycle2.in_phase.value == 12);
    CHECK(cycle2.since_departure == units::Seconds { 20 });
    CHECK(cycle2.per_hour == 600);
    const auto& fleet2 = l.get<Trains>(again);
    CHECK_FALSE(fleet2.trains[0].running);
    CHECK(fleet2.trains[1].running);
    CHECK(fleet2.trains[1].at == 40);
    CHECK(fleet2.trains[1].was_at == 40);
    CHECK(fleet2.trains[1].speed == 15);
    CHECK(fleet2.trains[1].travelled == 140);
    CHECK(fleet2.trains[1].turned == 0b101);
    CHECK(fleet2.trains[0].turned == 0);
    REQUIRE(fleet2.riders[1].size() == 1);
    CHECK(l.get<Visitor>(fleet2.riders[1][0]).name == "Ann");
    CHECK(l.get<Errand>(fleet2.riders[1][0]).kind == ErrandKind::Riding);
    CHECK(l.get<Errand>(fleet2.riders[1][0]).target == again);

    // Rebuilt with one train, the ride starts afresh.
    SimWorld rebuilt;
    const entt::entity other = make_world(rebuilt, 1);
    const auto guests3 = parkfile::place_guests(&rebuilt, &*read->people);
    start_guests(&rebuilt);
    CHECK(parkfile::place_runs(&rebuilt, read->runs, guests3) == 0);
    CHECK(rebuilt.registry.get<CycleRide>(other).phase == RidePhase::Loading);

    // A crashed train keeps nothing of its ride.
    fleet.trains[0].crashed = true;
    CHECK(parkfile::keep_runs(&world).empty());
}

TEST_CASE("a save keeps a race under way: its stage, laps and each kart's driver, lane and way to go")
{
    using namespace simulation;
    const auto make_world = [](SimWorld& world) {
        const entt::entity ride = world.registry.create();
        world.registry.emplace<CycleRide>(ride, CycleRide { .exit = world.paths.add({ 0, 0, 0 }) });
        world.registry.emplace<Attraction>(ride, Attraction { .kind = AttractionKind::Ride, .name = "Karts", .saved = 78 });
        Coaster track; // Set field by field, as some of its fields have no default to leave out
        track.distance = { 0, 100 };
        track.height = { 0, 0 };
        Trains fleet { .trains = std::vector<Coaster>(2, track), .riders = std::vector<std::vector<entt::entity>>(2) };
        world.registry.emplace<Race>(ride, race_of(fleet.trains, 1));
        world.registry.emplace<Trains>(ride, std::move(fleet));
        return ride;
    };
    SimWorld world;
    const entt::entity ride = make_world(world);
    auto& race = world.registry.get<Race>(ride);
    race.stage = RaceStage::Running;
    race.laps = 3;
    race.racers[1] = Racer { .top = { 12.5f }, .speeding = { 6 }, .braking = { 10 }, .lane_changes = { 0.2f }, .apex = { 0.4f }, .corner_slowing = { 0.7f }, .lane = 0.4f, .move = Lane::ToLeft, .left = { 180 } };
    race.racers[0].bay = 20.0f;
    auto& fleet = world.registry.get<Trains>(ride);
    fleet.trains[1].running = true;
    fleet.trains[1].at = 40;

    parkfile::SavedPark park = small_park();
    park.runs = parkfile::keep_runs(&world);
    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));

    SimWorld loaded;
    const entt::entity again = make_world(loaded);
    (void)parkfile::place_runs(&loaded, read->runs, { });
    const Race& race2 = loaded.registry.get<Race>(again);
    CHECK(race2.stage == RaceStage::Running);
    CHECK(race2.laps == 3u);
    CHECK_FALSE(race2.winner);
    const Racer& kart = race2.racers[1];
    CHECK(kart.top.value == 12.5f);
    CHECK(kart.corner_slowing.value == 0.7f);
    CHECK(kart.lane == 0.4f);
    CHECK(kart.was_lane == 0.4f);
    CHECK(kart.move == Lane::ToLeft);
    CHECK(kart.left.value == 180);
    CHECK_FALSE(kart.bay);
    CHECK(race2.racers[0].bay == 20.0f);
    CHECK(loaded.registry.get<Trains>(again).trains[1].at == 40);
}

TEST_CASE("a save keeps where the run has got: its tick, its rolls, and each one's entity and dice")
{
    using namespace simulation;
    // A path, a stall and a gate, made alike in the park saved and in the one loaded.
    const auto make_world = [](SimWorld& world) {
        world.paths.add({ 0, 0, 0 });
        world.paths.add({ 1, 0, 0 });
        const entt::entity stall = world.registry.create();
        world.registry.emplace<Attraction>(stall, Attraction { .kind = AttractionKind::Shop, .name = "Drinks", .saved = 31 });
        const entt::entity gate = world.registry.create();
        world.registry.emplace<ParkGate>(gate, ParkGate { .node = NodeId { 1 } });
        return std::pair { stall, gate };
    };
    const auto rolled = [](u64 seed) { return random::stream(random::Seed { seed }, random::RandomStream::Gameplay); };
    SimWorld world;
    world.seed = random::Seed { 7 };
    auto& r = world.registry;
    const auto [stall, gate] = make_world(world);
    // Others come and go before the guests, so the guests' entities are not the first free ones.
    for (i32 i = 0; i < 3; ++i)
        r.destroy(r.create());
    std::vector<entt::entity> guests;
    for (u64 i = 0; i < 2; ++i)
    {
        const entt::entity g = guests.emplace_back(r.create());
        r.emplace<Visitor>(g);
        r.emplace<Pose>(g, Pose { .position = world.paths.centre(NodeId { 0 }) });
        r.emplace<Needs>(g);
        r.emplace<Mood>(g);
        r.emplace<Wallet>(g);
        r.emplace<Dice>(g, Dice { rolled(100 + i) });
    }
    r.emplace<Dice>(stall, Dice { rolled(200) });
    r.emplace<Dice>(gate, Dice { rolled(300) });
    world.tick = 1234;
    world.gameplay = rolled(400);
    (void)random::next(&world.gameplay);

    parkfile::SavedPark park = small_park();
    const std::unordered_map<entt::entity, i32> no_looks;
    park.people = parkfile::keep_people(&world, { }, &no_looks);
    park.simulation = parkfile::keep_simulation(&world, units::Seconds { 0.125f });
    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));
    REQUIRE(read->simulation);
    CHECK(read->simulation->seed == random::Seed { 7 });
    CHECK(read->simulation->unstepped.value == 0.125f);

    SimWorld loaded;
    loaded.seed = read->simulation->seed;
    auto& l = loaded.registry;
    const auto placed = parkfile::place_guests(&loaded, &*read->people);
    const auto [stall2, gate2] = make_world(loaded);
    start_guests(&loaded); // Which gives them fresh dice
    parkfile::place_guest_dice(&loaded, &*read->people, placed);
    parkfile::place_simulation(&loaded, &*read->simulation);
    CHECK(loaded.tick == 1234);
    CHECK(loaded.gameplay == world.gameplay);
    // Each as the entity they were, in the order the save keeps them.
    CHECK(std::ranges::is_permutation(placed, guests));
    for (const entt::entity g : guests)
        CHECK(l.get<Dice>(g).state == r.get<Dice>(g).state);
    CHECK(l.get<Dice>(stall2).state == r.get<Dice>(stall).state);
    CHECK(l.get<Dice>(gate2).state == r.get<Dice>(gate).state);
}

TEST_CASE("a save keeps what the original park holds of its people that rct3++ does not use yet")
{
    parkfile::SavedPark park = small_park();
    parkfile::SavedPeople& people = park.people.emplace();
    save::model::Guest& guest = people.model.guests.emplace_back();
    guest.person.average_tile = save::model::AverageTile { .col = 12.5f, .row = 30, .steps = 7 };
    guest.person.on_ride_time = 3;
    guest.person.attraction_spot = 2;
    guest.person.transport_way_points = { { .target = { 11 }, .entry_index = 1, .exit_index = 3 } };
    guest.person.raw_queueing_force_get_on = true;
    guest.person.raw_perform_interrupt = true;
    guest.raw_times_looped = 2;
    guest.raw_bad_food_time = 6.5f;
    guest.default_swimsuit = save::model::DefaultSwimsuit { .body = "xm01_swimbody", .legs = "xm01_swimlegs", .raw_design = 4 };
    guest.objects_seen = { { .object = { 3 }, .time = 120.5f } };
    people.model.families.push_back({ .id = 4, .name = "The Smiths", .group = { 5 }, .raw_version = 2 });
    save::model::GuestGroup& group = people.model.groups.emplace_back();
    group.set_piece_pause = -1.25f;
    group.set_piece_vista_point = { 10 };
    group.members_aligned_for_photo = 2;
    group.raw_desired_objects = 512;
    group.raw_first_decision = true;
    people.model.hand_hold_routes.push_back({ .id = 7, .left = { 10 }, .right = { 11 }, .size = 2, .raw_anims = { 191, 0, 190 }, .way_points = { { 1, 0, 2 } }, .raw_way_point_words = { 1, 2, 0xffff } });
    people.model.staff.push_back({ .kind = save::model::StaffKind::ParkInspector, .work = save::model::InspectorWork { .rides_done = 4, .queued = { 25 } } });

    const auto read = parkfile::read_saved_park(parkfile::write_saved_park(&park));
    REQUIRE_MESSAGE(read, (read ? "" : read.error()));
    REQUIRE(read->people);
    const save::model::Guest& kept = read->people->model.guests.at(0);
    REQUIRE(kept.person.average_tile);
    CHECK(kept.person.average_tile->col == 12.5f);
    CHECK(kept.person.average_tile->steps == 7.0f);
    CHECK(kept.person.on_ride_time == 3);
    CHECK(kept.person.attraction_spot == 2);
    REQUIRE(kept.person.transport_way_points.size() == 1);
    CHECK(kept.person.transport_way_points[0].target.id == 11);
    CHECK(kept.person.transport_way_points[0].exit_index == 3);
    CHECK(kept.person.raw_queueing_force_get_on);
    CHECK(kept.person.raw_perform_interrupt);
    CHECK(kept.raw_times_looped == 2);
    CHECK(kept.raw_bad_food_time == 6.5f);
    REQUIRE(kept.default_swimsuit);
    CHECK(kept.default_swimsuit->legs == "xm01_swimlegs");
    CHECK(kept.default_swimsuit->raw_design == 4);
    REQUIRE(kept.objects_seen.size() == 1);
    CHECK(kept.objects_seen[0].time == 120.5f);
    CHECK(read->people->model.families.at(0).name == "The Smiths");
    CHECK(read->people->model.families.at(0).raw_version == 2);
    const save::model::GuestGroup& kept_group = read->people->model.groups.at(0);
    CHECK(kept_group.set_piece_pause == -1.25f);
    CHECK(kept_group.set_piece_vista_point.id == 10);
    CHECK(kept_group.members_aligned_for_photo == 2);
    CHECK(kept_group.raw_desired_objects == 512);
    CHECK(kept_group.raw_first_decision);
    const save::model::HandHoldRoute& route = read->people->model.hand_hold_routes.at(0);
    CHECK(route.right.id == 11);
    CHECK(route.size == 2);
    CHECK(route.raw_anims == std::array { 191, 0, 190 });
    CHECK(route.way_points.size() == 1);
    CHECK(route.raw_way_point_words == std::array<u16, 3> { 1, 2, 0xffff });
    const auto* inspector = std::get_if<save::model::InspectorWork>(&read->people->model.staff.at(0).work);
    REQUIRE(inspector != nullptr);
    CHECK(inspector->rides_done == 4);
    CHECK(inspector->queued.value == 25.0f);
}
