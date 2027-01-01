// Private-ROM browser acceptance helpers. Load only on a disposable origin.
// Expectations use the verified System 3.15 / 3000 3.01 font profiles.
export function boardChecks(wasm, model) {
    const neo = model !== "3000";
    const width = neo ? 264 : 240;
    const height = neo ? 65 : 36;
    const require = (condition, message) => {
        if (!condition) throw new Error(message);
    };
    const check = result => require(result, wasm.UTF8ToString(wasm._alpha_error()));
    check(wasm._alpha_checkpoint());
    const flash = wasm.FS.readFile("/flash");
    const font = neo ? flash : wasm.FS.readFile("/font");
    let ticks = 0;
    const ram = () => {
        const pointer = wasm._alpha_ram();
        return wasm.HEAPU8.subarray(pointer, pointer + (neo ? 0x80000 : 0x40000));
    };
    const frame = () => {
        const pointer = wasm._alpha_frame();
        return wasm.HEAPU8.subarray(pointer, pointer + width * height);
    };
    const advance = (count = 256) => {
        check(wasm._alpha_run(count));
        ticks += count;
    };
    const until = (label, predicate) => {
        const deadline = ticks + 15 * 32768;
        while (!predicate()) {
            require(ticks < deadline, `Timeout: ${label}`);
            advance();
        }
    };
    // Browser keyup dwell is released by runBrowser's RAF loop. Do not use
    // synchronous guest stepping while a browser-generated key is pending:
    // that would hold the contact artificially and trigger guest autorepeat.
    const untilBrowser = async (label, predicate) => {
        let timer, frame;
        try {
            await new Promise((resolve, reject) => {
                timer = setTimeout(() => reject(new Error(`Timeout: ${label}`)), 5000);
                const sample = () => {
                    try {
                        if (predicate()) resolve();
                        else frame = requestAnimationFrame(sample);
                    } catch (error) {
                        reject(error);
                    }
                };
                frame = requestAnimationFrame(sample);
            });
        } finally {
            clearTimeout(timer);
            cancelAnimationFrame(frame);
        }
    };
    const tap = usage => {
        wasm._alpha_key(usage, 1);
        advance(2458);
        wasm._alpha_key(usage, 0);
        advance(2458);
    };
    const glyphs = (expected, row = 0, column = 0) => {
        const pixels = frame();
        for (let i = 0; i < expected.length; ++i)
            for (let y = 0; y < (neo ? 16 : 8); ++y)
                for (let x = 0; x < (neo ? 6 : 5); ++x) {
                    const code = expected.charCodeAt(i);
                    const bit = neo
                        ? font[0x4a38e + code * 12 + Math.floor(y / 8) * 6 + x] >> (y % 8)
                        : font[code * 16 + y] >> (4 - x);
                    if (pixels[(row * (neo ? 16 : 9) + y) * width + (column + i) * 6 + x] !== (bit & 1))
                        return false;
                }
        return true;
    };
    const cursor = (x, y, mode = 12) => {
        const bytes = ram();
        return bytes[0x5c72] === 0 && bytes[0x5c73] === x &&
            bytes[0x5c74] === 0 && bytes[0x5c75] === y && bytes[0x48be] === mode;
    };
    const canvasMatches = canvas => {
        require(canvas.width === width && canvas.height === height, "Canvas geometry");
        const rgba = canvas.getContext("2d").getImageData(0, 0, width, height).data;
        const pixels = frame();
        for (let i = 0; i < pixels.length; ++i) {
            const color = pixels[i] ? [29, 46, 48, 255] : [195, 208, 166, 255];
            for (let channel = 0; channel < 4; ++channel)
                require(rgba[i * 4 + channel] === color[channel], `Canvas pixel ${i}, channel ${channel}`);
        }
    };
    return {require, ram, frame, advance, until, untilBrowser, tap, glyphs, cursor, canvasMatches};
}
