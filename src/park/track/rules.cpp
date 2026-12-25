// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/track/rules.hpp"

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "ovl/overlay.hpp"
#include "ovl/tracked_ride.hpp"
#include "strings/ascii.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <ranges>

namespace rct3::park::track
{

    namespace
    {
        // Bits of a ride file's attraction flags.
        constexpr u32 kNeverTested = 0x10 | 0x4000;
        constexpr u32 kLapless = 0x10; ///< Of the two, the one golf, rivers and slides carry
        constexpr u32 kMayBeSplit = 0x200;
        constexpr u32 kOnePiece = 0x400;
        constexpr u32 kPoolRide = 0x1000;

        PieceTest piece_test(const ovl::PieceTest* t)
        {
            const auto kind = t->kind == 0 ? PieceTest::Kind::Group : t->kind == 1 ? PieceTest::Kind::Piece : PieceTest::Kind::Any;
            return { kind, std::string(t->name), t->negate, t->forward, t->backward, t->first, t->last };
        }

        /// Whether the piece at `at` of `track` passes `test`.
        bool passes(std::span<const PieceShape> pieces, std::span<const LaidPiece> track, usize at, const PieceTest* test, bool circuit)
        {
            const PieceRecord& r = pieces[track[at].index].record;
            bool named = true;
            if (test->kind == PieceTest::Kind::Piece)
                named = strings::equals_ignoring_case(r.name, test->name);
            else if (test->kind == PieceTest::Kind::Group)
                named = strings::equals_ignoring_case(r.group, test->name);
            if (named == test->negate)
                return false;
            if ((test->first && (circuit || at != 0)) || (test->last && (circuit || at + 1 != track.size())))
                return false;
            const bool backward = track[at].reversed;
            return !(test->forward && backward) && !(test->backward && !backward);
        }
    } // namespace

    TrackRules track_rules(const ovl::TrackedRide* ride)
    {
        const ovl::TrackRules& stored = ride->rules;
        TrackRules rules;
        rules.never_tested = (stored.flags & kNeverTested) != 0;
        rules.lapless_kind = (stored.flags & kLapless) != 0;
        rules.no_trains = ride->operating && ride->operating->trains.empty();
        rules.cars_run = ride->operating && ride->operating->out_and_back ? CarsRun::OutAndBack : CarsRun::OneWay;
        rules.may_be_split = (stored.flags & kMayBeSplit) != 0;
        rules.crosses_enclosures = ride->info.type_id == kSafariType;
        rules.one_piece = (stored.flags & kOnePiece) != 0;
        rules.min_pieces = stored.min_pieces;
        rules.circuit_only = stored.circuit_only;
        rules.most_trains = stored.most_trains;
        rules.entrances = stored.entrances;
        rules.exits = stored.exits;
        rules.most_height = stored.most_height;
        rules.pool_ride = (stored.flags & kPoolRide) != 0;
        rules.car_rotation = stored.car_rotation;
        rules.car_facing = stored.car_facing;
        for (const auto& pattern : stored.patterns)
        {
            auto& copied = rules.patterns.emplace_back();
            for (const ovl::PatternEntry& e : pattern)
                copied.push_back({ piece_test(&e.when), piece_test(&e.becomes) });
        }
        rules.pieces.assign(ride->pieces.begin(), ride->pieces.end());
        const auto& slots = ride->track_sections;
        rules.builds_back = !slots[0].empty() && !slots[1].empty() && slots[2].empty() && slots[3].empty();
        if (ride->operating)
        {
            rules.height_rate = units::Money { ride->operating->height_cost };
            rules.modes = ride->operating->allowed_modes;
        }
        if (ride->operating && ride->operating->station_speed > 0)
            rules.station_speed = units::Pace { ride->operating->station_speed };
        if (ride->operating)
        {
            rules.water_pace = ride->operating->water_pace;
            rules.water_hold = ride->operating->water_hold;
            rules.gravity = ride->operating->gravity;
            rules.launch_station_force = ride->operating->launch_station_force;
            rules.top_wait = ride->operating->top_wait;
            rules.top_short = ride->operating->top_short;
            if (const auto& d = *ride->operating; d.flow_speed > 0)
                rules.flow = TrackRules::Flow { .speed = { d.flow_speed }, .force = d.flow_force, .hold = d.flow_hold, .alone = d.flow_alone };
        }
        if (const auto& d = ride->operating; d && !d->lift_car.empty())
            rules.lift_car = TrackRules::LiftCar { .train = std::string(d->lift_car), .up = { d->lift_car_up }, .down = { std::abs(d->lift_car_down) } };
        return rules;
    }

