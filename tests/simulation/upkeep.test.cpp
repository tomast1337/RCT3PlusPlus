// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "save/model/people.hpp"
#include "save/model/rides.hpp"
#include "simulation/animals.hpp"
#include "simulation/components.hpp"
#include "simulation/day_clock.hpp"
#include "simulation/import_park.hpp"
#include "simulation/park/state.hpp"
#include "simulation/rides.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/staff/care.hpp"
#include "simulation/staff/patrol.hpp"
#include "simulation/staff/work.hpp"
#include "simulation/systems.hpp"

#include <algorithm>
#include <cstdint>
#include <doctest/doctest.h>
#include <limits>

using namespace rct3::simulation;
using namespace rct3::simulation::park;

TEST_CASE("a ride worn right down breaks now and then, and its queue gives up")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Twister", { 4, 0 }, 0, { .capacity = 4, .cycle_seconds = 10 });
    for (i32 i = 0; i < 12; ++i)
        park.guest({ i % 4, 0 });
    auto& r = park.world().registry;
    r.emplace<Upkeep>(ride, Upkeep { .reliability = { 0 }, .inspect_every = std::nullopt });
    CHECK(park.run_until([&] { return r.get<Upkeep>(ride).broken; }, 3000));
    CHECK(r.get<Upkeep>(ride).breakdowns == 1);
    CHECK_FALSE(r.get<Attraction>(ride).open);
    park.run(1);
    CHECK(r.get<CycleRide>(ride).queue.empty());
    // Closed, it takes no one on and wears no further while it waits for a mechanic.
    const u32 customers = r.get<Attraction>(ride).customers;
    park.run_seconds(300);
    CHECK(r.get<Upkeep>(ride).breakdowns == 1);
    CHECK(r.get<Attraction>(ride).customers == customers);
}

TEST_CASE("the nearest free mechanic walks to a broken ride, repairs it and it opens again")
{
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    const auto ride = park.flat_ride("Twister", { 6, 0 }, 0);
    auto& r = park.world().registry;
    r.emplace<Upkeep>(ride, Upkeep { .reliability = { 0.5f }, .broken = true, .inspect_every = std::nullopt });
    r.get<Attraction>(ride).open = false;
    const auto near = park.staff(StaffRole::Mechanic, { 4, 0 });
    const auto far = park.staff(StaffRole::Mechanic, { 0, 0 });
    park.run(1);
    CHECK(r.get<Staff>(near).ride == ride);
    CHECK(r.get<Staff>(far).ride == entt::null);
    CHECK(park.run_until([&] { return r.get<Attraction>(ride).open; }, 120));
    CHECK_FALSE(r.get<Upkeep>(ride).broken);
    CHECK(r.get<Upkeep>(ride).reliability.value > 0.5f);
    CHECK(r.get<Staff>(near).ride == entt::null);
}

TEST_CASE("a mechanic inspects a ride when it is due, winning back reliability")
{
    Sandbox park;
    park.path({ 0, 0 }, { 3, 0 });
    const auto ride = park.flat_ride("Twister", { 3, 0 }, 0);
    auto& r = park.world().registry;
    r.emplace<Upkeep>(ride, Upkeep { .reliability = { 0.5f }, .since_inspection = rct3::units::Seconds { 0 }, .inspect_every = rct3::units::Seconds { 60 } });
    const auto mechanic = park.staff(StaffRole::Mechanic, { 0, 0 });
    park.run_seconds(50);
    CHECK(r.get<Staff>(mechanic).ride == entt::null); // Not due yet
    CHECK(park.run_until([&] { return r.get<Upkeep>(ride).reliability.value > 0.5f; }, 60));
    CHECK(r.get<Upkeep>(ride).since_inspection->value < 1);
}

TEST_CASE("a mechanic the player calls inspects the ride before it is due")
{
    Sandbox park;
    park.path({ 0, 0 }, { 3, 0 });
    const auto ride = park.flat_ride("Twister", { 3, 0 }, 0);
    auto& r = park.world().registry;
    r.emplace<Upkeep>(ride, Upkeep { .reliability = { 0.5f }, .since_inspection = rct3::units::Seconds { 0 }, .inspect_every = std::nullopt, .called = true });
    park.staff(StaffRole::Mechanic, { 0, 0 });
    CHECK(park.run_until([&] { return r.get<Upkeep>(ride).reliability.value > 0.5f; }, 60));
    CHECK_FALSE(r.get<Upkeep>(ride).called);
}

