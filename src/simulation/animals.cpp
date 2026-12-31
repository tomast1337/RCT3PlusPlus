// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/animals.hpp"

#include "core/types.hpp"
#include "math/portable.hpp"
#include "simulation/animal_care.hpp"
#include "simulation/animal_looks.hpp"
#include "simulation/animal_release.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/show_off.hpp"
#include "simulation/staff/care.hpp"
#include "simulation/staff/patrol.hpp"
#include "simulation/systems.hpp"
#include "simulation/toys.hpp"
#include "strings/ascii.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <ranges>
#include <vector>

namespace rct3::simulation
{

    namespace
    {
        constexpr const AnimalRates& kRates = kAnimalRates;

        /// Where a walker may go: animals keep to the walkable tiles, keepers go anywhere.
        enum class Footing : u8
        {
            Anywhere,
            Walkable,
        };

        glm::vec2 flat(glm::vec3 p)
        {
            return { p.x, p.z };
        }

        /// The house with a door whose ground `p` is on, which animals go into only by that door; none off every such
        /// house.
        std::optional<const AnimalHouse&> door_house_at(const entt::registry* r, glm::vec2 p)
        {
            for (const auto [h, house] : r->view<const AnimalHouse>().each())
                if (house.door && glm::all(glm::greaterThanEqual(p, house.low)) && glm::all(glm::lessThan(p, house.high)))
                    return house;
            return std::nullopt;
        }

        /// Takes `pose` towards `goal` at `pace` for `dt`, over the ground; true once there, or, on `Footing::Walkable`,
        /// once the next step would leave walkable ground for ground that is not, a house's ground with a door aside.
        bool walk_towards(const entt::registry* r, Pose* pose, glm::vec3 goal, units::Pace pace, units::Seconds dt, const AnimalGround* ground, Footing footing = Footing::Anywhere)
        {
            const glm::vec2 from = flat(pose->position);
            const glm::vec2 to = flat(goal);
            const f32 left = glm::distance(from, to);
            const f32 step = pace.value * dt.value;
            const glm::vec2 at = left <= step ? to : from + (to - from) * (step / left);
            if (footing == Footing::Walkable && ground->walkable && ground->walkable(from) && !ground->walkable(at) && !door_house_at(r, at))
                return true;
            if (left > 0)
                pose->heading.value = math::atan2(to.x - from.x, to.y - from.y);
            pose->position = { at.x, ground->height ? ground->height(at) : pose->position.y, at.y };
            pose->walked.value += glm::distance(from, at);
            return left <= step;
        }

        /// The tile of the park's grid `p` lies in.
        glm::ivec2 tile_of(const AnimalGround::Tiles* g, glm::vec2 p)
        {
            return glm::ivec2(glm::floor((p - g->origin) / g->size));
        }

        /// The middle of tile `t` of the park's grid.
        glm::vec2 tile_middle(const AnimalGround::Tiles* g, glm::ivec2 t)
        {
            return g->origin + (glm::vec2(t) + 0.5f) * g->size;
        }

        /// The search every animal finding its way shares, so a search allocates only as the park's map grows. Kept
        /// in the registry's context, as step_animals's callers pass no buffers.
        struct RouteSearch
        {
            enum class Seen : u8
            {
                Unknown,
                Open,
                KeptOff,
                Done, ///< Open, and its cheapest way found
            };
            struct Next
            {
                f32 guess = 0; ///< Its way so far, and the straight line on from it
                i32 tile = 0;
            };
            u32 search = 0;                 ///< Counts the searches, so the tiles' marks need no clearing
            std::vector<u32> stamp { };     ///< By tile: the search that last reached it; its marks below are that search's
            std::vector<Seen> seen { };     ///< By tile
            std::vector<f32> cost { };      ///< By tile: the cheapest way found to it
            std::vector<i32> came { };      ///< By tile: the tile that way came from
            std::vector<Next> next { };     ///< Tiles reached, to go on from, as a heap
            std::vector<glm::vec2> way { }; ///< The way found, first point first
        };

        /// Where an animal of `enclosure` may stand on its way: in its enclosure, on walkable ground, off the houses
        /// with a door.
        bool open_at(const entt::registry* r, const AnimalGround* ground, std::optional<i32> enclosure, glm::vec2 p)
        {
            return (!ground->enclosure || ground->enclosure(p) == enclosure) && (!ground->walkable || ground->walkable(p)) && !door_house_at(r, p);
        }

        /// Whether the straight line from `a` to `b` is open: every tile it crosses after `a`'s, `b`'s included, and
        /// both tiles beside a corner it passes through, as walking it a step at a time could land on either.
        bool open_line(const entt::registry* r, const AnimalGround* ground, std::optional<i32> enclosure, glm::vec2 a, glm::vec2 b)
        {
            const AnimalGround::Tiles* g = &ground->grid;
            const auto open = [&](glm::ivec2 t) { return open_at(r, ground, enclosure, tile_middle(g, t)); };
            const glm::vec2 from = (a - g->origin) / g->size;
            const glm::vec2 way = (b - g->origin) / g->size - from;
            const glm::ivec2 last = tile_of(g, b);
            glm::ivec2 tile = tile_of(g, a);
            const glm::ivec2 step { way.x > 0 ? 1 : -1, way.y > 0 ? 1 : -1 };
            // How far along the line, as a share of it, the next column and row boundaries come.
            const auto first_cross = [](f32 at, f32 by, i32 cell) { return by == 0 ? std::numeric_limits<f32>::infinity() : (static_cast<f32>(cell + (by > 0 ? 1 : 0)) - at) / by; };
            glm::vec2 cross { first_cross(from.x, way.x, tile.x), first_cross(from.y, way.y, tile.y) };
            const glm::vec2 across { way.x == 0 ? 0 : 1 / std::abs(way.x), way.y == 0 ? 0 : 1 / std::abs(way.y) };
            constexpr f32 kCorner = 1e-5f; ///< Boundaries this near along the line meet at a corner
            for (i32 left = std::abs(last.x - tile.x) + std::abs(last.y - tile.y); left > 0 && tile != last; --left)
            {
                if (std::abs(cross.x - cross.y) < kCorner)
                {
                    if (!open({ tile.x + step.x, tile.y }) || !open({ tile.x, tile.y + step.y }))
                        return false;
                    tile += step;
                    cross += across;
                    --left;
                }
                else if (cross.x < cross.y)
                {
                    tile.x += step.x;
                    cross.x += across.x;
                }
                else
                {
                    tile.y += step.y;
                    cross.y += across.y;
                }
                if (!open(tile))
                    return false;
            }
            return tile == last; // Off it only where rounding strays, which counts as kept off
        }

        /// Just outside `house`'s door, half a tile from its wall: where its animals step in and out.
        glm::vec2 before_door(const AnimalHouse* house, const AnimalGround* ground)
        {
            const glm::vec2 door = flat(*house->door);
            const glm::vec2 out = door - (house->low + house->high) * 0.5f;
            return door + (glm::length(out) > 0 ? glm::normalize(out) : glm::vec2 { 0, 1 }) * std::min(ground->grid.size.x, ground->grid.size.y) * 0.5f;
        }

