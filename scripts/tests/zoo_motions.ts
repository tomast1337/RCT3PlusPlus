// SPDX-License-Identifier: GPL-3.0-or-later
//
// Zoo animals' motions in a Wild! scenario. An animal whose window opens reacts to the click. The clock runs on, frame
// by frame, till an animal goes to eat or drink: it starts with its own motion, loops it, and ends with its own as it
// gets up. Then till two animals play together, each playing its half, and till one turns on the spot before walking off. Their sounds are called up as the motions
// start and come round. Screenshots: the click reaction, the eater starting, looping and getting up, the pair, and the turn.
//
//   ./nob script scripts/tests/zoo_motions.ts -- --no-intro --no-audio --seed 1

export {};

await park.open("Campaigns/Base/Wild/ScrubGardens.dat");
await park.ready();
await frames(10);

const free = () => animals.list().filter((a) => !a.crated);
const look = async (id: number, high = false) => {
    const a = must(
        animals.list().find((b) => b.id === id),
        "the animal looked at",
    );
    // From above at the troughs, which stand by a house.
    const off = high ? { col: -1, row: -3.5, up: 4 } : { col: 2.5, row: 2, up: 2.5 };
    camera.look(
        { col: a.at.col, row: a.at.row, up: 1 },
        { col: a.at.col + off.col, row: a.at.row + off.row, up: off.up },
    );
    await frames(2);
};
const motion = (id: number) => animals.list().find((a) => a.id === id)?.motion ?? "";

// Its window opened, an animal reacts, then goes back to what it was doing.
const clicked = must(free()[0], "an animal out of its crate");
await look(clicked.id);
animals.open(clicked.id);
await until(() => motion(clicked.id) === "ClickReaction", 30, "the click reaction");
await frames(10);
await screenshot("click_reaction");
await until(() => motion(clicked.id) !== "ClickReaction", 600, "the click reaction played out");

// One going to eat or drink starts, loops and ends with its own motions.
let eater = -1;
for (let i = 0; i < 3000 && eater < 0; ++i) {
    await park.advance(0.2);
    eater = free().find((a) => a.motion === "EatIn" || a.motion === "DrinkIn")?.id ?? -1;
}
expect(eater >= 0, "an animal starting to eat or drink");
const drink = motion(eater).startsWith("Drink");
const [inMotion, loopMotion, outMotion] = drink ? ["DrinkIn", "DrinkLoop", "DrinkOut"] : ["EatIn", "EatLoop", "EatOut"];
await look(eater, true);
if (motion(eater) === inMotion) await screenshot("eat_in");
await until(() => motion(eater) === loopMotion, 600, "the eating looped");
await look(eater, true);
await frames(20);
await screenshot("eat_loop");
for (let i = 0; i < 3000 && motion(eater) === loopMotion; ++i) await park.advance(0.2);
expect(motion(eater) === outMotion, `ending with ${outMotion}, not ${motion(eater)}`);
await look(eater, true);
await screenshot("eat_out");

// A pair at play, each playing its half.
let pair: number[] = [];
for (let i = 0; i < 6000 && pair.length === 0; ++i) {
    await park.advance(0.2);
    const a = free().find((b) => b.motion === "InteractionA" || b.motion === "InteractionB");
    if (a) pair = [a.id, a.playing_with];
}
expect(pair.length === 2 && pair[1] >= 0, "two animals at play");
await look(pair[0]);
await frames(15);
expect(
    [motion(pair[0]), motion(pair[1])].sort().join() === "InteractionA,InteractionB",
    `each its half: ${motion(pair[0])}, ${motion(pair[1])}`,
);
await screenshot("interaction");

// One setting off on a stroll first turns on the spot to face its way.
let turner = -1;
for (let i = 0; i < 6000 && turner < 0; ++i) {
    await park.advance(0.05);
    turner = free().find((b) => b.motion.startsWith("Turn"))?.id ?? -1;
}
expect(turner >= 0, "an animal turning on the spot before it walks off");
log("turning", motion(turner));
await look(turner);
await screenshot("turning");

const calls = animals.calls();
log("calls", JSON.stringify(calls));
expect(Object.keys(calls).length > 0, "the animals' sounds called up with their motions");
