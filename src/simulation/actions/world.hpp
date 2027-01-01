// SPDX-License-Identifier: GPL-3.0-or-later
//
// What an action works on, and what comes of it. Each kind of action is checked first (can it be done, and what it
// costs) and only then applied; one refused changes nothing.
#pragma once

#include "core/types.hpp"
#include "park/build_catalogue.hpp"
#include "park/carried_goods.hpp"
#include "park/footpath_builder.hpp"
#include "park/object/mesh.hpp"
#include "park/path/styles.hpp"
#include "park/person/outfit.hpp"
#include "park/pools/pools.hpp"
#include "park/track/course.hpp"
#include "park/track/rules.hpp"
#include "save/model/park.hpp"
#include "save/model/people.hpp"
#include "save/model/rides.hpp"
#include "save/model/world.hpp"
#include "simulation/day_clock.hpp"
#include "simulation/park/state.hpp"
#include "simulation/research.hpp"
#include "simulation/sim_world.hpp"
#include "simulation/train_fit.hpp"
#include "units/units.hpp"

#include <cstdint>
#include <expected>
#include <map>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace rct3::simulation::actions
{

    /// Scenery one action set down, by id. The objects stand at the end of the park's list, in this order.
    struct PutScenery
    {
        enum class By : u8
        {
            Item,      ///< An item clicked or a run dragged with the placing tool
            Structure, ///< A saved structure built
            Move,      ///< One moved, set down again
        };
        By by = By::Item;
        std::vector<u64> objects { };
        units::Money cost { };
    };

    /// Scenery one action pulled down or took back, by id, and what that took from the park's cash (below zero, gave).
    struct TakenScenery
    {
        enum class By : u8
        {
            Deleted,   ///< Pulled down with the delete tools or its panel
            TakenBack, ///< Placed just before, and undone
            Moved,     ///< Picked up to be set down again
            WithPaths, ///< Stood on paths taken away, and paid for with them (TakenPaths::items_paid)
        };
        By by = By::Deleted;
        std::vector<u64> objects { };
        units::Money paid { };
    };

    /// Paths one action laid, for the app to show.
    struct LaidPaths
    {
        enum class By : u8
        {
            Click,  ///< The trail's next piece
            Route,  ///< A route's pieces, one after another
            Stroke, ///< Paths painted on the ground
        };
        /// A piece laid, or walked over where the same piece was already.
        struct Piece
        {
            rct3::park::NextPiece piece { };
            std::optional<u64> path { }; ///< The path laid; none when walked over
            units::Money cost { };
        };
        By by = By::Click;
        rct3::park::FootpathBuilder trail { }; ///< The trail laid on, as laying left it; none for a stroke
        std::vector<Piece> pieces { };         ///< In the order laid
        std::vector<u64> changed { };          ///< Paths laid, and those whose ends or line laying them changed
        std::vector<u64> railed { };           ///< Of those, the queue tiles whose railings go up again
    };

    /// Paths one action took away, as they were, and what was paid back for each.
    struct TakenPaths
    {
        struct Path
        {
            save::model::PathTile path { };
            units::Money back { };
        };
        std::vector<Path> paths { };
        units::Money items_paid { }; ///< For what guests used on them, taken with them
    };

    /// The ground and its water as a stroke shaping it found them: its lakes settle from there on every step, so a
    /// lake a drag lowered or dried comes back when the drag does.
    struct GroundStroke
    {
        u64 id = 0; ///< Of the stroke, as ShapeGround::stroke names it
        save::model::TerrainGrid grid { };
        save::model::WaterLayer water { };
        std::vector<save::model::Waterfall> waterfalls { };
    };

    /// The ground or its water changed, for the app to show again.
    struct GroundChanged
    {
        enum class By : u8
        {
            Shaped,  ///< Raised, lowered or smoothed
            Painted, ///< Its surface or cliff faces
            Water,   ///< Lakes or waterfalls made or taken away, the ground with them
            Bought,  ///< Land or the right to build on it, the park's own now
        };
        By by = By::Shaped;
        save::model::Tile first { }; ///< Of the tiles changed; where the land was bought for Bought
        save::model::Tile last { };
        units::Money cost { };
        bool water = false;  ///< Lakes or waterfalls changed too, which may reach far from the tiles
        bool seated = false; ///< Items standing on the ground were set on its new height
    };

    /// An attraction one action built: a ride placed whole, a stall, a facility, or a tracked ride begun, for the app
    /// to show, open its window on and have the simulation take on.
    struct BuiltAttraction
    {
        enum class Kind : u8
        {
            FlatRide,
            Stall,
            Facility,
            TrackedRide,
        };
        Kind kind = Kind::FlatRide;
        save::model::ObjectId attraction = 0; ///< As it is saved, among the rides or the stalls as its kind says
        units::Money cost { };
    };

    /// An entrance or exit one action placed for a ride, and of which of its stations.
    struct PlacedDoor
    {
        save::model::ObjectId ride = 0;
        usize station = 0;
        bool exit = false;
    };

    /// An attraction one action pulled down, and what it gave back.
    struct DemolishedAttraction
    {
        save::model::ObjectId attraction = 0;
        bool stall = false;
        entt::entity simulated = entt::null; ///< What the park ran it as, gone now; null for one it did not run
        std::vector<u64> objects { };        ///< Its parts, hidden now
        units::Money back { };
    };

    /// Track one action laid on a ride or took off it: the objects laid, or the one taken away, what laying cost and
    /// what came back, to float up from `at`, where the first piece laid starts or the piece taken away started.
    struct TrackLaid
    {
        enum class By : u8
        {
            Piece,   ///< One piece, at the open end or over a piece picked mid-track
            Way,     ///< Auto-complete's way round, piece after piece
            Design,  ///< A saved design, whole
            Removed, ///< A piece taken away, or a stretch begun given up
        };
        By by = By::Piece;
        save::model::ObjectId ride = 0;
        std::vector<u64> objects { };
        units::Money cost { };
        units::Money back { };
        std::optional<glm::vec3> at { };
        bool over = false;     ///< Laid over, or taken from, a piece picked mid-track
        bool closed = false;   ///< The track closed round, so its doors are placed next
        bool reground = false; ///< The ground was cut, or a tunnel opened or closed: the ground is built again
    };

    /// The pools one action changed, for the app to lay their pieces again.
    struct PoolsChanged
    {
        enum class By : u8
        {
            Drag,        ///< Squares laid by the pool tool's drag, from `from` to `to`
            Trail,       ///< The paths page's trail's next piece, on `from`
            TakenUp,     ///< Squares taken up, from `from` to `to`
            Extra,       ///< An extra put on `from`
            Room,        ///< A changing room built on `from`
            RoomRemoved, ///< A changing room taken away
            Sold,        ///< A complex sold, one of its squares on `from`
            Settings,    ///< A complex's settings, or its room's upkeep
            Opened,      ///< A complex opened or closed
        };
        By by = By::Drag;
        save::model::Tile from { };
        save::model::Tile to { };
        units::Money cost { };
    };

    /// Of the zoo, what an action changed.
    struct ZooChanged
    {
        enum class By : u8
        {
            Bought,   ///< `who` bought for `cost`, its crate coming down on `at`
            Enclosed, ///< Enclosures drawn, paid `cost`, let go at `at`
            Housed,   ///< An animal house given its keeper, and its hut `hut` placed when not 0
            Sold,     ///< `who` sold, gone
            Released, ///< `who` released, gone
            Darted,   ///< `who` hit by a tranquiliser dart
            Renamed,  ///< `who` given another name
            PickedUp, ///< `who` picked up, to be given back at `at`
            SetDown,  ///< `who` set down at `at`
            Toy,      ///< The toy `who` bought for `cost`, dropped at `at`
            ToyGone,  ///< The toy `who` taken away
            Fee,      ///< The adoption fee of the animal `who` changed
        };
        By by;
        entt::entity who = entt::null;
        glm::vec3 at { 0.0f };
        units::Money cost { };
        u64 hut = 0;
    };

    /// What applied actions changed of what the park is drawn from, for whoever draws it to build again only that,
    /// and then to empty, keeping the lists' memory. Lists are in the order the changes were made.
    struct Changed
    {
        /// Workers sacked, each by their place in the park's staff as it was when they went: a later one counts
        /// places after the earlier have gone.
        std::vector<usize> sacked_staff { };
        std::vector<entt::entity> hired_staff { };                  ///< Workers hired, by the walker made for them
        std::vector<save::model::PeopleObjectId> dressed_staff { }; ///< Workers whose clothes or their colours changed
        std::vector<u64> painted_objects { };                       ///< Placed objects given new colours, by id
        std::vector<save::model::ObjectId> painted_cars { };        ///< Tracked rides whose cars were given new colours
        std::vector<save::model::ObjectId> fenced_rides { };        ///< Rides given another fence: it, their doors' paint and their queues' railings
        std::vector<save::model::ObjectId> redoored_rides { };      ///< Rides whose entrances or exits are shown as another item, and the fence round them
        std::vector<save::model::ObjectId> retrained_rides { };     ///< Tracked rides given other trains: their cars, and boats sent back to the dock
        std::vector<save::model::ObjectId> rekinded_rides { };      ///< Tracked rides given another kind of train: their stations' platforms
        std::vector<PutScenery> put_scenery { };
        std::vector<TakenScenery> taken_scenery { };
        std::vector<GroundChanged> ground { };
        std::vector<LaidPaths> laid_paths { };
        std::vector<TakenPaths> taken_paths { };
        std::vector<save::model::Tile> walled_tiles { }; ///< Where a fence or wall went up or came down, which paths do not join across
        bool land_owned = false;                         ///< What the park owns changed: its boundary fence, and all objects placed again
        bool fences_worn = false;                        ///< Enclosure fence panels were worn or broken: all objects placed again
        bool invented = false;                           ///< Research finished at once: what may be built is listed again
        std::vector<BuiltAttraction> built_attractions { };
        std::vector<PlacedDoor> placed_doors { };
        std::vector<DemolishedAttraction> demolished { };
        std::vector<TrackLaid> track_laid { };
        /// Tracked rides whose pieces, stretches, platforms or settings changed: their course and pieces drawn again
        std::vector<save::model::ObjectId> track_changed { };
        std::vector<save::model::ObjectId> replatformed_rides { }; ///< Tracked rides whose stations' platforms were built, changed or hidden
        std::vector<PoolsChanged> pools { };
        std::vector<ZooChanged> zoo { };
        std::vector<save::model::PeopleObjectId> dressed_guests { };         ///< Guests whose clothes' colours changed, by their page's id
        std::vector<std::pair<save::model::ObjectId, bool>> queue_signs { }; ///< Rides whose queue signs were shown (true) or taken down
        std::optional<i64> display { };                                      ///< A display to put on, by number, or stop (below nought)
    };

    /// The parts of a park that actions read and change. Whoever runs the park owns them and lends them for the call.
    struct World
    {
        SimWorld& sim;
        park::ParkState& park;
        save::model::ParkModel& model;
        save::model::RideModel& rides;
        Research& research;
        std::optional<std::vector<ResearchItem>>& research_items; ///< What can be researched; none until the build lists are read
        std::optional<i64>& ledger_month;                         ///< As park::ledger_month keeps it
        DayClock& day_clock;
        const rct3::park::CarriedKinds& carried;                                   ///< What stalls sell and its extras
        std::vector<save::model::StallIndex>& unjoined_stalls;                     ///< Stalls with something to sell, waiting to be joined to the paths
        const std::vector<rct3::park::track::TrackRules>& track_rules;             ///< By ride, what its kind asks of its track
        const std::vector<std::optional<rct3::park::track::TrackCourse>>& courses; ///< By ride, of those whose track is known whole
        rct3::park::pools::PoolMap& pools;
        const std::optional<save::model::RideIndex>& building; ///< The ride under construction, if any
        std::vector<save::model::RideIndex>& readying;         ///< Tracked rides whose trains are to be made ready to run
        std::vector<save::model::RideShow>& shows;             ///< What the show rides put on, by ride id
        save::model::PeopleModel& people;
        std::vector<entt::entity>& staff_walkers;                ///< By place in `people.staff`, the simulated worker of each; null for one not walked
        const std::vector<rct3::park::person::Outfit>& wardrobe; ///< What workers hired may wear
        usize& costumes_given;                                   ///< To entertainers hired, each the next costume in turn
        const bool& simulating;                                  ///< Whether the park runs its simulation; none is hired without
        std::vector<save::model::PlacedObject>& objects;         ///< The park's placed objects: scenery, the rides' and stalls' parts
        Changed& changed;
        save::model::TerrainGrid& grid;        ///< The ground, and who owns each tile
        save::model::EnclosureMap& enclosures; ///< The animal enclosures' tiles and fences
        /// Of tracked rides, by ride: the kind of train each is to run, as loaded from its car models.
        const std::map<save::model::RideIndex, TrainKind>& train_kinds;
        /// Of tracked rides whose trains were fitted, by ride: how each car of a train sits on the track, by car.
        std::map<save::model::RideIndex, std::vector<rct3::park::object::CarFit>>& car_fits;
        const rct3::park::object::ObjectModels& models; ///< Of the objects placed, and those the player is placing
        std::unordered_set<u64>& placed;                ///< Scenery the player put down, by id, which the park keeps
        std::vector<save::model::BinState>& bins;       ///< Of the litter bins among the objects
        std::vector<save::model::SignState>& signs;     ///< Of the signs among the objects
        save::model::AdvertList& adverts;               ///< What the billboards among the objects show, by number
        const bool& sandbox;                            ///< Whether scenery may go anywhere on the map, owned or not
        std::vector<save::model::PathTile>& paths;      ///< The park's paths, which scenery other than path items keeps off
        save::model::WaterLayer& water;                 ///< The park's lakes
        std::vector<save::model::Waterfall>& waterfalls;
        GroundStroke& stroke;                                         ///< Of the ground being shaped, as the stroke found it
        const std::vector<rct3::park::path::PathStyle>& path_styles;  ///< The styles paths are laid in and priced by
        const std::vector<rct3::park::pools::PoolExtra>& pool_extras; ///< Pool extras placed as scenery (simulation::import_pools)
        const std::vector<rct3::park::BuildItem>& build_items;        ///< What may be built, and its price; empty until the build lists are read
        const std::vector<std::string>& show_tricks;                  ///< Every show trick the game names; empty until read
        /// The pieces of the track overlays read, by the overlay as a park names it
        const std::map<std::string, rct3::park::track::PieceCatalogue, std::less<>>& track_catalogues;
        /// The platform pieces of the platform types read, by their file as a park names it
        const std::map<std::string, std::vector<std::string>, std::less<>>& platform_names;
    };

    /// Why an action was not done.
    struct Refusal
    {
        enum Kind : u8
        {
            Missing,      ///< It names something the park does not have, or no longer has
            CannotAfford, ///< The park has not the money
            NothingToDo,  ///< The park is already as asked, or can move no further that way
            Forbidden,    ///< The park's rules do not let it be done as things are
        };

        /// Where the player is told why.
        enum class Shown : u8
        {
            Panel,   ///< In the window of what was asked of
            Box,     ///< In a box of its own, to be closed
            Message, ///< Among the park's messages
        };

        Refusal(Kind kind, std::string told = { }, Shown shown = Shown::Panel)
            : kind(kind)
            , told(std::move(told))
            , shown(shown)
        {
        }

        Kind kind;
        std::string told; ///< The string key the player is told why by, where the game tells them
        Shown shown;

        bool operator==(Kind other) const
        {
            return kind == other;
        }
    };

    /// An action that may be done.
    struct Checked
    {
        units::Money cost { }; ///< What doing it takes from the park's cash
    };

    using Outcome = std::expected<Checked, Refusal>;

} // namespace rct3::simulation::actions
