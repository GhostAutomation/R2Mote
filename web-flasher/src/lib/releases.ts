// GitHub Releases Manifest Resolver, Offline Bundle Override, & Multi-Offset Flash Plan Builder
// Grounded in ADR 0003 & firmware/docs/protocol-and-nvs.md Section 1

import {
  type BoardRole,
  FLASH_OFFSETS,
  type FlashSizeMb,
  type R2MoteConfig,
} from '../types/r2mote';
import { synthesizeNvsPartition } from './nvsBinary';
import { synthesizeInitialOtadata, validateFirmwareSentinel } from './sentinel';

export const GITHUB_REPO_SLUG = 'GhostAutomation/R2Mote';
export const GITHUB_RELEASES_API_URL = `https://api.github.com/repos/${GITHUB_REPO_SLUG}/releases?per_page=10`;

export type InstallMode = 'clean_install' | 'firmware_only';

export interface TargetArtifactSet {
  targetSlug: 'lite-4mb' | 'lite-8mb' | 'rx-4mb' | 'rx-8mb';
  role: BoardRole;
  flashMb: FlashSizeMb;
  bootloaderUrl: string;
  partitionsUrl: string;
  firmwareUrl: string;
  otadataUrl?: string;
}

export interface ReleaseEntry {
  tagName: string;
  name: string;
  publishedAt: string;
  prerelease: boolean;
  htmlUrl: string;
  source: 'github_api' | 'cached_manifest';
  targets: Partial<Record<'lite-4mb' | 'lite-8mb' | 'rx-4mb' | 'rx-8mb', TargetArtifactSet>>;
}

export interface LoadedTargetBinaries {
  bootloader: Uint8Array;
  partitions: Uint8Array;
  firmware: Uint8Array;
  otadata?: Uint8Array;
}

export interface FlashSegment {
  label: string;
  fileName: string;
  address: number;
  data: Uint8Array;
}

export interface UsbFlashPlan {
  role: BoardRole;
  flashMb: FlashSizeMb;
  installMode: InstallMode;
  eraseAll: false;
  compress: true;
  nvsIncluded: boolean;
  fwVersion: string;
  segments: FlashSegment[];
}

export function getTargetSlug(
  role: BoardRole,
  flashMb: FlashSizeMb
): 'lite-4mb' | 'lite-8mb' | 'rx-4mb' | 'rx-8mb' {
  const prefix = role === 'R2MOTE_RX' ? 'rx' : 'lite';
  return `${prefix}-${flashMb}mb` as 'lite-4mb' | 'lite-8mb' | 'rx-4mb' | 'rx-8mb';
}

/**
 * Fallback manifest embedded in the static bundle so builders at a convention pit table
 * see release targets and can use PWA-cached or locally selected `.bin` files offline.
 */
export const FALLBACK_RELEASES: readonly ReleaseEntry[] = [
  {
    tagName: 'v0.1.0',
    name: 'v0.1.0 — Tier 1 C2B5 Convention MVP',
    publishedAt: '2026-12-28T12:00:00Z',
    prerelease: false,
    htmlUrl: `https://github.com/${GITHUB_REPO_SLUG}/releases/tag/v0.1.0`,
    source: 'cached_manifest',
    targets: {
      'lite-4mb': {
        targetSlug: 'lite-4mb',
        role: 'R2MOTE_LITE',
        flashMb: 4,
        bootloaderUrl: `https://github.com/${GITHUB_REPO_SLUG}/releases/download/v0.1.0/r2mote-lite-4mb-bootloader.bin`,
        partitionsUrl: `https://github.com/${GITHUB_REPO_SLUG}/releases/download/v0.1.0/r2mote-lite-4mb-partitions.bin`,
        firmwareUrl: `https://github.com/${GITHUB_REPO_SLUG}/releases/download/v0.1.0/r2mote-lite-4mb-firmware.bin`,
      },
      'lite-8mb': {
        targetSlug: 'lite-8mb',
        role: 'R2MOTE_LITE',
        flashMb: 8,
        bootloaderUrl: `https://github.com/${GITHUB_REPO_SLUG}/releases/download/v0.1.0/r2mote-lite-8mb-bootloader.bin`,
        partitionsUrl: `https://github.com/${GITHUB_REPO_SLUG}/releases/download/v0.1.0/r2mote-lite-8mb-partitions.bin`,
        firmwareUrl: `https://github.com/${GITHUB_REPO_SLUG}/releases/download/v0.1.0/r2mote-lite-8mb-firmware.bin`,
      },
      'rx-4mb': {
        targetSlug: 'rx-4mb',
        role: 'R2MOTE_RX',
        flashMb: 4,
        bootloaderUrl: `https://github.com/${GITHUB_REPO_SLUG}/releases/download/v0.1.0/r2mote-rx-4mb-bootloader.bin`,
        partitionsUrl: `https://github.com/${GITHUB_REPO_SLUG}/releases/download/v0.1.0/r2mote-rx-4mb-partitions.bin`,
        firmwareUrl: `https://github.com/${GITHUB_REPO_SLUG}/releases/download/v0.1.0/r2mote-rx-4mb-firmware.bin`,
      },
      'rx-8mb': {
        targetSlug: 'rx-8mb',
        role: 'R2MOTE_RX',
        flashMb: 8,
        bootloaderUrl: `https://github.com/${GITHUB_REPO_SLUG}/releases/download/v0.1.0/r2mote-rx-8mb-bootloader.bin`,
        partitionsUrl: `https://github.com/${GITHUB_REPO_SLUG}/releases/download/v0.1.0/r2mote-rx-8mb-partitions.bin`,
        firmwareUrl: `https://github.com/${GITHUB_REPO_SLUG}/releases/download/v0.1.0/r2mote-rx-8mb-firmware.bin`,
      },
    },
  },
];

