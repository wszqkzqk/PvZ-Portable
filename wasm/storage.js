'use strict';
globalThis.PvzpResourceCache = (() => {
    const DIR_NAME = 'pvz-portable-resources';
    const COMPLETE_MARKER = '.complete';
    let queue = Promise.resolve();
    let persistRequested = false;

    function supported() {
        return typeof globalThis.navigator?.storage?.getDirectory === 'function' &&
            typeof globalThis.FileSystemFileHandle?.prototype?.createWritable === 'function' &&
            typeof globalThis.FileSystemDirectoryHandle?.prototype?.entries === 'function';
    }

    function enqueue(fn, label) {
        if (!supported()) return Promise.resolve(null);
        const task = queue.then(fn);
        queue = task.catch(() => {});
        return task.catch(e => {
            console.warn(`${label}:`, e);
            return null;
        });
    }

    function isMissing(e) {
        return !!e && (e.name === 'NotFoundError' || e.name === 'TypeMismatchError');
    }

    async function removeDir(root) {
        try {
            await root.removeEntry(DIR_NAME, { recursive: true });
        } catch (e) {
            if (!isMissing(e)) throw e;
        }
    }

    async function removeMarker(base) {
        try {
            await base.removeEntry(COMPLETE_MARKER);
        } catch (e) {
            if (!isMissing(e)) throw e;
        }
    }

    async function writeBlob(dir, name, blob) {
        const handle = await dir.getFileHandle(name, { create: true });
        await blob.stream().pipeTo(await handle.createWritable());
    }

    async function writeEntry(base, path, blob) {
        const parts = path.split('/');
        let dir = base;
        for (let i = 0; i < parts.length - 1; i++)
            dir = await dir.getDirectoryHandle(parts[i], { create: true });
        await writeBlob(dir, parts[parts.length - 1], blob);
    }

    // Callers only pass freshly imported files; OPFS-backed File snapshots from load() are never in `files`
    // (a replace drops them all first), so their backing entries are never deleted or overwritten here.
    async function writeFiles(files, replace, complete) {
        const root = await navigator.storage.getDirectory();
        if (replace) await removeDir(root);
        const base = await root.getDirectoryHandle(DIR_NAME, { create: true });
        await removeMarker(base);
        try {
            for (const [path, blob] of files) await writeEntry(base, path, blob);
            if (complete) await writeBlob(base, COMPLETE_MARKER, new Blob([]));
        } catch (e) {
            if (replace) await removeDir(root);
            throw e;
        }
        if (!persistRequested) {
            persistRequested = true;
            navigator.storage.persist?.().catch(() => {});
        }
    }

    async function readFiles() {
        const root = await navigator.storage.getDirectory();
        let base;
        try {
            base = await root.getDirectoryHandle(DIR_NAME);
            await base.getFileHandle(COMPLETE_MARKER);
        } catch (e) {
            if (!isMissing(e)) throw e;
            await removeDir(root);
            return null;
        }
        const files = new Map();
        const walk = async (dir, prefix) => {
            for await (const [name, handle] of dir.entries()) {
                if (!prefix && name === COMPLETE_MARKER) continue;
                const path = prefix ? `${prefix}/${name}` : name;
                if (handle.kind === 'directory') await walk(handle, path);
                else files.set(path, await handle.getFile());
            }
        };
        await walk(base, '');
        return files.size > 0 ? files : null;
    }

    function save(files, { replace, complete }) {
        return enqueue(() => writeFiles(files, replace, complete), 'Resource cache write failed');
    }

    function clear() {
        return enqueue(async () => {
            const root = await navigator.storage.getDirectory();
            const base = await root.getDirectoryHandle(DIR_NAME).catch(() => null);
            if (base) await removeMarker(base).catch(() => {});
            await removeDir(root);
        }, 'Resource cache clear failed');
    }

    function load() {
        return enqueue(readFiles, 'Resource cache read failed');
    }

    return { save, load, clear };
})();
