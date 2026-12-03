// SPDX-License-Identifier: GPL-3.0-or-later
//
// Souvenir stalls sell: a campaign park with stalls of hats runs a while, and they take guests' money. Each
// stall's items are logged with what it sold; the busiest souvenir stall's finances page is shown.
//
//   ./nob script scripts/tests/souvenir_stalls.ts -- --no-audio

export {};

/** Item symbols of stalls that sell things kept, not eaten or drunk. */
const kept = /hat|balloon|shirt|headdress|toy/i;

await park.open("Campaigns/Base/Gunslinger.dat");
await until(() => ui.find("tools/Paths/Obj_Paths") !== undefined, 1200, "the park");
await ui.click("bar/Top_SuperFastForward");
await frames(3600);
await ui.click("bar/Top_Pause");
const all = stalls.list().filter((s) => !s.demolished);
for (const s of all)
    log(
        `${s.name} (${s.symbol}): ${s.items.map((i) => i.item).join(", ")}: ${s.joined ? s.customers : "not joined"} customers`,
    );
const souvenir = all.filter((s) => s.items.some((i) => kept.test(i.item)));
expect(souvenir.length > 0, "a souvenir stall in the park");
const sold = (s: (typeof all)[number]) => (s.joined ? s.customers : 0);
const busiest = souvenir.reduce((a, b) => (sold(b) > sold(a) ? b : a));
expect(sold(busiest) > 0, `a souvenir stall that sold, not ${JSON.stringify(souvenir.map(sold))}`);
stalls.show(busiest.index);
await until(() => ui.find("info") !== undefined, 120, "the stall's window");
await ui.click("info/Attraction_Finances");
await frames(70);
await screenshot("souvenir_stall_finances");
quit(0);
