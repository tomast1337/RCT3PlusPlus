// SPDX-License-Identifier: GPL-3.0-or-later
#include "parkfile/park_file.hpp"

#include "core/hash.hpp"
#include "core/types.hpp"
#include "parkfile/binary.hpp"
#include "parkfile/link_kinds.hpp"
#include "simulation/component_tags.hpp"
#include "units/units.hpp"

#include <array>
#include <cmath>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

namespace rct3::parkfile
{

    namespace
    {
        using simulation::SimWorld;
        using namespace detail;

        /// What a world keeps beside its entities, in "WRLD".
        struct RunState
        {
            u64 tick = 0;
            random::Seed seed { };
            random::RandomState gameplay { };
            f32 guest_slowdown = 1;
            bool parties_huddle_often = false;
            simulation::NameCheats cheats { };
        };

        constexpr u32 kRunVersion = 2;
        constexpr u32 kEntitiesVersion = 2;
        constexpr u32 kLinksVersion = 1;
        constexpr u32 kComponentVersion = 1;

        std::string_view name(const std::array<char, 4>* tag)
        {
            return { tag->data(), tag->size() };
        }

        /// Calls `f` with every entity `value` holds, in its members, lists and optionals.
        template<typename T, typename F> void each_entity(T* value, F f)
        {
            using Plain = std::remove_const_t<T>;
            if constexpr (std::same_as<Plain, entt::entity>)
                f(value);
            else if constexpr (Scalar<Plain> || std::same_as<Plain, std::string> || IsGlm<Plain>::value || IsBitset<Plain>::value || IsQuat<Plain>::value || IsId<Plain>::value || std::same_as<Plain, std::monostate> || std::same_as<Plain, std::vector<bool>>)
                return;
            else if constexpr (IsVector<Plain>::value || IsArray<Plain>::value)
            {
                for (auto& item : *value)
                    each_entity(&item, f);
            }
            else if constexpr (IsOptional<Plain>::value)
            {
                if (*value)
                    each_entity(&**value, f);
            }
            else if constexpr (IsVariant<Plain>::value)
                std::visit([&](auto& held) { each_entity(&held, f); }, *value);
            else
            {
                auto& [... members] = *value;
                // NOLINTNEXTLINE(clang-analyzer-core.CallAndMessage): the analyzer loses track of structured binding packs
                (each_entity(&members, f), ...);
            }
        }

        /// `value` with none in place of each entity it names that the park no longer has. The park keeps such
        /// links on purpose (an adopter gone home, a sold animal's young) and checks them before use; a file
        /// keeps none, so it never names an entity it does not hold.
        template<typename T> T without_gone(const T* value, const entt::registry* registry)
        {
            T copy = *value;
            each_entity(&copy, [&](entt::entity* e) {
                if (!registry->valid(*e))
                    *e = entt::null;
            });
            return copy;
        }

        /// Whether enumeration value `V` has a name: the compiler spells a named one by its name, any other as a cast.
        template<auto V> consteval bool named()
        {
            const std::string_view function = __PRETTY_FUNCTION__;
            return function[function.find("V = ") + 4] != '(';
        }

        /// The values of `E` looked at for a name: every one of a one-byte enumeration; of a wider one, the 1152 from
        /// -128 when signed, else from 0.
        // shortcut: a wider enumeration's names past 1151 (1023 when signed) are refused; widen when one has them.
        template<typename E> inline constexpr i64 kFirstLooked = std::is_signed_v<std::underlying_type_t<E>> ? -128 : 0;
        template<typename E> inline constexpr auto kNamed = []<usize... I>(std::index_sequence<I...>) { return std::array { named<static_cast<E>(kFirstLooked<E> + static_cast<i64>(I))>()... }; }(std::make_index_sequence<sizeof(E) == 1 ? 256 : 1152> { });

        /// What a value read is checked against, and the first thing wrong found in it.
        struct Checked
        {
            const entt::registry* registry = nullptr;
            usize nodes = 0;                 ///< The path tiles; none, places on them go unchecked
            entt::entity owner = entt::null; ///< Whose component is checked; none for a park-wide value
            std::string fault { };
        };

        template<typename T> void check_value(const T* value, Checked* c);

        /// Checks `member` of `owner`, and that each entity it names has what kLinkKinds says the link needs.
        template<typename T, typename M> void check_member(const T* owner, const M* member, Checked* c)
        {
            const auto follow = [&]<typename L>(L) {
                if (static_cast<const void*>(&(owner->*L::member)) != static_cast<const void*>(member))
                    return;
                each_entity(member, [&](const entt::entity* e) {
                    if (c->fault.empty() && !L::has(c->registry, *e, c->owner))
                        c->fault = std::format("names entity {}, which is not of the kind the link needs", entt::to_integral(*e));
                });
            };
            std::apply([&](auto... link) { (follow(link), ...); }, kLinkKinds<T>);
            check_value(member, c);
        }

