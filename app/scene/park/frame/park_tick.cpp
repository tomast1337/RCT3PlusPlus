// SPDX-License-Identifier: GPL-3.0-or-later
#include "career/career_file.hpp"
#include "core/types.hpp"
#include "logging/log.hpp"
#include "park/item_category.hpp"
#include "park/object/models.hpp"
#include "profiling/profiler.hpp"
#include "save/model/park.hpp"
#include "save/model/people.hpp"
#include "save/model/rides.hpp"
#include "save/model/world.hpp"
#include "scene/enclosure_tools.hpp"
#include "scene/land_tools.hpp"
#include "scene/park/animal_sale.hpp"
#include "scene/park/attraction_state.hpp"
#include "scene/park/camera_controls.hpp"
#include "scene/park/debug_tab.hpp"
#include "scene/park/deleting.hpp"
#include "scene/park/footpaths.hpp"
#include "scene/park/frame/steps.hpp"
#include "scene/park/ground.hpp"
#include "scene/park/holding.hpp"
#include "scene/park/info_panel.hpp"
#include "scene/park/map_view.hpp"
#include "scene/park/patrol.hpp"
#include "scene/park/people.hpp"
#include "scene/park/questions.hpp"
#include "scene/park/ride_camera.hpp"
#include "scene/park/setup.hpp"
#include "scene/park/view.hpp"
#include "scene/pool_tools.hpp"
#include "scene/track/building.hpp"
#include "scene/track/trains.hpp"
#include "scene/zoo_animals.hpp"
#include "simulation/animals.hpp"
#include "simulation/awards.hpp"
#include "simulation/boat.hpp"
#include "simulation/challenges.hpp"
#include "simulation/components.hpp"
#include "simulation/fence_wear.hpp"
#include "simulation/galleries.hpp"
#include "simulation/guests.hpp"
#include "simulation/holding.hpp"
#include "simulation/opinion.hpp"
#include "simulation/park/billboards.hpp"
#include "simulation/park/campaigns.hpp"
#include "simulation/parties.hpp"
#include "simulation/rides.hpp"
#include "simulation/show_off.hpp"
#include "simulation/staff/patrol.hpp"
#include "simulation/stalls.hpp"
#include "simulation/swimming.hpp"
#include "simulation/systems.hpp"
#include "simulation/toys.hpp"
#include "simulation/tuning.hpp"
#include "simulation/vip.hpp"
#include "simulation/weather_cycle.hpp"
#include "strings/ascii.hpp"
#include "strings/unicode.hpp"
#include "ui/screens/info/attraction.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>
#include <future>
#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>

namespace rct3::scene::park::frame
{

    namespace
    {

        constexpr std::string_view kTapeFence = "KeepClearFence"; ///< Closes a broken ride off until it is fixed
        constexpr std::string_view kTapeFenceOverlay = "Style\\Vanilla\\style";

        /// Marks the simulated rides and stalls that do not fit the scenery round them, for the park's inspector.
        // shortcut: judged as the park opens and each month, so a ride or stall placed since waits till then; judge
        // on placing too if players notice.
        void judge_themes(ParkScene* scene)
        {
            const std::vector<u64> off = simulation::off_theme_attractions(&scene->rides, scene->objects, scene->build.items.get());
            for (auto [e, attraction] : scene->sim.registry.view<simulation::Attraction>().each())
                attraction.off_theme = attraction.saved != 0 && std::ranges::contains(off, attraction.saved);
            scene->themes_judged = true;
        }

        /// Research, once the build lists say what each item is. It goes by the calendar, so that a calendar set on by
        /// hand takes research with it.
        void advance_research(ParkScene* scene, const ui::InterfaceAssets* assets)
        {
            if (items_loaded(&scene->build))
            {
                const std::vector<rct3::park::BuildItem>& catalogue = scene->build.items.get();
                if (!scene->research_items)
                {
                    read_path_styles(&scene->footpaths, assets);
                    scene->research_items = simulation::research_items(&scene->park_model.content, catalogue, scene->footpaths.styles);
                }
                const usize had = scene->research.invented.size();
                simulation::step_research(&scene->research, scene->park.time - scene->research_time.value_or(scene->park.time), &*scene->research_items, &scene->park, &scene->park_model.finance, &scene->ledger_month, &scene->sim.gameplay);
                // Each new invention can be built from now on, and the player is told.
                for (usize i = had; i < scene->research.invented.size(); ++i)
                {
                    simulation::mark_invented(&scene->park_model.content, scene->shows, scene->research.invented[i]);
                    const auto entry = std::ranges::find(scene->park_model.content.entries, scene->research.invented[i], &save::model::AssetRequirement::id);
                    if (entry == scene->park_model.content.entries.end())
                        continue;
                    using save::model::AssetKind;
                    const auto item = content_item(&scene->park_model, &scene->build, entry->id);
                    const std::string_view key = entry->kind == AssetKind::Scenery ? simulation::kInventedSceneryKey : entry->kind == AssetKind::PathType ? simulation::kInventedPathKey : entry->kind == AssetKind::QueueType ? simulation::kInventedQueueKey : entry->kind == AssetKind::CarriedItem ? simulation::kInventedGoodsKey : simulation::kInventedKey;
                    // Named as its build list names it.
                    const std::u16string_view name = assets->strings->get_ignoring_case(content_name(&scene->park_model, &scene->build, &scene->footpaths, &scene->carried, entry->id));
                    simulation::park::post(&scene->park.messages, { .text_key = std::string(key), .subject_name = name.empty() ? entry->symbol : strings::to_utf8(name), .build_item = item });
                }
                if (scene->research.invented.size() != had)
                    scene->build.offer = rct3::park::BuildOffer(&scene->park_model.content);
                // shortcut: an open list shows the progress it had when opened; refresh it if players watch it grow.
                scene->build.researching = std::nullopt;
                if (const auto progress = simulation::research_progress(&scene->research, *scene->research_items))
                {
                    if (const auto item = content_item(&scene->park_model, &scene->build, progress->id))
                        scene->build.researching = std::pair { *item, progress->done };
                }
            }
            scene->research_time = scene->park.time;
        }

