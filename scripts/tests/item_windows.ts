// SPDX-License-Identifier: GPL-3.0-or-later
//
// Places a photo spot and a loudspeaker on the road in from the blank landscape's entrance and opens each one's
// window: the photo spot is renamed, its view brought up and a picture of that saved; the speaker is renamed, turned
// down, given a tune and switched off and on again by its flag. Each step is checked on the park and kept as a
// screenshot.
//
//   ./nob script scripts/tests/item_windows.ts -- --no-audio

export {};

await park.open("Campaigns/Base/BlankLandscape.dat");
await until(
    () => ui.find("tools/Paths/Obj_Paths") !== undefined && build.flatRides() !== undefined,
    1200,
    "the build lists",
);
const gate = map.paths().reduce((a, b) => (b.row > a.row ? b : a));
const road = map
    .paths()
    .filter((p) => p.col === gate.col && p.row < gate.row - 1)
    .sort((a, b) => b.row - a.row);
const places = [
    { symbol: "VistaPoint", kind: "photo spot" as PathItemKind, tile: must(road[3], "road for the photo spot") },
    { symbol: "LoudSpeaker", kind: "speaker" as PathItemKind, tile: must(road[6], "road for the speaker") },
];
for (const place of places) {
    camera.look(
        { col: place.tile.col + 0.5, row: place.tile.row + 0.5 },
        { col: place.tile.col + 0.5, row: place.tile.row + 8.5, up: 25 },
    );
    await frames(3);
    expect(build.pick("Style/Vanilla/Style", place.symbol), `${place.symbol} in the scenery lists`);
    await frames(2);
    const at = must(map.screen(place.tile.col, place.tile.row), `the ${place.symbol}'s tile in sight`);
    pointer.move(at.x, at.y);
    await frames(3);
    expect(build.placing()?.problem === "none", `${place.symbol} placeable, not ${build.placing()?.problem}`);
    await pointer.click(at.x, at.y);
    build.stop();
    await frames(1);
    if (ui.find("info") !== undefined) await ui.click("info/close");
}
const item = (kind: PathItemKind) =>
    must(
        park.pathItems().find((i) => i.kind === kind),
        `a ${kind}`,
    );
const setup = (kind: PathItemKind) => must(item(kind).setup, `the ${kind}'s setup`);
expect(setup("photo spot").name === "%ME% 1", `the photo spot numbered 1, not ${setup("photo spot").name}`);
expect(setup("speaker").name === "%ME% 1", `the speaker numbered 1, not ${setup("speaker").name}`);
park.setTime(0.5);

/** Opens the window of the `kind` on the road, looked at from the south-east, on its details tab. */
async function open(kind: PathItemKind, tile: { col: Tiles; row: Tiles }): Promise<void> {
    camera.look(
        { col: tile.col + 0.5, row: tile.row + 0.5, up: 0.5 },
        { col: tile.col + 2.5, row: tile.row + 3.5, up: 3 },
    );
    park.showObject(item(kind).object);
    await until(() => ui.find("info/Staff_InfoIcon") !== undefined, 120, `the ${kind}'s details tab`);
    await ui.click("info/Staff_InfoIcon");
    await frames(5);
}

/** Types `name` into the open window's name box. */
async function rename(name: string): Promise<void> {
    await ui.click(must(under("info", "item_name"), "the name box"));
    keys.press("Ctrl+A");
    keys.type(name);
    keys.press("Enter");
    await frames(3);
}

// The photo spot: its name, then its view, which the park's view takes and a picture keeps.
await open("photo spot", places[0].tile);
expect(ui.find("info/body/Guest_Camera") !== undefined, "the view button");
expect(ui.find("info/body/GUI2_Save") !== undefined, "the picture button");
await screenshot("item_windows_photo_spot");
await rename("Over the road");
expect(setup("photo spot").name === "Over the road", `the photo spot renamed, not ${setup("photo spot").name}`);
const before = camera.view();
await ui.click("info/body/Guest_Camera");
await frames(5);
const view = camera.view();
log("photo spot view", JSON.stringify(view));
expect(view.eye[1] < before.eye[1] && view.distance < before.distance, "the view brought down to the photo spot");
await ui.click("info/body/GUI2_Save");
await frames(5);
await screenshot("item_windows_photo_spot_view");
await ui.click("info/close");

// The speaker: its name, a lower volume and a tune on its page, then off and on again by its flag.
await open("speaker", places[1].tile);
await rename("Road radio");
expect(setup("speaker").name === "Road radio", `the speaker renamed, not ${setup("speaker").name}`);
const bar = must(ui.find(must(under("info/body", "LoudSpeaker_VolumeLabel"), "the volume bar")), "the volume bar");
await pointer.click(bar.left + (bar.right - bar.left) * 0.1, (bar.top + bar.bottom) / 2);
await frames(3);
expect(setup("speaker").volume === 1, `the speaker turned down, not ${setup("speaker").volume}`);
for (const key of ["Home", "End"]) {
    await ui.click("info/body/AttractionViewDialogMusicToolTip");
    await frames(3);
    keys.press(key);
    await frames(1);
    keys.press("Enter");
    await frames(5);
    if (setup("speaker").music !== "") break;
}
log("speaker tune", setup("speaker").music);
expect(setup("speaker").music !== "", "the speaker given a tune");
await screenshot("item_windows_speaker");
await ui.click("info/Attraction_General_Open");
await until(() => ui.find("info/Attraction_Button_Closed") !== undefined, 60, "the flag's lights");
await ui.click("info/Attraction_Button_Closed");
await until(() => ui.find("info/Attraction_General_Closed") !== undefined, 60, "the flag showing off");
expect(!setup("speaker").playing, "the speaker switched off");
await screenshot("item_windows_speaker_off");
await ui.click("info/Attraction_General_Closed");
await until(() => ui.find("info/Attraction_Button_Open") !== undefined, 60, "the flag's lights");
await ui.click("info/Attraction_Button_Open");
await until(() => ui.find("info/Attraction_General_Open") !== undefined, 60, "the flag showing on");
expect(setup("speaker").playing, "the speaker switched on again");
await ui.click("info/close");
