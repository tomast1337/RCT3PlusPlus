// SPDX-License-Identifier: GPL-3.0-or-later
//
// The path and land panels in the bottom-left corner, laid out as the game's: the shaping panel has its five
// tabs (editing mode, tiles, smoothing, raising and lowering), the raise tab holding four brushes and the lower
// tab three; and an arrow at the right end of each panel's band puts its strip away, leaving the disc and tabs.
//
//   ./nob script scripts/tests/build_panels.ts -- --no-intro --no-audio --seed 1

export {};

await park.open("Campaigns/Base/BlankLandscape.dat");
await until(() => ui.find("tools/Paths/Obj_Paths") !== undefined, 1200, "the tool row");

await ui.click("tools/Paths/Obj_Paths");
await until(() => ui.find("footpaths/hide") !== undefined, 60, "the path panel with its strip");
await screenshot("paths");
await ui.click("footpaths/hide");
await frames(3);
expect(ui.find("footpaths/hide") === undefined, "the arrow gone with the strip");
expect(ui.find("footpaths/body/Path_Straight") === undefined, "the controls put away");
expect(ui.find("footpaths/controls") !== undefined, "the tabs still out");
await screenshot("paths_tucked");
await ui.click("footpaths/controls");
await until(() => ui.find("footpaths/body/Path_Straight") !== undefined, 60, "the controls back");
await ui.click("footpaths/close");
await frames(3);

await click_tool("Land");
await until(() => ui.find("tools/Land/Land_Brush_Height") !== undefined, 60, "the land menu");
await ui.click("tools/Land/Land_Brush_Height");
await until(() => ui.find("land_panel/Land_Brush_Height_Lower") !== undefined, 60, "the shaping panel");
const tabs = (ui.children("land_panel") ?? []).filter((c) => c.startsWith("Land_") && c !== "Land_Brush_Radius");
log("tabs", tabs.join(", "));
for (const tab of [
    "Land_Brush_Height_Mode",
    "Land_Vertex",
    "Land_Brush_Height_Smooth",
    "Land_Brush_Height_Raise",
    "Land_Brush_Height_Lower",
])
    expect(tabs.includes(tab), `the ${tab} tab`);
expect(tabs.length === 5, `five tabs, not ${tabs.length}`);

/** The tools of `tab` once it is open. */
async function tools(tab: string): Promise<string[]> {
    if (!ui.find(`land_panel/${tab}`)?.on) await ui.click(`land_panel/${tab}`);
    await frames(3);
    return ui.children("land_panel/body") ?? [];
}
const raise = await tools("Land_Brush_Height_Raise");
await screenshot("raise");
expect(
    raise.length === 4 && raise.every((t) => t.startsWith("Land_Brush_Height_Raise_")),
    `four raise brushes, not ${raise}`,
);
const lower = await tools("Land_Brush_Height_Lower");
await screenshot("lower");
expect(
    lower.length === 3 && lower.every((t) => t.startsWith("Land_Brush_Height_Lower_")),
    `three lower brushes, not ${lower}`,
);
await ui.click("land_panel/body/Land_Brush_Height_Lower_Crater");
await frames(2);
// The mode tab sits first round the ring, up and left of the disc, as in the game.
const mode = ui.find("land_panel/Land_Brush_Height_Mode")!;
const vertex = ui.find("land_panel/Land_Vertex")!;
expect(mode.x < vertex.x && mode.y < vertex.y + 0.05, "the mode tab before the tile tab round the ring");

await ui.click("land_panel/hide");
await frames(3);
expect(
    ui.find("land_panel/hide") === undefined && (ui.children("land_panel/body") ?? []).length === 0,
    "the strip put away",
);
await screenshot("land_tucked");
// Opened again, the crater is still the brush chosen.
await ui.click("land_panel/Land_Brush_Height_Lower");
await frames(3);
expect(ui.find("land_panel/body/Land_Brush_Height_Lower_Crater") !== undefined, "the lower tab open again");
