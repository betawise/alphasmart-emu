import {models, modelId, sessionKeys} from "./models.js";

function openStorage() {
    return new Promise((resolve, reject) => {
        const request = indexedDB.open("betawise-alphasmart-emu", 2);
        request.onupgradeneeded = event => {
            if (event.oldVersion < 1)
                request.result.createObjectStore("firmware");
            request.result.createObjectStore("nvram");
        };
        request.onblocked = () => reject(new Error("Close other emulator tabs to upgrade storage."));
        request.onsuccess = () => {
            request.result.onversionchange = () => request.result.close();
            resolve(request.result);
        };
        request.onerror = () => reject(request.error);
    });
}

function storageRequest(db, storeName, key, action, files) {
    return new Promise((resolve, reject) => {
        const transaction = db.transaction(storeName, action === "get" ? "readonly" : "readwrite");
        transaction.onabort = () => reject(transaction.error);
        const store = transaction.objectStore(storeName);
        const request = action === "get" ? store.get(key)
            : action === "put" ? store.put(files, key) : store.delete(key);
        transaction.oncomplete = () => resolve(request.result);
        if (action !== "get")
            transaction.commit?.();
    });
}

async function browserStorage(storeName, key, action, files) {
    const db = await openStorage();
    try {
        return await storageRequest(db, storeName, key, action, files);
    } finally {
        db.close();
    }
}

export async function firmwareCache(machine, action, files) {
    const id = modelId(machine);
    const keys = [id, ...models[id].firmwareLegacy];
    if (action === "put") return browserStorage("firmware", id, action, files);
    for (const key of keys) {
        const result = await browserStorage("firmware", key, action, files);
        if (action === "get" && result != null) return result;
    }
}

export async function openSessionCache(machine) {
    const db = await openStorage();
    // Legacy IDs and MAME records are read-only migration backups.
    // In particular, old "asneo" storage belongs to Neo2, never Neo.
    const keys = sessionKeys(machine);
    return {
        load: async () => {
            for (const key of keys) {
                const result = await storageRequest(db, "nvram", key, "get");
                if (result != null) return result;
            }
        },
        clear: async () => {
            for (const key of keys) await storageRequest(db, "nvram", key, "delete");
        },
        save: files => storageRequest(db, "nvram", keys[0], "put", files),
        close: () => db.close(),
    };
}
