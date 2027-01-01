// SPDX-License-Identifier: GPL-3.0-or-later
//
// The player's own pictures on billboards, in Vanilla Hills. "Custom Image" in the billboards' list opens the custom
// image browser on the pictures folder: its folders, then its pictures, each a small copy over its name. A picture
// picked shows larger with its size and shape, and the billboards it suits; one clicked is placed showing the
// picture. The billboard's advert page opens the browser again, and a picture queued there goes on the board.
// Pictures of the window and of the board.
//
//   RCT3PP_DATA=<a folder holding pictures/ with square.png, tall2.png, wide4.png (256 by 64) and Trips/coaster.png>
//   ./nob script scripts/tests/billboard_pictures.ts -- --no-audio

export {};

await park.open("Campaigns/Base/VanillaHills.dat");
await until(() => build.stalls() !== undefined && ui.find("tools/Scenery") !== undefined, 1200, "the build lists");
const gate = map.paths().reduce((a, b) => (b.row > a.row ? b : a));
const spot = { col: gate.col + 3, row: gate.row - 4 };

// 1. The billboards' list holds "Custom Image" alone.
await ui.click(`tools/Scenery/${must(ui.children("tools/Scenery"), "tools/Scenery shown")[0]}`);
await until(() => ui.find("tools/Scenery/Obj_Scenery_Adverts") !== undefined, 120, "the scenery menu");
await ui.click("tools/Scenery/Obj_Scenery_Adverts");
const listed = "build_list/content/list/view/content";
await until(() => ui.find(`${listed}/AdMenu_CustomImage`) !== undefined, 120, "Custom Image in the billboards' list");
log("billboards list", JSON.stringify(ui.children(listed)));
expect(ui.children(listed)?.length === 1, "the billboards' list holds Custom Image alone");
await ui.click(`${listed}/AdMenu_CustomImage`);

// 2. The browser on the pictures folder: "up a level", the folder, then the pictures by name.
const grid = "picture_browser/content/grid/view/content";
await until(() => ui.find(grid) !== undefined, 120, "the custom image browser");
await frames(3);
const names = () => (ui.children(grid) ?? []).map((n) => ui.find(`${grid}/${n}`)?.text);
log("entries", JSON.stringify(names()));
expect(
    JSON.stringify(names()) ===
        JSON.stringify([ui.text("AdMenu_DirUp"), "Trips", "square.png", "tall2.png", "wide4.png"]),
    `up a level, the folder, then the pictures, not ${JSON.stringify(names())}`,
);
const entry = (name: string) => `${grid}/${must(ui.children(grid), "the entries")[names().indexOf(name)]}`;

// Into the folder and back up.
await screenshot("picture_browser_folder");
await ui.click(entry("Trips"));
await frames(2);
expect(
    JSON.stringify(names()) === JSON.stringify([ui.text("AdMenu_DirUp"), "coaster.png"]),
    `up a level, then the folder's picture, not ${JSON.stringify(names())}`,
);
await ui.click(entry(must(ui.text("AdMenu_DirUp"), "the up entry's text")));
await frames(2);

// 3. A picture picked: its size and shape, the billboards it suits; queued.
await ui.click(entry("wide4.png"));
await frames(2);
const size = ui.find("picture_browser/content/picked/size")?.text;
expect(size === "256x64 (~4:1)", `the picture's size and shape, not ${size}`);
await ui.click("picture_browser/content/queue");
await frames(2);
expect(ui.find("picture_browser/content/queued")?.items?.[0] === "My Pictures\\wide4.png", "the picture queued");
await screenshot("picture_browser");

// 4. A billboard clicked is placed showing the picture.
const signs = "picture_browser/content/picked/signs/view/content";
log("billboards offered", JSON.stringify(ui.children(signs)));
await ui.click(`${signs}/Sign_2x1`);
await until(() => build.placing() !== undefined, 60, "the billboard placing");
expect(ui.find("picture_browser") === undefined, "the browser shut once the billboard is picked");
if (ui.find("build_list/close")) await ui.click("build_list/close");
camera.look({ col: spot.col + 0.5, row: spot.row + 0.5 }, { col: spot.col + 0.5, row: spot.row + 10.5, up: 25 });
await frames(3);
const at = must(map.screen(spot.col, spot.row), "the billboard's tile in sight");
pointer.move(at.x, at.y);
await frames(3);
await pointer.click(at.x, at.y);
await frames(3);
build.stop();
if (ui.find("info") !== undefined) await ui.click("info/close");
const board = must(
    map.objects().find((o) => o.symbol === "Sign_2x1"),
    "the billboard placed",
);
// From the board's front, where the picture is.
camera.look(
    { col: board.col + 0.5, row: board.row + 0.5, up: 1 },
    { col: board.col - 1.5, row: board.row - 5.5, up: 3 },
);
park.showObject(board.object);
await frames(3);
await ui.click("info/Obj_Scenery_Adverts");
await frames(3);
const shown = () => ui.find("info/body/Rct3pp_AdvertShown_value")?.text;
expect(shown() === "wide4.png", `the billboard shows the picture, not ${shown()}`);
await screenshot("billboard_picture");

// 5. From the board's advert page: a picture queued goes on the board.
await ui.click("info/body/AdMenu_CustomImage");
await until(() => ui.find(grid) !== undefined, 120, "the browser from the advert page");
await frames(2);
await ui.click(entry("square.png"));
await frames(2);
await ui.click("picture_browser/content/queue");
await frames(3);
await ui.click("picture_browser/close");
await frames(3);
expect(shown() === "square.png", `the board given the picture queued, not ${shown()}`);
await screenshot("billboard_picture_changed");
