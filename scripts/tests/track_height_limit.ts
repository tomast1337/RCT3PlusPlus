// SPDX-License-Identifier: GPL-3.0-or-later
//
// Each kind of coaster lets its track stand only so high over the ground, as its file says. In the game's
// Vanilla Hills, on open level grass the park owns, a junior coaster's first piece is lifted with Shift until the
// panel refuses it as too high, and clicking there lays nothing. Once a guest is renamed with the cheat's name
// the same piece at the same height may stand, and is laid.
//
//   ./nob script scripts/tests/track_height_limit.ts -- --no-audio

export {};

await park.open("Campaigns/Base/VanillaHills.dat");
await until(() => ui.find("tools/Paths/Obj_Paths") !== undefined && build.flatRides() !== undefined, 1200, "tools");

// Level grass the park owns, with nothing standing within a few tiles.
const { width, height } = map.size();
const taken = [...map.objects(), ...map.paths()];
const clear = (col: number, row: number) => {
    for (let r = row - 3; r <= row + 3; ++r)
        for (let c = col - 3; c <= col + 3; ++c) {
            const t = map.tile(c, r);
            if (t === undefined || !t.owned || t.water !== undefined || new Set(t.corners).size !== 1) return false;
        }
    return !taken.some((o) => Math.abs(o.col - col) <= 4 && Math.abs(o.row - row) <= 4);
};
let site: [number, number] | undefined;
for (let row = 4; row < height - 4 && site === undefined; ++row)
    for (let col = 4; col < width - 4 && site === undefined; ++col) if (clear(col, row)) site = [col, row];
const [col, row] = must(site, "open level grass");

expect(
    build.pick("tracks/coasters/JuniorCoaster/JuniorCoaster", "JuniorCoaster", "designs"),
    "a junior coaster to build",
);
await until(() => ui.find("design_browser") !== undefined, 600, "the designs window");
await frames(3);
await ui.click("design_browser/content/build");
await look_down(col, row, 60);
const [x, y] = on_view(col, row);
pointer.move(x, y);
await frames(10);
const c = must(build.construction(), "the construction panel");
expect(c.ghost && !c.clashes, `the first piece placeable on the grass (${JSON.stringify(c)})`);
const ground = c.ghostAt!.height;

// Lifted with Shift until too high.
pointer.shift(true);
await frames(3);
let lift = 0;
for (let i = 1; i <= 120 && !build.construction()!.tooHigh; ++i) {
    lift = 0.005 * i;
    pointer.move(x, y - lift);
    await frames(3);
}
pointer.shift(false);
await frames(3);
const high = build.construction()!;
log("too high at", high.ghostAt!.height, "over", ground, "lift", lift);
expect(high.tooHigh && high.clashes, `the piece refused lifted high (${JSON.stringify(high)})`);
await screenshot("track_too_high");
await pointer.click(x, y - lift);
await frames(10);
const ride = high.ride;
expect(tracked(rides.list()[ride], "the ride").pieces === 0, "nothing laid too high");

// The cheat lifts the limit: the same piece at the same height may stand.
const guest = must(
    people.list().find((p) => !p.staff && p.state === "walking"),
    "a guest on foot",
).index;
people.rename(guest, must(ui.text("CheatPeepName_CoasterHeights"), "the cheat's name"));
await frames(3);
expect(
    park.messages().some((m) => m.key === "Rct3pp_Cheat_AnyHeight"),
    "the message the cheat is on",
);
await frames(3);
const lifted = build.construction()!;
expect(lifted.ghostAt!.height === high.ghostAt!.height, `at the same height (${lifted.ghostAt!.height})`);
expect(!lifted.tooHigh && !lifted.clashes, `the piece may stand now (${JSON.stringify(lifted)})`);
await screenshot("track_any_height");
await pointer.click(x, y - lift);
await frames(10);
expect(tracked(rides.list()[ride], "the ride").pieces === 1, "the piece laid high");
