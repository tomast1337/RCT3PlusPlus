// SPDX-License-Identifier: GPL-3.0-or-later
//
// The layout files read again while a park is open: a file written to the user's layout folder builds the
// parts it changes again, one with a mistake leaves the interface as it is, and taking the files away brings
// the built-in arrangement back.
//
//   ./nob script scripts/tests/layout_reload.ts -- --no-intro --no-audio --seed 1

export {};

await park.open("Campaigns/Base/BlankLandscape.dat");
await until(() => ui.find("tools/Paths/Obj_Paths") !== undefined, 1200, "the tool row");
await frames(3);
const width = () => {
    const button = must(ui.find("tools/Delete/Obj_Delete"), "the delete button");
    return button.right - button.left;
};
const built_in = width();
await screenshot("built_in");

// The tree as built: the row's slots by name, each holding its button.
const tree = must(ui.tree("tools"), "the tool row's tree");
const slot = must(
    tree.children?.find((child) => child.name === "Delete"),
    "the delete tool's slot",
);
expect(slot.path === "tools/Delete" && slot.children?.[0]?.kind === "button", "a slot holds its button");
expect(Math.abs(slot.rect[2] - slot.rect[0] - 40) < 1e-3, "a slot is 40 units wide as built in");

const larger = await ui.reloadLayout({
    "mine.json": JSON.stringify({ templates: { tool_button: { kind: "image_button", size: [56, 56] } } }),
});
expect(larger.problem === undefined, `the file was taken: ${larger.problem}`);
expect(larger.parts.includes("park.tool_row"), "a template read again builds the tool row again");
await frames(3);
expect(width() > built_in * 1.3, "the tool buttons are larger");
await screenshot("larger_buttons");

const wrong = await ui.reloadLayout({ "wrong.json": JSON.stringify({ "park.nothing": {} }) });
expect(
    wrong.problem !== undefined && wrong.problem.includes("no part named park.nothing"),
    `the mistake is told: ${wrong.problem}`,
);
expect(wrong.parts.length === 0, "nothing is built again");
await frames(3);
expect(width() > built_in * 1.3, "the interface stays as it was");

const back = await ui.reloadLayout({ "mine.json": "", "wrong.json": "" });
expect(back.problem === undefined && back.parts.includes("park.tool_row"), "the built-in arrangement is read again");
await frames(3);
expect(Math.abs(width() - built_in) < 1e-6, "the tool buttons are as built in");
await screenshot("built_in_again");

// The message drawer takes its arrows from the file read again, and stays the same drawer.
const older = () => must(ui.find("messages/older"), "the drawer's older button");
const older_left = older().left;
const drawer_left = must(ui.find("messages"), "the message drawer").left;
const arrows = await ui.reloadLayout({
    "arrows.json": JSON.stringify({
        "park.messages": {
            kind: "group",
            children: [
                {
                    kind: "button",
                    name: "newer",
                    skin: "SquareArrowDown",
                    place: { anchor: "bottom_left", offset: [330, 5], size: 17 },
                },
                {
                    kind: "button",
                    name: "older",
                    skin: "SquareArrowUp",
                    place: { anchor: "bottom_left", offset: [300, 5], size: 17 },
                },
            ],
        },
    }),
});
expect(
    arrows.problem === undefined && arrows.parts.includes("park.messages"),
    `the drawer's part was read again: ${arrows.problem}`,
);
await frames(3);
expect(
    older().left < older_left - 1e-3,
    `the older arrow moved left, where the file puts it: ${older().left} from ${older_left}`,
);
expect(
    Math.abs(must(ui.find("messages"), "the message drawer").left - drawer_left) < 1e-6,
    "the drawer stays where it was",
);
await ui.reloadLayout({ "arrows.json": "" });
await frames(3);
expect(Math.abs(older().left - older_left) < 1e-3, "the older arrow is back");
