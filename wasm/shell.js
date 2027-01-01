'use strict';

const SAVE_SYNC_INTERVAL_MS = 5000;
const SAVE_CLOSE_WARNING_MS = 7000;
const REPLAY_INPUT_PATH = '/tmp/pvzp-replay.dmo';
const RECORD_OUTPUT_PATH = '/tmp/pvzp-record.dmo';

const isEmbedded = new URLSearchParams(location.search).has('embed');
const baseTitle = document.title;
const collectedFiles = new Map();
let selectedReplayFile = null;
let launcherRuntimePromise = null;
let launcherSaveBusy = false;
let activeFrame = null;
let activeSession = null;
let launchSpeed = 1;
let resourcesTouched = false;
let resourceImportsInFlight = 0;

const dropZone    = document.getElementById('drop-zone');
const fileInput   = document.getElementById('file-input');
const browseFolderBtn = document.getElementById('browse-folder-btn');
const browseZipBtn = document.getElementById('browse-zip-btn');
const resourceZipInput = document.getElementById('resource-zip-input');
const fileListDiv = document.getElementById('file-list');
const loadStatus  = document.getElementById('loading-drop-zone');
const readyTitle  = document.getElementById('drop-zone-ready-title');
const readySubtitle = document.getElementById('drop-zone-ready-subtitle');
const clearResourcesBtn = document.getElementById('clear-resources-btn');
const readyActions = document.getElementById('ready-actions');
const readyZipBtn = document.getElementById('ready-zip-btn');
const readyFolderBtn = document.getElementById('ready-folder-btn');
const browseZipBtnHTML = browseZipBtn.innerHTML;
const advancedMenu = document.getElementById('advanced-menu');
const sessionError = document.getElementById('session-error');
const replayBanner = document.getElementById('replay-banner');
const replayBannerLabel = document.getElementById('replay-banner-label');
const replayClearBtn = document.getElementById('replay-clear-btn');
const replaySelectBtn = document.getElementById('replay-select-btn');
const replayFileInput = document.getElementById('replay-file-input');
const replaySpeedInput = document.getElementById('replay-speed-input');
const recordCheckbox = document.getElementById('record-checkbox');
const recordToggleLabel = document.getElementById('record-toggle-label');
const saveImportBtn = document.getElementById('save-import-btn');
const saveImportDirBtn = document.getElementById('save-import-dir-btn');
const saveExportLauncherBtn = document.getElementById('save-export-launcher-btn');
const saveClearBtn = document.getElementById('save-clear-btn');
const saveImportInput = document.getElementById('save-import-input');
const saveImportDirInput = document.getElementById('save-import-dir-input');
const canvasContainer = document.getElementById('canvas-container');
const gameToolbar = document.getElementById('game-toolbar');
const canvasHost = document.getElementById('canvas-host');
const frameLoading = document.getElementById('frame-loading');
const saveExportBtn = document.getElementById('save-export-btn');
const sessionStopBtn = document.getElementById('session-stop-btn');
const hudRecIndicator = document.getElementById('hud-rec-indicator');
const hudReplayName = document.getElementById('hud-replay-name');
const hudPauseBtn = document.getElementById('hud-pause-btn');
const hudReplaySpeed = document.getElementById('hud-replay-speed');

function speedLabel(speed) {
    return Number(speed) === 0 ? 'Max' : `${speed}×`;
}

function readSpeedInput(input) {
    if (input.value.trim() === '' || !input.validity.valid) return null;
    const value = Number(input.value);
    return Number.isFinite(value) && value >= 0 ? value : null;
}

for (const input of [replaySpeedInput, hudReplaySpeed]) {
    input.addEventListener('wheel', e => e.preventDefault(), { passive: false });
}

function formatDemoTimestamp(date) {
    const pad = n => String(n).padStart(2, '0');
    return `pvzp-${date.getFullYear()}${pad(date.getMonth() + 1)}${pad(date.getDate())}-`
        + `${pad(date.getHours())}${pad(date.getMinutes())}${pad(date.getSeconds())}.dmo`;
}

function downloadBlob(blob, filename) {
    if (window.parent !== window && typeof window.parent.downloadBlob === 'function') {
        window.parent.downloadBlob(blob, filename);
        return;
    }
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = filename;
    document.body.appendChild(a);
    a.click();
    a.remove();
    setTimeout(() => URL.revokeObjectURL(url), 10000);
}

function showSessionError(message) {
    sessionError.textContent = message || '';
    sessionError.classList.toggle('visible', Boolean(message));
}

function errorText(e) {
    if (e && e.message) return e.message;
    if (e && e.name === 'ErrnoError') return `filesystem error (errno ${e.errno})`;
    return String(e);
}

