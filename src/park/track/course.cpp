// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/track/course.hpp"

#include "core/types.hpp"
#include "math/portable.hpp"
#include "park/design_placement.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <iterator>
#include <limits>
#include <unordered_map>
#include <utility>

namespace rct3::park::track
{

    namespace
    {
        /// The stretch `distance` falls in, and the distance taken back inside the course.
        std::pair<usize, f32> stretch_at(const TrackCourse* course, f32 distance)
        {
            const f32 length = course->length();
            if (course->closed && length > 0)
                distance = std::fmod(std::fmod(distance, length) + length, length);
            distance = std::clamp(distance, 0.0f, length);
            const auto after = std::ranges::upper_bound(course->distance, distance);
            const auto i = static_cast<usize>(std::max<std::ptrdiff_t>(after - course->distance.begin() - 1, 0));
            return { std::min(i, course->points.size() - 1), distance };
        }

        struct BlockEnd
        {
            f32 at = 0;           ///< Along the course
            bool station = false; ///< A station's run ends it
        };

        /// Where `course`'s blocks end: each run of station, lift or block brake (not plain brakes or launches)
        /// where it gives way to other track.
        std::vector<BlockEnd> block_ends(const TrackCourse* course)
        {
            std::vector<BlockEnd> ends;
            if (course->kinds.size() < 2)
                return ends;
            const auto ends_block = [](CourseKind k) { return k != CourseKind::Plain && k != CourseKind::Launch && k != CourseKind::Brake && k != CourseKind::Booster; };
            const usize last = course->kinds.size() - 1; // The last kind is past the track's end
            for (usize i = 0; i < last; ++i)
            {
                const CourseKind next = i + 1 < last ? course->kinds[i + 1] : course->kinds.front();
                if (ends_block(course->kinds[i]) && next != course->kinds[i])
                    ends.push_back({ .at = course->distance[i + 1], .station = course->kinds[i] == CourseKind::Station });
            }
            return ends;
        }
    } // namespace

