// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tutorial park Tutorial_AOP0_2: played as a player would, each step led until what it waits for happens, with
// Continue where a step offers it, to the last step: no step leaves the player with Quit alone.
//
//   ./nob script scripts/tests/tutorial_aop0_2.ts -- --no-audio

export {};

await park.open("Tutorials/Tutorial_AOP0_2.dat");
await until(() => tutorial.step()?.limited === true, 300, "the guide to lead");
const rooms = () => map.pools().rooms.length;
const reached = await walk_tutorial({
    shots: [4],
    at: {
        // A changing room set down by a pool, as the player places one from the rooms page, then its window.
        5: async () => {
            if (ui.find("pool_panel/Pool_ChangingRoomPanel") === undefined) {
                if (ui.find("tools/Rides/Obj_Pools") === undefined) await click_tool("Rides");
                await ui.click("tools/Rides/Obj_Pools");
                await frames(5);
            }
            await ui.click("pool_panel/Pool_ChangingRoomPanel");
            await frames(5);
            const room = must(
                (ui.children("pool_panel/body") ?? []).find((name) => name !== "editor" && name !== "paths"),
                "a changing room to pick",
            );
            await ui.click(`pool_panel/body/${room}`);
            await frames(5);
            // Beside the pool, one square after another, as the player looks for room for it.
            const before = rooms();
            const squares = map.pools().squares;
            camera.look({ col: (squares[0]?.col ?? 0) + 0.5, row: (squares[0]?.row ?? 0) + 0.5 });
            await frames(3);
            const taken = new Set(squares.map((q) => `${q.col},${q.row}`));
            for (const q of squares)
                for (const [dc, dr] of [
                    [1, 0],
                    [-1, 0],
                    [0, 1],
                    [0, -1],
                ] as const) {
                    if (rooms() > before || taken.has(`${q.col + dc},${q.row + dr}`)) continue;
                    await pointer.click(...on_view(q.col + dc + 0.5, q.row + dr + 0.5));
                    await frames(3);
                }
            const placed = must(map.pools().rooms.at(-1)?.object ?? undefined, "the room placed");
            park.showObject(placed);
        },
    },
});
await screenshot(`step_${reached + 1}`);
const count = must(tutorial.step(), "the guide").count;
expect(reached + 1 === count, `the last step reached, got ${reached + 1} of ${count}`);
