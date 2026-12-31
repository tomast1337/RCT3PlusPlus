// SPDX-License-Identifier: GPL-3.0-or-later
#include "save/model/raw_parts.hpp"

#include "core/types.hpp"
#include "save/left_out.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <optional>
#include <string_view>

namespace rct3::save::model
{

    namespace
    {

        /// A class kept: every field, or only those named. A name ending in '_' stands for every class it begins.
        struct KeptClass
        {
            std::string_view name;
            std::array<std::string_view, 5> only { };
            std::string_view unless_same_as { }; ///< A field the first of `only` is not kept while it equals
        };

        constexpr std::array kKeptClasses {
            // Riders' and walkers' sessions on attractions, and an animal's walk along a spline.
            KeptClass { "TrackedRidePersonInfo" },
            KeptClass { "SplinePathPersonInfo" },
            KeptClass { "StallPersonInfo" },
            KeptClass { "SpecialAttractionPersonInfo" },
            KeptClass { "ViewingGalleryPersonInfo" },
            KeptClass { "ViewingGalleryPersonStrategy" },
            KeptClass { "MiniGolfPersonInfo" },
            KeptClass { "ChangingRoomPersonInfo" },
            KeptClass { "WalkAlongTrackPersonInfo" },
            KeptClass { "WalkAlongTrackPersonInfoInteractionStrategyAquarium" },
            KeptClass { "WalkAlongTrackPersonInfosOnTrackPiece" },
            KeptClass { "AttractionLazyRiverPersonStrategy" },
            KeptClass { "AttractionSlidePersonStrategy" },
            KeptClass { "WALMoveSpline" },
            // Scenery a passing train sets off, and the track pieces that do it or that walkers queue along.
            KeptClass { "RideEventBehaviour" },
            KeptClass { "TrackPiece", { "RideEventTriggers", "WalkAlongTrackPersonInfosOnTrackPiece" } },
            // Jumping fountains: their groups, the displays the groups play, and each path fountain.
            KeptClass { "FountainGroup" },
            KeptClass { "JFDisplay_" },
            KeptClass { "PathFountainBehaviour" },
            // The structure clipboard and rides' scenery selections, toys, cars' water tanks and particle effects, fake queues, camera
            // flights.
            KeptClass { "SavedSelection" },
            KeptClass { "WildAnimalItem" },
            KeptClass { "RideCarInstance", { "NumTanks", "WaterTanks", "RCParticles" } },
            KeptClass { "FakeQueueLine" },
            KeptClass { "FlyingCameraRoute" },
            // Placed items' own texture maps, photo spots' views, and which animals a viewing gallery looks at from
            // where.
            KeptClass { "IEUVProvider" },
            KeptClass { "VistaPointBehaviour" },
            KeptClass { "ViewingGalleryInstance", { "AnimalViewingSlots", "SpeciesNearby", "StartRow", "StartCol", "GalleryDirection" } },
            // The colours of a placed item's lights; the same as its own colours on most items.
            KeptClass { "SceneryItem", { "LightFlexiColourField" }, "FlexiColourField" },
        };

        std::optional<const KeptClass&> kept_class(std::string_view name)
        {
            for (const KeptClass& k : kKeptClasses)
                if (k.name == name || (k.name.ends_with('_') && name.starts_with(k.name)))
                    return k;
            return std::nullopt;
        }