function createRuntimeState(mod) {
    return {
        mod,
        saveFsReadyPromise: null,
        syncIntervalId: null,
        syncInFlight: null,
        lastSaveSyncAt: 0,
    };
}

function instantiateRuntime(options = {}) {
    return createPvzpModule({
        ...options,
        noInitialRun: true,
        print: text => console.log(text),
        printErr: text => console.warn(text),
    }).then(mod => createRuntimeState(mod));
}

function reportSaveSyncError(err) {
    console.warn('IDBFS persist error:', err);
}

async function ensureSaveFsReady(rt) {
    if (rt.saveFsReadyPromise) return rt.saveFsReadyPromise;

    rt.saveFsReadyPromise = (async () => {
        const FS = rt.mod.FS;
        try { FS.mkdir('/saves'); } catch (e) {}
        FS.mount(rt.mod.IDBFS, {}, '/saves');

        await new Promise((resolve, reject) => FS.syncfs(true, err => {
            if (err) {
                console.warn('IDBFS initial sync error:', err);
                reject(err);
            } else {
                resolve();
            }
        }));

        rt.lastSaveSyncAt = Date.now();
    })();

    return rt.saveFsReadyPromise;
}

async function syncSaves(rt) {
    if (!rt || !rt.mod || !rt.saveFsReadyPromise) return;
    await rt.saveFsReadyPromise;
    if (!rt.mod) return;

    const prev = rt.syncInFlight ? rt.syncInFlight.catch(() => {}) : Promise.resolve();
    rt.syncInFlight = prev.then(() => {
        if (!rt.mod) return;
        return new Promise((resolve, reject) => rt.mod.FS.syncfs(false, err => {
            if (err) reject(err);
            else {
                rt.lastSaveSyncAt = Date.now();
                resolve();
            }
        }));
    });
    return rt.syncInFlight;
}

function startSaveAutosync(session) {
    stopSaveAutosync(session);
    session.syncIntervalId = window.setInterval(() => {
        void syncSaves(session).catch(reportSaveSyncError);
    }, SAVE_SYNC_INTERVAL_MS);
}

function stopSaveAutosync(session) {
    if (session.syncIntervalId !== null) {
        clearInterval(session.syncIntervalId);
        session.syncIntervalId = null;
    }
}

function resizeCanvas() {
    const canvas = document.getElementById('canvas');
    if (!canvas) return;
    const vw = canvasContainer.clientWidth;
    const vh = canvasContainer.clientHeight;
    const scale = Math.min(vw / 800, vh / 600);
    const cw = Math.floor(800 * scale);
    const ch = Math.floor(600 * scale);
    canvas.style.width = cw + 'px';
    canvas.style.height = ch + 'px';

    const pillarbox = (vw - cw) / 2;
    const letterbox = (vh - ch) / 2;
    const toolbar = document.getElementById('game-toolbar');
    toolbar.style.top = 'calc(4px + env(safe-area-inset-top))';
    if (letterbox >= 40) {
        toolbar.style.right = 'calc(8px + env(safe-area-inset-right))';
        toolbar.style.maxWidth = 'calc(100vw - 16px - env(safe-area-inset-left) - env(safe-area-inset-right))';
    } else if (pillarbox >= 120) {
        toolbar.style.right = 'calc(4px + env(safe-area-inset-right))';
        toolbar.style.maxWidth = `calc(${Math.floor(pillarbox - 8)}px - env(safe-area-inset-right))`;
    } else {
        toolbar.style.right = 'calc(4px + env(safe-area-inset-right))';
        toolbar.style.maxWidth = 'calc(100vw - 8px - env(safe-area-inset-left) - env(safe-area-inset-right))';
    }
}

function collectSaveFiles(FS, dir) {
    const results = [];
    let entries;
    try { entries = FS.readdir(dir); } catch (e) { return results; }
    for (const name of entries) {
        if (name === '.' || name === '..') continue;
        const full = dir + '/' + name;
        const stat = FS.stat(full);
        if (FS.isDir(stat.mode)) results.push(...collectSaveFiles(FS, full));
        else results.push(full);
    }
    return results;
}

