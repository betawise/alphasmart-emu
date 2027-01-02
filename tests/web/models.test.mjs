import assert from "node:assert/strict";
import {readFile} from "node:fs/promises";
import test from "node:test";

const url = text => `data:text/javascript;base64,${Buffer.from(text).toString("base64")}`;
const modelsUrl = url(await readFile(new URL("../../web/models.js", import.meta.url), "utf8"));
const {models, modelId, requestSessionLocks, sessionKeys} = await import(modelsUrl);
const cacheSource = await readFile(new URL("../../web/firmware-cache.js", import.meta.url), "utf8");
const {firmwareCache, openSessionCache} = await import(url(cacheSource.replace("./models.js", modelsUrl)));

test("public IDs preserve legacy hardware and distinguish SmallROM from model", () => {
    assert.equal(modelId("asneo"), "Neo2");
    assert.equal(modelId("asmaneo"), "Neo");
    assert.equal(modelId("asma3k"), "3000");
    assert.throws(() => modelId("unknown"));
    assert.equal(models.Neo.flashSize, 0x200000);
    assert.equal(models.Neo2.flashSize, 0x400000);
    assert.equal(models.Neo.wasmId, 2);
    assert.equal(models.Neo2.wasmId, 0);
    assert.deepEqual(models.Neo.roms, models.Neo2.roms);
    assert(!sessionKeys("Neo").some(key => key.startsWith("asneo:")));
    assert.deepEqual(sessionKeys("Neo2"),
        ["Neo2:moira-v1", "asmaneo2:moira-v1", "asmaneo2", "asneo:moira-v1", "asneo"]);
});

test("Neo2 reserves both historical lock names and releases a partial acquisition", async () => {
    const names = ["alphasmart-emu:asmaneo2", "alphasmart-emu:asneo"];
    const held = new Set();
    const locks = {
        async request(key, options, use) {
            assert.deepEqual(options, {ifAvailable: true});
            if (held.has(key)) return use(null);
            held.add(key);
            try {
                return await use({name: key});
            } finally {
                held.delete(key);
            }
        },
    };
    await requestSessionLocks(locks, "Neo2", async available => {
        assert(available);
        await Promise.resolve();
        assert.deepEqual([...held], names);
    });
    assert.equal(held.size, 0);
    for (const name of names) {
        held.add(name);
        await requestSessionLocks(locks, "Neo2", available => assert.equal(available, false));
        assert.deepEqual([...held], [name]);
        held.delete(name);
    }
});

// Exercise the cache policy without a browser or a permanent npm dependency.
// Completion is asynchronous, as IndexedDB transaction completion is.
function storage() {
    const stores = {firmware: new Map(), nvram: new Map()};
    const db = {
        close() {},
        transaction(name) {
            const transaction = {
                commit() {},
                objectStore() {
                    return Object.fromEntries(["get", "put", "delete"].map(action => [action, (...args) => {
                        const request = {};
                        queueMicrotask(() => {
                            const [value, key] = args;
                            if (action === "get") request.result = structuredClone(stores[name].get(value));
                            if (action === "put") stores[name].set(key, structuredClone(value));
                            if (action === "delete") stores[name].delete(value);
                            transaction.oncomplete();
                        });
                        return request;
                    }]));
                },
            };
            return transaction;
        },
    };
    return {
        stores,
        open() {
            const request = {result: db};
            queueMicrotask(() => request.onsuccess());
            return request;
        },
    };
}

test("migrate legacy storage without overwriting backups or crossing models", async () => {
    const previous = globalThis.indexedDB;
    const fake = storage();
    globalThis.indexedDB = fake;
    try {
        const {nvram, firmware} = fake.stores;
        const mame = {ramnv: new Uint8Array([1]), flashnv: new Uint8Array([2])};
        const moira = {ramnv: new Uint8Array([3]), flashnv: new Uint8Array([4])};
        const next = {ramnv: new Uint8Array([5]), flashnv: new Uint8Array([6])};
        nvram.set("asneo", structuredClone(mame));
        nvram.set("asneo:moira-v1", structuredClone(moira));
        firmware.set("neo", [new Uint8Array([7])]);
        const neo = await openSessionCache("Neo");
        const neo2 = await openSessionCache("Neo2");
        const classic = await openSessionCache("3000");
        assert.equal(await neo.load(), undefined);
        assert.deepEqual(await neo2.load(), moira);
        assert.equal(await classic.load(), undefined);
        await neo2.save(next);
        assert.deepEqual(nvram.get("Neo2:moira-v1"), next);
        assert.deepEqual(nvram.get("asneo"), mame);
        assert.deepEqual(nvram.get("asneo:moira-v1"), moira);
        assert.deepEqual(await neo2.load(), next);
        assert.equal(await firmwareCache("Neo", "get"), undefined);
        assert.deepEqual(await firmwareCache("Neo2", "get"), firmware.get("neo"));
        await firmwareCache("Neo2", "put", [new Uint8Array([8])]);
        assert.deepEqual(firmware.get("neo"), [new Uint8Array([7])]);
        await neo.save(next);
        await neo2.clear();
        assert.deepEqual(await neo.load(), next);
        assert.equal(await neo2.load(), undefined);
        for (const session of [neo, neo2, classic]) session.close();
    } finally {
        globalThis.indexedDB = previous;
    }
});

test("all historical session IDs fall back read-only and canonical state wins", async () => {
    const previous = globalThis.indexedDB;
    const fake = storage();
    globalThis.indexedDB = fake;
    try {
        for (const [id, profile] of Object.entries(models)) {
            const cache = await openSessionCache(id);
            for (const alias of profile.legacy) {
                for (const key of [alias, `${alias}:moira-v1`]) {
                    fake.stores.nvram.clear();
                    const legacy = {[profile.files[0]]: new Uint8Array([1, 2]),
                        [profile.files[1]]: new Uint8Array([3, 4])};
                    fake.stores.nvram.set(key, structuredClone(legacy));
                    assert.deepEqual(await cache.load(), legacy, key);
                    const canonical = {[profile.files[0]]: new Uint8Array([5, 6])};
                    await cache.save(canonical);
                    assert.deepEqual(await cache.load(), canonical);
                    assert.deepEqual(fake.stores.nvram.get(key), legacy);
                    await cache.clear();
                    assert.equal(await cache.load(), undefined);
                }
            }
            cache.close();
            for (const key of profile.firmwareLegacy) {
                fake.stores.firmware.clear();
                fake.stores.firmware.set(key, [new Uint8Array([7, 8])]);
                assert.deepEqual(await firmwareCache(id, "get"), [new Uint8Array([7, 8])]);
                await firmwareCache(id, "put", [new Uint8Array([9, 10])]);
                assert.deepEqual(await firmwareCache(id, "get"), [new Uint8Array([9, 10])]);
                assert.deepEqual(fake.stores.firmware.get(key), [new Uint8Array([7, 8])]);
                await firmwareCache(id, "delete");
                assert.equal(await firmwareCache(id, "get"), undefined);
            }
        }
    } finally {
        globalThis.indexedDB = previous;
    }
});
