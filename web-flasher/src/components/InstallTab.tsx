import React, { useMemo, useState } from 'react';
import {
  AlertTriangle,
  CheckCircle2,
  Cpu,
  Download,
  FileCheck2,
  FolderUp,
  HardDrive,
  Lock,
  RefreshCw,
  ShieldAlert,
  Sparkles,
  Upload,
  Zap,
} from 'lucide-react';
import {
  CAN_KBPS_OPTIONS,
  DISPLAY_TYPES,
  FLASH_OFFSETS,
  type BoardRole,
  type FlashSizeMb,
  type R2MoteConfig,
  validateConfig,
} from '../types/r2mote';
import {
  ESPTOOL_ENGINE_NAME,
  executeR2MoteUsbFlash,
  isWebSerialSupported,
  requestBrowserSerialPort,
} from '../lib/espFlasher';
import { inspectNvsPartition, synthesizeNvsPartition } from '../lib/nvsBinary';
import { readBrowserFileBytes, triggerBrowserDownload } from '../lib/pwaCache';
import {
  buildUsbFlashPlan,
  getTargetSlug,
  type InstallMode,
  type LoadedTargetBinaries,
  type ReleaseEntry,
} from '../lib/releases';
import {
  buildSyntheticFirmwareImage,
  synthesizeInitialOtadata,
  validateFirmwareSentinel,
  type SentinelValidationResult,
} from '../lib/sentinel';

interface InstallTabProps {
  role: BoardRole;
  onChangeRole: (role: BoardRole) => void;
  flashMb: FlashSizeMb;
  onChangeFlashMb: (mb: FlashSizeMb) => void;
  config: R2MoteConfig;
  onUpdateConfig: (patch: Partial<R2MoteConfig>) => void;
  releases: ReleaseEntry[];
  releasesFromFallback: boolean;
  releaseWarning?: string;
  onRefreshReleases: () => void;
}