        /// Finds in `value` an enumeration that is none of its values, a path tile the park does not have, or a place far
        /// off any park.
        template<typename T> void check_value(const T* value, Checked* c)
        {
            if (!c->fault.empty())
                return;
            // Any value goes in these: a thought is numbered as the original numbers them, of which only some are named.
            if constexpr (std::same_as<T, entt::entity> || std::same_as<T, std::byte> || std::same_as<T, simulation::ThoughtKind> || std::same_as<T, std::vector<bool>>)
                return;
            else if constexpr (std::is_enum_v<T>)
            {
                const i64 stored = static_cast<i64>(std::to_underlying(*value));
                const i64 at = stored - kFirstLooked<T>;
                if (at < 0 || at >= static_cast<i64>(kNamed<T>.size()) || !kNamed<T>[static_cast<usize>(at)])
                    c->fault = std::format("{} is not one of its values", stored);
            }
            else if constexpr (std::same_as<T, simulation::NodeId>)
            {
                if (c->nodes > 0 && value->value >= c->nodes)
                    c->fault = std::format("names path tile {} of {}", value->value, c->nodes);
            }
            else if constexpr (std::is_floating_point_v<T>)
            {
                if (std::isnan(*value))
                    c->fault = "holds a value that is not a number";
            }
            else if constexpr (std::same_as<T, units::Share>)
            {
                // Some way past 0 to 1, for a share the park let drift a little: far past it, a guest's way along a path
                // would put them far off it.
                if (!(value->value >= -1 && value->value <= 2))
                    c->fault = std::format("holds a share of {}", value->value);
            }
            else if constexpr (IsGlm<T>::value)
            {
                // A place or a way in the park: the park turns them to tiles and cells, which a far one overflows.
                constexpr f32 kFar = 1e6f;
                if constexpr (std::is_floating_point_v<typename T::value_type>)
                    for (glm::length_t i = 0; i < T::length(); ++i)
                        if (!(std::abs((*value)[i]) <= kFar))
                            c->fault = std::format("holds {}, which is no place in a park", (*value)[i]);
            }
            else if constexpr (Scalar<T> || std::same_as<T, std::string> || IsBitset<T>::value || IsQuat<T>::value || IsId<T>::value || std::same_as<T, std::monostate>)
                return;
            else if constexpr (IsVector<T>::value || IsArray<T>::value)
            {
                for (const auto& item : *value)
                    check_value(&item, c);
            }
            else if constexpr (IsOptional<T>::value)
            {
                if (*value)
                    check_value(&**value, c);
            }
            else if constexpr (IsVariant<T>::value)
                std::visit([&](const auto& held) { check_value(&held, c); }, *value);
            else
            {
                const auto& [... members] = *value;
                // NOLINTNEXTLINE(clang-analyzer-core.CallAndMessage): the analyzer loses track of structured binding packs
                (check_member(value, &members, c), ...);
            }
        }

        template<typename T> void write_component(Writer* w, const entt::registry* registry, std::string_view tag)
        {
            const auto* storage = registry->storage<T>();
            const usize at = begin_chunk(w, tag, kComponentVersion);
            w->number(layout_hash<T>());
            w->number(static_cast<u32>(storage != nullptr ? storage->size() : 0));
            if (storage != nullptr)
            {
                // In the storage's own order, which the park's loops go by.
                const entt::sparse_set& base = *storage;
                for (auto e = base.rbegin(); e != base.rend(); ++e)
                {
                    w->number(entt::to_integral(*e));
                    if constexpr (!std::is_empty_v<T>)
                        put(w, without_gone(&storage->get(*e), registry));
                }
            }
            end_chunk(w, at);
        }

