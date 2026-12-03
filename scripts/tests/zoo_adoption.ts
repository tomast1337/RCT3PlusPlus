// SPDX-License-Identifier: GPL-3.0-or-later
//
// Guests and the animals of Scrub Gardens: its animals come in with the adopters and the thoughts about them the park
// was saved with, the adopters still in the park among its guests. With its viewing galleries opened, guests walking
// past and watching think about the animals they see, each animal keeps the latest thoughts about it, and some guests
// adopt one. An adopted animal's fee is set through its Adoptions tab's spinner; the adopters pay it each month into
// the "Animal adoptions" line of the finances. Screenshots: an animal's thoughts tab, its adoptions tab with its
// adopters and fee, and the thoughts tab of an animal house.
//
//   ./nob script scripts/tests/zoo_adoption.ts -- --no-intro --no-audio --seed 1

export {};

const kMonth = 4 * 90; // Four weeks of the park's time
const kFinances = "FinancialManagement_Title";
/** Thoughts guests have about the animals they look at, by number. */
const kAnimalThoughts = new Set([202, 213, 215, 216, 217, 218, 219, 222, 224, 225, 226, 227, 228, 248, 249, 254, 255]);

await park.open("Campaigns/Base/Wild/ScrubGardens.dat", { sandbox: false });
await park.ready();
await frames(10);
const saved = animals.list().map((a) => animals.looks(a.id));
const saved_adopters = saved.flatMap((l) => l.adopters);
log(
    `as saved: ${saved.reduce((n, l) => n + l.thoughts.length, 0)} thoughts,`,
    `adopters ${saved_adopters.map((a) => `${a.name} (${a.here ? "here" : "gone"})`).join(", ")}`,
);
expect(
    saved.some((l) => l.thoughts.length > 0),
    "the thoughts about the animals the park was saved with",
);
expect(
    saved_adopters.some((a) => a.here),
    "the park's adopters among its guests",
);
for (const g of rides.list().filter((r) => r.kind === "gallery" && !r.demolished)) {
    const refused = rides.setState(g.index, "open");
    expect(refused == null, `${g.name} opened, not refused for ${refused}`);
}

// A month on, the animals have been thought about, and some adopted.
await park.advance(kMonth);
const out = animals.list().filter((a) => !a.crated);
const looked = out.map((a) => ({ animal: a, looks: animals.looks(a.id) }));
for (const { animal, looks } of looked)
    log(
        animal.name,
        `thoughts ${looks.thoughts.map((t) => t.kind).join(",")}; adopters ${looks.adopters.length}; fee ${looks.fee}`,
    );
const thought = looked.filter(({ looks }) => looks.thoughts.length > 0);
expect(thought.length > 0, "some animal thought about");
for (const { animal, looks } of thought) {
    expect(looks.thoughts.length <= 6, `${animal.name} keeping six thoughts at most`);
    for (const t of looks.thoughts)
        expect(kAnimalThoughts.has(t.kind), `${animal.name}: an animal thought, not ${t.kind}`);
}
const thinking = people.list().filter((p) => p.thoughts.some((t) => kAnimalThoughts.has(t)));
log("guests with an animal thought", thinking.length);
expect(thinking.length > 0, "guests holding a thought about an animal");
const adopted = looked.filter(({ looks }) => looks.adopters.length > 0);
const adopters_now = animals.list().reduce((n, a) => n + animals.looks(a.id).adopters.length, 0);
log("animals adopted", adopted.length, "adopters", adopters_now, "of them", saved_adopters.length, "as saved");
expect(adopters_now > saved_adopters.length, "some animal adopted at the galleries");

// The thoughts tab of the most thought-about animal.
const most = thought.reduce((a, b) => (b.looks.thoughts.length > a.looks.thoughts.length ? b : a));
animals.open(most.animal.id);
await until(() => animals.shown()?.id === most.animal.id, 60, "the animal's window");
await ui.click(`info/${must(info_tab("guest_thoughts"), "the thoughts tab")}`);
await frames(10);
expect(animals.shown()?.tab === "WildAnimalGUI_ThoughtsWindow", `the thoughts tab, not ${animals.shown()?.tab}`);
await screenshot("thoughts");

// An adopted one's adoptions tab: its adopters, and its fee raised a step in the fee box.
const pick = adopted[0];
animals.open(pick.animal.id);
await until(() => animals.shown()?.id === pick.animal.id, 60, "the adopted animal's window");
await ui.click(`info/${must(info_tab("animaladoptionicon"), "the adoptions tab")}`);
await frames(10);
const count = must(
    ui.find(must(under("info", "WildAnimalAdoptersLabel_value"), "the adopters line")),
    "adopters shown",
);
expect(
    parseInt(count.text ?? "", 10) === animals.looks(pick.animal.id).adopters.length,
    `its adopters counted, not ${count.text}`,
);
const spinner = `${must(under("info", "WildAnimalAdoptPriceLabel"), "the fee box")}/field`;
await ui.click(spinner);
keys.press("Ctrl+A");
keys.type("1.25");
keys.press("Enter");
await frames(5);
expect(animals.looks(pick.animal.id).fee === 125, `the fee raised a step, not ${animals.looks(pick.animal.id).fee}`);
await screenshot("adoptions");
await ui.click("info/close");

// Refused off the fee's steps; back to the least.
expect(!animals.setAdoptionFee(pick.animal.id, 130), "a fee off the steps refused");
expect(animals.setAdoptionFee(pick.animal.id, 100), "the fee back to the least");

// Another month: the adopters pay into the adoptions line of the finances summary.
const adopters = animals.list().reduce((n, a) => n + animals.looks(a.id).adopters.length, 0);
await park.advance(kMonth + 10);
if (ui.find("tools/Management/Man_Finances") === undefined)
    await ui.click(`tools/Management/${must(ui.children("tools/Management"), "tools/Management shown")[0]}`);
await until(() => ui.find("tools/Management/Man_Finances") !== undefined, 120, "the management menu");
await ui.click("tools/Management/Man_Finances");
await until(() => under(kFinances, "FinancialSummaryTabIcon") !== undefined, 120, "the finances window");
await ui.click(must(under(kFinances, "FinancialSummaryTabIcon"), "the summary tab"));
await frames(10);
const table = must(ui.find(must(under(kFinances, "table"), "the summary's table")), "the table shown");
const label = must(ui.text("Money_AnimalAdoptions"), "the text of Money_AnimalAdoptions");
const row = must(
    table.rows?.find((cells) => cells[0] === label),
    "the Animal adoptions line",
);
log("adoptions line", JSON.stringify(row), "from", adopters, "adopters");
expect(
    row.slice(1).some((cell) => /[1-9]/.test(cell)),
    "adopters paying into the adoptions line",
);
await screenshot("finances");
await ui.click(must(under(kFinances, "close"), "the close button"));
await until(() => ui.find(kFinances) === undefined, 120, "the finances window to close");

// The house of the most thought-about animal's enclosure lists the thoughts about its animals.
const house = animals.houses().find((h) => h.enclosure === most.animal.enclosure);
if (house !== undefined) {
    await ui.click("bar/Top_Pause");
    await look_down(house.at.col, house.at.row, 20);
    await pointer.click(...on_view(house.at.col, house.at.row));
    await until(() => animals.shownHouse() !== undefined, 120, "the house's window");
    await ui.click(`info/${must(info_tab("animalshelterpeepthoughtsicon"), "the house's thoughts tab")}`);
    await until(() => animals.shownHouse()?.tab === "thoughts", 60, "the house's thoughts tab");
    await frames(10);
    await screenshot("house_thoughts");
}
