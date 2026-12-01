globalThis.until = async (check, limit = 300, what = "the wait") => {
    for (let i = 0; i < limit; ++i) {
        if (check()) return;
        await frames(1);
    }
    if (!check()) throw new Error(`${what} timed out after ${limit} frames`);
};
pointer.drag = async (from, to, count = 10, button) => {
    pointer.move(from[0], from[1]);
    await frames(1);
    pointer.press(button);
    for (let i = 1; i <= count; ++i) {
        await frames(1);
        pointer.move(from[0] + ((to[0] - from[0]) * i) / count, from[1] + ((to[1] - from[1]) * i) / count);
    }
    await frames(1);
    pointer.release(button);
    await frames(1);
};
pointer.click = async (x, y, button) => {
    pointer.move(x, y);
    await frames(1);
    pointer.press(button);
    await frames(1);
    pointer.release(button);
    await frames(1);
};
ui.toggle = async (path, on) => {
    const at = ui.find(path);
    if (!at) throw new Error(`no widget ${path} is shown`);
    if (at.on !== on) await ui.click(path);
};
ui.click = async (path) => {
    // Waits for the widget to stop moving, as menus slide open.
    let at = ui.find(path);
    for (let i = 0; i < 60; ++i) {
        await frames(1);
        const now = ui.find(path);
        if (now && at && now.x === at.x && now.y === at.y) break;
        at = now;
    }
    if (!at) throw new Error(`no widget ${path} is shown`);
    pointer.move(at.x, at.y);
    await frames(1);
    pointer.press();
    await frames(1);
    pointer.release();
    await frames(1);
};
{
    // Read from the screen as the frame ends and written a frame later.
    const take = screenshot;
    globalThis.screenshot = async (name = "shot") => {
        take(name);
        await frames(3);
    };
}
{
    // The recording ends, and its file is joined, as the frame goes on.
    const stop = record.stop;
    record.stop = async () => {
        stop();
        await frames(1);
        return record.result();
    };
}
{
    // The park asked for loads as the frame ends.
    const open = park.open;
    park.open = async (path, settings) => {
        open(path, settings ?? {});
        await frames(1);
        await park.ready();
    };
}
park.ready = async () => {
    while (!park.loaded()) await frames(1);
};
{
    // The park runs on as the frame starts, before it is drawn.
    const run = park.advance;
    park.advance = async (seconds) => {
        run(seconds);
        await frames(1);
    };
}
park.advanceUntil = async (check, seconds = 60, what = "the wait") => {
    for (let i = 0; i < seconds; ++i) {
        if (check()) return;
        await park.advance(1);
    }
    if (!check()) throw new Error(`${what} timed out after ${seconds} park seconds`);
};
// What the test scripts share: checks, widget lookups and looks at the map.
globalThis.expect = (ok, what) => {
    if (!ok) throw new Error(`expected ${what}`);
};
globalThis.must = (value, what) => {
    if (value === undefined || value === null) throw new Error(`expected ${what}`);
    return value;
};
globalThis.walked = (person, what) => {
    if (person === undefined || person === null || person.state === undefined) throw new Error(`expected ${what}`);
    return person;
};
globalThis.tracked = (ride, what) => {
    if (ride === undefined || ride === null || ride.kind !== "tracked") throw new Error(`expected ${what}`);
    return ride;
};
globalThis.under = (path, name) => {
    for (const child of ui.children(path) ?? []) {
        const at = `${path}/${child}`;
        if (child === name) return at;
        const found = under(at, name);
        if (found !== undefined) return found;
    }
    return undefined;
};
globalThis.on_view = (col, row) => {
    const at = map.screen(col, row);
    if (!at) throw new Error(`tile ${col}, ${row} is not in sight`);
    return [at.x, at.y];
};
globalThis.look_down = async (col, row, up = 30) => {
    camera.look({ col: col + 0.5, row: row + 0.5 }, { col: col + 0.5, row: row + 0.5 + up / 3, up });
    await frames(3);
};
globalThis.click_tool = async (tool) => ui.click(`tools/${tool}/${ui.children(`tools/${tool}`)[0]}`);
globalThis.files_menu = async (item) => {
    if (ui.find(`tools/Files/${item}`) === undefined) await ui.click(`tools/Files/${ui.children("tools/Files")[0]}`);
    await until(() => ui.find(`tools/Files/${item}`) !== undefined, 120, "the files menu");
    await ui.click(`tools/Files/${item}`);
};
globalThis.info_tab = (part) => ui.children("info").find((t) => t.toLowerCase().includes(part));
globalThis.has_path = (col, row) => map.paths().some((p) => p.col === col && p.row === row);
globalThis.staff = () => people.list().filter((p) => p.staff);
globalThis.swimmers = () => people.list().filter((p) => p.state === "swimming");
// Plays a tutorial as a player following it would: Continue where it is offered, else the control the step
// waits on, the one flashing, then those it leaves usable, until the step moves on. It stops at the step
// `last`, at the end, at a step waiting on a control we lack (which offers Continue instead), or where none of
// that moves it on. `at` gives steps (from 0) their own action for what the park itself must take, such as a
// click on a ride; `shots` the steps to take a screenshot of.
globalThis.walk_tutorial = async ({ last = Infinity, shots = [], at = {} } = {}) => {
    const shown = async (key) => {
        if (ui.find(key) !== undefined) return true;
        const parts = key.split("/");
        if (parts[0] === "tools" && parts.length > 2 && ui.find(`tools/${parts[1]}`) !== undefined) {
            await click_tool(parts[1]);
            await frames(10);
        }
        return ui.find(key) !== undefined;
    };
    for (;;) {
        const s = tutorial.step();
        if (!s) return -1;
        if (shots.includes(s.index)) await screenshot(`step_${s.index + 1}`);
        if (s.index >= last || s.index + 1 >= s.count) return s.index;
        const moved = () => tutorial.step()?.index !== s.index;
        if (s.continue && s.waits.some((w) => w.key === null && w.kind !== "placed")) return s.index;
        if (s.continue) {
            await ui.click("tutorial/content/continue");
            await until(moved, 60, `step ${s.index + 1} to move on`);
            continue;
        }
        if (at[s.index]) {
            await at[s.index]();
            await until(moved, 300, `step ${s.index + 1} to move on after its action`);
            continue;
        }
        const opened = s.waits.filter((w) => w.kind === "opened").map((w) => w.key);
        const tries = [];
        for (const w of s.waits) {
            if (w.kind === "pressed") tries.push(w.key);
            if (w.kind === "closed") tries.push(`${w.key}/close`);
        }
        if (s.flashing) tries.push(s.flashing);
        for (const key of s.usable) if (key && key.includes("/") && !opened.includes(key)) tries.push(key);
        // A wait for a control to show opens the tool menu that holds it.
        for (const key of opened) if (key && !moved()) await shown(key);
        for (let pass = 0; pass < 3 && !moved(); ++pass) {
            for (const key of tries) {
                if (moved()) break;
                if (!(await shown(key))) continue;
                await ui.click(key);
                await frames(5);
            }
            if (!moved() && s.waits.some((w) => w.kind === "closed")) {
                keys.press("Escape");
                await frames(5);
            }
        }
        if (!moved()) {
            log(`tutorial: step ${s.index + 1} did not move on; it waits on ${JSON.stringify(s.waits)}`);
            return s.index;
        }
    }
};