    std::optional<TrackCourse> track_course(const save::model::Ride* ride, std::span<const save::model::PlacedObject> objects, const object::ObjectModels* models, const save::model::TerrainGrid* grid, const object::Fitted* fitted, const PieceShapeOf& shape_of, CarsRun runs)
    {
        if (!ride->track || ride->track->pieces.empty())
            return std::nullopt;
        std::unordered_map<u64, const save::model::PlacedObject*> by_id;
        for (const save::model::PlacedObject& o : objects)
            by_id.emplace(o.id, &o);
        const auto& segments = ride->track->segments;
        // A track in one stretch runs along all its pieces; one in several, along each stretch on its own.
        std::optional<TrackCourse> first;
        std::optional<TrackCourse> stopping;
        std::vector<glm::vec3> others;
        for (usize s = 0; s < std::max<usize>(segments.size(), 1); ++s)
        {
            const bool whole = segments.size() <= 1;
            const usize from = whole ? 0 : segments[s].first_piece;
            const usize to = whole ? ride->track->pieces.size() : std::min(from + segments[s].piece_count, ride->track->pieces.size());
            if (from >= to)
                continue;
            TrackCourse course;
            course.first_piece = from;
            bool whole_stretch = true;
            // Run out and back, the cars come back over the pieces from the last to the first, each the other way round.
            const bool out_and_back = runs == CarsRun::OutAndBack;
            const usize count = to - from;
            for (usize visit = 0; visit < (out_and_back ? 2 * count : count); ++visit)
            {
                const bool back = visit >= count;
                const save::model::TrackPiece& piece = ride->track->pieces[from + (back ? 2 * count - 1 - visit : visit)];
                const bool reversed = piece.reversed != back;
                const auto found = by_id.find(piece.scenery);
                if (found == by_id.end())
                {
                    whole_stretch = false;
                    break;
                }
                const save::model::PlacedObject& object = *found->second;
                const auto shape = shape_of(piece, object);
                if (!shape || shape->line.path.size() < 2)
                {
                    whole_stretch = false;
                    break;
                }
                const auto model = models->find(object::model_ref(&object));
                const glm::mat4 to_world = object::placed_transform(&object, model != models->end() ? &model->second : nullptr, grid, fitted);
                CourseKind kind = shape->use == PieceUse::Station ? CourseKind::Station : (shape->toggles & toggle_bit(PieceToggle::Chain)) != 0 ? CourseKind::Chain : CourseKind::Plain;
                const u32 role = shape->record.role;
                // Out and back, a station's end, round which the cars turn onto the other rail, is part of it.
                if (out_and_back && role == kRoleStation)
                    kind = CourseKind::Station;
                const bool tower_cap = role >= kRoleTowerCapFirst && role <= kRoleTowerLast;
                if (kind == CourseKind::Chain && role >= kRoleTowerFirst && role < kRoleTowerCapFirst && reversed)
                    kind = CourseKind::Plain;
                if (kind == CourseKind::Plain && role >= kRoleSpiralLiftFirst && role <= kRoleSpiralLiftLast)
                    kind = CourseKind::Chain;
                if ((shape->record.flags & kPieceCableLift) != 0)
                    kind = CourseKind::Cable;
                // shortcut: holding pieces in a row make one block, not one each, split them when a ride has them so
                else if ((shape->record.flags & kPieceHolds) != 0 && !tower_cap)
                    kind = CourseKind::BlockBrake;
                else if ((shape->record.flags & kPieceLift) != 0)
                    kind = CourseKind::Lift;
                else if (kind == CourseKind::Plain && role == kRoleBlockBrake)
                    kind = CourseKind::BlockBrake;
                else if (kind == CourseKind::Plain && (shape->record.flags & kPieceLaunch) != 0)
                    kind = CourseKind::Launch;
                else if (kind == CourseKind::Plain && role == kRoleBrakes)
                    kind = CourseKind::Brake;
                else if (kind == CourseKind::Plain && (shape->record.flags & kPieceBooster) != 0)
                    kind = CourseKind::Booster;
                // A brake's or block brake's own speed, 0 when it has none; below 0 on other pieces. A booster's is the
                // speed the player set it to push the cars up to. The game keeps a brake's in the piece's speed too.
                const bool brakes = kind == CourseKind::Brake || (kind == CourseKind::BlockBrake && role == kRoleBlockBrake);
                const auto brake_speed = brakes ? static_cast<f32>(piece.brake_speed.or_else([&] { return piece.speed_class; }).value_or(0)) : kind == CourseKind::Booster ? static_cast<f32>(piece.speed_class.value_or(0)) : -1.0f;
                course.splash_end = role >= kRoleSlideBowl && role <= kRoleSlideEnd;
                // A photo section's camera is its first point named so; a piece with none has one beside its middle,
                // on its right and a little up (chosen by eye).
                if (role == kRolePhoto)
                {
                    const bool own = model != models->end() && !model->second.view_places.empty();
                    const glm::vec3 camera = own ? glm::vec3(model->second.view_places.front()[3]) : shape->line.path[shape->line.path.size() / 2] + glm::vec3(0, 1, 2);
                    course.photo_cameras.push_back(glm::vec3(to_world * glm::vec4(camera, 1.0f)));
                }
                for (const auto& climb : shape->record.climbs)
                {
                    auto& placed = course.climbs.emplace_back();
                    for (const glm::vec3& p : climb)
                        placed.push_back(glm::vec3(to_world * glm::vec4(p, 1.0f)));
                }
                if (const auto& hole = shape->record.hole)
                {
                    const auto placed = [&](std::vector<glm::vec3> points) {
                        for (glm::vec3& p : points)
                            p = glm::vec3(to_world * glm::vec4(p, 1.0f));
                        return points;
                    };
                    PieceHole& laid = course.holes.emplace_back(PieceHole { .walk_on = placed(hole->walk_on), .walk_off = placed(hole->walk_off) });
                    for (const PieceHole::Play& play : hole->plays)
                    {
                        auto& to = laid.plays.emplace_back();
                        for (usize k = 0; k < play.walks.size(); ++k)
                        {
                            to.walks.push_back(placed(play.walks[k]));
                            to.balls.push_back(placed(play.balls[k]));
                        }
                    }
                }
                std::vector<glm::vec3> path = shape->line.path;
                // Out and back, the cars run along one rail: the left, or the right of a piece laid backwards, which the
                // way back takes the other way round.
                f32 length = shape->line.length;
                if (out_and_back && shape->line.sides.size() == path.size())
                {
                    for (usize k = 0; k < path.size(); ++k)
                        path[k] += (reversed ? 0.5f : -0.5f) * shape->line.sides[k];
                    length = shape->line.rail_lengths[reversed ? 1 : 0];
                }
                // A line with a length has its points at even shares of it, so each step along it is the same.
                const std::optional<f32> step = length > 0 ? std::optional(length / static_cast<f32>(path.size() - 1)) : std::nullopt;
                std::vector<glm::vec3> ups = shape->line.ups;
                ups.resize(path.size(), glm::vec3 { 0, 1, 0 });
                if (reversed)
                {
                    std::ranges::reverse(path);
                    std::ranges::reverse(ups); // Up stays up: the way and the rails both turn round
                }
                // Each piece starts where the last one ended; that point is taken once, and runs into this piece.
                if (!course.kinds.empty())
                {
                    course.kinds.back() = kind;
                    course.brake_speeds.back() = brake_speed;
                }
                course.piece_starts.push_back(course.length());
                course.piece_ids.push_back(piece.id);
                const bool water = (shape->record.flags & kPieceWater) != 0 || (model != models->end() && model->second.flows);
                course.wet.push_back(water && (shape->record.flags & kPieceEnclosed) == 0);
                course.covered.push_back((shape->record.flags & kPieceEnclosed) != 0);
                course.water.push_back(shape->record.water);
                course.steady.push_back(shape->record.role >= kRoleSlideToLiftFirst && shape->record.role <= kRoleSlideToLiftLast);
                std::ranges::copy(piece_pool_openings(&object, &shape->record), std::back_inserter(course.pool_openings));
                if (shape->record.drop_off)
                    course.drop_offs.push_back(course.length() + *shape->record.drop_off);
                const f32 top = glm::vec3(to_world * glm::vec4(path.front(), 1.0f)).y;
                std::optional<f32> wade_from;
                // A tower's foot starts up the tower, not where the track before it ends: the way between is the
                // length of track its car carries, so that point is kept.
                const bool lift_foot = (shape->record.flags & kPieceLiftBottom) != 0;
                if (lift_foot)
                    course.lifts.push_back({ .entry = course.length(), .from = course.length(), .to = course.length() });
                for (usize k = course.points.empty() || lift_foot ? 0 : 1; k < path.size(); ++k)
                {
                    const glm::vec3 at = glm::vec3(to_world * glm::vec4(path[k], 1.0f));
                    // The step onto a tower's foot is not along the piece. Even steps count from the piece's first
                    // point, as summing them one by one rounds away centimetres over a long course.
                    course.distance.push_back(course.points.empty() ? 0 : k > 0 && step ? course.distance[course.distance.size() - k] + static_cast<f32>(k) * *step : course.distance.back() + glm::distance(course.points.back(), at));
                    course.points.push_back(at);
                    course.ups.push_back(glm::normalize(glm::mat3(to_world) * ups[k]));
                    course.kinds.push_back(kind);
                    course.brake_speeds.push_back(brake_speed);
                    // A quarter metre below its start (chosen by eye) a slide's way back to its lift is in the water.
                    if (course.steady.back() && !wade_from && at.y < top - 0.25f)
                        wade_from = course.distance.back();
                }
                if (wade_from)
                    course.wades.push_back({ *wade_from, course.length() });
                // A cap holds a train where its straight climb ends: past the last step that goes all but straight up
                // (a tenth across, chosen by eye). Its chain runs over its first half.
                if (tower_cap)
                {
                    const usize first = course.distance.size() - path.size();
                    const f32 start = course.distance[first];
                    usize top = first;
                    while (top + 1 < course.points.size() && glm::length(glm::vec2(course.points[top + 1].x - course.points[top].x, course.points[top + 1].z - course.points[top].z)) < 0.1f * glm::distance(course.points[top + 1], course.points[top]))
                        ++top;
                    course.caps.push_back({ .from = start, .stop = course.distance[top], .hold = { static_cast<f32>(piece.holding_time) } });
                    for (usize k = first; k < course.kinds.size(); ++k)
                        course.kinds[k] = kind == CourseKind::Chain && course.distance[k] - start < (course.length() - start) / 2 ? CourseKind::Chain : CourseKind::Plain;
                }
                // A push's span turns round with its piece. The water holds cars back only where it runs level: pieces
                // climb in whole steps, so a centimetre tells (chosen by eye).
                auto& pushes = course.pushes.emplace_back();
                const f32 start = course.piece_starts.back();
                const f32 span = course.length() - start;
                const bool level = std::abs(path.back().y - path.front().y) < 0.01f;
                course.level.push_back(level);
                course.spins.push_back(shape->record.spin);
                course.car_turns.push_back({ glm::radians(piece.car_turn) });
                course.facings.push_back(piece.facing == save::model::kSpinsFreely ? std::nullopt : std::optional(units::Radians { save::model::spin_lock_of(piece.facing) }));
                for (PiecePush p : shape->record.pushes)
                {
                    if (!level)
                        p.hold = 0;
                    const f32 from = std::max(p.from, 0.0f);
                    const f32 to = p.to < 0 ? span : std::min(p.to, span);
                    p.from = start + (reversed ? span - to : from);
                    p.to = start + (reversed ? span - from : to);
                    pushes.push_back(p);
                }
                if (lift_foot)
                    course.lifts.back().from = course.distance[course.distance.size() - path.size()];
                if (kind == CourseKind::Lift && !course.lifts.empty())
                    course.lifts.back().to = course.length();
                if ((shape->record.flags & kPieceReverseLift) != 0)
                    course.reverse_lift = course.length();
                if ((shape->record.flags & kPieceReverser) != 0)
                    course.reversers.push_back({ start, course.length() });
                // A turntable turns as long as its piece's turning animation runs.
                if (role == kRoleLogReverser && (shape->record.flags & kPieceHolds) != 0)
                {
                    units::Seconds turning { };
                    if (model != models->end())
                        for (usize a = 0; a < model->second.animation_names.size() && a < model->second.animation_seconds.size(); ++a)
                            if (model->second.animation_names[a].ends_with("Rotate"))
                                turning = { model->second.animation_seconds[a] };
                    course.caps.push_back({ .from = start, .stop = (start + course.length()) / 2, .hold = { static_cast<f32>(piece.holding_time) }, .turns = true, .turning = turning });
                }
            }
            // Missing a piece, the track has no course; past the stretch trains run on, that stretch is left out.
            if (!whole_stretch && !stopping)
                return std::nullopt;
            if (!whole_stretch)
                continue;
            course.closed = out_and_back || (whole ? ride->track->circuit : segments[s].closed);
            // shortcut: trains run only on the first stretch with a station, the others stand empty, so a ride of two
            // tracks side by side runs on one of them; upgrade when a ride's trains are kept by stretch.
            if (std::ranges::contains(course.kinds, CourseKind::Station) && !course.points.empty())
            {
                if (stopping)
                    others.push_back(course.points.front());
                else
                    stopping = std::move(course);
            }
            else if (!first)
                first = std::move(course);
        }
        if (!stopping)
            return first;
        stopping->other_stations = std::move(others);
        return stopping;
    }