        template<typename T> std::expected<void, std::string> read_component(Reader* r, entt::registry* registry, std::string_view tag)
        {
            if (r->number<u64>() != layout_hash<T>())
                return std::unexpected(std::format("{}: written by a build whose park model differs from this one's", tag));
            const auto count = r->number<u32>();
            // Each record is its entity, then its value.
            usize record = 4;
            if constexpr (!std::is_empty_v<T>)
                record += least_size<T>();
            if (count > r->left() / record)
                return std::unexpected(std::format("{}: {} records cannot fit in {} bytes", tag, count, r->left()));
            auto& storage = registry->storage<T>();
            for (u32 i = 0; i < count; ++i)
            {
                const auto e = static_cast<entt::entity>(r->number<u32>());
                if (!registry->valid(e) || storage.contains(e))
                    return std::unexpected(std::format("{}: record {} names entity {}, which is repeated or not in the park", tag, i, entt::to_integral(e)));
                if constexpr (std::is_empty_v<T>)
                    storage.emplace(e);
                else
                {
                    T value { };
                    get(r, value);
                    if (!r->ok())
                        return std::unexpected(std::format("{}: ends inside record {}", tag, i));
                    storage.emplace(e, std::move(value));
                }
            }
            if (r->left() != 0)
                return std::unexpected(std::format("{}: {} bytes after its records", tag, r->left()));
            return { };
        }

        std::expected<void, std::string> read_entities(Reader* r, entt::registry* registry)
        {
            const auto count = r->number<u32>();
            const auto in_use = r->number<u32>();
            if (count > r->left() / 4 || in_use > count)
                return std::unexpected(std::format("ENTS: {} entities, {} in use, cannot fit in {} bytes", count, in_use, r->left()));
            auto& storage = registry->storage<entt::entity>();
            for (u32 i = 0; i < count; ++i)
            {
                const auto e = static_cast<entt::entity>(r->number<u32>());
                if (e == entt::null || e == entt::tombstone || storage.contains(e) || storage.generate(e) != e)
                    return std::unexpected(std::format("ENTS: entity {} is invalid or repeated", entt::to_integral(e)));
            }
            // A new entity, once the destroyed ones are used up, is the lowest one never made, as in the run saved:
            // that one made every entity below the next it would make.
            // Those past the first `in_use` were destroyed, and are handed out again first.
            storage.free_list(in_use);
            if (r->left() != 0)
                return std::unexpected(std::format("ENTS: {} bytes after its entities", r->left()));
            return { };
        }

        /// Reads one chunk's payload, or skips it when the tag is not one we know.
        std::expected<void, std::string> read_chunk(std::string_view tag, u32 version, Reader* r, SimWorld* world, bool* have_entities)
        {
            const auto known = [&](u32 newest) -> std::expected<void, std::string> {
                if (version != newest)
                    return std::unexpected(std::format("{}: version {} is not one this build reads", tag, version));
                return { };
            };
            if (tag == "WRLD")
            {
                if (auto ok = known(kRunVersion); !ok)
                    return ok;
                RunState run;
                if (auto read = get_chunk(tag, r, run); !read)
                    return read;
                world->tick = run.tick;
                world->seed = run.seed;
                world->gameplay = run.gameplay;
                world->guest_slowdown = run.guest_slowdown;
                world->parties_huddle_often = run.parties_huddle_often;
                world->cheats = run.cheats;
                return { };
            }
            if (tag == "ENTS")
            {
                if (auto ok = known(kEntitiesVersion); !ok)
                    return ok;
                if (*have_entities)
                    return std::unexpected("ENTS: more than one");
                *have_entities = true;
                return read_entities(r, &world->registry);
            }
            if (tag == "PLNK")
            {
                if (auto ok = known(kLinksVersion); !ok)
                    return ok;
                std::vector<simulation::PathLink> links;
                if (auto read = get_chunk(tag, r, links); !read)
                    return read;
                world->paths.clear_links();
                for (const simulation::PathLink& link : links)
                    world->paths.link(&link);
                return { };
            }
            std::expected<void, std::string> result;
            bool matched = false;
            const auto component = [&]<typename T>(simulation::Tagged<T> t) {
                if (matched || tag != name(&t.tag))
                    return;
                matched = true;
                if (!*have_entities)
                    result = std::unexpected(std::format("{}: comes before ENTS", tag));
                else if (auto ok = known(kComponentVersion); !ok)
                    result = ok;
                else if (!world->registry.storage<T>().empty())
                    result = std::unexpected(std::format("{}: more than one", tag));
                else
                    result = read_component<T>(r, &world->registry, tag);
            };
            std::apply([&](auto... t) { (component(t), ...); }, simulation::kComponents);
            const auto park_value = [&]<typename T>(simulation::Tagged<T> t) {
                if (matched || tag != name(&t.tag))
                    return;
                matched = true;
                if (auto ok = known(kComponentVersion); !ok)
                    result = ok;
                else
                {
                    T value { };
                    if (auto read = get_chunk(tag, r, value); !read)
                        result = read;
                    else
                        world->registry.ctx().insert_or_assign(std::move(value));
                }
            };
            std::apply([&](auto... t) { (park_value(t), ...); }, simulation::kParkValues);
            return result;
        }
    } // namespace

