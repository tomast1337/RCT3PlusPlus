// SPDX-License-Identifier: GPL-3.0-or-later
//
// Billboards, in Vanilla Hills: one put up beside the road in from the entrance. Its window names the advert it
// shows (a new one shows its own picture), and every billboard earns the park a little money now and then, on the
// finances' billboards line. A picture of the window.
//
//   ./nob script scripts/tests/billboards.ts -- --no-audio

export {};

await park.open("Campaigns/Base/VanillaHills.dat");
await until(() => build.stalls() !== undefined, 1200, "the build lists");
const gate = map.paths().reduce((a, b) => (b.row > a.row ? b : a));
const spot = { col: gate.col + 3, row: gate.row - 4 };
expect(
    build.pick("Style/Vanilla/Style", "Sign_2x2") ||
        build.pick("Style/Vanilla/AdvertBoards/ExampleAd/Sign_2x2", "Sign_2x2"),
    "the billboard in the scenery lists",
);
camera.look({ col: spot.col + 0.5, row: spot.row + 0.5 }, { col: spot.col + 0.5, row: spot.row + 10.5, up: 25 });
await frames(3);
const at = must(map.screen(spot.col, spot.row), "the billboard's tile in sight");
pointer.move(at.x, at.y);
await frames(3);
expect(build.placing()?.problem === "none", `the billboard placeable, not ${JSON.stringify(build.placing())}`);
await pointer.click(at.x, at.y);
await frames(3);
build.stop();
if (ui.find("info") !== undefined) await ui.click("info/close");
await frames(1);
const boards = map.objects().filter((o) => o.symbol === "Sign_2x2");
expect(boards.length === 1, `one billboard placed, not ${boards.length}`);

const board = boards[0];
camera.look(
    { col: board.col + 0.5, row: board.row + 0.5, up: 1 },
    { col: board.col + 3.5, row: board.row + 6.5, up: 5 },
);
park.showObject(board.object);
await frames(3);
await ui.click("info/Obj_Scenery_Adverts");
await frames(5);
const shown = ui.find("info/body/Rct3pp_AdvertShown_value")?.text;
log("advert shown", shown);
expect(shown === ui.text("Rct3pp_AdvertNone"), `a new billboard shows its own picture, not ${shown}`);
await screenshot("billboard_advert");
await ui.click("info/close");

// Each board pays every 60 calendar units, 100 park seconds: within 120 every board has paid once. In a new month the
// line starts again from nought.
const earned = () => park.history().billboards[0] ?? 0;
const month = park.history().ledgerMonth;
const before = earned();
await park.advance(120);
log("billboards line", before, "to", earned(), "cash", park.cash());
const from = park.history().ledgerMonth === month ? before : 0;
expect(earned() < from, "the billboards earned money");