        /// Finds a way from `from` to `to` over the tiles open to an animal of `enclosure`, going from a tile to any of
        /// the eight round it but never across a corner kept off, and leaves in `search->way` the points it walks
        /// through, `to` last, cutting each corner the straight line past it leaves open. False, with no way, when
        /// there is none.
        bool find_way(RouteSearch* search, const entt::registry* r, const AnimalGround* ground, std::optional<i32> enclosure, glm::vec2 from, glm::vec2 to)
        {
            using Seen = RouteSearch::Seen;
            const AnimalGround::Tiles& g = ground->grid;
            const auto inside = [&](glm::ivec2 t) { return t.x >= 0 && t.y >= 0 && t.x < g.cols && t.y < g.rows; };
            const auto middle = [&](i32 tile) { return tile_middle(&g, { tile % g.cols, tile / g.cols }); };
            const glm::ivec2 first = tile_of(&g, from);
            const glm::ivec2 last = tile_of(&g, to);
            search->way.clear();
            if (!inside(first) || !inside(last))
                return false;
            const auto tiles = static_cast<usize>(g.cols) * static_cast<usize>(g.rows);
            if (search->stamp.size() < tiles)
            {
                search->stamp.resize(tiles, 0);
                search->seen.resize(tiles);
                search->cost.resize(tiles);
                search->came.resize(tiles);
            }
            ++search->search;
            const i32 start = first.y * g.cols + first.x;
            const i32 goal = last.y * g.cols + last.x;
            // Its marks, met for the first time this search; the start and the goal are open wherever they lie.
            const auto mark = [&](i32 tile) -> Seen& {
                const auto i = static_cast<usize>(tile);
                if (search->stamp[i] != search->search)
                {
                    search->stamp[i] = search->search;
                    search->seen[i] = tile == start || tile == goal ? Seen::Open : Seen::Unknown;
                    search->cost[i] = std::numeric_limits<f32>::max();
                }
                if (search->seen[i] == Seen::Unknown)
                    search->seen[i] = open_at(r, ground, enclosure, middle(tile)) ? Seen::Open : Seen::KeptOff;
                return search->seen[i];
            };
            const auto later = [](const RouteSearch::Next& a, const RouteSearch::Next& b) { return a.guess > b.guess; };
            search->next.clear();
            (void)mark(start);
            search->cost[static_cast<usize>(start)] = 0;
            search->next.push_back({ .guess = glm::distance(from, to), .tile = start });
            bool found = false;
            while (!search->next.empty() && !found)
            {
                std::ranges::pop_heap(search->next, later);
                const i32 at = search->next.back().tile;
                search->next.pop_back();
                if (search->seen[static_cast<usize>(at)] == Seen::Done)
                    continue;
                search->seen[static_cast<usize>(at)] = Seen::Done;
                found = at == goal;
                const glm::ivec2 here { at % g.cols, at / g.cols };
                for (i32 dz = -1; dz <= 1 && !found; ++dz)
                    for (i32 dx = -1; dx <= 1; ++dx)
                    {
                        const glm::ivec2 there = here + glm::ivec2 { dx, dz };
                        if ((dx == 0 && dz == 0) || !inside(there))
                            continue;
                        const i32 tile = there.y * g.cols + there.x;
                        const bool corner_open = dx == 0 || dz == 0 || (mark(here.y * g.cols + there.x) != Seen::KeptOff && mark(there.y * g.cols + here.x) != Seen::KeptOff);
                        if (mark(tile) != Seen::Open || !corner_open)
                            continue;
                        const f32 cost = search->cost[static_cast<usize>(at)] + glm::length(glm::vec2(dx, dz) * g.size);
                        if (cost >= search->cost[static_cast<usize>(tile)])
                            continue;
                        search->cost[static_cast<usize>(tile)] = cost;
                        search->came[static_cast<usize>(tile)] = at;
                        search->next.push_back({ .guess = cost + glm::distance(middle(tile), to), .tile = tile });
                        std::ranges::push_heap(search->next, later);
                    }
            }
            if (!found)
                return false;
            // The tiles' middles back from the goal, then turned round, ending at `to` itself.
            search->way.push_back(to);
            for (i32 tile = goal; tile != start; tile = search->came[static_cast<usize>(tile)])
                if (tile != goal)
                    search->way.push_back(middle(tile));
            std::ranges::reverse(search->way);
            // Each point on to the farthest the straight line still reaches.
            usize kept = 0;
            for (usize i = 0; i < search->way.size(); ++kept)
            {
                const glm::vec2 here = kept == 0 ? from : search->way[kept - 1];
                usize j = i;
                while (j + 1 < search->way.size() && open_line(r, ground, enclosure, here, search->way[j + 1]))
                    ++j;
                search->way[kept] = search->way[j];
                i = j + 1;
            }
            search->way.resize(kept);
            return true;
        }

        /// The point animal `e`, standing at `pose`, heads for next on its way to `goal`, round what stands in
        /// `enclosure`: the goal itself when the way is straight. Its way is found again when the goal is new or has
        /// moved more than a tile; one with none walks straight at its goal.
        glm::vec3 next_point(entt::registry* r, entt::entity e, const Pose* pose, glm::vec3 goal, const AnimalGround* ground, std::optional<i32> enclosure)
        {
            AnimalRoute& route = r->get_or_emplace<AnimalRoute>(e);
            const glm::vec2 here = flat(pose->position);
            const glm::vec2 there = flat(goal);
            if (!route.goal || glm::distance(flat(*route.goal), there) > std::min(ground->grid.size.x, ground->grid.size.y))
            {
                route.goal = goal;
                route.turns.clear();
                if (ground->grid.cols > 0 && enclosure)
                {
                    // 1. Out of a house and into one by its door, unless both ends are in the same house.
                    const auto out_of = door_house_at(r, here);
                    const auto into = door_house_at(r, there);
                    const bool same = out_of && into && &*out_of == &*into;
                    const glm::vec2 start = out_of && !same ? before_door(&*out_of, ground) : here;
                    const glm::vec2 end = into && !same ? before_door(&*into, ground) : there;
                    // 2. Round what stands between, when the line straight there is not open.
                    RouteSearch& search = r->ctx().emplace<RouteSearch>();
                    search.way.clear();
                    if (!same && !open_line(r, ground, enclosure, start, end) && !find_way(&search, r, ground, enclosure, start, end))
                        search.way.clear();
                    else if (!same && search.way.empty())
                        search.way.push_back(end);
                    if (!search.way.empty())
                    {
                        if (out_of && !same)
                            search.way.insert(search.way.begin(), start);
                        if (!into || same)
                            search.way.pop_back(); // The goal itself
                        route.turns.assign(search.way.rbegin(), search.way.rend());
                    }
                }
            }
            return route.turns.empty() ? goal : glm::vec3 { route.turns.back().x, goal.y, route.turns.back().y };
        }

        /// Takes animal `e`'s `pose` towards `goal` at `pace` for `dt`, round what stands in `enclosure` and into a
        /// house by its door (next_point); true once there, or once kept off with no way on.
        bool walk_round(entt::registry* r, entt::entity e, Pose* pose, glm::vec3 goal, units::Pace pace, units::Seconds dt, const AnimalGround* ground, std::optional<i32> enclosure)
        {
            const glm::vec3 next = next_point(r, e, pose, goal, ground, enclosure);
            AnimalRoute& route = r->get<AnimalRoute>(e);
            if (!walk_towards(r, pose, next, pace, dt, ground, Footing::Walkable))
                return false;
            if (!route.turns.empty() && flat(pose->position) == route.turns.back())
            {
                route.turns.pop_back();
                return false;
            }
            // There, or kept off on the way: it finds its way afresh for whatever goal comes next.
            route.goal.reset();
            route.turns.clear();
            return true;
        }

        /// The nearest animal that `animal` (`e`, standing at `at`) can play with: standing about in its enclosure,
        /// near enough; none when there is none.
        // shortcut: which animals the game lets play together beyond these is unknown (same species or any, young
        // or grown); narrow it once a park shows pairs of different kinds never playing.
        entt::entity playmate(const entt::registry* r, entt::entity e, const Animal* animal, glm::vec3 at)
        {
            entt::entity best = entt::null;
            f32 nearest = 0;
            // One showing off at a gallery stands about too, but is busy there.
            for (const auto [o, other, pose] : r->view<const Animal, const Pose>(entt::exclude<ShowingOff>).each())
            {
                const glm::vec3 off = pose.position - at;
                if (o == e || other.job != AnimalJob::Idle || other.escaped || other.enclosure != animal->enclosure || (other.due && other.due->value <= 0))
                    continue;
                if (std::abs(off.x) > kRates.play_reach.value || std::abs(off.z) > kRates.play_reach.value || std::abs(off.y) > kRates.play_height.value)
                    continue;
                if (best == entt::null || glm::length(off) < nearest)
                {
                    best = o;
                    nearest = glm::length(off);
                }
            }
            return best;
        }

        /// A spot to stroll to in `enclosure`, off the houses; nothing when none turns up.
        std::optional<glm::vec3> stroll_spot(const entt::registry* r, const AnimalGround* ground, std::optional<i32> enclosure, random::RandomState* dice)
        {
            if (!ground->somewhere)
                return std::nullopt;
            const auto houses = r->view<const AnimalHouse>();
            for (i32 i = 0; i < kRates.stroll_tries; ++i)
            {
                const auto spot = ground->somewhere(enclosure, *dice);
                if (!spot)
                    return std::nullopt;
                const auto on = [&](entt::entity h) {
                    const AnimalHouse& house = houses.get<const AnimalHouse>(h);
                    return glm::all(glm::greaterThanEqual(*spot, house.low)) && glm::all(glm::lessThanEqual(*spot, house.high));
                };
                if (std::ranges::none_of(houses, on))
                    return glm::vec3 { spot->x, 0.0f, spot->y };
            }
            return std::nullopt;
        }

        f32 idle_seconds(random::RandomState* dice)
        {
            return static_cast<f32>(random::between(dice, 1.0, static_cast<f64>(kRates.idle.value)));
        }

        /// A spot an escaped animal at `at` wanders to, anywhere near.
        glm::vec3 roam_spot(glm::vec3 at, random::RandomState* dice)
        {
            const auto off = [&] { return static_cast<f32>(random::between(dice, -static_cast<f64>(kRates.roam.value), static_cast<f64>(kRates.roam.value))); };
            return { at.x + off(), 0.0f, at.z + off() };
        }