    bool rated_without_lap(const TrackRules* rules, save::model::OperatingMode mode)
    {
        using enum save::model::OperatingMode;
        return rules->lapless_kind || rules->no_trains || mode == Boat || mode == Race || mode == MiniGolf || mode == Aquarium;
    }

    bool awaits_first_lap(const TrackRules* rules, const save::model::Ride* ride)
    {
        return ride->kind == save::model::RideKind::Tracked && !rules->never_tested && !rated_without_lap(rules, ride->mode) && !ride->assessment.valid && !ride->stats.last_lap;
    }

    bool lists_piece(const TrackRules* rules, std::string_view piece)
    {
        return rules->pieces.empty() || std::ranges::any_of(rules->pieces, [&](const std::string& p) { return strings::equals_ignoring_case(p, piece); });
    }

    void shape_for_ride(std::vector<PieceShape>* pieces, const TrackRules* rules)
    {
        std::vector<PieceRecord> records;
        std::vector<PieceLine> lines;
        for (PieceShape& p : *pieces)
        {
            records.push_back(std::move(p.record));
            lines.push_back(p.line);
        }
        *pieces = shape_pieces(records, lines, [&](const PieceRecord& r) { return lists_piece(rules, r.name); });
    }

    save::model::RideColours starting_colours(const TrackRules* rules, std::span<const PieceShape> pieces)
    {
        const auto first = std::ranges::find_if(pieces, [&](const PieceShape& p) { return rules->pieces.empty() || strings::equals_ignoring_case(p.record.name, rules->pieces.front()); });
        return first != pieces.end() ? first->record.colours : save::model::RideColours { };
    }

    TrackRules load_track_rules(const std::filesystem::path* file, std::string_view symbol)
    {
        const std::string_view name = symbol.substr(0, symbol.find(':'));
        auto overlay = ovl::Overlay::load(file);
        if (!overlay)
            return { };
        for (const auto part : { core::maybe(&overlay->common()), overlay->unique() })
        {
            if (!part)
                continue;
            for (const ovl::TrackedRideItem& item : ovl::read_tracked_rides(&*overlay, &*part))
            {
                if (!item.ride || !strings::equals_ignoring_case(item.name, name))
                    continue;
                return track_rules(&*item.ride);
            }
        }
        return { };
    }