export const InstallTab: React.FC<InstallTabProps> = ({
  role,
  onChangeRole,
  flashMb,
  onChangeFlashMb,
  config,
  onUpdateConfig,
  releases,
  releasesFromFallback,
  releaseWarning,
  onRefreshReleases,
}) => {
  const [installMode, setInstallMode] = useState<InstallMode>('clean_install');
  const [sourceMode, setSourceMode] = useState<'github' | 'local'>('github');
  const [selectedTag, setSelectedTag] = useState<string>(releases[0]?.tagName ?? 'v0.1.0');
  const [baudRate, setBaudRate] = useState<number>(460800);

  // Local .bin overrides for offline / developer pit-table flashing
  const [localBootloader, setLocalBootloader] = useState<{
    name: string;
    bytes: Uint8Array;
  } | null>(null);
  const [localPartitions, setLocalPartitions] = useState<{
    name: string;
    bytes: Uint8Array;
  } | null>(null);
  const [localFirmware, setLocalFirmware] = useState<{
    name: string;
    bytes: Uint8Array;
    sentinel: SentinelValidationResult;
  } | null>(null);

  // Flashing execution state
  const [flashing, setFlashing] = useState(false);
  const [progressPct, setProgressPct] = useState(0);
  const [progressLabel, setProgressLabel] = useState('');
  const [flashLogs, setFlashLogs] = useState<string[]>([]);
  const [flashError, setFlashError] = useState<string | null>(null);
  const [flashSuccess, setFlashSuccess] = useState<string | null>(null);

  const targetSlug = getTargetSlug(role, flashMb);
  const selectedRelease =
    releases.find((r) => r.tagName === selectedTag) ?? releases[0] ?? null;
  const activeReleaseTarget = selectedRelease?.targets[targetSlug];

  // Live NVS synthesis preview & validation
  const configValidation = useMemo(() => validateConfig(config), [config]);
  const nvsPreview = useMemo(() => {
    if (!configValidation.ok) return null;
    const bin = synthesizeNvsPartition(config);
    return {
      bytes: bin,
      summary: inspectNvsPartition(bin),
    };
  }, [config, configValidation]);

  const appendFlashLog = (line: string) => {
    setFlashLogs((prev) => [...prev.slice(-180), line]);
  };

  const handleFirmwareFileSelect = async (file: File) => {
    const bytes = await readBrowserFileBytes(file);
    const sentinel = validateFirmwareSentinel(bytes, role, flashMb);
    setLocalFirmware({ name: file.name, bytes, sentinel });
  };

  // Re-evaluate local firmware sentinel whenever role or flash size changes
  const activeLocalSentinel = useMemo(() => {
    if (!localFirmware) return null;
    return validateFirmwareSentinel(localFirmware.bytes, role, flashMb);
  }, [localFirmware, role, flashMb]);

  const applyRumblePreset = (preset: 'all_on' | 'safety_only' | 'silent') => {
    if (preset === 'all_on') {
      onUpdateConfig({
        rumble_en: 1,
        rmb_ready: 1,
        rmb_failsafe: 1,
        rmb_droid_alm: 1,
        rmb_op_bat: 1,
        rmb_notify: 1,
      });
    } else if (preset === 'safety_only') {
      onUpdateConfig({
        rumble_en: 1,
        rmb_ready: 0,
        rmb_failsafe: 1,
        rmb_droid_alm: 1,
        rmb_op_bat: 1,
        rmb_notify: 0,
      });
    } else {
      onUpdateConfig({
        rumble_en: 0,
      });
    }
  };

  const handleLoadDemoMockBundle = () => {
    const boot = new Uint8Array(4096);
    boot.fill(0xff);
    boot[0] = 0xe9; // ESP bootloader magic
    const part = new Uint8Array(3072);
    part.fill(0xff);
    part[0] = 0xaa;
    part[1] = 0x50;
    const fw = buildSyntheticFirmwareImage({
      role,
      fwVersion: '0.1.0-bench',
      flashMb,
      rumbleCompiled: true,
      totalBytes: 8192,
    });
    setSourceMode('local');
    setLocalBootloader({ name: `${targetSlug}-bootloader.bin`, bytes: boot });
    setLocalPartitions({ name: `${targetSlug}-partitions.bin`, bytes: part });
    setLocalFirmware({
      name: `${targetSlug}-firmware.bin`,
      bytes: fw,
      sentinel: validateFirmwareSentinel(fw, role, flashMb),
    });
    setFlashError(null);
  };

  const resolveBinariesForFlash = async (): Promise<LoadedTargetBinaries> => {
    if (sourceMode === 'local') {
      if (!localBootloader || !localPartitions || !localFirmware) {
        throw new Error(
          'Select bootloader.bin, partitions.bin, and firmware.bin in the Local Bundle panel first.'
        );
      }
      return {
        bootloader: localBootloader.bytes,
        partitions: localPartitions.bytes,
        firmware: localFirmware.bytes,
        otadata: synthesizeInitialOtadata(),
      };
    }

    if (!activeReleaseTarget) {
      throw new Error(
        `Release ${selectedRelease?.tagName ?? ''} has no published assets for ${targetSlug}. Switch to Local .bin Override.`
      );
    }

    appendFlashLog(`Downloading ${targetSlug} artifacts from ${selectedRelease?.tagName}...`);
    const fetchBin = async (url: string, label: string): Promise<Uint8Array> => {
      const res = await fetch(url);
      if (!res.ok) {
        throw new Error(
          `Failed downloading ${label} (HTTP ${res.status}). If offline or before first release tag, use Local .bin Override.`
        );
      }
      return new Uint8Array(await res.arrayBuffer());
    };

    const [bootloader, partitions, firmware] = await Promise.all([
      fetchBin(activeReleaseTarget.bootloaderUrl, 'bootloader.bin'),
      fetchBin(activeReleaseTarget.partitionsUrl, 'partitions.bin'),
      fetchBin(activeReleaseTarget.firmwareUrl, 'firmware.bin'),
    ]);

    return {
      bootloader,
      partitions,
      firmware,
      otadata: synthesizeInitialOtadata(),
    };
  };

  const handleStartUsbFlash = async () => {
    setFlashError(null);
    setFlashSuccess(null);
    setFlashLogs([]);
    setProgressPct(0);
    setProgressLabel('Validating artifacts & 0xBEEFCAFE sentinel...');

    try {
      setFlashing(true);
      const binaries = await resolveBinariesForFlash();
      const plan = buildUsbFlashPlan({
        role,
        flashMb,
        installMode,
        binaries,
        config: installMode === 'clean_install' ? config : undefined,
      });

      appendFlashLog(
        `Pre-flash sentinel check PASSED: ${plan.role} v${plan.fwVersion} (${plan.segments.length} flash segments, eraseAll=false)`
      );

      const port = await requestBrowserSerialPort();
      const result = await executeR2MoteUsbFlash(port, plan, baudRate, {
        onLog: appendFlashLog,
        onSegmentProgress: (_idx, label, _written, _total, overallPct) => {
          setProgressLabel(label);
          setProgressPct(overallPct);
        },
      });

      setProgressPct(100);
      setProgressLabel('Complete');
      setFlashSuccess(
        `Successfully flashed ${plan.role} v${plan.fwVersion} onto ${result.chipName} (${
          installMode === 'clean_install'
            ? 'Clean Install with synthesized 20 KB nvs.bin'
            : 'Firmware-Only Update — NVS & paired MAC preserved'
        }).`
      );
    } catch (err) {
      setFlashError(err instanceof Error ? err.message : String(err));
    } finally {
      setFlashing(false);
    }
  };

  const plannedOffsets = [
    {
      offset: '0x001000',
      partition: 'bootloader',
      file: 'bootloader.bin',
      size: localBootloader ? `${localBootloader.bytes.length.toLocaleString()} B` : '< 32 KB',
      included: true,
      note: 'Rollback-enabled 2nd-stage ESP-IDF bootloader',
    },
    {
      offset: '0x008000',
      partition: 'partitions',
      file: 'partitions.bin',
      size: localPartitions ? `${localPartitions.bytes.length.toLocaleString()} B` : '3,072 B',
      included: true,
      note:
        flashMb === 4
          ? 'min_spiffs_4mb.csv (2 × 1,920 KB OTA + 128 KB LittleFS)'
          : 'default_8mb.csv (2 × 3,264 KB OTA + 1,536 KB LittleFS)',
    },
    {
      offset: '0x009000',
      partition: 'nvs ("r2mote")',
      file: 'nvs.bin (Synthesized)',
      size: '20,480 B (20 KB)',
      included: installMode === 'clean_install',
      note:
        installMode === 'clean_install'
          ? 'Synthesized in browser TypeScript (NVS v2 0xFE, 26 keys)'
          : 'SKIPPED (eraseAll: false) — Preserves NVS settings & Convention Lock MAC!',
    },
    {
      offset: '0x00E000',
      partition: 'otadata',
      file: 'boot_app0.bin',
      size: '8,192 B (8 KB)',
      included: true,
      note: 'Selects app0 (ota_0 @ 0x10000) for clean boot',
    },
    {
      offset: '0x010000',
      partition: 'app0 (ota_0)',
      file: 'firmware.bin',
      size: localFirmware
        ? `${(localFirmware.bytes.length / 1024).toFixed(1)} KB`
        : role === 'R2MOTE_LITE'
        ? '~1,380 KB'
        : '~1,020 KB',
      included: true,
      note: `Verified 0xBEEFCAFE + "${role}" @ 0x120 before flash`,
    },
  ];

  return (
    <div className="space-y-6">
      {/* Top Row: Step 1 Board Role & Flash Layout */}
      <div className="grid grid-cols-1 lg:grid-cols-12 gap-6">
        {/* Board Role Card */}
        <section className="lg:col-span-6 rounded-2xl bg-[#0c1322]/90 border border-slate-800 p-5 space-y-4">
          <div className="flex items-center justify-between">
            <div className="flex items-center gap-2">
              <span className="px-2 py-0.5 rounded bg-sky-500/15 text-sky-300 font-mono text-xs font-bold">
                STEP 1
              </span>
              <h2 className="text-base font-semibold text-slate-100">Select Board Role</h2>
            </div>
            <span className="text-xs font-mono text-slate-400">Target: {targetSlug}</span>
          </div>

          <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
            <button
              type="button"
              onClick={() => {
                onChangeRole('R2MOTE_LITE');
                if (config.osd_cycle_s === 0) onUpdateConfig({ osd_cycle_s: 30 });
              }}
              className={`text-left rounded-xl p-4 border transition ${
                role === 'R2MOTE_LITE'
                  ? 'bg-sky-500/12 border-sky-400 shadow-[0_0_20px_rgba(56,189,248,0.14)]'
                  : 'bg-slate-900/60 border-slate-800 hover:border-slate-700'
              }`}
            >
              <div className="flex items-center justify-between mb-1.5">
                <span className="font-bold text-sm text-slate-100">R2Mote Lite (TX)</span>
                <span className="px-2 py-0.5 rounded text-[10px] font-mono bg-sky-500/20 text-sky-300">
                  Operator Bridge
                </span>
              </div>
              <p className="text-xs text-slate-400 leading-relaxed">
                Portable 1S pocket/belt bridge. Pairs with PS5, PS4, or Xbox controllers via
                Bluepad32 (<code className="text-sky-300">uni_bt_allowlist</code> Convention Lock +
                per-category Rumble) and drives 100 mW ELRS TX.
              </p>
            </button>

            <button
              type="button"
              onClick={() => {
                onChangeRole('R2MOTE_RX');
                if (config.osd_cycle_s === 30) onUpdateConfig({ osd_cycle_s: 0 });
              }}
              className={`text-left rounded-xl p-4 border transition ${
                role === 'R2MOTE_RX'
                  ? 'bg-amber-500/12 border-amber-400 shadow-[0_0_20px_rgba(245,158,11,0.14)]'
                  : 'bg-slate-900/60 border-slate-800 hover:border-slate-700'
              }`}
            >
              <div className="flex items-center justify-between mb-1.5">
                <span className="font-bold text-sm text-slate-100">R2Mote RX (Droid)</span>
                <span className="px-2 py-0.5 rounded text-[10px] font-mono bg-amber-500/20 text-amber-300">
                  Droid Receiver
                </span>
              </div>
              <p className="text-xs text-slate-400 leading-relaxed">
                Chassis-mounted receiver bridge (Bluetooth compiled out for zero stray RF). Outputs
                50 Hz CAN bus frames (<code className="text-amber-300">&lt; 250 ms</code> failsafe)
                and returns CRSF <code className="text-amber-300">0x80</code> Droid Telemetry.
              </p>
            </button>
          </div>
        </section>

        {/* Flash Layout Card + WROVER Warning */}
        <section className="lg:col-span-6 rounded-2xl bg-[#0c1322]/90 border border-slate-800 p-5 space-y-4">
          <div className="flex items-center justify-between">
            <div className="flex items-center gap-2">
              <span className="px-2 py-0.5 rounded bg-sky-500/15 text-sky-300 font-mono text-xs font-bold">
                STEP 2
              </span>
              <h2 className="text-base font-semibold text-slate-100">
                Select ESP32 Flash Size Layout
              </h2>
            </div>
            <span className="text-xs font-mono text-slate-400">ESP32-WROOM-32E</span>
          </div>

          <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
            <button
              type="button"
              onClick={() => onChangeFlashMb(4)}
              className={`text-left rounded-xl p-3.5 border transition ${
                flashMb === 4
                  ? 'bg-sky-500/12 border-sky-400'
                  : 'bg-slate-900/60 border-slate-800 hover:border-slate-700'
              }`}
            >
              <div className="flex items-center justify-between mb-1">
                <span className="font-semibold text-sm text-slate-100">4 MB — Stage 1 Carrier</span>
                <span className="px-1.5 py-0.5 rounded text-[10px] font-mono bg-emerald-500/20 text-emerald-300">
                  DEFAULT
                </span>
              </div>
              <p className="text-xs text-slate-400">
                Standard 38-pin USB-C <code className="text-slate-200">WROOM-32</code> DevKits &amp;{' '}
                <code className="text-slate-200">ESP32-DevKitC-32E</code> (<code className="text-sky-300">min_spiffs</code>).
              </p>
            </button>

            <button
              type="button"
              onClick={() => onChangeFlashMb(8)}
              className={`text-left rounded-xl p-3.5 border transition ${
                flashMb === 8
                  ? 'bg-sky-500/12 border-sky-400'
                  : 'bg-slate-900/60 border-slate-800 hover:border-slate-700'
              }`}
            >
              <div className="flex items-center justify-between mb-1">
                <span className="font-semibold text-sm text-slate-100">8 MB — Stage 2 PCBA</span>
                <span className="px-1.5 py-0.5 rounded text-[10px] font-mono bg-slate-800 text-slate-300">
                  SMD N8
                </span>
              </div>
              <p className="text-xs text-slate-400">
                Bare SMD <code className="text-slate-200">ESP32-WROOM-32E-N8</code> JLCPCB PCBA
                builds (<code className="text-sky-300">default_8mb</code>).
              </p>
            </button>
          </div>

          {/* Mandatory Hardware Callout Warning against ESP32-WROVER / -VE */}
          <div className="flex items-start gap-2.5 rounded-xl bg-rose-500/10 border border-rose-500/35 p-3 text-xs text-rose-200">
            <AlertTriangle className="w-4 h-4 text-rose-400 shrink-0 mt-0.5" />
            <div>
              <span className="font-semibold text-rose-100">
                Hardware Warning — Never Use ESP32-WROVER / DevKitC-VE Boards:
              </span>{' '}
              PSRAM-equipped <code className="text-rose-200">ESP32-WROVER</code> /{' '}
              <code className="text-rose-200">-VE</code> modules wire internal PSRAM to{' '}
              <code className="text-rose-100 font-semibold">GPIO16 &amp; GPIO17</code>, colliding
              directly with the <code className="text-rose-100">420,000</code> baud ExpressLRS
              CRSF UART! Always use non-PSRAM <code className="text-rose-100">ESP32-WROOM-32E</code>{' '}
              or <code className="text-rose-100">WROOM-32</code>.
            </div>
          </div>
        </section>
      </div>

      {/* Middle Row: Release Source + Install Mode & Quick-Setup NVS Synthesizer */}
      <div className="grid grid-cols-1 lg:grid-cols-12 gap-6">
        {/* Step 3: Firmware Source & Pre-Flash Sentinel Inspector */}
        <section className="lg:col-span-5 rounded-2xl bg-[#0c1322]/90 border border-slate-800 p-5 space-y-4">
          <div className="flex items-center justify-between">
            <div className="flex items-center gap-2">
              <span className="px-2 py-0.5 rounded bg-sky-500/15 text-sky-300 font-mono text-xs font-bold">
                STEP 3
              </span>
              <h2 className="text-base font-semibold text-slate-100">Release Source</h2>
            </div>
            <div className="inline-flex rounded-lg bg-slate-900 p-0.5 border border-slate-800 text-xs">
              <button
                type="button"
                onClick={() => setSourceMode('github')}
                className={`px-2.5 py-1 rounded-md font-medium transition ${
                  sourceMode === 'github'
                    ? 'bg-sky-500/20 text-sky-300'
                    : 'text-slate-400 hover:text-slate-200'
                }`}
              >
                GitHub Releases
              </button>
              <button
                type="button"
                onClick={() => setSourceMode('local')}
                className={`px-2.5 py-1 rounded-md font-medium transition ${
                  sourceMode === 'local'
                    ? 'bg-sky-500/20 text-sky-300'
                    : 'text-slate-400 hover:text-slate-200'
                }`}
              >
                Local .bin Override
              </button>
            </div>
          </div>

          {sourceMode === 'github' ? (
            <div className="space-y-3">
              <div className="flex items-center gap-2">
                <select
                  aria-label="Release Version"
                  value={selectedTag}
                  onChange={(e) => setSelectedTag(e.target.value)}
                  className="flex-1 rounded-lg bg-slate-950 border border-slate-700 px-3 py-2 text-sm text-slate-100 focus:outline-none focus:border-sky-400"
                >
                  {releases.map((rel) => (
                    <option key={rel.tagName} value={rel.tagName}>
                      {rel.name} {rel.prerelease ? '(Pre-release)' : ''}
                    </option>
                  ))}
                </select>
                <button
                  type="button"
                  onClick={onRefreshReleases}
                  className="p-2 rounded-lg bg-slate-900 border border-slate-700 text-slate-300 hover:border-sky-400"
                  title="Refresh GitHub Releases"
                >
                  <RefreshCw className="w-4 h-4" />
                </button>
              </div>

              {releasesFromFallback && releaseWarning && (
                <div className="rounded-xl bg-amber-500/10 border border-amber-500/30 p-3 text-xs text-amber-200">
                  {releaseWarning}
                </div>
              )}

              <div className="rounded-xl bg-slate-950/80 border border-slate-800 p-3 text-xs space-y-1.5 font-mono">
                <div className="flex items-center justify-between text-slate-400">
                  <span>Selected CI Bundle:</span>
                  <span className="text-sky-300 font-semibold">{targetSlug}</span>
                </div>
                <div className="text-[11px] text-slate-500 truncate">
                  {activeReleaseTarget?.firmwareUrl ?? 'No remote asset for this target'}
                </div>
              </div>
            </div>
          ) : (
            <div className="space-y-3">
              <div className="flex items-center justify-between">
                <span className="text-xs text-slate-400">
                  Select local PlatformIO <code className="text-sky-300">.pio/release_artifacts/{targetSlug}</code> binaries:
                </span>
                <button
                  type="button"
                  onClick={handleLoadDemoMockBundle}
                  className="text-[11px] font-mono text-sky-400 hover:text-sky-300 underline"
                >
                  Load Synthetic Test Bundle
                </button>
              </div>

              <div className="space-y-2 text-xs">
                <label className="flex items-center justify-between gap-2 rounded-lg bg-slate-950/90 border border-slate-800 hover:border-slate-700 px-3 py-2 cursor-pointer">
                  <span className="flex items-center gap-2 text-slate-300">
                    <FolderUp className="w-3.5 h-3.5 text-sky-400" />
                    <span>
                      <strong className="font-mono">0x01000</strong> bootloader.bin
                    </span>
                  </span>
                  <span className="font-mono text-[11px] text-slate-400 truncate max-w-[150px]">
                    {localBootloader ? localBootloader.name : 'Choose .bin...'}
                  </span>
                  <input
                    type="file"
                    accept=".bin"
                    className="hidden"
                    onChange={async (e) => {
                      const f = e.target.files?.[0];
                      if (f) {
                        setLocalBootloader({
                          name: f.name,
                          bytes: await readBrowserFileBytes(f),
                        });
                      }
                    }}
                  />
                </label>

                <label className="flex items-center justify-between gap-2 rounded-lg bg-slate-950/90 border border-slate-800 hover:border-slate-700 px-3 py-2 cursor-pointer">
                  <span className="flex items-center gap-2 text-slate-300">
                    <FolderUp className="w-3.5 h-3.5 text-sky-400" />
                    <span>
                      <strong className="font-mono">0x08000</strong> partitions.bin
                    </span>
                  </span>
                  <span className="font-mono text-[11px] text-slate-400 truncate max-w-[150px]">
                    {localPartitions ? localPartitions.name : 'Choose .bin...'}
                  </span>
                  <input
                    type="file"
                    accept=".bin"
                    className="hidden"
                    onChange={async (e) => {
                      const f = e.target.files?.[0];
                      if (f) {
                        setLocalPartitions({
                          name: f.name,
                          bytes: await readBrowserFileBytes(f),
                        });
                      }
                    }}
                  />
                </label>

                <label className="flex items-center justify-between gap-2 rounded-lg bg-slate-950/90 border border-slate-800 hover:border-slate-700 px-3 py-2 cursor-pointer">
                  <span className="flex items-center gap-2 text-slate-300">
                    <FileCheck2 className="w-3.5 h-3.5 text-emerald-400" />
                    <span>
                      <strong className="font-mono">0x10000</strong> firmware.bin
                    </span>
                  </span>
                  <span className="font-mono text-[11px] text-slate-400 truncate max-w-[150px]">
                    {localFirmware ? localFirmware.name : 'Choose .bin...'}
                  </span>
                  <input
                    type="file"
                    accept=".bin"
                    className="hidden"
                    onChange={async (e) => {
                      const f = e.target.files?.[0];
                      if (f) await handleFirmwareFileSelect(f);
                    }}
                  />
                </label>
              </div>

              {/* Live 0xBEEFCAFE Sentinel Verification Readout */}
              {activeLocalSentinel && (
                <div
                  className={`rounded-xl p-3 border text-xs flex items-start gap-2.5 ${
                    activeLocalSentinel.ok
                      ? 'bg-emerald-500/10 border-emerald-500/35 text-emerald-200'
                      : 'bg-rose-500/10 border-rose-500/40 text-rose-200'
                  }`}
                >
                  {activeLocalSentinel.ok ? (
                    <CheckCircle2 className="w-4 h-4 text-emerald-400 shrink-0 mt-0.5" />
                  ) : (
                    <ShieldAlert className="w-4 h-4 text-rose-400 shrink-0 mt-0.5" />
                  )}
                  <div className="space-y-1">
                    <div className="font-semibold">{activeLocalSentinel.message}</div>
                    {activeLocalSentinel.flashSizeMismatchWarning && (
                      <div className="text-amber-300">
                        Note: {activeLocalSentinel.flashSizeMismatchWarning}
                      </div>
                    )}
                  </div>
                </div>
              )}
            </div>
          )}

          {/* Anti-Cross-Flash Guarantee Note */}
          <div className="rounded-xl bg-slate-950/70 border border-slate-800/90 p-3 text-xs text-slate-400 flex items-start gap-2.5">
            <Cpu className="w-4 h-4 text-sky-400 shrink-0 mt-0.5" />
            <div>
              <strong className="text-slate-200">Pre-Flash Binary Sentinel Guard:</strong> Before
              erasing or writing a single sector, R2Mote Web Flasher verifies{' '}
              <code className="text-sky-300">magic == 0xBEEFCAFE</code> and{' '}
              <code className="text-sky-300">role == &quot;{role}&quot;</code> at offset{' '}
              <code className="text-sky-300">0x120</code> of <code className="text-slate-200">firmware.bin</code>.
            </div>
          </div>
        </section>

        {/* Step 4: Install Mode & Quick-Setup 20 KB NVS Synthesizer */}
        <section className="lg:col-span-7 rounded-2xl bg-[#0c1322]/90 border border-slate-800 p-5 space-y-4">
          <div className="flex flex-wrap items-center justify-between gap-2">
            <div className="flex items-center gap-2">
              <span className="px-2 py-0.5 rounded bg-sky-500/15 text-sky-300 font-mono text-xs font-bold">
                STEP 4
              </span>
              <h2 className="text-base font-semibold text-slate-100">Choose Install Mode</h2>
            </div>
            {nvsPreview && installMode === 'clean_install' && (
              <button
                type="button"
                onClick={() =>
                  triggerBrowserDownload(
                    nvsPreview.bytes,
                    `r2mote-${role === 'R2MOTE_LITE' ? 'lite' : 'rx'}-nvs.bin`
                  )
                }
                className="inline-flex items-center gap-1.5 px-2.5 py-1 rounded-lg bg-slate-900 hover:bg-slate-800 border border-slate-700 text-xs font-mono text-sky-300"
              >
                <Download className="w-3.5 h-3.5" />
                Download 20 KB nvs.bin
              </button>
            )}
          </div>

          <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
            <button
              type="button"
              onClick={() => setInstallMode('clean_install')}
              className={`text-left rounded-xl p-3.5 border transition ${
                installMode === 'clean_install'
                  ? 'bg-sky-500/12 border-sky-400'
                  : 'bg-slate-900/60 border-slate-800 hover:border-slate-700'
              }`}
            >
              <div className="flex items-center gap-2 font-semibold text-sm text-slate-100 mb-1">
                <Sparkles className="w-4 h-4 text-sky-400" />
                Clean Install (First-Time Setup)
              </div>
              <p className="text-xs text-slate-400">
                Synthesizes a fresh <code className="text-sky-300">20,480 B</code> ESP-IDF{' '}
                <code className="text-sky-300">nvs.bin</code> at <code className="text-sky-300">0x9000</code>{' '}
                from your hardware options below so the board works on first boot.
              </p>
            </button>

            <button
              type="button"
              onClick={() => setInstallMode('firmware_only')}
              className={`text-left rounded-xl p-3.5 border transition ${
                installMode === 'firmware_only'
                  ? 'bg-emerald-500/12 border-emerald-400'
                  : 'bg-slate-900/60 border-slate-800 hover:border-slate-700'
              }`}
            >
              <div className="flex items-center gap-2 font-semibold text-sm text-slate-100 mb-1">
                <Lock className="w-4 h-4 text-emerald-400" />
                Update Firmware Only (Preserve NVS)
              </div>
              <p className="text-xs text-slate-400">
                Uses <code className="text-emerald-300">eraseAll: false</code> and{' '}
                <strong className="text-slate-200">skips 0x9000</strong>, preserving all NVS
                settings and paired <strong className="text-slate-200">Convention Lock</strong>{' '}
                controller MAC bonds!
              </p>
            </button>
          </div>

          {installMode === 'clean_install' ? (
            <div className="rounded-xl bg-slate-950/80 border border-slate-800 p-4 space-y-4">
              <div className="flex items-center justify-between">
                <h3 className="text-xs font-semibold uppercase tracking-wider text-sky-300">
                  First-Boot Hardware Quick-Setup (Synthesized into 0x9000 nvs.bin)
                </h3>
                {nvsPreview && (
                  <span className="text-[11px] font-mono text-emerald-400">
                    NVS v2 0xFE · {nvsPreview.summary.writtenSlotCount}/126 Page 0 slots · CRC32 OK
                  </span>
                )}
              </div>

              <div className="grid grid-cols-1 sm:grid-cols-2 gap-3 text-xs">
                {/* Optional Display Driver */}
                <label className="space-y-1">
                  <span className="text-slate-300 font-medium">Optional Display Driver</span>
                  <select
                    value={config.disp_type}
                    onChange={(e) => onUpdateConfig({ disp_type: Number(e.target.value) })}
                    className="w-full rounded-lg bg-slate-900 border border-slate-700 px-2.5 py-2 text-slate-100"
                  >
                    {DISPLAY_TYPES.map((d) => (
                      <option key={d.value} value={d.value}>
                        {d.label}
                      </option>
                    ))}
                  </select>
                </label>

                {/* Role-Primary Quick Setting: Rumble Preset on Lite, CAN Speed on RX */}
                {role === 'R2MOTE_LITE' ? (
                  <label className="space-y-1">
                    <span className="text-slate-300 font-medium">Controller Rumble Preset</span>
                    <select
                      value={
                        config.rumble_en === 0
                          ? 'silent'
                          : config.rmb_ready === 0 && config.rmb_notify === 0
                          ? 'safety_only'
                          : 'all_on'
                      }
                      onChange={(e) =>
                        applyRumblePreset(
                          e.target.value as 'all_on' | 'safety_only' | 'silent'
                        )
                      }
                      className="w-full rounded-lg bg-slate-900 border border-slate-700 px-2.5 py-2 text-slate-100"
                    >
                      <option value="all_on">All 5 Categories Enabled (Default)</option>
                      <option value="safety_only">
                        Safety Alerts Only (Failsafe + Droid + Battery)
                      </option>
                      <option value="silent">Silent (Master Rumble Off)</option>
                    </select>
                  </label>
                ) : (
                  <label className="space-y-1">
                    <span className="text-slate-300 font-medium">Droid CAN Bus Bitrate (TWAI)</span>
                    <select
                      value={config.can_kbps}
                      onChange={(e) => onUpdateConfig({ can_kbps: Number(e.target.value) })}
                      className="w-full rounded-lg bg-slate-900 border border-slate-700 px-2.5 py-2 text-slate-100"
                    >
                      {CAN_KBPS_OPTIONS.map((kbps) => (
                        <option key={kbps} value={kbps}>
                          {kbps} kbps {kbps === 125 ? '(C2B5 Transitional Default)' : kbps === 500 ? '(C2B5 High-Speed Target)' : ''}
                        </option>
                      ))}
                    </select>
                  </label>
                )}

                {/* Paired MAC (Lite) or Failsafe Timeout (RX) */}
                {role === 'R2MOTE_LITE' ? (
                  <label className="space-y-1">
                    <span className="text-slate-300 font-medium">
                      Optional Paired Controller MAC (<code className="text-sky-300">Convention Lock</code>)
                    </span>
                    <input
                      type="text"
                      value={config.paired_mac}
                      onChange={(e) =>
                        onUpdateConfig({ paired_mac: e.target.value.toUpperCase() })
                      }
                      placeholder="00:00:00:00:00:00 (or pair via 3s PAIR button)"
                      className="w-full rounded-lg bg-slate-900 border border-slate-700 px-2.5 py-2 font-mono text-slate-100"
                    />
                  </label>
                ) : (
                  <label className="space-y-1">
                    <span className="text-slate-300 font-medium">
                      Hop-2 End-to-End Failsafe Timeout ({config.fs_timeout_ms} ms)
                    </span>
                    <input
                      type="number"
                      min={150}
                      max={1000}
                      step={10}
                      value={config.fs_timeout_ms}
                      onChange={(e) => onUpdateConfig({ fs_timeout_ms: Number(e.target.value) })}
                      className="w-full rounded-lg bg-slate-900 border border-slate-700 px-2.5 py-2 font-mono text-slate-100"
                    />
                  </label>
                )}

                {/* Maintenance Wi-Fi WPA2 Passphrase */}
                <label className="space-y-1">
                  <span className="text-slate-300 font-medium">
                    Maintenance Mode WPA2 Passphrase (8..63 chars)
                  </span>
                  <input
                    type="text"
                    value={config.wifi_pass}
                    onChange={(e) => onUpdateConfig({ wifi_pass: e.target.value })}
                    className="w-full rounded-lg bg-slate-900 border border-slate-700 px-2.5 py-2 font-mono text-slate-100"
                  />
                </label>
              </div>

              {!configValidation.ok && (
                <div className="rounded-lg bg-rose-500/15 border border-rose-500/40 px-3 py-2 text-xs text-rose-200">
                  Validation issue on <strong>{configValidation.field}</strong>:{' '}
                  {configValidation.detail}
                </div>
              )}
            </div>
          ) : (
            <div className="rounded-xl bg-emerald-500/8 border border-emerald-500/30 p-4 text-xs text-emerald-200 space-y-1.5">
              <div className="font-semibold text-emerald-100">
                Non-Destructive Upgrade Active (0x009000 Skipped)
              </div>
              <p className="text-emerald-200/85 leading-relaxed">
                Only sectors spanned by <code className="text-emerald-100">bootloader.bin</code>,{' '}
                <code className="text-emerald-100">partitions.bin</code>,{' '}
                <code className="text-emerald-100">otadata</code>, and{' '}
                <code className="text-emerald-100">firmware.bin</code> are erased. Your{' '}
                <code className="text-emerald-100">&quot;r2mote&quot;</code>,{' '}
                <code className="text-emerald-100">&quot;bp32&quot;</code>, and{' '}
                <code className="text-emerald-100">&quot;btstack&quot;</code> NVS namespaces at{' '}
                <code className="text-emerald-100">0x9000</code> and LittleFS files remain 100%
                intact.
              </p>
            </div>
          )}
        </section>
      </div>

      {/* Bottom Row: Unified Multi-Offset Flash Plan Table + Execute USB Flash */}
      <section className="rounded-2xl bg-[#0c1322]/90 border border-slate-800 p-5 space-y-4">
        <div className="flex flex-wrap items-center justify-between gap-3">
          <div>
            <h3 className="text-sm font-semibold text-slate-100 flex items-center gap-2">
              <HardDrive className="w-4 h-4 text-sky-400" />
              Multi-Offset USB Flash Map ({ESPTOOL_ENGINE_NAME})
            </h3>
            <p className="text-xs text-slate-400">
              Identical partition offsets across 4 MB Stage 1 and 8 MB Stage 2 dual-OTA layouts (
              <code className="text-sky-300">0x{FLASH_OFFSETS.NVS.toString(16).toUpperCase()}</code>{' '}
              NVS,{' '}
              <code className="text-sky-300">
                0x{FLASH_OFFSETS.APP0.toString(16).toUpperCase()}
              </code>{' '}
              app0)
            </p>
          </div>

          <div className="flex flex-wrap items-center gap-2.5">
            <label className="flex items-center gap-1.5 text-xs text-slate-400">
              <span>Baud:</span>
              <select
                value={baudRate}
                onChange={(e) => setBaudRate(Number(e.target.value))}
                className="rounded-lg bg-slate-900 border border-slate-700 px-2 py-1.5 font-mono text-xs text-slate-200"
              >
                <option value={921600}>921,600</option>
                <option value={460800}>460,800 (Recommended)</option>
                <option value={115200}>115,200 (Safe Cable)</option>
              </select>
            </label>

            <button
              type="button"
              disabled={
                flashing ||
                (installMode === 'clean_install' && !configValidation.ok) ||
                (sourceMode === 'local' && activeLocalSentinel?.ok === false)
              }
              onClick={handleStartUsbFlash}
              className="inline-flex items-center gap-2 px-5 py-2.5 rounded-xl bg-gradient-to-r from-sky-500 to-cyan-400 hover:from-sky-400 hover:to-cyan-300 text-slate-950 font-bold text-sm shadow-[0_0_24px_rgba(56,189,248,0.3)] disabled:opacity-45 disabled:cursor-not-allowed transition"
            >
              {flashing ? (
                <>
                  <RefreshCw className="w-4 h-4 animate-spin" />
                  Flashing ({progressPct}%)...
                </>
              ) : (
                <>
                  <Zap className="w-4 h-4" />
                  {installMode === 'clean_install'
                    ? `Flash ${role} + 20 KB nvs.bin`
                    : `Update ${role} Firmware Only`}
                </>
              )}
            </button>
          </div>
        </div>

        {!isWebSerialSupported() && (
          <div className="rounded-xl bg-amber-500/10 border border-amber-500/30 p-3 text-xs text-amber-200 flex items-center gap-2">
            <Upload className="w-4 h-4 text-amber-400 shrink-0" />
            <span>
              WebSerial requires desktop Chrome/Edge 89+ or Android Chrome. You can still synthesize
              &amp; download standalone <code className="text-amber-100">nvs.bin</code> files or
              connect via Maintenance Wi-Fi in Tab 3 from any browser.
            </span>
          </div>
        )}

        {/* Offset Table */}
        <div className="overflow-x-auto rounded-xl border border-slate-800">
          <table className="w-full text-left text-xs">
            <thead className="bg-slate-950/90 text-slate-400 uppercase font-mono text-[11px]">
              <tr>
                <th className="py-2.5 px-3">Flash Offset</th>
                <th className="py-2.5 px-3">Partition</th>
                <th className="py-2.5 px-3">Artifact</th>
                <th className="py-2.5 px-3">Size</th>
                <th className="py-2.5 px-3">Action</th>
                <th className="py-2.5 px-3">Details</th>
              </tr>
            </thead>
            <tbody className="divide-y divide-slate-800/80 bg-slate-900/40">
              {plannedOffsets.map((row) => (
                <tr
                  key={row.offset}
                  className={row.included ? 'text-slate-200' : 'text-slate-500 bg-slate-950/40'}
                >
                  <td className="py-2 px-3 font-mono text-sky-300">{row.offset}</td>
                  <td className="py-2 px-3 font-medium">{row.partition}</td>
                  <td className="py-2 px-3 font-mono">{row.file}</td>
                  <td className="py-2 px-3 font-mono">{row.size}</td>
                  <td className="py-2 px-3">
                    {row.included ? (
                      <span className="px-2 py-0.5 rounded bg-sky-500/15 text-sky-300 font-mono text-[11px]">
                        WRITE
                      </span>
                    ) : (
                      <span className="px-2 py-0.5 rounded bg-emerald-500/15 text-emerald-300 font-mono text-[11px]">
                        PRESERVE
                      </span>
                    )}
                  </td>
                  <td className="py-2 px-3 text-slate-400">{row.note}</td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>

        {/* Progress Bar & Status Alerts */}
        {(flashing || progressPct > 0) && (
          <div className="space-y-1.5">
            <div className="flex justify-between text-xs font-mono text-slate-300">
              <span>{progressLabel}</span>
              <span>{progressPct}%</span>
            </div>
            <div className="h-2.5 w-full rounded-full bg-slate-900 overflow-hidden border border-slate-800">
              <div
                className="h-full bg-gradient-to-r from-sky-500 to-emerald-400 transition-all duration-200"
                style={{ width: `${progressPct}%` }}
              />
            </div>
          </div>
        )}

        {flashError && (
          <div className="rounded-xl bg-rose-500/12 border border-rose-500/40 p-3.5 text-xs text-rose-200 flex items-start gap-2.5">
            <ShieldAlert className="w-4 h-4 text-rose-400 shrink-0 mt-0.5" />
            <div>
              <strong className="text-rose-100">Flash Aborted Safely:</strong> {flashError}
            </div>
          </div>
        )}

        {flashSuccess && (
          <div className="rounded-xl bg-emerald-500/12 border border-emerald-500/40 p-3.5 text-xs text-emerald-200 flex items-start gap-2.5">
            <CheckCircle2 className="w-4 h-4 text-emerald-400 shrink-0 mt-0.5" />
            <div>{flashSuccess}</div>
          </div>
        )}

        {flashLogs.length > 0 && (
          <div className="rounded-xl bg-slate-950 border border-slate-800 p-3 max-h-44 overflow-y-auto font-mono text-[11px] text-slate-300 space-y-0.5">
            {flashLogs.map((ln, idx) => (
              <div key={idx}>{ln}</div>
            ))}
          </div>
        )}
      </section>
    </div>
  );
};