TEST_CASE("staff are paid a quarter of their monthly wage as each week ends, vendors and keepers too, inspectors not")
{
    Sandbox park;
    park.path({ 0, 0 }, { 2, 0 });
    auto& r = park.world().registry;
    staff::set_wage_level(&r.get<Staff>(park.staff(StaffRole::Handyman, { 0, 0 })), 1);
    (void)add_vendor(&park.world(), { 0, 0, 0 });
    // A keeper and an inspector, paid or not wherever they are.
    for (const StaffRole role : { StaffRole::Keeper, StaffRole::Inspector })
    {
        Staff s { .role = role };
        staff::set_wage_level(&s, staff::kMostWageLevel - (role == StaffRole::Keeper));
        const entt::entity e = r.create();
        r.emplace<Staff>(e, s);
    }
    const f32 week = kSecondsPerHour * rct3::save::model::GameClock::kUnitsPerWeek / kCalendarUnitsPerHour;
    park.run_seconds(week * 0.9f);
    CHECK(r.ctx().get<Payroll>().paid.value == 0);
    park.run_seconds(week * 0.2f);
    CHECK(r.ctx().get<Payroll>().paid.value == (staff::wage_at(StaffRole::Handyman, 1) + staff::wage_at(StaffRole::Vendor, 1) + staff::wage_at(StaffRole::Keeper, 1)) / 4);
}

TEST_CASE("a payroll week far past its end, as a broken park file holds, pays one week and goes on")
{
    Sandbox park;
    park.path({ 0, 0 }, { 2, 0 });
    auto& r = park.world().registry;
    staff::set_wage_level(&r.get<Staff>(park.staff(StaffRole::Handyman, { 0, 0 })), 1);
    const f32 week = kSecondsPerHour * rct3::save::model::GameClock::kUnitsPerWeek / kCalendarUnitsPerHour;
    for (const f32 far : { 1e30f, std::numeric_limits<f32>::infinity() })
    {
        r.ctx().insert_or_assign(Payroll { .week = { far } });
        park.run(2);
        CHECK(r.ctx().get<Payroll>().paid.value == staff::wage_at(StaffRole::Handyman, 1) / 4);
        CHECK(r.ctx().get<Payroll>().week.value < week);
    }
}

TEST_CASE("a vendor's mood moves as other staff's do, but they never quit")
{
    Sandbox park;
    park.path({ 0, 0 }, { 2, 0 });
    auto& r = park.world().registry;
    const entt::entity vendor = add_vendor(&park.world(), { 0, 0, 0 });
    staff::set_wage_level(&r.get<Staff>(vendor), 0);
    r.get<Staff>(vendor).training = 0;
    // No guest ever comes by: idle, they grow unhappy and think so.
    park.run_seconds(3 * 3600);
    CHECK(r.get<Staff>(vendor).happiness.value < 0.5f);
    REQUIRE(r.all_of<Thoughts>(vendor));
    const auto* findings = r.ctx().find<Findings>();
    CHECK((findings == nullptr || std::ranges::none_of(findings->found, [&](const auto& f) { return f.about == vendor; })));
}

TEST_CASE("a lifeguard's mood moves as other staff's do, but they never quit")
{
    Sandbox park;
    park.path({ 0, 0 }, { 2, 0 });
    auto& r = park.world().registry;
    const entt::entity guard = add_lifeguard(&park.world(), { 0, 0, 0 }, { });
    r.get<Staff>(guard).training = 0;
    park.run_seconds(3 * 3600);
    CHECK(r.get<Staff>(guard).happiness.value < 0.5f);
    REQUIRE(r.all_of<Thoughts>(guard));
    const auto* findings = r.ctx().find<Findings>();
    CHECK((findings == nullptr || std::ranges::none_of(findings->found, [&](const auto& f) { return f.about == guard; })));
}

TEST_CASE("an idle keeper grows unhappy and, unhappy enough, quits")
{
    Sandbox park;
    park.path({ 0, 0 }, { 2, 0 });
    auto& r = park.world().registry;
    const AnimalHouse animal_house { .enclosure = std::optional { 0 } };
    const entt::entity keeper = add_animal_house(&park.world(), &animal_house, { 50, 0, 50 });
    staff::set_wage_level(&r.get<Staff>(keeper), 0);
    r.get<Staff>(keeper).training = 0;
    CHECK(park.run_until(
        [&] {
            const auto* findings = r.ctx().find<Findings>();
            return findings != nullptr && std::ranges::contains(findings->found, Findings::Found { Finding::WantsToQuit, keeper });
        },
        12 * 3600));
}