        /// Rates the park for the week, closes the week's figures for its graphs, and gives the month's awards.
        void close_park_week(ParkScene* scene)
        {
            // While the park runs, its own litter and lost guests count, and much litter is told to the player.
            const std::optional<i32> old = scene->simulate ? std::optional(simulation::old_litter(&scene->sim)) : std::nullopt;
            profiling::section("Rating", [&] {
                simulation::park::RatingInput in = simulation::park::rating_input(&scene->people, &scene->rides, &scene->park_model.awards, scene->park.time);
                if (old)
                {
                    in.old_litter = *old;
                    in.lost_guests = static_cast<i32>(std::ranges::distance(scene->sim.registry.view<const simulation::Lost, const simulation::Visitor>()));
                }
                simulation::park::rate_week(&scene->park, in);
            });
            if (old >= kLitterWarning)
                simulation::park::post(&scene->park.messages, { .text_key = "Thought_PI_Park_Litter1" });
            {
                // The week's figures for the park's graphs.
                std::array<i32, 3> ages { };
                for (const auto [e, visitor] : scene->sim.registry.view<const simulation::Visitor>(entt::exclude<simulation::Left>).each())
                    ++ages[static_cast<usize>(visitor.age)];
                const auto [intake, income] = week_totals(&scene->park, &scene->sim);
                const i64 cash = scene->park.cash.value_or(units::Money { }).value;
                auto& began = scene->week_began;
                const simulation::park::WeekFigures week {
                    .rating = static_cast<i32>(std::lround(scene->park.rating.value_or(0) * simulation::park::kMaxRating)),
                    .guests = scene->park.guests,
                    .adults = ages[static_cast<usize>(simulation::AgeGroup::Adult)],
                    .teenagers = ages[static_cast<usize>(simulation::AgeGroup::Teen)],
                    .children = ages[static_cast<usize>(simulation::AgeGroup::Child)],
                    .intake = static_cast<i32>(intake - began.intake),
                    .cash_less_loan = units::Money { cash } - scene->park.loan,
                    .income = units::Money { income - began.income },
                    .profit = units::Money { cash - began.cash },
                    .park_value = simulation::park::park_value(scene->park.guests, &scene->rides),
                    .publicity = scene->park.publicity + simulation::park::campaigns_publicity(scene->park_model.campaigns),
                };
                simulation::park::close_week(&scene->park_model, &week);
                began = { .intake = intake, .income = income, .cash = cash };
            }
            // Awards, as each month begins, from the park as it runs. The month the park opens in is not judged.
            const bool new_month = scene->awards_month && scene->park.date.month != *scene->awards_month;
            scene->awards_month = scene->park.date.month;
            if (new_month && scene->simulate && scene->park_model.has_awards)
            {
                const entt::registry& r = scene->sim.registry;
                const save::model::Finance& money = scene->park_model.finance;
                simulation::AwardFigures f {
                    .guests = scene->park.guests,
                    .rating = static_cast<i32>(std::lround(scene->park.rating.value_or(0) * simulation::park::kMaxRating)),
                    .money = scene->park.cash.has_value(),
                    .fee_charged = scene->park.cash.has_value() && !money.unlimited() && !money.entrance_fee_fixed(),
                    .entrance_fee = { money.entrance_fee },
                    .fair_fee = simulation::fair_entrance_fee(&scene->sim),
                    .old_litter = simulation::old_litter(&scene->sim),
                };
                for (const entt::entity guest : r.view<const simulation::Thoughts, const simulation::Mood>())
                {
                    std::vector<simulation::ThoughtKind> had;
                    for (const simulation::Thought& t : r.get<const simulation::Thoughts>(guest).recent)
                        if (!std::ranges::contains(had, t.kind))
                            had.push_back(t.kind);
                    for (const simulation::ThoughtKind kind : had)
                        ++f.thoughts[kind];
                }
                std::vector<std::string_view> foods;
                for (const auto [e, attraction, shop] : r.view<const simulation::Attraction, const simulation::Shop>().each())
                {
                    ++f.stalls;
                    f.toilets += shop.product == simulation::Product::Toilet ? 1 : 0;
                    if (shop.product != simulation::Product::Food)
                        continue;
                    ++f.food_stalls;
                    // Kinds of food by the kind of stall selling it.
                    const auto stall = std::ranges::find(scene->rides.stalls, attraction.saved, [](const save::model::Stall& s) { return s.base.id; });
                    if (stall != scene->rides.stalls.end() && !std::ranges::contains(foods, std::string_view(stall->base.symbol)))
                        foods.push_back(stall->base.symbol);
                }
                f.food_kinds = static_cast<i32>(foods.size());
                for (usize i = 0; i < scene->rides.rides.size(); ++i)
                {
                    if (scene->rides.rides[i].base.demolished)
                        continue;
                    const save::model::Assessment& a = scene->rides.rides[i].assessment;
                    f.thrilling += a.valid && a.excitement > 5 && a.intensity > 5 ? 1 : 0;
                    const simulation::RideGroup group = i < scene->ride_groups.size() ? scene->ride_groups[i] : simulation::RideGroup::Other;
                    f.coasters += group == simulation::RideGroup::Coaster ? 1 : 0;
                    f.water_rides += group == simulation::RideGroup::Water ? 1 : 0;
                }
                for (const auto [e, upkeep] : r.view<const simulation::Upkeep>(entt::exclude<simulation::PoolDoor>).each())
                {
                    f.downtime.push_back(upkeep.downtime_share() * units::kPercent);
                    f.reliability += upkeep.reliability.value * units::kPercent;
                    const auto* attraction = r.try_get<const simulation::Attraction>(e);
                    f.running += attraction != nullptr && attraction->open && !attraction->testing && !upkeep.broken ? 1 : 0;
                }
                // Rides whose last crash the park still remembers.
                f.crashed = static_cast<i32>(std::ranges::count_if(scene->rides.rides, [](const save::model::Ride& ride) { return ride.base.time_since_crash.has_value(); }));
                f.coaster_dangers = scene->park_model.awards.dangerous_coaster_events.value_or(0);
                f.pool_dangers = scene->park_model.awards.dangerous_pool_events.value_or(0);
                if (items_loaded(&scene->build))
                {
                    f.themed = simulation::themed_attractions(&scene->rides, scene->objects, scene->build.items.get());
                    judge_themes(scene);
                }
                const std::span<const rct3::park::BuildItem> catalogue = loaded_items(&scene->build);
                for (const auto [e, animal] : r.view<const simulation::Animal>().each())
                {
                    if (animal.job == simulation::AnimalJob::Crated)
                        continue;
                    // The catalogue lists each kind's adult male, adult female, young male and young female in turn.
                    f32 rarity = 0;
                    usize nth = (animal.adult ? 0 : 2) + (animal.male ? 0 : 1);
                    for (const rct3::park::BuildItem& item : catalogue)
                        if (item.kind == rct3::park::BuildKind::Animal && strings::equals_ignoring_case(item.symbol, animal.species) && nth-- == 0)
                        {
                            rarity = item.rarity;
                            break;
                        }
                    f.animals.push_back({ .rarity = rarity, .health = animal.health.value, .young = !animal.adult });
                }
                if (!f.downtime.empty())
                    f.reliability /= static_cast<f32>(f.downtime.size());
                std::array<bool, 4> kinds { };
                for (const auto [e, staff] : r.view<const simulation::Staff>().each())
                {
                    ++f.staff;
                    if (const auto role = std::to_underlying(staff.role); role < kinds.size())
                        kinds[role] = true;
                }
                f.every_staff_kind = std::ranges::all_of(kinds, std::identity { });
                for (const i32 kind : simulation::award_month(&scene->park_model.awards, &f, &scene->sim.gameplay))
                {
                    const auto slot = static_cast<usize>(kind);
                    if (slot < scene->park_model.awards.prize_money.size())
                        simulation::park::book(&scene->park, &scene->park_model.finance, &scene->ledger_month, units::Money { -scene->park_model.awards.prize_money[slot] }, simulation::park::LedgerLine::PrizeMoney, simulation::park::Charge::Always);
                    simulation::park::post(&scene->park.messages, { .text_key = std::string(simulation::award_message(kind)), .award = kind });
                }
            }
        }