        /// Appends `v`, found at `path` ("Outer[2].Inner"; `schema` without the places), and what it holds.
        void keep(const Value* v, std::string_view class_name, const std::string* path, const std::string* schema, std::vector<RawField>* out)
        {
            const ValueKind kind = v->kind();
            switch (kind)
            {
                case ValueKind::Bool:
                    out->push_back({ .path = *path, .kind = kind, .value = v->as_bool() });
                    break;
                case ValueKind::Integer:
                    out->push_back({ .path = *path, .kind = kind, .value = v->as_integer() });
                    break;
                case ValueKind::Float:
                    out->push_back({ .path = *path, .kind = kind, .value = v->as_float() });
                    break;
                case ValueKind::String:
                    out->push_back({ .path = *path, .kind = kind, .value = std::string(v->text()) });
                    break;
                case ValueKind::Reference:
                    out->push_back({ .path = *path, .kind = kind, .value = RawRef { v->as_reference() } });
                    break;
                case ValueKind::Vector3:
                case ValueKind::Orientation:
                case ValueKind::Matrix44:
                case ValueKind::FloatArray:
                    out->push_back({ .path = *path, .kind = kind, .value = std::vector<f32>(v->floats().begin(), v->floats().end()) });
                    break;
                case ValueKind::Raw:
                {
                    std::vector<u8> bytes;
                    std::ranges::transform(v->raw(), std::back_inserter(bytes), [](std::byte b) { return static_cast<u8>(b); });
                    out->push_back({ .path = *path, .kind = kind, .value = std::move(bytes) });
                    break;
                }
                case ValueKind::List:
                {
                    const auto items = v->items();
                    out->push_back({ .path = *path, .kind = kind, .value = static_cast<i64>(items.size()) });
                    for (usize i = 0; i < items.size(); ++i)
                    {
                        const std::string at = std::format("{}[{}]", *path, i);
                        keep(&items[i], class_name, &at, schema, out);
                    }
                    break;
                }
                case ValueKind::Struct:
                {
                    const auto names = v->names();
                    const auto items = v->items();
                    for (usize i = 0; i < names.size() && i < items.size(); ++i)
                    {
                        const std::string inner = schema->empty() ? std::string(names[i]) : std::format("{}.{}", *schema, names[i]);
                        if (skip_reason(class_name, inner))
                            continue;
                        (void)v->field(names[i]); // Marks it looked up (save/left_out.hpp)
                        const std::string at = path->empty() ? std::string(names[i]) : std::format("{}.{}", *path, names[i]);
                        keep(&items[i], class_name, &at, &inner, out);
                    }
                    break;
                }
            }
        }

        /// Whether `a` and `b` hold the same numbers, in structs alike; the fields of `a` it compares are looked up.
        bool same(const Value* a, const Value* b)
        {
            if (a->kind() != b->kind())
                return false;
            if (a->kind() != ValueKind::Struct)
                return a->kind() == ValueKind::Integer && a->as_integer() == b->as_integer();
            const auto names = a->names();
            const auto mine = a->items();
            const auto theirs = b->items();
            if (mine.size() != theirs.size())
                return false;
            for (usize i = 0; i < mine.size() && i < names.size(); ++i)
            {
                (void)a->field(names[i]);
                if (!same(&mine[i], &theirs[i]))
                    return false;
            }
            return true;
        }

        /// Whether `v` holds anything: a list with items, a true bool, a number other than nought, or an object of
        /// the file.
        bool holds(const Value* v, const ObjectIndex* index)
        {
            switch (v->kind())
            {
                case ValueKind::List:
                    return !v->items().empty();
                case ValueKind::Bool:
                case ValueKind::Integer:
                    return v->as_integer() != 0;
                case ValueKind::Reference:
                    return index->find(v->as_reference()).has_value();
                case ValueKind::Struct:
                    return true;
                default:
                    return false;
            }
        }

    } // namespace

    RawParts read_raw_parts(const SaveFile* file, const ObjectIndex* index)
    {
        std::vector<std::optional<KeptClass>> kept(file->classes.size());
        for (usize i = 0; i < file->classes.size(); ++i)
            if (const auto k = kept_class(file->classes[i].name))
                kept[i] = *k;
        RawParts parts;
        const std::string none;
        for (const Object& o : file->objects)
        {
            if (o.class_index >= kept.size() || !kept[o.class_index])
                continue;
            const auto decoded = decode_object(file, &o);
            if (!decoded)
                continue;
            RawObject raw { .id = decoded->id, .class_name = std::string(decoded->class_name) };
            const KeptClass& k = *kept[o.class_index];
            if (k.only[0].empty())
                keep(&decoded->fields, decoded->class_name, &none, &none, &raw.fields);
            else
            {
                const auto twin = k.unless_same_as.empty() ? std::nullopt : decoded->find(k.unless_same_as);
                if (const auto first = decoded->find(k.only[0]); twin && first && same(&*first, &*twin))
                    continue;
                bool any = false;
                for (const std::string_view name : k.only)
                    if (const auto f = name.empty() ? std::nullopt : decoded->find(name); f && holds(&*f, index))
                    {
                        const std::string path(name);
                        keep(&*f, decoded->class_name, &path, &path, &raw.fields);
                        any = true;
                    }
                if (!any)
                    continue;
            }
            parts.objects.push_back(std::move(raw));
        }
        return parts;
    }

} // namespace rct3::save::model
