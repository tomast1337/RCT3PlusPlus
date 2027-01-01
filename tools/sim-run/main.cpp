// SPDX-License-Identifier: GPL-3.0-or-later
//
// sim-run: run the simulation headless on an original save and report what happened.
//
//   sim-run SAVE [--seconds N] [--threads N] [--seed N] [--game DIR] [--weather rain|storm|hot|cold] [--whole-day] [--patrol] [--profile] [--hash TICKS] [--reload-at TICK]... [--awards] [--car-places] [--left-out] [--json-every SECONDS]
//   sim-run SAVE... --left-out-summary
//
// Brings over the save's paths, stalls, rides and guests, runs N seconds of park time (default 600) and prints
// what each shop and ride took and how the guests are doing, with how long the run took. A zoo's animals and keepers
// live on too: the first tick prints how far each animal's company is from the save's, the end how many are left. --threads N steps it on N
// threads, the main one among them (1, the default, on the main thread alone). --profile adds the
// time each phase of a step took: how often it ran, in all and on average over the run. --hash prints a fingerprint of the world every TICKS
// ticks (0: only at the end) and when the run ends, to compare runs that should go the same way. --reload-at TICK
// (as often as wanted) writes the world to a park file at that tick and reads it back in its place, as saving and
// loading does, so the run on from there can be held to one never reloaded. --awards (with --game) adds how many rides and stalls
// carry each theme, as the theme awards count them. --car-places (with --game) stands each car the save keeps at
// its saved wheel distances on our track, prints how far that is from where the save has it, by track piece, with
// each piece's length against the park's, and stops without running. Flat rides take their timing from their
// models, so they come over only with --game, the game's folder. --left-out reads the park as the app does, prints
// what that left behind, one tab-separated line per class (class, objects, whether none of it was read, the fields
// never looked up joined by commas), then the park's totals of classes and fields unread, left on purpose and read,
// and stops without running. --left-out-summary prints only the totals, for each save given and for all of them.
// --json-every SECONDS prints, at the start and that often, a line "json {...}": the seconds run, the save's calendar
// time (which the run does not move), the park's cash, rating and weather, and each guest's name, needs, mood and
// cash, to set runs side by side with saves of the same park.
#include "config/game/install.hpp"
#include "core/types.hpp"
#include "logging/crash.hpp"
#include "logging/log.hpp"
#include "nlohmann/json.hpp"
#include "park/asset_index.hpp"
#include "park/build_catalogue.hpp"
#include "park/carried_goods.hpp"
#include "park/edge_walls.hpp"
#include "park/enclosures.hpp"
#include "park/item_category.hpp"
#include "park/object/mesh.hpp"
#include "park/object/models.hpp"
#include "park/overhead.hpp"
#include "park/path/clearance.hpp"
#include "park/pools/pools.hpp"
#include "park/track/course.hpp"
#include "park/track/pieces.hpp"
#include "park/track/rules.hpp"
#include "parkfile/park_file.hpp"
#include "particles/display.hpp"
#include "profiling/profiler.hpp"
#include "save/left_out.hpp"
#include "save/model/park.hpp"
#include "save/model/people.hpp"
#include "save/model/raw_parts.hpp"
#include "save/model/rides.hpp"
#include "save/model/tutorial.hpp"
#include "save/model/world.hpp"
#include "save/save_file.hpp"
#include "save/value.hpp"
#include "simulation/animal_care.hpp"
#include "simulation/animals.hpp"
#include "simulation/awards.hpp"
#include "simulation/coaster.hpp"
#include "simulation/component_tags.hpp"
#include "simulation/components.hpp"
#include "simulation/fence_wear.hpp"
#include "simulation/fingerprint.hpp"
#include "simulation/guests.hpp"
#include "simulation/import_park.hpp"
#include "simulation/import_people.hpp"
#include "simulation/import_zoo.hpp"
#include "simulation/item_setup.hpp"
#include "simulation/park/state.hpp"
#include "simulation/parties.hpp"
#include "simulation/ratings.hpp"
#include "simulation/ride_events.hpp"
#include "simulation/rides.hpp"
#include "simulation/staff/patrol.hpp"
#include "simulation/stalls.hpp"
#include "simulation/swimming.hpp"
#include "simulation/systems.hpp"
#include "simulation/workers.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <glm/gtc/quaternion.hpp>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
    // Reports go out as plain lines, problems to standard error.
    const rct3::logging::Logger out = rct3::logging::logger("sim-run");

    /// A saved car stood on our track at its saved wheel distances, against where the save has it. In metres and degrees.
    struct CarPlace
    {
        std::string piece; ///< Its front wheels' piece shape
        std::string ride;
        f32 at = 0;            ///< Its front wheels' saved distance
        f32 off = 0;           ///< From its saved place
        f32 along = 0;         ///< Of `off`, along the track: ahead of its saved place above 0
        f32 across = 0;        ///< Of `off`, square to the track
        f32 anchored = 0;      ///< From its saved place, stood from our start of its front piece rather than ours of the track
        f32 turn = 0;          ///< From its saved turn
        f32 anchored_turn = 0; ///< As `turn`, stood as `anchored`
    };

    /// The whole file, or nothing when it cannot be opened.
    std::optional<std::vector<char>> read_file(const char* path)
    {
        std::ifstream in(path, std::ios::binary);
        if (!in)
            return std::nullopt;
        return std::vector<char>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }

    /// How many rides are down with each kind of breakdown, as "kind:count ...".
    std::string breakdown_kinds(const entt::registry* r)
    {
        std::map<i32, usize> kinds;
        for (const auto [_, upkeep] : r->view<const rct3::simulation::Upkeep>().each())
            if (upkeep.broken)
                ++kinds[std::to_underlying(upkeep.kind)];
        std::string out;
        for (const auto [kind, n] : kinds)
            out += std::format(" {}:{}", kind, n);
        return out.empty() ? " none" : out;
    }
} // namespace

