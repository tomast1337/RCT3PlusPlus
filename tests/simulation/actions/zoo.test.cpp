// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "park/build_catalogue.hpp"
#include "parkfile/park_file.hpp"
#include "simulation/actions/action.hpp"
#include "simulation/actions/queue.hpp"
#include "simulation/animal_care.hpp"
#include "simulation/animal_looks.hpp"
#include "simulation/animals.hpp"
#include "simulation/components.hpp"
#include "simulation/fence_wear.hpp"
#include "simulation/guests.hpp"
#include "simulation/park/finance.hpp"
#include "simulation/toys.hpp"

#include <algorithm>
#include <array>
#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::simulation::actions;
using ovl::animal::AnimalAge;

namespace
{
    /// A park of 6 by 3 flat tiles at height 4, owned but for the last column, with 10,000.00, whose build lists
    /// sell an adult male zebra at 800.00 and a fence at 10.00 a length, paying back 2.00.
    struct Park
    {
        simulation::SimWorld sim { };
        simulation::park::ParkState state { };
        save::model::ParkModel model { };
        save::model::RideModel rides { };
        simulation::Research research { };
        std::optional<std::vector<simulation::ResearchItem>> research_items { };
        std::optional<i64> ledger_month { };
        simulation::DayClock day_clock { };
        rct3::park::CarriedKinds carried { };
        std::vector<save::model::StallIndex> unjoined_stalls { };
        std::vector<rct3::park::track::TrackRules> track_rules { };
        std::vector<std::optional<rct3::park::track::TrackCourse>> courses { };
        rct3::park::pools::PoolMap pools { };
        std::optional<save::model::RideIndex> building { };
        std::vector<save::model::RideIndex> readying { };
        std::vector<save::model::RideShow> shows { };
        save::model::PeopleModel people { };
        std::vector<entt::entity> staff_walkers { };
        std::vector<rct3::park::person::Outfit> wardrobe { };
        usize costumes_given = 0;
        bool simulating = true;
        std::vector<save::model::PlacedObject> objects { };
        Changed changed { };
        save::model::TerrainGrid grid { };
        save::model::EnclosureMap enclosures { };
        std::map<save::model::RideIndex, simulation::TrainKind> train_kinds { };
        std::map<save::model::RideIndex, std::vector<rct3::park::object::CarFit>> car_fits { };
        rct3::park::object::ObjectModels models { };
        std::unordered_set<u64> placed { };
        std::vector<save::model::BinState> bins { };
        std::vector<save::model::SignState> signs { };
        save::model::AdvertList adverts { };
        bool sandbox = false;
        std::vector<save::model::PathTile> paths { };
        save::model::WaterLayer water { };
        std::vector<save::model::Waterfall> waterfalls { };
        simulation::actions::GroundStroke stroke { };
        std::vector<rct3::park::path::PathStyle> path_styles { };
        std::vector<rct3::park::pools::PoolExtra> pool_extras { };
        std::vector<rct3::park::BuildItem> items { };
        std::vector<std::string> show_tricks { };
        std::map<std::string, rct3::park::track::PieceCatalogue, std::less<>> track_catalogues { };
        std::map<std::string, std::vector<std::string>, std::less<>> platform_names { };
        World world { .sim = sim,
                      .park = state,
                      .model = model,
                      .rides = rides,
                      .research = research,
                      .research_items = research_items,
                      .ledger_month = ledger_month,
                      .day_clock = day_clock,
                      .carried = carried,
                      .unjoined_stalls = unjoined_stalls,
                      .track_rules = track_rules,
                      .courses = courses,
                      .pools = pools,
                      .building = building,
                      .readying = readying,
                      .shows = shows,
                      .people = people,
                      .staff_walkers = staff_walkers,
                      .wardrobe = wardrobe,
                      .costumes_given = costumes_given,
                      .simulating = simulating,
                      .objects = objects,
                      .changed = changed,
                      .grid = grid,
                      .enclosures = enclosures,
                      .train_kinds = train_kinds,
                      .car_fits = car_fits,
                      .models = models,
                      .placed = placed,
                      .bins = bins,
                      .signs = signs,
                      .adverts = adverts,
                      .sandbox = sandbox,
                      .paths = paths,
                      .water = water,
                      .waterfalls = waterfalls,
                      .stroke = stroke,
                      .path_styles = path_styles,
                      .pool_extras = pool_extras,
                      .build_items = items,
                      .show_tricks = show_tricks,
                      .track_catalogues = track_catalogues,
                      .platform_names = platform_names };

