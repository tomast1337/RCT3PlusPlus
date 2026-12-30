// SPDX-License-Identifier: GPL-3.0-or-later
//
// The park view's tool row as the layout file arranges it: a row along the bottom edge with menus opening in
// rows above and the corner panels standing over it, as built in, or, with a file in the layout folder of the data folder's
// config/ that sets tool_row.edge to "left", a column down the left edge with menus opening in columns to the
// right, the lists of things to build opening beside them, and the corner panels down on the bottom edge.
//
//   ./nob script scripts/tests/tool_row_layout.ts -- --no-intro --no-audio --seed 1
//   RCT3PP_DATA=<a folder holding config/layout/NAME.json> ./nob script scripts/tests/tool_row_layout.ts -- ...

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
const other = must(ui.find("tools/Rides/Obj_Rides_OtherRides"), "the other rides item");
if (column)
    expect(coasters.left >= rides.right && other.left === coasters.left, "the menu a column right of its button");
else expect(coasters.bottom <= rides.top && other.top === coasters.top, "the menu a row above its button");
await screenshot("rides_menu");

await ui.click("tools/Rides/Obj_Rides_RollerCoasters");
await until(() => ui.find("build_list") !== undefined, 600, "the list of coasters");
await frames(3);
const list = must(ui.find("build_list"), "the list of coasters");
if (column)
    expect(list.left >= coasters.right && list.top <= coasters.top, "the list right of the menu, by the column's top");
else expect(list.bottom <= coasters.top, "the list above the menu");
await screenshot("coaster_list");

await click_tool("Scenery");
await until(() => ui.find("tools/Scenery/SavedSelection_SubMenu") !== undefined, 60, "the scenery menu");
await ui.click("tools/Scenery/SavedSelection_SubMenu");
await until(() => ui.find("tools/Scenery/SavedSelection_Grab") !== undefined, 60, "the smaller menu");
const saved = must(ui.find("tools/Scenery/SavedSelection_SubMenu"), "the saved structures item");
const grab = must(ui.find("tools/Scenery/SavedSelection_Grab"), "the grab item");
if (column) expect(grab.left >= saved.right, "the smaller menu right of its item");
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
const close = must(ui.find("footpaths/close"), "the path panel's close button");
const down = must(ui.find("tools"), "the tool row's frame").bottom - close.bottom;
if (column) expect(down < 20, `the path panel down on the bottom edge, not ${down} above it`);
else expect(down > rides.bottom - rides.top, `the path panel over the tool row, not ${down} above the edge`);
await screenshot("paths_panel");
