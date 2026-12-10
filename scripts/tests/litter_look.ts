// SPDX-License-Identifier: GPL-3.0-or-later
//
// Litter up close: the Debug tab strews litter on a desert park's paths, and the camera looks at a piece from
// just above, so its picture's clear parts show the path beneath instead of a pale sheet round the litter.
//
//   ./nob script scripts/tests/litter_look.ts -- --no-audio

export {};

await park.open("Campaigns/Base/Gunslinger.dat");
await park.ready();
park.setWeather("sunny");
park.setTime(0.5);
debug.use("drop_litter", 40);
await park.advance(1);
const piece = must(
    park.litter().find((l) => !l.sick),
    "litter on a path",
);
log("litter", park.litter().length, "looked at", piece.col.toFixed(1), piece.row.toFixed(1));
await ui.click("bar/Top_Pause");
camera.look({ col: piece.col, row: piece.row }, { col: piece.col + 0.2, row: piece.row + 0.7, up: 2.5 });
await frames(10);
await screenshot("litter_look");
