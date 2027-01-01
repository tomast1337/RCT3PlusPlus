// SPDX-License-Identifier: GPL-3.0-or-later
//
// Brings the footpaths and stalls of an original save into the simulation, and sets the imported guests
// walking on those paths. Paths laid or taken away later come in and go the same way, as they change: walkers
// whose way crossed a tile taken away think again, and rides and stalls find their entrances and queue lines
// again.
#pragma once

#include "core/empty.hpp"
#include "core/types.hpp"
#include "park/carried_goods.hpp"
#include "park/edge_walls.hpp"
#include "park/object/models.hpp"
#include "park/overhead.hpp"
#include "park/pools/pools.hpp"
#include "park/track/course.hpp"
#include "save/model/park.hpp"
#include "save/model/people.hpp"
#include "save/model/rides.hpp"
#include "save/model/world.hpp"
#include "simulation/coaster.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/rides.hpp"
#include "simulation/sim_world.hpp"
#include "simulation/stalls.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace rct3::simulation
{

    /// Adds a node for every ground, raised and queue path tile of `paths`, laid on `grid`.
    void import_paths(SimWorld* world, std::span<const save::model::PathTile> paths, const save::model::TerrainGrid* grid);

    /// Adds the node of path tile `path`, laid on `grid`, and joins it to the paths beside it; for a node already
    /// there, takes the queue line the tile is in now. Call after import_paths, which sets the network's
    /// measures.
    std::optional<NodeId> add_path(SimWorld* world, const save::model::PathTile* path, const save::model::TerrainGrid* grid);

    /// Takes the node of path tile `path` away. Whoever stood on it moves to another path on its tile, if any;
    /// whoever was walking onto it or meant to cross it stops at the tile they came from and thinks again;
    /// litter on it goes with it.
    void remove_path(SimWorld* world, const save::model::PathTile* path, const save::model::TerrainGrid* grid);

    /// The ground of tiles `first` to `last` went from `was` to `grid`: the paths laid on it there follow it, and so
    /// do the people on them and keepers on the ground; guests reel a moment as it moves under their feet, and
    /// those on foot whose ground grew steeper than tuning::Slides::steep slide down it (slide).
    void follow_ground(SimWorld* world, std::span<const save::model::PathTile> paths, const save::model::TerrainGrid* was, const save::model::TerrainGrid* grid, save::model::Tile first, save::model::Tile last);

    /// Has each imported ride, stall and facility of `rides` find its entrance on the paths again, and each ride its
    /// queue line and exit at each of its stations, after paths changed or its doors moved. A station with guests
    /// in its queue keeps its entrance and line until the queue empties; its exit follows at once.
    /// Returns how many changed.
    usize relink_attractions(SimWorld* world, const save::model::RideModel* rides);

    /// Brings the pools of `pools` into the simulation, or brings them up to date after they or the paths
    /// changed: each complex (squares that meet side to side) the spots its swimmers go to, each changing room
    /// an attraction at the path tile before its door, at its complex's ticket price, open as it is. A room
    /// that still stands keeps its swimmers; those of a room gone come out at its door. `scenery` are extras the park
    /// placed as scenery, used as those of `pools` are. Call after import_paths.
    void import_pools(SimWorld* world, const rct3::park::pools::PoolMap* pools, std::span<const rct3::park::pools::PoolExtra> scenery = { });
    /// Adds a shop for every stall of `rides` that sells a drink or food and has a path on the tile in front of
    /// it, near its height; a path beside it does not count. Returns how many were added. Its wares take the extras `kinds` says their items can, where the stall puts them on.
    /// Call after import_paths.
    usize import_stalls(SimWorld* world, const save::model::RideModel* rides, const rct3::park::CarriedKinds* kinds = &core::kEmpty<rct3::park::CarriedKinds>);
    /// Has the shop of `stall`, when it runs, sell what its menu now sells first, at that item's price, with
    /// its extras as import_stalls puts them on.
    void restock(SimWorld* world, const save::model::Stall* stall, const rct3::park::CarriedKinds* kinds = &core::kEmpty<rct3::park::CarriedKinds>);

    /// How many a ride carries at once and how long one ride lasts: starting, `loops` of running, and stopping,
    /// in seconds. A ride timed by a whole lap runs one loop of it.
    struct RideTiming
    {
        u32 seats = 0;
        f32 start = 0;
        f32 run = 0;
        f32 stop = 0;
        u32 loops = 1;
    };

    /// The timing of a flat ride from its model: its seats, and its animations' lengths in the order the model
    /// lists them (standing, starting, running, stopping), the running one played `loops` times (at least
    /// once). A model without that cycle, as a maze or a show has, runs once for its longest animation.
    /// Nothing when the model has no seats or no animation that takes time.
    [[nodiscard]] std::optional<RideTiming> flat_ride_timing(std::span<const f32> animation_seconds, u32 seats, i32 loops);

    /// Has `ride` put on `show`: a go is the show's tricks one after another, with no starting or stopping. A
    /// show of no length leaves the ride as it was.
    void stage_show(CycleRide* ride, const save::model::RideShow* show);

    /// The timing of each flat ride of `rides` by its place in `rides.rides`, from the model of the object it
    /// stands as among `objects`, found by `model_of`; nothing for other rides and those without a usable model.
    [[nodiscard]] std::vector<std::optional<RideTiming>> flat_ride_timings(const save::model::RideModel* rides, std::span<const save::model::PlacedObject> objects, const std::function<const rct3::park::object::ObjectModel*(const save::model::PlacedObject&)>& model_of);

    /// The coaster model's view of `ride` on `course`: heights along it, its chains and stations, and the
    /// ride's speeds and first train's length as its park keeps them. Nothing unless the course goes round and
    /// has a station; shuttles, slides and open water are left to their timing.
    [[nodiscard]] std::optional<Coaster> coaster_of(const rct3::park::track::TrackCourse* course, const save::model::Ride* ride);

    /// Boats for the boat-hire and water-transport rides of `added` (the entities import_rides gave `rides`),
    /// one for each train, leaving the dock where its course in `courses` ends and coming back where it starts
    /// (transport boats calling at the course's other stations on the way), and the park's water for them to
    /// float on, closed where `solids` stand in it. Rides without a course keep their timing alone; those whose track goes round follow it as trains.
    /// A ride that has boats already gets them afresh, all back at its dock; the water is taken again as it is now.
    void import_boats(SimWorld* world, const save::model::RideModel* rides, std::span<const entt::entity> added, std::span<const std::optional<rct3::park::track::TrackCourse>> courses, const save::model::TerrainGrid* grid, std::span<const save::model::WaterBody> water, const rct3::park::path::SolidTiles* solids = &core::kEmpty<rct3::park::path::SolidTiles>);

    /// Takes again the water the park's boats float on, `water` closed where `solids` stand in it but open at each
    /// boat ride's dock, as after the park's paths or water change. Nothing while no ride has boats.
    void boat_water(SimWorld* world, const save::model::TerrainGrid* grid, std::span<const save::model::WaterBody> water, const rct3::park::path::SolidTiles* solids = &core::kEmpty<rct3::park::path::SolidTiles>);

    /// Takes paths `gone` out of the walks and brings `laid` (new, or changed) in, so guests use them at once; then the
    /// attractions of `rides` and the pools of `pools` (with `pool_extras`, as import_pools takes them) find their
    /// doors on the paths again, and boats take their water again, closed where `boat_obstacles` stand in it.
    void change_paths(SimWorld* world, std::span<const save::model::PathTile> laid, std::span<const save::model::PathTile> gone, const save::model::TerrainGrid* grid, const save::model::RideModel* rides, const rct3::park::pools::PoolMap* pools, std::span<const rct3::park::pools::PoolExtra> pool_extras, std::span<const save::model::WaterBody> water, const rct3::park::path::SolidTiles* boat_obstacles);

    /// Links the rides of `added` whose stations, as their courses in `courses` run through them, stand on tiles
    /// side by side on the same level, so trains told to may leave them together.
    void link_stations(SimWorld* world, std::span<const entt::entity> added, std::span<const std::optional<rct3::park::track::TrackCourse>> courses, const save::model::TerrainGrid* grid);

    /// The saved litter lying on the paths, each piece on the path tile under it, aged from when it was dropped
    /// to `now` (calendar units, as the park keeps them). Returns how many pieces came over. Call after
    /// import_paths.
    usize import_litter(SimWorld* world, const save::model::PeopleModel* people, f32 now);

    /// The bins, benches and signs, each standing on the placed object of `objects` it names, that stand on a path tile, with what each bin holds;
    /// a no-entry sign bars its side of its tile to guests. Returns how many came over. Call after import_paths.
    /// shortcut: lamps carry nothing in saves that marks them out, so vandals leave them be; upgrade when path
    /// items are told apart by their models.
    usize import_path_items(SimWorld* world, std::span<const save::model::PlacedObject> objects, std::span<const save::model::BinState> bins, std::span<const u64> benches, std::span<const save::model::SignState> signs);
    /// Stands `wall` between the path tiles either side of it, or takes it away again when not `standing`.
    void set_wall(SimWorld* world, const rct3::park::EdgeWall* wall, bool standing);

    /// A path item of `kind` standing as `object` does, on the path tile under its tile's middle at the level
    /// nearest its base; a sight or path feature (not breakable) on that path tile or one beside it. A bin comes
    /// empty, holding kNewBinPieces. entt::null off the paths or for a hidden object.
    entt::entity add_path_item(SimWorld* world, const save::model::PlacedObject* object, PathItemKind kind);
    /// A flower bed standing as `object` does, holding `capacity` of water when full and `water` now (full when
    /// none, or negative as a bed never watered is saved), watered from a path tile on or beside its tile.
    /// entt::null with no path there or for a hidden object.
    entt::entity add_flower_bed(SimWorld* world, const save::model::PlacedObject* object, f32 capacity, std::optional<f32> water);
    /// The flower beds among `objects`, those `capacity_of` gives a capacity, each with the water `beds` saves
    /// for it. Returns how many came over. Call after import_paths.
    usize import_flower_beds(SimWorld* world, std::span<const save::model::PlacedObject> objects, std::span<const save::model::FlowerBedState> beds, const std::function<std::optional<f32>(const save::model::PlacedObject&)>& capacity_of);
    /// What a bin the player places holds, in pieces of rubbish, as the bins saved in the game's parks do.
    inline constexpr f32 kNewBinPieces = 40;
    /// A piece of rubbish in a saved bin's measure.
    /// Approximation: Fun Valley's saved bins hold 0.4 and fill in steps of a hundredth, so a piece of rubbish is
    /// taken to be one.
    inline constexpr f32 kSavedBinPiece = 0.01f;

    /// The park's staff, walking the paths at their work from where they stand; each one's entity by their
    /// place in `people.staff`; one off the paths or on a queue starts from the nearest walkway, null only when the
    /// park has none. Call after import_paths.
    std::vector<entt::entity> import_staff(SimWorld* world, const save::model::PeopleModel* people);
    /// A seller hired with a stall or a ride's entrance placed since, standing at `at` in their booth, paid as
    /// other new staff are.
    entt::entity add_vendor(SimWorld* world, glm::vec3 at);
    /// A lifeguard come with a lifeguard chair placed since, sitting in it at `at`, facing `heading`; unpaid.
    entt::entity add_lifeguard(SimWorld* world, glm::vec3 at, units::Radians heading);
    /// A worker in `role` hired since, walking from path node `at`, paid as other new staff are.
    entt::entity add_staff(SimWorld* world, StaffRole role, NodeId at);

    /// The facility of a special attraction's kind, as its item in the game's files stores it; nothing for
    /// kinds guests do not use yet.
    [[nodiscard]] std::optional<Product> facility_of(u32 kind);
    /// The park's toilets, cash machines and first aid rooms, as shops guests go to by their needs; `kind_of`
    /// gives a special attraction's kind from the game's files. One opens onto all four sides and joins a path
    /// on any tile next to it, near its height. Returns how many came over. Call after import_paths.
    usize import_facilities(SimWorld* world, const save::model::RideModel* rides, const std::function<std::optional<u32>(const save::model::Ride&)>& kind_of);
    /// The park's viewing galleries, each an attraction at a footpath beside one of its panels, looking into the
    /// enclosure of `enclosures` its panels stand on. Returns how many came over. Call after import_paths.
    usize import_galleries(SimWorld* world, const save::model::RideModel* rides, const save::model::EnclosureMap* enclosures);
    /// The kind of path item guests react to that an item of `category` and `feature` stands as: effects and
    /// animatronics, or a path feature guests know. Nothing for the rest, bins, benches and signs among them.
    [[nodiscard]] std::optional<PathItemKind> sight_of(u32 category, rct3::park::PathFeature feature);
    /// What an item of `category` and `feature` adds to the scenery round the path tiles near it: plants least,
    /// fountains, effects and animatronics most; nothing for what is not scenery.
    [[nodiscard]] f32 scenery_weight(u32 category, rct3::park::PathFeature feature);
    /// Sets SceneryNear from `objects`, each adding what `weight_of` gives it to the path tiles within reach of
    /// its tile. Call after import_paths.
    void import_scenery(SimWorld* world, std::span<const save::model::PlacedObject> objects, const std::function<f32(const save::model::PlacedObject&)>& weight_of);
    /// Adds `object`, of `weight`, to SceneryNear; a negative weight takes it away again, as it is removed.
    void add_scenery(SimWorld* world, const save::model::PlacedObject* object, f32 weight);
    /// The objects `sight_of` gives a kind, each on the path tile it stands on or one beside it, for guests to
    /// react to. Returns how many came over. Call after import_paths.
    usize import_sights(SimWorld* world, std::span<const save::model::PlacedObject> objects, const std::function<std::optional<PathItemKind>(const save::model::PlacedObject&)>& sight_of);
    /// The park entrances `squares_of` picks out, giving the tiles each covers along its own X and Z: the first, at
    /// the path tile it stands on or one beside it, as the gate guests come in and leave by; and the path tiles
    /// under every one of them as EntrancePaths. entt::null when none is on the paths. Also the park's spawn
    /// points on the paths, each a GuestSpawn. Call after import_paths, then keep_staff_in.
    entt::entity import_gate(SimWorld* world, std::span<const save::model::PlacedObject> objects, const std::function<std::optional<std::array<i32, 2>>(const save::model::PlacedObject&)>& squares_of);
    /// Keeps staff off the path tiles on land the park does not own and off those under its entrances, and lets
    /// them onto the others. Call after import_gate, and again when the park's land changes.
    void keep_staff_in(SimWorld* world, const save::model::TerrainGrid* grid);
    /// The side of its path tile that a no-entry sign standing as `sign` bars: the side its front faces.
    [[nodiscard]] rct3::park::Side no_entry_side(const save::model::PlacedObject* sign);

    /// Sets the park's own mix of parties (PartyMix) from the scenario's, when the save carries one.
    void import_party_mix(SimWorld* world, const save::model::GroupMix* mix);

    /// Marks the path tiles with a roof or shade over them, as `overhead` finds over the middle of each (see
    /// park/overhead.hpp). Returns how many are under a roof. Call after import_paths.
    usize import_cover(SimWorld* world, const std::function<std::vector<rct3::park::Overhead>(std::span<const glm::vec3>)>& overhead);

    /// A saved ride's reliability, whether it stands broken down, and its inspections.
    [[nodiscard]] Upkeep upkeep_of(const save::model::Ride* ride);

    /// When a ride with `options` leaves the station. A load the game does not list waits for any load.
    [[nodiscard]] Departure departure_of(const save::model::OperatingOptions* options);

    /// The speed a ride's trains are launched to, in the launch modes that run round a circuit.
    [[nodiscard]] std::optional<f32> launch_of(const save::model::Ride* ride);

    /// `ride`'s trains on `coaster`'s track, each where the park kept it.
    [[nodiscard]] Trains trains_of(const Coaster* coaster, const save::model::Ride* ride);

    /// The guests each ride of `rides` makes room for in the park, by its place in `rides.rides`, as its kind's
    /// item in the overlay it names says. `find` finds an overlay's file in the install from its path relative
    /// to it; nothing where the file or the item is missing.
    [[nodiscard]] std::vector<std::optional<u32>> ride_guests(const save::model::RideModel* rides, const std::function<std::optional<std::filesystem::path>(std::string_view)>& find);
    /// The attraction kind of each ride of `rides`, found as `ride_guests` finds its guests.
    [[nodiscard]] std::vector<std::optional<u32>> ride_kinds(const save::model::RideModel* rides, const std::function<std::optional<std::filesystem::path>(std::string_view)>& find);
    /// How the riders of each flat ride of `rides` sit (numbered as ride cars number their seatings), found as
    /// `ride_guests` finds its guests; nothing for tracked rides, whose cars say.
    [[nodiscard]] std::vector<std::optional<u32>> ride_seatings(const save::model::RideModel* rides, const std::function<std::optional<std::filesystem::path>(std::string_view)>& find);

    /// The flags of the item of each ride of `rides` (see ovl::AttractionInfo::flags); nothing where it cannot be read.
    [[nodiscard]] std::vector<std::optional<u32>> ride_flags(const save::model::RideModel* rides, const std::function<std::optional<std::filesystem::path>(std::string_view)>& find);

    /// What the item of each flat ride of `rides` says it is worth (see ovl::RideRatingItems); nothing for other rides
    /// and where it cannot be read.
    [[nodiscard]] std::vector<std::optional<FlatRideRatings>> ride_worths(const save::model::RideModel* rides, const std::function<std::optional<std::filesystem::path>(std::string_view)>& find);

    /// Tells the park what the kinds of the flat rides of `rides` are worth (`worths`, by place), so they are rated by
    /// their items from now on; those of `added` (as import_rides made them, by place, empty for none) keep the share
    /// of scenery bonus the ratings they were saved with hold.
    void value_flat_rides(SimWorld* world, std::span<const entt::entity> added, const save::model::RideModel* rides, std::span<const std::optional<FlatRideRatings>> worths);

    /// Marks the rides of `added` (as import_rides and the like made them, by place) whose item's `flags` say they
    /// are not for children.
    void bar_children(SimWorld* world, std::span<const entt::entity> added, std::span<const std::optional<u32>> flags);

    /// Adds a ride for every flat ride and coaster of `rides` whose timing is known and whose entrance touches
    /// a queue or a path; returns each ride's entity by its place in `rides.rides`, null for those left out. A flat ride's timing is `flat_timings` at its place in
    /// `rides.rides`. A coaster with its track in `coasters` at its place runs its train round it; one without
    /// is timed by its last test lap. Either carries all its seats. Excitement, intensity and nausea are the
    /// saved ratings; for a ride the park has not rated, those of its last test or of a test run on its track
    /// (simulation/ratings.hpp). Tracked rides leave the station as their operating settings say. Each makes
    /// room in the park for `guests` at its place, when there; those left out add theirs to RoomElsewhere while
    /// open and working. Call after import_paths.
    /// The park's run of `ride`, a pool slide with no cars that swimmers climb on foot (TrackCourse::climbs of
    /// `course`); none for another ride.
    entt::entity import_climb_slide(SimWorld* world, const save::model::Ride* ride, const rct3::park::track::TrackCourse* course);
    /// The park's run of `ride`, a walk-through (WalkThrough) along the track of `course`, with room for `crowd`
    /// inside at once (its kind's guest record), or a crazy golf course (GolfCourse) walked the same way, with room
    /// for a party at each hole; none for another ride. Run whatever its state, and whether or not a
    /// path reaches its doors yet (relink_attractions).
    entt::entity import_walk_through(SimWorld* world, const save::model::Ride* ride, const rct3::park::track::TrackCourse* course, std::optional<u32> crowd);

    std::vector<entt::entity> import_rides(SimWorld* world, const save::model::RideModel* rides, std::span<const std::optional<RideTiming>> flat_timings, std::span<const std::optional<Coaster>> coasters = { }, std::span<const std::optional<u32>> guests = { });

    /// Sets every guest walking from the path they stand on, or from the nearest path for one saved off the paths;
    /// returns how many. Call after import_paths.
    usize start_guests(SimWorld* world);

    /// Puts the guests the park had on a ride (`guests` by place in `people`, `rides` as import_rides made
    /// them) back on it: on a flat ride's turn, or on a train, sending off one that stands at the start. Those
    /// the ride has no room for walk off from its exit. Returns how many it seated. Call after start_guests.
    usize board_saved_riders(SimWorld* world, const save::model::PeopleModel* people, std::span<const entt::entity> guests, const save::model::RideModel* saved, std::span<const entt::entity> rides);
    /// Puts the guests start_guests set queueing in each station's line in the order the park listed them
    /// (`guests` by place in `people`, `rides` as import_rides made them), not by where they stand alone; returns
    /// how many it found in a list. Call after start_guests.
    usize keep_saved_queue_order(SimWorld* world, const save::model::PeopleModel* people, std::span<const entt::entity> guests, const save::model::RideModel* saved, std::span<const entt::entity> rides);
    /// Puts the guests the park had swimming (`guests` by place in `people`) back in the pool they stand in,
    /// changed already, for the time the park says they had left. Returns how many. Call after start_guests
    /// and import_pools.
    usize resume_saved_swimmers(SimWorld* world, const save::model::PeopleModel* people, std::span<const entt::entity> guests);
    /// Puts the guests the park had using what stands by its paths (`guests` by place in `people`) back to it:
    /// on a bench (on the seat they had, when free), at a view, at a water cannon, round an entertainer (`staff` by place in `people`) whose show
    /// starts again for them, watching a firework display (`displays` the park's, by their object ids); puts in their hands and pockets the food, drink and empties they carried, telling
    /// empties by `kinds`, and a map they carried anywhere; and gives them back their passport's stamps. Returns how
    /// many it put back to a use. Call after start_guests, import_staff,
    /// import_path_items and import_sights.
    usize resume_saved_uses(SimWorld* world, const save::model::PeopleModel* people, std::span<const entt::entity> guests, std::span<const entt::entity> staff, std::span<const save::model::UsePoint> points, const rct3::park::CarriedKinds* kinds = &core::kEmpty<rct3::park::CarriedKinds>, std::span<const u64> displays = { });
    /// The items among `kinds` a park may give as its passport gift: souvenirs, sold for a price, neither eaten nor
    /// drunk, nor maps.
    [[nodiscard]] std::vector<const rct3::park::CarriedKind*> passport_gifts(const rct3::park::CarriedKinds* kinds);
    /// Makes the item `symbol` among `kinds` the park's passport gift, paid for at what its kind costs a stall.
    void set_passport_gift(PassportRules* rules, std::string_view symbol, const rct3::park::CarriedKinds* kinds);
    /// The colour each passport post among `points` stamps in; what the park gives guests for a passport with
    /// enough stamps, and what it pays for it, by what its kind of item costs a stall among `kinds`. A park that
    /// keeps no such gift gives the cheapest of passport_gifts for tuning's stamps.
    void import_passport_rules(SimWorld* world, const save::model::PeopleModel* people, std::span<const save::model::UsePoint> points, const rct3::park::CarriedKinds* kinds = &core::kEmpty<rct3::park::CarriedKinds>);

} // namespace rct3::simulation