    std::vector<std::byte> write_park_file(const SimWorld* world)
    {
        Writer w;
        const auto& ctx = world->registry.ctx();
        const u32 values = std::apply([&](auto... t) { return (u32 { ctx.contains<typename decltype(t)::Type>() } + ... + 0); }, simulation::kParkValues);
        write_header(&w, static_cast<u32>(3 + std::tuple_size_v<decltype(simulation::kComponents)>) + values);

        put_chunk(&w, "WRLD", kRunVersion, RunState { .tick = world->tick, .seed = world->seed, .gameplay = world->gameplay, .guest_slowdown = world->guest_slowdown, .parties_huddle_often = world->parties_huddle_often, .cheats = world->cheats });

        // Every entity in the storage's order, the destroyed ones after those in use, so a load hands out the
        // same entities next.
        const auto& entities = *world->registry.storage<entt::entity>();
        usize at = begin_chunk(&w, "ENTS", kEntitiesVersion);
        w.number(static_cast<u32>(entities.size()));
        w.number(static_cast<u32>(entities.free_list()));
        const entt::sparse_set& base = entities;
        for (auto e = base.rbegin(); e != base.rend(); ++e)
            w.number(entt::to_integral(*e));
        end_chunk(&w, at);

        put_chunk(&w, "PLNK", kLinksVersion, world->paths.links());

        std::apply([&](auto... t) { (write_component<typename decltype(t)::Type>(&w, &world->registry, name(&t.tag)), ...); }, simulation::kComponents);
        const auto park_value = [&]<typename T>(simulation::Tagged<T> t) {
            if (ctx.contains<T>())
                put_chunk(&w, name(&t.tag), kComponentVersion, without_gone(&ctx.get<T>(), &world->registry));
        };
        std::apply([&](auto... t) { (park_value(t), ...); }, simulation::kParkValues);
        return finish_file(&w);
    }

    std::expected<void, std::string> read_park_file(std::span<const std::byte> bytes, SimWorld* world)
    {
        // Emptied in place, so what the park was given to run in (the ground under wrecks) stays.
        for (const auto [id, storage] : world->registry.storage())
            if (id != entt::type_hash<entt::entity>::value())
                storage.clear();
        world->registry.storage<entt::entity>().clear();
        std::apply([&](auto... t) { (world->registry.ctx().erase<typename decltype(t)::Type>(), ...); }, simulation::kParkValues);
        world->paths.clear_links();
        bool have_entities = false;
        if (auto read = read_chunks(bytes, [&](std::string_view tag, u32 version, Reader& body) { return read_chunk(tag, version, &body, world, &have_entities); }); !read)
            return read;
        // Every entity a value names is none or one in the park, so the park never runs on one that is not. A link
        // to one the park made and destroyed, which files written before links were dropped on save may hold,
        // becomes none; one to an entity the park never made means the file is damaged.
        entt::registry& r = world->registry;
        const auto& made = r.storage<entt::entity>();
        std::expected<void, std::string> result;
        const auto repair = [&]<typename T>(std::string_view tag, T* value) {
            each_entity(value, [&](entt::entity* e) {
                if (*e == entt::null || r.valid(*e))
                    return;
                if (result && made.current(*e) == entt::to_version(entt::entity { entt::tombstone }))
                    result = std::unexpected(std::format("{}: names entity {}, which the park never had", tag, entt::to_integral(*e)));
                *e = entt::null;
            });
        };
        const auto component = [&]<typename T>(simulation::Tagged<T> t) {
            if constexpr (!std::is_empty_v<T>)
                for (const auto [e, value] : r.view<T>().each())
                    repair(name(&t.tag), &value);
        };
        std::apply([&](auto... t) { (component(t), ...); }, simulation::kComponents);
        const auto park_value = [&]<typename T>(simulation::Tagged<T> t) {
            if (auto* value = r.ctx().find<T>())
                repair(name(&t.tag), value);
        };
        std::apply([&](auto... t) { (park_value(t), ...); }, simulation::kParkValues);
        if (!result)
            return result;

        // Then each entity has what its components come with, each link names an entity of the kind the park takes it
        // for, each enumeration is one of its values and each path tile is one of the park's, so the park never reads
        // a component that is not there, or past a list or a table.
        Checked checked { .registry = &r, .nodes = world->paths.nodes().size() };
        const auto check_component = [&]<typename T>(simulation::Tagged<T> t) {
            for (const entt::entity e : r.view<const T>())
                if (result && !kComesWith<T>.on(&r, e))
                    result = std::unexpected(std::format("{}: entity {} lacks what the component comes with", name(&t.tag), entt::to_integral(e)));
            if constexpr (!std::is_empty_v<T>)
                for (const auto [e, value] : r.view<const T>().each())
                {
                    checked.owner = e;
                    check_value(&value, &checked);
                    if (result && !checked.fault.empty())
                        result = std::unexpected(std::format("{}: entity {}'s {}", name(&t.tag), entt::to_integral(e), checked.fault));
                }
        };
        std::apply([&](auto... t) { (check_component(t), ...); }, simulation::kComponents);
        const auto check_park_value = [&]<typename T>(simulation::Tagged<T> t) {
            if (const auto* value = r.ctx().find<T>(); value != nullptr && result)
            {
                checked.owner = entt::null;
                check_value(value, &checked);
                if (!checked.fault.empty())
                    result = std::unexpected(std::format("{}: {}", name(&t.tag), checked.fault));
            }
        };
        std::apply([&](auto... t) { (check_park_value(t), ...); }, simulation::kParkValues);
        if (const auto links = world->paths.links(); result)
        {
            check_value(&links, &checked);
            if (!checked.fault.empty())
                result = std::unexpected(std::format("PLNK: {}", checked.fault));
        }
        return result;
    }