    std::vector<f32> station_runs(const TrackCourse* course)
    {
        std::vector<f32> runs;
        bool in_run = false;
        for (usize k = 0; k + 1 < course->points.size(); ++k)
        {
            const f32 stretch = course->distance[k + 1] - course->distance[k];
            if (course->kinds[k] != CourseKind::Station)
                in_run = false;
            else if (in_run)
                runs.back() += stretch;
            else
            {
                runs.push_back(stretch);
                in_run = true;
            }
        }
        // A run that reaches the end of a closed course and one from its start are the same run.
        const bool starts_in_run = !course->kinds.empty() && course->kinds.front() == CourseKind::Station;
        if (course->closed && in_run && starts_in_run && runs.size() > 1)
        {
            runs.front() += runs.back();
            runs.pop_back();
        }
        return runs;
    }

    glm::vec3 course_point(const TrackCourse* course, f32 distance)
    {
        const auto [i, d] = stretch_at(course, distance);
        if (i + 1 >= course->points.size())
            return course->points[i];
        const f32 span = course->distance[i + 1] - course->distance[i];
        return glm::mix(course->points[i], course->points[i + 1], span > 0 ? (d - course->distance[i]) / span : 0.0f);
    }

    glm::vec3 course_direction(const TrackCourse* course, f32 distance)
    {
        const auto [i, _] = stretch_at(course, distance);
        const usize a = std::min(i, course->points.size() - 2);
        const glm::vec3 way = course->points[a + 1] - course->points[a];
        const f32 l = glm::length(way);
        return l > 0 ? way / l : glm::vec3 { 1, 0, 0 };
    }