interface GitHubAsset {
  name: string;
  browser_download_url: string;
}

interface GitHubReleaseResponse {
  tag_name: string;
  name: string | null;
  published_at: string | null;
  prerelease: boolean;
  draft: boolean;
  html_url: string;
  assets: GitHubAsset[];
}

function matchTargetAssets(
  assets: GitHubAsset[],
  slug: 'lite-4mb' | 'lite-8mb' | 'rx-4mb' | 'rx-8mb',
  role: BoardRole,
  flashMb: FlashSizeMb
): TargetArtifactSet | undefined {
  const lowerAssets = assets.map((a) => ({
    ...a,
    lower: a.name.toLowerCase(),
  }));

  const findForSlug = (kind: 'bootloader' | 'partitions' | 'firmware' | 'boot_app0') => {
    // Match e.g. "r2mote-lite-4mb-firmware.bin" or "lite-4mb-firmware.bin" or "lite_4mb_firmware.bin"
    const normSlug = slug.replace('-', '[-_]');
    const re = new RegExp(`(^|[-_])${normSlug}[-_]${kind}\\.bin$`, 'i');
    return lowerAssets.find((a) => re.test(a.lower))?.browser_download_url;
  };

  const bootloaderUrl = findForSlug('bootloader');
  const partitionsUrl = findForSlug('partitions');
  const firmwareUrl = findForSlug('firmware');
  const otadataUrl = findForSlug('boot_app0');

  if (!bootloaderUrl || !partitionsUrl || !firmwareUrl) {
    return undefined;
  }

  return {
    targetSlug: slug,
    role,
    flashMb,
    bootloaderUrl,
    partitionsUrl,
    firmwareUrl,
    otadataUrl,
  };
}

export async function fetchGitHubReleases(
  fetchImpl: typeof fetch = fetch
): Promise<{ releases: ReleaseEntry[]; fromCacheFallback: boolean; warning?: string }> {
  try {
    const res = await fetchImpl(GITHUB_RELEASES_API_URL, {
      headers: { Accept: 'application/vnd.github+json' },
    });
    if (!res.ok) {
      throw new Error(`GitHub Releases API returned HTTP ${res.status}`);
    }
    const raw = (await res.json()) as GitHubReleaseResponse[];
    const parsed: ReleaseEntry[] = [];

    for (const rel of raw) {
      if (rel.draft) continue;
      const assets = Array.isArray(rel.assets) ? rel.assets : [];
      const targets: ReleaseEntry['targets'] = {
        'lite-4mb': matchTargetAssets(assets, 'lite-4mb', 'R2MOTE_LITE', 4),
        'lite-8mb': matchTargetAssets(assets, 'lite-8mb', 'R2MOTE_LITE', 8),
        'rx-4mb': matchTargetAssets(assets, 'rx-4mb', 'R2MOTE_RX', 4),
        'rx-8mb': matchTargetAssets(assets, 'rx-8mb', 'R2MOTE_RX', 8),
      };
      const hasAnyTarget = Object.values(targets).some(Boolean);
      if (hasAnyTarget) {
        parsed.push({
          tagName: rel.tag_name,
          name: rel.name || rel.tag_name,
          publishedAt: rel.published_at || '',
          prerelease: Boolean(rel.prerelease),
          htmlUrl: rel.html_url,
          source: 'github_api',
          targets,
        });
      }
    }

    if (parsed.length === 0) {
      return {
        releases: [...FALLBACK_RELEASES],
        fromCacheFallback: true,
        warning:
          'No published GitHub Releases with firmware assets found yet; showing Convention MVP manifest (use Local .bin Override to flash local PlatformIO builds).',
      };
    }

    return { releases: parsed, fromCacheFallback: false };
  } catch (err) {
    return {
      releases: [...FALLBACK_RELEASES],
      fromCacheFallback: true,
      warning: `Offline / GitHub API unreachable (${
        err instanceof Error ? err.message : 'network error'
      }); using cached manifest.`,
    };
  }
}