    std::expected<SimWorld, std::string> read_park_file(std::span<const std::byte> bytes)
    {
        SimWorld world;
        if (auto read = read_park_file(bytes, &world); !read)
            return std::unexpected(read.error());
        return world;
    }

    namespace detail
    {
        namespace
        {
            /// FNV-1a over the file, enough to tell a damaged one.
            u64 checksum(std::span<const std::byte> bytes)
            {
                u64 sum = core::kFnv64Offset;
                for (const std::byte b : bytes)
                    sum = (sum ^ std::to_integer<u64>(b)) * core::kFnv64Prime;
                return sum;
            }
        } // namespace

        void write_header(Writer* w, u32 chunks)
        {
            w->bytes(kMagic.data(), kMagic.size());
            w->number(kParkFileVersion);
            w->number(chunks);
        }

        std::vector<std::byte> finish_file(Writer* w)
        {
            std::vector<std::byte> bytes = w->take();
            Writer sum;
            sum.number(checksum(bytes));
            bytes.append_range(sum.take());
            return bytes;
        }

        std::expected<void, std::string> read_chunks(std::span<const std::byte> bytes, const std::function<std::expected<void, std::string>(std::string_view tag, u32 version, Reader& body)>& chunk)
        {
            Reader r(bytes);
            std::array<char, 8> magic { };
            r.take(magic.data(), magic.size());
            if (!r.ok() || magic != kMagic)
                return std::unexpected("not a park file");
            const auto version = r.number<u32>();
            if (!r.ok())
                return std::unexpected("the header is cut short");
            if (version == 0 || version > kParkFileVersion)
                return std::unexpected(std::format("file format version {} is newer than this build reads ({})", version, kParkFileVersion));
            // Version 1 files have no checksum.
            if (version >= 2)
            {
                if (bytes.size() < kMagic.size() + 4 + sizeof(u64))
                    return std::unexpected("the file is cut short");
                const auto body = bytes.first(bytes.size() - sizeof(u64));
                Reader stored(bytes.last(sizeof(u64)));
                if (stored.number<u64>() != checksum(body))
                    return std::unexpected("the file is damaged: its checksum does not match");
                r = Reader(body);
                r.slice(kMagic.size() + 4);
            }
            const auto chunks = r.number<u32>();
            if (!r.ok())
                return std::unexpected("the header is cut short");
            if (chunks > r.left() / kChunkHeader)
                return std::unexpected(std::format("{} chunks cannot fit in {} bytes", chunks, r.left()));
            for (u32 i = 0; i < chunks; ++i)
            {
                std::array<char, 4> tag { };
                r.take(tag.data(), tag.size());
                const auto chunk_version = r.number<u32>();
                const auto length = r.number<u64>();
                const std::span<const std::byte> payload = r.slice(length <= r.left() ? static_cast<usize>(length) : r.left() + 1);
                if (!r.ok())
                    return std::unexpected(std::format("chunk {} is cut short", i));
                Reader body(payload);
                const std::string_view name(tag.data(), tag.size());
                if (auto read = chunk(name, chunk_version, body); !read)
                    return read;
                if (!body.ok())
                    return std::unexpected(std::format("{}: ends early", name));
            }
            if (r.left() != 0)
                return std::unexpected(std::format("{} bytes after the last chunk", r.left()));
            return { };
        }
    } // namespace detail

} // namespace rct3::parkfile
