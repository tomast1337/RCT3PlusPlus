// SPDX-License-Identifier: GPL-3.0-or-later
//
// Opens the peep designer on the front screen's disc from Tools, makes a group of two, dresses the second, saves the
// group and opens the designer again to find it listed from its file.
//
//   ./nob script scripts/tests/peep_designer.ts -- --no-intro --no-audio --seed 1

export {};

const kWindow = "peep_designer/content";
const kGroups = `${kWindow}/groups`;
const kMember = `${kWindow}/member`;
const kGroupName = "Script Family";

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

async function open_designer(): Promise<void> {
    await click_front("front/FrontScreen_MainMenu/FrontScreen_Icon_Designers");
    await click_front("front/FrontScreen_ToolMenu/FrontScreen_Icon_PersonDesigner");
    await until(() => ui.find(kGroups) !== undefined, 120, "the peep designer");
}

await until(() => ui.find("front") !== undefined, 1200, "the front screen");
await open_designer();

// 1. A new group, asked its name, with two members; the first leads.
await ui.click(`${kGroups}/new_group`);
await until(() => ui.find("peep_name") !== undefined, 120, "the box asking the group's name");
await screenshot("new_group_name");
await answer_name(kGroupName);
expect(ui.find(`${kGroups}/group`)?.text === kGroupName, "the new group picked");
await ui.click(`${kGroups}/add_member`);
await answer_name("Ada");
await ui.click(`${kGroups}/add_member`);
await answer_name("Ben");
expect(ui.find(`${kGroups}/make_leader`)?.disabled !== true, "Ben, not the leader, can be made leader");
await frames(3);
await screenshot("group_of_two");

// 2. Ben dressed: an adult, his head stepped on, his colours picked at random, a wild rider.
await ui.click(`${kGroups}/edit_member`);
await until(() => ui.find(`${kMember}/name`) !== undefined, 120, "the member's page");
expect(ui.find(`${kMember}/name`)?.text === "Ben", "the member's page shows Ben");
expect(ui.find(`${kMember}/type0`)?.on === true, "a new member is a boy");
await ui.click(`${kMember}/type4`);
expect(ui.find(`${kMember}/type4`)?.on === true && ui.find(`${kMember}/type0`)?.on === false, "Ben a man");
await ui.click(`${kMember}/head_next`);
await ui.click(`${kMember}/random`);
await frames(30);
await screenshot("member");
await ui.toggle(`${kMember}/swimsuit`, true);
await frames(30);
await screenshot("member_swimsuit");
await ui.click(`${kMember}/back`);
await until(() => ui.find(`${kGroups}/members`) !== undefined, 120, "the group's page again");

// 3. Saved, after asking; listed again from its file when the designer opens next.
await ui.click(`${kGroups}/save_group`);
await until(() => ui.find("peep_question") !== undefined, 120, "the question before saving");
await screenshot("save_question");
await ui.click("peep_question/content/GUI2MiniDialog_Confirm");
await until(() => ui.find("peep_question") === undefined, 120, "the question to close");
await ui.click("front/back");
await until(() => ui.find("peep_designer") === undefined, 120, "the designer to go with the Tools menu");
await open_designer();
expect(
    ui.find(`${kGroups}/group`)?.text === kGroupName,
    `the saved group listed first, not ${ui.find(`${kGroups}/group`)?.text}`,
);
await screenshot("saved_group");
