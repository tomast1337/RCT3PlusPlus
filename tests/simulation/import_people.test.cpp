// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/import_people.hpp"

#include "simulation/components.hpp"
#include "simulation/day_clock.hpp"
#include "simulation/guests.hpp"
#include "simulation/ride_events.hpp"
#include "simulation/systems.hpp"

#include <doctest/doctest.h>

using namespace rct3;

TEST_CASE("guests in the park come over with their needs turned the other way up")
{
    save::model::PeopleModel people;
    save::model::Guest g;
    g.person.type = save::model::PersonType::Child;
    g.person.sub_type = std::to_underlying(save::model::Sex::Female);
    g.person.name = "Test Guest";
    g.person.position = { 10, 2, 30 };
    g.person.heading = { 1.25f };
    g.needs.food = 0.75f;  // Fairly full
    g.needs.drink = 0.25f; // Thirsty
    g.needs.toilet = 0.5f;
    g.mood_now.happiness = 0.9f;
    g.cash.current = 1500;
    g.cash.bank = 9000;
    g.cash.spent_rides = 400;
    people.guests.push_back(g);
    save::model::Guest outside = g;
    outside.in_park = false;
    people.guests.push_back(outside);

    simulation::SimWorld world;
    const auto made = simulation::import_guests(&world, &people);
    REQUIRE(made.size() == 2);
    CHECK(made[1] == entt::null);
    const auto view = world.registry.view<simulation::Visitor, simulation::Pose, simulation::Needs, simulation::Mood, simulation::Wallet>();
    REQUIRE(view.size_hint() == 1);
    const auto e = view.front();
    const auto& v = world.registry.get<simulation::Visitor>(e);
    CHECK(v.age == simulation::AgeGroup::Child);
    CHECK(v.female);
    CHECK(v.name == "Test Guest");
    CHECK(made[0] == e);
    CHECK(world.registry.get<simulation::Pose>(e).position == glm::vec3 { 10, 2, 30 });
    CHECK(world.registry.get<simulation::Pose>(e).heading.value == -1.25f);
    const auto& n = world.registry.get<simulation::Needs>(e);
    CHECK(n.hunger.value == doctest::Approx(0.25f));
    CHECK(n.thirst.value == doctest::Approx(0.75f));
    CHECK(n.bladder.value == doctest::Approx(0.5f));
    CHECK(world.registry.get<simulation::Mood>(e).happiness.value == doctest::Approx(0.9f));
    CHECK(world.registry.get<simulation::Wallet>(e).cash.value == 1500);
    CHECK(world.registry.get<simulation::Wallet>(e).bank.value == 9000);
    CHECK(world.registry.get<simulation::Wallet>(e).spent_rides.value == 400);
}

TEST_CASE("guests' saved thoughts about a ride event are about the event standing as the object they name")
{
    simulation::SimWorld world;
    const entt::entity event = world.registry.create();
    world.registry.emplace<simulation::RideEvent>(event, simulation::RideEvent { .object = 50 });
    save::model::PeopleModel people;
    people.guests.emplace_back().person.thoughts[0] = { .about = { 50 }, .id = 80, .time = 100.0f };
    const auto guests = simulation::import_guests(&world, &people);
    CHECK(simulation::keep_saved_thoughts(&world, &people, guests, 124) == 1);
    CHECK(world.registry.get<simulation::Thoughts>(guests[0]).recent[0].about == event);
}

TEST_CASE("guests keep the thoughts the park lists for them, about the attractions they name, as long ago as had")
{
    simulation::SimWorld world;
    const entt::entity ride = world.registry.create();
    world.registry.emplace<simulation::Attraction>(ride, simulation::Attraction { .saved = 7 });
    save::model::PeopleModel people;
    save::model::Guest& g = people.guests.emplace_back();
    g.person.thoughts[0] = { .about = { 7 }, .id = 5, .time = 100.0f, .variant = 11 };
    g.person.thoughts[2] = { .about = { 99 }, .id = 3, .time = 120.0f, .variant = 12 }; // About nothing the park has now
    const auto guests = simulation::import_guests(&world, &people);
    CHECK(simulation::keep_saved_thoughts(&world, &people, guests, 124) == 2);
    const auto& thoughts = world.registry.get<simulation::Thoughts>(guests[0]);
    REQUIRE(thoughts.recent.size() == 2);
    // Newest first; a calendar unit is a second of the run, which starts at none.
    CHECK(thoughts.recent[0].kind == static_cast<simulation::ThoughtKind>(3));
    CHECK(thoughts.recent[0].about == entt::null);
    CHECK(thoughts.recent[0].time.value == doctest::Approx(-4.0f));
    CHECK(thoughts.recent[0].variant == 12);
    CHECK(thoughts.recent[1].about == ride);
    CHECK(thoughts.recent[1].time.value == doctest::Approx(-24.0f));
    CHECK(thoughts.had == 0); // None new for the park's lists to take in
}

TEST_CASE("guests saved on their way out still mean to leave, and their stay counts from when they came in")
{
    save::model::PeopleModel people;
    save::model::Guest staying;
    staying.counters.minutes_in_park = 90;
    save::model::Guest leaving;
    leaving.wants_leave_park = true;
    save::model::Guest closing;
    closing.leaving_due_to_closed_park = true;
    people.guests = { staying, leaving, closing };

    simulation::SimWorld world;
    const auto made = simulation::import_guests(&world, &people);
    REQUIRE(made.size() == 3);
    const auto& r = world.registry;
    CHECK_FALSE(r.get<simulation::Visitor>(made[0]).leaving);
    CHECK(r.get<simulation::Visitor>(made[1]).leaving);
    CHECK(r.get<simulation::Visitor>(made[2]).leaving);
    // Ninety of the saved stay's steps, 4 s each, before the park's first tick.
    const i64 stayed = static_cast<i64>(world.tick) - r.get<simulation::Visitor>(made[0]).arrived;
    CHECK(static_cast<f32>(stayed) * simulation::kTickSeconds == doctest::Approx(360.0f));
    CHECK(r.get<simulation::Visitor>(made[1]).arrived == static_cast<i64>(world.tick));
}
