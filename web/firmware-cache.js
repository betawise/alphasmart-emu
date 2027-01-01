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

export function firmwareCache(machine, action, files) {
    return browserStorage("firmware", machine === "asmaneo2" ? "neo" : machine, action, files);
}

export async function openSessionCache(machine) {
    const db = await openStorage();
    // Preserve the previous MAME session as a read-only migration backup.
    const key = `${machine}:moira-v1`;
    return {
        load: async () => await storageRequest(db, "nvram", key, "get")
            ?? await storageRequest(db, "nvram", machine, "get"),
        clear: async () => {
            await storageRequest(db, "nvram", key, "delete");
            await storageRequest(db, "nvram", machine, "delete");
        },
        save: files => storageRequest(db, "nvram", key, "put", files),
        close: () => db.close(),
    };
}