        /// The scenario's goals and challenges, checked as each day begins.
        void check_park_goals(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options)
        {
            if (const auto day = static_cast<i64>(std::floor(scene->park.time / (save::model::GameClock::kUnitsPerWeek / 7))); day != scene->goals_day)
            {
                const i64 days_passed = scene->goals_day ? day - *scene->goals_day : 0;
                scene->goals_day = day;
                std::vector<simulation::GoalRide> goal_rides;
                for (usize i = 0; i < scene->ride_groups.size() && i < scene->rides.rides.size(); ++i)
                    if (!scene->rides.rides[i].base.demolished)
                        goal_rides.push_back({ scene->ride_groups[i], &scene->rides.rides[i] });
                f32 health = 0;
                i32 animals = 0;
                std::vector<simulation::GoalAnimal> goal_animals;
                for (const auto [e, animal] : scene->sim.registry.view<const simulation::Animal>().each())
                {
                    health += animal.health.value;
                    ++animals;
                    goal_animals.push_back({ .species = animal.species, .born_here = animal.origin == simulation::AnimalOrigin::Bred });
                }
                // The ledger moved on to this month, so that the period before it is last month's.
                save::model::Finance& money = scene->park_model.finance;
                (void)simulation::park::ledger_month(&money, &scene->ledger_month, &scene->park.date);
                const save::model::LedgerPeriod last_month = money.ledger.size() > 1 ? money.ledger[1] : save::model::LedgerPeriod { };
                // The rides and stalls of each theme, counted only while a challenge running asks for them.
                save::model::ObjectiveSet& goals = scene->park_model.objectives;
                const auto running = std::ranges::find(goals.challenges, save::model::ChallengeState::Running, &save::model::Challenge::state);
                std::vector<i32> themed;
                if (running != goals.challenges.end() && std::ranges::any_of(goals.conditions, [&](const save::model::Condition& c) { return c.theme && c.challenge == running->challenge_id; }) && items_loaded(&scene->build))
                {
                    const std::map<std::string, i32, std::less<>> by_name = simulation::themed_attractions(&scene->rides, scene->objects, scene->build.items.get());
                    for (const rct3::park::BuildItem& item : scene->build.items.get())
                        if (const auto n = by_name.find(item.style); item.style_index && *item.style_index >= 0 && n != by_name.end())
                        {
                            themed.resize(std::max(themed.size(), static_cast<usize>(*item.style_index) + 1));
                            themed[static_cast<usize>(*item.style_index)] = n->second;
                        }
                }
                // The pools' swimmers, each counted at the complex whose room let them in; only clean water counts.
                const auto& reg = scene->sim.registry;
                std::map<entt::entity, i32> swimming;
                for (const auto [g, swimmer, errand] : reg.view<const simulation::Swimmer, const simulation::Errand>().each())
                    if (reg.valid(errand.target) && reg.all_of<simulation::PoolDoor>(errand.target))
                        ++swimming[reg.get<simulation::PoolDoor>(errand.target).pool];
                i32 pool_guests = 0;
                for (const auto [pool, n] : swimming)
                    if (const auto* water = reg.valid(pool) ? reg.try_get<simulation::SwimPool>(pool) : nullptr; water != nullptr && simulation::dirt_step(water) == 0)
                        pool_guests = std::max(pool_guests, n);
                // The plants standing in the park, counted only while a goal asks for them.
                std::array<i32, 3> plants { };
                if (std::ranges::contains(goals.conditions, save::model::ConditionKind::SceneryItems, &save::model::Condition::kind))
                    for (const save::model::PlacedObject& o : scene->objects)
                        if (const auto model = scene->models.find(rct3::park::object::model_ref(&o)); !o.hidden && scene->grid.contains(o.col, o.row) && model != scene->models.end())
                            switch (static_cast<rct3::park::ItemCategory>(model->second.category))
                            {
                                case rct3::park::ItemCategory::Tree:
                                    ++plants[0];
                                    break;
                                case rct3::park::ItemCategory::Shrub:
                                    ++plants[1];
                                    break;
                                case rct3::park::ItemCategory::Flowers:
                                    ++plants[2];
                                    break;
                                default:
                                    break;
                            }
                // Those each gallery had as the park was loaded, and those since.
                // shortcut: a gallery pulled down takes its visitors with it; keep a park total when goals need it.
                i64 gallery_visitors = 0;
                for (const save::model::Ride& ride : scene->rides.rides)
                    gallery_visitors += ride.kind == save::model::RideKind::Gallery && !ride.base.demolished ? ride.base.total_guests : 0;
                for (const auto [e, a, gallery] : scene->sim.registry.view<const simulation::Attraction, const simulation::Gallery>().each())
                    gallery_visitors += a.customers;
                const simulation::ParkFigures figures {
                    .park_value = { simulation::park::park_value(scene->park.guests, &scene->rides).value },
                    .guests = scene->park.guests,
                    .rating = static_cast<i32>(std::lround(scene->park.rating.value_or(0) * simulation::park::kMaxRating)),
                    .loan = scene->park.loan,
                    .last_month = last_month,
                    .animal_health = animals > 0 ? static_cast<i32>(std::floor(health / static_cast<f32>(animals) * units::kPercent)) : 0,
                    .dung = static_cast<i32>(scene->sim.registry.view<const simulation::Dung>().size()),
                    .rides = goal_rides,
                    .themed = themed,
                    .pool_guests = pool_guests,
                    .plants = plants,
                    .animals = goal_animals,
                    .this_month = money.ledger.empty() ? save::model::LedgerPeriod { } : money.ledger.front(),
                    .months_before = money.cumulative.value_or(save::model::LedgerPeriod { }),
                    .galleries = static_cast<i32>(std::ranges::count_if(scene->rides.rides, [](const save::model::Ride& r) { return r.kind == save::model::RideKind::Gallery && !r.base.demolished; })),
                    .gallery_visitors = gallery_visitors,
                };
                scene->goal_readings.clear();
                for (const save::model::Condition& c : scene->park_model.objectives.conditions)
                    scene->goal_readings.push_back(simulation::read_goal(&c, &figures));
                if (const auto won = simulation::check_goals(&scene->park_model.objectives, &figures, scene->park.time, scene->park.messages))
                {
                    for (const i32 prize : *won)
                    {
                        if (prize == 0)
                            continue;
                        simulation::give_prize(&scene->park, &scene->park_model.finance, &scene->ledger_month, &scene->grid, &scene->research, prize);
                        scene->prizes.emplace_back(simulation::prize_message(prize));
                        scene->map.stale = true; // Land put on sale shows on the map
                        // A level won, every guest out on the paths jumps for joy.
                        if (prize >= simulation::kApprenticePrize)
                        {
                            ++scene->levels_won;
                            // In a career, the scenario is done at that level.
                            if (!scene->game.career.empty())
                            {
                                const auto status = static_cast<career::ScenarioStatus>(static_cast<i32>(career::ScenarioStatus::Apprentice) + prize - simulation::kApprenticePrize);
                                const auto now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
                                if (auto changed = career::change_career(
                                        &scene->game.career,
                                        [&](career::Career& c) {
                                            if (const auto s = std::ranges::find(c.scenarios, scene->game.scenario, &career::ScenarioProgress::id); s != c.scenarios.end())
                                                career::complete(&c, static_cast<usize>(s - c.scenarios.begin()), status, now);
                                        });
                                    !changed)
                                    logging::logger("park").warning("careers: {}", changed.error());
                            }
                            for (const entt::entity guest : scene->sim.registry.view<simulation::Stride, simulation::Mood>())
                                scene->sim.registry.emplace_or_replace<simulation::Gesture>(guest, simulation::GestureKind::Cheer, simulation::kTuning.gestures.shown);
                        }
                    }
                }
                // The scenario's challenges: offered in turn, and judged while one runs. One met gives its prizes,
                // told with its completion text.
                if (const auto met = simulation::step_challenges(&goals, &figures, static_cast<f32>(days_passed) * simulation::kChallengeDay, &scene->park.messages))
                {
                    const save::model::Challenge& c = goals.challenges[*met];
                    simulation::give_challenge_prizes(&scene->park, &scene->park_model.finance, &scene->ledger_month, &scene->research, &goals, &c);
                    const std::u16string_view done = assets->strings->get_ignoring_case(c.completion_key);
                    const auto units = info_units(assets, options);
                    scene->challenge_notes.push_back(std::u16string(done.empty() ? assets->strings->get("Challenge_DefaultCompletionText") : done) + u"\n\n" + ui::screens::management::challenge_prizes_text(&c, ui::screens::management::PrizesTold::Won, &*assets->strings, &units));
                    simulation::park::post(&scene->park.messages, { .text_key = "Challenge_DefaultCompletionText" });
                }
            }
        }

