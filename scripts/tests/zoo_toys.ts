// SPDX-License-Identifier: GPL-3.0-or-later
//
// Toys for the animals in Scrub Gardens: a ball bought into an enclosure is paid for and lies there; an animal of
// that enclosure is called to it, plays with it, and wears it; a click on it opens its window with its condition,
// and its button takes it away. A toy is refused outside every enclosure. Screenshots: an animal playing with the
// ball, and the ball's window.
//
//   ./nob script scripts/tests/zoo_toys.ts -- --no-intro --no-audio --seed 1

export {};

await park.open("Campaigns/Base/Wild/ScrubGardens.dat");
await park.ready();
await frames(30);

// Next to an animal standing about in its enclosure, well fed, so the ball calls it rather than hunger, and clear of
// the houses, so the close up is of it.
const standingAbout = (a: ReturnType<typeof animals.list>[number]) =>
    !a.crated &&
    !a.escaped &&
    a.enclosure >= 0 &&
    a.job === "idle" &&
    a.hunger < 0.3 &&
    animals.houses().every((h) => Math.hypot(h.at.col - a.at.col, h.at.row - a.at.row) > 4);
await park.advanceUntil(() => animals.list().some(standingAbout), 600, "an animal standing about");
const animal = must(animals.list().find(standingAbout), "an animal in an enclosure");
const tile = { col: Math.floor(animal.at.col), row: Math.floor(animal.at.row) };
log("animal", JSON.stringify(animal));

// Refused off every enclosure; paid for in one.
const outside = { col: 0, row: 0 };
expect(map.tile(outside.col, outside.row)?.enclosure === -1, "the map's corner outside every enclosure");
const refused = animals.placeToy("enrichball", outside);
expect(refused == null, "no toy outside every enclosure");
const cash = park.cash() ?? 0;
const ball = must(animals.placeToy("enrichball", tile), "the ball placed");
const paid = cash - (park.cash() ?? 0);
expect(paid > 0, `the ball paid for, not ${paid}`);
const placed = must(
    animals.toys().find((t) => t.id === ball),
    "the ball listed",
);
log("ball", JSON.stringify(placed), "paid", paid);
expect(placed.enclosure === animal.enclosure, `the ball in the animal's enclosure, not ${placed.enclosure}`);
expect(placed.condition === 1, "a new ball whole");
expect(placed.wear > 0 && placed.wear < 1, `the ball wearing by its record's share, not ${placed.wear}`);
expect(!placed.food && !placed.for_meat_eaters && !placed.for_plant_eaters, "a ball for any animal");

// The other toys' kinds, as their records give them.
const box = must(animals.placeToy("enrichbox", tile), "a box placed");
const mango = must(animals.placeToy("enrichicemango", tile), "an ice mango placed");
const listed = animals.toys();
const boxed = must(
    listed.find((t) => t.id === box),
    "the box listed",
);
const iced = must(
    listed.find((t) => t.id === mango),
    "the mango listed",
);
log("box", JSON.stringify(boxed), "mango", JSON.stringify(iced));
expect(boxed.for_meat_eaters && boxed.for_strong && !boxed.food, "the box for strong meat-eaters, to attack");
expect(iced.for_plant_eaters && iced.food, "the ice mango food for plant-eaters");
expect(animals.removeToy(box) && animals.removeToy(mango), "the box and mango taken away");

// An animal is called to the ball and plays with it.
await park.advanceUntil(
    () => animals.toys().some((t) => t.id === ball && t.player >= 0),
    240,
    "an animal called to the ball",
);
const player = must(
    animals.toys().find((t) => t.id === ball),
    "the ball",
).player;
await park.advanceUntil(() => (animals.toys().find((t) => t.id === ball)?.condition ?? 0) < 1, 120, "the ball hit");
const playing = must(
    animals.list().find((a) => a.id === player),
    "the player listed",
);
log("player", JSON.stringify(playing));
// Seen while an animal is at the ball, close up and paused.
await park.advanceUntil(
    () => {
        const toy = animals.toys().find((t) => t.id === ball);
        const at = animals.list().find((a) => a.id === toy?.player && a.job === "playing_with_toy")?.at;
        return toy !== undefined && at !== undefined && Math.hypot(at.col - toy.at.col, at.row - toy.at.row) < 1;
    },
    240,
    "an animal beside the ball",
);
await ui.click("bar/Top_Pause");
const near = must(
    animals.toys().find((t) => t.id === ball),
    "the ball",
);
camera.look({ col: near.at.col, row: near.at.row, up: 1 }, { col: near.at.col + 2.5, row: near.at.row + 2.5, up: 4 });
await frames(20);
await screenshot("playing");
await ui.click("bar/Top_Pause");

// Its window: its condition, and a button that takes it away for nothing.
animals.open(ball);
await until(() => animals.shown()?.id === ball, 60, "the ball's window");
await frames(10);
const condition = must(
    ui.find(must(under("info", "WildAnimalItem_Condition_value"), "the condition bar")),
    "the condition shown",
);
log("condition", condition.text);
expect(parseInt(condition.text ?? "100", 10) < 100, `the ball worn, not ${condition.text}`);
await screenshot("toy_window");
const before = park.cash() ?? 0;
await ui.click(must(under("info", "RemoveToy"), "the remove button"));
await until(() => !animals.toys().some((t) => t.id === ball), 60, "the ball taken away");
expect((park.cash() ?? 0) === before, "nothing paid back for a toy");
expect(
    animals.list().every((a) => a.job !== "playing_with_toy"),
    "its player back to standing about",
);
