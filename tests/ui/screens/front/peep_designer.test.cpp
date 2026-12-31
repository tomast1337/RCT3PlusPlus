// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/front/peep_designer.hpp"

#include "core/types.hpp"
#include "ui/desktop.hpp"
#include "ui/game_style.hpp"

#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::ui;
using namespace rct3::ui::widgets;
using namespace rct3::ui::screens::front;
namespace person = rct3::park::person;

namespace
{
    struct Fixture
    {
        StringTable strings;
        Desktop desktop;
        PeepDesigner* designer = nullptr;

        Fixture()
        {
            strings.add("AvatarEditor_DeleteAvatarMessage", u"Delete '%NAME%'?");
            const auto style = game_skins::peep_designer_style(&builtin_palette());
            designer = &desktop.root().add<PeepDesigner>("peep_designer", &style, *build_peep_designer(&builtin_layout(), &strings), &builtin_layout(), &strings, random::Seed { .value = 3 });
            person::GroupWardrobe wardrobe;
            person::add_wardrobe_file(&wardrobe, person::PersonKind::ChildMale, "XX01_Head_Stub.common.ovl");
            designer->set_groups({ }, wardrobe);
            tick();
        }

        void tick()
        {
            desktop.layout({ 0, 0, 1024, 768 });
            const KeyboardState keyboard;
            desktop.update({ }, &keyboard, { units::Seconds { 0 }, nullptr });
        }

        Button& button(std::string_view path) const
        {
            return *core::as_pointer(designer->content().find_as<Button>(path));
        }

        void click(std::string_view path)
        {
            button(path).click();
            tick();
        }

        /// Gives the box asking for a name `name`.
        void name(std::u16string name)
        {
            auto& box = *core::as_pointer(desktop.root().find_as<EditBox>("peep_name/content/name"));
            box.text = std::move(name);
            click_in("peep_name/content/ok");
        }

        void click_in(std::string_view path)
        {
            core::as_pointer(desktop.root().find_as<Button>(path))->click();
            tick();
            tick();
        }

        void yes()
        {
            auto& question = *core::as_pointer(desktop.root().find_as<QuestionBox>("peep_question"));
            question.buttons().front()->click();
            tick();
            tick();
        }
    };
} // namespace

TEST_CASE("a new group and its members are named as asked; the first member leads")
{
    Fixture f;
    f.click("groups/new_group");
    f.name(u"The Smiths");
    REQUIRE(f.designer->groups().size() == 1);
    CHECK(f.designer->groups()[0].file.name == "The Smiths");
    f.click("groups/add_member");
    f.name(u"Ada");
    f.click("groups/add_member");
    f.name(u"Ben");
    const person::GuestGroupFile& g = f.designer->groups()[0].file;
    REQUIRE(g.members.size() == 2);
    CHECK(g.members[1].name == "Ben");
    CHECK(g.leader == 0);
    CHECK(g.members[1].parts[0].symbol == "XX01_HEAD");
    // Ben, picked as the newest, can be made leader; then he cannot again.
    CHECK(f.button("groups/make_leader").enabled);
    f.click("groups/make_leader");
    CHECK(f.designer->groups()[0].file.leader == 1);
    CHECK_FALSE(f.button("groups/make_leader").enabled);
}

TEST_CASE("saving and deleting a group wait for a yes")
{
    Fixture f;
    f.click("groups/new_group");
    f.name(u"Pals");
    f.click("groups/add_member");
    f.name(u"Cy");
    f.click("groups/save_group");
    CHECK_FALSE(f.designer->take_save());
    f.yes();
    CHECK(f.designer->take_save() == 0);
    f.designer->saved(0, "Pals.txt");
    f.click("groups/delete_group");
    f.yes();
    const auto gone = f.designer->take_delete();
    REQUIRE(gone);
    CHECK(gone->file_name == "Pals.txt");
    CHECK(f.designer->groups().empty());
}

TEST_CASE("a group from the game's folder cannot be deleted")
{
    Fixture f;
    f.designer->set_groups({ DesignerGroup { .file = { .name = "Shipped", .members = { person::GroupMember { .name = "Ed" } } }, .file_name = "Shipped.txt", .game_file = true } }, { });
    f.tick();
    CHECK_FALSE(f.button("groups/delete_group").enabled);
    CHECK(f.button("groups/save_group").enabled);
}

TEST_CASE("the member page edits the picked member and comes back")
{
    Fixture f;
    f.click("groups/new_group");
    f.name(u"Solo");
    f.click("groups/add_member");
    f.name(u"Di");
    f.click("groups/edit_member");
    REQUIRE(f.designer->edited_member());
    CHECK(f.button("member/type0").on);
    f.click("member/type5");
    CHECK(f.designer->groups()[0].file.members[0].type == "Adult");
    CHECK(f.designer->groups()[0].file.members[0].sex == "Female");
    CHECK(f.button("member/type5").on);
    CHECK_FALSE(f.button("member/type0").on);
    f.click("member/back");
    CHECK_FALSE(f.designer->edited_member());
}
