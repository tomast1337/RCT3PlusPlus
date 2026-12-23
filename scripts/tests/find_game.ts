// SPDX-License-Identifier: GPL-3.0-or-later
//
// The first-run screen, asked for with --find-game: where the game is looked for, the folder field with the
// folder the settings name (or the one found) and what is wrong with it, and Play only for a complete install.
//
//   ./nob script scripts/tests/find_game.ts -- --no-audio --find-game

export {};

await frames(10);
await screenshot("find_game");