        Park()
        {
            state.cash = units::Money { 1'000'000 };
            grid.width = 6;
            grid.height = 3;
            grid.tile_size_x = 4;
            grid.tile_size_z = 4;
            grid.cells.resize(18);
            for (usize i = 0; i < grid.cells.size(); ++i)
            {
                grid.cells[i].corners.fill(4);
                if (i % 6 != 5)
                    grid.cells[i].flags = static_cast<u8>(save::model::TileFlag::Owned);
            }
            items.push_back({ .price = units::Money { 80'000 }, .symbol = "Zebra", .overlay = "Animals", .kind = rct3::park::BuildKind::Animal, .age = AnimalAge::AdultMale });
            items.push_back({ .price = units::Money { 1'000 }, .refund = units::Money { -200 }, .symbol = "Wire", .kind = rct3::park::BuildKind::EnclosureFence });
            items.push_back({ .price = units::Money { 5'000 }, .symbol = "Ball", .overlay = "Items", .wear = 0.1f, .kind = rct3::park::BuildKind::AnimalToy });
        }

        /// A zebra standing on tile 1,1, out of its crate.
        entt::entity zebra()
        {
            const simulation::Animal animal { .species = "Zebra", .overlay = "Animals", .name = "Zed", .male = true };
            const entt::entity e = simulation::add_animal(&sim, &animal, { 6, 4, 6 });
            sim.registry.get<simulation::Animal>(e).job = simulation::AnimalJob::Idle;
            return e;
        }
    };
} // namespace

TEST_CASE("an animal bought is paid for, named one of its names, and comes down in its crate")
{
    Park p;
    const BuyAnimal buy { .symbol = "Zebra", .overlay = "Animals", .age = AnimalAge::AdultMale, .at = { 1, 1 }, .names = { "Zak the Zebra", "Zed the Zebra" }, .plain_name = "Zebra" };
    const Action action { buy };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.state.cash == units::Money { 1'000'000 - 80'000 });
    const auto animals = p.sim.registry.view<const simulation::Animal>();
    REQUIRE(animals.size() == 1);
    const simulation::Animal& a = animals.get<const simulation::Animal>(animals.front());
    CHECK((a.name == "Zak the Zebra" || a.name == "Zed the Zebra"));
    CHECK(a.job == simulation::AnimalJob::Crated);
    CHECK(a.male);
    CHECK(p.sim.registry.all_of<simulation::AnimalCare>(animals.front()));
    REQUIRE(p.changed.zoo.size() == 1);
    CHECK(p.changed.zoo[0].by == ZooChanged::By::Bought);
    CHECK(p.changed.zoo[0].cost == units::Money { 80'000 });
}

TEST_CASE("an animal is refused off the park's land, of a kind not sold, or when the park cannot pay")
{
    Park p;
    const BuyAnimal buy_animal { .symbol = "Zebra", .overlay = "Animals", .age = AnimalAge::AdultMale, .at = { 5, 1 } };
    CHECK(check(&p.world, &buy_animal).error() == Refusal::Forbidden);
    const BuyAnimal zebra_missing { .symbol = "Zebra", .overlay = "Animals", .age = AnimalAge::YoungFemale, .at = { 1, 1 } };
    CHECK(check(&p.world, &zebra_missing).error() == Refusal::Missing);
    p.state.cash = units::Money { 100 };
    ActionQueue queue;
    ask(&queue, &p.sim, BuyAnimal { .symbol = "Zebra", .overlay = "Animals", .age = AnimalAge::AdultMale, .at = { 1, 1 } });
    apply_due(&queue, &p.world);
    CHECK(p.sim.registry.view<const simulation::Animal>().empty());
    CHECK(std::ranges::contains(p.state.messages.list, simulation::park::kCannotPayKey, &simulation::park::ParkMessage::text_key));
}

TEST_CASE("an enclosure drawn takes in the tiles, its fence paid for; taken out, the fence is paid back")
{
    Park p;
    const Action action { Enclose { .fence = "Wire", .from = { 1, 0 }, .to = { 2, 1 } } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.enclosures.at(1, 0).has_value());
    CHECK(p.enclosures.at(2, 1).has_value());
    CHECK_FALSE(p.enclosures.at(3, 1).has_value());
    const units::Money paid = units::Money { 1'000'000 } - *p.state.cash;
    CHECK(paid > units::Money { });
    REQUIRE(p.changed.zoo.size() == 1);
    CHECK(p.changed.zoo[0].cost == paid);

    SUBCASE("taken out")
    {
        const Action delete_fence { Enclose { .fence = std::string(rct3::park::kEnclosureDelete), .from = { 1, 0 }, .to = { 2, 1 } } };
        REQUIRE(simulation::actions::apply(&p.world, &delete_fence));
        CHECK_FALSE(p.enclosures.at(1, 0).has_value());
        CHECK(*p.state.cash > units::Money { 1'000'000 } - paid);
    }
    SUBCASE("refused with a fence not sold, or where nothing would change")
    {
        const Enclose enclose { .fence = "Brick", .from = { 3, 0 }, .to = { 3, 0 } };
        CHECK(check(&p.world, &enclose).error() == Refusal::Missing);
        const Enclose outside_fence { .fence = "Wire", .from = { 5, 0 }, .to = { 5, 2 } };
        CHECK(check(&p.world, &outside_fence).error() == Refusal::NothingToDo); // Not the park's
        const Enclose same_fence { .fence = "Wire", .from = { 1, 0 }, .to = { 2, 1 } };
        CHECK(check(&p.world, &same_fence).error() == Refusal::NothingToDo);
    }
}

TEST_CASE("an animal is sold out of its crate, released when grown and well, and renamed with a name not blank")
{
    Park p;
    const entt::entity z = p.zebra();
    const RenameAnimal rename_animal { .animal = z, .name = " " };
    CHECK(check(&p.world, &rename_animal).error() == Refusal::NothingToDo);
    const Action action { RenameAnimal { .animal = z, .name = "Ziggy" } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.sim.registry.get<simulation::Animal>(z).name == "Ziggy");

    SUBCASE("sold, it is gone and the money comes in")
    {
        p.sim.registry.get<simulation::Animal>(z).job = simulation::AnimalJob::Crated;
        CHECK(check(&p.world, SellAnimal { .animal = z }).error() == Refusal::Forbidden); // Still in its crate
        p.sim.registry.get<simulation::Animal>(z).job = simulation::AnimalJob::Idle;
        const Action sell { SellAnimal { .animal = z } };
        REQUIRE(simulation::actions::apply(&p.world, &sell));
        CHECK_FALSE(p.sim.registry.valid(z));
        CHECK(*p.state.cash > units::Money { 1'000'000 });
        CHECK(check(&p.world, SellAnimal { .animal = z }).error() == Refusal::Missing);
    }
    SUBCASE("sold, its young stay, and the park saves with them, their father none")
    {
        const simulation::Animal foal_record { .species = "Zebra", .overlay = "Animals", .name = "Zia", .adult = false, .father = z };
        const entt::entity foal = simulation::add_animal(&p.sim, &foal_record, { 6, 4, 6 });
        const Action sell { SellAnimal { .animal = z } };
        REQUIRE(simulation::actions::apply(&p.world, &sell));
        REQUIRE(p.sim.registry.valid(foal));
        const auto read = parkfile::read_park_file(parkfile::write_park_file(&p.sim));
        REQUIRE_MESSAGE(read, read.error());
        CHECK(read->registry.get<simulation::Animal>(foal).father == entt::null);
    }
    SUBCASE("released; a young one is not, the player told in a box")
    {
        p.sim.registry.get<simulation::Animal>(z).adult = false;
        const Outcome refused = check(&p.world, ReleaseAnimal { .animal = z });
        REQUIRE_FALSE(refused);
        CHECK(refused.error().shown == Refusal::Shown::Box);
        p.sim.registry.get<simulation::Animal>(z).adult = true;
        const Action release { ReleaseAnimal { .animal = z } };
        REQUIRE(simulation::actions::apply(&p.world, &release));
        CHECK_FALSE(p.sim.registry.valid(z));
    }
}

TEST_CASE("a dart puts an escaped animal to sleep, and a crate set down opens on a click")
{
    Park p;
    const entt::entity z = p.zebra();
    CHECK(check(&p.world, TranquiliseAnimal { .animal = z }).error() == Refusal::NothingToDo); // Not escaped
    p.sim.registry.get<simulation::Animal>(z).escaped = true;
    const Action action { TranquiliseAnimal { .animal = z } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.sim.registry.get<simulation::Animal>(z).job == simulation::AnimalJob::Tranquilised);
    p.sim.registry.get<simulation::Animal>(z).job = simulation::AnimalJob::Crated;
    const Action open_crate { OpenCrate { .animal = z } };
    REQUIRE(simulation::actions::apply(&p.world, &open_crate));
    CHECK(p.sim.registry.get<simulation::Animal>(z).job == simulation::AnimalJob::Idle);
    CHECK(check(&p.world, OpenCrate { .animal = z }).error() == Refusal::NothingToDo);
}

TEST_CASE("an animal picked up goes into its crate, carried unseen, and set down into the enclosure under it")
{
    Park p;
    const entt::entity z = p.zebra();
    p.sim.registry.get<simulation::Animal>(z).escaped = true;
    const Action action { Enclose { .fence = "Wire", .from = { 3, 0 }, .to = { 4, 2 } } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(check(&p.world, SetDown { .who = z, .at = { 14, 4, 6 } }).error() == Refusal::Missing); // Not held
    const Action pick_up_zebra { PickUp { .who = z } };
    REQUIRE(simulation::actions::apply(&p.world, &pick_up_zebra));
    CHECK(p.sim.registry.all_of<simulation::Held>(z));
    CHECK(p.changed.zoo.back().by == ZooChanged::By::PickedUp);
    CHECK(p.changed.zoo.back().at == glm::vec3 { 6, 4, 6 });
    const PickUp pick_up { .who = z };
    CHECK(check(&p.world, &pick_up).error() == Refusal::Forbidden); // Held already
    const Action set_down { SetDown { .who = z, .at = { 14, 4, 6 } } };
    REQUIRE(simulation::actions::apply(&p.world, &set_down));
    CHECK_FALSE(p.sim.registry.all_of<simulation::Held>(z));
    const simulation::Animal& a = p.sim.registry.get<simulation::Animal>(z);
    CHECK(a.enclosure == p.enclosures.at(3, 1));
    CHECK_FALSE(a.escaped);
    CHECK(p.sim.registry.get<simulation::Pose>(z).position == glm::vec3 { 14, 4, 6 });
}

TEST_CASE("an animal moved into an enclosure whose fence is too weak for it has the park warn")
{
    Park p;
    p.items[0].strength = 2; // The zebra needs more than the wire holds
    const entt::entity z = p.zebra();
    const Action enclose { Enclose { .fence = "Wire", .from = { 3, 0 }, .to = { 4, 2 } } };
    REQUIRE(simulation::actions::apply(&p.world, &enclose));
    const auto warned = [&] { return std::ranges::count(p.state.messages.list, "Thought_PI_FenceUnsuitable1", &simulation::park::ParkMessage::text_key); };
    const Action pick_up { PickUp { .who = z } };
    const Action set_down_outside { SetDown { .who = z, .at = { 6, 4, 6 } } };
    REQUIRE(simulation::actions::apply(&p.world, &pick_up));
    REQUIRE(simulation::actions::apply(&p.world, &set_down_outside));
    CHECK(warned() == 0); // Outside every enclosure
    const Action set_down_inside { SetDown { .who = z, .at = { 14, 4, 6 } } };
    REQUIRE(simulation::actions::apply(&p.world, &pick_up));
    REQUIRE(simulation::actions::apply(&p.world, &set_down_inside));
    CHECK(warned() == 1);

    p.items[1].strength = 2; // A fence as strong as it needs says nothing
    REQUIRE(simulation::actions::apply(&p.world, &pick_up));
    REQUIRE(simulation::actions::apply(&p.world, &set_down_inside));
    CHECK(warned() == 1);
}

TEST_CASE("an animal house's keeper is called, and its feeding times set, by its placed object")
{
    Park p;
    CHECK(check(&p.world, CallKeeper { .house = 7 }).error() == Refusal::Missing);
    CHECK(check(&p.world, FeedAnimals { .house = 7, .schedule = simulation::FeedingSchedule::Often }).error() == Refusal::Missing);
    const simulation::AnimalHouse animal_house { .object = 7, .troughs = { 6, 4, 6 } };
    const entt::entity keeper = simulation::add_animal_house(&p.sim, &animal_house, { 6, 4, 6 });
    const entt::entity house = p.sim.registry.get<simulation::KeeperDuty>(keeper).house;
    const Action action { FeedAnimals { .house = 7, .schedule = simulation::FeedingSchedule::Often } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.sim.registry.get<simulation::AnimalHouse>(house).schedule == simulation::FeedingSchedule::Often);
    CHECK(check(&p.world, CallKeeper { .house = 7 }).has_value());
}

TEST_CASE("a toy is bought into an enclosure and taken away for nothing")
{
    Park p;
    const Action action { Enclose { .fence = "Wire", .from = { 1, 0 }, .to = { 2, 1 } } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    const units::Money before = *p.state.cash;
    const PlaceToy place_toy { .symbol = "Ball", .overlay = "Items", .at = { 3, 1 } };
    CHECK(check(&p.world, &place_toy).error() == Refusal::Forbidden); // Outside every enclosure
    const PlaceToy tyre_missing { .symbol = "Tyre", .overlay = "Items", .at = { 1, 1 } };
    CHECK(check(&p.world, &tyre_missing).error() == Refusal::Missing);
    const Action place_ball { PlaceToy { .symbol = "Ball", .overlay = "Items", .at = { 1, 1 } } };
    REQUIRE(simulation::actions::apply(&p.world, &place_ball));
    CHECK(*p.state.cash == before - units::Money { 5'000 });
    const auto toys = p.sim.registry.view<const simulation::Toy>();
    REQUIRE(toys.size() == 1);
    const entt::entity toy = toys.front();
    CHECK(toys.get<const simulation::Toy>(toy).enclosure == p.enclosures.at(1, 1));
    CHECK(toys.get<const simulation::Toy>(toy).wear.value == doctest::Approx(0.1f));
    CHECK(p.changed.zoo.back().by == ZooChanged::By::Toy);
    CHECK(p.changed.zoo.back().cost == units::Money { 5'000 });

    SUBCASE("taken away, paying nothing back")
    {
        const Action remove_ball { RemoveToy { .toy = toy } };
        REQUIRE(simulation::actions::apply(&p.world, &remove_ball));
        CHECK_FALSE(p.sim.registry.valid(toy));
        CHECK(*p.state.cash == before - units::Money { 5'000 });
        CHECK(check(&p.world, RemoveToy { .toy = toy }).error() == Refusal::Missing);
    }
    SUBCASE("refused when the park cannot pay")
    {
        p.state.cash = units::Money { 100 };
        const PlaceToy ball_too_dear { .symbol = "Ball", .overlay = "Items", .at = { 1, 1 } };
        CHECK(check(&p.world, &ball_too_dear).error() == Refusal::CannotAfford);
    }
}

TEST_CASE("an animal's adoption fee is set to one of the fees on offer, and the adopters see it")
{
    Park p;
    const entt::entity z = p.zebra();
    CHECK(check(&p.world, SetAdoptionFee { .animal = entt::null, .fee = { 200 } }).error() == Refusal::Missing);
    CHECK(check(&p.world, SetAdoptionFee { .animal = z, .fee = { 100 } }).error() == Refusal::NothingToDo); // Already its fee
    CHECK(check(&p.world, SetAdoptionFee { .animal = z, .fee = { 75 } }).error() == Refusal::Forbidden);
    CHECK(check(&p.world, SetAdoptionFee { .animal = z, .fee = { 1025 } }).error() == Refusal::Forbidden);
    CHECK(check(&p.world, SetAdoptionFee { .animal = z, .fee = { 210 } }).error() == Refusal::Forbidden); // Off the steps
    const Action action { SetAdoptionFee { .animal = z, .fee = { 225 } } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.sim.registry.get<simulation::Adoption>(z).fee == units::Money { 225 });
    CHECK(p.world.changed.zoo.back().by == ZooChanged::By::Fee);
    CHECK(check(&p.world, SetAdoptionFee { .animal = z, .fee = { 225 } }).error() == Refusal::NothingToDo);
}

TEST_CASE("an enclosure's fence is set to be looked over at another interval, and has a mechanic called to it")
{
    Park p;
    const Action enclose { Enclose { .fence = "Wire", .from = { 1, 0 }, .to = { 2, 1 } } };
    REQUIRE(simulation::actions::apply(&p.world, &enclose));
    const i32 pen = *p.enclosures.at(1, 0);
    CHECK(check(&p.world, SetFenceInspection { .enclosure = pen, .every = simulation::kRoomInspection }).error() == Refusal::NothingToDo);
    CHECK(check(&p.world, SetFenceInspection { .enclosure = pen, .every = simulation::kInspectionSeconds.size() }).error() == Refusal::Forbidden);
    CHECK(check(&p.world, SetFenceInspection { .enclosure = pen + 1, .every = 0 }).error() == Refusal::Missing);
    const Action hourly { SetFenceInspection { .enclosure = pen, .every = 4 } };
    REQUIRE(simulation::actions::apply(&p.world, &hourly));
    CHECK(simulation::fence_care(&p.sim, pen)->inspect_every == 4);
    const Action call { CallFenceMechanic { .enclosure = pen } };
    REQUIRE(simulation::actions::apply(&p.world, &call));
    CHECK(simulation::fence_care(&p.sim, pen)->called);
    CHECK(check(&p.world, CallFenceMechanic { .enclosure = -1 }).error() == Refusal::Missing);
}

TEST_CASE("taking on a challenge to catch escaped animals lets its animals loose on open land outside the enclosures, once")
{
    Park p;
    // The first three columns are one enclosure, the next is path; the last is not the park's.
    p.enclosures = { .cols = 6, .rows = 3, .tiles = std::vector<std::optional<i32>>(18), .fences = { "Wire" } };
    for (usize i = 0; i < p.enclosures.tiles.size(); ++i)
        if (i % 6 < 3)
            p.enclosures.tiles[i] = 0;
    for (u8 row = 0; row < 3; ++row)
        p.paths.push_back({ .col = 3, .row = row });
    p.model.objectives.conditions = {
        { .kind = save::model::ConditionKind::EscapedAnimals, .value = 3, .animals = save::model::AnimalTarget { }, .challenge = 7 },
        { .kind = save::model::ConditionKind::EscapedAnimals, .value = 5, .animals = save::model::AnimalTarget { }, .challenge = 8 },
    };
    const auto names = [](const rct3::park::BuildItem* kind) { return std::vector<std::string> { kind->symbol + " the Bold" }; };
    let_loose(&p.world, 7, names);
    const auto animals = p.sim.registry.view<const simulation::Animal, const simulation::Pose>();
    CHECK(std::ranges::distance(animals) == 3);
    for (const entt::entity e : animals)
    {
        const simulation::Animal& a = animals.get<const simulation::Animal>(e);
        CHECK(a.species == "Zebra");
        CHECK(a.name == "Zebra the Bold");
        CHECK(a.adult);
        CHECK(a.escaped);
        CHECK(a.job == simulation::AnimalJob::Idle);
        CHECK(p.sim.registry.all_of<simulation::AnimalCare>(e));
        const f32 x = animals.get<const simulation::Pose>(e).position.x;
        CHECK(x > 16); // Past the enclosure's three columns of 4 and the path
        CHECK(x < 20); // Short of the column the park does not own
    }
    CHECK(p.model.objectives.conditions[0].animals->started);
    CHECK_FALSE(p.model.objectives.conditions[1].animals->started);
    let_loose(&p.world, 7, names);
    CHECK(std::ranges::distance(animals) == 3);
}

TEST_CASE("a guest on the road outside the park is not picked up, and nobody is set down off the park's land")
{
    Park p;
    entt::registry& r = p.sim.registry;
    const entt::entity guest = r.create();
    r.emplace<simulation::Pose>(guest, simulation::Pose { .position = { 6, 4, 6 } });
    r.emplace<simulation::Stride>(guest);
    r.emplace<simulation::Dice>(guest);
    r.emplace<simulation::Errand>(guest);
    r.emplace<simulation::Outside>(guest);
    const PickUp pick_up { .who = guest };
    const Outcome refused = check(&p.world, &pick_up);
    REQUIRE_FALSE(refused);
    CHECK(refused.error() == Refusal::Forbidden);
    CHECK(refused.error().told == kOutsideParkKey);
    r.remove<simulation::Outside>(guest);
    CHECK(check(&p.world, &pick_up));
    r.emplace<simulation::Held>(guest);
    CHECK(check(&p.world, SetDown { .who = guest, .at = { 22, 4, 6 } }).error() == Refusal::Forbidden); // Column 5, not the park's
    CHECK(check(&p.world, SetDown { .who = guest, .at = { 6, 4, 6 } }));
}
