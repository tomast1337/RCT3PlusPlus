// SPDX-License-Identifier: GPL-3.0-or-later
//
// Zoo care seen through the viewing galleries:
//
//   - Run Down Zoo: animals walk up to the front of its galleries now and then and show off to the guests
//     watching; one is shown doing it. Its neglected animals bring a warning, then a helicopter lifts each one
//     away in its crate.
//   - The animals' habitat counts water only as far as they use it, and each tells how much that is.
//
//   ./nob script scripts/tests/zoo_gallery_care.ts -- --no-intro --no-audio --seed 1

export {};

await park.open("Campaigns/Base/Wild/RunDownZoo.dat", { sandbox: false });
await park.ready();
await frames(10);
log("animals", `${animals.list().length}`);
for (const a of animals.list().slice(0, 6)) {
    const care = must(animals.care(a.id), `care of ${a.name}`);
    log(
        a.name,
        `${a.species}: habitat ${care.habitat.toFixed(2)}, water use ${care.waterUse}, health ${a.health.toFixed(2)}`,
    );
}
expect(
    animals.list().some((a) => (animals.care(a.id)?.waterUse ?? 0) > 0),
    "some species counting water as room",
);

// Showing off: wait for one to stand at a gallery.
const showing = () => animals.list().find((a) => a.showing_off);
await park.advanceUntil(() => showing() !== undefined, 600, "an animal showing off at a gallery");
await park.advance(1);
const show = must(showing(), "an animal still showing off a second later");
log("showing off", `${show.name} (${show.species}) at ${JSON.stringify(show.at)}, motion ${show.motion}`);
await look_down(show.at.col, show.at.row, 14);
await frames(20);
await screenshot("showing off");

// Neglect: a warning, then the helicopter lifts the crate away.
const told = (key: string) => park.messages().filter((m) => m.key === key);
const liftedOne = () => animals.list().find((a) => a.lifted);
await park.advanceUntil(() => liftedOne() !== undefined, 4000, "a confiscated animal");
const lifted = liftedOne();
log(
    "warned",
    told("WildAnimalMessage_AboutToBeConfiscated")
        .map((m) => m.name)
        .join(", "),
);
log(
    "confiscated",
    told("WildAnimalMessage_Confiscated")
        .map((m) => m.name)
        .join(", "),
);
const going = must(lifted, "a confiscated animal lifted away");
expect(going.crated, `${going.name} in its crate`);
// A challenge offered meanwhile is put off, to see the park.
if (ui.find("challenge_offered") !== undefined) {
    const answers = must(ui.children("challenge_offered/content"), "the answers").filter(
        (n) => n !== "text" && n !== "hover",
    );
    await ui.click(`challenge_offered/content/${answers[1]}`);
    await until(() => ui.find("challenge_offered") === undefined, 120, "the offer put off");
}
await park.advance(1);
await look_down(going.at.col, going.at.row - 6, 24);
expect(
    animals.list().some((a) => a.id === going.id && a.lifted),
    `${going.name} still rising`,
);
await frames(5);
await screenshot("lifted away");
await park.advanceUntil(() => !animals.list().some((a) => a.id === going.id), 10, `${going.name} gone once lifted`);
