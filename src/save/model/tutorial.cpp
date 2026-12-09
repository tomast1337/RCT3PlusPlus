// SPDX-License-Identifier: GPL-3.0-or-later
#include "save/model/tutorial.hpp"

#include "core/minus_one.hpp"
#include "core/types.hpp"

#include <algorithm>

namespace rct3::save::model
{

    namespace
    {
        namespace names
        {
            constexpr std::string_view kClass = "Tutorial";
            constexpr std::string_view kName = "TutorialName";
            constexpr std::string_view kTitle = "TutorialTitle";
            constexpr std::string_view kSteps = "Steps";
            constexpr std::string_view kStepTitle = "StepTitle";
            constexpr std::string_view kText = "Text";
            constexpr std::string_view kTriggers = "Triggers";
            constexpr std::string_view kTriggerName = "Name";
            constexpr std::string_view kTriggerType = "Type";
            constexpr std::string_view kAllowed = "WindowsToActivate";
            constexpr std::string_view kAllowedPath = "WindowsToActivate";
            constexpr std::string_view kHighlight = "Highlight";
            constexpr std::string_view kAndChildren = "AndChildren";
            constexpr std::string_view kFlashing = "FlashingWindow";
            constexpr std::string_view kRepeat = "StepRepeat";
            constexpr std::string_view kOnTop = "ForceOnTop";
            constexpr std::string_view kNormalCamera = "ForceNormalCamera";
            constexpr std::string_view kTrackX = "RestrictTrackPlacementX";
            constexpr std::string_view kTrackY = "RestrictTrackPlacementY";
            constexpr std::string_view kTrackX2 = "RestrictTrackPlacementX2";
            constexpr std::string_view kTrackY2 = "RestrictTrackPlacementY2";
            constexpr std::string_view kWindowPos = "WindowPos";
            constexpr std::string_view kWindowWidth = "WindowWidth";
        } // namespace names

        std::string text_of(std::optional<const Value&> v)
        {
            return v && v->kind() == ValueKind::String ? std::string(v->text()) : std::string { };
        }

        i32 int_of(std::optional<const Value&> v)
        {
            return v && v->kind() == ValueKind::Integer ? static_cast<i32>(v->as_integer()) : 0;
        }

        bool flag_of(std::optional<const Value&> v)
        {
            if (!v)
                return false;
            if (v->kind() == ValueKind::Bool)
                return v->as_bool();
            return v->kind() == ValueKind::Integer && v->as_integer() != 0;
        }

        std::span<const Value> list_of(std::optional<const Value&> v)
        {
            return v && v->kind() == ValueKind::List ? v->items() : std::span<const Value> { };
        }

        TutorialTriggerKind trigger_kind(i32 stored)
        {
            switch (stored)
            {
                case 1:
                    return TutorialTriggerKind::Opened;
                case 2:
                    return TutorialTriggerKind::Closed;
                case 3:
                    return TutorialTriggerKind::Pressed;
                case 4:
                    return TutorialTriggerKind::Placed;
                case 5:
                    return TutorialTriggerKind::AlreadyShown;
                default:
                    return TutorialTriggerKind::Unknown;
            }
        }

        std::vector<TutorialAllowed> allowed_from(std::optional<const Value&> list)
        {
            std::vector<TutorialAllowed> out;
            for (const Value& a : list_of(list))
            {
                if (a.kind() == ValueKind::Struct)
                    out.push_back({ .target = text_of(a.field(names::kAllowedPath)), .marked = flag_of(a.field(names::kHighlight)), .with_children = flag_of(a.field(names::kAndChildren)) });
            }
            return out;
        }

        TutorialStep step_from(const Value* v)
        {
            TutorialStep s;
            if (v->kind() != ValueKind::Struct)
                return s;
            s.title = text_of(v->field(names::kStepTitle));
            s.text = text_of(v->field(names::kText));
            s.window_position = int_of(v->field(names::kWindowPos));
            s.window_width = int_of(v->field(names::kWindowWidth));
            for (const Value& t : list_of(v->field(names::kTriggers)))
            {
                if (t.kind() == ValueKind::Struct)
                    s.triggers.push_back({ .kind = trigger_kind(int_of(t.field(names::kTriggerType))), .target = text_of(t.field(names::kTriggerName)) });
            }
            s.allowed = allowed_from(v->field(names::kAllowed));
            s.flashing = text_of(v->field(names::kFlashing));
            s.repeats = static_cast<u32>(std::max(0, int_of(v->field(names::kRepeat))));
            s.on_top = flag_of(v->field(names::kOnTop));
            s.normal_camera = flag_of(v->field(names::kNormalCamera));
            // A second corner kept as none means the first one's row or column.
            const auto stored = [&](std::string_view name) { return v->field(name) ? core::none_if_negative(int_of(v->field(name))) : std::nullopt; };
            const std::optional<i32> x = stored(names::kTrackX);
            const std::optional<i32> y = stored(names::kTrackY);
            if (x && y)
                s.track_tiles = TutorialTrackTiles { .x0 = *x, .y0 = *y, .x1 = stored(names::kTrackX2).value_or(*x), .y1 = stored(names::kTrackY2).value_or(*y) };
            return s;
        }
    } // namespace

    TutorialScript tutorial_from(const DecodedObject* object)
    {
        TutorialScript t;
        t.name = text_of(object->find(names::kName));
        t.title = text_of(object->find(names::kTitle));
        t.allowed = allowed_from(object->find(names::kAllowed));
        for (const Value& v : list_of(object->find(names::kSteps)))
            t.steps.push_back(step_from(&v));
        return t;
    }

    std::expected<std::optional<TutorialScript>, Error> load_tutorial(const SaveFile* file)
    {
        for (const Object& o : file->objects)
        {
            if (o.class_index >= file->classes.size() || file->classes[o.class_index].name != names::kClass)
                continue;
            const auto decoded = decode_object(file, &o);
            if (!decoded)
                return std::unexpected(decoded.error());
            return tutorial_from(&*decoded);
        }
        return std::nullopt;
    }

} // namespace rct3::save::model