        /// A spot near the mother of the young `animal`, in their enclosure; nothing for an adult, or for a young one
        /// whose mother is gone or lives elsewhere.
        std::optional<glm::vec3> beside_mother(const entt::registry* r, const AnimalGround* ground, const Animal* animal, random::RandomState* dice)
        {
            if (animal->adult || !r->valid(animal->mother) || !r->all_of<Animal, Pose>(animal->mother) || r->get<const Animal>(animal->mother).enclosure != animal->enclosure)
                return std::nullopt;
            const glm::vec3 at = r->get<const Pose>(animal->mother).position;
            const auto off = [&] { return static_cast<f32>(random::between(dice, -static_cast<f64>(kRates.following.value), static_cast<f64>(kRates.following.value))); };
            const glm::vec3 spot { at.x + off(), 0.0f, at.z + off() };
            if ((ground->enclosure && ground->enclosure({ spot.x, spot.z }) != animal->enclosure) || (ground->walkable && !ground->walkable({ spot.x, spot.z })))
                return std::nullopt;
            return spot;
        }

        void rise(units::Share* need, units::Seconds dt, units::Seconds full)
        {
            need->value = std::min(1.0f, need->value + dt.value / full.value);
        }
    } // namespace

    Dice dice_for(const SimWorld* world, entt::entity e)
    {
        u64 mix = world->seed.value ^ (u64 { entt::to_integral(e) } << 32);
        return { random::seeded(random::Seed { random::split_mix(&mix) }) };
    }

    usize turn_step(units::Radians left)
    {
        const f32 angle = std::abs(left.value);
        return angle < std::numbers::pi_v<f32> / 4 ? 0 : angle < std::numbers::pi_v<f32> / 2 ? 1 : 2;
    }

    entt::entity add_animal_house(SimWorld* world, const AnimalHouse* house, glm::vec3 at)
    {
        const entt::entity home = world->registry.create();
        world->registry.emplace<AnimalHouse>(home, *house);
        return add_keeper(world, home, at);
    }

    entt::entity add_keeper(SimWorld* world, entt::entity home, glm::vec3 at)
    {
        auto& r = world->registry;
        const entt::entity keeper = r.create();
        Staff staff { .role = StaffRole::Keeper, .tasks = kClearDungTask | kFillTroughsTask };
        staff::set_wage_level(&staff, staff.wage_level); // Paid as other new staff are
        r.emplace<Staff>(keeper, staff);
        r.emplace<Pose>(keeper, Pose { .position = at, .was = at });
        r.emplace<KeeperDuty>(keeper, KeeperDuty { .house = home });
        r.emplace<Dice>(keeper, dice_for(world, keeper));
        return keeper;
    }

    entt::entity add_animal(SimWorld* world, const Animal* animal, glm::vec3 at)
    {
        auto& r = world->registry;
        const entt::entity e = r.create();
        Animal a = *animal;
        a.job = AnimalJob::Crated;
        a.busy = kRates.crated;
        a.dung_in = kRates.dung;
        if (!a.adult && !a.grows_up)
            a.grows_up = kRates.growing_up;
        r.emplace<Animal>(e, std::move(a));
        r.emplace<Pose>(e, Pose { .position = at, .was = at });
        r.emplace<Dice>(e, dice_for(world, e));
        return e;
    }

    bool open_crate(SimWorld* world, entt::entity animal)
    {
        auto& r = world->registry;
        Animal* a = r.try_get<Animal>(animal);
        if (a == nullptr || a->job != AnimalJob::Crated || r.all_of<Held>(animal) || a->flying.value > 0)
            return false;
        a->job = AnimalJob::Idle;
        a->busy = { };
        return true;
    }

    bool lift_animal(SimWorld* world, entt::entity animal)
    {
        auto& r = world->registry;
        Animal* a = r.valid(animal) ? r.try_get<Animal>(animal) : nullptr;
        if (a == nullptr || r.all_of<Held>(animal) || a->flying.value > 0)
            return false;
        a->job = AnimalJob::Crated;
        a->busy = kRates.crated;
        r.emplace<Held>(animal, Held { .height = kTuning.holding.lowest });
        return true;
    }

    bool set_down_animal(SimWorld* world, entt::entity animal, glm::vec3 at, std::optional<i32> enclosure, std::optional<save::model::ObjectiveSet&> goals)
    {
        auto& r = world->registry;
        if (!r.valid(animal) || !r.all_of<Held, Animal, Pose>(animal))
            return false;
        r.remove<Held>(animal);
        Animal& a = r.get<Animal>(animal);
        if (a.escaped && enclosure && goals)
            count_capture(&*goals);
        a.enclosure = enclosure;
        a.escaped = a.escaped && !enclosure;
        a.busy = kRates.crated;
        Pose& pose = r.get<Pose>(animal);
        pose.position = pose.was = at;
        return true;
    }

    bool tranquilise(SimWorld* world, entt::entity animal)
    {
        auto& r = world->registry;
        Animal* a = r.valid(animal) ? r.try_get<Animal>(animal) : nullptr;
        if (a == nullptr || !a->escaped || r.all_of<Held>(animal) || a->job == AnimalJob::Crated || a->job == AnimalJob::Tranquilised || a->job == AnimalJob::AwaitingPickup)
            return false;
        a->job = AnimalJob::Tranquilised;
        a->busy = kRates.dozing;
        return true;
    }

    entt::entity call_keeper(SimWorld* world, entt::entity house)
    {
        auto& r = world->registry;
        const AnimalHouse* called = r.valid(house) ? r.try_get<AnimalHouse>(house) : nullptr;
        if (called == nullptr)
            return entt::null;
        entt::entity nearest = entt::null;
        for (const auto [k, duty, pose] : r.view<const KeeperDuty, const Pose>().each())
        {
            if (duty.job == KeeperJob::Filling && duty.target == house)
                return k;
            const AnimalHouse* own = r.valid(duty.house) ? r.try_get<AnimalHouse>(duty.house) : nullptr;
            const auto* staff = r.try_get<Staff>(k);
            const bool free = duty.job == KeeperJob::Idle || duty.job == KeeperJob::Strolling;
            if (own != nullptr && own->enclosure == called->enclosure && free && (staff == nullptr || (staff->tasks & kFillTroughsTask) != 0) && (nearest == entt::null || glm::distance(pose.position, called->troughs) < glm::distance(r.get<Pose>(nearest).position, called->troughs)))
                nearest = k;
        }
        if (nearest != entt::null)
            r.get<KeeperDuty>(nearest) = { .house = r.get<KeeperDuty>(nearest).house, .job = KeeperJob::Filling, .goal = called->troughs, .target = house, .busy = job_time(&r, nearest, KeeperJob::Filling) };
        return nearest;
    }

    void import_animal_houses(SimWorld* world, std::span<const AnimalHouse> houses, std::span<const KeeperPost> keepers)
    {
        auto& r = world->registry;
        std::vector<entt::entity> homes;
        for (const AnimalHouse& house : houses)
        {
            homes.push_back(r.create());
            r.emplace<AnimalHouse>(homes.back(), house);
        }
        std::vector<bool> kept(houses.size(), false);
        for (const auto& [keeper, enclosure, holding] : keepers)
        {
            if (!r.valid(keeper) || !r.all_of<Pose>(keeper))
                continue;
            const glm::vec3 at = r.get<Pose>(keeper).position;
            std::optional<usize> best;
            const auto better = [&](usize i) { return !best || (kept[i] != kept[*best] ? !kept[i] : glm::distance(houses[i].troughs, at) < glm::distance(houses[*best].troughs, at)); };
            for (usize i = 0; i < houses.size(); ++i)
                if (houses[i].enclosure == enclosure && better(i))
                    best = i;
            if (!best)
                continue;
            kept[*best] = true;
            r.emplace_or_replace<KeeperDuty>(keeper, KeeperDuty { .house = homes[*best] });
            r.emplace_or_replace<Dice>(keeper, dice_for(world, keeper));
            if (holding)
                r.emplace_or_replace<KeeperTool>(keeper, KeeperTool { .holding = *holding, .fetching = *holding });
        }
    }