    std::optional<std::string> open_refusal(const save::model::Ride* ride, const TrackRules* rules, save::model::AttractionState state, bool editing, std::optional<const TrackCourse&> course, usize pool_joined)
    {
        if (state == save::model::AttractionState::Closed || ride->kind == save::model::RideKind::Special || ride->kind == save::model::RideKind::Gallery)
            return std::nullopt;
        const bool test = state == save::model::AttractionState::Testing;
        const bool circuit = (ride->track && ride->track->circuit) || (course && course->closed);
        // A slide climbed on foot has neither station nor doors: swimmers get on from the pool at its steps' foot.
        const bool climbed = course && !course->climbs.empty();
        if (ride->kind == save::model::RideKind::Tracked)
        {
            const usize pieces = ride->track ? ride->track->pieces.size() : 0;
            if (ride->track && ride->track->segments.size() > 1 && !rules->may_be_split && ride->mode != save::model::OperatingMode::WaterTransport)
                return "TrackedRideIsDisjoint";
            // A track being built has its station pieces before the park keeps its stations.
            if (!climbed && (course ? !std::ranges::contains(course->kinds, CourseKind::Station) : ride->stations.empty()))
                return "RideHasNoStation";
            if (rules->min_pieces && pieces < *rules->min_pieces)
                return "CannotOpenOrTestInsufficientPieces";
            if (rules->circuit_only && !circuit)
                return "CannotOpenOrTestNotCircuit";
            if (test && (rules->never_tested || rules->no_trains))
                return "CannotTestTrackedRide";
            if (!test && editing)
                return "CannotOpenTrackedRideWhileEditing";
            // A station shorter than the train is no reason to refuse: its trains are shortened to fit, or run as
            // short as their kind allows (cars_fitting).
            // shortcut: the hill may stand anywhere on the track, not only on a straight downhill run back from a
            // station; upgrade when building offers the hill piece away from one.
            if (course && ride->mode == save::model::OperatingMode::ReverseCableLiftHill && !course->reverse_lift)
                return "CannotOpenOrTestNoReverseCableLiftHill";
        }
        // A test run carries no riders, so only opening wants the doors.
        if (test || climbed)
            return std::nullopt;
        const auto door = [&](u32 rule, auto built, std::string_view which) -> std::optional<std::string> {
            const auto placed = rules->pool_ride ? pool_joined : static_cast<usize>(std::ranges::count_if(ride->stations, built));
            // A station built with no door yet is kept with the track's course, not among the ride's stations.
            const usize stations = std::max(ride->stations.size(), course ? station_runs(&*course).size() + course->other_stations.size() : 0);
            const bool enough = rule == 0 ? placed >= stations : rule == 2 || rule == 3 ? placed > 0 : true;
            if (enough)
                return std::nullopt;
            return std::format("CantOpen{}{}{}", rules->pool_ride ? "PoolRide" : "Ride", rule == 0 ? "Missing" : "No", which);
        };
        const auto has_entrance = [](const save::model::Station& s) { return s.entrance != 0; };
        const auto has_exit = [](const save::model::Station& s) { return s.exit != 0; };
        if (auto refused = door(rules->entrances, has_entrance, "Entrance"))
            return refused;
        if (auto refused = door(rules->exits, has_exit, "Exit"))
            return refused;
        // A walk-through is walked from its entrance on to its exit. Stations are kept in the order the track
        // runs through them; doors at one station are taken to be in order.
        if (rules->entrances == kOneDoor && rules->exits == kOneDoor && !circuit && std::ranges::find_if(ride->stations, has_exit) < std::ranges::find_if(ride->stations, has_entrance))
            return "CannotOpenExitBeforeEntrance";
        return std::nullopt;
    }

    std::vector<LaidPiece> apply_patterns(std::span<const PieceShape> pieces, std::vector<LaidPiece> track, std::span<const PiecePattern> patterns, bool circuit)
    {
        for (const PiecePattern& pattern : patterns)
        {
            if (pattern.empty() || pattern.size() > track.size())
                continue;
            // A circuit has no ends: its runs go on from the last piece into the first.
            const usize starts = circuit ? track.size() : track.size() - pattern.size() + 1;
            for (usize start = 0; start < starts; ++start)
            {
                const auto at = [&](usize k) { return (start + k) % track.size(); };
                const bool matches = std::ranges::all_of(std::views::iota(usize { 0 }, pattern.size()), [&](usize k) { return passes(pieces, track, at(k), &pattern[k].when, circuit); });
                if (!matches)
                    continue;
                for (usize k = 0; k < pattern.size(); ++k)
                {
                    const PieceTest& becomes = pattern[k].becomes;
                    if (becomes.kind != PieceTest::Kind::Piece || passes(pieces, track, at(k), &becomes, circuit))
                        continue;
                    // A piece that keeps its way is never laid backwards by a pattern.
                    const auto found = std::ranges::find_if(pieces, [&](const PieceShape& p) { return strings::equals_ignoring_case(p.record.name, becomes.name) && !(becomes.backward && (p.record.flags & kPieceKeepsWay) != 0); });
                    if (found != pieces.end())
                        track[at(k)] = { static_cast<usize>(found - pieces.begin()), becomes.backward };
                }
            }
        }
        return track;
    }

} // namespace rct3::park::track
