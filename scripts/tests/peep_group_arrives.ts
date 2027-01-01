// SPDX-License-Identifier: GPL-3.0-or-later
//
// A group made in the peep designer comes to a park: a group of two is made and saved on the front screen, a park
// is opened, and the next party to come in is that group, the two walking together under their own names.
//
//   ./nob script scripts/tests/peep_group_arrives.ts -- --no-intro --no-audio --seed 1

export {};

const kWindow = "peep_designer/content";
const kGroups = `${kWindow}/groups`;
const kMember = `${kWindow}/member`;

/** Clicks a front screen button once it has flown in and stopped. */
async function click_front(path: string): Promise<void> {
    let last = -1;
    await until(
        () => {
            const at = ui.find(path);
            const settled = at !== undefined && at.top >= 0 && Math.abs(at.top - last) < 1e-4;
            last = at?.top ?? -1;
            return settled;
        },
        3000,
        path,
    );
    await ui.click(path);
}

/** Types `name` over the name the box asking for one offers, and confirms it. */
async function answer_name(name: string): Promise<void> {
    await until(() => ui.find("peep_name/content/name") !== undefined, 120, "the box asking for a name");
    await ui.click("peep_name/content/name");
    keys.press("Ctrl+A");
    keys.type(name);
    await frames(2);
    await ui.click("peep_name/content/ok");
    await until(() => ui.find("peep_name") === undefined, 120, "the name box to close");
    await frames(2);
}

// 1. The group: Ada, a girl, and Bea, a woman dressed at random, who leads; saved.
await until(() => ui.find("front") !== undefined, 1200, "the front screen");
await click_front("front/FrontScreen_MainMenu/FrontScreen_Icon_Designers");
await click_front("front/FrontScreen_ToolMenu/FrontScreen_Icon_PersonDesigner");
await until(() => ui.find(kGroups) !== undefined, 120, "the peep designer");
await ui.click(`${kGroups}/new_group`);
await answer_name("Arrivals");
await ui.click(`${kGroups}/add_member`);
await answer_name("Ada");
await ui.click(`${kGroups}/edit_member`);
await until(() => ui.find(`${kMember}/type1`) !== undefined, 120, "Ada's page");
await ui.click(`${kMember}/type1`);
await ui.click(`${kMember}/back`);
await until(() => ui.find(`${kGroups}/members`) !== undefined, 120, "the group's page");
await ui.click(`${kGroups}/add_member`);
await answer_name("Bea");
await ui.click(`${kGroups}/edit_member`);
await until(() => ui.find(`${kMember}/type5`) !== undefined, 120, "Bea's page");
await ui.click(`${kMember}/type5`);
await ui.click(`${kMember}/random`);
await ui.click(`${kMember}/back`);
await until(() => ui.find(`${kGroups}/members`) !== undefined, 120, "the group's page");
await ui.click(`${kGroups}/make_leader`);
await ui.click(`${kGroups}/save_group`);
await until(() => ui.find("peep_question") !== undefined, 120, "the question before saving");
await ui.click("peep_question/content/GUI2MiniDialog_Confirm");
await until(() => ui.find("peep_question") === undefined, 120, "the question to close");

// 2. A park, and parties coming in: the first is the group.
await park.open("Campaigns/Base/VanillaHills.dat", { sandbox: false });
await until(() => park.loaded(), 1200, "the park");
await park.ready();
expect(debug.use("add_guests", 30) > 0, "guests added");
const named = (name: string) => people.list().find((p) => p.name === name) as WalkedPerson | undefined;
await park.advanceUntil(() => named("Ada") !== undefined && named("Bea") !== undefined, 120, "Ada and Bea in the park");
const ada = must(named("Ada"), "Ada");
const bea = must(named("Bea"), "Bea");
log("Ada at", ada.col, ada.row, "party", ada.party, "; Bea at", bea.col, bea.row, "party", bea.party);
expect(ada.party !== undefined && ada.party === bea.party, "Ada and Bea one party");
expect(ada.child === true && bea.child === undefined, "Ada a child, Bea not");
expect(people.list().filter((p) => p.name === "Ada").length === 1, "the group came once");

// 3. The two walking together, seen close.
await park.advance(10);
const a = must(named("Ada"), "Ada");
camera.look({ col: a.col, row: a.row, up: a.up + 1 }, { col: a.col + 3, row: a.row + 4, up: a.up + 5 });
await frames(10);
await screenshot("peep_group_arrives");