        /// Who the park draws to its gates, from its fee, rating and campaigns.
        void set_guest_draw(ParkScene* scene)
        {
            scene->sim.registry.ctx().insert_or_assign(simulation::park::guest_weather(&scene->park));
            scene->sim.registry.ctx().insert_or_assign(simulation::Daylight { scene->day_clock.time });
            const i64 fee = scene->park_model.has_finance ? scene->park_model.finance.entrance_fee : 0;
            simulation::Draw draw { .entrance_fee = { fee }, .pool_squares = static_cast<u32>(scene->footpaths.pools.size()), .rating = scene->park.rating, .guest_cash = { scene->park_model.has_finance ? scene->park_model.finance.average_guest_cash : 0 }, .guest_bank = { scene->park_model.has_finance ? scene->park_model.finance.average_guest_bank_funds : 0 } };
            draw.free_rides = scene->park_model.has_finance && scene->park_model.finance.free_rides();
            // How the park's guests come in: its own settings.
            if (scene->park_model.has_park)
            {
                draw.start_happiness = scene->park_model.park.initial_happiness;
                draw.start_food = scene->park_model.park.initial_hunger;
                draw.start_drink = scene->park_model.park.initial_thirst;
                draw.generation_rate = scene->park_model.park.guest_generation_rate;
            }
            // Running campaigns draw parties of their own, some with coupons, and so does a challenge's publicity as
            // a plain advertising campaign would.
            if (scene->park.time < scene->park_model.objectives.publicity_until)
                draw.advertised += simulation::park::campaign_pull(save::model::CampaignKind::Advertising);
            for (const save::model::Campaign& c : scene->park_model.campaigns)
            {
                const f32 pull = simulation::park::campaign_pull(c.kind);
                draw.advertised += pull;
                if (c.kind == save::model::CampaignKind::ParkVouchers)
                    draw.entry_coupons += pull;
                else if (c.kind == save::model::CampaignKind::AttractionVouchers)
                {
                    draw.ride_coupons += pull;
                    draw.coupon_ride = c.attraction;
                }
            }
            scene->sim.registry.ctx().insert_or_assign(draw);
            if (auto* passports = scene->sim.registry.ctx().find<simulation::PassportRules>())
                passports->park_cash = scene->park.cash;
        }

        /// Each enclosure's tiles and plants, looked over every few seconds as plants come and go.
        void look_over_enclosures(ParkScene* scene, const ui::InterfaceAssets* assets)
        {
            if (scene->sim.tick >= scene->sites_due)
            {
                constexpr u64 kSitesEvery = 40;
                scene->sites_due = scene->sim.tick + kSitesEvery;
                scene->enclosure_sites.assign(scene->enclosures.fences.size(), { });
                for (const std::optional<i32>& t : scene->enclosures.tiles)
                    if (t && static_cast<usize>(*t) < scene->enclosure_sites.size())
                        ++scene->enclosure_sites[static_cast<usize>(*t)].tiles;
                for (const save::model::PlacedObject& o : scene->objects)
                {
                    const std::optional<i32> in = o.hidden ? std::nullopt : scene->enclosures.at(o.col, o.row);
                    if (!in || static_cast<usize>(*in) >= scene->enclosure_sites.size())
                        continue;
                    const auto model = scene->models.find(rct3::park::object::model_key(&o));
                    if (model != scene->models.end() && model->second.category <= std::to_underlying(rct3::park::ItemCategory::Flowers))
                        ++scene->enclosure_sites[static_cast<usize>(*in)].plants;
                }
                // Its water, how level its ground lies and how well its land suits animals, for the animals living
                // in it and those looking in through its galleries.
                if (!scene->enclosure_sites.empty())
                {
                    constexpr f32 kLevel = 0.5f; ///< Chosen by eye: corners this close in height read as flat ground
                    read_ground_surfaces(&scene->land, assets);
                    std::array<f32, 256> suits { }; // By land surface
                    for (const rct3::park::ground::GroundSurface& surface : scene->land.surfaces)
                        suits[surface.index] = surface.habitat;
                    const simulation::WaterTiles water = simulation::water_tiles(&scene->grid, scene->footpaths.water.bodies);
                    for (i32 row = 0; row < scene->grid.height; ++row)
                        for (i32 col = 0; col < scene->grid.width; ++col)
                        {
                            const std::optional<i32> in = scene->enclosures.at(col, row);
                            if (!in || static_cast<usize>(*in) >= scene->enclosure_sites.size())
                                continue;
                            simulation::EnclosureSite& site = scene->enclosure_sites[static_cast<usize>(*in)];
                            const save::model::TerrainCell& cell = scene->grid.at(col, row);
                            const auto [low, high] = std::ranges::minmax(cell.corners);
                            site.level += high - low < kLevel ? 1 : 0;
                            site.water += water.at(col, row) ? 1 : 0;
                            site.ground += suits[cell.surface];
                        }
                }
                if (!scene->sim.registry.view<const simulation::Gallery>().empty())
                {
                    simulation::rate_galleries(&scene->sim, scene->enclosure_sites);
                    // The window shows a gallery's excitement as a ride's, out of ten.
                    for (const auto [e, a, gallery] : scene->sim.registry.view<const simulation::Attraction, const simulation::Gallery>().each())
                        if (const auto ride = std::ranges::find(scene->rides.rides, a.saved, [](const save::model::Ride& r) { return r.base.id; }); a.saved != 0 && ride != scene->rides.rides.end())
                        {
                            ride->assessment = { .valid = true, .excitement = gallery.excitement.value * 10 };
                            // Satisfaction, as a whole percent: of those who watched since loading, those pleased.
                            if (gallery.watched > 0)
                                ride->base.satisfaction = static_cast<f32>(gallery.pleased) * units::kPercent / static_cast<f32>(gallery.watched);
                        }
                }
                // What guests think of each ride and stall goes on its save, for the windows and lists: it starts
                // from what the save kept, then follows the guests.
                for (const auto [e, a] : scene->sim.registry.view<const simulation::Attraction>().each())
                {
                    if (a.saved == 0 || !scene->sim.registry.any_of<simulation::CycleRide, simulation::Shop>(e))
                        continue;
                    const auto ride = std::ranges::find(scene->rides.rides, a.saved, [](const save::model::Ride& r) { return r.base.id; });
                    const auto stall = std::ranges::find(scene->rides.stalls, a.saved, [](const save::model::Stall& s) { return s.base.id; });
                    save::model::AttractionCommon* common = ride != scene->rides.rides.end() ? &ride->base : stall != scene->rides.stalls.end() ? &stall->base : nullptr;
                    if (common == nullptr)
                        continue;
                    const auto& opinion = scene->sim.registry.get_or_emplace<simulation::Opinion>(e, simulation::Opinion { .popularity = common->popularity, .satisfaction = common->satisfaction });
                    common->popularity = opinion.popularity;
                    common->satisfaction = opinion.satisfaction;
                }
            }
        }

        /// The scenario's VIPs: told of, let in, looking round and judging the park as they go.
        void advance_park_vips(ParkScene* scene, const ui::InterfaceAssets* assets)
        {
            constexpr f32 game_seconds = simulation::kTickSeconds;
            std::map<std::string_view, i32, std::less<>> theme_of; // Of each themed item, by symbol
            const auto themed = [&](glm::vec3 at, i32 theme, i32 reach) {
                if (theme_of.empty() && items_loaded(&scene->build))
                    for (const rct3::park::BuildItem& item : scene->build.items.get())
                        if (item.style_index)
                            theme_of.try_emplace(item.symbol, *item.style_index);
                const save::model::TerrainGrid& g = scene->grid;
                if (g.tile_size_x <= 0 || g.tile_size_z <= 0)
                    return 0;
                const glm::ivec2 tile { static_cast<i32>(std::floor((at.x - g.origin_x) / g.tile_size_x)), static_cast<i32>(std::floor((at.z - g.origin_z) / g.tile_size_z)) };
                // shortcut: the theme numbers of a VIP goal are taken to be the build catalogue's; check them
                // against a level whose VIP wants a theme if themed areas are never found.
                return static_cast<i32>(std::ranges::count_if(scene->objects, [&](const save::model::PlacedObject& o) {
                    const auto found = theme_of.find(o.symbol);
                    return found != theme_of.end() && found->second == theme && std::abs(o.col - tile.x) <= reach && std::abs(o.row - tile.y) <= reach;
                }));
            };
            const auto name = [&](u8 who) { return strings::to_utf8(assets->strings->get(simulation::vip_name_key(who))); };
            const simulation::VipSurroundings vip_surroundings { .name = name, .themed = themed };
            simulation::advance_vips(&scene->sim, &scene->park_model.objectives, scene->park.time, game_seconds, &scene->park.messages, &vip_surroundings);
        }