// NOLINTNEXTLINE(misc-const-correctness): the standard fixes main's signature
int main(int argc, char** argv)
{
    const rct3::logging::Config config { .memory_capacity = 0, .plain = true };
    rct3::logging::configure(&config);
    using namespace rct3;
    logging::install_crash_report();

    // 1. Read the arguments.
    f32 seconds = 600;
    u32 threads = 1; // Stepping the park, the main thread among them
    u64 seed = 1;
    const char* game = nullptr;
    std::string_view weather;
    bool whole_day = false;                          // Run the clock through the night, whatever the park's day mode
    bool patrol = false;                             // Give each handyman and mechanic a patrol: the tiles round where they start
    bool profile = false;                            // Print the time each phase of a step took
    std::optional<u32> hash_every;                   // Print the world's fingerprint this often in ticks, 0 only at the end
    std::vector<u64> reload_at;                      // Ticks to write the world to a park file and read it back at
    bool awards = false;                             // Print what the theme awards count
    std::optional<std::vector<CarPlace>> car_places; // With --car-places: each saved car stood by our track, then stop
    bool left_out = false;                           // Print what loading the park left behind, then stop
    bool left_out_summary = false;                   // Only the totals of that, over every save given
    std::optional<f32> json_every;                   // Print the park and its guests as JSON this often in seconds
    const char* moods = nullptr;                     // A guest moods file whose values replace the built-in ones
    std::vector<const char*> paths;
    for (i32 i = 1; i < argc; ++i)
    {
        const std::string_view arg = argv[i];
        const bool has_value = i + 1 < argc;
        if (arg == "--seconds" && has_value)
            seconds = std::strtof(argv[++i], nullptr);
        else if (arg == "--threads" && has_value)
            threads = static_cast<u32>(std::strtoul(argv[++i], nullptr, 10));
        else if (arg == "--seed" && has_value)
            seed = std::strtoull(argv[++i], nullptr, 10);
        else if (arg == "--game" && has_value)
            game = argv[++i];
        else if (arg == "--whole-day")
            whole_day = true;
        else if (arg == "--patrol")
            patrol = true;
        else if (arg == "--profile")
            profile = true;
        else if (arg == "--hash" && has_value)
            hash_every = static_cast<u32>(std::strtoul(argv[++i], nullptr, 10));
        else if (arg == "--reload-at" && has_value)
            reload_at.push_back(std::strtoull(argv[++i], nullptr, 10));
        else if (arg == "--awards")
            awards = true;
        else if (arg == "--car-places")
            car_places.emplace();
        else if (arg == "--left-out")
            left_out = true;
        else if (arg == "--left-out-summary")
            left_out_summary = true;
        else if (arg == "--weather" && has_value)
            weather = argv[++i];
        else if (arg == "--json-every" && has_value)
            json_every = std::strtof(argv[++i], nullptr);
        else if (arg == "--moods" && has_value)
            moods = argv[++i];
        else
            paths.push_back(argv[i]);
    }
    constexpr std::array<std::string_view, 5> kWeathers { "", "rain", "storm", "hot", "cold" };
    if (paths.empty() || (paths.size() > 1 && !left_out_summary) || ((car_places || awards) && !game) || !std::ranges::contains(kWeathers, weather) || threads == 0 || threads > 1024 || !(seconds > 0 && std::isfinite(seconds)) || (json_every && !(*json_every > 0 && std::isfinite(*json_every))))
    {
        out.error("usage: sim-run SAVE [--seconds N] [--threads N] [--seed N] [--game DIR] [--weather rain|storm|hot|cold] [--whole-day] [--patrol] [--profile] [--hash TICKS] [--reload-at TICK]... [--awards] [--car-places] [--left-out] [--json-every SECONDS] [--moods FILE]\n       sim-run SAVE... --left-out-summary");
        return 2;
    }

    // 2. --left-out and --left-out-summary: what reading each park as the app does leaves behind, then stop.
    if (left_out || left_out_summary)
    {
        const auto counts = [](const save::LeftOutCount& c) { return std::format("{} unread, {} skipped, {} read", c.unread, c.skipped, c.read); };
        save::LeftOutTotals all;
        std::set<std::string> classes; // Unread in some save, by name
        std::set<std::string> fields;  // As "Class.Field"
        std::set<std::string> untouched;
        for (const char* p : paths)
        {
            const auto raw = read_file(p);
            if (!raw)
            {
                out.error("{}: cannot read", p);
                return 1;
            }
            const save::FieldReads reads(std::as_bytes(std::span(*raw)));
            const auto file = save::read_save(std::as_bytes(std::span(*raw)), { .verify_checksum = false });
            if (!file)
            {
                out.error("{}: {}", p, save::to_string(file.error()));
                return 1;
            }
            // What the app reads of an original park, so the fields left are those it leaves too.
            const save::ObjectIndex index(&*file);
            if (!save::model::load_people(&*file, &index) || !save::model::load_world(&*file, &index) || !save::model::load_rides(&*file, &index))
            {
                out.error("{}: cannot load people, world or rides", p);
                return 1;
            }
            (void)save::model::load_park(&*file, &index);
            (void)save::model::load_shows(&*file, &index);
            (void)save::model::load_tutorial(&*file);
            (void)particles::read_park_displays(&*file);
            (void)particles::read_show_displays(&*file);
            (void)save::model::read_raw_parts(&*file, &index);
            const save::LeftOut left = save::left_out(&*file, &reads);
            for (const save::LeftOutClass& c : left.classes)
            {
                std::string joined;
                for (const std::string& f : c.fields)
                {
                    joined += std::format("{}{}", joined.empty() ? "" : ",", f);
                    fields.insert(std::format("{}.{}", c.name, f));
                }
                classes.emplace(c.name);
                if (c.untouched)
                    untouched.emplace(c.name);
                if (!left_out_summary)
                    out.info("{}\t{:d}\t{:d}\t{}", c.name, c.objects, c.untouched, joined);
            }
            for (const save::LeftOnPurpose& p : left.on_purpose)
            {
                std::string joined;
                for (const std::string& f : p.fields)
                    joined += std::format("{}{}", joined.empty() ? "" : ",", f);
                if (!left_out_summary)
                    out.info("{}\t{}\t{}", p.kind == save::SkipKind::Rebuilt ? "rebuilt on load:" : "not needed:", p.name, joined);
            }
            out.info("{}classes: {}; fields: {}", left_out_summary ? std::format("{}\t", std::filesystem::path(p).filename().string()) : "", counts(left.totals.classes), counts(left.totals.fields));
            for (const auto& [sum, add] : { std::pair { &all.classes, left.totals.classes }, std::pair { &all.fields, left.totals.fields } })
            {
                sum->unread += add.unread;
                sum->skipped += add.skipped;
                sum->read += add.read;
            }
        }
        if (left_out_summary)
        {
            out.info("all {} saves\tclasses: {}; fields: {}", paths.size(), counts(all.classes), counts(all.fields));
            out.info("distinct\t{} classes unread somewhere ({} wholly untouched somewhere), {} class fields", classes.size(), untouched.size(), fields.size());
        }
        return 0;
    }

    // 3. Read the save and the people, world and rides in it.
    const char* path = paths.front();
    const auto raw = read_file(path);
    if (!raw)
    {
        out.error("{}: cannot read", path);
        return 1;
    }
    const auto file = save::read_save(std::as_bytes(std::span(*raw)), { .verify_checksum = false });
    if (!file)
    {
        out.error("{}: {}", path, save::to_string(file.error()));
        return 1;
    }
    const save::ObjectIndex index(&*file);
    const auto people = save::model::load_people(&*file, &index);
    const auto world_model = save::model::load_world(&*file, &index);
    const auto rides = save::model::load_rides(&*file, &index);
    if (!people || !world_model || !rides)
    {
        out.error("{}: cannot load people, world or rides", path);
        return 1;
    }

    // 4. Bring over the paths, guests, stalls and pools, as the game does. With --game, the stalls know what their
    // items are from the game's carried items, rather than from their names.
    std::optional<config::game::GameInstall> install;
    park::CarriedKinds carried; // What guests carry, telling empties from the rest
    if (game)
    {
        const auto game_path = std::filesystem::path(game);
        auto opened = config::game::open_game_install(&game_path);
        if (!opened)
        {
            out.error("{}: not the game's folder", game);
            return 1;
        }
        install = std::move(*opened);
        if (const auto folder = install->find("CarriedItems"))
            for (const std::filesystem::path& overlay_path : park::carried_overlays(&*folder))
                if (const auto overlay = ovl::Overlay::load(&overlay_path))
                    park::add_carried_kinds(&*overlay, &carried);
    }
    simulation::SimWorld world;
    if (moods != nullptr)
    {
        const auto text = read_file(moods);
        auto parsed = text ? simulation::parse_mood_tuning(std::string_view(text->data(), text->size()), &world.moods) : std::unexpected(std::string("cannot read it"));
        if (!parsed)
        {
            out.error("{}: {}", moods, parsed.error());
            return 2;
        }
        world.moods = *parsed;
    }
    world.seed = rct3::random::Seed { seed };
    simulation::import_paths(&world, world_model->paths, &world_model->terrain);
    const auto guests = simulation::import_guests(&world, &*people);
    const usize shops = simulation::import_stalls(&world, &*rides, &carried);
    const auto pool_map = park::pools::saved_pools(&*world_model, world_model->objects);
    simulation::import_pools(&world, &pool_map);

    // 5. With --game, what the park's objects and rides are, from their models: they stay empty without it.
    std::vector<std::optional<simulation::RideTiming>> timings;
    std::vector<std::optional<simulation::Coaster>> coasters(rides->rides.size());
    std::vector<std::optional<park::track::TrackCourse>> courses(rides->rides.size());
    std::vector<std::optional<u32>> guests_room;
    std::vector<std::optional<u32>> flags;                                                // Of each ride's item
    std::map<u64, simulation::PathItemKind> sights;                                       // Placed objects guests stop at
    std::map<u64, std::array<i32, 2>> gates;                                              // Park entrances, with the tiles each covers
    std::map<u64, f32> scenery;                                                           // What each placed object adds to the scenery round the paths
    std::map<u64, u32> facility_kinds;                                                    // Special attractions' kinds, by attraction
    park::object::ObjectModels piece_models;                                              // Each placed object's model
    std::vector<std::optional<park::track::TrackRules>> track_rules(rides->rides.size()); // Tracked rides' kinds' rules
    if (install)
    {
        if (awards)
        {
            std::string line;
            for (const auto& [theme, n] : simulation::themed_attractions(&*rides, world_model->objects, park::read_build_catalogue(&install->root())))
                line += std::format(" {} {:d}", theme, n);
            out.info("themes: rides and stalls carrying each:{}", line.empty() ? " none" : line);
        }
        // The folders the park's objects come from, as the game's folder spells them, and the overlays those
        // take assets from in turn.
        std::vector<std::string> folders;
        for (const save::model::PlacedObject& o : world_model->objects)
        {
            const std::string_view top = std::string_view(o.overlay).substr(0, o.overlay.find_first_of("/\\"));
            if (const auto found = top.empty() || top.size() == o.overlay.size() ? std::nullopt : install->find(top))
                if (!std::ranges::contains(folders, found->filename().string()))
                    folders.push_back(found->filename().string());
        }
        const auto views = folders | std::ranges::to<std::vector<std::string_view>>();
        park::AssetIndex assets = park::AssetIndex::scan(&install->root(), views);
        // Trains' files, for their cars' models
        for (const save::model::Ride& ride : rides->rides)
            for (const save::model::Train& train : ride.trains)
                if (const auto train_file = install->find(std::format("{}.common.ovl", train.overlay_path)))
                    (void)assets.add_file(&*train_file);
        std::set<std::string, std::less<>> tried_files;
        for (auto missing = assets.missing_references(); !missing.empty(); missing = assets.missing_references())
        {
            bool added = false;
            for (const std::string& reference : missing)
                if (tried_files.insert(reference).second)
                    if (const auto reference_file = install->find(std::format("{}.common.ovl", reference)))
                        added = assets.add_file(&*reference_file) || added;
            if (!added)
                break;
        }
        park::object::ModelLoader loader(&assets);
        for (const save::model::PlacedObject& o : world_model->objects)
        {
            const auto model = loader.load(o.symbol, o.overlay);
            if (model)
                scenery.emplace(o.id, simulation::scenery_weight(model->category, model->feature));
            if (model && simulation::sight_of(model->category, model->feature))
                sights.emplace(o.id, *simulation::sight_of(model->category, model->feature));
            else if (model && model->category == std::to_underlying(park::ItemCategory::ParkEntrance))
                gates.emplace(o.id, model->squares);
        }
        for (const save::model::Ride& ride : rides->rides)
            if (ride.kind == save::model::RideKind::Special)
                if (const auto ride_file = install->find(std::format("{}.common.ovl", ride.base.overlay_path)))
                    if (const auto kind = park::special_attraction_kind(&*ride_file, std::string_view(ride.base.symbol).substr(0, ride.base.symbol.find(':'))))
                        facility_kinds[ride.base.id] = *kind;
        std::map<std::string, std::optional<park::object::ObjectModel>, std::less<>> models;
        guests_room = simulation::ride_guests(&*rides, [&](std::string_view at) { return install->find(at); });
        flags = simulation::ride_flags(&*rides, [&](std::string_view at) { return install->find(at); });
        for (usize i = 0; i < rides->rides.size(); ++i)
            if (const auto ride_file = rides->rides[i].kind == save::model::RideKind::Tracked ? install->find(std::format("{}.common.ovl", rides->rides[i].base.overlay_path)) : std::nullopt)
                track_rules[i] = park::track::load_track_rules(&*ride_file, rides->rides[i].base.symbol);
        timings = simulation::flat_ride_timings(&*rides, world_model->objects, [&](const save::model::PlacedObject& o) -> const park::object::ObjectModel* {
            auto [at, added] = models.try_emplace(o.symbol);
            if (added)
                at->second = loader.load(o.symbol, o.overlay);
            return at->second ? &*at->second : nullptr;
        });
        // Each coaster's course, checked against where the save has its cars.
        for (const save::model::PlacedObject& o : world_model->objects)
            if (!piece_models.contains(park::object::model_key(&o)))
                if (auto model = loader.load(o.symbol, o.overlay))
                    piece_models.emplace(park::object::model_key(&o), std::move(*model));
        const park::object::Fitted unfitted;
        const usize roofed = simulation::import_cover(&world, [&](std::span<const glm::vec3> points) { return park::overheads(points, world_model->objects, &piece_models, &world_model->terrain, &unfitted); });
        out.info("paths under a roof {:d}, in the shade {:d} of {:d}", roofed, static_cast<usize>(std::ranges::count_if(world.paths.nodes(), &simulation::PathNode::shaded)), world.paths.nodes().size());
        std::map<std::string, std::optional<park::track::PieceCatalogue>, std::less<>> catalogues;
        for (usize ride_index = 0; ride_index < rides->rides.size(); ++ride_index)
        {
            const save::model::Ride& ride = rides->rides[ride_index];
            const auto course = park::track::track_course(
                &ride, world_model->objects, &piece_models, &world_model->terrain, &unfitted,
                [&](const save::model::TrackPiece& piece, const save::model::PlacedObject& object) -> std::optional<const park::track::PieceShape&> {
                    auto [at, added] = catalogues.try_emplace(object.overlay);
                    if (added)
                        if (const auto piece_file = install->find(std::format("{}.common.ovl", object.overlay)))
                            if (auto loaded = park::track::load_piece_catalogue(&*piece_file, object.overlay))
                                at->second = std::move(*loaded);
                    if (!at->second)
                        return std::nullopt;
                    return park::track::shape_named(&*at->second, piece.symbol);
                },
                track_rules[ride_index] ? track_rules[ride_index]->cars_run : park::track::CarsRun::OneWay);
            if (!course)
                continue;
            f32 worst = 0;
            usize cars = 0;
            for (const save::model::Train& train : ride.trains)
                for (const save::model::Car& car : train.cars)
                    if (car.position_valid)
                    {
                        worst = std::max(worst, glm::distance(park::track::course_point(&*course, car.distance.value), glm::vec3 { car.position[0], car.position[1], car.position[2] }));
                        ++cars;
                    }
            out.info("course {} closed {:d}: {:.1f} m (lap tested {:.1f} m), {:d} points; {:d} cars, farthest {:.2f} m off", ride.base.symbol, course->closed, static_cast<f64>(course->length()), static_cast<f64>(ride.stats.last_lap ? ride.stats.last_lap->ride_length.value : 0), course->points.size(), cars, static_cast<f64>(worst));
            if (car_places)
            {
                // Each piece's length on our course against the park's (from where it starts to where the next does).
                std::vector<std::pair<f32, std::string>> longer;
                const auto& pieces = ride.track->pieces;
                for (usize k = 0; k + 1 < course->piece_starts.size(); ++k)
                {
                    const save::model::TrackPiece& piece = pieces[course->first_piece + k];
                    const f32 ours = course->piece_starts[k + 1] - course->piece_starts[k];
                    const f32 saved = pieces[course->first_piece + k + 1].start_distance.value - piece.start_distance.value;
                    longer.emplace_back(ours - saved, piece.symbol.substr(0, piece.symbol.find(':')));
                }
                std::ranges::sort(longer, std::greater { }, [](const auto& l) { return std::abs(l.first); });
                std::string worst_pieces;
                for (const auto& [by, shape] : longer | std::views::take(3))
                    worst_pieces += std::format(" {} {:+.1f} cm", shape, static_cast<f64>(by * 100));
                f32 total = 0;
                for (const auto& l : longer)
                    total += l.first;
                out.info("  pieces {:d}: ours longer than the park's by {:+.1f} cm in all; most{}", longer.size() + 1, static_cast<f64>(total * 100), worst_pieces);
                for (const save::model::Train& train : ride.trains)
                {
                    std::string name = train.symbol;
                    if (name.ends_with(":rit"))
                        name.resize(name.size() - 4);
                    for (const save::model::Car& car : train.cars)
                    {
                        if (!car.position_valid || car.design_slot < 0)
                            continue;
                        auto [model, added] = models.try_emplace(std::format("{}#{}", name, car.design_slot));
                        if (added)
                            model->second = loader.load_car(name, train.overlay_path, static_cast<usize>(car.design_slot));
                        const auto piece = std::ranges::find(pieces, car.front_piece, &save::model::TrackPiece::id);
                        const auto on = static_cast<usize>(piece - pieces.begin());
                        if (!model->second || !model->second->car_fit || model->second->car_fit->link || piece == pieces.end() || on < course->first_piece || on - course->first_piece >= course->piece_starts.size())
                            continue;
                        // Stood by our track at the car's saved wheel distances, as given and moved by how far our
                        // start of its front piece is from the park's (which takes out the length gained before it).
                        const f32 shift = course->piece_starts[on - course->first_piece] - piece->start_distance.value;
                        const auto stood = [&](f32 by) {
                            park::object::CarFit fit = *model->second->car_fit;
                            fit.front_wheels = car.distance.value - car.front_wheel_distance;
                            fit.rear_wheels = car.distance.value - car.rear_wheel_distance;
                            save::model::Train one;
                            one.cars = { car };
                            park::track::stand_train(&*course, &one, std::span(&fit, 1), car.distance.value + by);
                            return one.cars.front();
                        };
                        const auto turn_of = [](const std::array<f32, 3>& v) {
                            const glm::vec3 axis { v[0], v[1], v[2] };
                            const f32 angle = glm::length(axis);
                            return angle > 1e-6f ? glm::angleAxis(angle, axis / angle) : glm::quat(1, 0, 0, 0);
                        };
                        const glm::vec3 saved { car.position[0], car.position[1], car.position[2] };
                        const save::model::Car ours = stood(0);
                        const save::model::Car anchored = stood(shift);
                        const glm::vec3 off = glm::vec3 { ours.position[0], ours.position[1], ours.position[2] } - saved;
                        const glm::vec3 way = park::track::course_direction(&*course, (car.front_wheel_distance + car.rear_wheel_distance) / 2);
                        const f32 along = glm::dot(off, way);
                        car_places->push_back(
                            {
                                .piece = piece->symbol.substr(0, piece->symbol.find(':')),
                                .ride = ride.base.symbol.substr(0, ride.base.symbol.find(':')),
                                .at = car.front_wheel_distance,
                                .off = glm::length(off),
                                .along = along,
                                .across = glm::length(off - along * way),
                                .anchored = glm::distance(glm::vec3 { anchored.position[0], anchored.position[1], anchored.position[2] }, saved),
                                .turn = glm::degrees(2 * std::acos(std::min(1.0f, std::abs(glm::dot(turn_of(ours.orientation), turn_of(car.orientation)))))),
                                .anchored_turn = glm::degrees(2 * std::acos(std::min(1.0f, std::abs(glm::dot(turn_of(anchored.orientation), turn_of(car.orientation)))))),
                            });
                    }
                }
            }
            coasters[ride_index] = simulation::coaster_of(&*course, &ride);
            // Its cars open and close at a station as their files have them, the train waiting on its slowest car.
            if (coasters[ride_index] && !ride.trains.empty())
            {
                const save::model::Train& train = ride.trains.front();
                const std::string name = train.symbol.ends_with(":rit") ? train.symbol.substr(0, train.symbol.size() - 4) : train.symbol;
                std::array<f32, 4> slowest { };
                for (const save::model::Car& car : train.cars)
                {
                    if (car.design_slot < 0)
                        continue;
                    auto [model, added] = models.try_emplace(std::format("{}#{}", name, car.design_slot));
                    if (added)
                        model->second = loader.load_car(name, train.overlay_path, static_cast<usize>(car.design_slot));
                    for (usize i = 0; model->second && i < slowest.size(); ++i)
                        slowest[i] = std::max(slowest[i], model->second->station_motions[i]);
                }
                coasters[ride_index]->opening = { slowest[0] + slowest[1] };
                coasters[ride_index]->closing = { slowest[2] + slowest[3] };
            }
            courses[ride_index] = *course;
            const auto lap = coasters[ride_index] ? simulation::lap_seconds(*coasters[ride_index]) : std::nullopt;
            if (ride.stats.last_lap)
            {
                const simulation::Ratings ours = simulation::rate(&simulation::builtin_rating_model(), ride.base.symbol, &*ride.stats.last_lap);
                out.info("  rated {:.1f}/{:.1f}/{:.1f} from its test, saved {:.1f}/{:.1f}/{:.1f}", static_cast<f64>(ours.excitement), static_cast<f64>(ours.intensity), static_cast<f64>(ours.nausea), static_cast<f64>(ride.assessment.excitement), static_cast<f64>(ride.assessment.intensity), static_cast<f64>(ride.assessment.nausea));
            }
            out.info(
                "  lap {:.1f} s (tested {:.1f} s); train {:.1f} m mass {:.0f} friction {:.3f} / {:.3f}", static_cast<f64>(lap.value_or(-1)), static_cast<f64>(ride.stats.last_lap ? ride.stats.last_lap->ride_time.value : 0), static_cast<f64>(coasters[ride_index] ? coasters[ride_index]->train_length : 0), static_cast<f64>(ride.trains.empty() ? 0 : ride.trains[0].mass), static_cast<f64>(ride.trains.empty() ? 0 : ride.trains[0].static_friction),
                static_cast<f64>(ride.trains.empty() ? 0 : ride.trains[0].dynamic_friction));
        }
        if (car_places)
        {
            // By piece shape, then all together: how far each car stands from where the park has it, in cm and degrees.
            std::map<std::string, std::vector<const CarPlace*>> by_piece;
            if (car_places->empty())
            {
                out.error("car places: no saved car stands on a course");
                return 1;
            }
            for (const CarPlace& place : *car_places)
            {
                by_piece[place.piece].push_back(&place);
                by_piece["(all)"].push_back(&place);
            }
            const auto spread = [](std::vector<const CarPlace*> places, f32 CarPlace::* field, f32 scale) {
                std::ranges::sort(places, { }, [&](const CarPlace* p) { return std::abs(p->*field); });
                return std::format("{:7.2f} {:7.2f}", std::abs(places[places.size() / 2]->*field) * scale, std::abs(places.back()->*field) * scale);
            };
            out.info("car places: piece, cars, then median and max of: cm off, along, across, cm off from the piece's start, deg turned, deg turned from the piece's start");
            for (const auto& [piece, places] : by_piece)
                out.info("  {:40} {:4d}  {}  {}  {}  {}  {}  {}", piece, places.size(), spread(places, &CarPlace::off, 100), spread(places, &CarPlace::along, 100), spread(places, &CarPlace::across, 100), spread(places, &CarPlace::anchored, 100), spread(places, &CarPlace::turn, 1), spread(places, &CarPlace::anchored_turn, 1));
            for (const CarPlace& p : *car_places)
                out.info("  car {} {} {:.2f} m: {:.2f} {:.2f} {:.2f} {:.2f} cm {:.2f} {:.2f} deg", p.ride, p.piece, static_cast<f64>(p.at), static_cast<f64>(p.off * 100), static_cast<f64>(p.along * 100), static_cast<f64>(p.across * 100), static_cast<f64>(p.anchored * 100), static_cast<f64>(p.turn), static_cast<f64>(p.anchored_turn));
            std::vector<const CarPlace*> worst = by_piece["(all)"];
            std::ranges::sort(worst, std::greater { }, &CarPlace::anchored);
            for (const CarPlace* p : worst | std::views::take(10))
                out.info("  worst from the piece's start: {} on {} at {:.1f} m: {:.2f} cm, {:.2f} deg ({:.2f} cm off as given)", p->ride, p->piece, static_cast<f64>(p->at), static_cast<f64>(p->anchored * 100), static_cast<f64>(p->anchored_turn), static_cast<f64>(p->off * 100));
            return 0;
        }
        for (usize i = 0; i < timings.size(); ++i)
            if (timings[i])
                out.info("flat ride {}: {:d} seats, {:.1f} s", rides->rides[i].base.symbol, timings[i]->seats, static_cast<f64>(timings[i]->start + static_cast<f32>(timings[i]->loops) * timings[i]->run + timings[i]->stop));
    }

    // 6. The rides, and what joins them to the paths and each other.
    auto ride_entities = simulation::import_rides(&world, &*rides, timings, coasters, guests_room);
    for (usize i = 0; i < ride_entities.size(); ++i)
        if (ride_entities[i] == entt::null && courses[i])
        {
            ride_entities[i] = simulation::import_climb_slide(&world, &rides->rides[i], &*courses[i]);
            if (ride_entities[i] == entt::null)
                ride_entities[i] = simulation::import_walk_through(&world, &rides->rides[i], &*courses[i], guests_room[i]);
        }
    usize untested = 0;
    for (usize i = 0; i < ride_entities.size(); ++i)
        if (auto* cycle = ride_entities[i] == entt::null || !track_rules[i] ? nullptr : world.registry.try_get<simulation::CycleRide>(ride_entities[i]))
        {
            cycle->untested = park::track::awaits_first_lap(&(*track_rules[i]), &rides->rides[i]);
            untested += cycle->untested;
        }
    simulation::bar_children(&world, ride_entities, flags);
    // Boats keep off water where scenery stands in it and pass under the paths' decks, as in the game.
    park::path::SolidTiles boat_obstacles = park::path::solid_tiles(world_model->objects, &piece_models, &world_model->terrain);
    park::path::add_path_decks(&boat_obstacles, world_model->paths, &world_model->terrain);
    simulation::import_boats(&world, &*rides, ride_entities, courses, &world_model->terrain, world_model->water.bodies, &boat_obstacles);
    simulation::link_stations(&world, ride_entities, courses, &world_model->terrain);
    const auto ride_count = static_cast<usize>(std::ranges::count_if(ride_entities, [](entt::entity e) { return e != entt::null; }));

    // 7. How far the paths' heights are from where the save stands its guests, as a check on both.
    {
        std::vector<f32> gaps;
        for (const auto [_, pose] : world.registry.view<const simulation::Pose>().each())
            if (const auto at = world.paths.nearest(pose.position))
                gaps.push_back(std::abs(world.paths.centre(*at).y - pose.position.y));
        std::ranges::sort(gaps);
        if (!gaps.empty())
            out.info("height gap to saved guests: median {:.3f}, 90% {:.3f}, max {:.3f}", gaps[gaps.size() / 2], gaps[gaps.size() * 9 / 10], gaps.back());
    }

    // 8. Guests where the save left them, then staff, litter and the objects round the paths.
    const usize walking = simulation::start_guests(&world);
    const usize queued = simulation::keep_saved_queue_order(&world, &*people, guests, &*rides, ride_entities);
    const usize seated = simulation::board_saved_riders(&world, &*people, guests, &*rides, ride_entities);
    const usize waited = simulation::keep_saved_errands(&world, &*people, guests);
    const usize swimmers = simulation::resume_saved_swimmers(&world, &*people, guests);
    const usize parties = simulation::import_parties(&world, &*people, guests);
    const auto park_model = save::model::load_park(&*file, &index);
    const simulation::park::ParkState state = simulation::park::park_state(park_model ? &*park_model : nullptr, &*world_model);
    const usize litter = simulation::import_litter(&world, &*people, state.time);
    // The benches the park lists and any other bench it has, each seating as many as its model has seats for.
    std::vector<u64> benches = world_model->benches;
    std::unordered_map<u64, usize> seats;
    for (const save::model::PlacedObject& o : world_model->objects)
    {
        const auto model = piece_models.find(park::object::model_ref(&o));
        if (o.hidden || model == piece_models.end() || model->second.category != std::to_underlying(park::ItemCategory::Bench))
            continue;
        seats[o.id] = model->second.seat_places.size();
        if (!std::ranges::contains(benches, o.id))
            benches.push_back(o.id);
    }
    const usize items = simulation::import_path_items(&world, world_model->objects, world_model->bins, benches, world_model->signs);
    simulation::import_flower_beds(&world, world_model->objects, world_model->flower_beds, [&](const save::model::PlacedObject& o) {
        const auto model = piece_models.find(park::object::model_ref(&o));
        return model != piece_models.end() ? model->second.water_capacity : std::nullopt;
    });
    for (auto [e, item] : world.registry.view<simulation::PathItem>().each())
        if (const auto bench = seats.find(item.object); bench != seats.end() && bench->second > 0)
            item.seats = static_cast<u8>(std::min<usize>(bench->second, 255));
    for (const save::model::PlacedObject& o : world_model->objects)
        if (const auto wall = park::edge_wall(&o, &piece_models, &world_model->terrain))
            simulation::set_wall(&world, &*wall, true);
    const usize facilities = simulation::import_facilities(&world, &*rides, [&](const save::model::Ride& ride) -> std::optional<u32> {
        const auto found = facility_kinds.find(ride.base.id);
        return found != facility_kinds.end() ? std::optional(found->second) : std::nullopt;
    });
    const usize galleries = simulation::import_galleries(&world, &*rides, &world_model->enclosures);
    const save::model::RawParts raw_parts = save::model::read_raw_parts(&*file, &index);
    simulation::import_ride_events(&world, &raw_parts, [&](u64 id) -> std::optional<units::Seconds> {
        const auto o = std::ranges::find(world_model->objects, id, &save::model::PlacedObject::id);
        const auto model = o == world_model->objects.end() ? piece_models.end() : piece_models.find(park::object::model_ref(&*o));
        return model == piece_models.end() || model->second.animation_seconds.empty() ? std::nullopt : std::optional(units::Seconds { model->second.animation_seconds.front() });
    });
    const usize thoughts = simulation::keep_saved_thoughts(&world, &*people, guests, state.time);
    const usize sight_count = simulation::import_sights(&world, world_model->objects, [&](const save::model::PlacedObject& o) {
        const auto found = sights.find(o.id);
        return found != sights.end() ? std::optional(found->second) : std::nullopt;
    });
    simulation::import_item_setups(&world, world_model->item_setups);
    simulation::import_scenery(&world, world_model->objects, [&](const save::model::PlacedObject& o) {
        const auto found = scenery.find(o.id);
        return found != scenery.end() ? found->second : 0.0f;
    });
    const bool gate = simulation::import_gate(
                          &world, world_model->objects,
                          [&](const save::model::PlacedObject& o) {
                              const auto found = gates.find(o.id);
                              return found != gates.end() ? std::optional(found->second) : std::nullopt;
                          })
        != entt::null;
    simulation::keep_staff_in(&world, &world_model->terrain);
    for (auto [e, gate_of] : world.registry.view<simulation::ParkGate>().each())
        gate_of.closed = park_model && park_model->has_park && !park_model->park.flags.has(save::model::ParkFlag::Open);
    if (park_model && park_model->group_mix)
        simulation::import_party_mix(&world, &*park_model->group_mix);
    const auto staff = simulation::import_staff(&world, &*people);
    const usize uses = simulation::resume_saved_uses(&world, &*people, guests, staff, world_model->use_points, &carried);
    simulation::import_passport_rules(&world, &*people, world_model->use_points, &carried);
    const simulation::SavedZoo zoo {
        .people = &*people,
        .guests = guests,
        .staff = staff,
        .objects = world_model->objects,
        .grid = &world_model->terrain,
        .enclosures = &world_model->enclosures,
        .fence_upkeep = world_model->fence_upkeep,
        .squares_of = [&](const save::model::PlacedObject* o) -> std::optional<std::array<i32, 2>> {
            const auto model = piece_models.find(park::object::model_key(o));
            return model != piece_models.end() ? std::optional(model->second.squares) : std::nullopt;
        },
        .name = [](const save::model::ZooAnimal*) { return std::string { }; }, // No language files here
        .now = park_model ? park_model->clock.time : 0.0f,
    };
    simulation::import_saved_zoo(&world, &zoo);
    // The animals walk the enclosures' tiles, as in the app.
    // shortcut: no breeding, water or land surfaces here (they need the game's data); read them with --game if a run needs them.
    save::model::EnclosureMap enclosures = world_model->enclosures;
    const save::model::TerrainGrid& terrain = world_model->terrain;
    const auto tile_of = [&](glm::vec2 p) { return glm::ivec2 { static_cast<i32>(std::floor((p.x - terrain.origin_x) / terrain.tile_size_x)), static_cast<i32>(std::floor((p.y - terrain.origin_z) / terrain.tile_size_z)) }; };
    const simulation::AnimalGround animal_ground {
        .height = [&](glm::vec2 p) { return terrain.height_at(p.x, p.y).value_or(0.0f); },
        .enclosure = [&](glm::vec2 p) { return enclosures.at(tile_of(p).x, tile_of(p).y); },
        .somewhere = [&](std::optional<i32> which, random::RandomState& dice) -> std::optional<glm::vec2> {
            const auto tiles = static_cast<u64>(std::ranges::count(enclosures.tiles, which));
            if (tiles == 0)
                return std::nullopt;
            for (u64 i = 0, pick = random::below(&dice, tiles); i < enclosures.tiles.size(); ++i)
                if (enclosures.tiles[i] == which && pick-- == 0)
                    return glm::vec2 { terrain.origin_x + (static_cast<f32>(i % static_cast<usize>(enclosures.cols)) + static_cast<f32>(random::unit(&dice))) * terrain.tile_size_x, terrain.origin_z + (static_cast<f32>(i / static_cast<usize>(enclosures.cols)) + static_cast<f32>(random::unit(&dice))) * terrain.tile_size_z };
            return std::nullopt;
        },
        .tiles = [&](i32 which) { return park::enclosure_size(&enclosures, which); },
        .name = [](const simulation::Animal&, std::optional<const simulation::Animal&>) { return std::string { }; },
        .grid = { .origin = { terrain.origin_x, terrain.origin_z }, .size = { terrain.tile_size_x, terrain.tile_size_z }, .cols = enclosures.cols, .rows = enclosures.rows },
    };
    std::vector<simulation::EnclosureSite> enclosure_sites(enclosures.fences.size());
    for (const std::optional<i32>& t : enclosures.tiles)
        if (t && static_cast<usize>(*t) < enclosure_sites.size())
            ++enclosure_sites[static_cast<usize>(*t)].tiles;
    std::map<entt::entity, f32> saved_social; // As the save left each animal, to weigh the first tick's against
    for (const auto [e, animal] : world.registry.view<const simulation::Animal>().each())
        saved_social[e] = 1 - animal.loneliness.value;
    simulation::park::ParkMessages animal_messages;
    out.info("facilities {:d}  galleries {:d}  sights {:d}  gate {}  guests back at a use {:d}  animals {:d}", facilities, galleries, sight_count, gate ? "yes" : "none", uses, world.registry.view<const simulation::Animal>().size());

    // 9. The park's time of day, as its file left it, run through every hour.
    simulation::DayWindow hours;
    if (park_model && park_model->has_park)
        hours = simulation::opening_hours(park_model->park.opening_minutes, park_model->park.closing_minutes);
    simulation::DayClock day = simulation::start_day(world_model->time ? std::optional(world_model->time->day_fraction) : std::nullopt, simulation::day_window(simulation::day_mode(world_model->time ? world_model->time->day_night_mode : std::nullopt), hours), simulation::DayTransition::Instant);
    if (whole_day)
        day.window = { };

    // 10. With --patrol, each handyman and mechanic patrols the tiles round where they start, in place of any patrol from the save.
    usize patrolled = 0;
    if (patrol)
        for (const auto [e, member, stride] : world.registry.view<const simulation::Staff, const simulation::Stride>().each())
        {
            if ((member.role != simulation::StaffRole::Handyman && member.role != simulation::StaffRole::Mechanic) || stride.to.value >= world.paths.nodes().size())
                continue;
            const simulation::PathTileSpot at = world.paths.nodes()[stride.to.value].tile;
            simulation::staff::Patrol area;
            for (i32 col = -4; col <= 4; ++col)
                for (i32 row = -4; row <= 4; ++row)
                    area.tiles.emplace_back(at.col + col, at.row + row);
            world.registry.emplace_or_replace<simulation::staff::Patrol>(e, std::move(area));
            ++patrolled;
        }

    // 11. How the coasters feel by day and in the dark, to teens and to families.
    {
        f32 rated = 0;
        usize coaster_count = 0;
        for (const auto [e, ride, trains] : world.registry.view<const simulation::CycleRide, const simulation::Trains>().each())
        {
            rated += ride.excitement.value;
            ++coaster_count;
        }
        if (coaster_count > 0)
        {
            using enum simulation::AgeGroup;
            rated /= static_cast<f32>(coaster_count);
            out.info("coasters' excitement: by day {:.2f}; at night {:.2f} to teens, {:.2f} to families", static_cast<f64>(rated), static_cast<f64>(simulation::felt_excitement(rated, true, Teen, true)), static_cast<f64>(simulation::felt_excitement(rated, true, Adult, true)));
        }
    }

    // 12. The park's own weather, unless another is asked for, its money and what draws guests in.
    world.registry.ctx().insert_or_assign(simulation::Daylight { day.time });
    {
        auto& sky = world.registry.ctx().insert_or_assign(simulation::park::guest_weather(&state));
        const bool has_finance = park_model && park_model->has_finance;
        const i64 fee = has_finance ? park_model->finance.entrance_fee : 0;
        world.registry.ctx().insert_or_assign(simulation::Charges { .loan = state.loan, .rate = has_finance ? park_model->finance.interest_rate_percent : 0 });
        const auto& draw = world.registry.ctx().insert_or_assign(simulation::Draw { .entrance_fee = { fee }, .pool_squares = static_cast<u32>(world_model->pool_water.size()), .rating = state.rating, .guest_cash = { has_finance ? park_model->finance.average_guest_cash : 0 }, .guest_bank = { has_finance ? park_model->finance.average_guest_bank_funds : 0 }, .free_rides = has_finance && park_model->finance.free_rides() });
        if (park_model && park_model->has_park)
        {
            // How the park's guests come in: its own settings.
            auto& settings = world.registry.ctx().get<simulation::Draw>();
            settings.start_happiness = park_model->park.initial_happiness;
            settings.start_food = park_model->park.initial_hunger;
            settings.start_drink = park_model->park.initial_thirst;
            settings.generation_rate = park_model->park.guest_generation_rate;
        }
        if (weather == "rain" || weather == "storm")
            sky = simulation::Weather { .rain = true, .storm = weather == "storm", .temperature = { 15 } };
        else if (weather == "hot" || weather == "cold")
            sky = simulation::Weather { .sunny = weather == "hot", .temperature = { weather == "hot" ? 35.0f : 2.0f } };
        out.info("weather: {}{}{}, {:.0f} degrees; {:.1f} guests an hour come in", sky.rain ? "rain" : "dry", sky.storm ? " (storm)" : "", sky.sunny ? ", sunny" : "", static_cast<f64>(sky.temperature.value), simulation::arrivals_per_second(sky) * 3600);
        const u32 ideal = simulation::ideal_guests(&world);
        const units::Money fair = simulation::fair_entrance_fee(&world);
        out.info("room for {:d} guests; entrance fee {:d} against {:d} fair; arrivals x{:.2f} with the park empty", ideal, static_cast<i64>(fee), static_cast<i64>(fair.value), simulation::drawn(&draw, 0, ideal, fair));
    }

    // 13. What came over, all told.
    {
        const auto broken_rides = std::ranges::count_if(world.registry.view<const simulation::Upkeep>(), [&](entt::entity e) { return world.registry.get<simulation::Upkeep>(e).broken; });
        out.info("breakdowns going on, by kind:{}", breakdown_kinds(&world.registry));
        out.info("litter {:d}  path items {:d}  rides broken down {:d}  staff on the paths {:d} of {:d}", litter, items, broken_rides, static_cast<usize>(std::ranges::count_if(staff, [](entt::entity e) { return e != entt::null; })), staff.size());
        for (const auto& stall : rides->stalls)
            for (const auto& item : stall.items)
                out.info("stall {} [{}] sells {} ({})", stall.base.name, stall.base.symbol, item.name, item.kind_symbol);
        out.info("paths {:d}  shops {:d}  rides {:d} ({:d} untested)  guests walking {:d}  queued in the park's order {:d} ({:d} waited a while)  seated {:d}  swimming {:d}  parties {:d}  thoughts kept {:d}", world.paths.nodes().size(), shops, ride_count, untested, walking, queued, waited, seated, swimmers, parties, thoughts);
    }

    // 14. Groups of path tiles joined to each other, to spot paths the import failed to join.
    {
        const auto& nodes = world.paths.nodes();
        std::vector<usize> group(nodes.size(), 0);
        std::vector<usize> sizes;
        for (usize s = 0; s < nodes.size(); ++s)
        {
            if (group[s] != 0)
                continue;
            sizes.push_back(0);
            std::vector<usize> open { s };
            group[s] = sizes.size();
            while (!open.empty())
            {
                const usize at = open.back();
                open.pop_back();
                ++sizes.back();
                for (const auto n : nodes[at].next)
                    if (n && group[n->value] == 0)
                    {
                        group[n->value] = sizes.size();
                        open.push_back(n->value);
                    }
            }
        }
        std::ranges::sort(sizes, std::greater { });
        std::string line = std::format("path groups {}, largest", sizes.size());
        for (usize i = 0; i < std::min<usize>(sizes.size(), 8); ++i)
            line += std::format(" {}", sizes[i]);
        out.info("{}", line);
    }

    // 15. What the run keeps count of as it goes.
    // Rides with more than one train: the closest any train came to the back of the one ahead, and how many
    // laps each train finished.
    struct Fleet
    {
        f32 closest = std::numeric_limits<f32>::infinity();
        std::vector<u32> laps;
        std::vector<f32> travelled;
    };
    std::map<entt::entity, Fleet> fleets;
    for (const auto [e, trains] : world.registry.view<const simulation::Trains>().each())
        if (trains.trains.size() > 1)
            fleets[e] = { .laps = std::vector<u32>(trains.trains.size()), .travelled = std::vector<f32>(trains.trains.size()) };
    // Litter dropped and swept, bins emptied and things mended over the run.
    struct Tally
    {
        usize dropped = 0, swept = 0, emptied = 0, mended = 0, repaired = 0, inspected = 0, sat = 0, watched = 0, sick = 0, sick_by_exit = 0;
        std::set<simulation::NodeId> exits;
        bool counting = true; // Off while a reload clears the park and fills it again
        void linger(entt::registry& r, entt::entity e)
        {
            if (counting)
                ++(r.get<simulation::Linger>(e).at == simulation::PathItemKind::Bench ? sat : watched);
        }
        void drop(entt::registry& r, entt::entity e)
        {
            if (!counting)
                return;
            ++dropped;
            if (const auto& piece = r.get<simulation::Litter>(e); piece.vomit)
            {
                ++sick;
                sick_by_exit += exits.contains(piece.node);
            }
        }
        void sweep(entt::registry&, entt::entity)
        {
            swept += counting;
        }
    } tally;
    for (const auto [e, ride, attraction] : world.registry.view<const simulation::CycleRide, const simulation::Attraction>().each())
        if (const auto exit = ride.exit.or_else([&] { return attraction.entrance; }))
            tally.exits.insert(*exit);
    world.registry.on_construct<simulation::Litter>().connect<&Tally::drop>(tally);
    world.registry.on_destroy<simulation::Litter>().connect<&Tally::sweep>(tally);
    world.registry.on_construct<simulation::Linger>().connect<&Tally::linger>(tally);
    struct ItemWas
    {
        f32 bin_contents = 0;
        bool broken = false;
    };
    struct RideWas
    {
        f32 since_inspection = 0;
        bool broken = false;
    };
    std::map<entt::entity, ItemWas> item_was;
    std::map<entt::entity, RideWas> ride_was;
    usize squares = 0; // Diagonals across squares of paths, each counted from both ends
    for (const simulation::PathNode& node : world.paths.nodes())
        squares += static_cast<usize>(std::ranges::count_if(node.corner, [](std::optional<simulation::NodeId> c) { return c.has_value(); }));
    usize stepping = 0;
    usize across = 0; // Of the guests' steps between tiles, tick by tick, those on a diagonal
    usize strays = 0; // Ticks a patrolled staff member walked outside their area on no job and not on the way back

    // With --json-every: the park and every guest in it now, on one line.
    const auto print_json = [&] {
        const auto paid = [&](const auto* by_line) { return by_line ? std::ranges::fold_left(by_line->paid, i64 { 0 }, [](i64 sum, units::Money m) { return sum + m.value; }) : 0; };
        const auto* payroll = world.registry.ctx().find<simulation::Payroll>();
        const auto* charges = world.registry.ctx().find<simulation::Charges>();
        const i64 spent = paid(world.registry.ctx().find<simulation::Supplies>()) + (payroll ? payroll->paid.value : 0) + (charges ? charges->interest.value + charges->running.value : 0);
        nlohmann::json guests_json = nlohmann::json::array();
        for (const auto [_, visitor, needs, mood, wallet] : world.registry.view<const simulation::Visitor, const simulation::Needs, const simulation::Mood, const simulation::Wallet>(entt::exclude<simulation::Left>).each())
            guests_json.push_back({ { "name", visitor.name }, { "hunger", needs.hunger.value }, { "thirst", needs.thirst.value }, { "bladder", needs.bladder.value }, { "happiness", mood.happiness.value }, { "energy", mood.energy.value }, { "nausea", mood.nausea.value }, { "cash", wallet.cash.value } });
        const auto& sky = world.registry.ctx().get<simulation::Weather>();
        const nlohmann::json line { { "seconds", static_cast<f64>(world.tick) * simulation::kTickSeconds }, { "calendar", state.time }, { "cash", state.cash ? nlohmann::json(state.cash->value + paid(world.registry.ctx().find<simulation::Receipts>()) - spent) : nlohmann::json() }, { "rating", state.rating ? nlohmann::json(*state.rating) : nlohmann::json() }, { "temperature", sky.temperature.value }, { "rain", sky.rain }, { "guests", std::move(guests_json) } };
        out.info("json {}", line.dump());
    };
    const u32 json_ticks = json_every ? std::max(simulation::ticks(*json_every), 1u) : 0;
    if (json_every)
        print_json();

    // 16. Run, a tick at a time, printing who is in the park every hour.
    const auto workers = threads > 1 ? std::make_unique<simulation::Workers>(threads - 1) : nullptr;
    const u32 steps = simulation::ticks(seconds);
    if (profile)
        profiling::register_thread("Main");
    const auto start = std::chrono::steady_clock::now();
    for (u32 i = 0; i < steps; ++i)
    {
        for (const auto [g, stride, needs] : world.registry.view<const simulation::Stride, const simulation::Needs>().each())
        {
            if (stride.from == stride.to || stride.from.value >= world.paths.nodes().size())
                continue;
            ++stepping;
            across += std::ranges::contains(world.paths.nodes()[stride.from.value].corner, stride.to);
        }
        for (const auto [e, member, stride, area] : world.registry.view<const simulation::Staff, const simulation::Stride, const simulation::staff::Patrol>().each())
            strays += member.ride == entt::null && stride.route.empty() && stride.from != stride.to && !area.covers(world.paths.nodes()[stride.to.value].tile);
        const auto hour = static_cast<i32>(day.time * simulation::kHoursPerDay);
        simulation::advance(&day, simulation::kTickSeconds);
        world.registry.ctx().insert_or_assign(simulation::Daylight { day.time });
        if (const auto now = static_cast<i32>(day.time * simulation::kHoursPerDay); now != hour)
        {
            std::array<usize, 3> in { };
            for (const auto [_, visitor] : world.registry.view<const simulation::Visitor>(entt::exclude<simulation::Left>).each())
                ++in[static_cast<usize>(visitor.age)];
            // At a pool (changing, swimming, or on its slides and river) and walking to one.
            usize to_pool = 0;
            for (const auto [_, errand] : world.registry.view<const simulation::Errand>(entt::exclude<simulation::Left>).each())
                if (errand.kind == simulation::ErrandKind::Heading && world.registry.valid(errand.target))
                    to_pool += world.registry.all_of<simulation::PoolDoor>(errand.target);
            const auto swimming = static_cast<usize>(std::ranges::distance(world.registry.view<const simulation::Swimmer>(entt::exclude<simulation::Left>)));
            const auto& turnstile = world.registry.ctx().emplace<simulation::Turnstile>();
            out.info("{:02d}:00{} in the park: {:d} children, {:d} teens, {:d} adults; came {:d}/{:d}/{:d}, went {:d}/{:d}/{:d}; at a pool {:d}, going to one {:d}", now, simulation::is_night(day.time) ? " (dark)" : "", in[0], in[1], in[2], turnstile.in[0], turnstile.in[1], turnstile.in[2], turnstile.out[0], turnstile.out[1], turnstile.out[2], swimming, to_pool);
        }
        profiling::section("Step", [&] { simulation::step(&world, core::maybe(workers.get())); });
        if (!saved_social.empty())
            profiling::section("Animals", [&] {
                (void)simulation::step_animals(&world, &animal_ground, { simulation::kTickSeconds }, &animal_messages);
                simulation::step_animal_care(&world, enclosure_sites, { simulation::kTickSeconds }, &animal_messages);
                (void)simulation::step_fence_wear(&world, &enclosures, &animal_ground, [](std::string_view) { return 0.0f; }, { simulation::kTickSeconds }, &animal_messages);
                if (i == 0)
                {
                    f32 most = 0, sum = 0;
                    for (const auto& [e, was] : saved_social)
                        if (const auto* animal = world.registry.try_get<const simulation::Animal>(e))
                        {
                            const f32 off = std::abs(1 - animal->loneliness.value - was);
                            most = std::max(most, off);
                            sum += off;
                        }
                    out.info("animals: company against the save's over {:d}: mean off {:.4f}, most {:.4f}", saved_social.size(), sum / static_cast<f32>(saved_social.size()), most);
                }
            });
        profiling::capture_frame();
        if (json_every && world.tick % json_ticks == 0)
            print_json();
        if (hash_every > 0u && world.tick % *hash_every == 0)
            out.info("hash tick {:d}: {:016x}", world.tick, simulation::fingerprint(&world));
        if (std::ranges::contains(reload_at, world.tick))
        {
            for (const std::string_view lost : simulation::untagged_components(&world.registry))
                out.warning("reload at tick {:d}: {} is not kept", world.tick, lost);
            const auto bytes = parkfile::write_park_file(&world);
            tally.counting = false;
            const auto read = parkfile::read_park_file(bytes, &world);
            tally.counting = true;
            if (!read)
            {
                out.error("reload at tick {:d}: {}", world.tick, read.error());
                return 1;
            }
            out.info("reloaded at tick {:d} from {:d} bytes", world.tick, bytes.size());
        }
        for (const auto [e, item] : world.registry.view<const simulation::PathItem>().each())
        {
            const auto* bin = world.registry.try_get<simulation::Bin>(e);
            const ItemWas was = item_was[e];
            tally.emptied += bin != nullptr && bin->contents < was.bin_contents;
            tally.mended += was.broken && !item.broken;
            item_was[e] = { .bin_contents = bin != nullptr ? bin->contents : 0.0f, .broken = item.broken };
        }
        for (const auto [e, upkeep] : world.registry.view<const simulation::Upkeep>().each())
        {
            const f32 now = upkeep.since_inspection.value_or(units::Seconds { }).value;
            const RideWas was = ride_was.try_emplace(e, RideWas { .since_inspection = now, .broken = upkeep.broken }).first->second;
            tally.repaired += was.broken && !upkeep.broken;
            tally.inspected += !was.broken && now < was.since_inspection;
            ride_was[e] = { .since_inspection = now, .broken = upkeep.broken };
        }
        for (auto& [e, fleet] : fleets)
        {
            const auto& trains = world.registry.get<simulation::Trains>(e).trains;
            for (usize t = 0; t < trains.size(); ++t)
            {
                fleet.closest = std::min(fleet.closest, simulation::room_ahead(trains, t) + simulation::kBlockGap);
                fleet.laps[t] += trains[t].travelled < fleet.travelled[t];
                fleet.travelled[t] = trains[t].travelled;
            }
        }
    }

    // 17. How long that took, with the last fingerprint and the profiler's table when asked for.
    {
        const f64 took = std::chrono::duration<f64>(std::chrono::steady_clock::now() - start).count();
        if (hash_every)
            out.info("hash end tick {:d}: {:016x}", world.tick, simulation::fingerprint(&world));
        out.info("ran {:d} ticks ({:.0f} s of park time) in {:.3f} s, {:.1f} us a tick", steps, seconds, took, took * 1e6 / std::max(steps, 1u));
        if (profile)
        {
            // Over the whole run: the profiler's own table keeps only its last ticks.
            std::string tsv = "scope\tcalls\ttotalMs\tmeanMs";
            for (const profiling::ScopeStats& s : profiling::stats())
                tsv += std::format("\n{}\t{:d}\t{:.3f}\t{:.6f}", s.name, s.calls, s.total, s.calls > 0 ? s.total / static_cast<f64>(s.calls) : 0.0);
            out.info("{}", tsv);
        }
    }

    // 18. Each train fleet, then each ride and shop: who came, what they paid and who waits.
    auto& r = world.registry;
    for (const auto& [e, fleet] : fleets)
    {
        std::string line = std::format("  {:<28} {} trains, closest {:.2f} m, laps", r.get<simulation::Attraction>(e).name, fleet.laps.size(), fleet.closest);
        for (const u32 d : fleet.laps)
            line += std::format(" {}", d);
        out.info("{}", line);
    }
    for (const auto [e, a] : r.view<const simulation::Attraction>().each())
    {
        const auto* shop = r.try_get<simulation::Shop>(e);
        constexpr std::array kProducts { "drink", "food", "toilet", "cash", "aid", "brolly", "map", "gift", "suncream" };
        static_assert(kProducts.size() == std::to_underlying(simulation::Product::SunCream) + 1);
        const char* sells = !shop ? "ride" : kProducts[static_cast<usize>(shop->product)];
        usize suits = 0; // Guests whose taste takes in a ride's intensity
        const auto* ride = r.try_get<simulation::CycleRide>(e);
        if (ride)
            for (const auto [_, taste] : r.view<const simulation::Taste>(entt::exclude<simulation::Left>).each())
                suits += taste.least.value <= ride->intensity.value && ride->intensity.value <= taste.most.value;
        std::string line = std::format("  {:<28} {:<6} customers {:5}  income {:8.2f}  suits {}", a.name, sells, a.customers, static_cast<f64>(a.income.value) / 100, suits);
        if (ride)
        {
            line += std::format("  queue {} on {} tiles{}", ride->queue.size(), ride->line.size(), a.open ? "" : "  closed");
            // On a ride with more than one station: by station, those queueing, and those riding from and to it.
            if (!ride->stops.empty())
            {
                std::vector<std::array<usize, 3>> at(1 + ride->stops.size());
                for (usize s = 0; s < at.size(); ++s)
                    at[s][0] = s == 0 ? ride->queue.size() : ride->stops[s - 1].queue.size();
                for (const auto [_, errand] : r.view<const simulation::Errand>().each())
                    if (errand.target == e && errand.kind == simulation::ErrandKind::Riding && errand.station < at.size() && errand.off < at.size())
                        ++at[errand.station][1], ++at[errand.off][2];
                for (usize s = 0; s < at.size(); ++s)
                    line += std::format("  [station {} queue {} on {} off {}]", s, at[s][0], at[s][1], at[s][2]);
                const auto crossing = std::ranges::count_if(r.view<const simulation::Crossing>().each(), [&](const auto& c) { return std::get<1>(c).ride == e; });
                line += std::format("  crossing the park {}", crossing);
            }
        }
        out.info("{}", line);
    }

    // 19. Litter and vandalism.
    {
        std::map<simulation::NodeId, usize> lying;
        for (const auto [_, piece] : r.view<const simulation::Litter>().each())
            ++lying[piece.node];
        f32 held = 0;
        f32 room = 0;
        for (const auto [_, bin] : r.view<const simulation::Bin>().each())
        {
            held += bin.contents;
            room += bin.capacity;
        }
        const auto* vandalism = r.ctx().find<simulation::Vandalism>();
        out.info("litter: {:d} lying on {:d} tiles (most {:d}), {:d} dropped, {:d} swept; bins {:.0f} of {:.0f} full, emptied {:d} times", r.view<const simulation::Litter>().size(), lying.size(), lying.empty() ? 0 : std::ranges::max(lying | std::views::values), tally.dropped, tally.swept, static_cast<f64>(held), static_cast<f64>(room), tally.emptied);
        out.info("vandalism: {:d} broken, {:d} mended, {:d} warnings; old litter for the rating {:d}", vandalism ? vandalism->broken : 0, tally.mended, vandalism ? vandalism->warnings : 0, simulation::old_litter(&world));
    }

    // 20. Weather, shelter and what was sold for it.
    {
        usize wet = 0;
        usize hot = 0;
        for (const auto [_, mood] : r.view<const simulation::Mood>().each())
        {
            wet += mood.wet.value >= 0.5f;
            hot += mood.heat.value >= 0.5f;
        }
        // Walking guests by what is over the tile they are on.
        usize roofed = 0;
        usize shaded = 0;
        for (const auto [e, errand, stride] : r.view<const simulation::Errand, const simulation::Stride>().each())
            if (errand.kind != simulation::ErrandKind::Riding && errand.kind != simulation::ErrandKind::Queueing && stride.from.value < world.paths.nodes().size())
            {
                roofed += world.paths.nodes()[stride.from.value].covered;
                shaded += world.paths.nodes()[stride.from.value].shaded;
            }
        std::array<usize, 2> queueing { }; // In the open, then covered
        std::array<usize, 2> by_cover { };
        for (const auto [_, ride] : r.view<const simulation::CycleRide>().each())
        {
            queueing[ride.cover.value >= 0.5f] += ride.queue.size();
            ++by_cover[ride.cover.value >= 0.5f];
        }
        u32 drinks = 0;
        u32 umbrellas = 0;
        std::array<u32, 3> served { }; // Food and drink sold, by Serve
        for (const auto [e, shop, a] : r.view<const simulation::Shop, const simulation::Attraction>().each())
        {
            drinks += shop.product == simulation::Product::Drink ? a.customers : 0;
            umbrellas += shop.product == simulation::Product::Umbrella ? a.customers : 0;
            if (shop.product == simulation::Product::Drink || shop.product == simulation::Product::Food)
                served[std::to_underlying(shop.serve)] += a.customers;
        }
        out.info("weather: {:d} wet, {:d} too hot, {:d} with umbrellas ({:d} sold); walking under a roof {:d}, in the shade {:d}; queueing for {:d} open-air rides {:d}, for {:d} covered {:d}; drinks sold {:d}; food and drink sold plain {:d}, cold {:d}, hot {:d}", wet, hot, r.view<const simulation::Umbrella>().size(), umbrellas, roofed, shaded, by_cover[0], queueing[0], by_cover[1], queueing[1], drinks, served[0], served[1], served[2]);
    }

    // 21. Parties waiting by rides: how many stand on an exit tile, and how many share a spot.
    {
        usize waiting = 0;
        usize on_exits = 0;
        std::map<std::pair<i32, i32>, usize> spots; // Waiting guests by where they stand, to a tenth of a unit
        for (const auto [g, errand, stride, pose] : r.view<const simulation::Errand, const simulation::Stride, const simulation::Pose>().each())
        {
            if (errand.kind != simulation::ErrandKind::Waiting || !stride.route.empty())
                continue;
            ++waiting;
            on_exits += tally.exits.contains(stride.to);
            ++spots[{ static_cast<i32>(pose.position.x * 10), static_cast<i32>(pose.position.z * 10) }];
        }
        const auto* boarding = r.ctx().find<simulation::PartyBoarding>();
        out.info("parties: split over two loads {:d}; waiting by rides {:d}, on exit tiles {:d}, most on one spot {:d}", boarding ? boarding->split : 0, waiting, on_exits, spots.empty() ? 0 : std::ranges::max(spots | std::views::values));
    }

    // 22. Diagonal paths, guests' thoughts and where they stopped.
    {
        out.info("paths: {:d} diagonals across squares; {:.1f}% of guests' walking on them", squares / 2, stepping > 0 ? 100.0 * static_cast<f64>(across) / static_cast<f64>(stepping) : 0.0);
        std::map<simulation::ThoughtKind, usize> thought;
        usize thinkers = 0;
        for (const auto [_, thoughts] : r.view<const simulation::Thoughts>().each())
        {
            thinkers += !thoughts.recent.empty();
            for (const simulation::Thought& t : thoughts.recent)
                ++thought[t.kind];
        }
        std::string line = std::format("thoughts held by {} guests:", thinkers);
        for (const auto [kind, n] : thought)
            line += std::format(" {:d}:{}", std::to_underlying(kind), n);
        out.info("{}", line);
        const usize sitting = static_cast<usize>(std::ranges::count_if(r.view<const simulation::Linger>().each(), [](const auto& l) { return std::get<1>(l).at == simulation::PathItemKind::Bench; }));
        out.info("guests sat on benches {:d} times and stopped at sights {:d} times; {:d} sitting now", tally.sat, tally.watched, sitting);
    }

    // 23. Maps, passports and sickness.
    {
        usize passports = 0, stamps = 0, gifts = 0;
        for (const auto [_, passport] : r.view<const simulation::Passport>(entt::exclude<simulation::Left>).each())
            ++passports, stamps += passport.stamps.size(), gifts += passport.gift ? 1 : 0;
        const auto posts = std::ranges::count_if(r.view<const simulation::PathItem>().each(), [](const auto& item) { return std::get<1>(item).kind == simulation::PathItemKind::PassportPost; });
        const auto* rules = r.ctx().find<simulation::PassportRules>();
        out.info("maps: {:d} guests hold one", std::ranges::distance(r.view<const simulation::ParkMap>(entt::exclude<simulation::Left>)));
        out.info("passports: {:d} posts, gift for {:d} stamps; {:d} guests hold {:d} stamps, {:d} given the gift", posts, rules != nullptr ? rules->stamps_for_gift : 0, passports, stamps, gifts);
        const auto vomit_lying = std::ranges::count_if(r.view<const simulation::Litter>(), [&](entt::entity e) { return r.get<simulation::Litter>(e).vomit; });
        const auto queasy = std::ranges::count_if(r.view<const simulation::Mood>(), [&](entt::entity e) { return r.get<simulation::Mood>(e).nausea.value >= 0.6f; });
        out.info("sickness: guests sick {:d} times, {:d} by a ride's exit; {:d} lying now; {:d} guests too sick to ride", tally.sick, tally.sick_by_exit, vomit_lying, queasy);
    }

    // 24. Breakdowns, downtime and, with --patrol, how the patrols went.
    {
        out.info("breakdowns going on, by kind:{}", breakdown_kinds(&r));
        f32 total = 0;
        f32 worst = 0;
        usize counted = 0;
        for (const auto [_, upkeep] : r.view<const simulation::Upkeep>().each())
        {
            total += upkeep.downtime_share();
            worst = std::max(worst, upkeep.downtime_share());
            ++counted;
        }
        out.info("downtime: {:.1f}% on average, {:.1f}% at worst", counted > 0 ? 100.0 * total / static_cast<f64>(counted) : 0.0, 100.0 * static_cast<f64>(worst));
    }
    if (patrol)
    {
        // Litter lying on the handymen's patrols and off them.
        usize on = 0;
        usize off = 0;
        const auto areas = r.view<const simulation::Staff, const simulation::staff::Patrol>();
        for (const auto [_, piece] : r.view<const simulation::Litter>().each())
        {
            const simulation::PathTileSpot at = world.paths.nodes()[piece.node.value].tile;
            const bool covered = std::ranges::any_of(areas, [&](entt::entity s) { return areas.get<const simulation::Staff>(s).role == simulation::StaffRole::Handyman && areas.get<const simulation::staff::Patrol>(s).covers(at); });
            ++(covered ? on : off);
        }
        usize away = 0; // Patrolled staff outside their area now
        for (const auto [s, stride, area] : r.view<const simulation::Stride, const simulation::staff::Patrol>().each())
            away += !area.covers(world.paths.nodes()[stride.to.value].tile);
        out.info("patrols: {:d} staff on 9x9 areas; {:d} ticks walking outside on no job; litter {:d} on handymen's areas, {:d} off them; {:d} outside their area now; paths no handyman patrols {:d}, no mechanic {:d}", patrolled, strays, on, off, away, simulation::staff::uncovered_paths(&world, simulation::StaffRole::Handyman), simulation::staff::uncovered_paths(&world, simulation::StaffRole::Mechanic));
    }

    // 25. The rides' upkeep, then the park's cash over the run.
    const auto* payroll = r.ctx().find<simulation::Payroll>();
    const i64 wages = payroll ? payroll->paid.value : 0;
    {
        u32 breakdowns = 0;
        usize down = 0;
        f32 reliability = 0;
        for (const auto [_, upkeep] : r.view<const simulation::Upkeep>().each())
        {
            breakdowns += upkeep.breakdowns;
            down += upkeep.broken;
            reliability += upkeep.reliability.value;
        }
        const auto upkept = r.view<const simulation::Upkeep>().size();
        const usize mechanics = static_cast<usize>(std::ranges::count_if(r.view<const simulation::Staff>(), [&](entt::entity e) { return r.get<simulation::Staff>(e).role == simulation::StaffRole::Mechanic; }));
        out.info("rides: {:d} breakdowns, {:d} repaired, {:d} inspections, {:d} down now, reliability {:.2f} on average; {:d} mechanics; wages paid {:.2f}", breakdowns, tally.repaired, tally.inspected, down, static_cast<f64>(upkept > 0 ? reliability / static_cast<f32>(upkept) : 0), mechanics, static_cast<f64>(wages) / 100);
    }
    {
        // What guests paid in, less the supplies, the staff's wages, the loan's interest and the rides' running
        // costs, each line of the ledger they went on.
        constexpr std::array<std::string_view, simulation::park::kLedgerLines> kLines { "food and drink sales", "food and drink stock", "land purchase", "landscaping", "loan interest", "marketing", "other", "entry", "prize money", "research", "ride construction", "ride running costs", "ride tickets", "shop sales", "shop stock", "staff training", "staff wages", "pool tickets", "billboards", "viewing gallery tickets", "animal purchase/sale", "animal food", "animal adoptions", "other animal spending" };
        struct LedgerTotal
        {
            i64 sum = 0;
            std::string listed { }; ///< Each line that moved, with its amount
        };
        const auto lines = [&](const auto* by_line) {
            LedgerTotal total;
            for (usize i = 0; by_line != nullptr && i < kLines.size(); ++i)
                if (const i64 m = by_line->paid[i].value; m != 0)
                {
                    total.sum += m;
                    total.listed += std::format("{}{} {:.2f}", total.listed.empty() ? "" : ", ", kLines[i], static_cast<f64>(m) / 100);
                }
            return total;
        };
        const LedgerTotal received = lines(r.ctx().find<simulation::Receipts>());
        const LedgerTotal bought = lines(r.ctx().find<simulation::Supplies>());
        const auto* turnstile = r.ctx().find<simulation::Turnstile>();
        const auto* charges = r.ctx().find<simulation::Charges>();
        const i64 interest = charges ? charges->interest.value : 0;
        const i64 running = charges ? charges->running.value : 0;
        const std::string paid = std::format("guests paid {:.2f} ({}), {:d} parties turned away; supplies {:.2f} ({}); wages {:.2f}; loan interest {:.2f}; rides' running costs {:.2f}", static_cast<f64>(received.sum) / 100, received.listed, turnstile ? turnstile->turned_away : 0, static_cast<f64>(bought.sum) / 100, bought.listed, static_cast<f64>(wages) / 100, static_cast<f64>(interest) / 100, static_cast<f64>(running) / 100);
        if (state.cash)
            out.info("money: park cash {:.2f} to {:.2f}; {}", static_cast<f64>(state.cash->value) / 100, static_cast<f64>(state.cash->value + received.sum - bought.sum - wages - interest - running) / 100, paid);
        else
            out.info("money: unlimited; {}", paid);
    }

    // 26. The animals: how many are left, loose and well, and what the park was told of them.
    if (!saved_social.empty())
    {
        usize left = 0, loose = 0;
        f32 health = 0, content = 0;
        for (const auto [e, animal] : r.view<const simulation::Animal>().each())
        {
            ++left;
            loose += animal.escaped ? 1 : 0;
            health += animal.health.value;
            content += 1 - animal.loneliness.value;
        }
        std::map<std::string, i32> told;
        for (const simulation::park::ParkMessage& m : animal_messages.list)
            ++told[m.text_key];
        std::string line = std::format("animals: {:d} of {:d} left, {:d} loose, health {:.2f}, company {:.2f};", left, saved_social.size(), loose, health / static_cast<f32>(std::max<usize>(left, 1)), content / static_cast<f32>(std::max<usize>(left, 1)));
        for (const auto& [key, n] : told)
            line += std::format(" {} {:d}", key, n);
        out.info("{}", line);
    }

    // 27. Staff, then guests: what they are doing and how they feel.
    {
        f32 happy = 0, lazy = 0, load = 0;
        usize count = 0, resting = 0;
        for (const auto [_, member] : r.view<const simulation::Staff>().each())
        {
            happy += member.happiness.value;
            lazy += member.laziness.value;
            load += member.load.value;
            resting += member.job == simulation::StaffJob::Rest;
            ++count;
        }
        const auto mean = [&](f32 sum) { return static_cast<f64>(count > 0 ? sum / static_cast<f32>(count) : 0); };
        out.info("staff: {:d}, happiness {:.2f}, laziness {:.2f}, at work {:.2f} of the time on average; {:d} resting now", count, mean(happy), mean(lazy), mean(load), resting);
    }
    {
        std::array<usize, 8> doing { };
        f64 happiness = 0;
        f64 thirst = 0;
        f64 hunger = 0;
        usize count = 0;
        for (const auto [e, errand, mood, needs] : r.view<const simulation::Errand, const simulation::Mood, const simulation::Needs>().each())
        {
            ++doing[static_cast<usize>(errand.kind)];
            happiness += mood.happiness.value;
            thirst += needs.thirst.value;
            hunger += needs.hunger.value;
            ++count;
        }
        if (count > 0)
            out.info("guests: wandering {:d} heading {:d} queueing {:d} riding {:d} following {:d} waiting {:d} buying {:d} swimming {:d}  happiness {:.2f} thirst {:.2f} hunger {:.2f}", doing[0], doing[1], doing[2], doing[3], doing[4], doing[5], doing[6], doing[7], happiness / static_cast<f64>(count), thirst / static_cast<f64>(count), hunger / static_cast<f64>(count));
    }
    // 26b. How guests' happiness and needs spread: tenth, quarter, half, three quarters and nine tenths of the way up.
    {
        std::array<std::vector<f32>, 4> levels;
        for (const auto [e, mood, needs] : r.view<const simulation::Mood, const simulation::Needs>(entt::exclude<simulation::Staff>).each())
        {
            levels[0].push_back(mood.happiness.value);
            levels[1].push_back(needs.hunger.value);
            levels[2].push_back(needs.thirst.value);
            levels[3].push_back(needs.bladder.value);
        }
        constexpr std::array kNames { "happiness", "hunger", "thirst", "bladder" };
        for (usize k = 0; k < levels.size() && !levels[0].empty(); ++k)
        {
            std::ranges::sort(levels[k]);
            const auto at = [&](f32 share) { return levels[k][static_cast<usize>(share * static_cast<f32>(levels[k].size() - 1))]; };
            out.info("spread {:9s} {:.2f} {:.2f} {:.2f} {:.2f} {:.2f}", kNames[k], at(0.1f), at(0.25f), at(0.5f), at(0.75f), at(0.9f));
        }
    }

    // 28. How well parties keep together: followers' distance from their leader, and how far waiting members stand
    // from the exit of the ride their party is on.
    {
        std::vector<f32> apart;
        std::vector<f32> from_exit;
        for (const auto [e, errand, member, pose] : r.view<const simulation::Errand, const simulation::Member, const simulation::Pose>().each())
        {
            const auto& party = r.get<simulation::Party>(member.party);
            if (errand.kind == simulation::ErrandKind::Following)
                apart.push_back(glm::distance(pose.position, r.get<simulation::Pose>(party.leader).position));
            else if (errand.kind == simulation::ErrandKind::Waiting && r.valid(errand.target) && r.all_of<simulation::CycleRide>(errand.target) && r.get<simulation::Stride>(e).route.empty())
            {
                if (const std::optional<simulation::NodeId> exit = r.get<simulation::CycleRide>(errand.target).exit)
                    from_exit.push_back(glm::distance(pose.position, world.paths.centre(*exit)));
            }
        }
        for (auto [name, v] : { std::pair { "followers from leader", &apart }, std::pair { "waiters from exit", &from_exit } })
        {
            if (v->empty())
                continue;
            std::ranges::sort(*v);
            out.info("{}: {:d}, median {:.2f}, 90% {:.2f}, max {:.2f}", name, v->size(), static_cast<f64>((*v)[v->size() / 2]), static_cast<f64>((*v)[v->size() * 9 / 10]), static_cast<f64>(v->back()));
        }
    }
    return 0;
}
