'use strict';
globalThis.PvzpResourceCache = (() => {
    const DIR_NAME = 'pvz-portable-resources';
    const COMPLETE_MARKER = '.complete';
    let writeQueue = Promise.resolve();
    let cachedFiles = new Map();
    let persistRequested = false;

    function supported() {
        return typeof navigator !== 'undefined' && !!navigator.storage &&
            typeof navigator.storage.getDirectory === 'function' &&
            typeof FileSystemFileHandle !== 'undefined' &&
            typeof FileSystemFileHandle.prototype.createWritable === 'function' &&
            typeof FileSystemDirectoryHandle !== 'undefined' &&
            typeof FileSystemDirectoryHandle.prototype.entries === 'function';
    }

    function enqueue(fn, label) {
        const task = writeQueue.then(fn);
        writeQueue = task.catch(() => {});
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

    async function removeMarker(root) {
        try {
            await (await root.getDirectoryHandle(DIR_NAME)).removeEntry(COMPLETE_MARKER);
        } catch (e) {
            if (!isMissing(e)) throw e;
        }
    }

    async function writeBlob(dir, name, blob) {
        const handle = await dir.getFileHandle(name, { create: true });
        await blob.stream().pipeTo(await handle.createWritable());
    }

    async function writeEntry(base, path, blob, isNew) {
        const parts = path.split('/');
        let dir = base;
        for (let i = 0; i < parts.length - 1; i++)
            dir = await dir.getDirectoryHandle(parts[i], { create: true });
        try {
            await writeBlob(dir, parts[parts.length - 1], blob);
        } catch (e) {
            // getFileHandle(..., { create: true }) creates an empty entry before the write commits.
            if (isNew) await dir.removeEntry(parts[parts.length - 1]).catch(() => {});
            throw e;
        }
    }

    async function writeFiles(files) {
        const root = await navigator.storage.getDirectory();
        const pending = [];
        let preserved = 0;
        for (const item of files) {
            if (cachedFiles.get(item[0]) === item[1]) preserved++;
            else pending.push(item);
        }
        if (pending.length === 0) return;

        if (preserved === 0) {
            await removeDir(root);
            cachedFiles.clear();
        }
        const base = await root.getDirectoryHandle(DIR_NAME, { create: true });
        // Entries still backed by cached File snapshots must keep their OPFS files intact: deleting or
        // overwriting a file invalidates snapshots already handed out by getFile(). Pure additions commit
        // atomically per file, so only overwrites of existing paths need the marker cleared up front.
        const overwrites = new Set(pending.map(([path]) => path).filter(path => cachedFiles.has(path)));
        if (overwrites.size > 0) await removeMarker(root);
        try {
            for (const [path, blob] of pending) await writeEntry(base, path, blob, !overwrites.has(path));
            await writeBlob(base, COMPLETE_MARKER, new Blob([]));
            for (const [path, blob] of pending) cachedFiles.set(path, blob);
        } catch (e) {
            if (preserved === 0) {
                cachedFiles.clear();
                await removeDir(root);
            }
            throw e;
        }
        if (!persistRequested) {
            persistRequested = true;
            navigator.storage.persisted?.()?.then(p => p || navigator.storage.persist?.()).catch(() => {});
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
        try {
            await walk(base, '');
        } catch (e) {
            if (isMissing(e)) await removeDir(root);
            throw e;
        }
        cachedFiles = new Map(files);
        return files.size > 0 ? files : null;
    }

    function save(files) {
        if (!supported()) return Promise.resolve(null);
        return enqueue(() => writeFiles(files), 'Resource cache write failed');
    }

    function clear() {
        if (!supported()) return Promise.resolve(null);
        return enqueue(async () => {
            cachedFiles.clear();
            const root = await navigator.storage.getDirectory();
            await removeMarker(root).catch(() => {});
            await removeDir(root);
        }, 'Resource cache clear failed');
    }

    function load() {
        if (!supported()) return Promise.resolve(null);
        return enqueue(readFiles, 'Resource cache read failed');
    }

    return { save, load, clear };
})();
