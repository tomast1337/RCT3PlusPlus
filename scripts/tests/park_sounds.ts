// SPDX-License-Identifier: GPL-3.0-or-later
//
// The park's everyday sounds over a busy park: on a hot day its swimmers splash each other, shower, sit in the
// spa pools and go down the slides, its stalls' tills ring as guests buy, and then every ride breaks down and every
// bench is broken at once. Logs how many of each kind were heard; a till, a breakdown and a bench breaking must be
// among them where the park's stalls sold and it has rides and benches. Needs --audio. Give it a park with pools and
// guests in them, or a busy one with stalls:
//
//   ./nob script scripts/tests/park_sounds.ts -- --no-intro --audio --seed 1 --park PARK

export {};

await until(() => park.loaded(), 1200, "the park");
await park.ready();
await frames(10);
park.setWeather("sunny");
park.setTemperature(30);
park.setTime(0.5);
const customers = () => stalls.list().reduce((sum, s) => sum + (s.joined ? s.customers : 0), 0);
const served = customers();
// A quarter of a second at a time, so what lasts a moment (a splash off a slide's end) is not stepped over.
for (let i = 0; i < 4 * 90; ++i) await park.advance(0.25);
const pools = park.sounds();
log("pools", JSON.stringify(pools));
const sold = customers() - served;
expect(sold === 0 || (pools.till ?? 0) >= 1, `${pools.till ?? 0} tills heard for ${sold} stall customers`);

const benches = park.pathItems().filter((i) => i.kind === "bench" && !i.broken).length;
const broke = debug.use("break_rides");
park.breakPathItems();
await frames(5);
const after = park.sounds();
log("after breaking", JSON.stringify(after), `(${broke} rides, ${benches} benches)`);
expect(broke === 0 || (after.breakdown ?? 0) >= 1, `a breakdown heard of ${broke} rides broken`);
expect(benches === 0 || (after.bench ?? 0) === (pools.bench ?? 0) + benches, `${benches} benches heard breaking`);
