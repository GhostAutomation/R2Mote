// R2Mote Offline Convention Hall Service Worker
// - App Shell (`r2mote-shell-v1`): Stale-While-Revalidate so laptop/Android browsers load
//   instantly inside Wi-Fi-starved convention halls.
// - Firmware Artifacts (`r2mote-firmware-v1`): Cache-First for `.bin` releases & ELRS presets,
//   while NEVER caching live Maintenance Mode HTTP calls (`10.0.0.1` / `.local` / `/api/*` / `/update`).

const SHELL_CACHE = 'r2mote-shell-v1';
const FIRMWARE_CACHE = 'r2mote-firmware-v1';

const PRECACHE_URLS = [
  './',
  './index.html',
  './manifest.webmanifest',
  './icons/icon.svg',
  './icons/icon-maskable.svg',
  './elrs/manifest.json',
];

self.addEventListener('install', (event) => {
  event.waitUntil(
    caches
      .open(SHELL_CACHE)
      .then((cache) => cache.addAll(PRECACHE_URLS))
      .then(() => self.skipWaiting())
  );
});

self.addEventListener('activate', (event) => {
  event.waitUntil(
    caches
      .keys()
      .then((keys) =>
        Promise.all(
          keys
            .filter((k) => k !== SHELL_CACHE && k !== FIRMWARE_CACHE)
            .map((k) => caches.delete(k))
        )
      )
      .then(() => self.clients.claim())
  );
});

function isLiveDeviceEndpoint(url) {
  const host = url.hostname.toLowerCase();
  if (
    host === '10.0.0.1' ||
    host.endsWith('.local') ||
    /^192\.168\./.test(host) ||
    /^172\.(1[6-9]|2\d|3[0-1])\./.test(host)
  ) {
    return true;
  }
  return url.pathname.startsWith('/api/') || url.pathname === '/update';
}

self.addEventListener('fetch', (event) => {
  const req = event.request;
  if (req.method !== 'GET') return;

  const url = new URL(req.url);
  if (isLiveDeviceEndpoint(url)) {
    return; // Always go direct to live R2Mote Maintenance Mode board
  }

  // Binary firmware images (.bin): Cache-First with network fallback
  if (url.pathname.endsWith('.bin')) {
    event.respondWith(
      caches.open(FIRMWARE_CACHE).then(async (cache) => {
        const hit = await cache.match(req);
        if (hit) return hit;
        const net = await fetch(req);
        if (net && net.ok) {
          cache.put(req, net.clone());
        }
        return net;
      })
    );
    return;
  }

  // Same-origin App Shell: Stale-While-Revalidate
  if (url.origin === self.location.origin) {
    event.respondWith(
      caches.open(SHELL_CACHE).then(async (cache) => {
        const cached = await cache.match(req);
        const networkPromise = fetch(req)
          .then((res) => {
            if (res && res.ok) {
              cache.put(req, res.clone());
            }
            return res;
          })
          .catch(() => cached);

        return cached || networkPromise;
      })
    );
  }
});
