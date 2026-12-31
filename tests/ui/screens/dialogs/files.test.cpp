// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/dialogs/files.hpp"

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "ui/desktop.hpp"
#include "ui/game_style.hpp"

#include <array>
#include <doctest/doctest.h>
#include <format>
#include <span>

using namespace rct3;
using namespace rct3::ui;
using namespace rct3::ui::widgets;
using namespace rct3::ui::screens;
using namespace rct3::ui::screens::dialogs;
using namespace rct3::ui::screens::management;
namespace units = rct3::units;

namespace
{
    struct Fixture
    {
        StringTable strings;
        Desktop desktop;
        FileDialog* dialog = nullptr;

        explicit Fixture(FileDialogMode mode = FileDialogMode::Load)
        {
            strings.add("LGD_Title", u"Open a park");
            strings.add("SGD_Title", u"Keep a park");
            strings.add("FD_Scanning", u"Reading %d / %d");
            strings.add("FD_ScanComplete", u"All read");
            strings.add("FD_NoFiles", u"Empty");
            strings.add("FD_DeleteFile", u"Remove %FILENAME%?");
            strings.add("FD_RenameFile", u"%OLDNAME% becomes %NEWNAME%?");
            strings.add("FD_RenameFailed", u"Could not rename");
            strings.add("SGD_Save", u"Replace %FILENAME%?");
            strings.add("SGD_NeedAName", u"Name it");
            strings.add("ShortMonth1", u"Sec");
            strings.add("Year", u"Season");
            strings.add("ManyGuests", u"# visitors");
            strings.add("FD_TT_FileName", u"Rename");
            const auto dialog_style = game_skins::file_dialog_style(&builtin_palette());
            dialog = &desktop.root().add<FileDialog>("files", &dialog_style, *build_file_dialog(&rct3::ui::builtin_layout(), mode, &strings), &strings, mode, true);
            desktop.layout({ 0, 0, 1024, 768 });
            desktop.update({ });
        }

        void tick(f32 seconds = 0)
        {
            const KeyboardState keyboard_state;
            desktop.update({ }, &keyboard_state, { units::Seconds { seconds }, nullptr });
        }

        /// Answers the question showing with its first (yes) or last (no) answer.
        void answer(bool yes)
        {
            auto q = dialog->question();
            REQUIRE(q);
            (yes ? q->buttons().front() : q->buttons().back())->click();
            tick();
            tick();
        }
    };

    save::SaveSummary park_summary()
    {
        save::SaveSummary s;
        s.park_name = "Hilltop";
        s.day = 2;
        s.month = 1;
        s.year = 3;
        s.minutes = 600;
        s.guests = 40;
        return s;
    }
} // namespace

TEST_CASE("the window is titled by what it does, and only saving has a name box")
{
    Fixture load;
    CHECK(load.dialog->title == u"Open a park");
    CHECK(!load.dialog->name_box());
    Fixture save(FileDialogMode::Save);
    CHECK(save.dialog->title == u"Keep a park");
    CHECK(save.dialog->name_box());
}

TEST_CASE("rows fill in as the files are read, the line under the list counting them")
{
    Fixture f;
    f.dialog->set_files({ u"First.dat", u"Second.DAT" });
    CHECK(f.dialog->row_name_box(0).text == u"First");
    CHECK(f.dialog->row_name_box(1).text == u"Second");
    CHECK(f.dialog->row_lines(0)[0] == u"<Scanning...>");
    CHECK(f.dialog->status().text == u"Reading 1 / 2");

    const save::SaveSummary summary = park_summary();
    f.dialog->set_summary(0, summary, 7);
    CHECK(f.dialog->row_lines(0)[0] == u"Hilltop");
    CHECK(f.dialog->row_lines(0)[1] == u"2 Sec, Season 3  10:00 am");
    CHECK(f.dialog->row_lines(0)[2] == u"40 visitors");
    CHECK(f.dialog->status().text == u"Reading 2 / 2");

    f.dialog->set_summary(1, std::nullopt, 0); // Not a save: its lines stay empty
    CHECK(f.dialog->row_lines(1)[0].empty());
    CHECK(f.dialog->status().text == u"All read");
    f.tick(2.5f);
    CHECK(f.dialog->status().text == u"All read");
    CHECK(f.dialog->status().style.colour.r > 0); // Fading out
    f.tick(1);
    CHECK(f.dialog->status().text.empty());

    f.dialog->set_files({ });
    CHECK(f.dialog->status().text == u"Empty");
}

