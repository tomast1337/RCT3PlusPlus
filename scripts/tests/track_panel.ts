// SPDX-License-Identifier: GPL-3.0-or-later
//
// The construction panel of a corkscrew coaster on the game's blank landscape, in the states the player meets: the
// first piece in hand, a station laid with its open end flat, then a climb begun. Picture pieces (station, photo
// section, brakes) show only while they fit the open end, and auto-complete only while there is an open end to
// finish from; the price shows on the disc, the piece's name in the strip.
//
//   ./nob script scripts/tests/track_panel.ts -- --no-audio

export {};

await park.open("Campaigns/Base/BlankLandscape.dat");
await until(() => ui.find("tools/Paths/Obj_Paths") !== undefined && build.flatRides() !== undefined, 1200, "tools");
expect(build.pick("tracks/coasters/Corkscrew/Corkscrew", "Corkscrew", "designs"), "a corkscrew coaster to build");
await until(() => ui.find("design_browser") !== undefined, 600, "the designs window");
await frames(3);
await ui.click("design_browser/content/build");
await frames(10);
const ride = build.construction()!.ride;
const { width, height } = map.size();
const at = { col: Math.floor(width / 2) - 10, row: Math.floor(height / 2) };
camera.look({ col: at.col + 6, row: at.row + 0.5 }, { col: at.col + 6, row: at.row + 24, up: 22 });
await frames(5);
const p = must(map.screen(at.col, at.row), "the first tile in sight");
pointer.move(p.x, p.y);
await frames(10);

const panel = "placing/body/construction";
const shown = (name: string) => ui.find(`${panel}/${name}`) !== undefined;
expect(!shown("complete"), "no auto-complete with no track to finish");
await screenshot("first_piece");

await pointer.click(p.x, p.y);
await frames(30);
const laid = () => tracked(rides.list()[ride], "the coaster").track;
expect(laid().length > 0, "the station laid");
pointer.move(0.5, 0.2);
await frames(5);
expect(shown("complete"), "auto-complete with an open end");
expect(shown("special0"), "picture pieces that fit a flat end");
await screenshot("open_end");

// A gentle climb laid: no station, photo section or brakes fit a sloped end.
await ui.click(`${panel}/AttractionEditor_IconSlopeU1`);
await frames(5);
const before = laid().length;
for (let tries = 0; tries < 3 && laid().length === before; ++tries) {
    await ui.click(`${panel}/AttractionEditor_IconSlopeU1`);
    await frames(10);
}
expect(laid().length > before, "the climb laid");
expect(!shown("special0"), "no picture piece fits a sloped end");
await screenshot("on_slope");
