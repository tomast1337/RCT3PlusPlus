// SPDX-License-Identifier: GPL-3.0-or-later
//
// The park view's tool row as the layout file arranges it: a row along the bottom edge with menus opening
// above, as built in, or, with a layout.json in the data folder's config/ that sets tool_row.edge to "left",
// a column down the left edge with menus opening to the right. Either way a menu's items stay clear of the
// buttons, and the path panel in the bottom-left corner opens clear of the last button.
//
//   ./nob script scripts/tests/tool_row_layout.ts -- --no-intro --no-audio --seed 1
//   RCT3PP_DATA=<a folder holding config/layout.json> ./nob script scripts/tests/tool_row_layout.ts -- ...

export {};

await park.open("Campaigns/Base/BlankLandscape.dat");
await until(() => ui.find("tools/Paths/Obj_Paths") !== undefined, 1200, "the tool row");
await frames(3);

const first = must(ui.find("tools/Delete/Obj_Delete"), "the delete button");
const last = must(ui.find("tools/Map/Map"), "the map button");
const column = first.left === last.left;
expect(column || first.top === last.top, "the buttons in one row or one column");
log(`tool row: ${column ? "a column on the left edge" : "a row along the bottom"}`);

await click_tool("Rides");
await until(() => ui.find("tools/Rides/Obj_Rides_RollerCoasters") !== undefined, 60, "the rides menu");
const rides = must(ui.find("tools/Rides/Obj_Rides"), "the rides button");
const coasters = must(ui.find("tools/Rides/Obj_Rides_RollerCoasters"), "the coasters item");
if (column) expect(coasters.left >= rides.right, "the menu to the right of its button");
else expect(coasters.bottom <= rides.top, "the menu above its button");
await screenshot("rides_menu");

await click_tool("Scenery");
await until(() => ui.find("tools/Scenery/SavedSelection_SubMenu") !== undefined, 60, "the scenery menu");
await ui.click("tools/Scenery/SavedSelection_SubMenu");
await until(() => ui.find("tools/Scenery/SavedSelection_Grab") !== undefined, 60, "the smaller menu");
const saved = must(ui.find("tools/Scenery/SavedSelection_SubMenu"), "the saved structures item");
const grab = must(ui.find("tools/Scenery/SavedSelection_Grab"), "the grab item");
if (column) expect(grab.top >= saved.bottom, "the smaller menu below its item");
else expect(grab.bottom <= saved.top, "the smaller menu above its item");
await screenshot("scenery_submenu");
await click_tool("Scenery");

await ui.click("tools/Paths/Obj_Paths");
await until(() => ui.find("footpaths/hide") !== undefined, 60, "the path panel");
// The tab nearest the column, at the top of the panel's ring.
const tab = must(ui.find("footpaths/controls"), "the path panel's first tab");
expect(
    tab.top >= last.bottom || tab.bottom <= last.top || tab.left >= last.right,
    "the path panel clear of the tool row",
);
await screenshot("paths_panel");