        /// What the park's inspector found wrong, each told about the attraction or worker they found it at, or about
        /// the guests.
        void tell_findings(ParkScene* scene, const ui::InterfaceAssets* assets)
        {
            if (auto* findings = scene->sim.registry.ctx().find<simulation::Findings>())
            {
                using enum simulation::Finding;
                constexpr std::array<std::string_view, 34> kKeys { // By Finding
                                                                   "Thought_PI_Stall_TooExpensive1",
                                                                   "Thought_PI_Stall_TooCheap1",
                                                                   "Thought_PI_Ride_LongQueueTime1",
                                                                   "Thought_PI_Ride_NoPathToEntrance1",
                                                                   "Thought_PI_General_NoMaintenanceManNear1",
                                                                   "Thought_PI_Vista_InappropriateStyle1",
                                                                   "Thought_PI_Staff_Lazy1",
                                                                   "Thought_PI_Staff_Unhappy1",
                                                                   "Thought_PI_PoolDirty1",
                                                                   "Thought_PI_PoolVeryDirty1",
                                                                   "Thought_PI_Guests_Hungry1",
                                                                   "Thought_PI_Guests_Thirsty1",
                                                                   "Thought_PI_Guests_Tired1",
                                                                   "Thought_PI_Guests_Toilet1",
                                                                   "Thought_PI_NoMechanicsCanReachRide1",
                                                                   "Thought_PI_MechanicBadZones1",
                                                                   "Thought_PI_Park_Breakdowns1",
                                                                   "Thought_PI_Staff_NoPathToGetTo1",
                                                                   "Thought_PI_NoKeepersCanReachShelter1",
                                                                   "Thought_PI_AnimalKeepersBadZones1",
                                                                   "Thought_PI_AnimalHungryFoodTroughsEmpty1",
                                                                   "Thought_PI_TooMuchDung1",
                                                                   "Thought_PI_DangerousFlume1",
                                                                   "Thought_PI_DangerousDivingBoard1",
                                                                   "StaffMessage_WantsToResign",
                                                                   "StaffMessage_Resigned",
                                                                   "Thought_PI_AnimalNeedsHouse1",
                                                                   "Thought_PI_HouseFullyOccupied1",
                                                                   "Thought_PI_AnimalCannotReachHouse1",
                                                                   "Thought_PI_AnimalLonely1",
                                                                   "Thought_PI_AnimalAntiSocial1",
                                                                   "Thought_PI_EnclosureTooSmall1",
                                                                   "Thought_PI_EnclosureOvercrowded1",
                                                                   "Thought_PI_AnimalKeeperCantReachHut1"
                };
                std::vector<entt::entity> quitting;
                const auto& r = scene->sim.registry;
                for (const auto& [finding, at] : findings->found)
                {
                    simulation::park::ParkMessage message { .text_key = std::string(kKeys[std::to_underlying(finding)]) };
                    if (const auto* attraction = r.valid(at) ? r.try_get<simulation::Attraction>(at) : nullptr)
                    {
                        const bool stall = r.all_of<simulation::Shop>(at);
                        if (finding == NoPath && stall)
                            message.text_key = "Thought_PI_Stall_NoPathToGetTo1";
                        if (attraction->saved != 0)
                            message.subject = attraction->saved;
                        // A pool's changing room, by the pool complex's name.
                        if (const auto* door = r.try_get<simulation::PoolDoor>(at))
                            if (const auto room = std::ranges::find_if(scene->pools.rooms, [&](const auto& room) { return room.col == door->col && room.row == door->row; }); room != scene->pools.rooms.end())
                                message.subject_name = room->complex_name;
                        message.panel = ui::screens::info::message_panel(finding == TooDear || finding == TooCheap ? ui::screens::info::AttractionTab::Items : (finding == NoMechanic || finding == NoMechanicCanReach || finding == BadZones) && !stall ? ui::screens::info::AttractionTab::Maintenance : ui::screens::info::AttractionTab::Mode);
                    }
                    // shortcut: a worker is named but cannot be gone to from the message; add it once messages open people.
                    else if (const auto shown = std::ranges::find(scene->shown_people, at, &ShownPerson::guest); r.valid(at) && shown != scene->shown_people.end() && shown->staff && shown->saved < scene->people.staff.size())
                    {
                        const ui::screens::info::PersonFacts person_facts { .staff = &scene->people.staff[shown->saved] };
                        message.subject_name = strings::to_utf8(ui::screens::info::person_name(&person_facts, &*assets->strings));
                        if (finding == Quit)
                            quitting.push_back(at);
                    }
                    // An animal by its name, an animal house by its scenery item's.
                    else if (const auto* animal = r.valid(at) ? r.try_get<simulation::Animal>(at) : nullptr)
                        message.subject_name = animal->name;
                    else if (const auto* house = r.valid(at) ? r.try_get<simulation::AnimalHouse>(at) : nullptr)
                    {
                        const auto placed = std::ranges::find(scene->objects, house->object, &save::model::PlacedObject::id);
                        if (placed != scene->objects.end() && items_loaded(&scene->build))
                            if (const auto item = std::ranges::find(scene->build.items.get(), placed->symbol, &rct3::park::BuildItem::symbol); item != scene->build.items.get().end())
                                message.subject_name = strings::to_utf8(assets->strings->get(item->name_text));
                    }
                    else if (r.valid(at))
                        continue; // Gone since
                    simulation::park::post(&scene->park.messages, std::move(message));
                }
                findings->found.clear();
                // A worker who quits goes as one sacked does, their window with them.
                for (const entt::entity e : quitting)
                    if (const auto shown = std::ranges::find(scene->shown_people, e, &ShownPerson::guest); shown != scene->shown_people.end())
                    {
                        const auto i = static_cast<usize>(shown - scene->shown_people.begin());
                        if (auto panel = scene->desktop->root().find_as<ui::screens::info::InfoPanel>(kInfoName); panel && scene->shown_person == i)
                            panel->hide();
                        fire(scene, i);
                    }
            }
        }