    glm::vec3 course_up(const TrackCourse* course, f32 distance)
    {
        if (course->ups.size() != course->points.size())
            return { 0, 1, 0 };
        const auto [i, d] = stretch_at(course, distance);
        if (i + 1 >= course->points.size())
            return course->ups[i];
        const f32 span = course->distance[i + 1] - course->distance[i];
        const glm::vec3 up = glm::mix(course->ups[i], course->ups[i + 1], span > 0 ? (d - course->distance[i]) / span : 0.0f);
        const f32 l = glm::length(up);
        return l > 1e-6f ? up / l : course->ups[i];
    }

    namespace
    {
        /// The track's own frame under a car with wheels `at`: x across, y up, z from the rear wheels to the
        /// front ones, standing midway between them.
        /// The frame of a car with its front wheels at `front` and rear ones at `rear`, the track's up there
        /// `up` summed; along `alone` where the wheels are at one point.
        glm::mat4 frame_between(glm::vec3 front, glm::vec3 rear, glm::vec3 up, glm::vec3 alone)
        {
            glm::vec3 way = front - rear;
            constexpr f32 kOnePoint = 1e-3f;
            way = glm::length(way) > kOnePoint ? glm::normalize(way) : alone;
            up -= glm::dot(up, way) * way;
            if (glm::length(up) < 1e-6f) // Up along the way: any square to it will do
                up = std::abs(way.y) < 0.9f ? glm::vec3 { 0, 1, 0 } - way.y * way : glm::vec3 { 1, 0, 0 } - way.x * way;
            up = glm::normalize(up);
            glm::mat4 frame(1.0f);
            frame[0] = glm::vec4(glm::cross(up, way), 0);
            frame[1] = glm::vec4(up, 0);
            frame[2] = glm::vec4(way, 0);
            frame[3] = glm::vec4((front + rear) / 2.0f, 1);
            return frame;
        }
        glm::mat4 frame_at(const TrackCourse* course, Axles at)
        {
            return frame_between(course_point(course, at.front), course_point(course, at.rear), course_up(course, at.front) + course_up(course, at.rear), course_direction(course, (at.front + at.rear) / 2));
        }
        /// A frame's inverse: as it is a turn and a shift, the turn's transpose and the shift taken back.
        glm::mat4 undone(const glm::mat4* frame)
        {
            glm::mat4 back = glm::transpose(glm::mat4(glm::mat3(*frame)));
            back[3] = glm::vec4(-(glm::mat3(back) * glm::vec3((*frame)[3])), 1);
            return back;
        }
        /// Track from the rear of the car ahead of `link` to the front of the car behind it: from where the one couples
        /// on, the link's reach on, less how far back from its front the other couples on. Below zero where the cars'
        /// ends overlap.
        f32 link_gap(const object::CarFit* ahead, const object::CarFit* link, const object::CarFit* behind)
        {
            return ahead->link_rear - ahead->length + link->length - behind->link_front;
        }
    } // namespace

