// SPDX-License-Identifier: GPL-3.0-or-later
#include "particles/show_effect.hpp"

#include "core/types.hpp"
#include "save/save_file.hpp"
#include "save/value.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <expected>
#include <numbers>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace rct3::particles
{

    namespace
    {

        // A description is kept under either of two class names, with the same fields.
        constexpr std::array<std::string_view, 2> kJetClasses { "WaterJetDesc", "WaterJetBaseDesc" };
        constexpr std::array<std::string_view, 2> kLaserClasses { "LaserDesc", "LaserBaseDesc" };
        constexpr std::array<std::string_view, 1> kDrawingClasses { "LaserWritingLetter" };
        constexpr i64 kMostBeams = 256;       ///< Beams of one laser, at most: the shipped ones have up to 50
        constexpr usize kTimelineSlots = 20;  ///< A timeline's slots for points, in every shipped file
        constexpr usize kDrawingSlots = 1022; ///< A drawing's slots for points, in every shipped file
        constexpr u32 kPreviewSide = 16;      ///< A drawing's preview picture is this many pixels each way
        /// The header the shipped laser and water jet files carry.
        constexpr save::Header kEffectFileHeader { .words = { 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0xFFFFFFFFu, 0xFFFFFFFFu, 0, 0 } };

        f32 number(const save::Value* parent, std::string_view name)
        {
            const auto v = parent->field(name);
            if (v && v->kind() == save::ValueKind::Float)
                return v->as_float();
            return v && v->kind() == save::ValueKind::Integer ? static_cast<f32>(v->as_integer()) : 0.0f;
        }

        i64 whole(const save::Value* parent, std::string_view name)
        {
            const auto v = parent->field(name);
            return v && v->kind() == save::ValueKind::Integer ? v->as_integer() : 0;
        }

        std::span<const save::Value> list(const save::Value* parent, std::string_view name)
        {
            const auto v = parent->field(name);
            return v && v->kind() == save::ValueKind::List ? v->items() : std::span<const save::Value> { };
        }

        bool of_class(const save::SaveFile* file, const save::Object* o, std::span<const std::string_view> names)
        {
            return o->class_index < file->classes.size() && std::ranges::contains(names, file->classes[o->class_index].name);
        }

        /// Object `id`, decoded, when it is of one of `classes`.
        std::optional<save::DecodedObject> object(const save::SaveFile* file, const save::ObjectIndex* index, u64 id, std::span<const std::string_view> classes)
        {
            const auto o = index->find(id);
            if (!o || !of_class(file, &*o, classes))
                return std::nullopt;
            auto decoded = save::decode_object(file, &*o);
            return decoded ? std::optional(std::move(*decoded)) : std::nullopt;
        }

        /// The object `parent`'s reference `name` points to, whatever its class.
        std::optional<save::DecodedObject> referred(const save::SaveFile* file, const save::ObjectIndex* index, const save::Value* parent, std::string_view name)
        {
            const auto ref = parent->field(name);
            if (!ref || ref->kind() != save::ValueKind::Reference)
                return std::nullopt;
            const auto o = index->find(ref->as_reference());
            if (!o)
                return std::nullopt;
            auto decoded = save::decode_object(file, &*o);
            return decoded ? std::optional(std::move(*decoded)) : std::nullopt;
        }

        struct TimelinePoint
        {
            f32 time = 0; ///< 0 to 1 over the timeline
            save::DecodedObject element { };
        };

        /// The control points in use of timeline `name` of `desc`, earliest first: files keep them in the order they
        /// were added.
        std::vector<TimelinePoint> timeline(const save::SaveFile* file, const save::ObjectIndex* index, const save::Value* desc, std::string_view name)
        {
            std::vector<TimelinePoint> points;
            const auto blender = referred(file, index, desc, name);
            if (!blender)
                return points;
            const f32 longest = number(&blender->fields, "MaxTime");
            const auto stored = list(&blender->fields, "FixedPts");
            // Past the count the slots hold leftovers, not points.
            const usize used = static_cast<usize>(std::clamp<i64>(whole(&blender->fields, "NumPts"), 0, static_cast<i64>(stored.size())));
            for (const save::Value& point : stored.first(used))
            {
                const f32 time = longest > 0 ? number(&point, "PointTime") / longest : 0.0f;
                // A time that is not a number would leave the points unorderable.
                if (auto element = std::isfinite(time) ? referred(file, index, &point, "BlenderElement") : std::nullopt)
                    points.push_back({ .time = time, .element = std::move(*element) });
            }
            std::ranges::stable_sort(points, { }, &TimelinePoint::time);
            return points;
        }

        Curve numbers(const save::SaveFile* file, const save::ObjectIndex* index, const save::Value* desc, std::string_view name)
        {
            Curve c;
            for (const TimelinePoint& point : timeline(file, index, desc, name))
            {
                c.times.push_back(point.time);
                c.values.push_back(number(&point.element.fields, "Float"));
            }
            return c;
        }

        /// A colour timeline: each point a colour packed opacity, red, green, blue from the highest byte down.
        std::array<Curve, 4> colours(const save::SaveFile* file, const save::ObjectIndex* index, const save::Value* desc)
        {
            std::array<Curve, 4> rgba;
            for (const TimelinePoint& point : timeline(file, index, desc, "ColourBlender"))
            {
                const u32 argb = static_cast<u32>(whole(&point.element.fields, "Colour"));
                for (const auto [channel, shift] : { std::pair { 0, 16 }, { 1, 8 }, { 2, 0 }, { 3, 24 } })
                {
                    rgba[channel].times.push_back(point.time);
                    rgba[channel].values.push_back(static_cast<f32>(argb >> shift & 0xff) / 255.0f);
                }
            }
            return rgba;
        }

        LaserDrawing drawing_of(const save::Value* letter)
        {
            const auto stored = list(letter, "DragPoints");
            const auto lit = list(letter, "SolidConnection");
            const usize used = static_cast<usize>(std::clamp<i64>(whole(letter, "NumPts"), 0, static_cast<i64>(stored.size())));
            LaserDrawing drawing { .seconds = number(letter, "Duration") };
            for (usize i = 0; i < used; ++i)
                drawing.points.push_back({ .at = { number(&stored[i], "X"), number(&stored[i], "Y") }, .lit = i < lit.size() && lit[i].as_bool() });
            return drawing;
        }

        struct Root
        {
            save::SaveFile file { };
            u64 id = 0;
        };

        /// The container `data` and the first object in it of one of `classes`, for the readers of loose files.
        std::expected<Root, ShowEffectError> root_of(std::span<const std::byte> data, std::span<const std::string_view> classes)
        {
            auto file = save::read_save(data, { .verify_checksum = false });
            if (!file)
                return std::unexpected(ShowEffectError::Container);
            const auto root = std::ranges::find_if(file->objects, [&](const save::Object& o) { return of_class(&*file, &o, classes); });
            if (root == file->objects.end())
                return std::unexpected(ShowEffectError::NoEffect);
            const u64 id = root->id;
            return Root { .file = std::move(*file), .id = id };
        }

        // Writing: the classes as the shipped files lay them out, each field's name and type, in name order.

        using save::Attribute;
        using save::Value;
        using save::ValueKind;

        Attribute scalar(std::string_view name, std::string_view type, u32 size)
        {
            return { .name = name, .type = type, .size = size };
        }

        Attribute pointer(std::string_view name)
        {
            return scalar(name, "managedobjectptr", 8);
        }

        save::Class layout(std::string_view name)
        {
            if (name == "Blender")
                return { .name = name, .attributes = { scalar("DurationTransform", "bool", 1), { .name = "FixedPts", .type = "array", .children = { pointer("BlenderElement"), scalar("PointTime", "float32", 4) } }, scalar("MaxTime", "float32", 4), scalar("NumPts", "int32", 4) } };
            if (name == "FloatBlenderElement")
                return { .name = name, .attributes = { scalar("Float", "float32", 4) } };
            if (name == "ColourBlenderElement")
                return { .name = name, .attributes = { scalar("Colour", "int32", 4) } };
            if (name == "WaterJetBaseDesc")
                return { .name = name, .attributes = { pointer("ColourBlender"), pointer("DiameterDeltaBlender"), scalar("Duration", "float32", 4), pointer("ElevationBlender"), { .name = "Name", .type = "string" }, pointer("PressureBlender"), scalar("Type", "int32", 4) } };
            if (name == "LaserDesc")
                return { .name = name, .attributes = { pointer("ColourBlender"), scalar("Duration", "float32", 4), pointer("ElevationBlender"), scalar("ImageSpread", "float32", 4), pointer("LaserWord"), { .name = "Name", .type = "string" }, scalar("NumBeams", "int32", 4), scalar("Power", "float32", 4), scalar("RenderType", "int32", 4), pointer("RotVelBlender"), pointer("SpreadBlender"), scalar("TrailDuration", "float32", 4) } };
            if (name == "LaserWritingWord")
                return { .name = name, .attributes = { { .name = "LetterNames", .type = "array", .children = { { .name = "Fn", .type = "string" } } }, { .name = "Letters", .type = "array", .children = { pointer("Ltr") } } } };
            // LaserWritingLetter
            return { .name = name, .attributes = { { .name = "DragPoints", .type = "array", .children = { scalar("X", "float32", 4), scalar("Y", "float32", 4) } }, scalar("Duration", "float32", 4), scalar("NumPts", "int32", 4), { .name = "Preview", .type = "managedImage" }, scalar("SimplificationConst", "int32", 4), { .name = "SolidConnection", .type = "array", .children = { scalar("S", "bool", 1) } } } };
        }

        /// The objects of a file being written, the first its root, with the classes they use.
        struct FileWriter
        {
            std::vector<save::Class> classes { };
            std::vector<std::pair<u32, u64>> heads { }; ///< Each object's class and id
            std::vector<Value> bodies { };
            std::vector<std::vector<std::byte>> keep { }; ///< Bytes raw values point into
            u64 next_id = 1;

            /// Adds an object of class `name`, its fields in the class's order; returns its id.
            u64 add(std::string_view name, std::vector<Value> fields)
            {
                auto known = std::ranges::find(classes, name, &save::Class::name);
                if (known == classes.end())
                {
                    classes.push_back(layout(name));
                    known = classes.end() - 1;
                }
                std::vector<std::string_view> names;
                for (const Attribute& a : known->attributes)
                    names.push_back(a.name);
                heads.emplace_back(static_cast<u32>(known - classes.begin()), next_id);
                bodies.push_back(Value::make_struct(std::move(names), std::move(fields)));
                return next_id++;
            }

            /// The file, the object added last, which points at the others, first: the game reads the first object as
            /// the file's.
            std::expected<std::vector<std::byte>, ShowEffectError> finish()
            {
                std::vector<usize> order;
                if (!heads.empty())
                    order.push_back(heads.size() - 1);
                for (usize i = 0; i + 1 < heads.size(); ++i)
                    order.push_back(i);
                std::vector<std::vector<std::byte>> payloads;
                payloads.reserve(heads.size());
                std::vector<save::ObjectRecord> records;
                for (const usize i : order)
                {
                    auto payload = save::encode_object(&classes[heads[i].first], &bodies[i]);
                    if (!payload)
                        return std::unexpected(ShowEffectError::BadObject);
                    payloads.push_back(std::move(*payload));
                    records.push_back({ .class_index = heads[i].first, .id = heads[i].second, .payload = payloads.back() });
                }
                auto file = save::write_save(kEffectFileHeader, classes, records);
                if (!file)
                    return std::unexpected(ShowEffectError::BadObject);
                return std::move(*file);
            }
        };

        /// A timeline of `points` value objects at `times` (0 to 1) over `seconds`, in the slots the shipped files
        /// have; returns its id.
        u64 add_timeline(FileWriter* w, f32 seconds, std::span<const f32> times, std::span<const u64> points)
        {
            std::vector<Value> slots;
            const usize count = std::max(points.size(), kTimelineSlots);
            for (usize i = 0; i < count; ++i)
            {
                // Past the points the shipped files repeat a reference with a filler time; nothing reads them.
                const u64 element = i < points.size() ? points[i] : (points.empty() ? 0 : points.back());
                std::vector<Value> slot;
                slot.push_back(Value::make_reference(element));
                slot.push_back(Value::make_float(i < times.size() ? times[i] * seconds : 0.0f));
                slots.push_back(Value::make_struct({ "BlenderElement", "PointTime" }, std::move(slot)));
            }
            std::vector<Value> fields;
            fields.push_back(Value::make_bool(true)); // The points move with the duration when the player changes it
            fields.push_back(Value::make_list(std::move(slots)));
            fields.push_back(Value::make_float(seconds));
            fields.push_back(Value::make_integer(static_cast<i64>(points.size())));
            return w->add("Blender", std::move(fields));
        }

        u64 add_numbers(FileWriter* w, f32 seconds, const Curve* c)
        {
            std::vector<u64> points;
            for (const f32 v : c->values)
            {
                std::vector<Value> f;
                f.push_back(Value::make_float(v));
                points.push_back(w->add("FloatBlenderElement", std::move(f)));
            }
            return add_timeline(w, seconds, std::span(c->times).first(std::min(c->times.size(), points.size())), points);
        }

        /// A colour timeline with a point at each time any of the four channels has one.
        u64 add_colours(FileWriter* w, f32 seconds, const std::array<Curve, 4>* rgba)
        {
            std::vector<f32> times;
            for (const Curve& c : *rgba)
                times.insert(times.end(), c.times.begin(), c.times.end());
            std::ranges::sort(times);
            const auto [first, last] = std::ranges::unique(times);
            times.erase(first, last);
            std::vector<u64> points;
            for (const f32 t : times)
            {
                u32 argb = 0;
                for (const auto [channel, shift] : { std::pair { 0, 16 }, { 1, 8 }, { 2, 0 }, { 3, 24 } })
                {
                    const f32 v = (*rgba)[channel].values.empty() ? 1.0f : (*rgba)[channel].at(t);
                    argb |= static_cast<u32>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)) << shift;
                }
                std::vector<Value> f;
                f.push_back(Value::make_integer(static_cast<i32>(argb)));
                points.push_back(w->add("ColourBlenderElement", std::move(f)));
            }
            return add_timeline(w, seconds, times, points);
        }

        /// A drawing as a LaserWritingLetter, in the slots the shipped files have.
        u64 add_drawing(FileWriter* w, const LaserDrawing* d)
        {
            const usize count = std::max(d->points.size(), kDrawingSlots);
            std::vector<Value> at;
            std::vector<Value> lit;
            for (usize i = 0; i < count; ++i)
            {
                const LaserPoint p = i < d->points.size() ? d->points[i] : LaserPoint { };
                std::vector<Value> xy;
                xy.push_back(Value::make_float(p.at.x));
                xy.push_back(Value::make_float(p.at.y));
                at.push_back(Value::make_struct({ "X", "Y" }, std::move(xy)));
                lit.push_back(Value::make_bool(p.lit));
            }
            // shortcut: the preview is left white, so the game's list shows a blank picture; draw the points into it
            // when the drawing pad comes.
            std::vector<std::byte> preview;
            const auto put = [&](u32 v) {
                for (u32 i = 0; i < 4; ++i)
                    preview.push_back(static_cast<std::byte>(v >> (8 * i)));
            };
            put(0xFFFFFFFFu);
            put(5); // The picture's kind, 5 in every shipped drawing
            put(1);
            put(kPreviewSide * kPreviewSide * 4);
            preview.resize(preview.size() + kPreviewSide * kPreviewSide * 4, std::byte { 0xFF });
            std::vector<Value> fields;
            fields.push_back(Value::make_list(std::move(at)));
            fields.push_back(Value::make_float(d->seconds));
            fields.push_back(Value::make_integer(static_cast<i64>(d->points.size())));
            fields.push_back(Value::make_raw(preview));
            fields.push_back(Value::make_integer(1)); // A setting of the drawing pad, 1 in every shipped drawing
            fields.push_back(Value::make_list(std::move(lit)));
            w->keep.push_back(std::move(preview)); // The raw value points into these bytes
            return w->add("LaserWritingLetter", std::move(fields));
        }

    } // namespace

    const char* to_string(ShowEffectError e) noexcept
    {
        switch (e)
        {
            case ShowEffectError::Container:
                return "not a readable container";
            case ShowEffectError::NoEffect:
                return "no effect of that kind in it";
            case ShowEffectError::BadObject:
                return "an object could not be decoded";
        }
        return "unknown";
    }

    std::optional<JetPattern> water_jet_in(const save::SaveFile* file, const save::ObjectIndex* index, u64 id)
    {
        const auto desc = object(file, index, id, kJetClasses);
        if (!desc)
            return std::nullopt;
        const save::Value& fields = desc->fields;
        const auto text = fields.field("Name");
        return JetPattern {
            .name = text && text->kind() == save::ValueKind::String ? std::string(text->text()) : std::string { },
            .seconds = number(&fields, "Duration"),
            .pressure = numbers(file, index, &fields, "PressureBlender"),
            .elevation = numbers(file, index, &fields, "ElevationBlender"),
            .widening = numbers(file, index, &fields, "DiameterDeltaBlender"),
            .colour = colours(file, index, &fields),
        };
    }

    std::optional<Laser> laser_in(const save::SaveFile* file, const save::ObjectIndex* index, u64 id)
    {
        const auto desc = object(file, index, id, kLaserClasses);
        if (!desc)
            return std::nullopt;
        const save::Value& fields = desc->fields;
        const auto text = fields.field("Name");
        const i64 look = whole(&fields, "RenderType");
        Laser laser {
            .name = text && text->kind() == save::ValueKind::String ? std::string(text->text()) : std::string { },
            .seconds = number(&fields, "Duration"),
            .look = look == 1 ? LaserLook::Plane
                : look == 2   ? LaserLook::Drawing
                              : LaserLook::Cone,
            .beams = static_cast<i32>(std::clamp<i64>(whole(&fields, "NumBeams"), 0, kMostBeams)),
            .power = number(&fields, "Power"),
            .trail_seconds = number(&fields, "TrailDuration"),
            .drawing_scale = number(&fields, "ImageSpread"),
            .centred = whole(&fields, "DoCentre") != 0,
            .colour = colours(file, index, &fields),
            .elevation = numbers(file, index, &fields, "ElevationBlender"),
            .spin = numbers(file, index, &fields, "RotVelBlender"),
            .width = numbers(file, index, &fields, "SpreadBlender"),
        };
        if (const auto word = referred(file, index, &fields, "LaserWord"))
            for (const save::Value& ref : list(&word->fields, "Letters"))
                if (ref.kind() == save::ValueKind::Reference)
                    if (const auto letter = object(file, index, ref.as_reference(), kDrawingClasses))
                        laser.drawings.push_back(drawing_of(&letter->fields));
        return laser;
    }

    std::expected<JetPattern, ShowEffectError> read_water_jet(std::span<const std::byte> data)
    {
        const auto root = root_of(data, kJetClasses);
        if (!root)
            return std::unexpected(root.error());
        const auto object_index = save::ObjectIndex(&root->file);
        auto jet = water_jet_in(&root->file, &object_index, root->id);
        if (!jet)
            return std::unexpected(ShowEffectError::BadObject);
        return std::move(*jet);
    }

    f32 laser_turn(const Laser* laser, f32 seconds) noexcept
    {
        const Curve& spin = laser->spin;
        if (spin.values.empty() || laser->seconds <= 0)
            return 0;
        // The area under the spin curve, held flat before its first point and after its last: exact by trapezoids,
        // as it runs straight between points.
        const f32 end = std::max(seconds / laser->seconds, 0.0f);
        f32 area = 0;
        f32 from = 0;
        for (const f32 time : spin.times)
        {
            const f32 to = std::min(time, end);
            if (to > from)
                area += (to - from) * (spin.at(from) + spin.at(to)) / 2;
            from = std::max(from, to);
        }
        if (end > from)
            area += (end - from) * spin.values.back();
        return area * laser->seconds;
    }

    LaserPoint laser_pen(const Laser* laser, f32 seconds)
    {
        // Each drawing is laid from its first point, and the next one goes on from where it ends.
        glm::vec2 start { 0.0f };
        glm::vec2 low { 0.0f }, high { 0.0f };
        LaserPoint pen { };
        bool found = false;
        f32 left = seconds;
        for (const LaserDrawing& d : laser->drawings)
        {
            if (d.points.empty() || d.seconds <= 0)
                continue;
            const glm::vec2 first = d.points.front().at;
            for (const LaserPoint& p : d.points)
            {
                low = glm::min(low, start + p.at - first);
                high = glm::max(high, start + p.at - first);
            }
            if (!found && left >= 0 && left < d.seconds)
            {
                const f32 place = left / d.seconds * static_cast<f32>(d.points.size());
                const auto i = static_cast<usize>(place);
                if (i + 1 < d.points.size())
                {
                    const f32 share = place - static_cast<f32>(i);
                    pen = { .at = start + glm::mix(d.points[i].at, d.points[i + 1].at, share) - first, .lit = d.points[i + 1].lit };
                }
                else
                    pen = { .at = start + d.points.back().at - first, .lit = false };
                found = true;
            }
            left -= d.seconds;
            start += d.points.back().at - first;
            if (found && !laser->centred)
                break;
        }
        if (!found)
            pen = { .at = start, .lit = false };
        if (laser->centred)
            pen.at -= (low + high) / 2.0f;
        return pen;
    }

    void laser_beams(const Laser* laser, f32 seconds, std::vector<glm::vec3>* ways)
    {
        ways->clear();
        if (laser->look == LaserLook::Drawing)
        {
            const LaserPoint pen = laser_pen(laser, seconds);
            if (!pen.lit)
                return;
            constexpr f32 kPadWidth = 32; // The drawing pad's units across
            const glm::vec2 turn = pen.at * (laser->drawing_scale / kPadWidth * std::numbers::pi_v<f32> / 180);
            ways->push_back({ std::cos(turn.y) * std::sin(turn.x), std::cos(turn.y) * std::cos(turn.x), std::sin(turn.y) });
            return;
        }
        if (laser->beams <= 0)
            return;
        const f32 t = laser->seconds > 0 ? seconds / laser->seconds : 0.0f;
        const f32 elevation = laser->elevation.values.empty() ? 0.0f : laser->elevation.at(t);
        const f32 turn = laser_turn(laser, seconds);
        const auto count = static_cast<usize>(laser->beams);
        const bool cone = laser->look == LaserLook::Cone;
        for (usize i = 0; i < count; ++i)
        {
            const f32 share = static_cast<f32>(i) / static_cast<f32>(count);
            const f32 round = cone ? turn + share * 2 * std::numbers::pi_v<f32> : turn;
            const f32 up = cone || count == 1 ? elevation : elevation + (std::numbers::pi_v<f32> - 2 * elevation) * static_cast<f32>(i) / static_cast<f32>(count - 1);
            ways->push_back({ std::cos(up) * std::sin(round), std::sin(up), std::cos(up) * std::cos(round) });
        }
    }

    std::expected<Laser, ShowEffectError> read_laser(std::span<const std::byte> data)
    {
        const auto root = root_of(data, kLaserClasses);
        if (!root)
            return std::unexpected(root.error());
        const auto index = save::ObjectIndex(&root->file);
        auto laser = laser_in(&root->file, &index, root->id);
        if (!laser)
            return std::unexpected(ShowEffectError::BadObject);
        return std::move(*laser);
    }

    std::expected<LaserDrawing, ShowEffectError> read_laser_drawing(std::span<const std::byte> data)
    {
        const auto root = root_of(data, kDrawingClasses);
        if (!root)
            return std::unexpected(root.error());
        const auto index = save::ObjectIndex(&root->file);
        const auto letter = object(&root->file, &index, root->id, kDrawingClasses);
        if (!letter)
            return std::unexpected(ShowEffectError::BadObject);
        return drawing_of(&letter->fields);
    }

    std::expected<std::vector<std::byte>, ShowEffectError> write_water_jet(const JetPattern* jet)
    {
        FileWriter w;
        const u64 colour = add_colours(&w, jet->seconds, &jet->colour);
        const u64 widening = add_numbers(&w, jet->seconds, &jet->widening);
        const u64 elevation = add_numbers(&w, jet->seconds, &jet->elevation);
        const u64 pressure = add_numbers(&w, jet->seconds, &jet->pressure);
        std::vector<Value> f;
        f.push_back(Value::make_reference(colour));
        f.push_back(Value::make_reference(widening));
        f.push_back(Value::make_float(jet->seconds));
        f.push_back(Value::make_reference(elevation));
        f.push_back(Value::make_string(jet->name));
        f.push_back(Value::make_reference(pressure));
        f.push_back(Value::make_integer(1)); // 1 in every shipped jet
        (void)w.add("WaterJetBaseDesc", std::move(f));
        return w.finish();
    }

    std::expected<std::vector<std::byte>, ShowEffectError> write_laser(const Laser* laser)
    {
        FileWriter w;
        std::vector<Value> letters;
        std::vector<Value> names;
        for (const LaserDrawing& d : laser->drawings)
        {
            letters.push_back(Value::make_reference(add_drawing(&w, &d)));
            names.push_back(Value::make_string({ }));
        }
        std::vector<Value> word;
        word.push_back(Value::make_list(std::move(names)));
        word.push_back(Value::make_list(std::move(letters)));
        const u64 word_id = w.add("LaserWritingWord", std::move(word));
        const u64 colour = add_colours(&w, laser->seconds, &laser->colour);
        const u64 elevation = add_numbers(&w, laser->seconds, &laser->elevation);
        const u64 spin = add_numbers(&w, laser->seconds, &laser->spin);
        const u64 width = add_numbers(&w, laser->seconds, &laser->width);
        std::vector<Value> f;
        f.push_back(Value::make_reference(colour));
        f.push_back(Value::make_float(laser->seconds));
        f.push_back(Value::make_reference(elevation));
        f.push_back(Value::make_float(laser->drawing_scale));
        f.push_back(Value::make_reference(word_id));
        f.push_back(Value::make_string(laser->name));
        f.push_back(Value::make_integer(laser->beams));
        f.push_back(Value::make_float(laser->power));
        f.push_back(Value::make_integer(static_cast<i64>(laser->look)));
        f.push_back(Value::make_reference(spin));
        f.push_back(Value::make_reference(width));
        f.push_back(Value::make_float(laser->trail_seconds));
        (void)w.add("LaserDesc", std::move(f));
        return w.finish();
    }

    std::expected<std::vector<std::byte>, ShowEffectError> write_laser_drawing(const LaserDrawing* drawing)
    {
        FileWriter w;
        (void)add_drawing(&w, drawing);
        return w.finish();
    }

} // namespace rct3::particles
