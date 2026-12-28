// SPDX-License-Identifier: GPL-3.0-or-later
//
// The rides menu's enclosures button opens the round enclosure panel in the bottom-left corner, as the game does:
// tabs for fences, animal houses, viewing galleries (greyed, not built yet) and animal toys. The fences page holds
// the fences weakest first and the delete tool last, and opens with the first fence out; the switch before the tabs
// shows the tiles animals walk on. An animal house picked on its page is placed with no panel of its own, turned by
// the panel's turn button. The arrow on the band puts the strip away and the close button the panel and its tool.
//
//   ./nob script scripts/tests/enclosure_panel.ts -- --no-intro --no-audio --seed 1

export {};

await park.open("Campaigns/Base/Wild/ScrubGardens.dat");
await until(() => ui.find("tools/Land/Land") !== undefined, 600, "the tool row");
await click_tool("Rides");
await until(() => ui.find("tools/Rides/Obj_Enclosures") !== undefined, 120, "the rides menu");
await ui.click("tools/Rides/Obj_Enclosures");
await until(() => (ui.children("enclosure_panel/body") ?? []).length > 0, 120, "the enclosure panel");
expect(ui.find("build_list") === undefined, "no item list opened");

// 1. The tabs round the ring, the galleries' greyed.
for (const tab of [
    "EnclosureMaster_FenceIcon",
    "EnclosureMaster_ShelterIcon",
    "EnclosureMaster_GalleryIcon",
    "AnimalItems_General_Icon",
])
    expect(ui.find(`enclosure_panel/${tab}`) !== undefined, `the ${tab} tab`);
expect(ui.find("enclosure_panel/EnclosureMaster_FenceIcon")?.on === true, "the fences page open");
expect(ui.find("enclosure_panel/EnclosureMaster_GalleryIcon")?.disabled === true, "the galleries' tab greyed");
expect(ui.find("enclosure_panel/walking_tiles") !== undefined, "the walking tiles' switch on the fences page");
expect(ui.find("enclosure_panel/turn") === undefined, "no turn button on the fences page");

// 2. The fences, weakest first, the delete tool last; the first is out.
const fences = ui.children("enclosure_panel/body")!;
log("fences", fences.join(", "));
expect(fences.length === 4, `three fences and the delete tool, not ${fences}`);
expect(fences[fences.length - 1] === "GUI2_DeleteSelection", `the delete tool last, not ${fences}`);
expect(
    (ui.find(`enclosure_panel/body/${fences[0]}`)?.tooltip ?? "").includes(" : "),
    "a fence's help gives its name and price",
);
await screenshot("enclosure_panel_fences");

// A drag over clear land fences it with the first fence.
const { width, height } = map.size();
const paths = map.paths();
const clear = (c: number, r: number) => {
    for (let row = r - 1; row <= r + 3; ++row)
        for (let col = c - 1; col <= c + 3; ++col) {
            const tile = map.tile(col, row);
            if (!tile?.owned || tile.enclosure >= 0 || paths.some((p) => p.col === col && p.row === row)) return false;
        }
    return true;
};
let site: { col: number; row: number } | undefined;
for (let r = 1; r < height - 4 && !site; r += 2)
    for (let c = 1; c < width - 4 && !site; c += 2) if (clear(c, r)) site = { col: c, row: r };
const c0 = must(site, "room for an enclosure").col;
const r0 = site!.row;
camera.look({ col: c0 + 1.5, row: r0 + 1.5 }, { col: c0 + 1.5, row: r0 + 12, up: 18 });
await frames(10);
pointer.move(...on_view(c0, r0));
await frames(2);
pointer.press();
await frames(2);
pointer.move(...on_view(c0 + 2, r0 + 2));
await frames(3);
expect(build.enclosing() !== undefined, "the fence tool out from the panel");
pointer.release();
await frames(5);
expect(map.tile(c0 + 1, r0 + 1)!.enclosure >= 0, "the drag fenced the tiles");

// 3. The walking tiles' switch is the view menu's.
await ui.click("enclosure_panel/walking_tiles");
await frames(2);
expect(ui.find("enclosure_panel/walking_tiles")?.on === true, "the walking tiles shown");
await ui.click("enclosure_panel/walking_tiles");
await frames(2);

// 4. Houses: placed with the panel's turn button, no placing panel of their own.
await ui.click("enclosure_panel/EnclosureMaster_ShelterIcon");
await frames(2);
const houses = ui.children("enclosure_panel/body")!;
log("houses", houses.join(", "));
expect(houses.length >= 6, `the animal houses, not ${houses}`);
expect(
    ui.find("enclosure_panel/turn") !== undefined && ui.find("enclosure_panel/walking_tiles") === undefined,
    "the turn button in the switch's place",
);
await ui.click(`enclosure_panel/body/${houses[0]}`);
pointer.move(...on_view(c0 + 1, r0 + 1));
await frames(4);
expect(build.placing()?.step === "scenery", `the house being placed, not ${JSON.stringify(build.placing())}`);
expect(ui.find("placing") === undefined, "no placing panel beside the enclosure panel");
const turns = build.placing()?.site?.turns;
await ui.click("enclosure_panel/turn");
pointer.move(...on_view(c0 + 1, r0 + 1));
await frames(3);
expect(build.placing()?.site?.turns !== turns, `the house turned, ${turns} then ${build.placing()?.site?.turns}`);
await screenshot("enclosure_panel_houses");

// 5. Toys: the house tool goes back.
await ui.click("enclosure_panel/AnimalItems_General_Icon");
await frames(2);
const toys = ui.children("enclosure_panel/body")!;
log("toys", toys.join(", "));
expect(toys.length >= 6, `the animal toys, not ${toys}`);
await ui.click(`enclosure_panel/body/${toys[0]}`);
await frames(2);
expect(build.placing() === undefined, "the house put away for the toy");
await screenshot("enclosure_panel_toys");

// 6. The fences' tab puts the fence out again; the arrow puts the strip away; close puts all away.
await ui.click("enclosure_panel/EnclosureMaster_FenceIcon");
await frames(2);
await ui.click("enclosure_panel/hide");
await frames(3);
expect(
    ui.find("enclosure_panel/hide") === undefined && (ui.children("enclosure_panel/body") ?? []).length === 0,
    "the strip put away",
);
expect(ui.find("enclosure_panel/EnclosureMaster_ShelterIcon") !== undefined, "the tabs still out");
await screenshot("enclosure_panel_tucked");
await ui.click("enclosure_panel/close");
await frames(3);
expect((ui.children("enclosure_panel") ?? []).length === 0, "the panel closed");