async function exportSaves(rt, btn) {
    btn.disabled = true;
    const oldText = btn.textContent;
    btn.textContent = '⏳ Exporting…';
    try {
        await ensureSaveFsReady(rt);
        await syncSaves(rt);
        const FS = rt.mod.FS;

        const files = collectSaveFiles(FS, '/saves/userdata');
        if (files.length === 0) { alert('No save data found.'); return; }

        const entries = files.map(fullPath => ({
            name: fullPath.replace(/^\/saves\//, ''),
            data: FS.readFile(fullPath),
            mtime: FS.stat(fullPath).mtime.getTime(),
        }));
        const blob = await PvzpZip.write(entries);
        downloadBlob(blob, 'pvz-portable-savedata.zip');
    } catch (e) {
        console.error('Export failed:', e);
        alert('Export failed: ' + errorText(e));
    } finally {
        btn.disabled = false;
        btn.textContent = oldText;
    }
}

async function importSaves(file, btn) {
    btn.disabled = true;
    launcherSaveBusy = true;
    const oldText = btn.textContent;
    btn.textContent = '⏳ Importing…';
    try {
        const pending = [];
        for (const entry of await PvzpZip.read(file)) {
            const destPath = entry.name.startsWith('userdata/') ? entry.name : 'userdata/' + entry.name;
            pending.push({ fullPath: '/saves/' + destPath, data: await entry.bytes() });
        }

        const rt = await ensureLauncherRuntime();
        await ensureSaveFsReady(rt);
        const FS = rt.mod.FS;
        for (const { fullPath, data } of pending) {
            const parts = fullPath.split('/');
            let dir = '';
            for (let i = 1; i < parts.length - 1; i++) {
                dir += '/' + parts[i];
                try { FS.mkdir(dir); } catch (e) {}
            }

            FS.writeFile(fullPath, data);
        }

        await syncSaves(rt);
    } catch (e) {
        console.error('Import failed:', e);
        alert('Import failed: ' + errorText(e));
    } finally {
        launcherSaveBusy = false;
        btn.disabled = false;
        btn.textContent = oldText;
    }
}

function normalizeSaveImportPath(path) {
    const cleanPath = path.replace(/\\/g, '/').replace(/^\/+/, '');
    const parts = cleanPath.split('/').filter(p => p && p !== '.' && p !== '..');
    if (parts.length === 0) return '';

    const userdataIndex = parts.indexOf('userdata');
    if (userdataIndex >= 0) return parts.slice(userdataIndex + 1).join('/');
    if (parts.length > 1) return parts.slice(1).join('/');
    return parts[0];
}

async function importSaveDirectory(files, btn) {
    btn.disabled = true;
    launcherSaveBusy = true;
    const oldText = btn.textContent;
    btn.textContent = '⏳ Importing…';
    try {
        const rt = await ensureLauncherRuntime();
        await ensureSaveFsReady(rt);
        const FS = rt.mod.FS;
        for (const file of files) {
            const relativePath = normalizeSaveImportPath(file.webkitRelativePath || file.name);
            if (!relativePath) continue;

            const fullPath = '/saves/userdata/' + relativePath;
            const parts = fullPath.split('/');
            let dir = '';
            for (let i = 1; i < parts.length - 1; i++) {
                dir += '/' + parts[i];
                try { FS.mkdir(dir); } catch (e) {}
            }

            const data = new Uint8Array(await file.arrayBuffer());
            FS.writeFile(fullPath, data);
        }

        await syncSaves(rt);
    } catch (e) {
        console.error('Save folder import failed:', e);
        alert('Save folder import failed: ' + errorText(e));
    } finally {
        launcherSaveBusy = false;
        btn.disabled = false;
        btn.textContent = oldText;
    }
}

async function clearSaves(btn) {
    if (!confirm('This will permanently delete ALL save data from your browser.\nThis cannot be undone. Continue?')) return;
    btn.disabled = true;
    launcherSaveBusy = true;
    const oldText = btn.textContent;
    btn.textContent = '⏳ Clearing…';
    try {
        const rt = await ensureLauncherRuntime();
        await ensureSaveFsReady(rt);
        const FS = rt.mod.FS;
        const files = collectSaveFiles(FS, '/saves');
        for (const f of files) {
            try { FS.unlink(f); } catch (e) {}
        }
        function rmdirsRecursive(dir) {
            let entries;
            try { entries = FS.readdir(dir); } catch (e) { return; }
            for (const name of entries) {
                if (name === '.' || name === '..') continue;
                const full = dir + '/' + name;
                try {
                    const stat = FS.stat(full);
                    if (FS.isDir(stat.mode)) rmdirsRecursive(full);
                } catch (e) {}
            }
            if (dir !== '/saves') {
                try { FS.rmdir(dir); } catch (e) {}
            }
        }
        rmdirsRecursive('/saves');

        await syncSaves(rt);
        alert('All save data has been cleared.');
    } catch (e) {
        console.error('Clear failed:', e);
        alert('Clear failed: ' + errorText(e));
    } finally {
        launcherSaveBusy = false;
        btn.disabled = false;
        btn.textContent = oldText;
    }
}

function ensureLauncherRuntime() {
    if (!launcherRuntimePromise) {
        launcherRuntimePromise = instantiateRuntime().catch(err => {
            launcherRuntimePromise = null;
            throw err;
        });
    }
    return launcherRuntimePromise;
}

async function endEmbeddedSession(session) {
    if (!session || session.ended) return;
    session.ended = true;
    gameToolbar.hidden = true;
    document.title = baseTitle;
    stopSaveAutosync(session);

    if (session.mode === 'record' && session.mod) {
        try {
            const data = session.mod.FS.readFile(RECORD_OUTPUT_PATH);
            if (data.length > 0) {
                downloadBlob(new Blob([data], { type: 'application/octet-stream' }), session.recordFileName);
            }
        } catch (e) {
            console.warn('No recorded demo file to download:', e);
        }
        try { session.mod.FS.unlink(RECORD_OUTPUT_PATH); } catch (e) {}
    }

    try {
        await syncSaves(session);
    } catch (e) {
        reportSaveSyncError(e);
    }

    session.mod = null;
    if (activeSession === session) activeSession = null;
    if (isEmbedded && window.parent !== window) {
        window.parent.onEmbeddedSessionExit(session.errorMessage || null);
    }
}

async function runEmbeddedSession(payload, rt, canvas) {
    const replayFile = payload.replayFile;
    const mode = replayFile ? 'replay' : (payload.record ? 'record' : 'play');
    const session = {
        ...rt,
        mode,
        speed: Number(payload.speed),
        recordFileName: formatDemoTimestamp(new Date()),
        errorMessage: null,
        ended: false,
    };
    activeSession = session;
    session.mod.onGameExit = () => { void endEmbeddedSession(session); };
    session.mod.onGameError = msg => { session.errorMessage = String(msg); };
    session.mod.onDemoSpeedChange = speed => {
        session.speed = speed;
        if (document.activeElement !== hudReplaySpeed) {
            hudReplaySpeed.value = String(speed);
        }
    };
    session.mod.onDemoPauseChange = paused => {
        hudPauseBtn.textContent = paused ? '▶' : '⏸';
        hudPauseBtn.title = paused ? 'Resume replay (Space)' : 'Pause replay (Space)';
    };
    session.mod.onAbort = what => {
        session.errorMessage = 'Runtime aborted: ' + String(what);
        void endEmbeddedSession(session);
    };
    session.mod.onExit = status => {
        if (status && !session.errorMessage) {
            session.errorMessage = `Game exited with status ${status}.`;
        }
        void endEmbeddedSession(session);
    };

    try {
        const FS = session.mod.FS;
        const files = payload.files;
        payload.files = null;
        let processedBytes = 0;
        const totalBytes = files.reduce((sum, [, file]) => sum + file.size, 0);

        for (let i = 0; i < files.length; i++) {
            const [path, file] = files[i];
            frameLoading.textContent = 'Writing resources… '
                + (i + 1) + '/' + files.length + ', '
                + (processedBytes / 1048576).toFixed(1) + '/'
                + (totalBytes / 1048576).toFixed(1) + ' MiB';

            const data = new Uint8Array(await file.arrayBuffer());
            const parts = path.split('/');
            let dir = '/';
            for (let j = 0; j < parts.length - 1; j++) {
                dir += (dir === '/' ? '' : '/') + parts[j];
                try { FS.mkdir(dir); } catch (e) {}
            }
            FS.writeFile('/' + path, data);
            processedBytes += file.size;

            if ((i + 1) % 4 === 0) await new Promise(r => setTimeout(r, 0));
        }

        frameLoading.textContent = 'Restoring saved data…';
        await ensureSaveFsReady(session);
        if (session.ended) return;

        const args = [];
        try { FS.mkdir('/tmp'); } catch (e) {}
        if (mode === 'replay') {
            const data = new Uint8Array(await replayFile.arrayBuffer());
            FS.writeFile(REPLAY_INPUT_PATH, data);
            args.push('-play', REPLAY_INPUT_PATH, '-playspeed', String(payload.speed));
        } else if (mode === 'record') {
            try { FS.unlink(RECORD_OUTPUT_PATH); } catch (e) {}
            args.push('-record', RECORD_OUTPUT_PATH);
        }
        if (session.ended) return;

        hudRecIndicator.hidden = mode !== 'record';
        hudReplayName.hidden = mode !== 'replay';
        hudPauseBtn.hidden = mode !== 'replay';
        hudReplaySpeed.hidden = mode !== 'replay';
        saveExportBtn.hidden = mode === 'replay';
        if (mode === 'replay') {
            hudReplayName.textContent = `▶ ${replayFile.name}`;
            hudReplayName.title = replayFile.name;
            hudPauseBtn.textContent = '⏸';
            hudPauseBtn.title = 'Pause replay (Space)';
            hudReplaySpeed.value = String(payload.speed);
            sessionStopBtn.textContent = '⏹ Stop';
            sessionStopBtn.title = 'Stop replay and return to launcher';
        } else {
            sessionStopBtn.textContent = '✕ Exit';
            sessionStopBtn.title = mode === 'record' ? 'Exit and download recording' : 'Exit to launcher';
        }
        sessionStopBtn.disabled = false;
        gameToolbar.hidden = false;
        frameLoading.hidden = true;
        resizeCanvas();
        startSaveAutosync(session);
        session.mod.callMain(args);

        if (mode === 'replay' && session.mod) {
            try { session.mod.FS.unlink(REPLAY_INPUT_PATH); } catch (e) {}
        }
    } catch (e) {
        console.error('Failed to start session:', e);
        session.errorMessage = session.errorMessage || ('Failed to start: ' + errorText(e));
        await endEmbeddedSession(session);
    }
}

async function bootEmbeddedFrame() {
    document.body.classList.remove('upload-mode');
    document.body.classList.add('game-mode');
    document.getElementById('upload-screen').style.display = 'none';
    canvasContainer.style.display = 'flex';
    frameLoading.hidden = false;

    const canvas = document.createElement('canvas');
    canvas.id = 'canvas';
    canvas.width = 800;
    canvas.height = 600;
    canvas.tabIndex = 0;
    canvas.addEventListener('contextmenu', e => e.preventDefault());
    canvasHost.appendChild(canvas);

    window.addEventListener('resize', resizeCanvas);
    window.addEventListener('fullscreenchange', resizeCanvas);
    // SDL3 Emscripten only tracks modifier key events, not KeyboardEvent flags; keep browser/OS shortcuts out of replay controls.
    window.addEventListener('keydown', e => {
        if (activeSession && !activeSession.ended && activeSession.mode === 'replay' &&
            e.key !== 'Alt' && (e.ctrlKey || e.metaKey ||
                (e.altKey && e.key !== 'Enter' && e.key !== 'c' && e.key !== 'C' && e.code !== 'KeyC'))) {
            e.stopImmediatePropagation();
        }
    }, true);
    for (const type of ['keydown', 'keypress']) {
        gameToolbar.addEventListener(type, e => e.stopPropagation());
    }
    saveExportBtn.addEventListener('click', () => {
        if (!activeSession || activeSession.ended) return;
        saveExportBtn.blur();
        void exportSaves(activeSession, saveExportBtn);
    });
    hudPauseBtn.addEventListener('click', () => {
        if (!activeSession || activeSession.ended) return;
        hudPauseBtn.blur();
        activeSession.mod.ccall('PvzpToggleDemoPause', null, [], []);
    });
    hudReplaySpeed.addEventListener('keydown', e => {
        if (e.key === 'Enter') {
            hudReplaySpeed.blur();
        } else if (e.key === 'Escape') {
            e.preventDefault();
            if (activeSession) hudReplaySpeed.value = String(activeSession.speed);
            hudReplaySpeed.blur();
        }
    });
    hudReplaySpeed.addEventListener('change', () => {
        if (!activeSession || activeSession.ended) return;
        const speed = readSpeedInput(hudReplaySpeed);
        if (speed === null) {
            hudReplaySpeed.value = String(activeSession.speed);
            return;
        }
        hudReplaySpeed.blur();
        activeSession.mod.ccall('PvzpSetDemoPlaySpeed', null, ['number'], [speed]);
    });
    sessionStopBtn.addEventListener('click', () => {
        if (!activeSession || activeSession.ended) return;
        sessionStopBtn.disabled = true;
        activeSession.mod.ccall('PvzpStopSession', null, [], []);
    });
    document.addEventListener('visibilitychange', () => {
        if (document.visibilityState === 'hidden' && activeSession) {
            void syncSaves(activeSession).catch(reportSaveSyncError);
        }
    });
    window.addEventListener('pagehide', () => {
        if (activeSession) void syncSaves(activeSession).catch(reportSaveSyncError);
    });
    window.addEventListener('beforeunload', e => {
        if (!activeSession || activeSession.ended) return;
        void syncSaves(activeSession).catch(reportSaveSyncError);
        if (activeSession.mode === 'record') {
            e.preventDefault();
            e.returnValue = 'Recording is still in progress. Exit the game first to download your .dmo file.';
        } else if (Date.now() - activeSession.lastSaveSyncAt >= SAVE_CLOSE_WARNING_MS) {
            e.preventDefault();
            e.returnValue = 'Recent save data may still be syncing. Wait a moment or export saves before leaving.';
        }
    });

    try {
        const rt = await instantiateRuntime({ canvas });
        window.startEmbeddedSession = payload => runEmbeddedSession(payload, rt, canvas);
        if (window.parent !== window && typeof window.parent.onEmbeddedFrameReady === 'function') {
            window.parent.onEmbeddedFrameReady();
        }
    } catch (e) {
        console.error('Failed to initialize runtime:', e);
        if (window.parent !== window && typeof window.parent.onEmbeddedSessionExit === 'function') {
            window.parent.onEmbeddedSessionExit('Failed to initialize WebAssembly runtime: ' + errorText(e));
        }
    }
}

function normalizeResourcePath(path) {
    const cleanPath = path.replace(/\\/g, '/').replace(/^\/+/, '');
    const parts = cleanPath.split('/').filter(p => p && p !== '.' && p !== '..');
    if (parts.length === 0) return '';
    if (parts[0] === 'main.pak' || parts[0] === 'properties') return parts.join('/');
    if (parts.length > 1) return parts.slice(1).join('/');
    return parts[0];
}

async function traverseEntry(entry, basePath, target) {
    if (entry.isFile) {
        if (entry.name.toLowerCase().endsWith('.dmo')) return;
        const file = await new Promise((resolve, reject) => entry.file(resolve, reject));
        const rawPath = basePath ? basePath + '/' + entry.name : entry.name;
        const path = normalizeResourcePath(rawPath);
        if (!path) return;
        target.set(path, file);
    } else if (entry.isDirectory) {
        const dirPath = basePath ? basePath + '/' + entry.name : entry.name;
        const reader = entry.createReader();
        let batch;
        do {
            batch = await new Promise((resolve, reject) => reader.readEntries(resolve, reject));
            for (const child of batch) await traverseEntry(child, dirPath, target);
        } while (batch.length > 0);
    }
}

function handleFileList(files, target) {
    for (const f of files) {
        if (f.name.toLowerCase().endsWith('.dmo')) continue;
        const path = normalizeResourcePath(f.webkitRelativePath || f.name);
        if (!path) continue;
        target.set(path, f);
    }
}

// A single import that already forms a complete resource set replaces the previous one; partial imports merge.
function commitResources(staged) {
    if (staged.size === 0) return;
    resourcesTouched = true;
    const replace = hasAllResources(staged);
    if (replace) collectedFiles.clear();
    for (const [path, file] of staged) collectedFiles.set(path, file);
    refreshUI();
    void PvzpResourceCache.save(staged, { replace, complete: hasAllResources(collectedFiles) });
}

function setImportBusy(busy) {
    resourceImportsInFlight += busy ? 1 : -1;
    const active = resourceImportsInFlight > 0;
    browseZipBtn.disabled = active;
    browseZipBtn.innerHTML = active ? '⏳ Importing…' : browseZipBtnHTML;
    readyZipBtn.textContent = active ? '⏳ Importing…' : 'Import Resource ZIP';
    for (const btn of [readyZipBtn, readyFolderBtn, clearResourcesBtn]) btn.disabled = active;
}

async function importResourceZip(file) {
    setImportBusy(true);
    try {
        const staged = new Map();
        for (const entry of await PvzpZip.read(file)) {
            if (entry.name.toLowerCase().endsWith('.dmo')) continue;
            const destPath = normalizeResourcePath(entry.name);
            if (!destPath) continue;
            staged.set(destPath, await entry.blob());
        }
        commitResources(staged);
    } catch (e) {
        console.error('Resource ZIP import failed:', e);
        alert('Resource ZIP import failed: ' + errorText(e));
    } finally {
        setImportBusy(false);
    }
}

function setSelectedReplay(file) {
    selectedReplayFile = file;
    if (file) recordCheckbox.checked = false;
    recordCheckbox.disabled = Boolean(file);
    recordToggleLabel.classList.toggle('disabled', Boolean(file));
    replayBanner.classList.toggle('visible', Boolean(file));
    const speed = file ? readSpeedInput(replaySpeedInput) : null;
    replayBannerLabel.textContent = file ? `▶ ${file.name} (${speed === null ? 'invalid speed' : speedLabel(speed)})` : '';
    replayBannerLabel.title = file ? file.name : '';
    refreshUI();
}

function hasAllResources(files) {
    if (!files.has('main.pak')) return false;
    for (const key of files.keys()) {
        if (key.startsWith('properties/')) return true;
    }
    return false;
}

async function restoreCachedResources() {
    const cached = await PvzpResourceCache.load();
    if (!cached || resourcesTouched) return;
    if (!hasAllResources(cached)) {
        void PvzpResourceCache.clear();
        return;
    }
    for (const [path, file] of cached) collectedFiles.set(path, file);
    refreshUI();
}

function refreshUI() {
    const hasPak = collectedFiles.has('main.pak');
    let hasProperties = false;
    for (const key of collectedFiles.keys()) {
        if (key.startsWith('properties/')) { hasProperties = true; break; }
    }

    const allReady = hasPak && hasProperties;
    const hasAny = collectedFiles.size > 0;
    readyActions.hidden = !allReady;

    fileListDiv.innerHTML = '';
    if (hasAny) {
        const show = (label, ok) => {
            const d = document.createElement('div');
            d.textContent = (ok ? '✓ ' : '✗ ') + label;
            d.className = ok ? 'ok' : 'missing';
            fileListDiv.appendChild(d);
        };
        show('main.pak', hasPak);
        show('properties/', hasProperties);
    }
    fileListDiv.classList.toggle('has-items', hasAny);

    if (selectedReplayFile) {
        readyTitle.textContent = '▶ Start Replay';
        readySubtitle.textContent = 'Click here to play the selected .dmo recording.';
    } else if (recordCheckbox.checked) {
        readyTitle.textContent = '▶ Start Game (Recording)';
        readySubtitle.textContent = 'Your session will be saved as a .dmo download on exit.';
    } else {
        readyTitle.textContent = '▶ Start Game';
        readySubtitle.textContent = 'Resources loaded successfully. Click here to launch!';
    }

    dropZone.classList.toggle('ready', allReady);
    if (allReady) {
        dropZone.setAttribute('tabindex', '0');
        dropZone.setAttribute('role', 'button');
        dropZone.setAttribute('aria-label', readyTitle.textContent);
    } else {
        dropZone.removeAttribute('tabindex');
        dropZone.removeAttribute('role');
        dropZone.removeAttribute('aria-label');
    }
}

function setLauncherBusy(busy) {
    dropZone.classList.toggle('loading', busy);
    dropZone.style.pointerEvents = busy ? 'none' : '';
    readyActions.style.pointerEvents = busy ? 'none' : '';
    advancedMenu.style.pointerEvents = busy ? 'none' : '';
    loadStatus.style.display = busy ? 'block' : 'none';
    loadStatus.classList.remove('has-error');
    if (busy) loadStatus.textContent = 'Preparing WebAssembly runtime…';
}

async function startGame() {
    if (activeFrame || launcherSaveBusy || resourceImportsInFlight > 0 || dropZone.classList.contains('loading') || !dropZone.classList.contains('ready')) return;
    if (selectedReplayFile) {
        const speed = readSpeedInput(replaySpeedInput);
        if (speed === null) {
            advancedMenu.open = true;
            replaySpeedInput.reportValidity();
            replaySpeedInput.focus();
            return;
        }
        launchSpeed = speed;
    }
    showSessionError('');
    setLauncherBusy(true);
    if (window.matchMedia('(pointer: coarse)').matches && !document.fullscreenElement && document.documentElement.requestFullscreen)
        document.documentElement.requestFullscreen().catch(() => {});

    if (launcherRuntimePromise) {
        const rt = await launcherRuntimePromise.catch(() => null);
        launcherRuntimePromise = null;
        if (rt) await syncSaves(rt).catch(reportSaveSyncError);
    }

    document.body.classList.remove('upload-mode');
    document.body.classList.add('game-mode');
    document.getElementById('upload-screen').style.display = 'none';
    canvasContainer.style.display = 'flex';

    const frame = document.createElement('iframe');
    frame.id = 'game-frame';
    frame.allow = 'autoplay; fullscreen';
    frame.src = '?embed=1';
    activeFrame = frame;
    canvasContainer.appendChild(frame);
}

window.onEmbeddedFrameReady = function() {
    if (!activeFrame) return;
    const win = activeFrame.contentWindow;
    if (!win || typeof win.startEmbeddedSession !== 'function') return;
    win.startEmbeddedSession({
        files: Array.from(collectedFiles.entries()),
        replayFile: selectedReplayFile,
        record: recordCheckbox.checked,
        speed: launchSpeed,
    });
};

window.onEmbeddedSessionExit = function(errorMessage) {
    if (activeFrame) {
        activeFrame.src = 'about:blank';
        activeFrame.remove();
        activeFrame = null;
    }
    if (document.fullscreenElement) document.exitFullscreen().catch(() => {});
    canvasContainer.style.display = 'none';
    document.getElementById('upload-screen').style.display = '';
    document.body.classList.remove('game-mode');
    document.body.classList.add('upload-mode');
    setLauncherBusy(false);
    showSessionError(errorMessage);
    refreshUI();
};

function bootLauncher() {
    document.addEventListener('fullscreenchange', () => {
        if (!window.matchMedia('(pointer: coarse)').matches || !screen.orientation) return;
        if (document.fullscreenElement)
            screen.orientation.lock?.('landscape')?.catch(() => {});
        else
            screen.orientation.unlock?.();
    });
    dropZone.addEventListener('dragover', e => { e.preventDefault(); dropZone.classList.add('dragover'); });
    dropZone.addEventListener('dragleave', () => dropZone.classList.remove('dragover'));
    dropZone.addEventListener('drop', async e => {
        e.preventDefault();
        dropZone.classList.remove('dragover');
        const items = e.dataTransfer.items;
        if (!items) return;
        const entries = [];
        for (const item of items) {
            const entry = item.webkitGetAsEntry ? item.webkitGetAsEntry() : null;
            if (entry) entries.push(entry);
        }
        setImportBusy(true);
        const staged = new Map();
        try {
            for (const entry of entries) {
                if (entry.isFile && entry.name && entry.name.toLowerCase().endsWith('.dmo')) {
                    setSelectedReplay(await new Promise((resolve, reject) => entry.file(resolve, reject)));
                    continue;
                }
                if (entry.isFile && entry.name && entry.name.toLowerCase().endsWith('.zip')) {
                    const file = await new Promise((resolve, reject) => entry.file(resolve, reject));
                    await importResourceZip(file);
                    continue;
                }
                await traverseEntry(entry, '', staged);
            }
            commitResources(staged);
        } catch (err) {
            console.error('Drop import failed:', err);
            alert('Drop import failed: ' + errorText(err));
        } finally {
            setImportBusy(false);
        }
    });
    browseFolderBtn.addEventListener('click', () => fileInput.click());
    readyFolderBtn.addEventListener('click', () => fileInput.click());
    fileInput.addEventListener('change', () => {
        const staged = new Map();
        handleFileList(fileInput.files, staged);
        commitResources(staged);
        fileInput.value = '';
    });
    browseZipBtn.addEventListener('click', () => resourceZipInput.click());
    readyZipBtn.addEventListener('click', () => resourceZipInput.click());
    resourceZipInput.addEventListener('change', async () => {
        const file = resourceZipInput.files && resourceZipInput.files[0];
        if (!file) return;
        await importResourceZip(file);
        resourceZipInput.value = '';
    });

    dropZone.addEventListener('click', startGame);
    dropZone.addEventListener('keydown', e => {
        if (e.target !== dropZone) return;
        if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); startGame(); }
    });
    clearResourcesBtn.addEventListener('click', () => {
        if (resourceImportsInFlight > 0) return;
        resourcesTouched = true;
        collectedFiles.clear();
        refreshUI();
        void PvzpResourceCache.clear();
    });

    replaySelectBtn.addEventListener('click', () => replayFileInput.click());
    replayFileInput.addEventListener('change', () => {
        const file = replayFileInput.files && replayFileInput.files[0];
        if (file) setSelectedReplay(file);
        replayFileInput.value = '';
    });
    replayClearBtn.addEventListener('click', e => {
        e.stopPropagation();
        setSelectedReplay(null);
    });
    replaySpeedInput.addEventListener('input', () => {
        const speed = readSpeedInput(replaySpeedInput);
        if (selectedReplayFile) {
            replayBannerLabel.textContent = `▶ ${selectedReplayFile.name} (${speed === null ? 'invalid speed' : speedLabel(speed)})`;
        }
    });
    recordCheckbox.addEventListener('change', () => {
        if (recordCheckbox.checked && selectedReplayFile) setSelectedReplay(null);
        else refreshUI();
    });

    saveExportLauncherBtn.addEventListener('click', async () => {
        try {
            const rt = await ensureLauncherRuntime();
            await exportSaves(rt, saveExportLauncherBtn);
        } catch (e) {
            console.error('Export failed:', e);
            alert('Export failed: ' + errorText(e));
        }
    });
    saveImportBtn.addEventListener('click', () => saveImportInput.click());
    saveImportInput.addEventListener('change', e => {
        const file = e.target.files[0];
        if (file) void importSaves(file, saveImportBtn);
        e.target.value = '';
    });
    saveImportDirBtn.addEventListener('click', () => saveImportDirInput.click());
    saveImportDirInput.addEventListener('change', async e => {
        const files = e.target.files;
        if (files && files.length > 0) await importSaveDirectory(files, saveImportDirBtn);
        e.target.value = '';
    });
    saveClearBtn.addEventListener('click', () => { void clearSaves(saveClearBtn); });

    if ('serviceWorker' in navigator) {
        navigator.serviceWorker.register('sw.js', { updateViaCache: 'none' })
            .catch(err => console.warn('Service worker registration failed:', err));
    }
    void restoreCachedResources();
}

if (isEmbedded) {
    void bootEmbeddedFrame();
} else {
    bootLauncher();
}
