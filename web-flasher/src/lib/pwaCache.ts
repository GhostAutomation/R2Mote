// Browser Download Helpers & Offline Convention PWA Cache Controller

export function triggerBrowserDownload(
  content: Uint8Array | string,
  filename: string,
  mimeType = 'application/octet-stream'
): void {
  const blob =
    typeof content === 'string'
      ? new Blob([content], { type: mimeType })
      : new Blob([new Uint8Array(content)], { type: mimeType });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = filename;
  document.body.appendChild(a);
  a.click();
  document.body.removeChild(a);
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

export async function readBrowserFileBytes(file: File): Promise<Uint8Array> {
  const buf = await file.arrayBuffer();
  return new Uint8Array(buf);
}

export interface FirmwareCacheStatus {
  supported: boolean;
  swActive: boolean;
  cachedUrls: string[];
}

export const FIRMWARE_CACHE_NAME = 'r2mote-firmware-v1';

export async function getOfflineFirmwareCacheStatus(): Promise<FirmwareCacheStatus> {
  if (typeof window === 'undefined' || !('caches' in window)) {
    return { supported: false, swActive: false, cachedUrls: [] };
  }
  const swActive = Boolean(navigator.serviceWorker?.controller);
  const cache = await caches.open(FIRMWARE_CACHE_NAME);
  const keys = await cache.keys();
  return {
    supported: true,
    swActive,
    cachedUrls: keys.map((req) => req.url),
  };
}

export async function cacheUrlsForConventionOffline(urls: string[]): Promise<{
  cached: number;
  failed: string[];
}> {
  if (typeof window === 'undefined' || !('caches' in window)) {
    return { cached: 0, failed: urls };
  }
  const cache = await caches.open(FIRMWARE_CACHE_NAME);
  let cached = 0;
  const failed: string[] = [];

  await Promise.all(
    urls.map(async (url) => {
      try {
        const res = await fetch(url, { mode: 'cors' });
        if (!res.ok) throw new Error(`HTTP ${res.status}`);
        await cache.put(url, res);
        cached++;
      } catch {
        failed.push(url);
      }
    })
  );

  return { cached, failed };
}

export async function clearOfflineFirmwareCache(): Promise<void> {
  if (typeof window !== 'undefined' && 'caches' in window) {
    await caches.delete(FIRMWARE_CACHE_NAME);
  }
}