        /// Staff are paid from the park's cash, and the player hears of rides breaking down and being fixed.
        void book_tick_money(ParkScene* scene)
        {
            if (const auto* payroll = scene->sim.registry.ctx().find<simulation::Payroll>())
            {
                simulation::park::book(&scene->park, &scene->park_model.finance, &scene->ledger_month, units::Money { payroll->paid.value - scene->wages_seen }, simulation::park::LedgerLine::StaffWages, simulation::park::Charge::Always);
                scene->wages_seen = payroll->paid.value;
            }
            // So are pools' cleaning fluids and stalls' stock, and what guests pay for rides, shops and entry
            // goes into it, each on its own line. A line nothing moved on stays as it was, unshown if the park
            // file never had it.
            const auto* supplies = scene->sim.registry.ctx().find<simulation::Supplies>();
            const auto* receipts = scene->sim.registry.ctx().find<simulation::Receipts>();
            for (usize line = 0; line < simulation::park::kLedgerLines; ++line)
                if (const i64 cost = (supplies ? supplies->paid[line].value - scene->supplies_seen.paid[line].value : 0) - (receipts ? receipts->paid[line].value - scene->receipts_seen.paid[line].value : 0); cost != 0)
                    simulation::park::book(&scene->park, &scene->park_model.finance, &scene->ledger_month, units::Money { cost }, static_cast<simulation::park::LedgerLine>(line), simulation::park::Charge::Always);
            // Adopters' fees, each on its species' spending too.
            if (auto* adopted = scene->sim.registry.ctx().find<simulation::AdoptionIncome>())
                for (const auto& paid : std::exchange(adopted->paid, { }))
                    simulation::park::book(&scene->park, &scene->park_model.finance, &scene->ledger_month, units::Money { -paid.fee.value }, simulation::park::LedgerLine::AnimalAdoptions, simulation::park::Charge::Always, paid.species);
            if (supplies)
                scene->supplies_seen = *supplies;
            if (receipts)
                scene->receipts_seen = *receipts;
            // The loan's interest and the open rides' running costs come out of it whether it can pay or not.
            {
                auto& charges = scene->sim.registry.ctx().emplace<simulation::Charges>();
                charges.loan = scene->park.loan;
                charges.rate = scene->park_model.finance.interest_rate_percent;
                simulation::park::book(&scene->park, &scene->park_model.finance, &scene->ledger_month, std::exchange(charges.interest, { }), simulation::park::LedgerLine::LoanInterest, simulation::park::Charge::Always);
                simulation::park::book(&scene->park, &scene->park_model.finance, &scene->ledger_month, std::exchange(charges.running, { }), simulation::park::LedgerLine::RideRunningCosts, simulation::park::Charge::Always);
            }
        }

        /// The rides' upkeep and crashes into the saved rides, for their windows to show.
        void follow_ride_upkeep(ParkScene* scene)
        {
            for (usize i = 0; i < scene->ride_entities.size() && i < scene->rides.rides.size(); ++i)
            {
                const auto* upkeep = scene->ride_entities[i] != entt::null ? scene->sim.registry.try_get<simulation::Upkeep>(scene->ride_entities[i]) : nullptr;
                if (upkeep == nullptr)
                    continue;
                save::model::Ride& ride = scene->rides.rides[i];
                ride.breakdown.reliability = upkeep->reliability.value * units::kPercent;
                ride.breakdown.current = static_cast<save::model::BreakdownKind>(std::to_underlying(upkeep->kind));
                ride.breakdown.last = static_cast<save::model::BreakdownKind>(std::to_underlying(upkeep->last));
                ride.base.time_since_inspection = upkeep->since_inspection;
                ride.breakdown.downtime_windows = upkeep->downtime;
                ride.breakdown.saved_downtime_percent.reset();
                using enum save::model::RepairStatus;
                ride.base.repair_status = !upkeep->broken ? Fine : upkeep->mechanic == entt::null ? MechanicCalled : MechanicOnTheWay;
                ride.base.mechanic_asked = upkeep->called;
                ride.base.flags = upkeep->broken ? ride.base.flags | save::model::AttractionCommon::kBrokenDown : ride.base.flags & ~save::model::AttractionCommon::kBrokenDown;
            }
            // A crash closes its ride, counts as dangerous for the awards, and is remembered a while.
            for (usize i = 0; i < scene->ride_entities.size() && i < scene->rides.rides.size(); ++i)
            {
                const auto* wrecks = scene->ride_entities[i] != entt::null ? scene->sim.registry.try_get<simulation::Wrecks>(scene->ride_entities[i]) : nullptr;
                if (wrecks == nullptr)
                    continue;
                save::model::Ride& ride = scene->rides.rides[i];
                ride.base.time_since_crash = wrecks->since;
                // Each car's crash, kept with the ride so a save carries it.
                for (usize t = 0; t < ride.trains.size(); ++t)
                    for (usize k = 0; k < ride.trains[t].cars.size(); ++k)
                    {
                        save::model::Car& car = ride.trains[t].cars[k];
                        const simulation::Wreck* wreck = t < wrecks->trains.size() && k < wrecks->trains[t].size() ? &wrecks->trains[t][k] : nullptr;
                        using enum simulation::WreckState;
                        if (wreck == nullptr)
                            car.crash = save::model::CarCrash::None;
                        else if (wreck->state == Flying)
                            car.crash = save::model::CarCrash::Flying;
                        else if (wreck->state == Burning)
                            car.crash = save::model::CarCrash::Burning;
                        else
                            car.crash = save::model::CarCrash::Gone;
                        car.wreck.reset();
                        if (wreck != nullptr && wreck->state != Gone)
                        {
                            f32 left = scene->sim.crashes.burns.value - wreck->burnt.value;
                            if (wreck->state == Flying)
                                left = scene->sim.crashes.flight_most.value - wreck->flying.value;
                            car.wreck = save::model::Car::Wreck {
                                .position = { wreck->at.x, wreck->at.y, wreck->at.z },
                                .velocity = { wreck->velocity.x, wreck->velocity.y, wreck->velocity.z },
                                .spin = { wreck->spin.x, wreck->spin.y, wreck->spin.z },
                                .left = { std::max(left, 0.0f) },
                                .landings = wreck->landings,
                            };
                        }
                    }
                // Each wreck goes up in flames and smoke as it blows up, and throws up water as it comes down in it.
                for (usize t = 0; t < wrecks->trains.size(); ++t)
                    for (usize k = 0; k < wrecks->trains[t].size(); ++k)
                    {
                        const simulation::Wreck& wreck = wrecks->trains[t][k];
                        const auto key = std::tuple { scene->ride_entities[i], t, k };
                        if (wreck.state == simulation::WreckState::Flying)
                            scene->wrecks_blown.erase(key);
                        else if (wreck.state == simulation::WreckState::Burning && scene->wrecks_blown.insert(key).second)
                            for (const std::string_view effect : { "CoasterExplosion", "CoasterSmoke" })
                                fire_park_particles(&scene->particles, effect, wreck.at, glm::vec3(0, 1, 0));
                        if (!wreck.splash)
                            scene->wrecks_splashed.erase(key);
                        else if (scene->wrecks_splashed.insert(key).second)
                            for (const std::string_view effect : { "watersplashbig", "waterwakemedium" })
                                fire_park_particles(&scene->particles, effect, *wreck.splash, glm::vec3(0, 1, 0));
                    }
                auto& [crashes, dangers] = scene->crashes_seen[scene->ride_entities[i]];
                if (wrecks->crashes == crashes)
                    continue;
                crashes = wrecks->crashes;
                // Only that it crashed, however many riders were thrown out, as the game tells it.
                simulation::park::post(&scene->park.messages, { .text_key = "Thought_PI_Ride_Crashed1", .subject = ride.base.id });
                ride.base.state = save::model::AttractionState::Closed;
                scene->shown_closed = scene->shown_closed || (scene->shown && scene->shown->kind == rct3::park::AttractionRef::Kind::Ride && scene->shown->index == i);
                auto& events = scene->park_model.awards.dangerous_coaster_events;
                events = events.value_or(0) + static_cast<i32>(wrecks->dangers - dangers);
                dangers = wrecks->dangers;
            }
            // Each hard landing off a pool slide or a diving board is dangerous for the awards too.
            if (auto* pool = scene->sim.registry.ctx().find<simulation::PoolDangers>(); pool != nullptr && pool->landings > 0)
            {
                auto& events = scene->park_model.awards.dangerous_pool_events;
                events = events.value_or(0) + static_cast<i32>(std::exchange(pool->landings, 0));
            }
        }

