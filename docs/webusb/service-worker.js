// Increment the cache version whenever a cached app file changes.
const CACHE_NAME = 'dream-pico-port-webusb-v12';
const APP_FILES = [
  './index.html',
  './application.css',
  './application.js',
  './serial.js',
  './manifest.webmanifest',
  './favicon.ico',
  './icon-192.png',
  './icon-512.png',
];
const APP_URLS = new Set(APP_FILES.map(path => new URL(path, self.registration.scope).href));
const INDEX_URL = new URL('./index.html', self.registration.scope).href;

self.addEventListener('install', event => {
  event.waitUntil(
    caches.open(CACHE_NAME).then(cache => cache.addAll(APP_FILES))
  );
});

self.addEventListener('activate', event => {
  event.waitUntil(
    caches.keys().then(keys => Promise.all(
      keys
        .filter(key => key.startsWith('dream-pico-port-webusb-') && key !== CACHE_NAME)
        .map(key => caches.delete(key))
    ))
  );
});

self.addEventListener('fetch', event => {
  if (event.request.method !== 'GET') return;

  const url = new URL(event.request.url);
  if (url.href === self.registration.scope) {
    url.href = INDEX_URL;
  }
  if (!APP_URLS.has(url.href)) return;

  event.respondWith(
    caches.open(CACHE_NAME).then(cache =>
      cache.match(url.href).then(response => response || fetch(event.request))
    )
  );
});
