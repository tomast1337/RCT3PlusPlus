// SPDX-License-Identifier: GPL-3.0-or-later
#include "save/model/tutorial.hpp"

#include "core/types.hpp"

#include <doctest/doctest.h>
#include <vector>

using namespace rct3::save;
using namespace rct3::save::model;

namespace
{
    // Field names follow the format; every value is invented.
    Value step(std::string title, std::string text, std::vector<std::string> triggers, i64 position, i64 width)
    {
        std::vector<Value> trigger_values;
        for (auto& t : triggers)
        {
            std::vector<Value> fields;
            fields.push_back(Value::make_string(std::move(t)));
            fields.push_back(Value::make_integer(3));
            trigger_values.push_back(Value::make_struct({ "Name", "Type" }, std::move(fields)));
        }
        std::vector<Value> fields;
        fields.push_back(Value::make_string(std::move(title)));
        fields.push_back(Value::make_string(std::move(text)));
        fields.push_back(Value::make_list(std::move(trigger_values)));
        fields.push_back(Value::make_integer(position));
        fields.push_back(Value::make_integer(width));
        return Value::make_struct({ "StepTitle", "Text", "Triggers", "WindowPos", "WindowWidth" }, std::move(fields));
    }
} // namespace

TEST_CASE("a tutorial object gives its name, title and steps in order")
{
    std::vector<Value> steps;
    steps.push_back(step("First", "Look around.", { }, 0, 300));
    steps.push_back(step("Second", "Build a stall.", { "StallPlaced", "WindowOpened" }, 1, 250));
    std::vector<Value> fields;
    fields.push_back(Value::make_integer(1));
    fields.push_back(Value::make_list(std::move(steps)));
    fields.push_back(Value::make_string("Lessons"));
    fields.push_back(Value::make_string("Lessons in a park"));
    DecodedObject object;
    object.fields = Value::make_struct({ "Flags", "Steps", "TutorialName", "TutorialTitle" }, std::move(fields));

    const TutorialScript t = tutorial_from(&object);
    CHECK(t.name == "Lessons");
    CHECK(t.title == "Lessons in a park");
    REQUIRE(t.steps.size() == 2);
    CHECK(t.steps[0].title == "First");
    CHECK(t.steps[0].text == "Look around.");
    CHECK(t.steps[0].triggers.empty());
    CHECK(t.steps[0].window_width == 300);
    REQUIRE(t.steps[1].triggers.size() == 2);
    CHECK(t.steps[1].triggers[0].target == "StallPlaced");
    CHECK(t.steps[1].triggers[0].kind == TutorialTriggerKind::Pressed);
    CHECK(t.steps[1].triggers[1].target == "WindowOpened");
    CHECK(t.steps[1].window_position == 1);
}

TEST_CASE("a step reads what it leaves usable, what flashes and how it starts")
{
    std::vector<Value> allowed_fields;
    allowed_fields.push_back(Value::make_bool(true));
    allowed_fields.push_back(Value::make_bool(false));
    allowed_fields.push_back(Value::make_string("Area:Knob.Panel"));
    std::vector<Value> allowed;
    allowed.push_back(Value::make_struct({ "AndChildren", "Highlight", "WindowsToActivate" }, std::move(allowed_fields)));

    std::vector<Value> trigger_fields;
    trigger_fields.push_back(Value::make_string("Area:Panel"));
    trigger_fields.push_back(Value::make_integer(5));
    std::vector<Value> triggers;
    triggers.push_back(Value::make_struct({ "Name", "Type" }, std::move(trigger_fields)));

    std::vector<Value> fields;
    fields.push_back(Value::make_string("Area:Knob.Panel"));
    fields.push_back(Value::make_integer(1));
    fields.push_back(Value::make_integer(1));
    fields.push_back(Value::make_integer(12));
    fields.push_back(Value::make_integer(34));
    fields.push_back(Value::make_integer(-1));
    fields.push_back(Value::make_integer(36));
    fields.push_back(Value::make_integer(3));
    fields.push_back(Value::make_list(std::move(triggers)));
    fields.push_back(Value::make_list(std::move(allowed)));
    std::vector<Value> steps;
    steps.push_back(Value::make_struct({ "FlashingWindow", "ForceNormalCamera", "ForceOnTop", "RestrictTrackPlacementX", "RestrictTrackPlacementY", "RestrictTrackPlacementX2", "RestrictTrackPlacementY2", "StepRepeat", "Triggers", "WindowsToActivate" }, std::move(fields)));
    std::vector<Value> object_fields;
    object_fields.push_back(Value::make_list(std::move(steps)));
    DecodedObject object;
    object.fields = Value::make_struct({ "Steps" }, std::move(object_fields));

    const TutorialScript t = tutorial_from(&object);
    REQUIRE(t.steps.size() == 1);
    const TutorialStep& s = t.steps[0];
    CHECK(s.flashing == "Area:Knob.Panel");
    CHECK(s.normal_camera);
    CHECK(s.on_top);
    CHECK(s.repeats == 3);
    REQUIRE(s.track_tiles);
    // A missing second corner leaves that side at the first.
    CHECK(s.track_tiles->x0 == 12);
    CHECK(s.track_tiles->x1 == 12);
    CHECK(s.track_tiles->y0 == 34);
    CHECK(s.track_tiles->y1 == 36);
    REQUIRE(s.triggers.size() == 1);
    CHECK(s.triggers[0].kind == TutorialTriggerKind::AlreadyShown);
    REQUIRE(s.allowed.size() == 1);
    CHECK(s.allowed[0].target == "Area:Knob.Panel");
    CHECK(s.allowed[0].with_children);
    CHECK_FALSE(s.allowed[0].marked);
}

TEST_CASE("a step with no tile stored marks none")
{
    std::vector<Value> fields;
    fields.push_back(Value::make_integer(-1));
    fields.push_back(Value::make_integer(-1));
    std::vector<Value> steps;
    steps.push_back(Value::make_struct({ "RestrictTrackPlacementX", "RestrictTrackPlacementY" }, std::move(fields)));
    std::vector<Value> object_fields;
    object_fields.push_back(Value::make_list(std::move(steps)));
    DecodedObject object;
    object.fields = Value::make_struct({ "Steps" }, std::move(object_fields));
    const TutorialScript t = tutorial_from(&object);
    REQUIRE(t.steps.size() == 1);
    CHECK_FALSE(t.steps[0].track_tiles);
    CHECK(t.steps[0].repeats == 0);
}

TEST_CASE("missing or mistyped fields leave the tutorial empty rather than failing")
{
    std::vector<Value> fields;
    fields.push_back(Value::make_integer(7));
    DecodedObject object;
    object.fields = Value::make_struct({ "Steps" }, std::move(fields));
    const TutorialScript t = tutorial_from(&object);
    CHECK(t.name.empty());
    CHECK(t.steps.empty());
}

TEST_CASE("a save without a tutorial has none")
{
    const SaveFile empty;
    const auto t = load_tutorial(&empty);
    REQUIRE(t);
    CHECK_FALSE(t->has_value());
}
