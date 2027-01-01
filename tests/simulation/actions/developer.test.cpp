// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "park/object/mesh.hpp"
#include "simulation/actions/action.hpp"
#include "simulation/components.hpp"
#include "simulation/guest_edits.hpp"
#include "simulation/guests.hpp"

#include <doctest/doctest.h>
#include <utility>

using namespace rct3;
using namespace rct3::simulation::actions;

namespace
{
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
        std::vector<rct3::park::BuildItem> build_items { };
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
                      .build_items = build_items,
                      .show_tricks = show_tricks,
                      .track_catalogues = track_catalogues,
                      .platform_names = platform_names };
    };
} // namespace

TEST_CASE("developer actions are marked for the host alone")
{
    CHECK(UseDeveloperTool::kHostOnly);
    CHECK(SetParkValues::kHostOnly);
}

TEST_CASE("money added counts as a cheat, and a park without money is refused it")
{
    Park p;
    p.state.cash = units::Money { 500 };
    const Action action { UseDeveloperTool { .tool = DeveloperTool::AddMoney, .amount = 1000 } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.state.cash == units::Money { 1500 });
    CHECK(p.state.cheats_used);
    p.state.cash = std::nullopt;
    CHECK(simulation::actions::apply(&p.world, &action).error() == Refusal::Missing);
}

TEST_CASE("buying all land takes every tile on sale for nothing, and its boundary is to be built again")
{
    Park p;
    constexpr auto kForSale = std::to_underlying(save::model::TileFlag::ForSale);
    constexpr auto kRights = std::to_underlying(save::model::TileFlag::RightsOnly);
    p.grid.width = 3;
    p.grid.height = 1;
    p.grid.cells = { { .flags = kForSale }, { .flags = kForSale | kRights }, { .flags = 0 } };
    p.state.cash = units::Money { 0 };
    CHECK(simulation::actions::apply(&p.world, UseDeveloperTool { .tool = DeveloperTool::BuyAllLand }) == 2);
    CHECK(p.grid.cells[0].has(save::model::TileFlag::Owned));
    CHECK(p.grid.cells[1].has(save::model::TileFlag::Owned));
    CHECK_FALSE(p.grid.cells[2].has(save::model::TileFlag::Owned));
    CHECK(p.state.cash == units::Money { 0 });
    CHECK(p.changed.land_owned);
}

TEST_CASE("research finished at once invents what is left, and waits for the build lists")
{
    Park p;
    CHECK(simulation::actions::check(&p.world, UseDeveloperTool { .tool = DeveloperTool::FinishResearch }).error() == Refusal::Missing);
    p.model.content.entries = { { .id = 7 }, { .id = 8 } };
    p.research_items = std::vector<simulation::ResearchItem> { { .id = 7 }, { .id = 8 } };
    CHECK(simulation::actions::apply(&p.world, UseDeveloperTool { .tool = DeveloperTool::FinishResearch }) == 2);
    CHECK(p.model.content.entries[0].invented);
    CHECK(p.model.content.entries[1].invented);
    CHECK(p.changed.invented);
}

TEST_CASE("stall items take back their kind's name, once")
{
    Park p;
    p.rides.stalls.emplace_back().items = { { .name = "Fizz" }, { .name = "%ME%" } };
    CHECK(simulation::actions::apply(&p.world, UseDeveloperTool { .tool = DeveloperTool::ResetItemNames }) == 1);
    CHECK(p.rides.stalls[0].items[0].name == "%ME%");
    CHECK(simulation::actions::apply(&p.world, UseDeveloperTool { .tool = DeveloperTool::ResetItemNames }) == 0);
}

TEST_CASE("the developer switches count only when they turn")
{
    Park p;
    SUBCASE("slow guests")
    {
        CHECK(simulation::actions::apply(&p.world, UseDeveloperTool { .tool = DeveloperTool::SlowGuests, .amount = 4 }) == 1);
        CHECK(p.sim.guest_slowdown == 4);
        CHECK(simulation::actions::apply(&p.world, UseDeveloperTool { .tool = DeveloperTool::SlowGuests, .amount = 4 }) == 0);
        CHECK(simulation::actions::apply(&p.world, UseDeveloperTool { .tool = DeveloperTool::SlowGuests, .amount = 0 }) == 1);
        CHECK(p.sim.guest_slowdown == 1);
    }
    SUBCASE("parties huddle often")
    {
        CHECK(simulation::actions::apply(&p.world, UseDeveloperTool { .tool = DeveloperTool::PartiesHuddleOften, .amount = 1 }) == 1);
        CHECK(p.sim.parties_huddle_often);
        CHECK(simulation::actions::apply(&p.world, UseDeveloperTool { .tool = DeveloperTool::PartiesHuddleOften, .amount = 1 }) == 0);
    }
}