    glm::mat4 moved_along(const TrackCourse* course, const glm::mat4* saved, Axles saved_at, f32 by)
    {
        const auto mat4_2 = frame_at(course, saved_at);
        return frame_at(course, { saved_at.front + by, saved_at.rear + by }) * undone(&mat4_2) * *saved;
    }

    f32 carried_length(const object::ObjectModel* model)
    {
        f32 length = 0;
        for (usize k = 1; k < model->carried.size(); ++k)
            length += glm::distance(model->carried[k - 1], model->carried[k]);
        return length;
    }

    glm::mat4 lift_car_place(const TrackCourse* course, LiftRun run, const object::ObjectModel* model, f32 at)
    {
        const object::CarFit fit = model->car_fit.value_or(object::CarFit { });
        const f32 span = std::max(fit.rear_wheels - fit.front_wheels, 0.0f);
        // Its front wheels go from a wheelbase up the rails to their top, as it goes from the bottom to the top.
        const f32 climb = std::max(run.to - run.from, 1e-3f);
        const auto place_at = [&](f32 d, bool turned) {
            const f32 front = run.from + span + (std::clamp(d, run.from, run.to) - run.from) * std::max(run.to - run.from - span, 0.0f) / climb;
            const glm::mat4 half = turned ? math::rotation(glm::pi<f32>(), glm::vec3(0, 0, 1)) : glm::mat4(1.0f);
            return frame_at(course, { front, front - span }) * half * glm::translate(glm::mat4(1.0f), -fit.on_track);
        };
        if (model->carried.empty())
            return place_at(at, false);
        const glm::vec3 entry = course_point(course, run.entry);
        const auto start_off = [&](bool turned) { return glm::distance(glm::vec3(place_at(run.from, turned) * glm::vec4(model->carried.front(), 1)), entry); };
        return place_at(at, start_off(true) < start_off(false));
    }