TEST_CASE("a note stands in for saying there are no files, and stays once they are read")
{
    Fixture f;
    f.strings.add("Rct3pp_GameSavesNotFound", u"Others not found");
    f.dialog->set_note("Rct3pp_GameSavesNotFound");
    f.dialog->set_files({ });
    CHECK(f.dialog->status().text == u"Others not found");
    f.dialog->set_files({ u"First.dat" });
    f.dialog->set_summary(0, std::nullopt, 0);
    CHECK(f.dialog->status().text == u"All read");
    f.tick(4);
    CHECK(f.dialog->status().text == u"Others not found");
    f.dialog->set_note("");
    CHECK(f.dialog->status().text.empty());
}

TEST_CASE("a row clicked twice soon opens its file and closes the window")
{
    Fixture f;
    f.dialog->set_files({ u"First.dat", u"Second.dat" });
    f.dialog->click_row(1);
    f.tick();
    CHECK(f.dialog->selected() == 1);
    CHECK_FALSE(f.dialog->take_open());
    f.tick(1);
    f.dialog->click_row(1); // Too late for a double click: only picks it again
    f.tick();
    CHECK_FALSE(f.dialog->take_open());
    f.dialog->click_row(1);
    f.tick(0.1f);
    CHECK(f.dialog->take_open() == u"Second.dat");
    CHECK(f.dialog->closing());
}

TEST_CASE("the open button opens the picked file, and nothing without one")
{
    Fixture f;
    f.dialog->set_files({ u"First.dat" });
    f.dialog->open_button().click();
    f.tick();
    CHECK_FALSE(f.dialog->take_open());
    f.dialog->select(0);
    f.dialog->open_button().click();
    f.tick();
    CHECK(f.dialog->take_open() == u"First.dat");
}

TEST_CASE("deleting asks first")
{
    Fixture f;
    f.dialog->set_files({ u"First.dat", u"Second.dat" });
    f.dialog->select(1);
    f.dialog->delete_button().click();
    f.tick();
    REQUIRE(f.dialog->question());
    CHECK(f.dialog->question()->text().text == u"Remove Second?");
    f.answer(false);
    CHECK_FALSE(f.dialog->take_delete());
    f.dialog->delete_button().click();
    f.tick();
    f.answer(true);
    CHECK(f.dialog->take_delete() == u"Second.dat");
    CHECK_FALSE(f.dialog->closing());
}

TEST_CASE("renaming in a row asks first, and a failed rename puts the name back")
{
    Fixture f;
    f.dialog->set_files({ u"First.dat" });
    EditBox& box = f.dialog->row_name_box(0);
    box.text = u"Renamed";
    box.on_key({ Key::Enter });
    f.tick();
    REQUIRE(f.dialog->question());
    CHECK(f.dialog->question()->text().text == u"First becomes Renamed?");
    f.answer(false);
    CHECK(box.text == u"First");
    CHECK_FALSE(f.dialog->take_rename());

    box.text = u"Renamed";
    box.on_key({ Key::Enter });
    f.tick();
    f.answer(true);
    const auto rename = f.dialog->take_rename();
    REQUIRE(rename);
    CHECK(rename->from == u"First.dat");
    CHECK(rename->to == u"Renamed.dat");
    f.dialog->rename_failed();
    CHECK(box.text == u"First");
    REQUIRE(f.dialog->question());
    CHECK(f.dialog->question()->text().text == u"Could not rename");
}

