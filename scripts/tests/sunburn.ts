// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sunburn on a hot sunny day. Guests out in the sun burn more as the park runs on; one burnt red thinks they need
// some shade, and their window shows the burn. Give it a park the game saved with guests in it, a pool park best:
//
//   ./nob script scripts/tests/sunburn.ts -- --no-intro --no-audio --seed 1 --park PARK

export {};

const kHot = 96; // The thought of being too hot, whose fifth text is the one about shade

await until(() => park.loaded(), 1200, "the park");
await frames(10);
park.setWeather("sunny");
park.setTemperature(30);
park.setTime(0.5);

const walking = people.list().filter((p) => !p.staff && p.state !== undefined);
expect(walking.length >= 8, "guests the simulation walks");
keys.press("F12");
await until(() => editor.shown(), 60, "the editor among the developer windows");
const burn = async (i: PersonIndex) => {
    editor.pick(i);
    await frames(2);
    return editor.guest()?.levels.sunburn ?? -1;
};

// Eight guests' burn before and after two minutes in the sun: most out in it burn more.
const some = walking.slice(0, 8).map((p) => p.index);
const before: number[] = [];
for (const i of some) before.push(await burn(i));
await park.advance(120);
let redder = 0;
for (const [k, i] of some.entries()) {
    const after = await burn(i);
    log("sunburn", people.list()[i].name, before[k].toFixed(3), "->", after.toFixed(3));
    if (after > before[k]) ++redder;
}
expect(redder >= 4, `most guests burn more in the hot sun, not ${redder} of ${some.length}`);

// One burnt red says so: one walking the paths, as a guest thinks of the sun on coming to a path tile, not one on a
// ride or in a pool.
const red = must(
    people.list().find((p) => !p.staff && p.state === "walking" && p.swimwear !== true),
    "a guest walking the paths",
).index;
editor.pick(red);
await frames(2);
expect(editor.set("sunburn", 0.9), "sunburn set");
editor.hold("sunburn", true);
await until(() => people.list()[red].thoughts.includes(kHot), 3600, "the burnt guest to think it is too hot");
log("thoughts", JSON.stringify(people.list()[red].thoughts));
keys.press("F12");
await until(() => !editor.shown(), 60, "the editor hidden");
people.show(red);
await until(() => ui.find("info/Guest_Stats") !== undefined, 120, "the guest's window");
await ui.click("info/Guest_Stats");
const at = people.list()[red].at!;
await look_down(at.col, at.row, 20);
await frames(10);
await screenshot("sunburn_window");