    void import_animals(SimWorld* world, std::span<const save::model::ZooAnimal> saved, const std::function<std::optional<i32>(glm::vec2)>& enclosure, const std::function<std::string(const save::model::ZooAnimal&)>& name, f32 now, std::span<const save::model::Guest> saved_guests, std::span<const entt::entity> guests)
    {
        // The park keeps times in calendar units.
        const auto months = [](f32 units) { return units::Seconds { units / save::model::GameClock::kUnitsPerMonth * kAnimalMonth.value }; };
        // A guest the save refers to, and their name, which their thoughts and adoptions keep after they leave.
        struct Known
        {
            entt::entity guest = entt::null;
            std::string name { };
        };
        const auto known = [&](save::model::PeopleRef ref) {
            const auto at = ref ? std::ranges::find(saved_guests, ref.id, [](const save::model::Guest& g) { return g.person.id; }) : saved_guests.end();
            if (at == saved_guests.end())
                return Known { };
            const auto i = static_cast<usize>(at - saved_guests.begin());
            return Known { .guest = i < guests.size() ? guests[i] : entt::null, .name = at->person.name };
        };
        std::vector<entt::entity> placed; // By place in `saved`
        for (const save::model::ZooAnimal& z : saved)
        {
            // Its model's place: rows of the x, y and z axes, then the position.
            const glm::vec3 at { z.world[12], z.world[13], z.world[14] };
            const std::optional<i32> in = enclosure ? enclosure({ at.x, at.z }) : std::nullopt;
            // The park keeps how fed, watered and in company it is, where we keep how much it wants each.
            const auto share = [](f32 v) { return units::Share { std::clamp(v, 0.0f, 1.0f) }; };
            const Animal loaded { .species = z.species, .name = name(z), .adult = z.is_adult, .male = z.is_male, .enclosure = in, .hunger = share(1 - z.food), .thirst = share(1 - z.drink), .tiredness = share(z.tiredness), .loneliness = share(1 - z.social), .health = share(z.health) };
            const entt::entity e = add_animal(world, &loaded, at);
            auto& r = world->registry;
            r.get<Pose>(e).heading.value = r.get<Pose>(e).was_heading.value = math::atan2(z.world[8], z.world[10]);
            Animal& animal = r.get<Animal>(e);
            if (!z.in_crate)
            {
                animal.job = AnimalJob::Idle;
                animal.busy = { };
            }
            animal.escaped = !in && !z.in_crate;
            animal.age = months(std::max(0.0f, now - z.date_of_birth));
            // The park keeps a young one's age at growing up in whole months.
            if (z.species_life_expectancy > 0)
                animal.grows_up = units::Seconds { static_cast<f32>(z.species_life_expectancy) * kAnimalMonth.value };
            if (z.pregnancy_timer)
            {
                animal.due = months(std::max(0.0f, *z.pregnancy_timer));
                animal.litter = std::max(1, z.babies_in_womb);
            }
            animal.generation = std::max(1, z.generation_suffix);
            // shortcut: the rest is taken to count in calendar units like the pregnancy, and flag bit 0 to mark one
            // born in the park, as no shipped park has either; settle both with a park saved just after a birth.
            animal.rest = months(std::max(0.0f, z.dont_breed_timer));
            animal.origin = (z.flags & 1) != 0 ? AnimalOrigin::Bred : AnimalOrigin::Bought;
            // A fuller colon leaves its dung sooner.
            animal.dung_in = units::Seconds { kRates.dung.value * (1 - std::clamp(z.colon_fullness, 0.0f, 1.0f)) };
            animal.empty_troughs = std::max(0, z.troughs_found_empty);
            animal.missed_house = static_cast<u8>(std::clamp<i32>(z.births_away_from_house, 0, kRates.missed_houses));
            // Its nature, on the park's scale of 0 to 20; a park that gave none leaves it to be drawn for its species.
            AnimalCare care { .turned_away = std::max(0, z.troughs_found_taken), .out_of_reach = std::max(0, z.house_out_of_reach), .greed = z.greed };
            care.neglected = months(std::max(0.0f, z.low_health_time));
            care.warned = care.neglected >= kAnimalCareRates.warning;
            if (z.species_hunger > 0)
            {
                care.appetite = std::clamp(z.species_hunger, 1, 20);
                care.sociability = std::clamp(z.species_social, 0, 20);
                care.appeal = std::clamp(z.species_peep_enjoyment, 0, 20);
                care.water_use = std::clamp(z.species_water_req, 0, 20);
                care.nature_kept = true;
            }
            r.emplace_or_replace<AnimalCare>(e, std::move(care));
            if ((z.adoption_fee != Adoption { }.fee.value && z.adoption_fee > 0) || !z.adopters.empty())
            {
                Adoption adoption { .fee = { z.adoption_fee > 0 ? z.adoption_fee : Adoption { }.fee.value }, .due = kAnimalMonth };
                for (const save::model::ZooAdopter& a : z.adopters | std::views::take(kAnimalLookRates.adopters))
                    adoption.adopters.push_back({ .guest = known(a.guest).guest, .name = a.name, .signed_at = { a.fee } });
                r.emplace<Adoption>(e, std::move(adoption));
            }
            // The park keeps them in a ring; ours run newest first, timed back from the run's start.
            AnimalThoughts thoughts;
            for (const save::model::Thought& t : z.thoughts)
                if (!t.empty() && t.time)
                    thoughts.recent.push_back({ .kind = static_cast<ThoughtKind>(t.id), .guest = known(t.other).name, .time = { -months(std::max(0.0f, now - *t.time)).value }, .variant = static_cast<u32>(t.variant) });
            std::ranges::stable_sort(thoughts.recent, std::ranges::greater { }, [](const AnimalThought& t) { return t.time.value; });
            if (thoughts.recent.size() > kAnimalLookRates.kept)
                thoughts.recent.resize(kAnimalLookRates.kept);
            if (!thoughts.recent.empty())
                r.emplace<AnimalThoughts>(e, std::move(thoughts));
            placed.push_back(e);
        }
        // The families, once every animal is in.
        const auto entity_of = [&](save::model::PeopleRef ref) {
            const auto at = std::ranges::find(saved, ref.id, &save::model::ZooAnimal::id);
            return ref && at != saved.end() ? placed[static_cast<usize>(at - saved.begin())] : entt::null;
        };
        for (usize i = 0; i < saved.size(); ++i)
        {
            Animal& animal = world->registry.get<Animal>(placed[i]);
            animal.mother = entity_of(saved[i].mother);
            animal.father = entity_of(saved[i].father);
            animal.mate = animal.due ? entity_of(saved[i].mate) : entt::null;
        }
    }

    usize import_dung(SimWorld* world, std::span<const save::model::Litter> litter, const std::function<std::optional<i32>(glm::vec2)>& enclosure)
    {
        usize added = 0;
        for (const save::model::Litter& l : litter)
        {
            if (l.type < save::model::kFirstDungType || l.state != save::model::LitterState::OnGround)
                continue;
            const glm::vec3 at { l.position.x, l.position.y, l.position.z };
            const entt::entity d = world->registry.create();
            world->registry.emplace<Dung>(d, Dung { .enclosure = enclosure ? enclosure({ at.x, at.z }) : std::nullopt, .size = static_cast<u8>(std::min(l.type - save::model::kFirstDungType, 2)) });
            world->registry.emplace<Pose>(d, Pose { .position = at, .was = at });
            ++added;
        }
        return added;
    }

