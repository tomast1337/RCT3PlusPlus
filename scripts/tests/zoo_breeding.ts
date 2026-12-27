// SPDX-License-Identifier: GPL-3.0-or-later
//
// Zoo animals breeding in a Wild! scenario: the Debug tab makes the adult females pregnant and the clock runs on
// to the births. Each due mother is announced and walks to a house of her enclosure, and her young stand beside her,
// named, with a message for each birth. Aged on, the young grow up, each with a message. Screenshots: a mother setting
// off with the park's message about it, a mother and her young close up with the birth messages at the top, the young
// one grown up, and a pregnant female's window with the months till she is due.
//
//   ./nob script scripts/tests/zoo_breeding.ts -- --no-intro --no-audio --seed 1

export {};

await park.open("Campaigns/Base/Wild/ScrubGardens.dat");
await park.ready();
await frames(10);

const before = animals.list();
log("animals", JSON.stringify(before));
const females = before.filter((a) => a.adult && !a.male && !a.crated);
expect(females.length > 0, "an adult female in the park");

expect(debug.use("breed_animals", 20) === females.length, "every adult female made pregnant");
expect(
    animals.list().every((a) => a.pregnant === (a.adult && !a.male && !a.crated)),
    "only the adult females pregnant",
);
// Due, each mother sets off for a house in her enclosure, which the park announces, and gives birth there.
park.advance(20);
for (let i = 0; i < 30 && !animals.list().some((a) => a.birthing); ++i) {
    park.advance(1);
    await frames(1);
}
const due = must(
    animals.list().find((a) => a.birthing),
    "a due mother on her way to a house or giving birth",
);
camera.look({ col: due.at.col, row: due.at.row, up: 1 }, { col: due.at.col + 9, row: due.at.row + 7, up: 7 });
await frames(10);
await screenshot("about_to_give_birth");
// A mother sets off once she next stands about, and may walk the enclosure's length round what is in her way.
for (let i = 0; i < 60 && animals.list().filter((a) => a.mother >= 0).length < females.length; ++i) {
    park.advance(5);
    await frames(1);
}
await frames(5);
const announced = park.messages().filter((m) => m.key === "WildAnimalMessage_AboutToGiveBirth");
expect(announced.length > 0, "a mother announced as about to give birth");

const after = animals.list();
const young = after.filter((a) => a.mother >= 0);
log("young", JSON.stringify(young));
expect(young.length === females.length, `one young for each mother, not ${young.length}`);
expect(after.length === before.length + young.length, "the young added to the park's animals");
for (const y of young) {
    const mother = must(
        after.find((a) => a.id === y.mother),
        "the young one's mother",
    );
    expect(!y.adult && !y.crated, `${y.name} born young and out of any crate`);
    expect(y.origin === "bred" && mother.origin === "bought", `${y.name} bred, its mother bought`);
    expect(y.species === mother.species && y.enclosure === mother.enclosure, `${y.name} beside its mother`);
    expect(y.name.split(" ").length >= 2, `${y.name}: a name of its own`);
    expect(!mother.pregnant, `${mother.name} no longer pregnant`);
}
const births = park.messages().filter((m) => m.key === "WildAnimalMessage_GiveBirth");
expect(births.length === young.length, `a message for each birth, not ${births.length}`);

// A mother and her young, close up.
const first = young[0];
camera.look(
    { col: first.at.col, row: first.at.row, up: 1 },
    { col: first.at.col + 2.4, row: first.at.row + 1.8, up: 2.5 },
);
await frames(10);
await screenshot("newborn");

// Fifteen years on, past even a park's slowest growing up, the young are grown, each drawn as an adult.
debug.use("age_animals", 15 * 8 * 600);
park.advance(1);
await frames(5);
const grown = animals.list().filter((a) => a.mother >= 0);
log("grown", JSON.stringify(grown));
expect(grown.length === young.length && grown.every((a) => a.adult), "every young one grown up");
const grownUp = park.messages().filter((m) => m.key === "WildAnimalMessage_GrownToAdult");
expect(grownUp.length === young.length, `a message for each grown up, not ${grownUp.length}`);
const same = must(
    grown.find((a) => a.id === first.id),
    "the young one shown",
);
camera.look({ col: same.at.col, row: same.at.row, up: 1.5 }, { col: same.at.col + 3, row: same.at.row + 2.4, up: 3.5 });
await frames(10);
await screenshot("grown_up");

// Pregnant again, for an hour of game time: her window says so, with the months left.
expect(debug.use("breed_animals", 0) > 0, "females made pregnant again");
const expecting = must(
    animals.list().find((a) => a.pregnant),
    "a pregnant female",
);
animals.open(expecting.id);
await until(() => animals.shown() !== undefined, 60, "her window");
// Opening the window moves the camera to her; look at her from farther out, clear of the walls round her.
const her = must(
    animals.list().find((a) => a.id === expecting.id),
    "her, still in the park",
);
camera.look({ col: her.at.col, row: her.at.row, up: 1.5 }, { col: her.at.col - 8, row: her.at.row - 6, up: 6 });
await frames(10);
await screenshot("window_pregnant");

quit();
