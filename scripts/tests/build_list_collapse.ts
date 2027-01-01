// SPDX-License-Identifier: GPL-3.0-or-later
//
// The lists of things to build collapse and expand as the game's do: the magnifier left of the close button turns
// the items into a line each, their picture small beside their name, and back into tiles. The next list opened
// keeps the choice.
//
//   ./nob script scripts/tests/build_list_collapse.ts -- --no-intro --no-audio --seed 1

export {};

await park.open("Campaigns/Base/BlankLandscape.dat");
await until(() => ui.find("tools/Paths/Obj_Paths") !== undefined, 1200, "the tool row");
await click_tool("Rides");
await until(() => ui.find("tools/Rides/Obj_Rides_RollerCoasters") !== undefined, 60, "the rides menu");
await ui.click("tools/Rides/Obj_Rides_RollerCoasters");
await until(() => (ui.children("build_list/content/list/view/content") ?? []).length > 2, 600, "the coasters");
await frames(3);

const rows = () => ui.children("build_list/content/list/view/content") ?? [];
const at = (i: number) => must(ui.find(`build_list/content/list/view/content/${rows()[i]}`), `row ${i}`);
const button = must(ui.find("build_list/collapse"), "the collapse button");
const close = must(ui.find("build_list/close"), "the close button");
expect(button.right <= close.left && button.top < close.bottom, "the collapse button left of the close button");
expect(at(1).top === at(0).top && at(1).left > at(0).left, "tiles side by side at first");
await screenshot("expanded");

await ui.click("build_list/collapse");
await frames(3);
expect(at(1).left === at(0).left && at(1).top > at(0).top, "a line each once collapsed");
expect(at(1).top - at(0).top < 20, `lines close together, ${at(1).top - at(0).top} apart`);
await screenshot("collapsed");

await ui.click("build_list/close");
await frames(3);
await ui.click("tools/Rides/Obj_Rides_ThrillRides");
await until(() => rows().length > 2, 600, "the thrill rides");
await frames(3);
expect(at(1).left === at(0).left, "the next list opens collapsed too");
await ui.click("build_list/collapse");
await frames(3);
expect(at(1).top === at(0).top, "and expands again");
