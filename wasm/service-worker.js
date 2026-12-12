'use strict';

// The build script replaces this placeholder with a content-derived ID.
const BUILD_VERSION = '__BUILD_VERSION__';
const CACHE_NAME = `pvz-portable-app-${BUILD_VERSION}`;
const APP_FILES = [
    './pvz-portable.html',
    './pvz-portable.js',
    './pvz-portable.wasm',
    './manifest.webmanifest',
    './icon.png'
];
const JSZIP_URL = 'https://cdn.jsdelivr.net/npm/jszip@3/dist/jszip.min.js';
const APP_SHELL_URL = new URL('./pvz-portable.html', self.registration.scope).href;

self.addEventListener('install', event => {
    event.waitUntil((async () => {
        const cache = await caches.open(CACHE_NAME);
        try {
            // Bypass the browser HTTP cache so a deployment cannot install stale files.
            const appResponses = await Promise.all(APP_FILES.map(async path => {
                const url = new URL(path, self.registration.scope).href;
                const response = await fetch(new Request(url, { cache: 'reload' }));
                if (!response.ok) {
                    throw new Error(`Failed to cache ${url}: HTTP ${response.status}`);
                }
                return [url, response];
            }));

            // Do not activate a partial release: the previous worker/cache remains usable.
            await Promise.all(appResponses.map(([url, response]) =>
                cache.put(url, response)));

            // ZIP import/export is optional; preserve the previous cached copy if offline.
            try {
                const response = await fetch(new Request(JSZIP_URL, { cache: 'reload', mode: 'cors' }));
                if (response.ok) {
                    await cache.put(JSZIP_URL, response);
                } else {
                    throw new Error(`HTTP ${response.status}`);
                }
            } catch (error) {
                const previousJsZip = await caches.match(JSZIP_URL);
                if (previousJsZip) await cache.put(JSZIP_URL, previousJsZip);
                console.warn('Could not refresh JSZip; keeping the previous cached copy if available:', error);
            }
        } catch (error) {
            await caches.delete(CACHE_NAME);
            throw error;
        }
        // Wait for the page to offer the user an update action.
    })());
});

self.addEventListener('message', event => {
    if (event.data && event.data.type === 'SKIP_WAITING') {
        self.skipWaiting();
    }
});

self.addEventListener('activate', event => {
    event.waitUntil((async () => {
        const keys = await caches.keys();
        await Promise.all(keys.filter(key =>
            key.startsWith('pvz-portable-app-') && key !== CACHE_NAME
        ).map(key => caches.delete(key)));
        await self.clients.claim();
    })());
});


self.addEventListener('fetch', event => {
    const request = event.request;
    if (request.method !== 'GET') return;

    const url = new URL(request.url);
    const isAppFile = url.origin === self.location.origin
        && url.href.startsWith(self.registration.scope);
    const isJsZip = request.url === JSZIP_URL;
    if (!isAppFile && !isJsZip) return;

    event.respondWith((async () => {
        const cache = await caches.open(CACHE_NAME);

        // Network First for page navigations: always check for a new HTML shell.
        if (request.mode === 'navigate') {
            try {
                const response = await fetch(new Request(request, { cache: 'reload' }));
                if (response.ok) {
                    await cache.put(request, response.clone());
                }
                return response;
            } catch (error) {
                const cached = await cache.match(request)
                    || await cache.match(APP_SHELL_URL);
                if (cached) return cached;
                throw error;
            }
        }

        // Cache First for static app files and JSZip.
        const cached = await cache.match(request);
        if (cached) return cached;

        try {
            const response = await fetch(request);
            if (response.ok) await cache.put(request, response.clone());
            return response;
        } catch (error) {
            throw error;
        }
    })());
});