TEST_CASE("parties are let in only at a gate, and cash goes to every guest still in")
{
    Park p;
    const Action action { UseDeveloperTool { .tool = DeveloperTool::AdmitParties, .amount = 3 } };
    CHECK(simulation::actions::apply(&p.world, &action).error() == Refusal::Missing);
    const entt::entity in = p.sim.registry.create();
    p.sim.registry.emplace<simulation::Wallet>(in);
    const entt::entity gone = p.sim.registry.create();
    p.sim.registry.emplace<simulation::Wallet>(gone);
    p.sim.registry.emplace<simulation::Left>(gone);
    CHECK(simulation::actions::apply(&p.world, UseDeveloperTool { .tool = DeveloperTool::GiveEveryoneCash, .amount = 250 }) == 1);
    CHECK(p.sim.registry.get<simulation::Wallet>(in).cash == units::Money { 250 });
    CHECK(p.sim.registry.get<simulation::Wallet>(gone).cash == units::Money { 0 });
}

TEST_CASE("the park's live values are set outright, each given one alone")
{
    Park p;
    p.state.cash = units::Money { 100 };
    const Action action { SetParkValues { .rating = 0.75f } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.state.rating == 0.75f);
    CHECK(p.state.cash == units::Money { 100 });
    CHECK(p.state.cheats_used);
    const Action negative_loan { SetParkValues { .loan = units::Money { -5 } } };
    REQUIRE(simulation::actions::apply(&p.world, &negative_loan));
    CHECK(p.state.loan == units::Money { 0 });
    const Action open_hours { SetParkValues { .hours = std::pair { 540, 1260 } } };
    REQUIRE(simulation::actions::apply(&p.world, &open_hours));
    CHECK(p.model.park.opening_minutes == 540);
    CHECK(p.model.park.closing_minutes == 1260);
    const Action snowstorm { SetParkValues { .weather = save::model::WeatherType::Snowstorm } };
    REQUIRE(simulation::actions::apply(&p.world, &snowstorm));
    CHECK(p.state.weather == save::model::WeatherType::Snowstorm);
    CHECK(p.state.forecast == save::model::WeatherType::Snowstorm);
    const Action morning { SetParkValues { .time_of_day = 0.25f } };
    REQUIRE(simulation::actions::apply(&p.world, &morning));
    CHECK(p.day_clock.time == 0.25f);
    CHECK(p.day_clock.shown == 0.25f);
}

TEST_CASE("a value the park does not keep is refused")
{
    Park p;
    const Action action { SetParkValues { .cash = units::Money { 100 } } };
    CHECK(simulation::actions::apply(&p.world, &action).error() == Refusal::Missing);
    const Action set_fee { SetParkValues { .entrance_fee = units::Money { 100 } } };
    CHECK(simulation::actions::apply(&p.world, &set_fee).error() == Refusal::Missing);
    CHECK_FALSE(p.state.cheats_used);
}