TEST_CASE("a saved ride brings its reliability, breakdown and inspections")
{
    rct3::save::model::Ride ride;
    ride.breakdown.reliability = 80;
    ride.breakdown.inspection_interval = 4; // Every hour
    ride.base.time_since_inspection.emplace(90);
    Upkeep upkeep = upkeep_of(&ride);
    CHECK(upkeep.reliability.value == doctest::Approx(0.8f));
    CHECK_FALSE(upkeep.broken);
    CHECK(upkeep.inspect_every == rct3::units::Seconds { 3600 });
    CHECK(upkeep.since_inspection->value == 90);
    ride.base.repair_status = rct3::save::model::RepairStatus::MechanicCalled; // Kept on some fixed rides too
    CHECK_FALSE(upkeep_of(&ride).broken);
    ride.base.flags |= rct3::save::model::AttractionCommon::kBrokenDown;
    ride.breakdown.inspection_interval = 6; // Never
    upkeep = upkeep_of(&ride);
    CHECK(upkeep.broken);
    CHECK_FALSE(upkeep.inspect_every);
}

TEST_CASE("an emergency stop halts a coaster's train on the track till a mechanic fixes it")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Looper", { 4, 0 }, 100, { .capacity = 2, .cycle_seconds = 1000 });
    auto& r = park.world().registry;
    Coaster train;
    train.distance = { 0, 50 };
    train.height = { 0, 0 };
    train.kinds = { Stretch::Plain, Stretch::Plain };
    train.fixed_speed = 5; // Round in 10 s
    r.emplace<Trains>(ride, Trains { { train }, { { } } });
    r.emplace<Upkeep>(ride, Upkeep { .inspect_every = std::nullopt });
    const auto g = park.guest({ 4, 0 }, { .cash = { 1000 } });
    r.get<Errand>(g) = { ErrandKind::Heading, ride, 0 };
    park.run(2);
    REQUIRE(r.get<Trains>(ride).trains[0].running);
    auto& upkeep = r.get<Upkeep>(ride);
    upkeep.broken = true;
    upkeep.kind = upkeep.last = Breakdown::EmergencyStop;
    const f32 at = r.get<Trains>(ride).trains[0].travelled;
    park.run_seconds(30);
    CHECK(r.get<Trains>(ride).trains[0].travelled == at);
    CHECK(r.get<Errand>(g).kind == ErrandKind::Riding);
    park.staff(StaffRole::Mechanic, { 0, 0 });
    CHECK(park.run_until([&] { return r.get<Errand>(g).kind != ErrandKind::Riding; }, 60));
    CHECK(upkeep.kind == Breakdown::None);
    CHECK(upkeep.last == Breakdown::EmergencyStop);
}

TEST_CASE("with its restraints stuck shut a ride keeps its riders on till fixed")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Twister", { 4, 0 }, 0, { .capacity = 2, .cycle_seconds = 10 });
    auto& r = park.world().registry;
    r.emplace<Upkeep>(ride, Upkeep { .inspect_every = std::nullopt });
    const auto g = park.guest({ 4, 0 });
    r.get<Errand>(g) = { ErrandKind::Heading, ride, 0 };
    park.run(2);
    REQUIRE(r.get<Errand>(g).kind == ErrandKind::Riding);
    r.get<Upkeep>(ride).broken = true;
    r.get<Upkeep>(ride).kind = Breakdown::RestraintsFailToOpen;
    park.run_seconds(60);
    CHECK(r.get<Errand>(g).kind == ErrandKind::Riding);
    park.staff(StaffRole::Mechanic, { 0, 0 });
    CHECK(park.run_until([&] { return r.get<Errand>(g).kind != ErrandKind::Riding; }, 60));
}

TEST_CASE("a ride breaking down breaks in one of the ways its sort can, and a save keeps which")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Twister", { 4, 0 }, 0, { .capacity = 4, .cycle_seconds = 10 });
    for (i32 i = 0; i < 8; ++i)
        park.guest({ i % 4, 0 });
    auto& r = park.world().registry;
    r.emplace<Upkeep>(ride, Upkeep { .reliability = { 0 }, .inspect_every = std::nullopt });
    CHECK(park.run_until([&] { return r.get<Upkeep>(ride).broken; }, 3000));
    CHECK(r.get<Upkeep>(ride).kind != Breakdown::None);
    CHECK(r.get<Upkeep>(ride).kind != Breakdown::EmergencyStop); // A coaster's, not a flat ride's
    rct3::save::model::Ride saved;
    saved.breakdown.current = rct3::save::model::BreakdownKind::DoorsFailToOpen;
    saved.base.flags = rct3::save::model::AttractionCommon::kBrokenDown;
    CHECK(upkeep_of(&saved).kind == Breakdown::DoorsFailToOpen);
    saved.base.flags = 0; // A kind kept on a ride running fine
    CHECK_FALSE(upkeep_of(&saved).broken);
    CHECK(upkeep_of(&saved).kind == Breakdown::None);
}