        /// Breakdowns and repairs told to the player, and shown on the attractions.
        void tell_breakdowns(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options)
        {
            constexpr f32 game_seconds = simulation::kTickSeconds;
            for (const auto [e, upkeep, attraction] : scene->sim.registry.view<const simulation::Upkeep, const simulation::Attraction>().each())
            {
                const auto at = std::ranges::find(scene->ride_entities, e);
                const auto index = static_cast<usize>(at - scene->ride_entities.begin());
                // Stalls and cash machines break with time and have no maintenance page: their messages open
                // the window, and the window shows the state.
                const bool stall = upkeep.break_in.has_value();
                // Named once shown, as the window names them.
                const auto tell = [&](std::string_view key) {
                    if (stall)
                        simulation::park::post(&scene->park.messages, { .text_key = std::string(key), .subject = attraction.saved != 0 ? std::optional(attraction.saved) : std::nullopt, .panel = ui::screens::info::message_panel(ui::screens::info::AttractionTab::View) });
                    else
                        simulation::park::post(&scene->park.messages, { .text_key = std::string(key), .subject = index < scene->rides.rides.size() ? std::optional(scene->rides.rides[index].base.id) : std::nullopt, .panel = ui::screens::info::message_panel(ui::screens::info::AttractionTab::Maintenance), .field_key = std::string(ui::screens::info::breakdown_key(static_cast<save::model::BreakdownKind>(std::to_underlying(upkeep.kind)))) });
                };
                const auto* shop = scene->sim.registry.try_get<simulation::Shop>(e);
                const bool cash = shop != nullptr && shop->product == simulation::Product::CashMachine;
                const auto unreliable = std::ranges::find(scene->unreliable_rides, e);
                if ((upkeep.reliability.value < kLowReliability) != (unreliable != scene->unreliable_rides.end()))
                {
                    if (unreliable == scene->unreliable_rides.end())
                    {
                        scene->unreliable_rides.push_back(e);
                        tell("RideReliabilityLow");
                    }
                    else
                        scene->unreliable_rides.erase(unreliable);
                }
                const auto told = std::ranges::find(scene->broken_rides, e, &BrokenRide::ride);
                if (upkeep.broken && told != scene->broken_rides.end() && (told->unrepaired.value += game_seconds) >= kStillBrokenReminder.value)
                {
                    told->unrepaired = { };
                    tell(!stall ? "RideStillBrokenMessage" : cash ? "CashMachineStillBrokenMessage" : "FoodStallStillBrokenMessage");
                }
                // A broken stall's or cash machine's state into the saved one, for its window to show.
                if (stall && (upkeep.broken || told != scene->broken_rides.end()))
                {
                    const auto mine = [&](const save::model::AttractionCommon& base) { return base.id == attraction.saved; };
                    const auto s = std::ranges::find_if(scene->rides.stalls, mine, &save::model::Stall::base);
                    const auto c = std::ranges::find_if(scene->rides.rides, mine, &save::model::Ride::base);
                    if (save::model::AttractionCommon* base = s != scene->rides.stalls.end() ? &s->base : c != scene->rides.rides.end() ? &c->base : nullptr)
                    {
                        using enum save::model::RepairStatus;
                        base->repair_status = !upkeep.broken ? Fine : upkeep.mechanic == entt::null ? MechanicCalled : MechanicOnTheWay;
                        base->flags = upkeep.broken ? base->flags | save::model::AttractionCommon::kBrokenDown : base->flags & ~save::model::AttractionCommon::kBrokenDown;
                    }
                }
                if (upkeep.broken == (told != scene->broken_rides.end()))
                    continue;
                if (upkeep.broken)
                    scene->broken_rides.push_back({ e });
                else
                    scene->broken_rides.erase(told);
                // Its window, if open, shows it broken down or mended.
                if (auto panel = scene->desktop->root().find_as<ui::screens::info::InfoPanel>(kInfoName); panel && panel->visible && scene->shown && scene->shown == attraction_with(&scene->rides, attraction.saved))
                    show_info_page(scene, &*panel, assets, options);
                if (stall)
                {
                    tell(!upkeep.broken ? "RideFixedMessage" : cash ? "CashMachineBrokenMessage" : "FoodStallBrokenMessage");
                    continue;
                }
                // Each kind of breakdown has its own message, in the order the kinds are numbered.
                constexpr std::array<std::string_view, 9> kBroken = { "RideBrokenMessage", "RideBrokenMessageEmergencyStop", "RideBrokenMessageRestraintsFailOpen", "RideBrokenMessageRestraintsFailClose", "RideBrokenMessageDoorsFailOpen", "RideBrokenMessageDoorsFailClose", "RideBrokenMessageStuckLeavingStation", "RideBrokenMessageBrakesFail", "RideBrokenMessageControlFail" };
                const auto kind = static_cast<usize>(std::to_underlying(upkeep.kind));
                tell(!upkeep.broken ? "RideFixedMessage" : kind < kBroken.size() ? kBroken[kind] : kBroken[0]);
                // A broken ride is taped off and gets its own fence back once fixed: the tape panels stand where
                // the fence's do, so each panel only changes its model.
                if (index >= scene->rides.rides.size())
                    continue;
                save::model::Ride& ride = scene->rides.rides[index];
                ride.override_fence_symbol = upkeep.broken ? kTapeFence : "";
                ride.override_fence_overlay = upkeep.broken ? kTapeFenceOverlay : "";
                const save::model::PlacedObject look { .symbol = ride.override_fence_symbol.empty() ? ride.fence_symbol : ride.override_fence_symbol, .overlay = ride.override_fence_symbol.empty() ? ride.fence_overlay : ride.override_fence_overlay };
                // shortcut: a ride with no fence of its own stays unfenced while broken; add panels for it if
                // such rides turn up outside old saves.
                const auto fence = scene->ride_fence_pieces.find(ride.base.id);
                if (fence == scene->ride_fence_pieces.end() || fence->second.empty() || (!look.symbol.empty() && !load_object_model(scene, &scene->placing.models, assets, &look)))
                    continue;
                wait_for_build(scene);
                for (save::model::PlacedObject& panel : scene->objects)
                {
                    if (!std::ranges::contains(fence->second, panel.id))
                        continue;
                    panel.hidden = look.symbol.empty(); // Fixed, with no fence of its own
                    if (look.symbol.empty())
                        continue;
                    panel.symbol = look.symbol;
                    panel.overlay = look.overlay;
                }
                objects_changed(scene);
            }
        }

    } // namespace

    std::pair<i64, i64> week_totals(const simulation::park::ParkState* park, const simulation::SimWorld* sim)
    {
        i64 intake = 0;
        if (const auto* gate = sim->registry.ctx().find<simulation::Turnstile>())
            for (const u32 n : gate->in)
                intake += n;
        i64 income = 0;
        if (park->cash)
            for (const auto [e, attraction] : sim->registry.view<const simulation::Attraction>().each())
                income += attraction.income.value;
        return { intake, income };
    }