TEST_CASE("a guest's page is renamed and coloured by the id it is saved under")
{
    Park p;
    p.people.guests.emplace_back().person.id = 42;
    const save::model::Person& kept = p.people.guests[0].person;
    const Action action { ChangeGuest { .guest = 42, .text = "Pat" } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(kept.name == "Pat");
    const Action no_change { ChangeGuest { .guest = 42 } };
    CHECK(simulation::actions::apply(&p.world, &no_change).error() == Refusal::NothingToDo);
    const Action recolour { ChangeGuest { .guest = 42, .setting = GuestSetting::Colour, .value = 5, .pot = 3 } };
    REQUIRE(simulation::actions::apply(&p.world, &recolour));
    CHECK(kept.appearance.palettes[3] == 5);
    CHECK(p.changed.dressed_guests == std::vector<save::model::PeopleObjectId> { 42 });
    const Action rename_missing { ChangeGuest { .guest = 7, .text = "Pat" } };
    CHECK(simulation::actions::apply(&p.world, &rename_missing).error() == Refusal::Missing);
    CHECK_FALSE(p.state.cheats_used);
}

TEST_CASE("a name's cheat counts as one used, but for a name that does nothing")
{
    Park p;
    p.state.cash = units::Money { 0 };
    const Action action { UseNameCheat { .cheat = simulation::NameCheat::Nothing } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK_FALSE(p.state.cheats_used);
    const Action money_cheat { UseNameCheat { .cheat = simulation::NameCheat::Money } };
    REQUIRE(simulation::actions::apply(&p.world, &money_cheat));
    CHECK(p.state.cash == simulation::kCheatMoney);
    CHECK(p.state.cheats_used);
}

TEST_CASE("the passport's rules are the park's, and a gift or count it cannot keep is refused")
{
    Park p;
    const Action action { SetPassportRules { .stamps = 3 } };
    CHECK(simulation::actions::apply(&p.world, &action).error() == Refusal::Missing);
    p.sim.registry.ctx().emplace<simulation::PassportRules>();
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.sim.registry.ctx().get<simulation::PassportRules>().stamps_for_gift == 3);
    const Action no_stamps { SetPassportRules { .stamps = 0 } };
    CHECK(simulation::actions::apply(&p.world, &no_stamps).error() == Refusal::Forbidden);
    const Action unknown_gift { SetPassportRules { .gift = "NoSuchGift" } };
    CHECK(simulation::actions::apply(&p.world, &unknown_gift).error() == Refusal::Missing);
}

TEST_CASE("broken path items are replaced at once, paid for at their objects' prices")
{
    Park p;
    p.state.cash = units::Money { 1000 };
    const Action action { ReplaceBrokenItems { } };
    CHECK(simulation::actions::apply(&p.world, &action).error() == Refusal::NothingToDo);
    save::model::PlacedObject bin;
    bin.id = 5;
    bin.symbol = "bin";
    rct3::park::object::ObjectModel m;
    m.price = 300;
    p.models.emplace(rct3::park::object::model_key(&bin), m);
    p.objects.push_back(bin);
    const entt::entity item = p.sim.registry.create();
    p.sim.registry.emplace<simulation::PathItem>(item, simulation::PathItem { .broken = true, .object = 5 });
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK_FALSE(p.sim.registry.get<simulation::PathItem>(item).broken);
    CHECK(p.state.cash == units::Money { 700 });
}

TEST_CASE("queue signs shown or taken down go on the record for the ride's id")
{
    Park p;
    p.rides.rides.emplace_back().base.id = 9;
    const Action action { ShowQueueSigns { .ride = 9, .shown = false } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.changed.queue_signs == std::vector<std::pair<save::model::ObjectId, bool>> { { 9, false } });
    const Action show_signs { ShowQueueSigns { .ride = 10 } };
    CHECK(simulation::actions::apply(&p.world, &show_signs).error() == Refusal::Missing);
}

TEST_CASE("a gate is closed by its entity, and the editor changes a guest the simulation walks")
{
    Park p;
    auto& r = p.sim.registry;
    const entt::entity gate = r.create();
    r.emplace<simulation::ParkGate>(gate);
    const Action action { CloseGate { .gate = gate } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(r.get<simulation::ParkGate>(gate).closed);
    const Action close_gate { CloseGate { .gate = r.create() } };
    CHECK(simulation::actions::apply(&p.world, &close_gate).error() == Refusal::Missing);
    CHECK(CloseGate::kHostOnly);
    CHECK(EditGuest::kHostOnly);

    p.state.cheats_used = false;
    const entt::entity guest = r.create();
    r.emplace<simulation::Visitor>(guest);
    r.emplace<simulation::Wallet>(guest);
    r.emplace<simulation::Mood>(guest);
    r.emplace<simulation::Needs>(guest);
    const Action rename { EditGuest { .guest = guest, .text = "Lee" } };
    REQUIRE(simulation::actions::apply(&p.world, &rename));
    CHECK(r.get<simulation::Visitor>(guest).name == "Lee");
    CHECK_FALSE(p.state.cheats_used);
    const Action set_cash { EditGuest { .guest = guest, .edit = GuestEdit::Cash, .amount = 1234 } };
    REQUIRE(simulation::actions::apply(&p.world, &set_cash));
    CHECK(r.get<simulation::Wallet>(guest).cash == units::Money { 1234 });
    CHECK(p.state.cheats_used);
    const Action set_hunger { EditGuest { .guest = guest, .edit = GuestEdit::Level, .level = simulation::GuestLevel::Hunger, .share = 0.8f } };
    REQUIRE(simulation::actions::apply(&p.world, &set_hunger));
    CHECK(simulation::level_of(&r, guest, simulation::GuestLevel::Hunger)->value == doctest::Approx(0.8f));
    const Action set_taste { EditGuest { .guest = guest, .edit = GuestEdit::Taste, .share = 0.2f, .most = 0.6f } };
    REQUIRE(simulation::actions::apply(&p.world, &set_taste));
    CHECK(r.get<simulation::Taste>(guest).most.value == doctest::Approx(0.6f));
    const Action send_nowhere { EditGuest { .guest = guest, .edit = GuestEdit::SendTo, .amount = 77 } };
    CHECK(simulation::actions::apply(&p.world, &send_nowhere).error() == Refusal::Missing);
    const Action cheer_missing { EditGuest { .guest = r.create(), .edit = GuestEdit::Cheer } };
    CHECK(simulation::actions::apply(&p.world, &cheer_missing).error() == Refusal::Missing);
}

TEST_CASE("a display started or stopped is for whoever shows the park to put on")
{
    Park p;
    CHECK(simulation::actions::apply(&p.world, UseDeveloperTool { .tool = DeveloperTool::StartDisplay, .amount = 2 }) == 1);
    CHECK(p.changed.display == 2);
    (void)simulation::actions::apply(&p.world, UseDeveloperTool { .tool = DeveloperTool::StopDisplay });
    CHECK(p.changed.display == -1);
}
