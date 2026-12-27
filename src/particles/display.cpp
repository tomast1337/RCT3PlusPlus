// SPDX-License-Identifier: GPL-3.0-or-later
#include "particles/display.hpp"

#include "core/types.hpp"
#include "save/save_file.hpp"
#include "save/value.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace rct3::particles
{

    namespace
    {

        constexpr std::string_view kDisplayClass = "SavedFireworkDisplay";
        constexpr std::string_view kParkDisplayClass = "FireworkDisplay";

        /// A whole number field. Some files declare one as a 32-bit float yet store the number's own bits.
        i64 whole(const save::Value* parent, std::string_view name)
        {
            const auto v = parent->field(name);
            if (!v)
                return 0;
            if (v->kind() == save::ValueKind::Integer)
                return v->as_integer();
            if (v->kind() == save::ValueKind::Float)
                return std::bit_cast<i32>(v->as_float());
            return 0;
        }

        f32 number(const save::Value* parent, std::string_view name)
        {
            const auto v = parent->field(name);
            if (v && v->kind() == save::ValueKind::Float)
                return v->as_float();
            return v && v->kind() == save::ValueKind::Integer ? static_cast<f32>(v->as_integer()) : 0.0f;
        }

        bool flag(const save::Value* parent, std::string_view name)
        {
            const auto v = parent->field(name);
            return v && v->kind() == save::ValueKind::Bool && v->as_bool();
        }

        std::string text(const save::Value* parent, std::string_view name)
        {
            const auto v = parent->field(name);
            return v && v->kind() == save::ValueKind::String ? std::string(v->text()) : std::string { };
        }

        std::span<const save::Value> list(const save::Value* parent, std::string_view name)
        {
            const auto v = parent->field(name);
            return v && v->kind() == save::ValueKind::List ? v->items() : std::span<const save::Value> { };
        }

    } // namespace

    const char* to_string(DisplayError e) noexcept
    {
        switch (e)
        {
            case DisplayError::Container:
                return "not a readable container";
            case DisplayError::NoDisplay:
                return "no display in it";
            case DisplayError::BadObject:
                return "an object could not be decoded";
            case DisplayError::BadLauncher:
                return "a shot names a launcher the display does not have";
        }
        return "unknown";
    }

    namespace
    {

        /// The display `fields` hold, but for its launchers and its shots.
        Display display_of(const save::Value* fields)
        {
            return {
                .name = text(fields, "Name"),
                .music_file = text(fields, "MusicSelection"),
                .months = static_cast<u32>(whole(fields, "MonthMask")),
                .start_minutes = static_cast<i32>(whole(fields, "StartTimeMinutes")),
                .state = { .played_today = flag(fields, "PlayedToday"), .posted_message = flag(fields, "PostedMessage"), .playing_at = flag(fields, "Started") ? std::optional(number(fields, "DisplayTime")) : std::nullopt },
            };
        }

        /// A shot entry's effect, tube, time and lane, fired from `launcher`.
        Shot shot_of(const save::Value* entry, usize launcher)
        {
            std::string effect = text(entry, "Name");
            // A path inside the install, such as "Fireworks\Name.frw": the name alone.
            effect.erase(0, effect.find_last_of("\\/") + 1);
            if (const auto dot = effect.rfind('.'); dot != std::string::npos)
                effect.resize(dot);
            const i64 kind = whole(entry, "EffectType");
            // Shots are sorted by time, which a time that is not a number would leave undefined.
            const f32 seconds = number(entry, "Time");
            return {
                .kind = kind == 1 ? ShotKind::Laser
                    : kind == 2   ? ShotKind::WaterJet
                                  : ShotKind::Firework,
                .effect = std::move(effect),
                .launcher = launcher,
                .tube = static_cast<i32>(whole(entry, "SlotIndex")),
                .seconds = std::isfinite(seconds) ? seconds : 0.0f,
                .lane = static_cast<i32>(whole(entry, "Track")),
            };
        }

        bool of_class(const save::SaveFile* file, const save::Object* o, std::string_view name)
        {
            return o->class_index < file->classes.size() && file->classes[o->class_index].name == name;
        }

        /// The object id of the description a park's laser or water jet shot `entry` keeps: its source names it by
        /// reference `field`.
        std::optional<u64> described(const save::SaveFile* file, const save::ObjectIndex* index, const save::Value* entry, std::string_view field)
        {
            const auto ref = entry->field("ParticleSourceRef");
            if (!ref || ref->kind() != save::ValueKind::Reference)
                return std::nullopt;
            const auto o = index->find(ref->as_reference());
            if (!o)
                return std::nullopt;
            const auto source = save::decode_object(file, &*o);
            const auto desc = source ? source->fields.field(field) : std::nullopt;
            if (!desc || desc->kind() != save::ValueKind::Reference)
                return std::nullopt;
            return desc->as_reference();
        }

        /// The object `parent`'s reference `name` points to, decoded.
        std::optional<save::DecodedObject> referred(const save::SaveFile* file, const save::ObjectIndex* index, const save::Value* parent, std::string_view name)
        {
            const auto ref = parent->field(name);
            const auto o = ref && ref->kind() == save::ValueKind::Reference ? index->find(ref->as_reference()) : std::nullopt;
            if (!o)
                return std::nullopt;
            auto decoded = save::decode_object(file, &*o);
            return decoded ? std::optional(std::move(*decoded)) : std::nullopt;
        }

        std::optional<Aim> aim_of(const save::Value* v)
        {
            const Aim aim { .elevation = { number(v, "Elevation") }, .angle = { number(v, "Angle") } };
            if (!std::isfinite(aim.elevation.value) || !std::isfinite(aim.angle.value))
                return std::nullopt;
            return aim;
        }

        /// The aims the placed launchers of `display` keep, and its keys (`display_fields`' SlotKeyFrames): a timeline
        /// whose points are each a time in seconds and the aims of some placed launchers then. A key naming a launcher
        /// none of the display's shots fire from is left out, as nothing aims it.
        void read_aims(const save::SaveFile* file, const save::ObjectIndex* index, const save::Value* display_fields, Display* display)
        {
            for (Launcher& launcher : display->launchers)
                if (const auto o = index->find(*launcher.placed))
                    if (const auto item = save::decode_object(file, &*o))
                        if (const auto kept = item->fields.field("FireworkSlotTransform"); kept && kept->kind() == save::ValueKind::Struct)
                            launcher.aim = aim_of(&*kept).value_or(Aim { });
            const auto blender = referred(file, index, display_fields, "SlotKeyFrames");
            if (!blender)
                return;
            const auto stored = list(&blender->fields, "FixedPts");
            // Past the count the slots hold leftovers, not points; so do a key's slots past its own count.
            const usize used = static_cast<usize>(std::clamp<i64>(whole(&blender->fields, "NumPts"), 0, static_cast<i64>(stored.size())));
            for (const save::Value& point : stored.first(used))
            {
                const f32 seconds = number(&point, "PointTime");
                const auto key = std::isfinite(seconds) ? referred(file, index, &point, "BlenderElement") : std::nullopt;
                if (!key)
                    continue;
                const auto slots = list(&key->fields, "SlotInfo");
                const usize count = static_cast<usize>(std::clamp<i64>(whole(&key->fields, "NumCachedItems"), 0, static_cast<i64>(slots.size())));
                for (const save::Value& slot : slots.first(count))
                {
                    const auto item = slot.field("SceneryItem");
                    if (!item || item->kind() != save::ValueKind::Reference)
                        continue;
                    const auto launcher = std::ranges::find(display->launchers, std::optional(item->as_reference()), &Launcher::placed);
                    if (const auto aim = aim_of(&slot); aim && launcher != display->launchers.end())
                        launcher->keys.push_back({ .seconds = seconds, .aim = *aim });
                }
            }
            for (Launcher& launcher : display->launchers)
                std::ranges::stable_sort(launcher.keys, { }, &AimKey::seconds);
        }

    } // namespace

    std::expected<Display, DisplayError> read_display(std::span<const std::byte> data)
    {
        const auto file = save::read_save(data, { .verify_checksum = false });
        if (!file)
            return std::unexpected(DisplayError::Container);
        const auto root = std::ranges::find_if(file->objects, [&](const save::Object& o) { return of_class(&*file, &o, kDisplayClass); });
        if (root == file->objects.end())
            return std::unexpected(DisplayError::NoDisplay);
        const auto o = save::decode_object(&*file, &*root);
        if (!o)
            return std::unexpected(DisplayError::BadObject);
        const save::Value& fields = o->fields;
        const save::ObjectIndex index(&*file);

        Display display = display_of(&fields);
        for (const save::Value& entry : list(&fields, "SceneryEntries"))
        {
            Launcher l {
                .col = static_cast<i32>(whole(&entry, "Col")),
                .row = static_cast<i32>(whole(&entry, "Row")),
                .corner = static_cast<i32>(whole(&entry, "Corner")),
                .direction = static_cast<i32>(whole(&entry, "Dir")),
            };
            // The item is a reference to a small object naming it.
            if (const auto sid = entry.field("SID"); sid && sid->kind() == save::ValueKind::Reference)
                if (const auto item = index.find(sid->as_reference()))
                {
                    const auto named = save::decode_object(&*file, &*item);
                    if (!named)
                        return std::unexpected(DisplayError::BadObject);
                    l.item = text(&named->fields, "SYMBOLNAME");
                }
            display.launchers.push_back(std::move(l));
        }
        for (const save::Value& entry : list(&fields, "Entries"))
        {
            const i64 launcher = whole(&entry, "SceneryEntry");
            if (launcher < 0 || static_cast<usize>(launcher) >= display.launchers.size())
                return std::unexpected(DisplayError::BadLauncher);
            display.shots.push_back(shot_of(&entry, static_cast<usize>(launcher)));
        }
        std::ranges::stable_sort(display.shots, { }, &Shot::seconds);
        return display;
    }

    namespace
    {
        /// The park's own displays of `file`, or its show rides' when `shows`.
        std::expected<std::vector<Display>, DisplayError> park_displays(const save::SaveFile* file, bool shows)
        {
            std::vector<Display> displays;
            const save::ObjectIndex index(file);
            for (const save::Object& root : file->objects)
            {
                if (!of_class(file, &root, kParkDisplayClass))
                    continue;
                const auto o = save::decode_object(file, &root);
                if (!o)
                    return std::unexpected(DisplayError::BadObject);
                // A show ride keeps its show's timeline as a display too; the ride puts it on, not the calendar. A park's
                // own display may name a show controller too, one no longer in the park.
                u64 show = 0;
                if (const auto controller_ref = o->fields.field("ShowController"); controller_ref && controller_ref->kind() == save::ValueKind::Reference)
                    if (const auto controller = index.find(controller_ref->as_reference()); controller && of_class(file, &*controller, "ShowController"))
                        show = controller->id;
                if ((show != 0) != shows)
                    continue;
                Display display = display_of(&o->fields);
                display.object = root.id;
                display.show = show;
                for (const save::Value& entry : list(&o->fields, "Entries"))
                {
                    const auto item = entry.field("SceneryItemRef");
                    if (!item || item->kind() != save::ValueKind::Reference)
                        continue;
                    const u64 id = item->as_reference();
                    auto launcher = std::ranges::find(display.launchers, std::optional(id), &Launcher::placed);
                    if (launcher == display.launchers.end())
                        launcher = display.launchers.insert(launcher, Launcher { .placed = id });
                    Shot& shot = display.shots.emplace_back(shot_of(&entry, static_cast<usize>(launcher - display.launchers.begin())));
                    if (const auto jet = shot.kind == ShotKind::WaterJet ? described(file, &index, &entry, "WaterJetBaseDesc") : std::nullopt)
                        shot.jet = water_jet_in(file, &index, *jet);
                    if (const auto laser = shot.kind == ShotKind::Laser ? described(file, &index, &entry, "LaserBaseDesc") : std::nullopt)
                        shot.laser = laser_in(file, &index, *laser);
                }
                std::ranges::stable_sort(display.shots, { }, &Shot::seconds);
                read_aims(file, &index, &o->fields, &display);
                displays.push_back(std::move(display));
            }
            // A show whose display is gone gets an empty one of its own, as the game makes it one, so it is not lost.
            if (shows)
                for (const save::Object& root : file->objects)
                    if (of_class(file, &root, "ShowController") && !std::ranges::contains(displays, root.id, &Display::show))
                        displays.push_back({ .show = root.id });
            return displays;
        }
    } // namespace

    std::expected<std::vector<Display>, DisplayError> read_park_displays(const save::SaveFile* file)
    {
        return park_displays(file, false);
    }

    std::expected<std::vector<Display>, DisplayError> read_show_displays(const save::SaveFile* file)
    {
        return park_displays(file, true);
    }

    ShotKind main_kind(const Display* display)
    {
        std::array<usize, 3> counts { };
        for (const Shot& shot : display->shots)
            ++counts[static_cast<usize>(shot.kind)];
        return static_cast<ShotKind>(std::ranges::max_element(counts) - counts.begin());
    }

    f32 display_seconds(const Display* display)
    {
        f32 last = 0;
        for (const Shot& shot : display->shots)
            last = std::max(last, shot.seconds + (shot.jet ? shot.jet->seconds : shot.laser ? shot.laser->seconds : 0.0f));
        return last;
    }

    bool display_due(const Display* display, i32 month, f32 minutes)
    {
        const bool in_month = month >= 0 && month < 32 && (display->months >> month & 1u) != 0;
        const f32 since = minutes - static_cast<f32>(display->start_minutes);
        return in_month && since >= 0 && since < kStartWindowMinutes;
    }

    bool display_starts(const Display* display, bool* played_today, i32 month, f32 minutes)
    {
        if (minutes < static_cast<f32>(display->start_minutes))
            *played_today = false;
        return !*played_today && display_due(display, month, minutes);
    }

    bool display_announces(const Display* display, bool* posted, bool playing, i32 month, f32 minutes)
    {
        if (playing)
        {
            *posted = false;
            return false;
        }
        const bool in_month = month >= 0 && month < 32 && (display->months >> month & 1u) != 0;
        f32 before = static_cast<f32>(display->start_minutes) - minutes;
        if (before < 0)
            before += 24 * 60; // Tomorrow's
        const bool announces = !*posted && in_month && before < kNoticeMinutes;
        *posted = *posted || announces;
        return announces;
    }

    Aim aim_at(const Launcher* launcher, f32 seconds)
    {
        const auto& keys = launcher->keys;
        if (keys.empty())
            return launcher->aim;
        const auto after = std::ranges::upper_bound(keys, seconds, { }, &AimKey::seconds);
        if (after == keys.begin())
            return after->aim;
        const AimKey& before = *(after - 1);
        if (after == keys.end() || after->seconds <= before.seconds)
            return before.aim;
        const f32 t = (seconds - before.seconds) / (after->seconds - before.seconds);
        return {
            .elevation = { std::lerp(before.aim.elevation.value, after->aim.elevation.value, t) },
            .angle = { std::lerp(before.aim.angle.value, after->aim.angle.value, t) },
        };
    }

    glm::mat3 aimed(glm::vec3 tube, Aim aim)
    {
        // Across the tube level, so its front is the way it leans; a tube standing straight up has +z for its front.
        const glm::vec3 level { tube.z, 0, -tube.x };
        constexpr f32 kStandingUp = 1e-4f; ///< How little a tube may lean and still count as standing straight up
        const glm::vec3 across = glm::length(level) > kStandingUp ? glm::normalize(level) : glm::vec3(1, 0, 0);
        const glm::vec3 front = glm::cross(across, tube);
        const f32 up = std::cos(aim.elevation.value);
        const f32 out = std::sin(aim.elevation.value);
        const glm::mat3 tilted { across, tube * up + front * out, front * up - tube * out };
        // Turned round the tube as it stood.
        const f32 c = std::cos(aim.angle.value);
        const f32 s = std::sin(aim.angle.value);
        const auto turn = [&](glm::vec3 v) { return v * c + glm::cross(tube, v) * s + tube * glm::dot(tube, v) * (1 - c); };
        return { turn(tilted[0]), turn(tilted[1]), turn(tilted[2]) };
    }

    std::span<const Shot> advance_display(DisplayRun* run, const Display* display, f32 seconds)
    {
        run->seconds += seconds;
        const usize first = std::min(run->next_shot, display->shots.size());
        usize last = first;
        while (last < display->shots.size() && display->shots[last].seconds <= run->seconds)
            ++last;
        run->next_shot = last;
        return std::span(display->shots).subspan(first, last - first);
    }

    usize add_shot(Display* display, Shot shot)
    {
        const auto at = std::ranges::upper_bound(display->shots, shot.seconds, { }, &Shot::seconds);
        return static_cast<usize>(display->shots.insert(at, std::move(shot)) - display->shots.begin());
    }

    usize move_shot(Display* display, usize index, f32 seconds, i32 lane)
    {
        Shot shot = std::move(display->shots[index]);
        display->shots.erase(display->shots.begin() + static_cast<std::ptrdiff_t>(index));
        shot.seconds = std::max(seconds, 0.0f);
        shot.lane = std::max(lane, 0);
        return add_shot(display, std::move(shot));
    }

    usize launcher_for(Display* display, u64 placed, std::string_view item)
    {
        const auto known = std::ranges::find(display->launchers, std::optional(placed), &Launcher::placed);
        if (known != display->launchers.end())
            return static_cast<usize>(known - display->launchers.begin());
        display->launchers.push_back({ .item = std::string(item), .placed = placed });
        return display->launchers.size() - 1;
    }

} // namespace rct3::particles