    TickNews run_park_tick(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options, const simulation::AnimalGround* animal_ground, const simulation::BirdGround* birds)
    {
        constexpr f32 game_seconds = simulation::kTickSeconds;
        simulation::advance(&scene->day_clock, game_seconds);
        const f32 before = scene->park.time;
        const i32 weeks = simulation::park::pass_time(&scene->park, game_seconds);
        simulation::park::step_campaigns(&scene->park, &scene->park_model.finance, &scene->ledger_month, &scene->park_model.campaigns, before);
        simulation::advance_weather(&scene->park, scene->park.time - before, &scene->sim.gameplay, options->flag(config::game::GameOption::DisableWeather));
        advance_research(scene, assets);
        // Each new week rates the park again; weeks run through in one frame are rated once.
        if (weeks > 0)
            close_park_week(scene);
        check_park_goals(scene, assets, options);
        simulation::park::age(&scene->park.messages, game_seconds);
        tick_park_fireworks(scene);
        if (!scene->simulate)
            return { };
        set_guest_draw(scene);
        look_over_enclosures(scene, assets);
        TickNews news;
        // How strong a species or a fence is, from the build lists once they are read.
        const auto strength = [scene](std::string_view symbol) {
            const auto& items = scene->build.items;
            if (!items_loaded(&scene->build))
                return 0.0f;
            const auto found = std::ranges::find_if(items.get(), [&](const rct3::park::BuildItem& i) { return (i.kind == rct3::park::BuildKind::EnclosureFence || i.kind == rct3::park::BuildKind::Animal) && i.symbol == symbol; });
            return found != items.get().end() ? found->strength : 0.0f;
        };
        profiling::section("Guests", [&] {
            scene->sim.tumbling = options->flag(config::game::GameOption::TumblingCrashes);
            simulation::step(&scene->sim);
            news.born = simulation::step_animals(&scene->sim, animal_ground, { simulation::kTickSeconds }, &scene->park.messages);
            simulation::step_toys(&scene->sim, animal_ground, { simulation::kTickSeconds });
            simulation::step_show_off(&scene->sim, animal_ground, { simulation::kTickSeconds });
            simulation::step_adoptions(&scene->sim, { simulation::kTickSeconds });
            simulation::step_animal_care(&scene->sim, scene->enclosure_sites, { simulation::kTickSeconds }, &scene->park.messages);
            news.fences_worn = simulation::step_fence_wear(&scene->sim, &scene->enclosures, animal_ground, strength, { simulation::kTickSeconds }, &scene->park.messages);
            simulation::step_wild_birds(&scene->sim, birds, { simulation::kTickSeconds });
        });
        // A coaster's lap just run becomes its graphs, and its test results; a ride with no lap to measure is rated
        // once it is tested or open.
        for (usize i = 0; i < scene->rides.rides.size(); ++i)
        {
            save::model::Ride& ride = scene->rides.rides[i];
            const entt::entity e = i < scene->ride_entities.size() ? scene->ride_entities[i] : entt::null;
            // Rated too while no path reaches it yet and the park does not run it.
            const bool lapless = ride.kind == save::model::RideKind::Flat || (ride.kind == save::model::RideKind::Tracked && i < scene->track_rules.size() && rct3::park::track::rated_without_lap(&scene->track_rules[i], ride.mode));
            const bool changed = lapless ? !ride.base.demolished && simulation::rate_unmeasured(&scene->sim, e, &ride) : e != entt::null && simulation::take_lap(&scene->sim, e, &ride);
            if (changed)
                scene->info_after_actions = scene->info_after_actions || (scene->shown == rct3::park::AttractionRef::of(save::model::RideIndex { i }) && (scene->info_tab == ui::screens::info::AttractionTab::Tests || scene->info_tab == ui::screens::info::AttractionTab::Graphs));
        }
        // The scenario's VIPs: told of, let in, looking round and judging the park as they go.
        advance_park_vips(scene, assets);
        // What guests bought at stalls counts to the challenge running.
        auto& sales = scene->sim.registry.ctx().emplace<simulation::Sales>();
        for (const simulation::Sales::Sale& sale : sales.sold)
        {
            const auto* attraction = scene->sim.registry.try_get<const simulation::Attraction>(sale.stall);
            const auto* shop = scene->sim.registry.try_get<const simulation::Shop>(sale.stall);
            if (attraction == nullptr || shop == nullptr)
                continue;
            const auto stall = std::ranges::find(scene->rides.stalls, attraction->saved, [](const save::model::Stall& st) { return st.base.id; });
            simulation::count_sale(&scene->park_model.objectives, stall != scene->rides.stalls.end() ? std::string_view(stall->base.symbol) : std::string_view { }, sale.ware < shop->menu.size() ? std::string_view(shop->menu[sale.ware].symbol) : std::string_view { });
        }
        sales.sold.clear();
        // The guests in the park now, coming in at the gate and going home, for the bar and the rating.
        const auto inside = scene->sim.registry.view<const simulation::Visitor>(entt::exclude<simulation::Left>);
        scene->park.guests = static_cast<i32>(std::ranges::distance(inside.begin(), inside.end()));
        // Each thing broken costs the park some rating, and bad runs of it are told to the player.
        if (const auto* vandalism = scene->sim.registry.ctx().find<simulation::Vandalism>())
        {
            const auto broken = static_cast<f32>(vandalism->broken - scene->vandalism_seen);
            if (scene->park.rating)
                *scene->park.rating = std::max(0.0f, *scene->park.rating - kVandalismPenalty * broken / static_cast<f32>(simulation::park::kMaxRating));
            scene->vandalism_seen = vandalism->broken;
            for (; scene->vandalism_warnings_seen < vandalism->warnings; ++scene->vandalism_warnings_seen)
                simulation::park::post(&scene->park.messages, { .text_key = "Thought_PI_Park_Vandalism1" });
        }
        if (!scene->themes_judged && items_loaded(&scene->build))
            judge_themes(scene);
        // The animals the park came with, given their species' care once the build lists say it, keeping the
        // nature their park gave them; those kept in our save have theirs. Every meat-eater, kept in our save or
        // not, learns its prey from its species, and every animal its danger.
        if (!scene->animals_cared && items_loaded(&scene->build))
        {
            auto& r = scene->sim.registry;
            for (const auto [e, animal] : r.view<const simulation::Animal>().each())
            {
                auto& care = r.get_or_emplace<simulation::AnimalCare>(e);
                const auto item = std::ranges::find_if(scene->build.items.get(), [&](const rct3::park::BuildItem& i) { return i.kind == rct3::park::BuildKind::Animal && i.symbol == animal.species; });
                if (item == scene->build.items.get().end())
                    continue;
                if (!item->prey.empty())
                    r.get_or_emplace<simulation::Hunter>(e).prey = item->prey; // Keeping a chase a save carried on
                r.emplace_or_replace<simulation::Danger>(e, simulation::Danger { .by_age = item->danger });
                if (care.house.empty() && care.space == 0)
                {
                    const simulation::AnimalCare drawn = simulation::care_for(item->care, item->needs, &scene->sim.gameplay);
                    care.house = drawn.house;
                    care.space = drawn.space;
                    if (!care.nature_kept)
                    {
                        care.appetite = drawn.appetite;
                        care.sociability = drawn.sociability;
                        care.appeal = drawn.appeal;
                    }
                }
                care.rarity = item->rarity;
            }
            scene->animals_cared = true;
        }
        // Billboards earn the park money for their adverts. Placing one adds an object, so the list is found again;
        // one pulled down stays among them, hidden.
        if (items_loaded(&scene->build))
        {
            if (scene->billboards_among != scene->objects.size())
            {
                std::set<std::string_view, strings::LessIgnoringCase> kinds;
                for (const rct3::park::BuildItem& item : loaded_items(&scene->build))
                    if (item.list == rct3::park::BuildList::Billboards)
                        kinds.insert(item.symbol);
                scene->billboards.clear();
                for (usize i = 0; i < scene->objects.size(); ++i)
                    if (kinds.contains(scene->objects[i].symbol))
                        scene->billboards.push_back(i);
                scene->billboards_among = scene->objects.size();
            }
            std::vector<save::model::PlacedObject*> boards;
            for (const usize i : scene->billboards)
                if (!scene->objects[i].hidden)
                    boards.push_back(&scene->objects[i]);
            const i64 month = simulation::park::ledger_month(&scene->park_model.finance, &scene->ledger_month, &scene->park.date).billboards.value_or(0);
            if (const units::Money earned = simulation::park::run_billboards(boards, scene->park.time - before, month); earned != units::Money { })
                simulation::park::book(&scene->park, &scene->park_model.finance, &scene->ledger_month, earned, simulation::park::LedgerLine::Billboards, simulation::park::Charge::Always);
        }
        tell_findings(scene, assets);
        book_tick_money(scene);
        follow_ride_upkeep(scene);
        tell_breakdowns(scene, assets, options);
        return news;
    }

} // namespace rct3::scene::park::frame