TEST_CASE("saving checks the name, adds the extension and asks before replacing")
{
    Fixture f(FileDialogMode::Save);
    f.dialog->set_files({ u"Old.park" });
    EditBox& name = *rct3::core::as_pointer(f.dialog->name_box());

    f.dialog->open_button().click();
    f.tick();
    REQUIRE(f.dialog->question());
    CHECK(f.dialog->question()->text().text == u"Name it");
    f.answer(true);
    CHECK_FALSE(f.dialog->take_open());

    f.dialog->select(0); // Picking a row names the save after it
    CHECK(name.text == u"Old");
    name.text = u"old";
    f.dialog->open_button().click();
    f.tick();
    REQUIRE(f.dialog->question());
    CHECK(f.dialog->question()->text().text == u"Replace Old?");
    f.answer(false);
    CHECK_FALSE(f.dialog->take_open());

    name.text = u"New Park";
    f.dialog->open_button().click();
    f.tick();
    CHECK(f.dialog->take_open() == u"New Park.park");
    CHECK(f.dialog->closing());
}

TEST_CASE("file names show without their extension, and get it when saved")
{
    CHECK(shown_file_name(u"Park.DaT") == u"Park");
    CHECK(shown_file_name(u"Park.sav") == u"Park.sav");
    CHECK(shown_file_name(u"Park.park") == u"Park");
    CHECK(with_save_extension(u"Park") == u"Park.park");
    CHECK(with_save_extension(u"Park.DAT") == u"Park.park");
    CHECK(with_save_extension(u"Park.park") == u"Park.park");
    CHECK(shown_file_name(u"[Kind]Ride.trk") == u"[Kind]Ride");
    CHECK(with_save_extension(u"[Kind]Ride", u".trk") == u"[Kind]Ride.trk");
}

TEST_CASE("kept files open but are not deleted, renamed or saved over")
{
    Fixture f(FileDialogMode::Save);
    f.dialog->set_files({ u"Mine.dat", u"Theirs.dat" }, { false, true });
    CHECK_FALSE(f.dialog->kept(0));
    CHECK(f.dialog->kept(1));
    CHECK(f.dialog->row_name_box(0).enabled);
    CHECK_FALSE(f.dialog->row_name_box(1).enabled);

    f.dialog->select(1);
    f.tick();
    CHECK_FALSE(f.dialog->delete_button().enabled);
    f.dialog->delete_button().click();
    f.tick();
    CHECK(!f.dialog->question());
    CHECK_FALSE(f.dialog->take_delete());

    // A save of the same name goes beside the kept file, so nothing asks to replace it.
    f.dialog->open_button().click();
    f.tick();
    CHECK(!f.dialog->question());
    CHECK(f.dialog->take_open() == u"Theirs.park");
}

TEST_CASE("with saving switched off the save button is greyed and nothing is saved")
{
    Fixture f(FileDialogMode::Save);
    f.dialog->set_files({ });
    f.dialog->set_file_name(u"Hilltop.dat");
    CHECK(f.dialog->name_box()->text == u"Hilltop");
    f.dialog->set_can_save(false);
    CHECK_FALSE(f.dialog->can_save());
    CHECK_FALSE(f.dialog->open_button().enabled);
    f.dialog->open_button().click();
    f.tick();
    CHECK(!f.dialog->question());
    CHECK_FALSE(f.dialog->take_open());

    Fixture load;
    load.dialog->set_can_save(false); // Loading is not saving
    CHECK(load.dialog->open_button().enabled);
}

