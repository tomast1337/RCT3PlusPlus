// SPDX-License-Identifier: GPL-3.0-or-later
//
// Escaped animals. A lion put down outside every enclosure gets out as its crate opens; the park bar's DartCam
// button lights up. Guests let go of on the open ground near it run away from it. The button opens the DartCam,
// a helicopter circling the lion, whose sights a click fires a tranquiliser dart from: the lion falls asleep and a
// crate comes round it. Carried home with the hand into an enclosure, it is caught, and the button greys out again.
// Screenshots: guests fleeing, the DartCam, the dart in flight and its hit, the crate fading in, the crate carried home.
//
//   ./nob script scripts/tests/escapes.ts -- --no-intro --no-audio --seed 1

export {};

await park.open("Campaigns/Base/Wild/RunDownZoo.dat");
await park.ready();
await until(() => ui.find("tools/Land/Land") !== undefined, 300, "the tool row");
await frames(30);

const button = "bar/escaped_animals";
expect(ui.find(button)?.disabled === true, "the DartCam button greyed out with no animal loose");

// A spot of the park's own open ground beside an enclosure, off the paths but near them, for the guests.
const paths = map.paths();
const onPath = new Set(paths.map((p) => `${p.col},${p.row}`));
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
        if (!clear) continue;
        const near = paths.some((p) => Math.abs(p.col - col) + Math.abs(p.row - row) <= 5 && !p.queue);
        if (near) spot = { col, row };
    }
const at = must(spot, "open ground near a path");
log("spot", JSON.stringify(at));
const overview = () =>
    camera.look({ col: at.col + 0.5, row: at.row + 0.5 }, { col: at.col + 0.5, row: at.row + 9, up: 14 });
overview();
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
await until(() => ui.find(button)?.disabled !== true, 60, "the DartCam button lit");

// Guests let go of on the open ground near it run from it, away from the paths.
const guests = people
    .list()
    .filter((p) => !p.staff && p.state === "walking")
    .slice(0, 3)
    .map((p) => p.index);
expect(guests.length === 3, "guests walking the paths");
const away = (i: number) => {
    const p = walked(people.list()[i], "the guest");
    return Math.hypot(p.col - lion().at.col, p.row - lion().at.row);
};
for (const [n, who] of guests.entries()) {
    people.show(who);
    await until(() => ui.find("info") !== undefined, 120, "the guest's window");
    await frames(3);
    await ui.click(must(under("info", "PickUp"), "the guest's pick-up button"));
    await until(() => people.list()[who].state === "held", 60, "the guest held");
    overview();
    const drop = must(map.screen(lion().at.col + 1.2 - n * 1.2, lion().at.row + 1.5), "beside the lion in sight");
    pointer.move(drop.x, drop.y);
    await frames(5);
    await pointer.click(drop.x, drop.y);
    await until(() => people.list()[who].state === "dropped", 60, "the guest let go");
}
await ui.click("info/close");
const near = guests.map(away);
log("guests from the lion", JSON.stringify(near));
// The lion roams on, sometimes their way, so give them the time to land and outrun its walk.
await until(() => guests.every((g, i) => away(g) > near[i] + 1), 600, "the guests running from the lion");
log("guests from the lion later", JSON.stringify(guests.map(away)));
const runner = walked(people.list()[guests[0]], "a guest running");
camera.look(
    { col: (lion().at.col + runner.col) / 2, row: (lion().at.row + runner.row) / 2 },
    { col: (lion().at.col + runner.col) / 2 + 3, row: (lion().at.row + runner.row) / 2 - 6, up: 7 },
);
await frames(3);
await screenshot("guests_fleeing");

// The DartCam circles the lion; a click fires a dart where its sights point.
await ui.click(button);
await until(() => camera.riding()?.kind === "dartcam", 60, "the DartCam on");
const riding = camera.riding();
expect(riding?.kind === "dartcam" && riding.animal === id, "the DartCam on the lion");
expect(ui.find("dartcam_sights") !== undefined, "the DartCam's sights");
pointer.move(0.5, 0.5);
await frames(60);
await screenshot("dartcam");
await pointer.click(0.5, 0.5);
await frames(2);
await screenshot("dart_in_flight");
await until(() => lion().job === "tranquilised", 120, "the dart hitting the lion");
await frames(20);
await screenshot("dart_hit");
await until(() => lion().job === "awaiting_pickup", 600, "the lion asleep in a crate");
camera.look({ col: lion().at.col, row: lion().at.row }, { col: lion().at.col + 1, row: lion().at.row + 3, up: 3 });
await frames(20);
await screenshot("crate_fading_in");
await until(() => camera.riding() === undefined, 60, "the DartCam off with no animal loose");
await until(() => ui.find("dartcam_sights") === undefined, 10, "the sights gone");

// The hand carries the crate home into the enclosure: caught.
overview();
await frames(10);
await pointer.click(...on_view(lion().at.col, lion().at.row));
await until(() => lion().held, 60, "the crate in hand");
// Where an animal of the park stands in its enclosure, on open ground.
const settled = must(
    animals
        .list()
        .filter((a) => !a.crated && !a.escaped && a.enclosure >= 0)
        .sort(
            (a, b) =>
                Math.hypot(a.at.col - at.col, a.at.row - at.row) - Math.hypot(b.at.col - at.col, b.at.row - at.row),
        )[0],
    "an animal at home in its enclosure",
);
const to = { col: Math.floor(settled.at.col) + 0.5, row: Math.floor(settled.at.row) + 0.5 };
camera.look(to, { col: to.col, row: to.row + 6, up: 10 });
await frames(5);
const home = on_view(to.col, to.row);
pointer.move(...home);
await frames(10);
await pointer.click(...home);
await until(() => !lion().held, 60, "the crate set down");
expect(!lion().escaped, "the lion caught, home in the enclosure");
log("lion home", JSON.stringify(lion()));
expect(lion().enclosure >= 0, "the lion in an enclosure");
camera.look({ col: lion().at.col, row: lion().at.row }, { col: lion().at.col + 1, row: lion().at.row + 5, up: 6 });
await frames(5);
await screenshot("crate_carried_home");
await until(() => ui.find(button)?.disabled === true, 60, "the DartCam button greyed out again");

quit();