    glm::mat4 moved_on_lift(const TrackCourse* course, LiftRun lift, const object::ObjectModel* model, const glm::mat4* lift_place, const glm::mat4* saved, Axles saved_at, Axles on)
    {
        const f32 carried = carried_length(model);
        // A wheel `x` along the car's track: where it is, and up there.
        const auto wheel = [&](f32 x) -> std::pair<glm::vec3, glm::vec3> {
            if (x < 0 || model->carried.size() < 2)
                return { course_point(course, lift.entry + x), course_up(course, lift.entry + x) };
            if (x > carried)
                return { course_point(course, lift.to + x - carried), course_up(course, lift.to + x - carried) };
            usize k = 1;
            f32 before = 0;
            for (; k + 1 < model->carried.size() && before + glm::distance(model->carried[k - 1], model->carried[k]) < x; ++k)
                before += glm::distance(model->carried[k - 1], model->carried[k]);
            const f32 step = glm::distance(model->carried[k - 1], model->carried[k]);
            const f32 t = step > 0 ? std::clamp((x - before) / step, 0.0f, 1.0f) : 0.0f;
            const glm::vec3 up = k < model->carried_ups.size() ? glm::mix(model->carried_ups[k - 1], model->carried_ups[k], t) : glm::vec3(0, 1, 0);
            return { glm::vec3(*lift_place * glm::vec4(glm::mix(model->carried[k - 1], model->carried[k], t), 1)), glm::mat3(*lift_place) * up };
        };
        const auto [front, front_up] = wheel(on.front);
        const auto [rear, rear_up] = wheel(on.rear);
        const glm::vec3 alone = glm::mat3(*lift_place) * (model->carried.size() >= 2 ? glm::normalize(model->carried.back() - model->carried.front()) : glm::vec3(0, 0, 1));
        const auto mat4_3 = frame_at(course, saved_at);
        return frame_between(front, rear, front_up + rear_up, alone) * undone(&mat4_3) * *saved;
    }