TEST_CASE("a ride's downtime counts the samples it was down in, window by window")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Twister", { 4, 0 }, 0, { .capacity = 2, .cycle_seconds = 10 });
    auto& r = park.world().registry;
    r.emplace<Upkeep>(ride, Upkeep { .broken = true, .inspect_every = std::nullopt });
    park.run_seconds(kSecondsPerHour + 1); // A whole window down, with no mechanic to fix it
    auto& upkeep = r.get<Upkeep>(ride);
    CHECK(upkeep.downtime[1] == 20);
    CHECK(upkeep.downtime_share() == doctest::Approx(20.0 / 160).epsilon(0.05));
    upkeep.broken = false;
    park.run_seconds(8 * kSecondsPerHour);
    CHECK(upkeep.downtime_share() == 0);
    rct3::save::model::Ride saved;
    saved.breakdown.downtime_windows = { 1, 2, 3, 4, 5, 6, 7, 8 };
    CHECK(upkeep_of(&saved).downtime_share() == doctest::Approx(36.0 / 160));
}

TEST_CASE("a breakdown goes to the mechanic whose patrol takes the ride in, before a nearer one")
{
    Sandbox park;
    park.path({ 0, 0 }, { 8, 0 });
    const auto ride = park.flat_ride("Twister", { 8, 0 }, 0, { .capacity = 2, .cycle_seconds = 10 });
    auto& r = park.world().registry;
    const auto near = park.staff(StaffRole::Mechanic, { 6, 0 });
    const auto far = park.staff(StaffRole::Mechanic, { 0, 0 });
    r.emplace<staff::Patrol>(near, staff::Patrol { { { 5, 0 }, { 6, 0 } } });
    r.emplace<staff::Patrol>(far, staff::Patrol { { { 0, 0 }, { 8, 0 } } });
    r.emplace<Upkeep>(ride, Upkeep { .broken = true, .inspect_every = std::nullopt });
    park.run(1);
    CHECK(r.get<Upkeep>(ride).mechanic == far);
}

TEST_CASE("a mechanic the park was loaded with sees to the rides on their list in turn, and no other is sent to them")
{
    Sandbox park;
    park.path({ 0, 0 }, { 8, 0 });
    const auto first = park.flat_ride("Twister", { 8, 0 }, 0);
    const auto second = park.flat_ride("Twister", { 6, 0 }, 0);
    auto& r = park.world().registry;
    r.get<Attraction>(first).saved = 11;
    r.get<Attraction>(second).saved = 12;
    r.emplace<Upkeep>(first, Upkeep { .broken = true, .inspect_every = std::nullopt });
    r.emplace<Upkeep>(second, Upkeep { .inspect_every = std::nullopt });
    const auto near = park.staff(StaffRole::Mechanic, { 7, 0 });
    rct3::save::model::PeopleModel people;
    rct3::save::model::Staff& saved = people.staff.emplace_back();
    saved.kind = rct3::save::model::StaffKind::Mechanic;
    saved.task_flags = kInspectRidesTask | kFixRidesTask;
    const glm::vec3 start = park.world().paths.centre(NodeId { 0 }); // The path's first tile, its far end
    saved.person.position = { start.x, start.y, start.z };
    saved.work = rct3::save::model::MechanicWork { .jobs = { { .attraction = { 11 }, .tasks = kFixRidesTask }, { .attraction = { 12 }, .tasks = kInspectRidesTask } } };
    const entt::entity mechanic = import_staff(&park.world(), &people)[0];
    CHECK(r.get<Upkeep>(second).called); // To be inspected, so due
    park.run(1);
    CHECK(r.get<Upkeep>(first).mechanic == mechanic);
    CHECK(r.get<Upkeep>(second).mechanic == entt::null); // Waiting for them, the nearer mechanic free as it is
    CHECK(park.run_until([&] { return r.get<Upkeep>(second).mechanic == mechanic; }, 600));
    CHECK_FALSE(r.get<Upkeep>(first).broken);
    CHECK(r.get<Staff>(near).ride == entt::null);
    CHECK_FALSE(r.all_of<staff::Jobs>(mechanic)); // Done with the list
}