/**
 * Constructs and validates the exact `esptool-js` multi-offset flash plan:
 * - Always verifies `0xBEEFCAFE` + `expectedRole` at `0x120` in `firmware.bin` BEFORE touching flash!
 * - `clean_install`: flashes `0x1000` (`bootloader.bin`), `0x8000` (`partitions.bin`),
 *   `0x9000` (synthesized `20,480` B `nvs.bin`), `0xE000` (`8,192` B `otadata`), and `0x10000` (`firmware.bin`).
 * - `firmware_only`: sets `eraseAll: false` and **skips `0x9000` (`nvs.bin`)**, preserving all NVS settings
 *   and **Convention Lock** Bluetooth MAC bonds!
 */
export function buildUsbFlashPlan(params: {
  role: BoardRole;
  flashMb: FlashSizeMb;
  installMode: InstallMode;
  binaries: LoadedTargetBinaries;
  config?: R2MoteConfig;
}): UsbFlashPlan {
  const { role, flashMb, installMode, binaries, config } = params;

  if (binaries.bootloader.length === 0 || binaries.bootloader[0] !== 0xe9) {
    throw new Error(
      `Invalid bootloader.bin: expected ESP image magic 0xE9 at byte 0 (size=${binaries.bootloader.length} B).`
    );
  }
  if (binaries.partitions.length === 0 || binaries.partitions.length > 0x1000) {
    throw new Error(
      `Invalid partitions.bin size (${binaries.partitions.length} B; must be 1..4096 B).`
    );
  }

  // Mandatory Pre-Flash Binary Sentinel Verification at 0x120
  const sentinelCheck = validateFirmwareSentinel(binaries.firmware, role, flashMb);
  if (!sentinelCheck.ok || !sentinelCheck.sentinel) {
    throw new Error(sentinelCheck.message);
  }

  const maxSlotBytes = flashMb === 8 ? 3_342_336 : 1_966_080;
  if (binaries.firmware.length > maxSlotBytes) {
    throw new Error(
      `firmware.bin (${binaries.firmware.length.toLocaleString()} B) exceeds ${flashMb} MB app0 slot limit (${maxSlotBytes.toLocaleString()} B).`
    );
  }

  const segments: FlashSegment[] = [
    {
      label: '2nd-Stage Rollback Bootloader',
      fileName: 'bootloader.bin',
      address: FLASH_OFFSETS.BOOTLOADER,
      data: binaries.bootloader,
    },
    {
      label: `Dual-OTA Partition Table (${flashMb} MB)`,
      fileName: 'partitions.bin',
      address: FLASH_OFFSETS.PARTITIONS,
      data: binaries.partitions,
    },
  ];

  if (installMode === 'clean_install') {
    if (!config) {
      throw new Error('R2MoteConfig is required to synthesize nvs.bin in Clean Install mode.');
    }
    const nvsBytes = synthesizeNvsPartition(config);
    segments.push({
      label: 'Synthesized NVS v2 Configuration (26 keys)',
      fileName: 'nvs.bin',
      address: FLASH_OFFSETS.NVS,
      data: nvsBytes,
    });
  }

  const otadataBytes = binaries.otadata ?? synthesizeInitialOtadata();
  segments.push({
    label: 'Initial OTA Data (Selects app0 / ota_0)',
    fileName: 'boot_app0.bin',
    address: FLASH_OFFSETS.OTADATA,
    data: otadataBytes,
  });

  segments.push({
    label: `${role} Application Image (v${sentinelCheck.sentinel.fwVersion})`,
    fileName: 'firmware.bin',
    address: FLASH_OFFSETS.APP0,
    data: binaries.firmware,
  });

  return {
    role,
    flashMb,
    installMode,
    eraseAll: false,
    compress: true,
    nvsIncluded: installMode === 'clean_install',
    fwVersion: sentinelCheck.sentinel.fwVersion,
    segments,
  };
}