    f32 train_length(std::span<const object::CarFit> fits)
    {
        f32 length = 0;
        for (usize k = 0; k < fits.size(); ++k)
            length += k > 0 && k + 1 < fits.size() && fits[k].link ? link_gap(&fits[k - 1], &fits[k], &fits[k + 1]) : fits[k].length;
        return length;
    }

    i32 trains_fitting(const TrackCourse* course, std::span<const object::CarFit> fits, bool blocks, std::optional<u32> cap)
    {
        i32 most = static_cast<i32>(course->length() / 2 / (train_length(fits) + kTrainGap));
        if (cap)
            most = std::min(most, static_cast<i32>(*cap));
        if (blocks && course->kinds.size() > 1)
            most = std::min(most, static_cast<i32>(block_ends(course).size()) - 1);
        return std::max(most, 1);
    }

    std::vector<f32> train_fronts(const TrackCourse* course, f32 start, f32 length, i32 count, bool blocks)
    {
        const f32 whole = course->length();
        if (count < 1)
            return { };
        if (whole <= 0)
            return { start };
        // Each block end by how far on from `start` it is; the start is a station's end, whether found or not.
        struct Spot
        {
            f32 ahead = 0;
            bool station = false;
            f32 room = 0; ///< Track behind it, back to the block end before
            f32 used = 0; ///< Of that, taken by trains queued there
        };
        constexpr f32 kSame = 0.01f; // Metres apart that count as one place
        std::vector<Spot> spots { { .ahead = 0, .station = true } };
        for (const BlockEnd& end : block_ends(course))
            if (const f32 ahead = std::fmod(std::fmod(end.at - start, whole) + whole, whole); ahead > kSame && ahead < whole - kSame)
                spots.push_back({ .ahead = ahead, .station = end.station });
        std::ranges::sort(spots, { }, &Spot::ahead);
        for (usize i = 0; i < spots.size(); ++i)
            spots[i].room = i == 0 ? whole - spots.back().ahead : spots[i].ahead - spots[i - 1].ahead;
        // Stations first, a train at each in turn going back round the track from the start, then queued behind
        // those there; then the other block ends the same way, so the next train waits in the block behind the
        // station rather than in the one it sets off into. Kept a block apart, a block takes one. A train with room
        // nowhere is left out; the gap is only between trains, so one as long as its station stands in it.
        std::vector<f32> fronts;
        for (const bool stations : { true, false })
            for (bool placed = true; placed && std::cmp_less(fronts.size(), count);)
            {
                placed = false;
                for (usize k = 0; k < spots.size(); ++k)
                {
                    Spot& spot = spots[(spots.size() - k) % spots.size()];
                    if (spot.station != stations || std::cmp_greater_equal(fronts.size(), count) || (blocks && spot.used > 0) || spot.used + length > spot.room + kSame)
                        continue;
                    fronts.push_back(std::fmod(start + spot.ahead - spot.used + whole, whole));
                    spot.used += length + kTrainGap;
                    placed = true;
                }
            }
        if (fronts.empty())
            fronts.push_back(start);
        return fronts;
    }

    i32 cars_fitting(const TrackCourse* course, std::span<const f32> lengths, i32 fewest)
    {
        const std::vector<f32> runs = station_runs(course);
        const f32 shortest = runs.empty() ? std::numeric_limits<f32>::max() : std::ranges::min(runs);
        i32 fit = 0;
        for (i32 cars = std::max(fewest, 1); cars <= static_cast<i32>(lengths.size()); ++cars)
            if (lengths[static_cast<usize>(cars - 1)] <= shortest)
                fit = cars;
        return fit;
    }

