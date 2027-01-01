// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/import_park.hpp"

#include "core/types.hpp"
#include "logging/log.hpp"
#include "math/portable.hpp"
#include "ovl/animated_ride.hpp"
#include "ovl/tracked_ride.hpp"
#include "park/ground/paths.hpp"
#include "park/ground/queues.hpp"
#include "park/object/placement.hpp"
#include "park/path/decks.hpp"
#include "park/path/furniture.hpp"
#include "park/queue_fences.hpp"
#include "park/terrain_mesh.hpp"
#include "simulation/animals.hpp"
#include "simulation/components.hpp"
#include "simulation/crowds.hpp"
#include "simulation/day_clock.hpp"
#include "simulation/fireworks.hpp"
#include "simulation/galleries.hpp"
#include "simulation/golf.hpp"
#include "simulation/guests.hpp"
#include "simulation/holding.hpp"
#include "simulation/item_setup.hpp"
#include "simulation/park/state.hpp"
#include "simulation/parties.hpp"
#include "simulation/race.hpp"
#include "simulation/ratings.hpp"
#include "simulation/ride_walks.hpp"
#include "simulation/rides.hpp"
#include "simulation/staff/care.hpp"
#include "simulation/staff/patrol.hpp"
#include "simulation/staff/work.hpp"
#include "simulation/stalls.hpp"
#include "simulation/swimming.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"
#include "strings/ascii.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <functional>
#include <initializer_list>
#include <limits>
#include <map>
#include <optional>
#include <ranges>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace rct3::simulation
{

    namespace
    {
        bool contains(std::string_view text, std::string_view word)
        {
            return std::ranges::search(text, word, [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == b; }).begin() != text.end();
        }

        /// Drink, food or umbrella, guessed from a name, for items whose kind is unknown or neither feeds nor quenches.
        // shortcut: matches words in item names and kind symbols (Umbrella:cid), upgrade when carried items' kind flags are read.
        std::optional<Product> product_named(std::string_view name)
        {
            for (const std::string_view w : { "drink", "cola", "soda", "juice", "coffee", "lemonade", "shake", "smoothie", "moonshine", "water", "beer", "burdock", "hotchocolate", "hot chocolate" })
                if (contains(name, w))
                    return Product::Drink;
            for (const std::string_view w : { "burger", "fries", "fry", "chips", "pizza", "hotdog", "hot dog", "popcorn", "candy", "cotton", "ice cream", "icecream", "donut", "chicken", "pretzel", "food", "noodle", "taco", "sandwich", "cookie", "nugget", "kebab", "sub", "steak", "pie", "sweets", "floss", "toffee", "delight", "hershey" })
                if (contains(name, w))
                    return Product::Food;
            if (contains(name, "umbrella"))
                return Product::Umbrella;
            return std::nullopt;
        }

        /// Whether an item of kind `k` is kept rather than used up: a souvenir, sold for a price, neither eaten nor
        /// drunk, nor a map or an empty.
        bool keepsake(const rct3::park::CarriedKind* k)
        {
            return !k->empty && !k->map && std::ranges::all_of(k->effects, [](f32 e) { return e == 0; }) && std::ranges::any_of(k->worth, [](i64 w) { return w > 0; });
        }

        /// Whether food or drink by that name is served cold or hot, guessed from the name as product_named does.
        Serve serve_named(std::string_view name)
        {
            for (const std::string_view w : { "ice cream", "icecream", "shake", "slush", "frozen", "smoothie", "lolly", "sundae", "sorbet" })
                if (contains(name, w))
                    return Serve::Cold;
            for (const std::string_view w : { "coffee", "hotchocolate", "hot chocolate", "cocoa", "soup" })
                if (contains(name, w))
                    return Serve::Hot;
            return Serve::Any;
        }

        /// Whether a ride by that kind's symbol splashes its riders: boats, flumes, rapids and water slides.
        // shortcut: matches words in the ride kinds' symbols, upgrade when rides' own water flags are read.
        bool splashes(std::string_view symbol)
        {
            return std::ranges::any_of(std::initializer_list<std::string_view> { "flume", "rapids", "splash", "dingy", "dinghy", "raft", "bumperboat", "jetski", "watercoaster", "supersoaker", "seaserpent", "bodyslide", "ringslide", "proslide", "sinkingship", "airboat" }, [&](std::string_view w) { return contains(symbol, w); });
        }

        /// The first item of a stall that is a drink, food, umbrella or souvenir, by its name or else its kind's symbol (custom
        /// stalls keep only a placeholder name); where neither tells, by the stall's own symbol, at its first item's price.
        /// Its shop's menu holds every such item, each with the extras of `kinds` that go on it.
        struct Sale
        {
            Shop shop;
            units::Money price { };
        };
        std::optional<Sale> sale_of(const save::model::Stall* stall, const rct3::park::CarriedKinds* kinds)
        {
            const auto kind_of = [](std::span<const rct3::park::CarriedKind> of, std::string_view symbol) {
                const auto it = std::ranges::find_if(of, [&](const rct3::park::CarriedKind& k) { return strings::equals_ignoring_case(k.symbol, symbol); });
                return it == of.end() ? nullptr : &*it;
            };
            std::optional<Sale> sale;
            std::vector<Ware> menu;
            for (const save::model::StallItem& item : stall->items)
            {
                const std::string_view name = product_named(item.name) ? std::string_view(item.name) : std::string_view(item.kind_symbol);
                const rct3::park::CarriedKind* kind = kind_of(kinds->items, item.kind_symbol);
                // What it feeds or quenches says what it is; a name only where its kind is unknown or does neither.
                const auto product = kind && kind->map ? std::optional(Product::Map) : kind && kind->sun_cream ? std::optional(Product::SunCream) : kind && kind->effects[0] > 0 ? std::optional(Product::Food) : kind && kind->effects[1] > 0 ? std::optional(Product::Drink) : product_named(name) ? product_named(name) : kind && keepsake(kind) ? std::optional(Product::Souvenir) : std::nullopt;
                if (!product)
                    continue;
                Ware& ware = menu.emplace_back(Ware { *product, serve_named(name), item.price, item.kind_symbol });
                if (*product == Product::SunCream)
                    ware.spf = std::max(kind->effects[2], 1.0f);
                ware.balloon = kind && kind->balloon;
                ware.colour = item.colours[0];
                // An extra goes on when the stall offers it and it is ticked on the item, or the guest picks.
                if (kind)
                {
                    ware.effects = std::array { kind->effects[0], kind->effects[1] };
                    ware.extras = static_cast<u8>(std::min<usize>(kind->extras.size(), 32));
                    for (usize i = 0; i < ware.extras; ++i)
                    {
                        const auto offered = std::ranges::find_if(stall->extras, [&](const save::model::StallExtra& e) { return strings::equals_ignoring_case(e.kind_symbol, kind->extras[i]); });
                        const i32 level = offered == stall->extras.end() ? save::model::StallExtra::kNone : offered->level;
                        if (level <= save::model::StallExtra::kNone || std::cmp_greater_equal(level, kTuning.eating.extra_amounts.size()) || (level != save::model::StallExtra::kGuestChoice && (item.extras >> i & 1) == 0))
                            continue;
                        ++ware.topped;
                        if (const rct3::park::CarriedKind* extra = kind_of(kinds->extras, kind->extras[i]))
                        {
                            const f32 amount = kTuning.eating.extra_amounts[static_cast<usize>(level)];
                            for (usize e = 0; e < ware.topping.size(); ++e)
                                ware.topping[e] += extra->effects[e] * amount;
                            ware.cost.value += std::llround(static_cast<f64>(extra->cost) * amount);
                        }
                    }
                    // What the extras cost the stall, guests will pay the more for; an item with no worth of its
                    // own keeps none.
                    for (usize w = 0; w < ware.worth.size(); ++w)
                        ware.worth[w].value = kind->worth[w] > 0 ? kind->worth[w] + ware.cost.value : 0;
                    ware.cost.value += kind->cost;
                }
                // A kiosk is visited for its umbrellas; its maps are sold to whoever comes (guests.cpp).
                if (!sale && *product != Product::Map)
                    sale = Sale { { *product, serve_named(name) }, item.price };
            }
            if (!sale && !menu.empty())
                sale = Sale { { menu.front().product, menu.front().serve }, menu.front().price };
            if (const auto product = product_named(stall->base.symbol); !sale && product && !stall->items.empty())
                sale = Sale { { *product, serve_named(stall->base.symbol) }, stall->items.front().price };
            if (sale)
                sale->shop.menu = std::move(menu);
            return sale;
        }
        /// The footpath node on the tile `o` stands on, or on one beside it.
        std::optional<NodeId> path_by(const PathNetwork* paths, const save::model::PlacedObject* o)
        {
            constexpr std::array<glm::vec2, 5> kAround { { { 0, 0 }, { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 } } };
            for (const glm::vec2 d : kAround)
            {
                const glm::vec3 middle { paths->origin.x + (static_cast<f32>(o->col) + 0.5f + d.x) * paths->tile_size, static_cast<f32>(o->base_height.value_or(0)) * paths->level_height, paths->origin.y + (static_cast<f32>(o->row) + 0.5f + d.y) * paths->tile_size };
                if (const auto at = paths->nearest(middle); at && !paths->nodes()[at->value].queue)
                    return at;
            }
            return std::nullopt;
        }

        /// Whether staff are kept off node `n`: off the park's land, or under one of its entrances.
        bool kept_from_staff(const SimWorld* world, const save::model::TerrainGrid* grid, NodeId n)
        {
            const PathTileSpot& t = world->paths.nodes()[n.value].tile;
            // Without terrain the whole park is its own.
            if (!grid->empty() && (!grid->contains(t.col, t.row) || (grid->at(t.col, t.row).ownership() != save::model::Ownership::Owned && grid->at(t.col, t.row).ownership() != save::model::Ownership::OwnedRights)))
                return true;
            const auto* under = world->registry.ctx().find<EntrancePaths>();
            return under != nullptr && std::ranges::contains(under->nodes, n);
        }

        /// The tiles of the queue line `front` belongs to, from `front` back along the line to its far end.
        // shortcut: follows the first way on at a fork, upgrade if lines that split are ever met.
        std::vector<NodeId> queue_line(const PathNetwork* paths, NodeId front)
        {
            const u64 id = paths->nodes()[front.value].line;
            std::vector<NodeId> line { front };
            for (NodeId at = front;;)
            {
                std::optional<NodeId> next;
                for (const std::optional<NodeId> n : paths->nodes()[at.value].next)
                    if (n && paths->nodes()[n->value].queue && paths->nodes()[n->value].line == id && !std::ranges::contains(line, *n))
                    {
                        next = n;
                        break;
                    }
                if (!next)
                    return line;
                line.push_back(*next);
                at = *next;
            }
        }

        /// Where `path` on `grid` sits in the network: its tile and level, and the height of its middle.
        std::pair<PathTileSpot, f32> node_spot(const PathNetwork* paths, const save::model::PathTile* p, const save::model::TerrainGrid* grid)
        {
            f32 height = 0;
            if (p->elevation && p->elevation->slope != save::model::kSlopeOnGround)
            {
                // The stored height is at one end of a sloped piece; its middle is half the rise up or down.
                const f32 rise = rct3::park::ground::path_rise(p->elevation->slope);
                height = static_cast<f32>(p->elevation->quantised_height) + (rct3::park::slope_falls(p->elevation->slope) ? -rise : rise) / 2;
            }
            else
            {
                const f32 x = paths->origin.x + (static_cast<f32>(p->col) + 0.5f) * paths->tile_size;
                const f32 z = paths->origin.y + (static_cast<f32>(p->row) + 0.5f) * paths->tile_size;
                height = grid->height_at(x, z).value_or(0.0f);
            }
            return { { p->col, p->row, static_cast<i32>(std::lround(height / paths->level_height)) }, height };
        }

        /// How a ride's station meets the paths.
        struct RideLinks
        {
            std::vector<NodeId> line; ///< Its queue line from the entrance back, or empty
            std::optional<NodeId> entrance;
            std::optional<NodeId> exit;
        };

        /// The path node on the tile next to `spot` the way `way` (a step of turned_x), nearest its height and no
        /// further off than a path that sets a paving's style; queue tiles only with `queues`, otherwise footpaths
        /// only. None when none: a ride door or a stall joins only the path on the side it opens to, not one
        /// beside it.
        std::optional<NodeId> path_at(const PathNetwork* paths, const save::model::PlacementSpot* spot, glm::vec2 way, bool queues)
        {
            const i32 col = spot->col + static_cast<i32>(way.x);
            const i32 row = spot->row + static_cast<i32>(way.y);
            std::optional<NodeId> found;
            i32 gap = 0;
            for (u32 n = 0; n < paths->nodes().size(); ++n)
            {
                const PathNode& node = paths->nodes()[n];
                const i32 g = std::abs(node.tile.level - spot->height);
                if (node.removed || node.queue != queues || node.tile.col != col || node.tile.row != row || static_cast<f32>(g) > rct3::park::ground::kPavingReach)
                    continue;
                if (!found || g < gap)
                {
                    found = NodeId { n };
                    gap = g;
                }
            }
            return found;
        }

        /// The path behind the ride door `door`, on the tile away from the ride.
        std::optional<NodeId> behind_door(const PathNetwork* paths, const save::model::PlacementSpot* door, bool queues)
        {
            return path_at(paths, door, rct3::park::object::turned_x(rct3::park::ModelTurn::from(door->direction).turned(2)), queues);
        }

        /// The path a facility such as a toilet opens onto: it opens onto every side, so the first side with a path.
        // shortcut: guests go in from the first side found with a path, upgrade if a facility ever needs several ways in.
        std::optional<NodeId> facility_door(const PathNetwork* paths, const save::model::PlacementSpot* spot)
        {
            std::optional<NodeId> entrance;
            for (i32 side = 0; side < 4 && !entrance; ++side)
                entrance = path_at(paths, spot, rct3::park::object::turned_x(rct3::park::ModelTurn { side }), false);
            return entrance;
        }

        /// The way from the path tile `entrance` to what stands beside it at `spot`, one long: its counter's side.
        glm::vec2 counter_side(const PathNetwork* paths, NodeId entrance, const save::model::PlacementSpot* spot)
        {
            const PathTileSpot& tile = paths->nodes()[entrance.value].tile;
            return { static_cast<f32>(spot->col - tile.col), static_cast<f32>(spot->row - tile.row) };
        }

        /// The path in front of a stall placed at `spot`, on the side it serves; its turns point that side at -row,
        /// -col, +row, +col.
        std::optional<NodeId> stall_front(const PathNetwork* paths, const save::model::PlacementSpot* spot)
        {
            return path_at(paths, spot, rct3::park::object::turned_x(rct3::park::ModelTurn::from(spot->direction).turned(3)), false);
        }

        /// Where guests come to a viewing gallery: a footpath on a tile beside one of its panels, the first found from
        /// its first panel on, and the way from there to that panel.
        struct GalleryDoor
        {
            NodeId path { };
            glm::vec2 window { 0.0f };
        };

        std::optional<GalleryDoor> gallery_door(const PathNetwork* paths, const save::model::Ride* gallery)
        {
            // shortcut: any path beside a panel, at any height; upgrade when galleries stand on raised ground beside
            // raised paths.
            constexpr std::array<glm::ivec2, 4> kSides { glm::ivec2 { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } };
            for (const save::model::Ride::GalleryPanel& panel : gallery->panels)
                for (const glm::ivec2 side : kSides)
                    for (u32 n = 0; n < paths->nodes().size(); ++n)
                    {
                        const PathNode& node = paths->nodes()[n];
                        if (!node.removed && !node.queue && node.tile.col == panel.spot.col + side.x && node.tile.row == panel.spot.row + side.y)
                            return GalleryDoor { .path = NodeId { n }, .window = glm::vec2(-side) };
                    }
            return std::nullopt;
        }

        /// Guests line up on the queue that reaches the entrance, or walk straight in from a path; none when
        /// neither reaches it.
        std::optional<RideLinks> ride_links(const PathNetwork* paths, const save::model::Station* station)
        {
            if (!station->entrance_spot)
                return std::nullopt;
            const save::model::PlacementSpot& at = *station->entrance_spot;
            RideLinks links;
            if (const std::optional<NodeId> front = behind_door(paths, &at, true); front && station->queue_line != 0 && paths->nodes()[front->value].line == station->queue_line)
                links.line = queue_line(paths, *front);
            links.entrance = links.line.empty() ? behind_door(paths, &at, false) : links.line.back();
            if (!links.entrance)
                return std::nullopt;
            if (station->exit_spot)
                links.exit = behind_door(paths, &*station->exit_spot, false);
            return links;
        }

        /// A walk-through's doors as one station: its first station's entrance, and the exit it is walked on to,
        /// at the first station that has one.
        save::model::Station walked_doors(const save::model::Ride* ride)
        {
            save::model::Station doors = ride->stations.front();
            if (const auto out = std::ranges::find_if(ride->stations, [](const save::model::Station& s) { return s.exit_spot.has_value(); }); out != ride->stations.end())
                doors.exit_spot = out->exit_spot;
            return doors;
        }

        /// Of `platforms`, the one with track nearest `station`'s entrance, or its exit when it has only that, its
        /// points taken by `points`; none for a station without doors.
        std::optional<usize> nearest_platform(const PathNetwork* paths, const save::model::Station* station, const auto& platforms, auto points)
        {
            const auto& door = station->entrance_spot ? station->entrance_spot : station->exit_spot;
            if (!door)
                return std::nullopt;
            const glm::vec2 at = paths->origin + (glm::vec2(door->col, door->row) + 0.5f) * paths->tile_size;
            std::optional<usize> best;
            f32 nearest = std::numeric_limits<f32>::max();
            for (usize k = 0; k < platforms.size(); ++k)
                for (const glm::vec3& p : std::invoke(points, platforms[k]))
                    if (const f32 d = glm::distance(at, glm::vec2(p.x, p.z)); d < nearest)
                    {
                        nearest = d;
                        best = k;
                    }
            return best;
        }

        /// The path node, not a queue, nearest `at` anywhere in the park.
        // shortcut: guests saved on a ride we do not bring over or in its queue step out to the nearest path, as
        // nothing moves them there; upgrade when those rides are simulated.
        std::optional<NodeId> walkway_near(const PathNetwork* paths, glm::vec3 at)
        {
            std::optional<NodeId> best;
            f32 gap = std::numeric_limits<f32>::max();
            for (u32 n = 0; n < paths->nodes().size(); ++n)
            {
                if (paths->nodes()[n].removed || paths->nodes()[n].queue)
                    continue;
                if (const f32 g = glm::distance(paths->centre(NodeId { n }), at); g < gap)
                {
                    gap = g;
                    best = NodeId { n };
                }
            }
            return best;
        }
    } // namespace

    std::optional<RideTiming> flat_ride_timing(std::span<const f32> animation_seconds, u32 seats, i32 loops)
    {
        if (animation_seconds.empty() || seats == 0)
            return std::nullopt;
        // Flat rides list their animations as standing, starting, running and stopping.
        if (animation_seconds.size() >= 4)
        {
            const RideTiming timing { .seats = seats, .start = animation_seconds[1], .run = animation_seconds[2], .stop = animation_seconds[3], .loops = static_cast<u32>(std::max(loops, 1)) };
            if (timing.start + static_cast<f32>(timing.loops) * timing.run + timing.stop > 0)
                return timing;
        }
        // Rides walked through or watched, a maze or a show, have no such cycle: they run once for their longest.
        // shortcut: a walk-through lasts as long as its animation, not as long as its riders take to walk it;
        // time it by its walkways once riders are timed walking.
        const f32 longest = std::ranges::max(animation_seconds);
        if (longest <= 0)
            return std::nullopt;
        return RideTiming { .seats = seats, .run = longest, .loops = 1 };
    }

    void stage_show(CycleRide* ride, const save::model::RideShow* show)
    {
        f32 seconds = 0;
        for (const u32 t : show->order)
            if (t < show->tricks.size())
                seconds += show->tricks[t].seconds;
        if (seconds <= 0)
            return; // Nothing to put on: the ride keeps its own timing
        ride->start.value = ride->stop.value = 0;
        ride->run.value = seconds;
        ride->loops = 1;
    }

    std::vector<std::optional<RideTiming>> flat_ride_timings(const save::model::RideModel* rides, std::span<const save::model::PlacedObject> objects, const std::function<const rct3::park::object::ObjectModel*(const save::model::PlacedObject&)>& model_of)
    {
        std::vector<std::optional<RideTiming>> out(rides->rides.size());
        for (usize i = 0; i < rides->rides.size(); ++i)
        {
            const save::model::Ride& ride = rides->rides[i];
            if (ride.kind != save::model::RideKind::Flat || ride.base.placement == 0)
                continue;
            // The ride stands as the objects hanging from its placement; the one with seats is the ride itself.
            for (const save::model::PlacedObject& o : objects)
            {
                if (o.owner_ref != ride.base.placement)
                    continue;
                if (const rct3::park::object::ObjectModel* model = model_of(o))
                    if ((out[i] = flat_ride_timing(model->animation_seconds, model->seats, ride.loop_count)))
                        break;
            }
        }
        return out;
    }

    namespace
    {
        /// What `pick` reads from each ride's item in its overlay, by the ride's place in `rides.rides`.
        template<typename Value = u32, typename Pick> std::vector<std::optional<Value>> from_ride_items(const save::model::RideModel* rides, const std::function<std::optional<std::filesystem::path>(std::string_view)>& find, Pick pick)
        {
            // Each overlay's rides by symbol (tag included), read once.
            std::unordered_map<std::string, std::map<std::string, Value, strings::LessIgnoringCase>> loaded;
            std::vector<std::optional<Value>> out(rides->rides.size());
            for (usize i = 0; i < rides->rides.size(); ++i)
            {
                const save::model::Ride& ride = rides->rides[i];
                auto [at, added] = loaded.try_emplace(ride.base.overlay_path);
                const auto file = added ? find(std::format("{}.common.ovl", ride.base.overlay_path)) : std::nullopt;
                if (auto overlay = file ? ovl::Overlay::load(&*file) : std::unexpected(ovl::Error::MissingFile))
                {
                    for (const auto part : { core::maybe(&overlay->common()), overlay->unique() })
                    {
                        if (!part)
                            continue;
                        for (const auto& item : ovl::read_tracked_rides(&*overlay, &*part))
                            if (const std::optional<Value> v = item.ride ? pick(*item.ride) : std::nullopt)
                                at->second[std::format("{}:trr", item.name)] = *v;
                        for (const auto& item : ovl::read_animated_rides(&*overlay, &*part))
                            if (const std::optional<Value> v = item.ride ? pick(*item.ride) : std::nullopt)
                                at->second[std::format("{}:anr", item.name)] = *v;
                    }
                }
                if (const auto found = at->second.find(ride.base.symbol); found != at->second.end())
                    out[i] = found->second;
            }
            return out;
        }

        /// Whether a person a save left at `at` in a pool complex is in its water: over its open water, nearer the
        /// water's surface than the paving's height. One standing on the coping or the paving over a water square is
        /// out of it, or the sim would play them climbing out of the water from there.
        bool saved_in_water(const SwimPool* pool, glm::vec3 at, f32 tile)
        {
            for (usize i = 0; i < pool->water.size(); ++i)
                if (const glm::vec3& w = pool->water[i]; std::abs(at.x - w.x) <= tile / 2 && std::abs(at.z - w.z) <= tile / 2 && open_water(pool, i, at, tile) && at.y < w.y + kTuning.pools.deck.value / 2)
                    return true;
            return false;
        }
    } // namespace

    std::vector<std::optional<u32>> ride_guests(const save::model::RideModel* rides, const std::function<std::optional<std::filesystem::path>(std::string_view)>& find)
    {
        return from_ride_items(rides, find, [](const auto& ride) { return ride.guests; });
    }

    std::vector<std::optional<u32>> ride_kinds(const save::model::RideModel* rides, const std::function<std::optional<std::filesystem::path>(std::string_view)>& find)
    {
        return from_ride_items(rides, find, [](const auto& ride) { return std::optional(ride.info.type_id); });
    }

    std::vector<std::optional<u32>> ride_seatings(const save::model::RideModel* rides, const std::function<std::optional<std::filesystem::path>(std::string_view)>& find)
    {
        return from_ride_items(rides, find, [](const auto& ride) -> std::optional<u32> {
            if constexpr (requires { ride.seating; })
                return ride.seating;
            return std::nullopt;
        });
    }

    std::vector<std::optional<u32>> ride_flags(const save::model::RideModel* rides, const std::function<std::optional<std::filesystem::path>(std::string_view)>& find)
    {
        return from_ride_items(rides, find, [](const auto& ride) { return std::optional(ride.info.flags); });
    }

    std::vector<std::optional<FlatRideRatings>> ride_worths(const save::model::RideModel* rides, const std::function<std::optional<std::filesystem::path>(std::string_view)>& find)
    {
        return from_ride_items<FlatRideRatings>(rides, find, [](const auto& ride) -> std::optional<FlatRideRatings> {
            if constexpr (requires { ride.ratings; })
                if (ride.ratings)
                {
                    const auto as_ratings = [](const std::array<f32, 3>& a) { return Ratings { a[0], a[1], a[2] }; };
                    return FlatRideRatings { .fixed = as_ratings(ride.ratings->fixed), .per_circuit = as_ratings(ride.ratings->per_circuit), .per_second = as_ratings(ride.ratings->per_second), .scenery = as_ratings(ride.ratings->scenery) };
                }
            return std::nullopt;
        });
    }

    void value_flat_rides(SimWorld* world, std::span<const entt::entity> added, const save::model::RideModel* rides, std::span<const std::optional<FlatRideRatings>> worths)
    {
        for (usize i = 0; i < worths.size() && i < rides->rides.size(); ++i)
        {
            const save::model::Ride& ride = rides->rides[i];
            if (!worths[i] || ride.kind != save::model::RideKind::Flat)
                continue;
            world->flat_worths.insert_or_assign(ride.base.symbol, *worths[i]);
            auto* cycle = i < added.size() && added[i] != entt::null ? world->registry.try_get<CycleRide>(added[i]) : nullptr;
            if (cycle != nullptr && ride.assessment.valid)
                cycle->scenery = scenery_share(&*worths[i], static_cast<u32>(std::max(ride.loop_count, 1)), { cycle_seconds(cycle) }, ride.assessment.excitement);
        }
    }

    void bar_children(SimWorld* world, std::span<const entt::entity> added, std::span<const std::optional<u32>> flags)
    {
        constexpr u32 kNotForChildren = 0x1; ///< Of an attraction item's flags
        for (usize i = 0; i < flags.size() && i < added.size(); ++i)
            if (auto* cycle = flags[i] && added[i] != entt::null ? world->registry.try_get<CycleRide>(added[i]) : nullptr)
                cycle->no_children = (*flags[i] & kNotForChildren) != 0;
    }

    usize import_cover(SimWorld* world, const std::function<std::vector<rct3::park::Overhead>(std::span<const glm::vec3>)>& overhead)
    {
        PathNetwork& paths = world->paths;
        std::vector<glm::vec3> middles;
        for (u32 n = 0; n < paths.nodes().size(); ++n)
            middles.push_back(paths.centre(NodeId { n }));
        const std::vector<rct3::park::Overhead> over = overhead(middles);
        usize roofed = 0;
        for (u32 n = 0; n < paths.nodes().size() && n < over.size(); ++n)
        {
            paths.cover(NodeId { n }, over[n].roof ? Cover::Roof : over[n].shade ? Cover::Shade : Cover::Open);
            roofed += over[n].roof ? 1 : 0;
        }
        return roofed;
    }

    void import_paths(SimWorld* world, std::span<const save::model::PathTile> tiles, const save::model::TerrainGrid* grid)
    {
        PathNetwork& paths = world->paths;
        paths.tile_size = grid->tile_size_x > 0 ? grid->tile_size_x : paths.tile_size;
        paths.origin = { grid->origin_x, grid->origin_z };
        paths.level_height = 1;
        // A steep slope climbs two units across a tile, and so may the ground under paths laid on it.
        // shortcut: joins tiles by the levels at their middles, upgrade to matching the heights of shared edges
        // if stacked paths two units apart ever join wrongly.
        paths.max_step = 2;
        for (const save::model::PathTile& p : tiles)
            (void)add_path(world, &p, grid);
    }

    std::optional<NodeId> add_path(SimWorld* world, const save::model::PathTile* path, const save::model::TerrainGrid* grid)
    {
        if (path->kind == save::model::PathKind::Unknown)
            return std::nullopt;
        const auto [spot, height] = node_spot(&world->paths, path, grid);
        const u64 line = path->queue ? path->queue->queue_line_ref : 0;
        const NodeId id = world->paths.add(spot, path->kind == save::model::PathKind::Queue, height, line);
        world->paths.set_line(id, line);
        // Its surface: the ground's own corners under a path on the ground, a ramp from the height of the edge behind
        // it to that of the edge it faces, else flat.
        std::array<f32, 4> corners { height, height, height, height };
        if ((rct3::park::ground::is_ground_queue(path) || (!path->elevation && path->kind == save::model::PathKind::Ground)) && grid->contains(path->col, path->row))
            corners = grid->at(path->col, path->row).corners;
        else if (path->elevation && rct3::park::ground::path_rise(path->elevation->slope) > 0)
        {
            // A ramp without a stored heading meets no edge ahead, so it keeps its flat corners.
            if (const auto ahead = rct3::park::path::stored_heading(path->direction))
            {
                const rct3::park::Side behind = ahead->opposite();
                if (const auto up = rct3::park::path::edge_height(path, grid, *ahead), down = rct3::park::path::edge_height(path, grid, behind); up && down)
                    for (const rct3::park::Side side : { *ahead, behind })
                        for (const usize k : rct3::park::path::edge_corners(side))
                            corners[k] = side == *ahead ? *up : *down;
            }
        }
        // A queue joins only across the two ends its line passes through.
        u8 open = 0b1111;
        if (path->queue)
        {
            open = 0;
            for (const rct3::park::Side side : rct3::park::kSides)
                if (rct3::park::path::edge_height(path, grid, side))
                    open |= static_cast<u8>(1U << simulation::network_side(side));
        }
        world->paths.set_corners(id, corners, open);
        world->paths.keep_staff_off(id, kept_from_staff(world, grid, id));
        return id;
    }

    void remove_path(SimWorld* world, const save::model::PathTile* path, const save::model::TerrainGrid* grid)
    {
        PathNetwork& paths = world->paths;
        const auto gone = paths.find(node_spot(&paths, path, grid).first);
        if (!gone)
            return;
        paths.remove(*gone);
        auto& r = world->registry;
        std::vector<entt::entity> stranded; // Guests left on no path
        for (const auto [e, stride, pose] : r.view<Stride, const Pose>().each())
        {
            const bool crossing = std::ranges::contains(stride.route, *gone);
            if (stride.from != *gone && stride.to != *gone && !crossing)
                continue;
            // Onto another path on the same tile, if there is one; otherwise left standing where it was (staff
            // find their own way back, simulation/staff/work.cpp).
            if (stride.from == *gone)
                stride.from = paths.nearest(pose.position).value_or(*gone);
            auto* errand = r.try_get<Errand>(e);
            if (stride.from == *gone && r.all_of<Visitor>(e) && !r.any_of<Staff, RideWalk, Swimmer>(e) && errand != nullptr && errand->kind != ErrandKind::Riding)
                stranded.push_back(e);
            stride.to = stride.from;
            stride.progress.value = 1;
            stride.route.clear();
            if (errand != nullptr && errand->kind == ErrandKind::Heading)
                *errand = { };
        }
        // Those left on no path look round a while, then walk over the ground to the nearest path.
        for (const entt::entity e : stranded)
        {
            throw_person(world, e, r.get<Pose>(e).position, { }, path_to_rejoin(&paths, r.get<Pose>(e).position));
            if (auto* drop = r.try_get<Dropped>(e))
            {
                drop->thrown = false;
                drop->tumble.reset();
                r.emplace_or_replace<Gesture>(e, GestureKind::LookRound, kTuning.walking.lost_wait);
            }
        }
        for (const auto [p, party] : r.view<Party>().each())
            if (party.gather == *gone)
                party.gather.reset();
        std::vector<entt::entity> swept;
        for (const auto [e, litter] : r.view<const Litter>().each())
            if (litter.node == *gone)
                swept.push_back(e);
        r.destroy(swept.begin(), swept.end());
    }

    void change_paths(SimWorld* world, std::span<const save::model::PathTile> laid, std::span<const save::model::PathTile> gone, const save::model::TerrainGrid* grid, const save::model::RideModel* rides, const rct3::park::pools::PoolMap* pools, std::span<const rct3::park::pools::PoolExtra> pool_extras, std::span<const save::model::WaterBody> water, const rct3::park::path::SolidTiles* boat_obstacles)
    {
        for (const save::model::PathTile& p : gone)
            remove_path(world, &p, grid);
        for (const save::model::PathTile& p : laid)
            (void)add_path(world, &p, grid);
        (void)relink_attractions(world, rides);
        import_pools(world, pools, pool_extras);
        // Boats keep out from under the paths laid low over their water.
        boat_water(world, grid, water, &*boat_obstacles);
    }

    void follow_ground(SimWorld* world, std::span<const save::model::PathTile> paths, const save::model::TerrainGrid* was, const save::model::TerrainGrid* grid, save::model::Tile first, save::model::Tile last)
    {
        const auto inside = [&](i32 col, i32 row) { return col >= first.col && col <= last.col && row >= first.row && row <= last.row; };
        for (const save::model::PathTile& p : paths)
        {
            if (!inside(p.col, p.row) || !(rct3::park::ground::is_ground_queue(&p) || (!p.elevation && p.kind == save::model::PathKind::Ground)))
                continue;
            const auto node = world->paths.find(node_spot(&world->paths, &p, was).first);
            if (!node)
                continue;
            const auto [spot, height] = node_spot(&world->paths, &p, grid);
            world->paths.set_height(*node, spot.level, height);
            (void)add_path(world, &p, grid); // Lays its corners on the new ground and joins it again
        }
        // People walking or standing on those paths keep to them; guests free to, reel while the ground moves. Staff
        // have no motion for it, so they only keep to the paths.
        auto& r = world->registry;
        const auto& nodes = world->paths.nodes();
        constexpr f32 kFelt = 0.01f; ///< Chosen by eye: the least rise or fall under their feet they react to
        // Ground tipped past steep under their feet sends them sliding down it.
        const auto steepness = [](const save::model::TerrainGrid& g, glm::vec3 p) { return glm::length(slope([&g](glm::vec2 q) { return g.height_at(q.x, q.y).value_or(0.0f); }, { p.x, p.z })); };
        std::vector<entt::entity> sliding;
        for (const auto [e, stride, pose] : r.view<const Stride, Pose>(entt::exclude<Held, Dropped, Swimmer, RideWalk, Thrill>).each())
        {
            if (stride.from.value >= nodes.size() || stride.to.value >= nodes.size())
                continue;
            const PathTileSpot& at = nodes[stride.from.value].tile;
            if (!inside(at.col, at.row) && !inside(nodes[stride.to.value].tile.col, nodes[stride.to.value].tile.row))
                continue;
            if (const f32 now = steepness(*grid, pose.position); now > kTuning.slides.steep && now > steepness(*was, pose.position))
                sliding.push_back(e);
            const f32 rise = world->paths.surface(stride.from, stride.to, { pose.position.x, pose.position.z }) - pose.position.y;
            if (std::abs(rise) < kFelt)
                continue;
            pose.position.y += rise;
            pose.was.y += rise;
            // Already reeling, they play it through rather than start again each step of the stroke.
            if (r.all_of<Visitor>(e) && !r.any_of<Linger, Gesture>(e))
                r.emplace<Gesture>(e, GestureKind::Dizzy, kTuning.gestures.shown.value);
        }
        for (const entt::entity e : sliding)
            (void)slide(world, e); // Those it cannot move (seated, riding) stay where they are
        // Keepers about their enclosures stand on the ground itself.
        for (const auto [e, duty, pose] : r.view<const KeeperDuty, Pose>().each())
        {
            const i32 col = static_cast<i32>(std::floor((pose.position.x - grid->origin_x) / grid->tile_size_x));
            const i32 row = static_cast<i32>(std::floor((pose.position.z - grid->origin_z) / grid->tile_size_z));
            if (!inside(col, row))
                continue;
            if (const auto ground = grid->height_at(pose.position.x, pose.position.z))
            {
                pose.was.y += *ground - pose.position.y;
                pose.position.y = *ground;
            }
        }
    }

    usize relink_attractions(SimWorld* world, const save::model::RideModel* rides)
    {
        auto& r = world->registry;
        usize changed = 0;
        for (const auto [e, attraction] : r.view<Attraction>().each())
        {
            if (attraction.saved == 0)
                continue;
            if (auto* cycle = r.try_get<CycleRide>(e))
            {
                const auto ride = std::ranges::find(rides->rides, attraction.saved, [](const save::model::Ride& x) { return x.base.id; });
                if (ride == rides->rides.end() || ride->stations.empty())
                    continue;
                // A station given doors since takes the stop nearest them.
                for (usize k = 1; k < ride->stations.size(); ++k)
                    if (std::ranges::none_of(cycle->stops, [&](const Stop& stop) { return stop.saved == k; }))
                        if (const auto near = nearest_platform(&world->paths, &ride->stations[k], cycle->stops, &Stop::platform); near && !cycle->stops[*near].saved)
                            cycle->stops[*near].saved.emplace(k);
                // The way in changes only while no one queues on it; the way out at once, so riders already
                // aboard leave by a path laid to the exit while the ride is busy.
                const auto relink = [&](const save::model::Station& station, std::optional<NodeId>& entrance, std::vector<NodeId>& line, std::optional<NodeId>& exit, bool queued) {
                    const auto links = ride_links(&world->paths, &station);
                    if (!links)
                        return;
                    if (!queued && (links->entrance != entrance || links->line != line))
                    {
                        entrance = links->entrance;
                        line = links->line;
                        ++changed;
                    }
                    if (links->exit != exit)
                    {
                        exit = links->exit;
                        ++changed;
                    }
                };
                for (Stop& stop : cycle->stops)
                    if (stop.saved && *stop.saved < ride->stations.size())
                    {
                        relink(ride->stations[*stop.saved], stop.entrance, stop.line, stop.exit, !stop.queue.empty());
                        stop.entrance_placed = ride->stations[*stop.saved].entrance_spot.has_value();
                        stop.exit_placed = ride->stations[*stop.saved].exit_spot.has_value();
                    }
                cycle->entrance_placed = ride->stations.front().entrance_spot.has_value();
                cycle->exit_placed = ride->stations.front().exit_spot.has_value();
                relink(r.all_of<WalkThrough>(e) ? walked_doors(&*ride) : ride->stations.front(), attraction.entrance, cycle->line, cycle->exit, !cycle->queue.empty());
                continue;
            }
            // A stall, or a facility standing on its own.
            const auto stall = std::ranges::find(rides->stalls, attraction.saved, [](const save::model::Stall& x) { return x.base.id; });
            const auto facility = std::ranges::find(rides->rides, attraction.saved, [](const save::model::Ride& x) { return x.base.id; });
            std::optional<NodeId> entrance;
            if (stall != rides->stalls.end() && stall->base.spot)
                entrance = stall_front(&world->paths, &*stall->base.spot);
            else if (facility != rides->rides.end() && facility->kind == save::model::RideKind::Special && facility->base.spot)
            {
                entrance = facility_door(&world->paths, &*facility->base.spot);
                if (auto* shop = r.try_get<Shop>(e); shop != nullptr && entrance)
                    shop->counter = counter_side(&world->paths, *entrance, &*facility->base.spot);
            }
            else if (auto* gallery = r.try_get<Gallery>(e); gallery != nullptr && facility != rides->rides.end())
                if (const auto door = gallery_door(&world->paths, &*facility))
                {
                    entrance = door->path;
                    gallery->window = door->window;
                }
            if (!entrance || entrance == attraction.entrance)
                continue;
            attraction.entrance = entrance;
            ++changed;
        }
        return changed;
    }

    void import_pools(SimWorld* world, const rct3::park::pools::PoolMap* pools, std::span<const rct3::park::pools::PoolExtra> scenery)
    {
        entt::registry& r = world->registry;
        const PathNetwork& paths = world->paths;
        const auto middle = [&](i32 col, i32 row, f32 height) { return glm::vec3 { paths.origin.x + (static_cast<f32>(col) + 0.5f) * paths.tile_size, height * paths.level_height, paths.origin.y + (static_cast<f32>(row) + 0.5f) * paths.tile_size }; };
        // 1. Each square's complex, found by spreading from square to square side by side, at any level.
        std::map<const rct3::park::pools::PoolSquare*, usize> complex_of;
        std::vector<SwimPool> complexes;
        std::vector<std::vector<rct3::park::pools::PoolSquare>> members; // By complex
        {
            std::multimap<std::pair<i32, i32>, const rct3::park::pools::PoolSquare*> squares;
            for (const rct3::park::pools::PoolSquare& s : pools->squares)
                squares.emplace(std::pair { s.col, s.row }, &s);
            for (const rct3::park::pools::PoolSquare& first : pools->squares)
            {
                if (!complex_of.try_emplace(&first, complexes.size()).second)
                    continue;
                SwimPool& complex = complexes.emplace_back();
                auto& member = members.emplace_back();
                for (std::vector<const rct3::park::pools::PoolSquare*> todo { &first }; !todo.empty();)
                {
                    const rct3::park::pools::PoolSquare& s = *todo.back();
                    todo.pop_back();
                    member.push_back(s);
                    if (s.kind == rct3::park::pools::PoolKind::Water)
                    {
                        complex.water.push_back(middle(s.col, s.row, static_cast<f32>(s.surface) + rct3::park::kPoolBrim));
                        auto& open = complex.open.emplace_back();
                        for (usize i = 0; i < open.size(); ++i)
                        {
                            const auto mark = [](usize step) { return (static_cast<f32>(step) + 0.5f) / static_cast<f32>(kOpenSteps) - 0.5f; };
                            open[i] = rct3::park::pools::pool_water_at(pools, &s, mark(i % kOpenSteps), mark(i / kOpenSteps));
                        }
                    }
                    else if (s.kind == rct3::park::pools::PoolKind::Jacuzzi)
                        complex.spa.push_back(middle(s.col, s.row, static_cast<f32>(s.surface) + kTuning.pools.spa_seat));
                    else if (s.kind == rct3::park::pools::PoolKind::Tile || s.kind == rct3::park::pools::PoolKind::Path) // Not a diving board's, a slope or stairs
                        complex.paved.push_back(middle(s.col, s.row, static_cast<f32>(s.surface)) + glm::vec3 { 0, kTuning.pools.deck.value, 0 });
                    else if (s.kind == rct3::park::pools::PoolKind::PathStairs) // At their top, where a station beside them joins them
                        complex.steps.push_back(middle(s.col, s.row, static_cast<f32>(s.surface + rct3::park::pools::kPathStairsRise)) + glm::vec3 { 0, kTuning.pools.deck.value, 0 });
                    for (const rct3::park::Side side : rct3::park::kSides)
                        for (auto [it, end] = squares.equal_range({ s.col + side.step()[0], s.row + side.step()[1] }); it != end; ++it)
                            if (complex_of.try_emplace(it->second, complexes.size() - 1).second)
                                todo.push_back(it->second);
                }
            }
        }
        // 2. Swimmers lie on loungers, stand under showers and stand by the other extras a while.
        for (const auto& extras : { std::span(pools->extras), scenery })
            for (const rct3::park::pools::PoolExtra& extra : extras)
                if (const auto square = pools->at(extra.col, extra.row); square && square->kind == rct3::park::pools::PoolKind::Tile && extra.fit.step > 0)
                    continue; // A ramp, a way between two squares, not a spot of its own
                else if (square && square->kind == rct3::park::pools::PoolKind::Tile)
                {
                    // Facing along the extra's length, as those on a saved park's loungers lie.
                    const auto [dc, dr] = extra.side.right().step();
                    const PoolUse use = extra.fit.lounger ? PoolUse::Lounge : extra.fit.shower ? PoolUse::Shower : PoolUse::Stand;
                    complexes[complex_of.at(&*square)].extras.push_back({ .at = middle(extra.col, extra.row, static_cast<f32>(square->surface)) + glm::vec3 { 0, kTuning.pools.deck.value, 0 }, .heading = { math::atan2(static_cast<f32>(dc), static_cast<f32>(dr)) }, .use = use, .places = use == PoolUse::Lounge ? kTuning.pools.lounger_places : use == PoolUse::Shower ? kTuning.pools.shower_places : u8 { 1 } });
                }
                // Small diving boards stand in the water against its wall: swimmers step on from the paving just
                // behind it. Ladders stand at the open water's edge, a quarter tile in from the square's side, the
                // climb's motion taking those climbing out on to the coping.
                else if (square && square->kind == rct3::park::pools::PoolKind::Water && (extra.fit.board || extra.fit.ladder))
                {
                    const auto [dc, dr] = extra.side.step();
                    const glm::vec3 back { static_cast<f32>(dc), 0, static_cast<f32>(dr) };
                    const f32 deck = static_cast<f32>(square->surface) + kTuning.pools.deck.value / paths.level_height;
                    const glm::vec3 foot = middle(extra.col, extra.row, deck) + back * (paths.tile_size / 2 + kTuning.dives.behind.value);
                    SwimPool& complex = complexes[complex_of.at(&*square)];
                    if (extra.fit.ladder)
                    {
                        const glm::vec3 water = middle(extra.col, extra.row, static_cast<f32>(square->surface) + rct3::park::kPoolBrim) + back * (paths.tile_size / 4);
                        complex.ladders.push_back({ .water = water, .deck = glm::vec3 { water.x, deck * paths.level_height, water.z } + back * kTuning.pools.ladder_reach, .heading = { math::atan2(back.x, back.z) } });
                    }
                    else
                        complex.boards.push_back({ .foot = foot, .heading = { math::atan2(-back.x, -back.z) }, .levels = { foot.y + kTuning.dives.small_board }, .reach = { kTuning.dives.behind.value + kTuning.dives.small_reach } });
                }
        // 3. A high diving board's ladder rises at the back of its tower, which stands at the front of its square; its
        // boards, one a level, reach out over the water it faces.
        for (const rct3::park::pools::PoolSquare& s : pools->squares)
            if (s.kind == rct3::park::pools::PoolKind::HighDive)
            {
                const auto [dc, dr] = s.side.step();
                const glm::vec3 ahead { static_cast<f32>(dc), 0, static_cast<f32>(dr) };
                PoolBoard board { .foot = middle(s.col, s.row, static_cast<f32>(s.surface) + kTuning.pools.deck.value / paths.level_height) + ahead * kTuning.dives.ladder_foot + glm::vec3 { -ahead.z, 0, ahead.x } * kTuning.dives.ladder_side, .heading = { math::atan2(ahead.x, ahead.z) }, .reach = { kTuning.dives.high_reach }, .high = true };
                for (i32 level = 0; level < std::max(s.board / rct3::park::pools::kBoardLevel, 1); ++level)
                    board.levels.push_back(static_cast<f32>(s.surface + 2 + rct3::park::pools::kBoardLevel * level) * paths.level_height + kTuning.dives.board_top.value);
                complexes[complex_of.at(&s)].boards.push_back(std::move(board));
            }
        // 4. The squares as swimmers go from one to the next. Two meet across a side where both are at the same height
        // there: paving, the coping round water and the water itself at the square's surface, a slope or steps at
        // its foot on the side it is entered by going up and at its top on the other. Railings stand where none
        // meets, so nobody goes off the paving, nor up or down but by a ramp or staircase.
        // shortcut: a square at a time, through the middles of the sides between; upgrade to spots within a square
        // should walkers need to go round things standing on it.
        const glm::vec3 deck { 0, kTuning.pools.deck.value, 0 };
        struct Meet
        {
            usize complex = 0;
            usize walk = 0;
            std::array<std::optional<i32>, 4> sides { }; ///< The height it meets each side of its square at
        };
        std::multimap<std::pair<i32, i32>, Meet> meets; // By tile
        for (usize c = 0; c < complexes.size(); ++c)
            for (const rct3::park::pools::PoolSquare& s : members[c])
            {
                auto& walks = complexes[c].walks;
                const auto add = [&](glm::vec3 at, bool water, bool end, std::array<std::optional<i32>, 4> sides) {
                    meets.emplace(std::pair { s.col, s.row }, Meet { .complex = c, .walk = walks.size(), .sides = sides });
                    walks.push_back({ .at = at, .water = water, .end = end });
                };
                const auto level = [](i32 h) { return std::array<std::optional<i32>, 4> { h, h, h, h }; };
                if (s.kind == rct3::park::pools::PoolKind::Water)
                    add(middle(s.col, s.row, static_cast<f32>(s.surface) + rct3::park::kPoolBrim), true, false, level(s.surface));
                else if (rct3::park::pools::is_pool_path(s.kind) && s.kind != rct3::park::pools::PoolKind::Path)
                {
                    const i32 rise = s.kind == rct3::park::pools::PoolKind::PathSlope ? rct3::park::pools::kPathSlopeRise : rct3::park::pools::kPathStairsRise;
                    std::array<std::optional<i32>, 4> sides { };
                    sides[static_cast<usize>(s.side.value)] = s.surface;
                    sides[static_cast<usize>(s.side.opposite().value)] = s.surface + rise;
                    add(middle(s.col, s.row, static_cast<f32>(s.surface) + static_cast<f32>(rise) / 2) + deck, false, false, sides);
                }
                else
                    add(middle(s.col, s.row, static_cast<f32>(s.surface)) + deck, false, s.kind == rct3::park::pools::PoolKind::Jacuzzi || s.kind == rct3::park::pools::PoolKind::HighDive, level(s.surface));
                // A spiral staircase is climbed from its middle at its foot to its middle at its top.
                // shortcut: straight up its middle, not round its turns; upgrade with the steps' own path.
                if (s.kind == rct3::park::pools::PoolKind::Stairs)
                {
                    const i32 top = s.surface + std::max(s.board, rct3::park::pools::kLowestStairs);
                    const glm::vec3 foot = walks.back().at;
                    add(middle(s.col, s.row, static_cast<f32>(top)) + deck, false, false, level(top));
                    walks[walks.size() - 2].joins.push_back({ .to = walks.size() - 1, .via = { foot, walks.back().at } });
                    walks.back().joins.push_back({ .to = walks.size() - 2, .via = { walks.back().at, foot } });
                }
            }
        // 5. Joined across the sides where they meet.
        for (const auto& [tile, a] : meets)
            for (const rct3::park::Side side : rct3::park::kSides)
                for (auto [it, end] = meets.equal_range({ tile.first + side.step()[0], tile.second + side.step()[1] }); it != end; ++it)
                    if (const auto& b = it->second; a.sides[static_cast<usize>(side.value)] && a.sides[static_cast<usize>(side.value)] == b.sides[static_cast<usize>(side.opposite().value)])
                    {
                        auto& walks = complexes[a.complex].walks;
                        const bool swim = walks[a.walk].water && walks[b.walk].water;
                        const f32 height = static_cast<f32>(*a.sides[static_cast<usize>(side.value)]);
                        const glm::vec3 meet = middle(tile.first, tile.second, swim ? height + rct3::park::kPoolBrim : height) + glm::vec3 { static_cast<f32>(side.step()[0]), 0, static_cast<f32>(side.step()[1]) } * (paths.tile_size / 2) + (swim ? glm::vec3 { 0.0f } : deck);
                        walks[a.walk].joins.push_back({ .to = b.walk, .via = { meet } });
                    }
        // 6. A ramp climbs from its foot on its square to its side, where the square it meets is as much higher.
        for (const auto& extras : { std::span(pools->extras), scenery })
            for (const rct3::park::pools::PoolExtra& extra : extras)
                if (const auto square = pools->at(extra.col, extra.row); square && square->kind == rct3::park::pools::PoolKind::Tile && extra.fit.step > 0)
                {
                    const auto [dc, dr] = extra.side.step();
                    const i32 top = square->surface + extra.fit.step;
                    const auto walk_at = [&](i32 col, i32 row, i32 height) -> std::optional<usize> {
                        for (auto [it, end] = meets.equal_range({ col, row }); it != end; ++it)
                            if (it->second.sides[0] == height)
                                return it->second.walk;
                        return std::nullopt;
                    };
                    const auto low = walk_at(extra.col, extra.row, square->surface);
                    const auto high = walk_at(extra.col + dc, extra.row + dr, top);
                    if (!low || !high)
                        continue;
                    const glm::vec3 ahead { static_cast<f32>(dc), 0, static_cast<f32>(dr) };
                    const f32 back = extra.fit.step > 1 ? kTuning.pools.long_ramp.value : kTuning.pools.short_ramp.value;
                    const glm::vec3 side = ahead * (paths.tile_size / 2);
                    const glm::vec3 foot = middle(extra.col, extra.row, static_cast<f32>(square->surface)) + side - ahead * (back * paths.tile_size) + deck;
                    const glm::vec3 brow = middle(extra.col, extra.row, static_cast<f32>(top)) + side + deck;
                    auto& walks = complexes[complex_of.at(&*square)].walks;
                    walks[*low].joins.push_back({ .to = *high, .via = { foot, brow } });
                    walks[*high].joins.push_back({ .to = *low, .via = { brow, foot } });
                }
        // 7. What each complex holds.
        {
            std::vector<rct3::park::pools::PoolExtra> all_extras(pools->extras.begin(), pools->extras.end());
            all_extras.append_range(scenery);
            for (usize c = 0; c < complexes.size(); ++c)
                complexes[c].tally = rct3::park::pools::pool_tally(members[c], all_extras);
        }
        // 8. The rooms there were, by tile, and the complexes they opened on.
        std::map<std::pair<i32, i32>, entt::entity> rooms;
        for (const auto [e, door] : r.view<const PoolDoor>().each())
            rooms.emplace(std::pair { door.col, door.row }, e);
        std::vector<entt::entity> pool_entities(complexes.size(), entt::null);
        std::vector<f32> saved_dirt(complexes.size(), 0.0f);
        std::vector<entt::entity> kept;
        for (const rct3::park::pools::PoolRoom& room : pools->rooms)
        {
            const auto [dc, dr] = room.side.step();
            const auto square = pools->at(room.col + dc, room.row + dr);
            if (!square)
                continue;
            const usize complex = complex_of.at(&*square);
            const auto was = rooms.find({ room.col, room.row });
            const entt::entity e = was != rooms.end() ? was->second : r.create();
            kept.push_back(e);
            entt::entity& pool = pool_entities[complex];
            saved_dirt[complex] = std::max(saved_dirt[complex], room.dirt);
            if (pool == entt::null && was != rooms.end() && r.valid(r.get<PoolDoor>(e).pool) && !std::ranges::contains(pool_entities, r.get<PoolDoor>(e).pool))
                pool = r.get<PoolDoor>(e).pool;
            if (pool == entt::null)
                pool = r.create();
            const auto surface = static_cast<f32>(square->surface);
            // The door opens on the path tile on the room's side away from the pool.
            const glm::vec3 outside = middle(room.col - dc, room.row - dr, surface);
            const auto node = paths.nearest(outside);
            const bool on_path = node && !paths.nodes()[node->value].removed && !paths.nodes()[node->value].queue && std::abs(paths.nodes()[node->value].height - outside.y) <= paths.level_height;
            auto& attraction = r.get_or_emplace<Attraction>(e);
            attraction.kind = AttractionKind::Pool;
            attraction.entrance = on_path ? node : std::nullopt;
            attraction.price = { room.ticket };
            attraction.open = room.open;
            r.get_or_emplace<PoolTank>(e).fluid = static_cast<PoolFluid>(std::min<u8>(room.fluid, 2));
            // A room new to the simulation carries on as it was saved; one it has already runs on.
            if (was == rooms.end())
            {
                const save::model::ChangingRoomState& saved = room.saved;
                attraction.saved = saved.id;
                attraction.customers = static_cast<u32>(std::clamp<i64>(saved.guests, 0, std::numeric_limits<u32>::max()));
                attraction.income = saved.takings;
                r.get<PoolTank>(e).left = saved.fluid_left;
                const i32 every = saved.inspect_every;
                r.emplace_or_replace<Upkeep>(
                    e,
                    Upkeep {
                        .broken = saved.broken,
                        .since_inspection = saved.since_inspection,
                        .inspect_every = every >= 0 && std::cmp_less(every, kInspectionSeconds.size()) ? kInspectionSeconds[static_cast<usize>(every)] : kInspectionSeconds[kRoomInspection],
                    });
            }
            // Broken down, it stays shut until mended, whatever its flag says.
            if (const auto* upkeep = r.try_get<Upkeep>(e); upkeep != nullptr && upkeep->broken)
                attraction.open = false;
            r.emplace_or_replace<PoolDoor>(e, PoolDoor { .pool = pool, .col = room.col, .row = room.row, .room = middle(room.col, room.row, surface), .poolside = middle(square->col, square->row, surface) + glm::vec3 { 0, kTuning.pools.deck.value, 0 } });
        }
        // 9. A complex kept keeps its dirt; a new one takes what its rooms were saved with.
        for (usize c = 0; c < complexes.size(); ++c)
            if (pool_entities[c] != entt::null)
            {
                if (const auto* was = r.try_get<SwimPool>(pool_entities[c]))
                    complexes[c].dirt = was->dirt;
                else if (!complexes[c].water.empty())
                    complexes[c].dirt = { std::clamp(saved_dirt[c] / (static_cast<f32>(complexes[c].water.size()) * kTuning.pools.saved_dirt), 0.0f, 1.0f) };
                r.emplace_or_replace<SwimPool>(pool_entities[c], std::move(complexes[c]));
            }
        // 10. Rooms and complexes no longer in the park go.
        for (const auto& [tile, e] : rooms)
            if (!std::ranges::contains(kept, e))
                pull_down(world, e);
        const auto gone = r.view<const SwimPool>() | std::views::filter([&](entt::entity e) { return !std::ranges::contains(pool_entities, e); }) | std::ranges::to<std::vector>();
        r.destroy(gone.begin(), gone.end());
    }

    usize import_stalls(SimWorld* world, const save::model::RideModel* rides, const rct3::park::CarriedKinds* kinds)
    {
        usize added = 0;
        for (const save::model::Stall& stall : rides->stalls)
        {
            const auto sale = sale_of(&stall, kinds);
            if (!sale || !stall.base.spot)
                continue;
            const std::optional<NodeId> entrance = stall_front(&world->paths, &*stall.base.spot);
            if (!entrance)
                continue;
            auto& r = world->registry;
            const entt::entity e = r.create();
            const bool broken = (stall.base.flags & save::model::AttractionCommon::kBrokenDown) != 0;
            r.emplace<Attraction>(e, Attraction { .kind = AttractionKind::Shop, .name = stall.base.name, .entrance = entrance, .price = sale->price, .open = stall.base.state == save::model::AttractionState::Open && !broken, .saved = stall.base.id });
            r.emplace<Upkeep>(e, Upkeep { .broken = broken, .inspect_every = std::nullopt, .break_in = units::Seconds { 0 } });
            Shop shop = sale->shop;
            shop.counter = counter_side(&world->paths, *entrance, &*stall.base.spot);
            r.emplace<Shop>(e, shop);
            ++added;
        }
        return added;
    }

    void restock(SimWorld* world, const save::model::Stall* stall, const rct3::park::CarriedKinds* kinds)
    {
        const auto sale = sale_of(stall, kinds);
        for (const auto [e, a] : world->registry.view<Attraction>().each())
            if (a.saved == stall->base.id && sale)
            {
                a.price = sale->price;
                auto& shop = world->registry.get_or_emplace<Shop>(e);
                shop.product = sale->shop.product;
                shop.serve = sale->shop.serve;
                shop.menu = sale->shop.menu;
            }
    }

    std::optional<f32> launch_of(const save::model::Ride* ride)
    {
        using enum save::model::OperatingMode;
        constexpr std::array kLaunched { PoweredLaunch, MultiplePoweredLaunch, ReverseInclinedLaunch, UpwardsLaunch, FreefallDrop };
        if (!std::ranges::contains(kLaunched, ride->mode) || ride->options.launch_speed.value <= 0)
            return std::nullopt;
        return ride->options.launch_speed.value;
    }

    std::optional<Coaster> coaster_of(const rct3::park::track::TrackCourse* course, const save::model::Ride* ride)
    {
        if (!std::ranges::contains(course->kinds, rct3::park::track::CourseKind::Station))
            return std::nullopt;
        Coaster c;
        if (!course->closed)
        {
            // A track with two ends runs back and forth: how depends on the ride's mode, how long on its circuits.
            // In a mode that goes round, the track is unfinished, and its train runs on off the end; a pool slide's
            // runs off into the pool.
            // shortcut: a drop tower's car is pushed up like a launched tower's, not hauled up; the other modes run
            // no train; upgrade when a park has them.
            using enum save::model::OperatingMode;
            const i32 circuits = std::max(ride->options.circuits, 1);
            c.closed = false;
            c.splash_out = course->splash_end && ride->mode == ContinuousCircuit;
            switch (ride->mode)
            {
                case PoweredLaunch:
                    // Run more than once, it goes on through the station each time it comes back, launched again the
                    // way it is going, up one end and then the other: a circuit is one end's climb and fall. Fits the
                    // runs saved in parks of two, four and five circuits.
                    if (circuits > 1)
                    {
                        c.shuttle = Shuttle::Impulse;
                        c.passes = circuits;
                    }
                    break;
                case ContinuousCircuit:
                case Race:
                    break;
                case ReverseCableLiftHill:
                    // Eased off backwards, its cable pulls it up the hill behind the station; let go at the top, it
                    // runs forward through the station to the far end and back, as a train launched backwards does.
                    if (course->reverse_lift)
                    {
                        c.shuttle = Shuttle::Back;
                        c.passes = 2 * circuits;
                    }
                    break;
                case ReverseInclinedLaunch:
                    c.shuttle = Shuttle::Back;
                    c.passes = 2 * circuits; // In through the station and back into it, each circuit
                    break;
                case MultiplePoweredLaunch:
                    c.shuttle = Shuttle::Swing;
                    // As counted in the original game: through the station eight times more than twice its circuits,
                    // which fits the runs timed there in two parks of two and three circuits.
                    c.passes = 2 * circuits + 8;
                    break;
                case UpwardsLaunch:
                case FreefallDrop:
                    c.shuttle = ride->mode == FreefallDrop ? Shuttle::Drop : Shuttle::Tower;
                    c.passes = circuits; // One fall back into the station, each circuit
                    break;
                case Shuttle:
                case UpAndDown:
                    // An elevator or an observation tower: its car is carried up the tower and back down.
                    // shortcut: a shuttle along level track, as a tram's, stands still; upgrade with stops both ways
                    // at every station.
                    if (ride->mode == Shuttle && course->points.back().y - course->points.front().y < 0.5f * course->distance.back())
                        return std::nullopt;
                    c.shuttle = Shuttle::UpAndDown;
                    c.passes = 1; // Up once and back
                    break;
                default:
                    return std::nullopt;
            }
            if (c.shuttle != Shuttle::None && c.shuttle != Shuttle::UpAndDown && ride->mode != ReverseCableLiftHill && !launch_of(ride))
                return std::nullopt;
        }
        else
            c.passes = std::max(ride->options.circuits, 1);
        c.distance = course->distance;
        c.drop_offs = course->drop_offs;
        c.wades = course->wades;
        c.piece_starts = course->piece_starts;
        c.piece_ids = course->piece_ids;
        c.water = course->water;
        c.level = course->level;
        for (const auto& spin : course->spins)
            c.spin_pushes.push_back(spin.transform([](const rct3::park::track::PieceSpin& s) { return SpinPush { .turn = { s.turn }, .fastest = { s.fastest } }; }));
        c.car_turns = course->car_turns;
        c.facings = course->facings;
        for (const auto& pushes : course->pushes)
        {
            auto& out = c.pushes.emplace_back();
            for (const rct3::park::track::PiecePush& p : pushes)
                out.push_back({ .from = p.from, .to = p.to, .least = p.least, .most = p.most, .force = p.force, .hold = p.hold });
        }
        c.points = course->points;
        c.ups = course->ups;
        for (const glm::vec3& p : course->points)
            c.height.push_back(p.y);
        for (const f32 d : course->distance)
        {
            const auto piece = std::ranges::upper_bound(course->piece_starts, d) - course->piece_starts.begin() - 1;
            c.covered.push_back(piece >= 0 && static_cast<usize>(piece) < course->covered.size() && course->covered[static_cast<usize>(piece)]);
            c.steady.push_back(piece >= 0 && static_cast<usize>(piece) < course->steady.size() && course->steady[static_cast<usize>(piece)]);
        }
        for (const rct3::park::track::CourseKind k : course->kinds)
        {
            using enum rct3::park::track::CourseKind;
            c.kinds.push_back(k == Chain || k == Cable ? Stretch::Chain : k == Station ? Stretch::Station : k == BlockBrake ? Stretch::BlockBrake : k == Launch ? Stretch::Launch : k == Brake ? Stretch::Brake : k == Booster ? Stretch::Booster : k == Lift ? Stretch::Lift : Stretch::Plain);
        }
        // How long the track each lift's car carries is, and how fast it goes, are its model's and its kind's: none
        // till those are known.
        for (const rct3::park::track::LiftRun& run : course->lifts)
            c.lifts.push_back({ .entry = run.entry, .from = run.from, .to = run.to });
        for (const rct3::park::track::CapRun& cap : course->caps)
            c.caps.push_back({ .from = cap.from, .stop = cap.stop, .hold = cap.hold, .turns = cap.turns, .turning = cap.turning });
        c.reversers = course->reversers;
        // A brake or block brake with no speed of its own, under 1 m/s, slows to the ride's for its kind.
        // shortcut: a booster with no speed of its own pushes up to the lift speed, upgrade when the speed a newly
        // built booster gets is known.
        for (usize i = 0; i < course->brake_speeds.size(); ++i)
        {
            const f32 speed = course->brake_speeds[i];
            const Stretch kind = i < c.kinds.size() ? c.kinds[i] : Stretch::Plain;
            const f32 ride_speed = (kind == Stretch::BlockBrake ? ride->options.block_brake_off_speed : kind == Stretch::Booster ? ride->options.lift_speed : ride->options.brake_speed).value;
            c.brake_speeds.push_back(speed < 0 ? -1.0f : speed >= 1 ? speed : ride_speed);
        }
        // Trains set off from where a station stretch ends.
        for (usize i = 0; i + 1 < c.kinds.size(); ++i)
            if (c.kinds[i] == Stretch::Station && c.kinds[i + 1] != Stretch::Station)
            {
                c.start = c.distance[i + 1];
                break;
            }
        c.at = c.start;
        c.lift_speed = ride->options.lift_speed.value;
        // shortcut: stations push at the lift speed, upgrade when the station's own speed is read.
        c.station_speed = ride->options.lift_speed.value;
        if (ride->options.fixed_speed > units::Pace { } && (c.shuttle == Shuttle::None || c.shuttle == Shuttle::UpAndDown))
            c.fixed_speed = ride->options.fixed_speed->value;
        c.launch_speed = launch_of(ride);
        c.blocks = ride->options.block_sectioned;
        if (!ride->trains.empty() && ride->trains[0].length.value > 0)
            c.train_length = ride->trains[0].length.value;
        if (!ride->trains.empty() && !ride->trains[0].cars.empty())
            c.cars = static_cast<i32>(ride->trains[0].cars.size());
        // A tower's car waits at its foot, its back where the track starts: as parks keep it, its front a car's length
        // up, however tall the station piece there.
        if (c.shuttle == Shuttle::UpAndDown)
        {
            c.start = std::min(c.start, c.train_length);
            c.at = c.start;
        }
        // Brakes hold each car over them back with the force the ride's file gives (every tracked ride the game
        // ships sets 5000 N), against the whole train's mass as the park keeps it.
        // shortcut: one brake force for every ride and a train built here weighs 500 kg a car, chosen by eye
        // from the saved ones, upgrade when the ride's and the cars' own files are read here.
        constexpr f32 kBrakeForce = 5000;
        constexpr f32 kBoostForce = 10000; ///< A block brake's push on each car, as every ride file gives it
        constexpr f32 kCarMass = 500;
        const f32 mass = !ride->trains.empty() && ride->trains[0].mass > 0 ? ride->trains[0].mass : kCarMass * static_cast<f32>(c.cars);
        c.mass = units::Mass { mass };
        // A saved train keeps how it grips the rails; how the air holds it back is its file's alone.
        if (!ride->trains.empty() && ride->trains[0].dynamic_friction > 0)
        {
            c.rolling = ride->trains[0].dynamic_friction;
            c.resting = ride->trains[0].static_friction;
        }
        c.friction = ride->options.low_friction ? save::model::kLowFriction : 1.0f;
        c.brake_pull = kBrakeForce * static_cast<f32>(c.cars) / mass;
        c.boost_pull = kBoostForce * static_cast<f32>(c.cars) / mass;
        // The cable up a reverse lift hill pulls as a chain does, from the station till the train's back reaches the
        // hill's top: a chain pulls a train till its last car is off, and here that is its front.
        if (c.shuttle == Shuttle::Back && ride->mode == save::model::OperatingMode::ReverseCableLiftHill)
            for (auto i = static_cast<usize>(std::ranges::lower_bound(c.distance, *course->reverse_lift + c.train_length) - c.distance.begin()); i + 1 < c.kinds.size() && c.kinds[i] != Stretch::Station; ++i)
                c.kinds[i] = Stretch::Chain;
        return c;
    }

    Trains trains_of(const Coaster* coaster, const save::model::Ride* ride)
    {
        Trains out;
        for (const save::model::Train& saved : ride->trains)
        {
            // Where the park kept it; a train away from the start runs on round to it, empty. Its cars face the way
            // the park kept them.
            Coaster train = *coaster;
            for (usize k = 0; k < saved.cars.size() && k < kTurnedCars; ++k)
                train.turned |= saved.cars[k].reversed ? u32 { 1 } << k : 0;
            const f32 length = train.length();
            if (coaster->shuttle != Shuttle::None)
            {
                // shortcut: a shuttle runs its first train only, and one saved away from the station heads back to it
                // on its next pass, upgrade if a park keeps more than one or its passes.
                train.at = std::clamp(saved.distance.value, std::min(train.train_length, length), length);
                train.travelled = std::abs(train.at - train.start);
                train.running = train.travelled > 0.5f;
                train.at = train.running ? train.at : train.start;
                train.travelled = train.running ? train.travelled : 0;
                train.passed = train.running ? train.passes : 0;
                train.speed = train.running ? saved.speed.value : 0;
                out.trains.push_back(train);
                break;
            }
            // One kept at or past a pool slide's open end is out of sight, as if gone off it, till the station is clear;
            // so is one the park held out of sight, waiting its turn or gone into the pool, wherever its cars were left.
            const bool held = saved.state == save::model::TrainState::Parked || std::ranges::any_of(saved.cars, [](const save::model::Car& car) { return car.crash != save::model::CarCrash::None; });
            if (coaster->splash_out && length > 0 && (held || saved.distance.value >= length))
            {
                train.at = length;
                train.running = false;
                train.splashed = true;
                out.trains.push_back(train);
                continue;
            }
            train.at = length > 0 ? std::fmod(std::fmod(saved.distance.value, length) + length, length) : 0;
            train.travelled = length > 0 ? std::fmod(train.at - train.start + length, length) : 0;
            constexpr f32 kAtStart = 0.5f; // Metres off the start that still count as standing at it
            constexpr f32 kStill = 0.1f;   // Metres a second that still count as standing
            if (train.travelled < kAtStart || train.travelled > length - kAtStart)
            {
                train.at = train.start;
                train.travelled = 0;
            }
            train.running = train.travelled > 0;
            train.next_stop = static_cast<usize>(std::ranges::count_if(train.stops, [&](f32 stop) { return stop < train.travelled; }));
            // One still at another of its stations stands there, as one that has stopped at it does.
            if (const auto stop = std::ranges::find_if(train.stops, [&](f32 s) { return std::abs(s - train.travelled) < kAtStart; }); stop != train.stops.end() && std::abs(saved.speed.value) < kStill)
            {
                train.travelled = *stop;
                train.at = std::fmod(train.start + *stop, length);
                train.next_stop = static_cast<usize>(stop - train.stops.begin()) + 1;
                train.running = false;
            }
            // Under way, it keeps the laps the park counted it round: one on its last lap, or past it where the
            // ride's circuits were lowered since, stops at the station next time.
            if (train.running)
                train.passed = std::clamp(saved.lap_count, 0, std::max(train.passes - 1, 0));
            // Standing at a station, it has yet to set off from it.
            train.launched = train.running && train.travelled >= train.train_length;
            train.speed = train.running ? saved.speed.value : 0;
            // No park kept a train on a lift's car, nor the car's place: one found on a lift starts again where the
            // track before the lift ends, its car waiting at the bottom.
            for (const Lift& lift : train.lifts)
                if (length > 0 && std::fmod(train.at - lift.entry + length, length) < std::fmod(lift.to - lift.entry + length, length))
                {
                    train.travelled = std::fmod(lift.entry - train.start + length, length);
                    train.at = lift.entry;
                    train.speed = 0;
                    train.running = train.travelled > 0;
                }
            out.trains.push_back(train);
        }
        if (out.trains.empty())
            out.trains.push_back(*coaster);
        // The first train's run under way began before the park was kept, so it is not measured whole: it neither
        // takes the place of the ride's kept graphs nor tests it.
        out.leg_counts = !out.trains.front().running;
        out.carriages = carriages_of(coaster);
        for (Coaster& train : out.trains)
            train.was_at = train.at;
        out.riders.resize(out.trains.size());
        return out;
    }

    std::optional<Product> facility_of(u32 kind)
    {
        // Checked against the game's special attractions: kind 11 is named ToiletName, 12 CashMachineName and 13
        // MedicalCentreName in their items.
        switch (kind)
        {
            case 11:
                return Product::Toilet;
            case 12:
                return Product::CashMachine;
            case 13:
                return Product::FirstAid;
            default:
                return std::nullopt;
        }
    }

    usize import_facilities(SimWorld* world, const save::model::RideModel* rides, const std::function<std::optional<u32>(const save::model::Ride&)>& kind_of)
    {
        usize added = 0;
        for (const save::model::Ride& ride : rides->rides)
        {
            if (ride.kind != save::model::RideKind::Special || !ride.base.spot || ride.base.demolished)
                continue;
            const auto kind = kind_of(ride);
            const auto product = kind ? facility_of(*kind) : std::nullopt;
            const std::optional<NodeId> entrance = product ? facility_door(&world->paths, &*ride.base.spot) : std::nullopt;
            if (!entrance)
                continue;
            auto& r = world->registry;
            const entt::entity e = r.create();
            // Cash machines break down as stalls do; toilets and first aid do not.
            const bool breaks = *product == Product::CashMachine;
            const bool broken = breaks && (ride.base.flags & save::model::AttractionCommon::kBrokenDown) != 0;
            r.emplace<Attraction>(e, Attraction { .kind = AttractionKind::Shop, .name = ride.base.name, .entrance = entrance, .price = units::Money { std::max<i64>(ride.ticket_price.value, 0) }, .open = ride.base.state == save::model::AttractionState::Open && !broken, .saved = ride.base.id, .running_cost = ride.base.running_cost });
            r.emplace<Shop>(e, Shop { .product = *product, .counter = counter_side(&world->paths, *entrance, &*ride.base.spot) });
            if (breaks)
                r.emplace<Upkeep>(e, Upkeep { .broken = broken, .inspect_every = std::nullopt, .break_in = units::Seconds { 0 } });
            ++added;
        }
        return added;
    }

    usize import_galleries(SimWorld* world, const save::model::RideModel* rides, const save::model::EnclosureMap* enclosures)
    {
        usize added = 0;
        for (const save::model::Ride& ride : rides->rides)
        {
            if (ride.kind != save::model::RideKind::Gallery || ride.panels.empty() || ride.base.demolished)
                continue;
            const auto door = gallery_door(&world->paths, &ride);
            if (!door)
                continue;
            // Its panels stand on the enclosure's edge tiles, or just outside them.
            const save::model::PlacementSpot& panel = ride.panels.front().spot;
            std::optional<i32> enclosure = enclosures->at(panel.col, panel.row);
            if (!enclosure)
                enclosure = enclosures->at(panel.col + static_cast<i32>(door->window.x), panel.row + static_cast<i32>(door->window.y));
            auto& r = world->registry;
            const entt::entity e = r.create();
            r.emplace<Attraction>(e, Attraction { .kind = AttractionKind::Gallery, .name = ride.base.name, .entrance = door->path, .price = units::Money { std::max<i64>(ride.ticket_price.value, 0) }, .open = ride.base.state == save::model::AttractionState::Open, .saved = ride.base.id, .running_cost = ride.base.running_cost });
            r.emplace<Gallery>(e, Gallery { .enclosure = enclosure, .windows = kGalleryRates.windows_per_panel * static_cast<u32>(ride.panels.size()), .window = door->window });
            ++added;
        }
        return added;
    }

    std::optional<PathItemKind> sight_of(u32 category, rct3::park::PathFeature feature)
    {
        using enum rct3::park::PathFeature;
        if (category == std::to_underlying(rct3::park::ItemCategory::Animatronic) || category == std::to_underlying(rct3::park::ItemCategory::Effect))
            return PathItemKind::Sight;
        if (category != std::to_underlying(rct3::park::ItemCategory::PathFeature))
            return std::nullopt;
        switch (feature)
        {
            case Vista:
                return PathItemKind::PhotoSpot;
            case Speaker:
                return PathItemKind::Speaker;
            case PassportPost:
                return PathItemKind::PassportPost;
            case Fountain:
                return PathItemKind::Fountain;
            case WaterCannon:
                return PathItemKind::WaterCannon;
            case None:
                break;
        }
        return std::nullopt;
    }

    f32 scenery_weight(u32 category, rct3::park::PathFeature feature)
    {
        using enum rct3::park::ItemCategory;
        const auto is = [&](rct3::park::ItemCategory c) { return category == std::to_underlying(c); };
        if (is(Tree) || is(Shrub) || is(Flowers))
            return kTuning.surroundings.plant;
        if (is(SmallScenery) || is(MediumScenery))
            return kTuning.surroundings.ornament;
        if (is(Animatronic) || is(Effect) || (is(PathFeature) && feature == rct3::park::PathFeature::Fountain))
            return kTuning.surroundings.feature;
        return 0;
    }

    void import_scenery(SimWorld* world, std::span<const save::model::PlacedObject> objects, const std::function<f32(const save::model::PlacedObject&)>& weight_of)
    {
        std::map<std::pair<i32, i32>, f32> by_tile;
        for (const save::model::PlacedObject& o : objects)
            if (const f32 weight = o.hidden ? 0 : weight_of(o); weight > 0)
                by_tile[{ o.col, o.row }] += weight;
        const auto& nodes = world->paths.nodes();
        SceneryNear near { .by_node = std::vector<f32>(nodes.size(), 0.0f) };
        const i32 reach = kTuning.surroundings.reach;
        for (usize n = 0; n < nodes.size(); ++n)
            for (i32 dc = -reach; dc <= reach; ++dc)
                for (i32 dr = -reach; dr <= reach; ++dr)
                    if (const auto found = by_tile.find({ nodes[n].tile.col + dc, nodes[n].tile.row + dr }); found != by_tile.end())
                        near.by_node[n] += found->second;
        world->registry.ctx().insert_or_assign(std::move(near));
    }

    void add_scenery(SimWorld* world, const save::model::PlacedObject* object, f32 weight)
    {
        if (weight == 0 || object->hidden)
            return;
        const auto& nodes = world->paths.nodes();
        auto& near = world->registry.ctx().emplace<SceneryNear>().by_node;
        near.resize(std::max(near.size(), nodes.size()), 0.0f);
        for (usize n = 0; n < nodes.size(); ++n)
            if (std::abs(nodes[n].tile.col - object->col) <= kTuning.surroundings.reach && std::abs(nodes[n].tile.row - object->row) <= kTuning.surroundings.reach)
                near[n] = std::max(near[n] + weight, 0.0f); // A tile laid after it was placed never counted it
    }

    usize import_sights(SimWorld* world, std::span<const save::model::PlacedObject> objects, const std::function<std::optional<PathItemKind>(const save::model::PlacedObject&)>& sight_of)
    {
        usize added = 0;
        for (const save::model::PlacedObject& o : objects)
        {
            if (const auto kind = o.hidden ? std::nullopt : sight_of(o))
                added += add_path_item(world, &o, *kind) != entt::null ? 1 : 0;
        }
        return added;
    }

    entt::entity import_gate(SimWorld* world, std::span<const save::model::PlacedObject> objects, const std::function<std::optional<std::array<i32, 2>>(const save::model::PlacedObject&)>& squares_of)
    {
        const PathNetwork& paths = world->paths;
        entt::entity gate = entt::null;
        EntrancePaths under;
        for (const save::model::PlacedObject& o : objects)
        {
            // A spawn point is an asset of its own, placed on the road outside the park and kept out of sight.
            if (o.symbol == "InjectionPoint")
                if (const auto at = path_by(&paths, &o))
                    world->registry.emplace<GuestSpawn>(world->registry.create(), *at);
            const auto squares = o.hidden ? std::nullopt : squares_of(o);
            if (!squares)
                continue;
            const auto at = path_by(&paths, &o);
            if (at && gate == entt::null)
            {
                gate = world->registry.create();
                world->registry.emplace<ParkGate>(gate, *at);
            }
            if (at)
                under.nodes.push_back(*at);
            // A quarter turn either way lays the entrance's X along the park's rows.
            const bool across = (o.rotation & 1) != 0;
            const i32 span_col = (*squares)[across ? 1 : 0];
            const i32 span_row = (*squares)[across ? 0 : 1];
            for (u32 k = 0; k < paths.nodes().size(); ++k)
            {
                const PathNode& node = paths.nodes()[k];
                if (!node.removed && !node.queue && node.tile.col >= o.col && node.tile.col < o.col + span_col && node.tile.row >= o.row && node.tile.row < o.row + span_row && !std::ranges::contains(under.nodes, NodeId { k }))
                    under.nodes.emplace_back(k);
            }
        }
        world->registry.ctx().insert_or_assign(std::move(under));
        return gate;
    }

    void keep_staff_in(SimWorld* world, const save::model::TerrainGrid* grid)
    {
        for (u32 n = 0; n < world->paths.nodes().size(); ++n)
            world->paths.keep_staff_off(NodeId { n }, kept_from_staff(world, grid, NodeId { n }));
    }

    rct3::park::Side no_entry_side(const save::model::PlacedObject* sign)
    {
        return rct3::park::object::faced_side(rct3::park::ModelTurn::from(sign->rotation));
    }

    void import_party_mix(SimWorld* world, const save::model::GroupMix* mix)
    {
        // The save lists the kinds in PartyKind's order.
        world->registry.ctx().insert_or_assign(PartyMix { .weights = mix->weights, .single_parent = { mix->single_parent } });
    }

    Upkeep upkeep_of(const save::model::Ride* ride)
    {
        constexpr auto& kIntervals = kInspectionSeconds;
        const i32 interval = ride->breakdown.inspection_interval;
        // Broken by its flag alone: saves keep a breakdown kind on most open, running rides too, and a repair
        // status on some fixed ones.
        const bool broken = (ride->base.flags & save::model::AttractionCommon::kBrokenDown) != 0;
        return {
            .reliability = { std::clamp(ride->breakdown.reliability / 100, 0.0f, 1.0f) },
            .broken = broken,
            .since_inspection = ride->base.time_since_inspection,
            .inspect_every = interval >= 0 && std::cmp_less(interval, kIntervals.size()) ? kIntervals[static_cast<usize>(interval)] : Upkeep { }.inspect_every,
            .called = ride->base.mechanic_asked,
            .kind = broken ? static_cast<Breakdown>(std::to_underlying(ride->breakdown.current)) : Breakdown::None,
            .last = static_cast<Breakdown>(std::to_underlying(ride->breakdown.last)),
            .downtime = ride->breakdown.downtime_windows,
        };
    }

    entt::entity import_climb_slide(SimWorld* world, const save::model::Ride* ride, const rct3::park::track::TrackCourse* course)
    {
        if (ride->kind != save::model::RideKind::Tracked || course->climbs.empty())
            return entt::null;
        ClimbSlide slide;
        for (const auto& points : course->climbs)
        {
            if (points.size() < 2)
                continue;
            ClimbSlide::Way& way = slide.ways.emplace_back();
            Coaster& c = way.course;
            c.closed = false;
            c.points = points;
            for (const glm::vec3& p : points)
            {
                c.distance.push_back(c.distance.empty() ? 0 : c.distance.back() + glm::distance(c.points[c.distance.size() - 1], p));
                c.height.push_back(p.y);
                c.kinds.push_back(Stretch::Plain);
            }
            // The slide begins at the top of the climb.
            way.top = c.distance[static_cast<usize>(std::ranges::max_element(points, { }, &glm::vec3::y) - points.begin())];
        }
        if (slide.ways.empty())
            return entt::null;
        auto& r = world->registry;
        const entt::entity e = r.create();
        r.emplace<Attraction>(e, Attraction { .kind = AttractionKind::Ride, .name = ride->base.name, .entrance = std::nullopt, .open = ride->base.state == save::model::AttractionState::Open, .testing = ride->base.state == save::model::AttractionState::Testing, .saved = ride->base.id, .running_cost = ride->base.running_cost });
        const auto& rated = kTuning.climbs.rated;
        const bool valid = ride->assessment.valid;
        CycleRide cycle { .capacity = 0, .splash = true };
        cycle.excitement.value = rating_share(valid ? ride->assessment.excitement : rated[0]);
        cycle.intensity.value = rating_share(valid ? ride->assessment.intensity : rated[1]);
        cycle.nausea.value = rating_share(valid ? ride->assessment.nausea : rated[2]);
        r.emplace<CycleRide>(e, std::move(cycle));
        r.emplace<ClimbSlide>(e, std::move(slide));
        r.emplace<Upkeep>(e, upkeep_of(ride));
        if (r.get<Upkeep>(e).broken)
            r.get<Attraction>(e).open = false;
        return e;
    }

    entt::entity import_walk_through(SimWorld* world, const save::model::Ride* ride, const rct3::park::track::TrackCourse* course, std::optional<u32> crowd)
    {
        const bool golf = ride->mode == save::model::OperatingMode::MiniGolf && !course->holes.empty();
        if (ride->kind != save::model::RideKind::Tracked || (ride->mode != save::model::OperatingMode::Aquarium && !golf) || course->points.empty() || ride->stations.empty())
            return entt::null;
        const auto doors = walked_doors(ride);
        const auto links = ride_links(&world->paths, &doors);
        auto& r = world->registry;
        const entt::entity e = r.create();
        r.emplace<Attraction>(e, Attraction { .kind = AttractionKind::Ride, .name = ride->base.name, .entrance = links ? links->entrance : std::nullopt, .price = ride->ticket_price, .open = ride->base.state == save::model::AttractionState::Open, .testing = ride->base.state == save::model::AttractionState::Testing, .saved = ride->base.id, .running_cost = ride->base.running_cost });
        // Rated as the park has it, else with nothing measured: there is no lap to measure.
        const save::model::TestResults test_results;
        const Ratings rated = ride->assessment.valid ? Ratings { ride->assessment.excitement, ride->assessment.intensity, ride->assessment.nausea } : rate(&world->ratings, ride->base.symbol, &test_results);
        const u32 inside = golf ? golf_room(course->holes) : crowd.value_or(kTuning.walk_throughs.crowd);
        CycleRide cycle { .capacity = inside, .room = inside, .line = links ? links->line : std::vector<NodeId> { }, .exit = links ? links->exit : std::nullopt };
        cycle.excitement.value = rating_share(rated.excitement);
        cycle.intensity.value = rating_share(rated.intensity);
        cycle.nausea.value = rating_share(rated.nausea);
        if (ride->assessment.valid)
            cycle.cover.value = std::clamp(ride->assessment.under_cover.value, 0.0f, 1.0f);
        r.emplace<CycleRide>(e, std::move(cycle));
        r.emplace<WalkThrough>(e, WalkThrough { .track = course->points, .circuit = course->closed });
        if (golf)
            r.emplace<GolfCourse>(e, GolfCourse { .holes = course->holes });
        r.emplace<Upkeep>(e, upkeep_of(ride));
        if (r.get<Upkeep>(e).broken)
            r.get<Attraction>(e).open = false;
        return e;
    }

    std::vector<entt::entity> import_rides(SimWorld* world, const save::model::RideModel* rides, std::span<const std::optional<RideTiming>> flat_timings, std::span<const std::optional<Coaster>> coasters, std::span<const std::optional<u32>> guests)
    {
        std::vector<entt::entity> added(rides->rides.size(), entt::null);
        for (usize i = 0; i < rides->rides.size(); ++i)
        {
            const save::model::Ride& ride = rides->rides[i];
            std::optional<RideTiming> timing;
            const Coaster* coaster = i < coasters.size() && coasters[i] ? &*coasters[i] : nullptr;
            // Walked through on foot (import_walk_through), as a crazy golf course is played, its room made there.
            if (ride.kind == save::model::RideKind::Tracked && (ride.mode == save::model::OperatingMode::Aquarium || ride.mode == save::model::OperatingMode::MiniGolf))
                continue;
            if (ride.kind == save::model::RideKind::Flat && i < flat_timings.size())
                timing = flat_timings[i];
            else if (ride.kind == save::model::RideKind::Tracked && !ride.seats.empty() && (coaster || (ride.stats.last_lap && ride.stats.last_lap->ride_time.value > 0)))
                // Each train carries its share of the ride's seats.
                timing = RideTiming { .seats = static_cast<u32>(ride.seats.size() / std::max<usize>(coaster ? ride.trains.size() : 1, 1)), .run = ride.stats.last_lap ? ride.stats.last_lap->ride_time.value : 0 };
            else if (ride.kind == save::model::RideKind::Tracked && !ride.seats.empty() && (ride.mode == save::model::OperatingMode::Boat || ride.mode == save::model::OperatingMode::WaterTransport))
                // shortcut: boats that sail off their dock go out all at once and come back after a set trip, with
                // no boat moving on the water; upgrade with boats steering over the lake.
                timing = RideTiming { .seats = static_cast<u32>(ride.seats.size()), .run = kTuning.boats.trip.value };
            // A lazy river runs no trains: swimmers float round it, free on their complex's ticket, getting on and off
            // at its stations. Rated as the park has it, else as a saved park rates its river.
            if (ride.kind == save::model::RideKind::Tracked && ride.mode == save::model::OperatingMode::LazyRiver && coaster != nullptr && coaster->closed && coaster->points.size() == coaster->kinds.size())
            {
                auto& r = world->registry;
                const entt::entity e = r.create();
                r.emplace<Attraction>(e, Attraction { .kind = AttractionKind::Ride, .name = ride.base.name, .entrance = std::nullopt, .open = ride.base.state == save::model::AttractionState::Open, .testing = ride.base.state == save::model::AttractionState::Testing, .saved = ride.base.id, .running_cost = ride.base.running_cost });
                const auto& rated = kTuning.rivers.rated;
                const auto valid = ride.assessment.valid;
                CycleRide cycle { .capacity = 0, .splash = true };
                cycle.excitement.value = rating_share(valid ? ride.assessment.excitement : rated[0]);
                cycle.intensity.value = rating_share(valid ? ride.assessment.intensity : rated[1]);
                cycle.nausea.value = rating_share(valid ? ride.assessment.nausea : rated[2]);
                if (i < guests.size() && guests[i])
                    cycle.room = *guests[i];
                r.emplace<CycleRide>(e, std::move(cycle));
                River river { .course = *coaster };
                const auto& kinds = coaster->kinds;
                f32 from = 0;
                // shortcut: a station broken by the lap's start counts as two, upgrade if a river is built that way.
                for (usize k = 0; k + 1 < kinds.size(); ++k)
                {
                    if (kinds[k] != Stretch::Station)
                        continue;
                    if (k == 0 || kinds[k - 1] != Stretch::Station)
                    {
                        river.stations.emplace_back();
                        from = coaster->distance[k];
                    }
                    if (river.stations.back().points.empty())
                        river.stations.back().points.push_back(coaster->points[k]);
                    river.stations.back().points.push_back(coaster->points[k + 1]);
                    river.stations.back().at = (from + coaster->distance[k + 1]) / 2;
                }
                r.emplace<River>(e, std::move(river));
                r.emplace<Upkeep>(e, upkeep_of(&ride));
                if (r.get<Upkeep>(e).broken)
                    r.get<Attraction>(e).open = false;
                added[i] = e;
                continue;
            }
            // Rides left out still make room in the park while open and working.
            const auto elsewhere = [&] {
                if (i < guests.size() && guests[i] && ride.base.state == save::model::AttractionState::Open && (ride.base.flags & save::model::AttractionCommon::kBrokenDown) == 0)
                    world->registry.ctx().emplace<RoomElsewhere>().guests += *guests[i];
            };
            // Tested or open, a tracked ride's trains run its track without doors or paths, round a whole circuit, a
            // shuttle's track, or an unfinished one to its end, as a test run needs neither; guests come once its doors
            // are on the paths (relink_attractions). Boats that sail off their dock test the same way.
            const bool boats = ride.mode == save::model::OperatingMode::Boat || ride.mode == save::model::OperatingMode::WaterTransport;
            const bool runs_alone = (coaster != nullptr || boats) && ride.base.state != save::model::AttractionState::Closed;
            auto links = timing && !ride.stations.empty() && ride.stations.front().entrance_spot ? ride_links(&world->paths, &ride.stations.front()) : std::nullopt;
            if (!timing || (!links && !runs_alone))
            {
                elsewhere();
                continue;
            }
            const std::optional<NodeId> entrance = links ? links->entrance : std::nullopt;
            const std::optional<NodeId> exit = links ? links->exit : std::nullopt;
            std::vector<NodeId> line = links ? std::move(links->line) : std::vector<NodeId> { };
            auto& r = world->registry;
            const entt::entity e = r.create();
            r.emplace<Attraction>(e, Attraction { .kind = AttractionKind::Ride, .name = ride.base.name, .entrance = entrance, .price = ride.ticket_price, .open = ride.base.state == save::model::AttractionState::Open, .testing = ride.base.state == save::model::AttractionState::Testing, .saved = ride.base.id, .running_cost = ride.base.running_cost });
            // Rated as the park has it; else from its last test, or a test run of our own.
            std::optional<Ratings> rated;
            if (ride.assessment.valid)
                rated = Ratings { ride.assessment.excitement, ride.assessment.intensity, ride.assessment.nausea };
            else if (ride.stats.last_lap)
                rated = rate(&world->ratings, ride.base.symbol, &*ride.stats.last_lap);
            else if (const auto test = coaster ? test_lap(*coaster) : std::nullopt)
                rated = rate(&world->ratings, ride.base.symbol, &*test);
            // Boats off their dock have no lap to measure: rated with nothing measured.
            else if (coaster == nullptr)
            {
                const save::model::TestResults unmeasured;
                rated = rate(&world->ratings, ride.base.symbol, &unmeasured);
            }
            CycleRide cycle { .capacity = timing->seats, .start = { timing->start }, .run = { timing->run }, .stop = { timing->stop }, .loops = timing->loops, .line = std::move(line), .exit = exit };
            if (rated)
            {
                cycle.excitement.value = rating_share(rated->excitement);
                cycle.intensity.value = rating_share(rated->intensity);
                cycle.nausea.value = rating_share(rated->nausea);
            }
            if (ride.assessment.valid)
                cycle.cover.value = std::clamp(ride.assessment.under_cover.value, 0.0f, 1.0f);
            cycle.splash = splashes(ride.base.symbol);
            cycle.chairlift = std::ranges::equal(ride.base.symbol, std::string_view("chair"), [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == b; });
            // A flat ride goes on through its cycle from where the park kept it: its time in a running state counts
            // over every loop run so far.
            if (ride.kind == save::model::RideKind::Flat)
            {
                const f32 t = ride.state_time.value;
                switch (ride.ride_state)
                {
                    case 1:
                    case 2:
                        cycle.phase = RidePhase::Starting;
                        cycle.in_phase = { ride.ride_state == 1 ? cycle.start.value : std::min(t, cycle.start.value) };
                        break;
                    case 3:
                        cycle.phase = RidePhase::Running;
                        cycle.loop = cycle.run.value > 0 ? std::min(static_cast<u32>(t / cycle.run.value), std::max(cycle.loops, 1u) - 1) : 0;
                        cycle.in_phase = { std::min(t - static_cast<f32>(cycle.loop) * cycle.run.value, cycle.run.value) };
                        break;
                    case 4:
                    case 5:
                        cycle.phase = RidePhase::Stopping;
                        cycle.in_phase = { std::min(t, cycle.stop.value) };
                        break;
                    default:
                        cycle.loading = { t };
                        break;
                }
            }
            if (i < guests.size() && guests[i])
                cycle.room = *guests[i];
            std::optional<Coaster> stopping = coaster != nullptr ? std::optional(*coaster) : std::nullopt;
            // A circuit with more than one station: its trains set off from the first station and stop at each of
            // the others in turn, doors or not, as the game's do (opening wants doors at every station; a test run
            // stops at each all the same). Each station is the run of station track nearest its entrance.
            // shortcut: an open ride whose kind needs no doors at every station stops empty at one without them,
            // where the game's runs past; upgrade if such a tracked ride turns up.
            // An elevator's car stops at the station at the top of its tower the same way, on its way up.
            // shortcut: its car sets off from the station at the tower's foot, whichever the park numbers first; upgrade
            // if a park numbers the top one first.
            const bool up_and_down = stopping && stopping->shuttle == Shuttle::UpAndDown;
            if (stopping && (up_and_down || (stopping->shuttle == Shuttle::None && stopping->closed)) && stopping->points.size() == stopping->kinds.size())
            {
                struct Run
                {
                    std::optional<f32> end { }; ///< Along the track, where a train waits at its far end; none for one round the track's end
                    std::vector<glm::vec3> points { };
                };
                std::vector<Run> runs;
                const auto& kinds = stopping->kinds;
                for (usize k = 0; k < kinds.size(); ++k)
                {
                    if (kinds[k] != Stretch::Station)
                        continue;
                    if (k == 0 || kinds[k - 1] != Stretch::Station)
                        runs.emplace_back();
                    runs.back().points.push_back(stopping->points[k]);
                    if (k + 1 < kinds.size() && kinds[k + 1] != Stretch::Station)
                        runs.back().end = stopping->distance[k + 1];
                }
                // A run reaching the end of the track goes on round its start: into the run there, if one starts
                // there, or else it ends where the track does.
                if (!runs.empty() && !runs.back().end)
                {
                    if (runs.size() > 1 && kinds.front() == Stretch::Station && !up_and_down)
                    {
                        runs.front().points.insert(runs.front().points.begin(), runs.back().points.begin(), runs.back().points.end());
                        runs.pop_back();
                    }
                    else
                        runs.back().end = stopping->length();
                }
                std::erase_if(runs, [](const Run& run) { return !run.end; });
                // Before any doors are placed (a test of a newly laid track), trains set off from the first station
                // along the track, and stop at the others all the same.
                const auto first = runs.size() > 1 ? (ride.stations.empty() || up_and_down ? std::nullopt : nearest_platform(&world->paths, &ride.stations.front(), runs, &Run::points)).value_or(0) : std::optional<usize> { };
                if (first)
                {
                    const f32 start = up_and_down ? stopping->start : *runs[*first].end;
                    const f32 length = stopping->length();
                    std::vector<std::pair<f32, Stop>> others;
                    for (usize k = 0; k < runs.size(); ++k)
                        if (k != *first)
                            others.push_back({ std::fmod(*runs[k].end - start + length, length), Stop { .platform = runs[k].points } });
                    std::ranges::sort(others, { }, &std::pair<f32, Stop>::first);
                    // A station no path reaches yet is stopped at empty till one does (relink_attractions).
                    for (usize k = 1; k < ride.stations.size(); ++k)
                        if (const auto run = nearest_platform(&world->paths, &ride.stations[k], others, [](const auto& o) -> const auto& { return o.second.platform; }))
                            if (Stop& stop = others[*run].second; !stop.saved)
                            {
                                stop.saved = k;
                                stop.entrance_placed = ride.stations[k].entrance_spot.has_value();
                                stop.exit_placed = ride.stations[k].exit_spot.has_value();
                                if (auto station = ride_links(&world->paths, &ride.stations[k]))
                                {
                                    stop.entrance = station->entrance;
                                    stop.line = std::move(station->line);
                                    stop.exit = station->exit;
                                }
                            }
                    stopping->start = start;
                    stopping->at = start;
                    for (auto& [on, stop] : others)
                    {
                        stopping->stops.push_back(on);
                        cycle.stops.push_back(std::move(stop));
                    }
                }
            }
            if (!ride.stations.empty())
            {
                cycle.entrance_placed = ride.stations.front().entrance_spot.has_value();
                cycle.exit_placed = ride.stations.front().exit_spot.has_value();
            }
            // A train the park kept loading at a station has loaded there as long as it says, towards its waits.
            for (const save::model::Train& train : ride.trains)
                if (stopping && train.state == save::model::TrainState::Waiting && train.station)
                {
                    if (*train.station == 0)
                        cycle.loading = train.state_time;
                    else if (const auto stop = std::ranges::find(cycle.stops, std::optional<usize>(*train.station), &Stop::saved); stop != cycle.stops.end())
                        stop->loading = train.state_time;
                }
            r.emplace<CycleRide>(e, std::move(cycle));
            if (stopping)
            {
                r.emplace<Trains>(e, trains_of(&*stopping, &ride));
                ready_race(&r, e, &ride, RaceFrom::Save);
            }
            if (ride.base.time_since_crash)
                r.emplace<Wrecks>(e, Wrecks { .since = ride.base.time_since_crash });
            // A train the park kept crashed is off its track, its cars flying on, burning or gone as the park had each.
            // A pool slide's go out of sight instead (trains_of).
            if (stopping && !stopping->splash_out)
            {
                auto& fleet = r.get<Trains>(e);
                for (usize t = 0; t < ride.trains.size() && t < fleet.trains.size(); ++t)
                {
                    const std::vector<save::model::Car>& cars = ride.trains[t].cars;
                    if (std::ranges::none_of(cars, [](const save::model::Car& c) { return c.crash != save::model::CarCrash::None; }))
                        continue;
                    if (!r.all_of<Dice>(e))
                        r.emplace<Dice>(e, dice_for(world, e));
                    fleet.trains[t].crashed = true;
                    auto& wrecks = r.get_or_emplace<Wrecks>(e);
                    wrecks.trains.resize(fleet.trains.size());
                    std::vector<Wreck>& thrown = wrecks.trains[t] = thrown_cars(&fleet.trains[t], &r.get<Dice>(e).state, world->tumbling, &world->crashes);
                    for (usize k = 0; k < thrown.size() && k < cars.size(); ++k)
                    {
                        Wreck& w = thrown[k];
                        if (cars[k].crash == save::model::CarCrash::Gone)
                            w.state = WreckState::Gone;
                        if (!cars[k].wreck)
                            continue;
                        const save::model::Car::Wreck& kept = *cars[k].wreck;
                        const glm::vec3 at { kept.position[0], kept.position[1], kept.position[2] };
                        const glm::vec3 offset = at - w.at;
                        w.at = at;
                        w.velocity = { kept.velocity[0], kept.velocity[1], kept.velocity[2] };
                        w.spin = { kept.spin[0], kept.spin[1], kept.spin[2] };
                        w.landings = kept.landings;
                        // The time it has left, to blow up in the air or burn out, as the park counted it down.
                        w.flying = { std::max(world->crashes.flight_most.value - kept.left.value, 0.0f) };
                        w.burnt = { std::max(world->crashes.burns.value - kept.left.value, 0.0f) };
                        // shortcut: it keeps the turn it had on the track; upgrade if parks kept mid-crash turn up.
                        if (w.body)
                        {
                            for (physics::Point& point : w.body->points)
                            {
                                point.at += offset;
                                point.was += offset;
                            }
                            w.body->before.at += offset;
                            w.body->grace = { };
                            physics::set_moving(&*w.body, w.velocity, w.spin);
                        }
                        if (cars[k].crash == save::model::CarCrash::Burning)
                        {
                            w.state = WreckState::Burning;
                            w.velocity = { };
                            w.spin = { };
                        }
                    }
                }
            }
            r.emplace<Upkeep>(e, upkeep_of(&ride));
            if (r.get<Upkeep>(e).broken)
                r.get<Attraction>(e).open = false;
            // The game offers the settings to tracked rides only, but a flat ride goes by the ones it holds too.
            if (ride.kind == save::model::RideKind::Tracked || ride.kind == save::model::RideKind::Flat)
                r.emplace<Departure>(e, departure_of(&ride.options));
            added[i] = e;
        }
        return added;
    }

    void import_boats(SimWorld* world, const save::model::RideModel* rides, std::span<const entt::entity> added, std::span<const std::optional<rct3::park::track::TrackCourse>> courses, const save::model::TerrainGrid* grid, std::span<const save::model::WaterBody> water, const rct3::park::path::SolidTiles* solids)
    {
        auto& r = world->registry;
        bool any = false;
        for (usize i = 0; i < std::min({ rides->rides.size(), added.size(), courses.size() }); ++i)
        {
            const save::model::Ride& ride = rides->rides[i];
            const auto& course = courses[i];
            if ((ride.mode != save::model::OperatingMode::Boat && ride.mode != save::model::OperatingMode::WaterTransport) || !r.valid(added[i]) || r.all_of<Trains>(added[i]) || !course || course->points.empty() || ride.trains.empty())
                continue;
            any = true;
            const glm::vec3 leave = course->points.back();
            const glm::vec3 heading = rct3::park::track::course_direction(&*course, course->length());
            Boats boats { .dock = { .leave = { leave.x, leave.z }, .heading = { heading.x, heading.z }, .enter = { course->points.front().x, course->points.front().z } } };
            boats.roams = ride.mode == save::model::OperatingMode::Boat;
            if (ride.options.fixed_speed > units::Pace { })
                boats.top = ride.options.fixed_speed;
            boats.bumps = contains(ride.base.symbol, "bumperboat");
            for (const glm::vec3& stop : course->other_stations)
                boats.calls.emplace_back(stop.x, stop.z);
            boats.boats.resize(ride.trains.size());
            for (Boat& boat : boats.boats)
                boat.at = boats.dock.enter;
            // A ride given boats again keeps how its boats handle, all back at the dock.
            if (const auto* had = r.try_get<Boats>(added[i]))
                boats.handling = had->handling;
            // Loaded, those the park kept out on the water sail on from where it kept them, the way they were going,
            // for the marks they had still to pass. The ride is then under way: its boats at the dock have had their
            // turn, and its riders get off once those out are back.
            else if (auto* cycle = r.try_get<CycleRide>(added[i]))
            {
                f32 longest = 0;
                for (usize t = 0; t < ride.trains.size(); ++t)
                {
                    const auto& off = ride.trains[t].off_track;
                    if (!off)
                        continue;
                    Boat& boat = boats.boats[t];
                    const bool roaming = ride.trains[t].state == save::model::TrainState::Roaming && boats.roams;
                    boat.at = { off->position[0], off->position[2] };
                    const glm::vec3 turn { off->turn[0], off->turn[1], off->turn[2] };
                    const f32 angle = glm::length(turn);
                    const glm::vec3 way = angle > 1e-6f ? glm::vec3(glm::rotate(glm::mat4(1.0f), angle, turn / angle) * glm::vec4(0, 0, 1, 0)) : glm::vec3(0, 0, 1);
                    boat.heading = glm::length(glm::vec2(way.x, way.z)) > 0 ? glm::normalize(glm::vec2(way.x, way.z)) : glm::vec2 { 0, 1 };
                    boat.speed = ride.trains[t].speed;
                    boat.state = roaming ? Sailing::Out : Sailing::Home;
                    for (const auto& mark : off->marks)
                        boat.marks.emplace_back(mark[0], mark[2]);
                    boat.on_mark = off->on_mark;
                    boat.out = roaming ? ride.trains[t].state_time : units::Seconds { };
                    // Home in the end, to its own dock; one making for a dock goes on from the one its way back ends at.
                    std::vector<glm::vec2> calls = boats.roams ? std::vector<glm::vec2> { } : boats.calls;
                    calls.push_back(boats.dock.enter);
                    const glm::vec2 back_on { off->back_on[0], off->back_on[2] };
                    const auto nearest = std::ranges::min_element(calls, { }, [&](glm::vec2 c) { return glm::distance(c, back_on); });
                    boat.calls.assign(roaming ? calls.end() - 1 : nearest, calls.end());
                    boat.was = boat.at;
                    boat.was_heading = boat.heading;
                    longest = std::max(longest, boat.out.value);
                }
                if (std::ranges::any_of(boats.boats, [](const Boat& b) { return b.state != Sailing::Docked; }))
                {
                    cycle->phase = RidePhase::Running;
                    cycle->in_phase = { std::min(longest, cycle->run.value) };
                    boats.launched = boats.boats.size();
                }
            }
            r.emplace_or_replace<Boats>(added[i], std::move(boats));
        }
        if (any)
            boat_water(world, grid, water, solids);
    }

    void boat_water(SimWorld* world, const save::model::TerrainGrid* grid, std::span<const save::model::WaterBody> water, const rct3::park::path::SolidTiles* solids)
    {
        auto& r = world->registry;
        if (r.view<const Boats>().empty())
            return;
        // Each dock's own water stays open, whatever stands over it.
        WaterTiles tiles = water_tiles(grid, water, solids);
        const WaterTiles open = water_tiles(grid, water);
        for (const auto [_, boats] : r.view<const Boats>().each())
        {
            const glm::ivec2 dock = tiles.tile_of(boats.dock.enter);
            if (dock.x >= 0 && dock.y >= 0 && dock.x < tiles.cols && dock.y < tiles.rows)
                tiles.level[static_cast<usize>(dock.y) * static_cast<usize>(tiles.cols) + static_cast<usize>(dock.x)] = open.at(dock.x, dock.y);
        }
        r.ctx().insert_or_assign(std::move(tiles));
    }

    void link_stations(SimWorld* world, std::span<const entt::entity> added, std::span<const std::optional<rct3::park::track::TrackCourse>> courses, const save::model::TerrainGrid* grid)
    {
        if (grid->tile_size_x <= 0 || grid->tile_size_z <= 0)
            return;
        constexpr f32 kSameLevel = 0.5f; // Metres apart that still count as one level
        struct Tile
        {
            i32 col = 0;
            i32 row = 0;
            f32 up = 0;
        };
        // The tiles of each ride's stations, by the middle of each stretch of them.
        const usize count = std::min(added.size(), courses.size());
        std::vector<std::vector<Tile>> stations(count);
        auto& r = world->registry;
        for (usize i = 0; i < count; ++i)
        {
            const auto& course = courses[i];
            if (!r.valid(added[i]) || !course)
                continue;
            for (usize k = 0; k + 1 < course->kinds.size() && k + 1 < course->points.size(); ++k)
            {
                if (course->kinds[k] != rct3::park::track::CourseKind::Station)
                    continue;
                const glm::vec3 middle = (course->points[k] + course->points[k + 1]) / 2.0f;
                stations[i].push_back({ static_cast<i32>(std::floor((middle.x - grid->origin_x) / grid->tile_size_x)), static_cast<i32>(std::floor((middle.z - grid->origin_z) / grid->tile_size_z)), middle.y });
            }
        }
        for (usize i = 0; i < count; ++i)
            for (usize j = i + 1; j < count; ++j)
            {
                const bool beside = std::ranges::any_of(stations[i], [&](const Tile& a) { return std::ranges::any_of(stations[j], [&](const Tile& b) { return std::abs(a.col - b.col) + std::abs(a.row - b.row) == 1 && std::abs(a.up - b.up) < kSameLevel; }); });
                if (!beside)
                    continue;
                r.get_or_emplace<StationNeighbours>(added[i]).rides.push_back(added[j]);
                r.get_or_emplace<StationNeighbours>(added[j]).rides.push_back(added[i]);
            }
    }

    usize import_litter(SimWorld* world, const save::model::PeopleModel* people, f32 now)
    {
        usize added = 0;
        for (const save::model::Litter& l : people->litter)
        {
            // Dung is the animals' (import_dung).
            const auto at = l.state == save::model::LitterState::OnGround && l.type < save::model::kFirstDungType ? world->paths.nearest({ l.position.x, l.position.y, l.position.z }) : std::nullopt;
            if (!at)
                continue;
            const f32 age = std::max(now - l.create_time, 0.0f) * kSecondsPerHour / park::kCalendarUnitsPerHour;
            world->registry.emplace<Litter>(world->registry.create(), Litter { *at, l.type, age });
            ++added;
        }
        return added;
    }

    usize import_path_items(SimWorld* world, std::span<const save::model::PlacedObject> placed, std::span<const save::model::BinState> bins, std::span<const u64> benches, std::span<const save::model::SignState> signs)
    {
        std::unordered_map<u64, const save::model::PlacedObject*> objects;
        for (const save::model::PlacedObject& o : placed)
            objects.emplace(o.id, &o);
        auto& r = world->registry;
        usize added = 0;
        const auto add = [&](u64 object, PathItemKind kind) -> entt::entity {
            const auto found = objects.find(object);
            const entt::entity e = found == objects.end() ? entt::null : add_path_item(world, found->second, kind);
            added += e != entt::null ? 1 : 0;
            return e;
        };
        for (const save::model::BinState& b : bins)
            if (const entt::entity e = add(b.object_ref, PathItemKind::Bin); e != entt::null)
                r.replace<Bin>(e, Bin { b.capacity / kSavedBinPiece, std::round(b.contents / kSavedBinPiece) });
        for (const u64 bench : benches)
            add(bench, PathItemKind::Bench);
        for (const save::model::SignState& s : signs)
            if (const entt::entity e = add(s.object_ref, PathItemKind::Sign); e != entt::null && s.kind == 1)
                world->paths.set_no_entry(r.get<PathItem>(e).node, no_entry_side(objects.at(s.object_ref)), true);
        return added;
    }

    void set_wall(SimWorld* world, const rct3::park::EdgeWall* wall, bool standing)
    {
        if (standing)
            world->paths.add_wall(wall->tile.col, wall->tile.row, wall->side, wall->low, wall->high);
        else
            world->paths.remove_wall(wall->tile.col, wall->tile.row, wall->side, wall->low, wall->high);
    }

    entt::entity add_path_item(SimWorld* world, const save::model::PlacedObject* o, PathItemKind kind)
    {
        const PathNetwork& paths = world->paths;
        if (o->hidden)
            return entt::null;
        const glm::vec3 middle { paths.origin.x + (static_cast<f32>(o->col) + 0.5f) * paths.tile_size, static_cast<f32>(o->base_height.value_or(0)) * paths.level_height, paths.origin.y + (static_cast<f32>(o->row) + 0.5f) * paths.tile_size };
        // Sights and path features may stand on the grass beside the path guests come to them by.
        const auto at = breakable(kind) ? paths.nearest(middle) : path_by(&paths, o);
        if (!at)
            return entt::null;
        auto& r = world->registry;
        const entt::entity e = r.create();
        const glm::vec2 x = rct3::park::object::turned_x(rct3::park::ModelTurn::from(o->rotation));
        r.emplace<PathItem>(e, PathItem { .node = *at, .kind = kind, .object = o->id, .heading = math::atan2(x.x, x.y) });
        if (kind == PathItemKind::Bin)
            r.emplace<Bin>(e, Bin { kNewBinPieces, 0 });
        if (set_up(kind))
            r.emplace<ItemSetup>(e, ItemSetup { .name = numbered_item_name(&r, kind) });
        return e;
    }

    entt::entity add_flower_bed(SimWorld* world, const save::model::PlacedObject* o, f32 capacity, std::optional<f32> water)
    {
        const auto at = o->hidden ? std::nullopt : path_by(&world->paths, o);
        if (!at)
            return entt::null;
        const entt::entity e = world->registry.create();
        world->registry.emplace<FlowerBed>(e, FlowerBed { .node = *at, .object = o->id, .capacity = capacity, .water = water && *water >= 0 ? std::min(*water, capacity) : capacity });
        return e;
    }

    usize import_flower_beds(SimWorld* world, std::span<const save::model::PlacedObject> objects, std::span<const save::model::FlowerBedState> beds, const std::function<std::optional<f32>(const save::model::PlacedObject&)>& capacity_of)
    {
        usize added = 0;
        for (const save::model::PlacedObject& o : objects)
            if (const auto capacity = capacity_of(o))
            {
                const auto saved = std::ranges::find(beds, o.id, &save::model::FlowerBedState::object_ref);
                added += add_flower_bed(world, &o, *capacity, saved != beds.end() ? std::optional(saved->water) : std::nullopt) != entt::null ? 1 : 0;
            }
        return added;
    }

    std::vector<entt::entity> import_staff(SimWorld* world, const save::model::PeopleModel* people)
    {
        auto& r = world->registry;
        std::vector<entt::entity> out(people->staff.size(), entt::null);
        for (usize i = 0; i < people->staff.size(); ++i)
        {
            const save::model::Person& p = people->staff[i].person;
            const glm::vec3 position { p.position.x, p.position.y, p.position.z };
            const StaffRole role = staff::staff_role(people->staff[i].kind);
            // A vendor stays in their booth, a keeper in their enclosure (import_animal_houses gives them their work), a
            // lifeguard in their chair, where the park left them. A lifeguard comes and goes with their chair.
            const bool walks = staff::walks_paths(role);
            if (const auto* guard = std::get_if<save::model::LifeGuardWork>(&people->staff[i].work); guard != nullptr && guard->chair.is_none())
                continue;
            auto at = world->paths.nearest(position);
            if (!at || world->paths.nodes()[at->value].queue)
                at = walkway_near(&world->paths, position);
            if (!at && walks)
                continue;
            const entt::entity e = r.create();
            const save::model::Staff& saved = people->staff[i];
            Staff staff { .role = role, .tasks = saved.task_flags, .training = std::clamp(saved.training, 0, staff::kMostTraining), .warnings = saved.warnings, .happiness = { std::clamp(saved.happiness, 0.0f, 1.0f) }, .laziness = { std::clamp(saved.laziness, 0.0f, 1.0f) } };
            staff::set_wage_level(&staff, saved.wage_level);
            staff::take_saved_work(&staff, &saved);
            r.emplace<Staff>(e, staff);
            // A mechanic keeps the rides on their list, the one they were going to first; one they were to inspect
            // is due its inspection.
            if (const auto* work = std::get_if<save::model::MechanicWork>(&saved.work))
            {
                staff::Jobs jobs;
                for (const save::model::MechanicJob& job : work->jobs)
                    for (const auto [ride, attraction, upkeep] : r.view<const Attraction, Upkeep>().each())
                        if (job.attraction && attraction.saved == job.attraction.id && !std::ranges::contains(jobs.rides, ride))
                        {
                            upkeep.called = upkeep.called || (!upkeep.broken && (job.tasks & kInspectRidesTask) != 0);
                            jobs.rides.push_back(ride);
                        }
                if (!jobs.rides.empty())
                    r.emplace<staff::Jobs>(e, std::move(jobs));
            }
            // The inspector goes on with their rounds: the next task after the one in hand, and not back yet to the
            // attractions they looked at lately.
            if (const auto* rounds = std::get_if<save::model::InspectorWork>(&saved.work))
            {
                staff::Rounds kept { .task = static_cast<u8>(std::clamp(rounds->task, 0, 8) % 8), .gap = rounds->task_gap };
                for (const save::model::PeopleRef& seen : rounds->evaluated)
                    for (const auto [a, attraction] : r.view<const Attraction>().each())
                        if (seen && attraction.saved == seen.id && !std::ranges::contains(kept.seen, a, &staff::Rounds::Seen::what))
                            // shortcut: seen as the park loads, since the save keeps only a short countdown; keep that
                            // countdown if loaded inspectors come back too soon.
                            kept.seen.push_back({ .what = a });
                r.emplace<staff::Rounds>(e, std::move(kept));
            }
            if (const auto tiles = save::model::patrol_tiles(&saved.patrol); !tiles)
                logging::logger("simulation").warning("{} {}: patrol area left out, {}", save::model::to_string(saved.kind), p.name, save::model::to_string(tiles.error()));
            else if (!tiles->empty())
                r.emplace<staff::Patrol>(e, staff::Patrol { .tiles = *tiles | std::views::transform([](save::model::PatrolTile t) { return glm::ivec2(t.col, t.row); }) | std::ranges::to<std::vector>() });
            r.emplace<Pose>(e, position, units::Radians { -p.heading.value }, position, units::Radians { -p.heading.value }); // The original turns the other way
            if (walks)
                start_walking(world, e, *at);
            // An inspector the park left swimming, looking a pool complex over: in it still, a swimmer till their
            // time there is up, then back to their rounds by its changing room.
            if (const auto door = walks && role == StaffRole::Inspector && p.state == save::model::PersonState::Swimming ? pool_door_at(world, position) : std::nullopt)
            {
                const SwimPool& pool = r.get<SwimPool>(r.get<PoolDoor>(*door).pool);
                r.emplace<Needs>(e);
                r.emplace<Mood>(e);
                r.emplace<Wallet>(e);
                r.get_or_emplace<staff::Rounds>(e).seen.push_back({ .what = *door });
                r.get<Errand>(e) = { .kind = ErrandKind::Swimming, .target = *door };
                const units::Seconds left = saved.time_in_pool ? units::Seconds { std::max(saved.time_in_pool->value, 0.0f) } : kTuning.pools.stay;
                r.emplace<Swimmer>(e, Swimmer { .changed = true, .left = left, .goal = position, .in_water = saved_in_water(&pool, position, world->paths.tile_size) });
                auto& pose = r.get<Pose>(e);
                pose.position = pose.was = position;
            }
            out[i] = e;
        }
        return out;
    }

    entt::entity add_vendor(SimWorld* world, glm::vec3 at)
    {
        auto& r = world->registry;
        const entt::entity e = r.create();
        Staff staff { .role = StaffRole::Vendor };
        staff::set_wage_level(&staff, staff.wage_level);
        r.emplace<Staff>(e, staff);
        r.emplace<Pose>(e, Pose { .position = at, .was = at });
        return e;
    }

    entt::entity add_lifeguard(SimWorld* world, glm::vec3 at, units::Radians heading)
    {
        auto& r = world->registry;
        const entt::entity e = r.create();
        Staff staff { .role = StaffRole::Other };
        staff::set_wage_level(&staff, staff.wage_level);
        r.emplace<Staff>(e, staff);
        r.emplace<Pose>(e, Pose { .position = at, .heading = heading, .was = at, .was_heading = heading });
        return e;
    }

    entt::entity add_staff(SimWorld* world, StaffRole role, NodeId at)
    {
        const entt::entity e = world->registry.create();
        // An inspector's mood never changes; saved ones are all half content.
        Staff staff { .role = role, .happiness = { role == StaffRole::Inspector ? 0.5f : 1.0f } };
        staff::set_wage_level(&staff, staff.wage_level);
        world->registry.emplace<Staff>(e, staff);
        start_walking(world, e, at);
        return e;
    }

    Departure departure_of(const save::model::OperatingOptions* options)
    {
        const bool listed = options->wait_for_load >= 0 && options->wait_for_load <= static_cast<i32>(LoadWait::Any);
        const auto wait_of = [](std::optional<i32> seconds) { return seconds.transform([](i32 s) { return units::Seconds { static_cast<f32>(s) }; }); };
        return { .wait_for = listed ? static_cast<LoadWait>(options->wait_for_load) : LoadWait::Any, .min_wait = wait_of(options->min_wait), .max_wait = wait_of(options->max_wait), .leave_on_arrival = options->leave_if_other_train_enters_station, .sync = options->sync_trains };
    }

    usize board_saved_riders(SimWorld* world, const save::model::PeopleModel* people, std::span<const entt::entity> guests, const save::model::RideModel* saved, std::span<const entt::entity> rides)
    {
        auto& r = world->registry;
        std::unordered_map<save::model::ObjectId, entt::entity> ride_of;
        // Not a ride run with no doors on the paths, as its riders would have nowhere to get off, but for a pool
        // slide, whose riders swim on in the pool it ends in or lets them off into.
        const auto slide_room = [&](entt::entity ride) -> std::optional<entt::entity> {
            const auto* fleet = r.try_get<Trains>(ride);
            if (fleet == nullptr || fleet->trains.empty() || (!fleet->trains.front().splash_out && fleet->trains.front().drop_offs.empty()))
                return std::nullopt;
            const auto pool = pool_ride_pool(world, ride);
            for (const auto [door, d] : r.view<const PoolDoor>().each())
                if (pool && d.pool == *pool)
                    return door;
            return std::nullopt;
        };
        // The train each tracked ride's riders sat in, by their seat.
        std::unordered_map<save::model::ObjectId, usize> train_of;
        for (usize i = 0; i < saved->rides.size() && i < rides.size(); ++i)
        {
            const save::model::Ride& ride = saved->rides[i];
            if (rides[i] != entt::null && (r.get<Attraction>(rides[i]).entrance || slide_room(rides[i]) || r.all_of<River>(rides[i])))
                ride_of.emplace(ride.base.id, rides[i]);
            for (const save::model::Ride::Rider& rider : ride.riders)
                if (rider.seat >= 0 && std::cmp_less(rider.seat, ride.seats.size()) && ride.seats[static_cast<usize>(rider.seat)].train >= 0)
                    train_of.emplace(rider.guest, static_cast<usize>(ride.seats[static_cast<usize>(rider.seat)].train));
        }
        usize seated = 0;
        for (usize i = 0; i < people->guests.size() && i < guests.size(); ++i)
        {
            const save::model::Person& p = people->guests[i].person;
            const auto ride = ride_of.find(p.state_target.id);
            const entt::entity e = guests[i];
            if (e == entt::null || p.state != save::model::PersonState::OnRide || ride == ride_of.end())
                continue;
            auto& cycle = r.get<CycleRide>(ride->second);
            // On a lazy river, at the nearest of its course to where the park kept them, in their ring; they swim on
            // in the complex they get off in.
            // shortcut: the room they swim on from till then is the nearest, upgrade when the save's own is read.
            if (const auto* river = r.try_get<River>(ride->second); river != nullptr && r.all_of<Pose, Dice>(e))
            {
                const glm::vec3 at { p.position.x, p.position.y, p.position.z };
                const auto& points = river->course.points;
                std::optional<entt::entity> room;
                f32 closest = std::numeric_limits<f32>::max();
                for (const entt::entity door : r.view<const PoolDoor>())
                    if (const f32 d = glm::distance(r.get<PoolDoor>(door).poolside, at); d < closest)
                    {
                        closest = d;
                        room = door;
                    }
                if (points.empty() || !room)
                    continue;
                const auto near = std::ranges::min_element(points, { }, [&](const glm::vec3& q) { return glm::distance(q, at); });
                auto& dice = r.get<Dice>(e).state;
                const auto& tuning = kTuning.rivers;
                const f32 length = river->course.length();
                r.emplace_or_replace<Floating>(
                    e, Floating { .river = ride->second, .along = river->course.distance[static_cast<usize>(near - points.begin())], .stay = static_cast<f32>(random::between(&dice, tuning.least_stay, tuning.most_stay)) * length, .lane = static_cast<f32>(random::between(&dice, -1.0, 1.0)), .spin = { static_cast<f32>(random::between(&dice, -tuning.spin.value, tuning.spin.value)) }, .paddle = { static_cast<f32>(random::between(&dice, tuning.least_paddle.value, tuning.most_paddle.value)) } });
                r.emplace_or_replace<Swimmer>(e, Swimmer { .changed = true, .left = kTuning.pools.stay, .in_water = true, .room = *room });
                r.get<Errand>(e) = { ErrandKind::Riding, ride->second, 0 };
                cycle.riders.push_back(e);
                ++seated;
                continue;
            }
            // Off the ride they get off where its riders do; off a slide, in their swimwear, into its pool.
            const auto room = slide_room(ride->second);
            const std::optional<NodeId> off = cycle.exit.or_else([&] { return r.get<Attraction>(ride->second).entrance; });
            if (!r.all_of<Stride>(e) && !off)
                continue;
            if (!r.all_of<Stride>(e))
                start_walking(world, e, *off);
            std::vector<entt::entity>* riders = nullptr;
            if (auto* fleet = r.try_get<Trains>(ride->second))
            {
                // The train they sat in; one whose seat the park did not keep, a running train with room first, as
                // most riders the park kept are out on the track.
                if (const auto sat = train_of.find(p.id); sat != train_of.end() && sat->second < fleet->trains.size() && fleet->riders[sat->second].size() < cycle.capacity)
                    riders = &fleet->riders[sat->second];
                for (i32 pass = 0; pass < 2 && riders == nullptr; ++pass)
                    for (usize t = 0; t < fleet->trains.size() && riders == nullptr; ++t)
                        if (fleet->riders[t].size() < cycle.capacity && (pass == 1 || fleet->trains[t].running))
                        {
                            riders = &fleet->riders[t];
                            fleet->trains[t].running = true;
                        }
            }
            else if (cycle.riders.size() < cycle.capacity)
                riders = &cycle.riders; // Where the ride is in its cycle came with it (import_rides)
            if (riders == nullptr)
                continue;
            riders->push_back(e);
            r.get<Errand>(e) = { ErrandKind::Riding, ride->second, 0 };
            if (room)
                r.emplace_or_replace<Swimmer>(e, Swimmer { .changed = true, .left = kTuning.pools.stay, .room = *room });
            ++seated;
        }
        return seated;
    }

    usize keep_saved_queue_order(SimWorld* world, const save::model::PeopleModel* people, std::span<const entt::entity> guests, const save::model::RideModel* saved, std::span<const entt::entity> rides)
    {
        auto& r = world->registry;
        std::unordered_map<entt::entity, save::model::ObjectId> saved_as;
        for (usize i = 0; i < people->guests.size() && i < guests.size(); ++i)
            saved_as.emplace(guests[i], people->guests[i].person.id);
        usize kept = 0;
        for (usize i = 0; i < saved->rides.size() && i < rides.size(); ++i)
        {
            auto* cycle = rides[i] != entt::null ? r.try_get<CycleRide>(rides[i]) : nullptr;
            if (cycle == nullptr)
                continue;
            const auto& stations = saved->rides[i].stations;
            for (usize station = 0; station <= cycle->stops.size(); ++station)
            {
                // The first station's line is the ride's own; each other keeps its place among the saved stations.
                const std::optional<usize> at = station == 0 ? std::optional<usize> { 0 } : cycle->stops[station - 1].saved;
                if (!at || *at >= stations.size())
                    continue;
                std::vector<entt::entity>& queue = station == 0 ? cycle->queue : cycle->stops[station - 1].queue;
                const std::vector<save::model::ObjectId>& order = stations[*at].queue;
                // Those the park listed go in its order, ahead of any it did not; each takes the next place in the
                // line from the front, so no one stands ahead of the guest before them.
                const auto place = [&](entt::entity g) {
                    const auto id = saved_as.find(g);
                    return id != saved_as.end() ? static_cast<usize>(std::ranges::find(order, id->second) - order.begin()) : order.size();
                };
                std::vector<f32> along;
                for (const entt::entity g : queue)
                    along.push_back(r.get<Stride>(g).along.value);
                std::ranges::sort(along);
                std::ranges::stable_sort(queue, { }, place);
                for (usize k = 0; k < queue.size(); ++k)
                {
                    r.get<Stride>(queue[k]).along.value = along[k];
                    kept += place(queue[k]) < order.size() ? 1 : 0;
                }
            }
        }
        return kept;
    }

    usize resume_saved_swimmers(SimWorld* world, const save::model::PeopleModel* people, std::span<const entt::entity> guests)
    {
        auto& r = world->registry;
        const f32 half = world->paths.tile_size / 2;
        usize resumed = 0;
        for (usize i = 0; i < people->guests.size() && i < guests.size(); ++i)
        {
            const save::model::Guest& saved = people->guests[i];
            const save::model::PersonState state = saved.person.state;
            const entt::entity e = guests[i];
            if (e == entt::null || (state != save::model::PersonState::Swimming && state != save::model::PersonState::Jacuzzi && state != save::model::PersonState::HighDive))
                continue;
            const glm::vec3 at { saved.person.position.x, saved.person.position.y, saved.person.position.z };
            const auto within = [&](const glm::vec3& w) { return std::abs(at.x - w.x) <= half && std::abs(at.z - w.z) <= half; };
            for (const auto [door, pool_door] : r.view<const PoolDoor>().each())
            {
                const auto* pool = r.valid(pool_door.pool) ? r.try_get<SwimPool>(pool_door.pool) : nullptr;
                if (pool == nullptr || (std::ranges::none_of(pool->water, within) && std::ranges::none_of(pool->paved, within) && std::ranges::none_of(pool->spa, within)))
                    continue;
                r.get<Errand>(e) = { .kind = ErrandKind::Swimming, .target = door };
                const units::Seconds left = saved.time_in_pool ? units::Seconds { std::max(saved.time_in_pool->value, 0.0f) } : kTuning.pools.stay;
                r.emplace_or_replace<Swimmer>(e, Swimmer { .changed = true, .left = left, .goal = at, .in_water = saved_in_water(pool, at, world->paths.tile_size) || std::ranges::any_of(pool->spa, within), .to_spa = state == save::model::PersonState::Jacuzzi, .idle = state == save::model::PersonState::Jacuzzi ? kTuning.pools.shortest_spa : units::Seconds { } });
                auto& pose = r.get<Pose>(e);
                pose.position = pose.was = at;
                ++resumed;
                break;
            }
        }
        return resumed;
    }

    usize resume_saved_uses(SimWorld* world, const save::model::PeopleModel* people, std::span<const entt::entity> guests, std::span<const entt::entity> staff, std::span<const save::model::UsePoint> points, const rct3::park::CarriedKinds* kinds, std::span<const u64> displays)
    {
        auto& r = world->registry;
        using save::model::GuestState;
        // The path item each saved use point stands as.
        std::unordered_map<u64, entt::entity> item_of;
        for (const auto [e, item] : r.view<const PathItem>().each())
            if (item.object != 0)
                item_of.emplace(item.object, e);
        std::unordered_map<u64, entt::entity> point_item;
        for (const save::model::UsePoint& p : points)
            if (const auto found = item_of.find(p.object_ref); found != item_of.end())
                point_item.emplace(p.id, found->second);
        std::unordered_map<save::model::PeopleObjectId, const save::model::CarriedItem*> items;
        for (const save::model::CarriedItem& c : people->carried_items)
            items.emplace(c.id, &c);
        std::unordered_map<save::model::PeopleObjectId, const save::model::ItemHolder*> holders;
        for (const save::model::ItemHolder& h : people->holders)
            holders.emplace(h.owner.id, &h);
        const auto empty = [&](const save::model::CarriedItem& c) { return std::ranges::any_of(kinds->items, [&](const rct3::park::CarriedKind& k) { return k.empty && k.symbol == c.kind_symbol; }); };
        const auto map = [&](const save::model::CarriedItem& c) { return std::ranges::any_of(kinds->items, [&](const rct3::park::CarriedKind& k) { return k.map && k.symbol == c.kind_symbol; }); };

        usize resumed = 0;
        for (usize i = 0; i < people->guests.size() && i < guests.size(); ++i)
        {
            const save::model::Guest& saved = people->guests[i];
            const entt::entity g = guests[i];
            if (g == entt::null)
                continue;
            // Their passport's stamps, by the posts that stamped it, and whether they were given the gift.
            if (!saved.passport_stamps.empty() || saved.got_gift)
            {
                Passport& passport = r.get_or_emplace<Passport>(g);
                passport.gift = saved.got_gift;
                for (const save::model::PassportStamp& s : saved.passport_stamps)
                {
                    const auto point = std::ranges::find(points, s.post.id, &save::model::UsePoint::id);
                    passport.stamps.push_back({ .post = point != points.end() ? point->object_ref : 0, .colour = s.colour, .at = { s.x, s.y } });
                }
            }
            // On foot, alone or with their party; not put back on a ride or in a pool.
            if (!r.all_of<Errand, Stride, Pose>(g) || !std::ranges::contains(std::array { ErrandKind::Wandering, ErrandKind::Following, ErrandKind::Waiting }, r.get<Errand>(g).kind))
                continue;

            // ---- 1. What they carry: food or a drink in hand, or an empty, and empties in their pockets; a map anywhere; an umbrella ----
            if (const auto holder = holders.find(saved.person.id); holder != holders.end() && !r.all_of<Carried>(g))
            {
                const auto item = [&](const save::model::PeopleRef& ref) -> const save::model::CarriedItem* {
                    const auto found = ref ? items.find(ref.id) : items.end();
                    return found != items.end() ? found->second : nullptr;
                };
                const save::model::ItemHolder& h = *holder->second;
                if (std::ranges::any_of(std::array { &h.left_hand, &h.right_hand, &h.left_pocket, &h.right_pocket, &h.head }, [&](const save::model::PeopleRef* slot) { return item(*slot) != nullptr && map(*item(*slot)); }) || std::ranges::any_of(h.slotless, [&](const save::model::PeopleRef& slot) { return item(slot) != nullptr && map(*item(slot)); }))
                    r.emplace_or_replace<ParkMap>(g);
                if (item(h.umbrella) != nullptr)
                    r.emplace_or_replace<Umbrella>(g);
                std::optional<Carried> carried;
                for (const save::model::PeopleRef* hand : { &holder->second->left_hand, &holder->second->right_hand })
                {
                    const save::model::CarriedItem* c = item(*hand);
                    if (c == nullptr || carried)
                        continue;
                    // shortcut: it is not drawn in hand, having no stall to look like; upgrade when held items are
                    // drawn by their kind.
                    if (c->food > 0 || c->drink > 0)
                    {
                        const bool food = c->food > 0;
                        // What is left of it in bites, from how far they were through it.
                        const auto bites = static_cast<u8>(std::max(1L, std::lround(kTuning.eating.bites * (1 - std::clamp(saved.consuming_amount, 0.0f, 1.0f)))));
                        carried = Carried { .kind = u8 { !food }, .food = food, .bites = bites, .fill = { (food ? c->food : c->drink) / static_cast<f32>(kTuning.eating.bites) } };
                    }
                    else if (empty(*c))
                        carried = Carried { .bites = 0 };
                }
                u8 pocketed = 0;
                for (const save::model::PeopleRef* pocket : { &holder->second->left_pocket, &holder->second->right_pocket })
                    if (const save::model::CarriedItem* c = item(*pocket); c != nullptr && empty(*c))
                        ++pocketed;
                if (!carried && pocketed > 0)
                    carried = Carried { .bites = 0, .held = false };
                if (carried)
                {
                    carried->pocketed = std::min(pocketed, Carried::kPockets);
                    r.emplace<Carried>(g, *carried);
                }
            }

            // ---- 2. What they were using ----
            const auto state = static_cast<i32>(saved.person.state);
            const auto point = point_item.find(saved.person.state_target.id);
            const entt::entity at = point != point_item.end() ? point->second : entt::null;
            if (state == std::to_underlying(GuestState::HeadingForBench) && at != entt::null && r.get<PathItem>(at).kind == PathItemKind::Bench)
            {
                // The seat the park kept them on, else the first free one; one getting up when saved (state 3) sits down
                // again only to rise.
                const PathItem& bench = r.get<PathItem>(at);
                const auto taken = [&](i32 seat) { return std::ranges::any_of(r.view<const Linger>().each(), [&](const auto& other) { return std::get<1>(other).bench == at && std::get<1>(other).seat == seat; }); };
                std::optional<u8> seat = saved.person.attraction_spot.and_then([&](i32 kept) { return kept < bench.seats && !taken(kept) ? std::optional(static_cast<u8>(kept)) : std::nullopt; });
                for (u8 free = 0; free < bench.seats && !seat; ++free)
                    if (!taken(free))
                        seat = free;
                if (seat)
                {
                    const bool rising = saved.person.sub_state == 3;
                    r.emplace<Linger>(g, Linger { .at = PathItemKind::Bench, .left = rising ? units::Seconds { } : world->moods.sit, .bench = at, .seat = *seat, .rising = rising });
                    ++resumed;
                }
            }
            else if (state == std::to_underlying(GuestState::HeadingForBin) && at != entt::null && r.all_of<Bin>(at) && r.all_of<Carried>(g))
            {
                // At their bin or nearly there: what they carried over goes in, as far as it has room.
                if (Carried& rubbish = r.get<Carried>(g); (rubbish.held && rubbish.bites == 0) || rubbish.pocketed > 0)
                {
                    bin_empties(&r, g, &rubbish, at);
                    ++resumed;
                }
            }
            else if (state == std::to_underlying(GuestState::AdmiringView) && at != entt::null)
            {
                const PathItemKind kind = r.get<PathItem>(at).kind;
                const bool cannon = kind == PathItemKind::WaterCannon;
                if ((cannon || kind == PathItemKind::PhotoSpot || kind == PathItemKind::Sight) && !(cannon && std::ranges::any_of(r.view<const Linger>().each(), [&](const auto& other) { return std::get<1>(other).bench == at; })))
                {
                    r.emplace<Linger>(g, Linger { .at = kind, .left = cannon ? kTuning.surroundings.firing : kTuning.facilities.watch, .bench = at });
                    ++resumed;
                }
            }
            else if (state == std::to_underlying(GuestState::WatchingEntertainer))
            {
                // The entertainer they watched puts their show on again, for them among others.
                const auto found = std::ranges::find_if(people->staff, [&](const save::model::Staff& s) { return s.person.id == saved.person.state_target.id; });
                const auto place = static_cast<usize>(found - people->staff.begin());
                const entt::entity star = place < staff.size() ? staff[place] : entt::null;
                if (star == entt::null || !r.all_of<Staff, Pose, Dice>(star) || r.get<Staff>(star).role != StaffRole::Entertainer)
                    continue;
                if (Show& show = r.get_or_emplace<Show>(star); show.moves.empty())
                {
                    Staff& s = r.get<Staff>(star);
                    show.poor = poor_show(&s);
                    show.moves = show_moves(show_quality(&s), show.poor, &r.get<Dice>(star).state);
                    show.into = { };
                    s.busy.value = std::max(s.busy.value, kTickSeconds);
                }
                const glm::vec3 off = r.get<Pose>(g).position - r.get<Pose>(star).position;
                r.emplace<Watching>(g, Watching { .star = star, .angle = { math::atan2(off.x, off.z) } });
                ++resumed;
            }
            else if (state == std::to_underlying(GuestState::WatchingFireworks))
            {
                // Watching their display on with what they have seen of it; one not playing lets them down.
                FireworkWatcher watcher { .display = static_cast<u32>(std::ranges::find(displays, saved.person.state_target.id) - displays.begin()) };
                for (usize sight = 0; sight < watcher.seen.size(); ++sight)
                    watcher.seen[sight] = static_cast<u16>(std::clamp(saved.shots_seen[sight], 0, 0xffff));
                r.emplace<Linger>(g, Linger { .at = PathItemKind::Sight, .left = kWatchAtMost });
                r.emplace<FireworkWatcher>(g, watcher);
                ++resumed;
            }
        }
        return resumed;
    }

    std::vector<const rct3::park::CarriedKind*> passport_gifts(const rct3::park::CarriedKinds* kinds)
    {
        std::vector<const rct3::park::CarriedKind*> gifts;
        for (const rct3::park::CarriedKind& k : kinds->items)
            if (keepsake(&k))
                gifts.push_back(&k);
        return gifts;
    }

    void set_passport_gift(PassportRules* rules, std::string_view symbol, const rct3::park::CarriedKinds* kinds)
    {
        const auto kind = std::ranges::find(kinds->items, symbol, &rct3::park::CarriedKind::symbol);
        rules->gift = symbol;
        rules->gift_cost = { kind != kinds->items.end() ? kind->cost : 0 };
    }

    void import_passport_rules(SimWorld* world, const save::model::PeopleModel* people, std::span<const save::model::UsePoint> points, const rct3::park::CarriedKinds* kinds)
    {
        auto& r = world->registry;
        for (const auto [item, placed] : r.view<const PathItem>().each())
            if (const auto point = std::ranges::find(points, placed.object, &save::model::UsePoint::object_ref); point != points.end() && point->stamp_colour)
                r.emplace_or_replace<StampColour>(item, *point->stamp_colour);
        PassportRules rules { .stamps_for_gift = kTuning.surroundings.stamps_for_gift };
        if (people->passport && people->passport->stamps_for_gift > 0)
        {
            const auto gift = std::ranges::find(people->carried_items, people->passport->gift.id, &save::model::CarriedItem::id);
            rules.stamps_for_gift = static_cast<u32>(people->passport->stamps_for_gift);
            set_passport_gift(&rules, gift != people->carried_items.end() ? std::string_view(gift->kind_symbol) : std::string_view { }, kinds);
        }
        else if (const auto gifts = passport_gifts(kinds); !gifts.empty())
            set_passport_gift(&rules, std::ranges::min(gifts, { }, [](const rct3::park::CarriedKind* k) { return std::pair { k->cost, k->symbol }; })->symbol, kinds);
        r.ctx().insert_or_assign(std::move(rules));
    }

    usize start_guests(SimWorld* world)
    {
        auto& r = world->registry;
        const auto view = r.view<const Pose, const Visitor>();
        auto guests = view | std::ranges::to<std::vector<entt::entity>>();
        std::ranges::sort(guests);
        // Each queue tile of a ride's lines, by node: the ride and how far the tile is from the front, and the
        // station's line it is on.
        std::unordered_map<NodeId, std::pair<entt::entity, usize>> lines;
        std::unordered_map<NodeId, u8> stations;
        const auto ride_view = r.view<const CycleRide>();
        for (const entt::entity e : ride_view)
        {
            const auto& cycle = r.get<CycleRide>(e);
            for (usize station = 0; station <= cycle.stops.size(); ++station)
            {
                const auto& line = station == 0 ? cycle.line : cycle.stops[station - 1].line;
                for (usize k = 0; k < line.size(); ++k)
                    if (lines.emplace(line[k], std::pair { e, k }).second)
                        stations.emplace(line[k], static_cast<u8>(station));
            }
        }
        std::vector<std::pair<usize, entt::entity>> waiting; // By tile from the front, then guest
        usize started = 0;
        for (const entt::entity e : guests)
        {
            const glm::vec3 position = r.get<Pose>(e).position;
            auto at = world->paths.nearest(position);
            if (!at || (world->paths.nodes()[at->value].queue && !lines.contains(*at)))
                at = walkway_near(&world->paths, position);
            if (!at)
                continue;
            const auto on = lines.find(*at);
            if (on == lines.end())
                start_walking(world, e, *at);
            else
            {
                start_walking(world, e, *at);
                auto& stride = r.get<Stride>(e);
                stride.along.value = static_cast<f32>(on->second.second);
                // Off back where they got on: not every station of the ride need have a way out.
                r.get<Errand>(e) = { .kind = ErrandKind::Queueing, .target = on->second.first, .station = stations.at(*at), .off = stations.at(*at) };
                waiting.emplace_back(on->second.second, e);
            }
            ++started;
        }
        // Those nearer the front were there first.
        std::ranges::stable_sort(waiting, { }, &std::pair<usize, entt::entity>::first);
        for (const auto& [_, e] : waiting)
        {
            const Errand& errand = r.get<Errand>(e);
            auto& cycle = r.get<CycleRide>(errand.target);
            (errand.station == 0 ? cycle.queue : cycle.stops[errand.station - 1].queue).push_back(e);
        }
        return started;
    }

} // namespace rct3::simulation