TEST_CASE("the layout file's file windows put their buttons, lines, list and save box where the windows have them on a 1280 by 720 screen")
{
    struct Want
    {
        std::string_view name;
        Rect rect; ///< From the top-left corner of the window's inside
    };
    const std::array loading { Want { "open", { 300, 265, 330, 295 } }, Want { "cancel", { 334, 265, 364, 295 } }, Want { "delete", { 368, 265, 398, 295 } }, Want { "hover", { 8, 271, 300, 289 } }, Want { "status", { 8, 243, 408, 261 } }, Want { "list_border", { 6, 3, 408, 239 } }, Want { "list", { 7, 4, 407, 238 } } };
    const std::array saving { Want { "open", { 300, 265, 330, 295 } }, Want { "status", { 8, 243, 408, 261 } }, Want { "file_name", { 6, 221, 408, 239 } }, Want { "list_border", { 6, 3, 408, 217 } }, Want { "list", { 7, 4, 407, 216 } } };
    for (const FileDialogMode mode : { FileDialogMode::Load, FileDialogMode::Save })
    {
        Fixture f { mode };
        f.desktop.layout({ 0, 0, 1280, 720 });
        f.desktop.update({ });
        f.desktop.layout({ 0, 0, 1280, 720 });
        const Rect in = game_skins::file_dialog_style(&builtin_palette()).window.content_inset;
        CHECK(f.dialog->rect().width() == 410 + in.x0 + in.x1);
        CHECK(f.dialog->rect().height() == 296 + in.y0 + in.y1);
        const Rect body = f.dialog->content().rect();
        std::span<const Want> wants = loading;
        if (mode == FileDialogMode::Save)
            wants = saving;
        for (const Want& want : wants)
        {
            CAPTURE(want.name);
            const auto found = f.dialog->content().find(want.name);
            REQUIRE(found);
            CHECK(found->rect().x0 == body.x0 + want.rect.x0);
            CHECK(found->rect().y0 == body.y0 + want.rect.y0);
            CHECK(found->rect().x1 == body.x0 + want.rect.x1);
            CHECK(found->rect().y1 == body.y0 + want.rect.y1);
        }
    }
}

TEST_CASE("the layout file's rows put each file's name and lines where the window had them")
{
    Fixture f;
    f.dialog->set_files({ u"First.dat", u"Second.dat" });
    f.desktop.layout({ 0, 0, 1280, 720 });
    const Rect list = f.dialog->content().find("list/view/content")->rect();
    struct Want
    {
        std::string_view name;
        Rect rect; ///< From the top-left corner of the list
    };
    for (const Want& want : { Want { "row0", { 0, 0, 385, 78 } }, Want { "row1", { 0, 78, 385, 156 } }, Want { "row1/name", { 91, 87, 371, 101 } }, Want { "row1/line0", { 96, 101, 296, 115 } }, Want { "row1/line2", { 96, 129, 296, 143 } } })
    {
        CAPTURE(want.name);
        const auto found = f.dialog->content().find(std::format("list/view/content/{}", want.name));
        REQUIRE(found);
        CHECK(found->rect() == Rect { list.x0 + want.rect.x0, list.y0 + want.rect.y0, list.x0 + want.rect.x1, list.y0 + want.rect.y1 });
    }
    CHECK(f.dialog->content().find("list/view/content/row1/name")->tooltip == u"Rename");
}

TEST_CASE("a file window part without its list is an error")
{
    const auto without = rct3::ui::parse_layout(R"({ "dialogs.load_file": { "kind": "group", "size": [300, 200], "children": [ { "kind": "button", "name": "open" }, { "kind": "button", "name": "cancel" }, { "kind": "button", "name": "delete" }, { "kind": "label", "name": "hover" }, { "kind": "label", "name": "status" } ] } })", rct3::ui::builtin_layout());
    REQUIRE(without);
    const auto held = build_file_dialog(&*without, FileDialogMode::Load, nullptr);
    REQUIRE(!held);
    CHECK(held.error() == "dialogs.load_file needs a scroll named list, with a bar down");

    const auto nameless = rct3::ui::parse_layout(R"({ "templates": { "file_row": { "kind": "group", "size": [385, 78] } } })", rct3::ui::builtin_layout());
    REQUIRE(nameless);
    const auto built = build_file_dialog(&*nameless, FileDialogMode::Load, nullptr);
    REQUIRE(!built);
    CHECK(built.error() == "dialogs.load_file/list: each row needs a text_input named name");
}
