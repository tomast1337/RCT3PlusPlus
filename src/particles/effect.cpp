// SPDX-License-Identifier: GPL-3.0-or-later
#include "particles/effect.hpp"

#include "core/types.hpp"
#include "save/save_file.hpp"
#include "save/value.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace rct3::particles
{

    namespace
    {

        constexpr std::string_view kEffectClass = "ParticleBaseDesc";
        constexpr std::string_view kEmitterClass = "ParticleEmitterDesc";
        constexpr std::string_view kParticleClass = "ParticleDesc";
        /// The header the shipped particle effect files carry.
        constexpr save::Header kFileHeader { .words = { 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0xFFFFFFFFu, 0xFFFFFFFFu, 0, 0 } };
        /// An emitter's particles over its owner's life, at most: many times what a run's pool holds, so a count
        /// from a broken file cannot keep a step busy.
        constexpr f32 kMostParticles = 1 << 20;

        f32 number(const save::DecodedObject* o, std::string_view name, f32 fallback)
        {
            const auto v = o->find(name);
            if (!v)
                return fallback;
            if (v->kind() == save::ValueKind::Float)
                return v->as_float();
            if (v->kind() == save::ValueKind::Integer)
                return static_cast<f32>(v->as_integer());
            return fallback;
        }

        std::string text(const save::DecodedObject* o, std::string_view name)
        {
            const auto v = o->find(name);
            return v && v->kind() == save::ValueKind::String ? std::string(v->text()) : std::string { };
        }

        std::vector<u64> references(const save::DecodedObject* o, std::string_view name)
        {
            std::vector<u64> out;
            if (const auto v = o->find(name); v && v->kind() == save::ValueKind::List)
                for (const save::Value& item : v->items())
                    if (item.kind() == save::ValueKind::Reference)
                        out.push_back(item.as_reference());
            return out;
        }

        std::vector<f32> floats(const save::Value* list)
        {
            std::vector<f32> out;
            if (list->kind() == save::ValueKind::List)
                for (const save::Value& item : list->items())
                    if (item.kind() == save::ValueKind::Float)
                        out.push_back(item.as_float());
            return out;
        }

        Curve curve(const save::DecodedObject* o, char channel)
        {
            const std::string name = std::string("Colour") + channel;
            const auto v = o->find(name);
            if (!v || v->kind() != save::ValueKind::Struct)
                return { };
            Curve c;
            if (const auto t = v->field(name + "Times"))
                c.times = floats(&*t);
            // A time that is not a number would fall between every point and read past the curve's end.
            std::ranges::replace_if(c.times, [](f32 time) { return !std::isfinite(time); }, 0.0f);
            if (const auto values = v->field(name + "Values"))
                c.values = floats(&*values);
            if (const auto w = v->field("wrap"); w && w->kind() == save::ValueKind::Bool)
                c.wrap = w->as_bool();
            const usize n = std::min(c.times.size(), c.values.size());
            c.times.resize(n);
            c.values.resize(n);
            return c;
        }

    } // namespace

    f32 Curve::at(f32 t) const noexcept
    {
        if (values.empty())
            return 1;
        if (t <= times.front())
        {
            if (!wrap || times.size() < 2)
                return values.front();
            t += 1; // Before the first time, it is still on its way round from the last
        }
        if (t >= times.back())
        {
            if (!wrap || times.size() < 2)
                return values.back();
            const f32 gap = times.front() + 1 - times.back();
            return gap > 0 ? std::lerp(values.back(), values.front(), std::clamp((t - times.back()) / gap, 0.0f, 1.0f)) : values.front();
        }
        const auto after = static_cast<usize>(std::ranges::upper_bound(times, t) - times.begin());
        const f32 span = times[after] - times[after - 1];
        return span > 0 ? std::lerp(values[after - 1], values[after], (t - times[after - 1]) / span) : values[after];
    }

    const char* to_string(EffectError e) noexcept
    {
        switch (e)
        {
            case EffectError::Container:
                return "not a readable container";
            case EffectError::NoEffect:
                return "no effect in it";
            case EffectError::BadObject:
                return "an object could not be decoded";
            case EffectError::Unreferable:
                return "a reference names no object of its kind";
        }
        return "unknown";
    }

    std::expected<Effect, EffectError> read_effect(std::span<const std::byte> data)
    {
        const auto file = save::read_save(data, { .verify_checksum = false });
        if (!file)
            return std::unexpected(EffectError::Container);
        const save::ObjectIndex index(&*file);
        const auto class_of = [&](const save::Object& o) { return o.class_index < file->classes.size() ? file->classes[o.class_index].name : std::string_view { }; };
        const auto root = std::ranges::find_if(file->objects, [&](const save::Object& o) { return class_of(o) == kEffectClass; });
        if (root == file->objects.end())
            return std::unexpected(EffectError::NoEffect);

        Effect effect;
        std::map<u64, usize> emitter_at;
        std::map<u64, usize> particle_at;
        // Objects found but not yet read, by kind, so shared and circular references are read once.
        std::vector<std::pair<u64, bool>> pending; // id, is a particle
        const auto emitter_index = [&](u64 id) -> std::optional<usize> {
            const auto o = index.find(id);
            if (!o || class_of(*o) != kEmitterClass)
                return std::nullopt;
            const auto [at, added] = emitter_at.try_emplace(id, effect.emitters.size());
            if (added)
            {
                effect.emitters.emplace_back();
                pending.emplace_back(id, false);
            }
            return at->second;
        };
        const auto particle_index = [&](u64 id) -> std::optional<usize> {
            const auto o = index.find(id);
            if (!o || class_of(*o) != kParticleClass)
                return std::nullopt;
            const auto [at, added] = particle_at.try_emplace(id, effect.particles.size());
            if (added)
            {
                effect.particles.emplace_back();
                pending.emplace_back(id, true);
            }
            return at->second;
        };

        const auto base = save::decode_object(&*file, &*root);
        if (!base)
            return std::unexpected(EffectError::BadObject);
        effect.name = text(&*base, "Name");
        effect.cost = static_cast<i32>(number(&*base, "Cost", 0));
        effect.list_colour = { number(&*base, "IdentifyingColourR", 1), number(&*base, "IdentifyingColourG", 1), number(&*base, "IdentifyingColourB", 1) };
        effect.list_colour_dark = { number(&*base, "IdentifyingColourDarkR", 0), number(&*base, "IdentifyingColourDarkG", 0), number(&*base, "IdentifyingColourDarkB", 0) };
        effect.lifetime = number(&*base, "Lifetime", effect.lifetime);
        effect.lifetime_random = number(&*base, "LifetimeRandom", 0);
        effect.tint = { number(&*base, "ColourModifierR", 1), number(&*base, "ColourModifierG", 1), number(&*base, "ColourModifierB", 1), number(&*base, "ColourModifierA", 1) };
        effect.strength = number(&*base, "StrengthModifier", 1);
        effect.sound = text(&*base, "SoundName");
        effect.sound_near = number(&*base, "SoundMinDist", 0);
        effect.sound_far = number(&*base, "SoundMaxDist", 0);
        for (const u64 id : references(&*base, "ParticleEmitterDescs"))
        {
            const auto at = emitter_index(id);
            if (!at)
                return std::unexpected(EffectError::Unreferable);
            effect.roots.push_back(*at);
        }

        // Each object is read once, so this ends after as many rounds as the file has objects.
        while (!pending.empty())
        {
            const auto [id, is_particle] = pending.back();
            pending.pop_back();
            const auto o = save::decode_object(&*file, &(*index.find(id)));
            if (!o)
                return std::unexpected(EffectError::BadObject);
            if (!is_particle)
            {
                const f32 count = number(&*o, "NumParticles", 0);
                Emitter e {
                    .start = number(&*o, "StartTime", 0),
                    .end = number(&*o, "EndTime", 1),
                    .time_random = number(&*o, "TimeRandom", 0),
                    .count = std::isfinite(count) ? static_cast<i32>(std::clamp(count, 0.0f, kMostParticles)) : 0,
                    .count_scaled = number(&*o, "NumParticlesModifierEnable", 0) != 0,
                    .speed = number(&*o, "ParticleSpeed", 0),
                    .speed_random = number(&*o, "SpeedRandom", 0),
                    .speed_circle = number(&*o, "SpeedRandomCircle", 0),
                    .position_random = number(&*o, "PositionRandom", 0),
                    .position_circle = number(&*o, "PositionRandomCircle", 0),
                    .parent_speed = number(&*o, "ParentSpeedFactor", 0),
                    .relative = number(&*o, "ParticleRelative", 0) != 0,
                    .spin_rate = { number(&*o, "SpinRateX", 0), number(&*o, "SpinRateY", 0), number(&*o, "SpinRateZ", 0) },
                    .spin_offset = { number(&*o, "SpinOffsetX", 0), number(&*o, "SpinOffsetY", 0), number(&*o, "SpinOffsetZ", 0) },
                };
                if (const auto v = o->find("ParticleDesc"); v && v->kind() == save::ValueKind::Reference && v->as_reference() != 0)
                {
                    e.particle = particle_index(v->as_reference());
                    if (!e.particle)
                        return std::unexpected(EffectError::Unreferable);
                }
                effect.emitters[emitter_at.at(id)] = e;
                continue;
            }
            Particle p {
                .lifetime = number(&*o, "Lifetime", 1),
                .lifetime_random = number(&*o, "LifetimeRandom", 0),
                .start_size = number(&*o, "StartSize", 1),
                .end_size = number(&*o, "EndSize", 1),
                .size_random = number(&*o, "SizeRandom", 0),
                .gravity = number(&*o, "GravityScale", 0),
                .drag = number(&*o, "Drag", 0),
                .stretch = number(&*o, "VelStretch", 0),
                .up_scale = number(&*o, "UpScale", 0),
                .roll = number(&*o, "CameraSpinRate", 0),
                .spin_rate = { number(&*o, "SpinRateX", 0), number(&*o, "SpinRateY", 0) },
                .burn_length = static_cast<i32>(number(&*o, "BurnLength", 0)),
                .burn_size = number(&*o, "BurnSize", 0),
                .skin = text(&*o, "TextureNameReduced"),
                .colour = { curve(&*o, 'R'), curve(&*o, 'G'), curve(&*o, 'B'), curve(&*o, 'A') },
                .tinted = number(&*o, "ColourModifierEnable", 0) != 0,
                .sound = text(&*o, "SoundName"),
                .sound_near = number(&*o, "SoundMinDist", 0),
                .sound_far = number(&*o, "SoundMaxDist", 0),
            };
            for (const u64 child : references(&*o, "ParticleEmitterDescs"))
            {
                const auto at = emitter_index(child);
                if (!at)
                    return std::unexpected(EffectError::Unreferable);
                p.emitters.push_back(*at);
            }
            effect.particles[particle_at.at(id)] = std::move(p);
        }
        return effect;
    }

    std::expected<std::vector<std::byte>, EffectError> write_effect(const Effect* effect)
    {
        using save::Attribute;
        using save::Value;
        using save::ValueKind;
        const auto f = [](std::string_view name) { return Attribute { .name = name, .type = "float32", .size = 4 }; };
        const auto i = [](std::string_view name) { return Attribute { .name = name, .type = "int32", .size = 4 }; };
        const auto text_field = [](std::string_view name) { return Attribute { .name = name, .type = "string" }; };
        const Attribute emitter_list { .name = "ParticleEmitterDescs", .type = "array", .children = { { .name = "ParticleEmitterDescsElement", .type = "reference", .size = 8 } } };
        // What is alive of a running effect; files hold none.
        const Attribute alive { .name = "Particles", .type = "array", .children = { f("Lifetime"), { .name = "Orientation", .type = "orientation", .size = 12 }, { .name = "PlayedSound", .type = "bool", .size = 1 }, { .name = "Position", .type = "vector3", .size = 12 }, f("SizeScale"), f("Time"), { .name = "Velocity", .type = "vector3", .size = 12 } } };
        const auto curve_field = [&](char c) {
            const std::string_view names[4][3] = { { "ColourA", "ColourATimes", "ColourAValues" }, { "ColourB", "ColourBTimes", "ColourBValues" }, { "ColourG", "ColourGTimes", "ColourGValues" }, { "ColourR", "ColourRTimes", "ColourRValues" } };
            const std::string_view elements[4][2] = { { "ColourATimesElement", "ColourAValuesElement" }, { "ColourBTimesElement", "ColourBValuesElement" }, { "ColourGTimesElement", "ColourGValuesElement" }, { "ColourRTimesElement", "ColourRValuesElement" } };
            const usize k = c == 'A' ? 0 : c == 'B' ? 1 : c == 'G' ? 2 : 3;
            return Attribute { .name = names[k][0], .type = "struct", .children = { { .name = names[k][1], .type = "array", .children = { f(elements[k][0]) } }, { .name = names[k][2], .type = "array", .children = { f(elements[k][1]) } }, { .name = "wrap", .type = "bool", .size = 1 } } };
        };
        // The fields every kind shares, after the colour modifiers: cost, list colours, icon, lifetime, name, count.
        const std::vector<Attribute> tint { f("ColourModifierA"), f("ColourModifierB"), f("ColourModifierDefaultA"), f("ColourModifierDefaultB"), f("ColourModifierDefaultG"), f("ColourModifierDefaultR") };
        const std::vector<Attribute> listing { i("Cost"), f("IdentifyingColourB"), f("IdentifyingColourDarkB"), f("IdentifyingColourDarkG"), f("IdentifyingColourDarkR"), f("IdentifyingColourG"), f("IdentifyingColourR"), i("IdentifyingIcon"), f("Lifetime"), f("LifetimeRandom"), text_field("Name"), i("NumParticles"), emitter_list, alive, i("RefCount") };
        const std::vector<Attribute> sound { f("SoundMaxDist"), f("SoundMinDist"), text_field("SoundName"), f("SoundPlayTime"), f("StrengthModifier"), f("StrengthModifierDefault") };

        std::vector<save::Class> classes(3);
        classes[0] = { .name = kEffectClass };
        classes[0].attributes = tint;
        classes[0].attributes.insert(classes[0].attributes.end(), { f("ColourModifierG"), f("ColourModifierR") });
        classes[0].attributes.insert(classes[0].attributes.end(), listing.begin(), listing.end());
        classes[0].attributes.insert(classes[0].attributes.end(), sound.begin(), sound.end());
        classes[1] = { .name = kEmitterClass, .attributes = { f("EndTime"), i("NumParticles"), i("NumParticlesModifierEnable"), f("ParentSpeedFactor"), { .name = "ParticleDesc", .type = "reference", .size = 8 }, i("ParticleRelative"), f("ParticleSpeed"), f("PositionRandom"), f("PositionRandomCircle"), i("RefCount"), f("SpeedRandom"), f("SpeedRandomCircle"), f("SpinOffsetX"), f("SpinOffsetY"), f("SpinOffsetZ"), f("SpinRateX"), f("SpinRateY"), f("SpinRateZ"), f("StartTime"), f("TimeRandom") } };
        classes[2] = { .name = kParticleClass, .attributes = { f("AnimTimeScale"), i("BurnLength"), f("BurnSize"), f("CameraSpinRate"), curve_field('A'), curve_field('B'), curve_field('G') } };
        classes[2].attributes.insert(classes[2].attributes.end(), tint.begin(), tint.end());
        classes[2].attributes.insert(classes[2].attributes.end(), { i("ColourModifierEnable"), f("ColourModifierG"), f("ColourModifierR"), curve_field('R') });
        classes[2].attributes.insert(classes[2].attributes.end(), listing.begin(), listing.end());
        classes[2].attributes.insert(classes[2].attributes.end(), { f("SizeRandom") });
        classes[2].attributes.insert(classes[2].attributes.end(), sound.begin(), sound.begin() + 4);
        classes[2].attributes.insert(classes[2].attributes.end(), { f("SpinRateX"), f("SpinRateY"), f("StartSize"), f("StrengthModifier"), f("StrengthModifierDefault"), text_field("TextureNameReduced"), i("TextureTileIndex"), f("UpScale"), f("VelStretch") });

        // 1. Ids: the effect 1, its emitters next, then its particles; and how many point at each.
        const usize emitters = effect->emitters.size();
        const auto emitter_id = [](usize k) { return static_cast<u64>(2 + k); };
        const auto particle_id = [&](usize k) { return static_cast<u64>(2 + emitters + k); };
        std::vector<i32> emitter_refs(emitters, 1);
        std::vector<i32> particle_refs(effect->particles.size(), 1);
        for (const usize k : effect->roots)
            if (k < emitters)
                ++emitter_refs[k];
        for (const Particle& p : effect->particles)
            for (const usize k : p.emitters)
                if (k < emitters)
                    ++emitter_refs[k];
        for (const Emitter& e : effect->emitters)
            if (e.particle && *e.particle < particle_refs.size())
                ++particle_refs[*e.particle];

        // 2. The objects, field by field in their class's order.
        const auto emitter_refs_of = [&](std::span<const usize> list) -> std::optional<Value> {
            std::vector<Value> v;
            for (const usize k : list)
            {
                if (k >= emitters)
                    return std::nullopt;
                v.push_back(Value::make_reference(emitter_id(k)));
            }
            return Value::make_list(std::move(v));
        };
        const auto names_of = [](const save::Class* c) {
            std::vector<std::string_view> n;
            for (const Attribute& a : c->attributes)
                n.push_back(a.name);
            return n;
        };
        const auto num = [](f32 x) { return Value::make_float(x); };
        const auto whole = [](i64 x) { return Value::make_integer(x); };
        std::vector<std::pair<u32, Value>> objects;
        {
            auto roots = emitter_refs_of(effect->roots);
            if (!roots)
                return std::unexpected(EffectError::Unreferable);
            std::vector<Value> v;
            for (const f32 x : { effect->tint.a, effect->tint.b, 1.0f, 1.0f, 1.0f, 1.0f, effect->tint.g, effect->tint.r })
                v.push_back(num(x));
            v.push_back(whole(effect->cost));
            for (const f32 x : { effect->list_colour.b, effect->list_colour_dark.b, effect->list_colour_dark.g, effect->list_colour_dark.r, effect->list_colour.g, effect->list_colour.r })
                v.push_back(num(x));
            v.push_back(whole(0));
            v.push_back(num(effect->lifetime));
            v.push_back(num(effect->lifetime_random));
            v.push_back(Value::make_string(effect->name));
            v.push_back(whole(0));
            v.push_back(std::move(*roots));
            v.push_back(Value::make_list({ }));
            v.push_back(whole(1));
            v.push_back(num(effect->sound_far));
            v.push_back(num(effect->sound_near));
            v.push_back(Value::make_string(effect->sound));
            v.push_back(num(0));
            v.push_back(num(effect->strength));
            v.push_back(num(1));
            objects.emplace_back(0, Value::make_struct(names_of(&classes[0]), std::move(v)));
        }
        for (usize k = 0; k < emitters; ++k)
        {
            const Emitter& e = effect->emitters[k];
            if (e.particle && *e.particle >= effect->particles.size())
                return std::unexpected(EffectError::Unreferable);
            std::vector<Value> v;
            v.push_back(num(e.end));
            v.push_back(whole(e.count));
            v.push_back(whole(e.count_scaled ? 1 : 0));
            v.push_back(num(e.parent_speed));
            v.push_back(Value::make_reference(e.particle ? particle_id(*e.particle) : 0));
            v.push_back(whole(e.relative ? 1 : 0));
            v.push_back(num(e.speed));
            v.push_back(num(e.position_random));
            v.push_back(num(e.position_circle));
            v.push_back(whole(emitter_refs[k]));
            v.push_back(num(e.speed_random));
            v.push_back(num(e.speed_circle));
            for (const f32 x : { e.spin_offset.x, e.spin_offset.y, e.spin_offset.z, e.spin_rate.x, e.spin_rate.y, e.spin_rate.z, e.start, e.time_random })
                v.push_back(num(x));
            objects.emplace_back(1, Value::make_struct(names_of(&classes[1]), std::move(v)));
        }
        for (usize k = 0; k < effect->particles.size(); ++k)
        {
            const Particle& p = effect->particles[k];
            auto children = emitter_refs_of(p.emitters);
            if (!children)
                return std::unexpected(EffectError::Unreferable);
            const auto colour = [&](usize channel) {
                const std::string_view names[4][3] = { { "ColourRTimes", "ColourRValues", "wrap" }, { "ColourGTimes", "ColourGValues", "wrap" }, { "ColourBTimes", "ColourBValues", "wrap" }, { "ColourATimes", "ColourAValues", "wrap" } };
                const Curve& curve = p.colour[channel];
                std::vector<Value> times;
                std::vector<Value> values;
                for (const f32 t : curve.times)
                    times.push_back(num(t));
                for (const f32 x : curve.values)
                    values.push_back(num(x));
                std::vector<Value> parts;
                parts.push_back(Value::make_list(std::move(times)));
                parts.push_back(Value::make_list(std::move(values)));
                parts.push_back(Value::make_bool(curve.wrap));
                return Value::make_struct({ names[channel][0], names[channel][1], names[channel][2] }, std::move(parts));
            };
            std::vector<Value> v;
            v.push_back(num(1)); // How fast its picture's frames run, 1 in every shipped firework
            v.push_back(whole(p.burn_length));
            v.push_back(num(p.burn_size));
            v.push_back(num(p.roll));
            v.push_back(colour(3));
            v.push_back(colour(2));
            v.push_back(colour(1));
            for (const f32 x : { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f })
                v.push_back(num(x));
            v.push_back(whole(p.tinted ? 1 : 0));
            v.push_back(num(1));
            v.push_back(num(1));
            v.push_back(colour(0));
            v.push_back(whole(-1)); // Particles have no cost of their own
            // A particle's own list colours, the same in every shipped firework.
            for (const f32 x : { 0.5f, 0.25f, 0.25f, 0.25f, 0.5f, 0.5f })
                v.push_back(num(x));
            v.push_back(whole(0));
            v.push_back(num(p.lifetime));
            v.push_back(num(p.lifetime_random));
            v.push_back(Value::make_string({ }));
            v.push_back(whole(0));
            v.push_back(std::move(*children));
            v.push_back(Value::make_list({ }));
            v.push_back(whole(particle_refs[k]));
            v.push_back(num(p.size_random));
            v.push_back(num(p.sound_far));
            v.push_back(num(p.sound_near));
            v.push_back(Value::make_string(p.sound));
            v.push_back(num(0));
            v.push_back(num(p.spin_rate.x));
            v.push_back(num(p.spin_rate.y));
            v.push_back(num(p.start_size));
            v.push_back(num(1));
            v.push_back(num(1));
            v.push_back(Value::make_string(p.skin));
            v.push_back(whole(-1)); // Which tile of its picture, -1 in every shipped firework
            v.push_back(num(p.up_scale));
            v.push_back(num(p.stretch));
            objects.emplace_back(2, Value::make_struct(names_of(&classes[2]), std::move(v)));
        }

        // 3. The container.
        std::vector<std::vector<std::byte>> payloads;
        payloads.reserve(objects.size());
        std::vector<save::ObjectRecord> records;
        for (usize k = 0; k < objects.size(); ++k)
        {
            auto payload = save::encode_object(&classes[objects[k].first], &objects[k].second);
            if (!payload)
                return std::unexpected(EffectError::BadObject);
            payloads.push_back(std::move(*payload));
            records.push_back({ .class_index = objects[k].first, .id = 1 + k, .payload = payloads.back() });
        }
        auto file = save::write_save(kFileHeader, classes, records);
        if (!file)
            return std::unexpected(EffectError::BadObject);
        return std::move(*file);
    }

} // namespace rct3::particles
