// SPDX-License-Identifier: GPL-3.0-or-later
// node check-web.cjs build/web/alphasmartweb.js Neo|Neo2|3000 /private/firmware [startup.os3kapp] [--printer]
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const {performance} = require("node:perf_hooks");

async function main() {
    const [binary, selected, folder, ...options] = process.argv.slice(2);
    const startupApplet = options.find(option => option !== "--printer");
    const model = ({neo: "Neo2", as3000: "3000"})[selected] || selected;
    assert(["Neo", "Neo2", "3000"].includes(model));
    const classic = model === "3000";
    const modelNumber = {Neo2: 0, "3000": 1, Neo: 2}[model];
    const begin = performance.now();
    const wasm = await require(path.resolve(binary))();
    const initialized = performance.now();
    for (const [destination, name] of [
        ["/small", classic ? "smallos3krom.os3kos" : "smallos3kneorom.os3kos"],
        ["/system", classic ? "os3krom.os3kos" : "os3kneorom.os3kos"],
        ["/applets", "alphawordplus.os3kapp"],
        ...(classic ? [["/font", "ks0066_f05.bin"]] : []),
    ]) {
        let source = path.join(folder, name);
        if (!classic && name === "smallos3kneorom.os3kos" && !fs.existsSync(source))
            source = path.join(folder, "smallos3kneorom-2005.os3kos");
        if (name === "ks0066_f05.bin" && !fs.existsSync(source))
            source = path.join(folder, "../ks0066", name);
        wasm.FS.writeFile(destination, fs.readFileSync(source));
    }
    const check = result => assert(result, wasm.UTF8ToString(wasm._alpha_error()));
    check(wasm._alpha_start(modelNumber, 0, 0));
    let ticks = 0;
    function advance(count = 256) {
        check(wasm._alpha_run(count));
        ticks += count;
    }
    function ram() {
        const pointer = wasm._alpha_ram();
        return wasm.HEAPU8.subarray(pointer, pointer + (classic ? 0x40000 : 0x80000));
    }
    function until(label, predicate) {
        const deadline = ticks + 32768 * 15;
        while (!predicate()) {
            assert(ticks < deadline, label);
            advance();
        }
    }
    function tap(usage) {
        for (const down of [1, 0]) {
            wasm._alpha_key(usage, down);
            for (let i = 0; i < 16; ++i) advance();
        }
    }
    // Neo firmware exposes cursor geometry; AS3000 exposes LCD character glyphs.
    const cursor = (x, y, mode = 12) => {
        const bytes = ram();
        return bytes[0x5c73] === x && bytes[0x5c75] === y && bytes[0x48be] === mode;
    };
    if (!classic) {
        until("battery prompt", () => cursor(138, 48));
        tap(28);
        until("restart prompt", () => cursor(210, 48));
    } else {
        // The battery dialog is detected by its independently specified glyphs.
        const font = wasm.FS.readFile("/font");
        function text(expected, row = 3) {
            const pointer = wasm._alpha_frame();
            const pixels = wasm.HEAPU8.subarray(pointer, pointer + 240 * 36);
            for (let column = 0; column < expected.length; ++column)
                for (let y = 0; y < 8; ++y)
                    for (let x = 0; x < 5; ++x)
                        if (pixels[(row * 9 + y) * 240 + column * 6 + x] !==
                            ((font[expected.charCodeAt(column) * 16 + y] >> (4-x)) & 1))
                            return false;
            return true;
        }
        until("battery prompt", () => text("(Y for "));
        tap(28);
        until("restart prompt", () => text("Press the enter ke"));
    }
    tap(40);
    const document = classic ? 0x4758 : 0x1529c;
    until("blank editor", () => {
        if (ram()[document] !== 0xa7) return false;
        if (!classic) return cursor(0, 0, 15);
        const pointer = wasm._alpha_frame();
        return wasm.HEAPU8.subarray(pointer, pointer + 240 * 36).reduce((a, b) => a + b, 0) === 40;
    });
    if (!classic) {
        const revision = wasm.FS.readFile("/small")[0x414];
        const ceiling = model === "Neo" ? (revision ? 0x600000 : 0x5f0000) : 0x800000;
        assert.equal(Buffer.from(ram()).readUInt32BE(0xe8e), ceiling);
    }
    tap(4);
    until("typed letter", () => ram()[document] === 97);
    if (options.includes("--printer")) {
        assert(!classic, "USB printing requires Neo or Neo2");
        tap(5);
        until("two-letter print fixture", () => cursor(12, 0, 15) &&
            ram()[document] === 97 && ram()[document + 1] === 98 && ram()[document + 2] === 0xa7);
        const job = Buffer.from("\x1bE\x1b&k3G\x1b&s0C\x1b&a08L\x1b&a70M\x1b&l05E\x1b&l3D" +
            "\x1b(12Uab\r\x1b&l0H\x1bE", "ascii");
        assert.equal(wasm._alpha_printer_size(), 0);
        check(wasm._alpha_attach_printer(1));
        tap(66);
        until("USB print job", () => wasm._alpha_printer_size() >= job.length && cursor(12, 0, 15));
        check(wasm._alpha_attach_printer(0));
        const data = wasm._alpha_printer_data();
        assert.deepEqual(Buffer.from(wasm.HEAPU8.subarray(data, data + wasm._alpha_printer_size())), job);
        tap(42);
        until("return to single letter", () => cursor(6, 0, 15) && ram()[document + 1] === 0xa7);
        console.log(`${model} WASM USB PCL job passed`);
    }
    if (classic) {
        assert.equal(wasm._alpha_attach_printer(1), 0);
        assert.equal(wasm._alpha_printer_size(), 0);
    }
    check(wasm._alpha_checkpoint());
    const beforeRestart = wasm.FS.readFile("/flash");
    wasm.FS.unlink("/applets");
    if (startupApplet)
        wasm.FS.writeFile("/applets", fs.readFileSync(startupApplet));
    check(wasm._alpha_start(modelNumber, 1, 0));
    const reopenStart = ticks;
    until("saved document", () => ticks > reopenStart + 32768 && ram()[document] === 97);
    check(wasm._alpha_checkpoint());
    const afterRestart = wasm.FS.readFile("/flash");
    if (startupApplet) {
        const source = fs.readFileSync(startupApplet);
        const expected = Buffer.alloc((source.length + 3) & ~3, 255);
        source.copy(expected);
        expected.writeUInt32BE(expected.length, 4);
        assert(Buffer.from(afterRestart).includes(expected),
            "startup applet missing after saved-session install");
        const beforeDuplicate = wasm.FS.readFile("/ram");
        // Compare two identical cold starts: Neo reloads its vector table
        // from flash before either start attempts applet installation.
        wasm.FS.unlink("/applets");
        check(wasm._alpha_start(modelNumber, 1, 0));
        check(wasm._alpha_checkpoint());
        const withoutDuplicate = wasm.FS.readFile("/ram");
        wasm.FS.writeFile("/ram", beforeDuplicate);
        wasm.FS.writeFile("/flash", afterRestart);
        wasm.FS.writeFile("/applets", source);
        check(wasm._alpha_start(modelNumber, 1, 0));
        check(wasm._alpha_checkpoint());
        assert.deepEqual(wasm.FS.readFile("/flash"), afterRestart,
            "duplicate startup applet changed flash");
        assert.deepEqual(wasm.FS.readFile("/ram"), withoutDuplicate,
            "duplicate startup applet changed RAM");
    } else {
        assert.deepEqual(afterRestart, beforeRestart);
    }
    assert.equal(afterRestart.length, {Neo: 0x200000, Neo2: 0x400000, "3000": 0x100000}[model]);
    assert.equal(wasm._alpha_start(-1, 1, 0), 0);
    assert.equal(wasm._alpha_start(3, 1, 0), 0);
    if (!classic)
        assert.equal(wasm._alpha_start(model === "Neo" ? 0 : 2, 1, 0), 0);
    const benchmarkStart = performance.now();
    for (let i = 0; i < 30 * 128; ++i) advance();
    const benchmarkMs = performance.now() - benchmarkStart;
    const wrong = wasm.FS.readFile("/ram").slice(1);
    wasm.FS.writeFile("/ram", wrong);
    assert.equal(wasm._alpha_start(modelNumber, 1, 0), 0);
    const seconds = ticks / 32768;
    console.log(JSON.stringify({model, initializedMs: initialized - begin,
        wallMs: performance.now() - initialized, guestSeconds: seconds,
        idleGuestSeconds: 30, idleWallMs: benchmarkMs,
        heapBytes: wasm.HEAPU8.length, status: "passed"}));
}
main().catch(error => { console.error(error); process.exitCode = 1; });
