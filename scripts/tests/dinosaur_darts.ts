// SPDX-License-Identifier: GPL-3.0-or-later
//
// The dinosaur darts' name cheat. A lion put down outside every enclosure gets out of its crate; a guest renamed
// with the cheat's name (read from the language files by its key) says the cheat is on, and a dart fired from the
// DartCam then flies as a dinosaur, and still puts the lion to sleep.
// Screenshot: the dinosaur in flight.
//
//   ./nob script scripts/tests/dinosaur_darts.ts -- --no-intro --no-audio --seed 1

export {};

await park.open("Campaigns/Base/Wild/RunDownZoo.dat");
await park.ready();
await until(() => ui.find("tools/Land/Land") !== undefined, 300, "the tool row");
await frames(30);

// Open ground of the park's own, outside the enclosures and off the paths.
const onPath = new Set(map.paths().map((p) => `${p.col},${p.row}`));
const open = (col: number, row: number) => {
    const t = map.tile(col, row);
    return t !== undefined && t.owned && t.enclosure < 0 && !onPath.has(`${col},${row}`);
};
const { width, height } = map.size();
let spot: { col: number; row: number } | undefined;
for (let row = 3; row < height - 3 && !spot; ++row)
    for (let col = 3; col < width - 3 && !spot; ++col) {
        let clear = true;
        for (let dr = -2; dr <= 2 && clear; ++dr)
            for (let dc = -2; dc <= 2 && clear; ++dc) clear = open(col + dc, row + dr);
        if (clear) spot = { col, row };
    }
const at = must(spot, "open ground");
camera.look({ col: at.col + 0.5, row: at.row + 0.5 }, { col: at.col + 0.5, row: at.row + 9, up: 14 });
await frames(5);

const had = new Set(animals.list().map((a) => a.id));
expect(build.pick("WildAnimals/WildAnimals", "lion", "adult male"), "the adult male lion in the animal list");
await pointer.click(...on_view(at.col + 0.5, at.row + 0.5));
await frames(3);
build.stop();
const id = must(
    animals.list().find((a) => !had.has(a.id)),
    "the lion bought",
).id;
const lion = () =>
    must(
        animals.list().find((a) => a.id === id),
        "the lion",
    );
await until(() => lion().escaped, 3000, "the lion out of its crate, loose");

const someone = must(
    people.list().find((p) => !p.staff && p.state === "walking"),
    "a guest walking",
).index;
people.rename(someone, must(ui.text("CheatPeepName_FunnyDarts"), "the cheat's name"));
await frames(3);
expect(
    park.messages().some((m) => m.key === "Rct3pp_Cheat_DinosaurDarts"),
    "the message saying the cheat is on",
);

await ui.click("bar/escaped_animals");
await until(() => camera.riding()?.kind === "dartcam", 60, "the DartCam on");
pointer.move(0.5, 0.5);
await frames(60);
await pointer.click(0.5, 0.5);
await frames(8);
await screenshot("dinosaur_dart_in_flight");
await until(() => lion().job === "tranquilised", 120, "the dinosaur hitting the lion");

quit();