    void stand_train(const TrackCourse* course, save::model::Train* train, std::span<const object::CarFit> fits, f32 front)
    {
        if (fits.empty())
            return;
        train->distance = { front };
        train->length = { };
        train->racing.reset(); // Stood in the track's middle, out of any race's lanes
        f32 at = front;
        const auto fit_of = [&](usize k) -> const object::CarFit& { return fits[std::min(k, fits.size() - 1)]; };
        for (usize k = 0; k < train->cars.size(); ++k)
        {
            save::model::Car& car = train->cars[k];
            const object::CarFit& fit = fit_of(k);
            car.distance = { at };
            glm::mat4 frame;
            if (fit.link && k > 0 && k + 1 < train->cars.size())
            {
                // From where the car ahead couples on back along the track, its ends lifted to the height the cars
                // couple at.
                const object::CarFit& ahead = fit_of(k - 1);
                const object::CarFit& behind = fit_of(k + 1);
                car.length = { link_gap(&ahead, &fit, &behind) };
                car.front_wheel_distance = train->cars[k - 1].distance.value - ahead.link_rear;
                car.rear_wheel_distance = car.front_wheel_distance - fit.length;
                frame = glm::translate(frame_at(course, { car.front_wheel_distance, car.rear_wheel_distance }), { 0, (ahead.link_height + behind.link_height) / 2 - fit.link_height, 0 });
            }
            else
            {
                car.length = { fit.length };
                car.front_wheel_distance = at - fit.front_wheels;
                car.rear_wheel_distance = at - fit.rear_wheels;
                frame = frame_at(course, { car.front_wheel_distance, car.rear_wheel_distance });
            }
            const glm::mat4 place = glm::translate(frame, -fit.on_track);
            car.position = { place[3].x, place[3].y, place[3].z };
            const glm::quat turn = glm::quat_cast(glm::mat3(place));
            const glm::vec3 axis = glm::angle(turn) > 0 ? glm::axis(turn) * glm::angle(turn) : glm::vec3(0.0f);
            car.orientation = { axis.x, axis.y, axis.z };
            car.position_valid = true;
            at -= car.length.value;
            train->length.value += car.length.value;
        }
    }

    std::optional<ArmAngles> arm_angles_at(const TrackCourse* course, std::span<const std::optional<ArmAngles>> held, f32 distance)
    {
        const usize n = std::min(course->piece_starts.size(), held.size());
        const f32 length = course->length();
        if (n == 0 || length <= 0)
            return std::nullopt;
        if (course->closed)
            distance = std::fmod(std::fmod(distance, length) + length, length);
        const auto middle = [&](usize i) { return (course->piece_starts[i] + (i + 1 < course->piece_starts.size() ? course->piece_starts[i + 1] : length)) / 2; };
        // The piece the car is on, and the one whose middle is on the other side of it.
        const usize on = static_cast<usize>(std::ranges::upper_bound(course->piece_starts.begin(), course->piece_starts.begin() + static_cast<std::ptrdiff_t>(n), distance) - course->piece_starts.begin()) - 1;
        const usize piece = std::min(on, n - 1);
        const bool behind = distance < middle(piece);
        std::optional<usize> other;
        if (behind && piece > 0)
            other = piece - 1;
        else if (!behind && piece + 1 < n)
            other = piece + 1;
        else if (course->closed)
            other = behind ? n - 1 : 0;
        const std::optional<ArmAngles>& here = held[piece];
        const std::optional<ArmAngles> there = other ? held[*other] : std::nullopt;
        if (!here || !there)
            return here ? here : there;
        // From the earlier middle to the later one, a whole course further on where they wrap round.
        f32 from = behind ? middle(*other) : middle(piece);
        f32 to = behind ? middle(piece) : middle(*other);
        if (to < from)
            (behind ? from : to) += behind ? -length : length;
        f32 at = distance;
        if (at < from)
            at += length;
        const f32 t = to > from ? std::clamp((at - from) / (to - from), 0.0f, 1.0f) : 0.0f;
        const ArmAngles& a = behind ? *there : *here;
        const ArmAngles& b = behind ? *here : *there;
        ArmAngles out;
        for (usize j = 0; j < out.size(); ++j)
            out[j] = a[j] + (b[j] - a[j]) * t;
        return out;
    }

} // namespace rct3::park::track