    usize step_animals(SimWorld* world, const AnimalGround* ground, units::Seconds dt, park::ParkMessages* messages)
    {
        auto& r = world->registry;
        const f32 now = static_cast<f32>(world->tick) * kTickSeconds;

        // 1. What the rest needs: the park's inspector, the houses with their clocks, and the dung in each enclosure.
        // The park's inspector, who tells the player what is wrong; null when it has none.
        const auto workers = r.view<const Staff>();
        const auto inspecting = std::ranges::find_if(workers, [&](entt::entity w) { return workers.get<const Staff>(w).role == StaffRole::Inspector; });
        const entt::entity inspector = inspecting != workers.end() ? *inspecting : entt::null;
        const auto houses = r.view<AnimalHouse>();
        for (auto [e, house] : houses.each())
            house.since_fed.value += dt.value;
        // The house in `enclosure` nearest `at` that the animal `animal` eats at, null for none.
        const auto house_for = [&](entt::entity animal, std::optional<i32> enclosure, glm::vec3 at) {
            entt::entity best = entt::null;
            f32 nearest = 0;
            for (const auto [h, house] : houses.each())
            {
                const f32 d = glm::distance(house.troughs, at);
                if (house.enclosure == enclosure && eats_at(&r, animal, h) && (best == entt::null || d < nearest))
                {
                    best = h;
                    nearest = d;
                }
            }
            return best;
        };
        // Dung by enclosure, less what the animals living there put up with.
        std::vector<i32> dung_in;
        const auto count_in = [&](std::optional<i32> enclosure, i32 n) {
            if (!enclosure)
                return;
            dung_in.resize(std::max(dung_in.size(), static_cast<usize>(*enclosure) + 1));
            dung_in[static_cast<usize>(*enclosure)] += n;
        };
        for (const auto [a, animal] : r.view<const Animal>().each())
            count_in(animal.enclosure, -kRates.dung_limit);
        for (const auto [d, dung] : r.view<const Dung>().each())
            count_in(dung.enclosure, 1);
        const auto dung_over = [&](std::optional<i32> enclosure) { return enclosure && static_cast<usize>(*enclosure) < dung_in.size() ? dung_in[static_cast<usize>(*enclosure)] : 0; };

        // 2. People on open ground, off the paths, run from the nearest dangerous animal near them, awake and out of its
        // crate, that stands where they do: in their enclosure, or loose outside every one. How near it frightens
        // them goes by its danger, and once running they keep on further.
        // shortcut: a guest runs on their last seconds when the animal is darted; keep the animal they flee to stop at once if it shows.
        for (auto [g, drop, at, visitor] : r.view<Dropped, const Pose, const Visitor>().each())
        {
            const glm::vec2 here { at.position.x, at.position.z };
            const std::optional<i32> region = ground->enclosure ? ground->enclosure(here) : std::nullopt;
            f32 nearest = std::numeric_limits<f32>::max();
            for (const auto [a, animal, danger, pose] : r.view<const Animal, const Danger, const Pose>(entt::exclude<Held>).each())
            {
                const u8 level = std::min<u8>(danger.by_age[(animal.adult ? 0u : 2u) + (animal.male ? 0u : 1u)], kRates.scare_reach.size() - 1);
                const bool awake = animal.job != AnimalJob::Crated && animal.job != AnimalJob::Tranquilised && animal.job != AnimalJob::AwaitingPickup;
                const bool beside = animal.escaped ? !region : region && region == animal.enclosure;
                if (const glm::vec2 there { pose.position.x, pose.position.z }; awake && beside && glm::distance(here, there) < std::min(kRates.scare_reach[level].value * (drop.fleeing.value > 0 ? kRates.calm_beyond : 1.0f), nearest))
                {
                    nearest = glm::distance(here, there);
                    drop.fled = there;
                    drop.fleeing = kRates.scared;
                }
            }
        }

        // 3. The animals.
        struct DroppedDung
        {
            glm::vec3 at { };
            std::optional<i32> enclosure { };
        };
        std::vector<DroppedDung> dropped;  // Left this step
        std::vector<entt::entity> killed;  // By predators this step
        std::vector<entt::entity> mothers; // Giving birth to a young one this step
        {
            const auto hunters = r.view<Hunter>();
            const auto animals = r.view<Animal, Pose, Dice>();
            for (auto [e, animal, pose, dice] : animals.each())
            {
                // 1. Held, crated or darted, it does nothing more.
                if (r.all_of<Held>(e))
                    continue; // Its crate hangs from the pointer, which places it
                pose.was = pose.position;
                pose.was_heading = pose.heading;
                if (animal.job == AnimalJob::Crated && animal.flying.value > 0)
                {
                    animal.flying.value = std::max(animal.flying.value - dt.value, 0.0f);
                    continue;
                }
                if (animal.job == AnimalJob::Crated)
                {
                    animal.busy.value -= dt.value;
                    if (animal.busy.value <= 0)
                        animal.job = AnimalJob::Idle;
                    continue;
                }
                // Darted: asleep where it fell, then in the crate that came round it, waiting for the player's hand.
                if (animal.job == AnimalJob::Tranquilised || animal.job == AnimalJob::AwaitingPickup)
                {
                    animal.busy.value = std::max(animal.busy.value - dt.value, 0.0f);
                    if (animal.job == AnimalJob::Tranquilised && animal.busy.value <= 0)
                    {
                        animal.job = AnimalJob::AwaitingPickup;
                        animal.busy = kRates.crate_fade;
                    }
                    continue;
                }

                // 2. Where it stands decides its enclosure; in none, it is out. Its needs grow, and its health follows them.
                const std::optional<i32> standing = ground->enclosure ? ground->enclosure({ pose.position.x, pose.position.z }) : animal.enclosure;
                if (!standing && !animal.escaped)
                    park::post(messages, { .text_key = std::string(kAnimalEscaped), .subject_name = animal.name });
                animal.escaped = !standing;
                animal.enclosure = standing;
                const bool asleep = animal.job == AnimalJob::Sleeping && glm::distance(pose.position, animal.goal) < kAnimalCareRates.at_troughs.value; // Beside the troughs, not on the way
                const units::Seconds needs { asleep ? dt.value * kRates.asleep.value : dt.value };
                rise(&animal.hunger, needs, kRates.hungry);
                rise(&animal.thirst, needs, kRates.thirsty);
                if (animal.job != AnimalJob::Sleeping)
                    rise(&animal.tiredness, dt, kRates.sleepy);
                // How content it is with whoever shares its enclosure, out of their crates, follows them at once.
                Company company { .young = !animal.adult };
                for (const entt::entity o : animals)
                {
                    const Animal& other = animals.get<Animal>(o);
                    if (o == e || other.enclosure != animal.enclosure || other.job == AnimalJob::Crated)
                        continue;
                    ++(other.species == animal.species ? company.own : company.others);
                    const bool kin = animal.adult ? !other.adult && (other.mother == e || other.father == e) : o == animal.mother || o == animal.father;
                    company.family += kin ? 1 : 0;
                }
                auto& care = r.get_or_emplace<AnimalCare>(e);
                animal.loneliness = { 1 - contentment(care.sociability, company, &care.annoyed).value };
                animal.dung_in.value -= dt.value;
                if (animal.dung_in.value <= 0 && !animal.escaped)
                {
                    animal.dung_in = kRates.dung;
                    dropped.push_back({ .at = pose.position, .enclosure = animal.enclosure });
                }
                // Health sinks while something ails it, and otherwise mends as far as its habitat and company let it.
                const bool ailing = animal.hunger.value >= 1 || animal.thirst.value >= 1 || dung_over(animal.enclosure) > 0;
                const f32 most = most_health(&r, e).value;
                if (ailing || animal.health.value > most)
                    animal.health.value = std::max(ailing ? 0.0f : most, animal.health.value - dt.value / kRates.sickening.value);
                else
                    animal.health.value = std::min(most, animal.health.value + dt.value / kRates.mending.value);

                // 3. A grown predator after its kind, at rest or strolling in its enclosure, gives chase once it is seen
                // near enough; prey seen first by the predator is chased from nearer, below.
                const auto preys_on = [&](const Hunter& hunter, const Animal& prey) { return std::ranges::any_of(hunter.prey, [&](const std::string& p) { return strings::equals_ignoring_case(p, prey.species); }); };
                const auto ready_to_hunt = [&](const Animal& a) { return a.adult && !a.escaped && (a.job == AnimalJob::Strolling || (a.job == AnimalJob::Idle && a.busy.value <= 0)); };
                const auto chased = [&](entt::entity prey) { return std::ranges::any_of(hunters, [&](entt::entity h) { return hunters.get<Hunter>(h).quarry == prey; }); };
                const bool on_walkable = !ground->walkable || ground->walkable({ pose.position.x, pose.position.z });
                if (!animal.escaped && on_walkable && (animal.job == AnimalJob::Idle || animal.job == AnimalJob::Strolling) && !chased(e) && !std::ranges::contains(killed, e))
                    for (const entt::entity h : hunters)
                    {
                        Hunter& hunter = hunters.get<Hunter>(h);
                        const Animal* predator = h != e ? r.try_get<Animal>(h) : nullptr;
                        if (hunter.quarry == entt::null && predator != nullptr && predator->enclosure == animal.enclosure && ready_to_hunt(*predator) && preys_on(hunter, animal) && glm::distance(r.get<Pose>(h).position, pose.position) <= kRates.flee_reach.value)
                        {
                            hunter.quarry = e;
                            animal.job = AnimalJob::Idle; // Off what it was doing, to run
                            break;
                        }
                    }
                // 4. Running from a predator after it, to the spot of a few in its enclosure farthest from it.
                const auto chaser = std::ranges::find_if(hunters, [&](entt::entity h) { return hunters.get<Hunter>(h).quarry == e; });
                if (chaser != hunters.end())
                {
                    const bool arrived = animal.job == AnimalJob::Strolling && walk_round(&r, e, &pose, animal.goal, kRates.flee_pace, dt, ground, animal.enclosure);
                    if (animal.job != AnimalJob::Strolling || arrived)
                    {
                        const glm::vec3 from = r.get<Pose>(*chaser).position;
                        const glm::vec2 away = glm::vec2(pose.position.x - from.x, pose.position.z - from.z);
                        const glm::vec2 here { pose.position.x, pose.position.z };
                        const glm::vec2 straight_on = here + (glm::length(away) > 0 ? glm::normalize(away) : glm::vec2(1, 0)) * kRates.roam.value;
                        // Straight on only while that stays in its enclosure on ground it walks; never out of it.
                        const bool stays_in = (!ground->enclosure || ground->enclosure(straight_on) == animal.enclosure) && (!ground->walkable || ground->walkable(straight_on));
                        glm::vec2 best = stays_in ? straight_on : here;
                        for (i32 i = 0; ground->somewhere && i < kRates.stroll_tries; ++i)
                            if (const auto spot = ground->somewhere(animal.enclosure, dice.state); spot && (i == 0 || glm::distance(*spot, { from.x, from.z }) > glm::distance(best, { from.x, from.z })))
                                best = *spot;
                        animal.job = AnimalJob::Strolling;
                        animal.goal = { best.x, 0.0f, best.y };
                    }
                    continue;
                }
                // 5. A grown predator goes after the nearest of its prey in reach in its enclosure, hungry or not, and once
                // it catches it, eats it. One loaded from a save waits for its species to name its prey, keeping its chase.
                if (Hunter* hunter = r.try_get<Hunter>(e); hunter != nullptr && !hunter->prey.empty() && !animal.escaped)
                {
                    const auto huntable = [&](entt::entity o) {
                        const Animal* other = r.valid(o) ? r.try_get<Animal>(o) : nullptr;
                        return other != nullptr && other->enclosure == animal.enclosure && other->job != AnimalJob::Crated && !other->escaped && !std::ranges::contains(killed, o) && preys_on(*hunter, *other);
                    };
                    if (!huntable(hunter->quarry))
                        hunter->quarry = entt::null;
                    if (hunter->quarry == entt::null && ready_to_hunt(animal))
                    {
                        for (const auto [o, other, at] : r.view<const Animal, const Pose>().each())
                            if (huntable(o) && !chased(o) && (!ground->walkable || ground->walkable({ at.position.x, at.position.z })) && glm::distance(at.position, pose.position) <= kRates.hunt_reach.value && (hunter->quarry == entt::null || glm::distance(at.position, pose.position) < glm::distance(r.get<Pose>(hunter->quarry).position, pose.position)))
                                hunter->quarry = o;
                        if (hunter->quarry != entt::null)
                            r.get<Animal>(hunter->quarry).job = AnimalJob::Idle; // Off what it was doing, to run
                    }
                    if (hunter->quarry != entt::null)
                    {
                        animal.job = AnimalJob::Strolling;
                        animal.goal = r.get<Pose>(hunter->quarry).position;
                        walk_round(&r, e, &pose, animal.goal, kRates.chase_pace, dt, ground, animal.enclosure);
                        if (glm::distance(pose.position, animal.goal) <= kRates.pounce.value)
                        {
                            killed.push_back(hunter->quarry);
                            hunter->quarry = entt::null;
                            animal.hunger = { };
                            animal.job = AnimalJob::Idle;
                            animal.busy = kRates.eating;
                        }
                        continue;
                    }
                }

                // 6. Its job: idle, strolling, feeding, sleeping, playing or giving birth.
                const entt::entity home = house_for(e, animal.enclosure, pose.position);
                AnimalHouse* house = home != entt::null ? &houses.get<AnimalHouse>(home) : nullptr;
                switch (animal.job)
                {
                    case AnimalJob::Crated:
                    case AnimalJob::Tranquilised: // Never here: darted ones stand still, above
                    case AnimalJob::AwaitingPickup:
                        break;
                    case AnimalJob::Idle:
                        animal.busy.value -= dt.value;
                        if (animal.busy.value > 0)
                            break;
                        // Due, she sets off for a house to give birth, or once she has found none often enough gives
                        // birth where she stands.
                        if (animal.due && animal.due->value <= 0)
                        {
                            if (animal.missed_house < kRates.missed_houses && house == nullptr)
                            {
                                ++animal.missed_house;
                                animal.busy = kRates.birth_tries;
                                break;
                            }
                            if (animal.missed_house < kRates.missed_houses && animal.missed_house % kRates.birth_reminder == 0)
                            {
                                park::post(messages, { .text_key = std::string(kAnimalAboutToGiveBirth), .subject_name = animal.name });
                                animal.missed_house = 0;
                            }
                            animal.job = AnimalJob::Birthing;
                            animal.goal = animal.missed_house < kRates.missed_houses ? house->troughs : pose.position;
                            animal.busy = kRates.birth_gap;
                            break;
                        }
                        if (house != nullptr && animal.hunger.value >= kRates.wants.value && house->food.value <= 0 && ++animal.empty_troughs >= kRates.empty_tries)
                        {
                            animal.empty_troughs = 0;
                            if (inspector != entt::null)
                                tell(&r, inspector, Finding::TroughsEmpty, e, now);
                        }
                        if (house != nullptr && (animal.hunger.value >= kRates.wants.value || animal.thirst.value >= kRates.wants.value) && (house->food.value > 0 || house->water.value > 0) && welcome_at(&r, ground, e, home, inspector, now))
                        {
                            animal.job = AnimalJob::Feeding;
                            animal.goal = house->troughs;
                            animal.busy = kRates.eating;
                        }
                        else if (house != nullptr && animal.tiredness.value >= kRates.wants.value)
                        {
                            animal.job = AnimalJob::Sleeping;
                            animal.goal = house->troughs;
                            animal.busy = kRates.sleeping;
                        }
                        else if (const entt::entity other = !animal.escaped && random::chance(&dice.state, kRates.play_chance.value) ? playmate(&r, e, &animal, pose.position) : entt::null; other != entt::null)
                        {
                            // Off to play beside the other, which waits where it stands.
                            Animal& them = r.get<Animal>(other);
                            const glm::vec3 there = r.get<const Pose>(other).position;
                            const glm::vec3 apart = pose.position - there;
                            const f32 far = glm::length(glm::vec2(apart.x, apart.z));
                            // Beside it on this side, clear of it by both their builds, or where it stands when that is past the fence.
                            const auto half = [&](entt::entity a) { return r.all_of<AnimalBuild>(a) ? r.get<const AnimalBuild>(a).half_width.value : 0.0f; };
                            const f32 gap = std::max(kRates.play_apart.value, half(e) + half(other));
                            const glm::vec3 beside = far > 0 ? there + apart * (gap / far) : pose.position;
                            animal.goal = !ground->enclosure || ground->enclosure({ beside.x, beside.z }) == animal.enclosure ? beside : pose.position;
                            animal.job = them.job = AnimalJob::Playing;
                            animal.busy = them.busy = kRates.playing;
                            animal.partner = other;
                            them.partner = e;
                            them.goal = there;
                        }
                        else if (const auto spot = animal.escaped ? std::optional(roam_spot(pose.position, &dice.state)) : beside_mother(&r, ground, &animal, &dice.state).or_else([&] { return stroll_spot(&r, ground, animal.enclosure, &dice.state); }))
                        {
                            animal.job = AnimalJob::Strolling;
                            animal.goal = *spot;
                        }
                        else
                            animal.busy = kRates.idle;
                        break;
                    case AnimalJob::Strolling:
                    {
                        // Facing well away from its way, it first turns on the spot, as fast as the turn it began with turns it.
                        const glm::vec3 next = next_point(&r, e, &pose, animal.goal, ground, animal.enclosure);
                        AnimalBuild& build = r.get_or_emplace<AnimalBuild>(e);
                        if (const f32 off = std::remainder(math::atan2(next.x - pose.position.x, next.z - pose.position.z) - pose.heading.value, 2 * std::numbers::pi_v<f32>); std::abs(off) > kRates.facing_slack.value && flat(next) != flat(pose.position))
                        {
                            const usize step = build.turn_step.value_or(turn_step({ off }));
                            build.turn_step = step;
                            pose.heading.value += std::copysign(std::min(std::abs(off), build.turning[step].value * dt.value), off);
                            break;
                        }
                        build.turn_step.reset();
                        if (walk_round(&r, e, &pose, animal.goal, kRates.animal_pace, dt, ground, animal.enclosure))
                        {
                            animal.job = AnimalJob::Idle;
                            animal.busy.value = idle_seconds(&dice.state);
                        }
                        break;
                    }
                    case AnimalJob::Feeding:
                    case AnimalJob::Sleeping:
                        if (!walk_round(&r, e, &pose, animal.goal, kRates.animal_pace, dt, ground, animal.enclosure))
                            break;
                        animal.busy.value -= dt.value;
                        if (animal.busy.value > 0)
                            break;
                        if (animal.job == AnimalJob::Sleeping)
                            animal.tiredness = { };
                        else if (house != nullptr)
                        {
                            // What the troughs hold goes as far as it goes.
                            const auto take = [&](units::Share& trough, units::Share& need) {
                                const f32 had = trough.value;
                                trough.value = std::max(0.0f, trough.value - kRates.meal.value);
                                if (had > 0)
                                    need = { };
                            };
                            take(house->food, animal.hunger);
                            if (animal.hunger.value == 0)
                                animal.empty_troughs = 0;
                            take(house->water, animal.thirst);
                        }
                        animal.job = AnimalJob::Idle;
                        animal.busy.value = std::max(idle_seconds(&dice.state), kRates.getting_up.value);
                        break;
                    case AnimalJob::Playing:
                    {
                        if (!walk_round(&r, e, &pose, animal.goal, kRates.animal_pace, dt, ground, animal.enclosure))
                            break;
                        animal.goal = pose.position; // Kept off short of its spot, it plays where it stopped
                        const Animal* them = r.valid(animal.partner) ? r.try_get<Animal>(animal.partner) : nullptr;
                        if (them == nullptr || them->job != AnimalJob::Playing || them->partner != e)
                        {
                            animal.job = AnimalJob::Idle;
                            animal.partner = entt::null;
                            animal.busy.value = idle_seconds(&dice.state);
                            break;
                        }
                        // Facing each other, they play once both stand.
                        const Pose& their = r.get<const Pose>(animal.partner);
                        if (glm::distance(glm::vec2(their.position.x, their.position.z), glm::vec2(them->goal.x, them->goal.z)) > 0)
                            break;
                        pose.heading.value = math::atan2(their.position.x - pose.position.x, their.position.z - pose.position.z);
                        animal.busy.value -= dt.value;
                        if (animal.busy.value > 0)
                            break;
                        animal.job = AnimalJob::Idle;
                        animal.partner = entt::null;
                        animal.busy.value = idle_seconds(&dice.state);
                        break;
                    }
                    case AnimalJob::PlayingWithToy:
                        // The toy (step_toys) keeps `goal` on itself and ends the play; a pressing need ends it sooner.
                        if (std::max({ animal.hunger.value, animal.thirst.value, animal.tiredness.value }) >= kRates.wants.value)
                        {
                            animal.job = AnimalJob::Idle;
                            animal.busy = { };
                        }
                        else if (glm::distance(glm::vec2(pose.position.x, pose.position.z), glm::vec2(animal.goal.x, animal.goal.z)) > kToyRates.touch.value)
                            walk_round(&r, e, &pose, animal.goal, kRates.animal_pace, dt, ground, animal.enclosure);
                        break;
                    case AnimalJob::Birthing:
                        if (!walk_round(&r, e, &pose, animal.goal, kRates.animal_pace, dt, ground, animal.enclosure))
                            break;
                        animal.busy.value -= dt.value;
                        if (animal.busy.value > 0)
                            break;
                        animal.busy.value += kRates.birth_gap.value;
                        mothers.push_back(e);
                        break;
                }
            }
        }

        // 4. Two animals standing still in their enclosure nearer than their builds allow step apart, half the overlap
        // each, where the ground lets them; one at something there keeps its goal beside it.
        {
            const auto standing = [&](const Animal& a, const Pose& at) { return a.enclosure && !a.escaped && a.job != AnimalJob::Crated && at.position == at.was; };
            const auto half_width = [&](entt::entity a) { return r.all_of<AnimalBuild>(a) ? r.get<const AnimalBuild>(a).half_width.value : AnimalBuild { }.half_width.value; };
            const auto step_aside = [&](Animal* a, Pose* at, glm::vec2 shift) {
                const glm::vec2 p = flat(at->position) + shift;
                if ((ground->enclosure && ground->enclosure(p) != a->enclosure) || (ground->walkable && !ground->walkable(p) && !door_house_at(&r, p)))
                    return;
                at->position = { p.x, ground->height ? ground->height(p) : at->position.y, p.y };
                if (a->job != AnimalJob::Idle && a->job != AnimalJob::Strolling)
                    a->goal += glm::vec3 { shift.x, 0, shift.y };
            };
            const auto animals = r.view<Animal, Pose>(entt::exclude<Held>);
            for (auto [a, one, at] : animals.each())
                for (auto [b, other, there] : animals.each())
                {
                    if (entt::to_integral(b) <= entt::to_integral(a) || other.enclosure != one.enclosure || !standing(one, at) || !standing(other, there))
                        continue;
                    const glm::vec2 apart = flat(there.position) - flat(at.position);
                    const f32 far = glm::length(apart);
                    const f32 room = half_width(a) + half_width(b);
                    if (far >= room)
                        continue;
                    // One showing off at a gallery holds its spot, and the other steps the whole way; two there stand
                    // where the gallery put them.
                    const bool one_holds = r.all_of<ShowingOff>(a);
                    const bool other_holds = r.all_of<ShowingOff>(b);
                    if (one_holds && other_holds)
                        continue;
                    const f32 ones_share = one_holds ? 0.0f : other_holds ? 1.0f : 0.5f;
                    const glm::vec2 shift = (far > 0 ? apart / far : glm::vec2 { 1, 0 }) * (room - far);
                    step_aside(&one, &at, -shift * ones_share);
                    step_aside(&other, &there, shift * (1 - ones_share));
                }
        }

        // 5. The dung dropped and the prey killed this step.
        for (const auto& [at, enclosure] : dropped)
        {
            const entt::entity d = r.create();
            // shortcut: every animal leaves the smallest kind; upgrade when a species' data gives its size.
            r.emplace<Dung>(d, Dung { enclosure });
            r.emplace<Pose>(d, Pose { .position = at, .was = at });
        }
        for (const entt::entity prey : killed)
        {
            const Animal& dead = r.get<Animal>(prey);
            const Pose fell = r.get<Pose>(prey);
            park::post(messages, { .text_key = std::string(kAnimalKilled), .subject_name = dead.name, .place = fell.position });
            for (const auto [g, at, visitor, dice] : r.view<const Pose, const Visitor, const Dice>().each())
                if (glm::distance(at.position, fell.position) < kRates.seen.value)
                    think(&r, g, ThoughtKind::AnimalKilled, entt::null, now);
            const entt::entity body = r.create();
            r.emplace<Carcass>(body, Carcass { .species = dead.species, .adult = dead.adult, .male = dead.male, .left = kRates.carcass });
            r.emplace<Pose>(body, Pose { .position = fell.position, .heading = fell.heading, .was = fell.position, .was_heading = fell.heading });
            r.destroy(prey);
        }
        // 6. Bodies sink slowly into the ground, step by step, and are gone once under it.
        {
            std::vector<entt::entity> cleared;
            for (auto [c, carcass] : r.view<Carcass>().each())
            {
                carcass.left.value -= dt.value;
                const f32 age = kRates.carcass.value - carcass.left.value;
                carcass.sunk.value = std::floor(age / kRates.sinking.value) * kRates.sinking.value / kRates.carcass.value * kRates.sunk.value;
                if (carcass.left.value <= 0)
                    cleared.push_back(c);
            }
            r.destroy(cleared.begin(), cleared.end());
        }

        // 7. Growing up, and breeding. Now and then an adult male out of his crate tries for a mate in his enclosure.
        // With the breeding cheat on he tries far more often, and neither contentment, rest nor room holds a pair back.
        usize changed = 0; // Animals grown up or born, this step
        {
            const bool always = world->cheats.constant_breeding;
            const auto content = [](const Animal& a) { return std::min(a.health.value, 1 - std::max({ a.hunger.value, a.thirst.value, a.loneliness.value })); };
            for (auto [e, animal, dice] : r.view<Animal, Dice>().each())
            {
                animal.rest.value = std::max(0.0f, animal.rest.value - dt.value);
                animal.age.value += dt.value;
                if (!animal.adult && animal.grows_up && animal.age.value >= animal.grows_up->value)
                {
                    animal.adult = true;
                    park::post(messages, { .text_key = std::string(kAnimalGrownUp), .subject_name = animal.name });
                    ++changed;
                }
                if (animal.due)
                    animal.due->value = std::max(0.0f, animal.due->value - dt.value);
                if (!animal.adult || !animal.male || animal.job == AnimalJob::Crated || !animal.enclosure || (animal.rest.value > 0 && !always) || !ground->breeding || !random::chance(&dice.state, dt.value / (always ? kRates.cheat_courting : kRates.courting).value))
                    continue;
                const std::optional<AnimalBreeding> facts = ground->breeding(animal.species);
                if (!facts || (content(animal) < facts->contentment.value && !always))
                    continue;
                if (ground->tiles && !always)
                {
                    i32 left = ground->tiles(*animal.enclosure);
                    for (const auto [o, other] : r.view<const Animal>().each())
                        if (other.enclosure == animal.enclosure)
                            left -= other.species == animal.species ? facts->room : ground->breeding(other.species).value_or(AnimalBreeding { }).room;
                    if (left < facts->room)
                        continue;
                }
                const auto willing = [&](const Animal& her) { return her.adult && !her.male && her.species == animal.species && her.enclosure == animal.enclosure && her.job != AnimalJob::Crated && !her.due && ((her.rest.value <= 0 && content(her) >= facts->contentment.value) || always); };
                const auto females = r.view<Animal>();
                const auto count = std::ranges::count_if(females, [&](entt::entity f) { return willing(females.get<Animal>(f)); });
                if (count == 0)
                    continue;
                for (auto pick = random::below(&dice.state, static_cast<u64>(count)); const entt::entity f : females)
                {
                    Animal& her = females.get<Animal>(f);
                    if (!willing(her) || pick-- > 0)
                        continue;
                    // About the species' average: one fewer, as many or one more, and never none.
                    her.litter = std::max(1, facts->litter - 1 + static_cast<i32>(random::below(&dice.state, 3)));
                    her.due = facts->pregnancy;
                    her.mate = e;
                    park::post(messages, { .text_key = std::string(kAnimalPregnant), .subject_name = her.name });
                    break;
                }
            }
        }

        // 8. The young born this step, one to each mother.
        for (const entt::entity m : mothers)
        {
            const Animal mother = r.get<Animal>(m);
            const glm::vec3 at = r.get<Pose>(m).position;
            // A copy: adding the young may move the dice of the animals about.
            random::RandomState dice = r.get<Dice>(m).state;
            const entt::entity father = r.valid(mother.mate) && r.all_of<Animal>(mother.mate) ? mother.mate : entt::null;
            // A parent's age at growing up, picked at random, give or take a tenth.
            const std::optional<units::Seconds> parents = father != entt::null && random::chance(&dice, 0.5) ? r.get<const Animal>(father).grows_up : mother.grows_up;
            const units::Seconds grows_up { parents.value_or(kRates.growing_up).value * static_cast<f32>(random::between(&dice, 0.9, 1.1)) };
            Animal young { .species = mother.species, .overlay = mother.overlay, .adult = false, .male = random::chance(&dice, 0.5), .enclosure = mother.enclosure, .mother = m, .father = father, .grows_up = grows_up, .origin = AnimalOrigin::Bred };
            const bool first_son = young.male && father != entt::null && std::ranges::none_of(r.view<const Animal>(), [&](entt::entity o) {
                                       const Animal& other = r.get<const Animal>(o);
                                       return other.male && other.father == father;
                                   });
            if (first_son)
                young.generation = r.get<const Animal>(father).generation + 1;
            if (ground->name)
                young.name = ground->name(young, first_son ? std::optional<const Animal&>(r.get<const Animal>(father)) : std::nullopt);
            const glm::vec3 beside = at + glm::vec3 { static_cast<f32>(random::between(&dice, -0.5, 0.5)), 0, static_cast<f32>(random::between(&dice, -0.5, 0.5)) };
            const entt::entity y = add_animal(world, &young, beside);
            if (const auto* danger = r.try_get<Danger>(m))
                r.emplace<Danger>(y, *danger);
            if (const auto* hunter = r.try_get<Hunter>(m))
                r.emplace<Hunter>(y, Hunter { .prey = hunter->prey });
            if (const auto* care = r.try_get<AnimalCare>(m)) // Its kind's look to guests
                r.emplace<AnimalCare>(y, AnimalCare { .appeal = care->appeal, .rarity = care->rarity });
            Animal& out = r.get<Animal>(y);
            out.job = AnimalJob::Idle;
            out.busy = { };
            park::post(messages, { .text_key = std::string(kAnimalBorn), .subject_name = mother.name, .other_name = out.name });
            ++changed;
            r.get<Dice>(m).state = dice;
            Animal& her = r.get<Animal>(m);
            if (her.missed_house >= kRates.missed_houses)
                her.health.value = std::max(0.0f, her.health.value - kRates.birth_toll.value);
            if (--her.litter > 0)
                continue;
            her.job = AnimalJob::Idle;
            her.busy = { };
            her.missed_house = 0;
            her.due.reset();
            her.mate = entt::null;
            her.rest = ground->breeding ? ground->breeding(her.species).value_or(AnimalBreeding { }).rest : units::Seconds { };
        }

        // 9. The keepers. Each keeps to the enclosure of their house and fills the troughs of any house in it, as
        // their tasks and patrol allow.
        const auto due = [&](const AnimalHouse& h) { return h.since_fed.value >= kRates.feeding.at(std::to_underlying(h.schedule)).value || h.food.value <= kRates.refill.value || h.water.value <= kRates.refill.value; };
        const auto tasked = [&](entt::entity k, i32 task) {
            const auto* staff = r.try_get<Staff>(k);
            return staff == nullptr || (staff->tasks & task) != 0;
        };
        const auto covers = [&](entt::entity k, glm::vec3 at) {
            const auto* patrol = r.try_get<staff::Patrol>(k);
            return patrol == nullptr || patrol->tiles.empty() || std::ranges::contains(patrol->tiles, glm::ivec2(glm::floor((glm::vec2(at.x, at.z) - world->paths.origin) / world->paths.tile_size)));
        };
        const auto keepers = r.view<KeeperDuty>();
        const auto being_filled = [&](entt::entity h) { return std::ranges::any_of(keepers, [&](entt::entity k) { return (keepers.get<KeeperDuty>(k).job == KeeperJob::Filling || keepers.get<KeeperDuty>(k).job == KeeperJob::Swapping) && keepers.get<KeeperDuty>(k).target == h; }); };
        const auto enclosure_of = [&](const KeeperDuty& duty) { return r.valid(duty.house) && r.all_of<AnimalHouse>(duty.house) ? std::optional<i32> { r.get<AnimalHouse>(duty.house).enclosure } : std::nullopt; };
        for (auto [e, duty, pose, dice] : r.view<KeeperDuty, Pose, Dice>().each())
        {
            pose.was = pose.position;
            pose.was_heading = pose.heading;
            const AnimalHouse* house = r.valid(duty.house) ? r.try_get<AnimalHouse>(duty.house) : nullptr;
            if (house == nullptr)
                continue;
            Staff* staff = r.try_get<Staff>(e);
            const units::Pace pace = kRates.keeper_pace.at(static_cast<usize>(std::clamp(staff != nullptr ? staff->training : staff::kMostTraining, 0, staff::kMostTraining)));
            switch (duty.job)
            {
                case KeeperJob::Idle:
                {
                    duty.busy.value -= dt.value;
                    if (duty.busy.value > 0)
                        break;
                    // The nearest house's troughs when due or running low; then the dung nearest. Escaped animals are
                    // the player's to dart and carry home.
                    entt::entity fill = entt::null;
                    if (tasked(e, kFillTroughsTask))
                        for (const auto [h, other] : houses.each())
                            if (other.enclosure == house->enclosure && due(other) && covers(e, other.troughs) && !being_filled(h) && (fill == entt::null || glm::distance(other.troughs, pose.position) < glm::distance(houses.get<AnimalHouse>(fill).troughs, pose.position)))
                                fill = h;
                    if (fill != entt::null)
                    {
                        duty.job = KeeperJob::Filling;
                        duty.target = fill;
                        duty.goal = houses.get<AnimalHouse>(fill).troughs;
                        duty.busy = job_time(&r, e, duty.job);
                        fetch_tool(&r, ground, e, inspector, now);
                        break;
                    }
                    entt::entity nearest = entt::null;
                    if (tasked(e, kClearDungTask))
                        for (const auto [d, dung, at] : r.view<const Dung, const Pose>().each())
                            if (dung.enclosure == house->enclosure && (nearest == entt::null || glm::distance(at.position, pose.position) < glm::distance(r.get<Pose>(nearest).position, pose.position)))
                                nearest = d;
                    if (nearest != entt::null)
                    {
                        duty.job = KeeperJob::Clearing;
                        duty.target = nearest;
                        duty.goal = r.get<Pose>(nearest).position;
                        duty.busy = job_time(&r, e, duty.job);
                        fetch_tool(&r, ground, e, inspector, now);
                    }
                    else if (const auto spot = stroll_spot(&r, ground, house->enclosure, &dice.state))
                    {
                        duty.job = KeeperJob::Strolling;
                        duty.goal = *spot;
                    }
                    else
                        duty.busy = kRates.idle;
                    break;
                }
                case KeeperJob::Strolling:
                    if (walk_towards(&r, &pose, duty.goal, pace, dt, ground))
                    {
                        duty.job = KeeperJob::Idle;
                        duty.busy.value = idle_seconds(&dice.state);
                    }
                    break;
                case KeeperJob::Swapping:
                    if (!walk_towards(&r, &pose, duty.goal, pace, dt, ground))
                        break;
                    duty.busy.value -= dt.value;
                    if (duty.busy.value <= 0)
                        tool_swapped(&r, e);
                    break;
                case KeeperJob::Filling:
                case KeeperJob::Clearing:
                {
                    // Another keeper may have cleared the dung on the way, or the house be pulled down.
                    AnimalHouse* filled = duty.job == KeeperJob::Filling && r.valid(duty.target) ? r.try_get<AnimalHouse>(duty.target) : nullptr;
                    if (!r.valid(duty.target) || (duty.job == KeeperJob::Filling && filled == nullptr))
                    {
                        duty.job = KeeperJob::Idle;
                        duty.target = entt::null;
                        break;
                    }
                    if (!walk_towards(&r, &pose, duty.goal, pace, dt, ground))
                        break;
                    duty.busy.value -= dt.value;
                    if (duty.busy.value > 0)
                        break;
                    if (filled != nullptr)
                    {
                        r.ctx().emplace<Supplies>().paid[std::to_underlying(park::LedgerLine::AnimalFood)].value += kRates.food.value;
                        filled->food = { 1 };
                        filled->water = { 1 };
                        filled->since_fed = { };
                        if (staff != nullptr)
                            ++staff->filled;
                    }
                    else
                    {
                        r.destroy(duty.target);
                        if (staff != nullptr)
                            ++staff->cleared;
                    }
                    duty.target = entt::null;
                    duty.job = KeeperJob::Idle;
                    duty.busy.value = idle_seconds(&dice.state);
                    break;
                }
            }
        }

        // 10. What the inspector finds: a house due a filling that no keeper of its enclosure is set to fill, or whose
        // keepers' patrols all leave it out. Too much dung they find at a viewing gallery (galleries.hpp).
        if (inspector == entt::null)
            return changed;
        for (const auto [h, house] : houses.each())
            if (due(house) && !being_filled(h))
            {
                bool any = false;
                bool reach = false;
                for (const auto [k, duty] : keepers.each())
                    if (enclosure_of(duty) == house.enclosure && tasked(k, kFillTroughsTask))
                    {
                        any = true;
                        reach = reach || covers(k, house.troughs);
                    }
                if (!any)
                    tell(&r, inspector, Finding::NoKeeperCanReach, h, now);
                else if (!reach)
                    tell(&r, inspector, Finding::KeeperBadZones, h, now);
            }
        return changed;
    }

} // namespace rct3::simulation
