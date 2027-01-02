import assert from "node:assert/strict";
import {readFile} from "node:fs/promises";
import test from "node:test";

const url = text => `data:text/javascript;base64,${Buffer.from(text).toString("base64")}`;
const models = await readFile(new URL("../../web/models.js", import.meta.url), "utf8");
const source = await readFile(new URL("../../web/firmware-cache.js", import.meta.url), "utf8");
const {firmwareCache, openSessionCache} = await import(url(source.replace("./models.js", url(models))));

function storage() {
    const stores = {firmware: new Map(), nvram: new Map()};
    const previous = globalThis.indexedDB;
    globalThis.indexedDB = {
        open() {
            const db = {
                close() {},
                transaction(name) {
                    const transaction = {
                        objectStore() {
                            function request(action) {
                                const result = {result: action()};
                                queueMicrotask(() => transaction.oncomplete());
                                return result;
                            }
                            return {
                                get: key => request(() => stores[name].get(key)),
                                put: (files, key) => request(() => stores[name].set(key, files)),
                                delete: key => request(() => stores[name].delete(key)),
                            };
                        },
                    };
                    return transaction;
                },
            };
            const request = {result: db};
            queueMicrotask(() => request.onsuccess());
            return request;
        },
    };
    return {stores, restore: () => { globalThis.indexedDB = previous; }};
}

test("renamed Neo sessions retain old model records until reset", async () => {
    const {stores, restore} = storage();
    try {
        const keys = ["asmaneo2:moira-v1", "asmaneo2", "asneo:moira-v1", "asneo"];
        const unrelated = {flash: new Uint8Array([1])};
        stores.nvram.set("asma3k", unrelated);
        const session = await openSessionCache("asmaneo2");
        try {
            assert.equal(await session.load(), undefined);
            // Each earlier key must win, without modifying any fallback.
            for (const key of [...keys].reverse()) {
                const files = {ramnv: new Uint8Array([stores.nvram.size])};
                stores.nvram.set(key, files);
                const before = new Map(stores.nvram);
                assert.deepEqual(await session.load(), files);
                assert.deepEqual(stores.nvram, before);
            }
            const before = new Map(stores.nvram);
            const saved = {ramnv: new Uint8Array([9])};
            await session.save(saved);
            before.set("Neo2:moira-v1", saved);
            assert.deepEqual(stores.nvram, before);
            await firmwareCache("asmaneo2", "put", [new Uint8Array([2])]);
            assert(stores.firmware.has("Neo2"));
            await session.clear();
            assert.deepEqual(stores.nvram, new Map([["asma3k", unrelated]]));
            assert(stores.firmware.has("Neo2"), "reset must preserve cached firmware");
        } finally {
            session.close();
        }
    } finally {
        restore();
    }
});

test("AS3000 storage remains separate from Neo aliases", async () => {
    const {stores, restore} = storage();
    try {
        const legacy = {nvram: new Uint8Array([3])};
        const saved = {nvram: new Uint8Array([4])};
        stores.nvram.set("asma3k", legacy);
        stores.nvram.set("asneo", {ramnv: new Uint8Array([5])});
        const session = await openSessionCache("asma3k");
        try {
            assert.deepEqual(await session.load(), legacy);
            await session.save(saved);
            assert.deepEqual(await session.load(), saved);
            assert.deepEqual(stores.nvram.get("asma3k"), legacy);
            await session.clear();
            assert.deepEqual([...stores.nvram.keys()], ["asneo"]);
        } finally {
            session.close();
        }
    } finally {
        restore();
    }
});
