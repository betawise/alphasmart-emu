export async function firmwareCache(machine, action, files) {
    const key = machine === "asneo" ? "neo" : machine;
    const db = await new Promise((resolve, reject) => {
        const request = indexedDB.open("betawise-alphasmart-emu", 1);
        request.onupgradeneeded = () => request.result.createObjectStore("firmware");
        request.onsuccess = () => resolve(request.result);
        request.onerror = () => reject(request.error);
    });
    try {
        return await new Promise((resolve, reject) => {
            const transaction = db.transaction("firmware", action === "get" ? "readonly" : "readwrite");
            transaction.onabort = () => reject(transaction.error);
            const store = transaction.objectStore("firmware");
            const request = action === "get" ? store.get(key)
                : action === "put" ? store.put(files, key) : store.delete(key);
            transaction.oncomplete = () => resolve(request.result);
        });
    } finally {
        db.close();
    }
}
