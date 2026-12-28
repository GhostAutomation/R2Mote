import React, { useEffect, useMemo, useRef, useState } from 'react';
import {
  Activity,
  BatteryCharging,
  CheckCircle2,
  ChevronDown,
  ChevronUp,
  Download,
  FileJson,
  Gamepad2,
  Play,
  Power,
  Radio,
  RefreshCw,
  Save,
  ShieldAlert,
  Terminal,
  Upload,
  Usb,
  Vibrate,
  Volume2,
  Wifi,
} from 'lucide-react';
import {
  AXIS_INVERT_BITS,
  C2B5_CAN_BOARDS,
  CAN_KBPS_OPTIONS,
  CAN_RATE_HZ_OPTIONS,
  DISPLAY_ROTATIONS,
  DISPLAY_TYPES,
  R2_BUTTONS,
  RUMBLE_CMD_LABELS,
  SERIAL_MODES,
  TELEM_RATIO_OPTIONS,
  TX_PWR_MW_OPTIONS,
  type BatteryPackSnapshot,
  type BoardRole,
  type FirmwareInfoSnapshot,
  type R2MoteConfig,
  type SystemStatusSnapshot,
  validateConfig,
} from '../types/r2mote';
import { parseNvsPartition, synthesizeNvsPartition } from '../lib/nvsBinary';
import { exportConfigProfileJson, importConfigProfileJson } from '../lib/protocol';
import { readBrowserFileBytes, triggerBrowserDownload } from '../lib/pwaCache';
import { validateFirmwareSentinel } from '../lib/sentinel';
import {
  type ConsoleLogEntry,
  DemoSimulationTransport,
  MAINTENANCE_HOST_PRESETS,
  MaintenanceHttpTransport,
  type R2MoteTransportClient,
  type TransportKind,
  WebSerialR2MoteTransport,
} from '../lib/transport';

interface ConfigureTabProps {
  role: BoardRole;
  onChangeRole: (role: BoardRole) => void;
  config: R2MoteConfig;
  onReplaceConfig: (cfg: R2MoteConfig) => void;
  onUpdateConfig: (patch: Partial<R2MoteConfig>) => void;
  activeClient: R2MoteTransportClient | null;
  onSetActiveClient: (
    client: R2MoteTransportClient | null,
    info: FirmwareInfoSnapshot | null
  ) => void;
  connectedInfo: FirmwareInfoSnapshot | null;
}

const StickPadVisualizer: React.FC<{
  title: string;
  x: number;
  y: number;
  accentClass?: string;
}> = ({ title, x, y, accentClass = 'bg-sky-400' }) => {
  const normX = Math.max(-1, Math.min(1, x / 32767));
  const normY = Math.max(-1, Math.min(1, y / 32767));
  const leftPct = 50 + normX * 44;
  const topPct = 50 + normY * 44;

  return (
    <div className="space-y-1.5">
      <div className="flex items-center justify-between text-[11px] font-mono text-slate-400">
        <span>{title}</span>
        <span className="text-slate-200">
          X:{x >= 0 ? `+${x}` : x} · Y:{y >= 0 ? `+${y}` : y}
        </span>
      </div>
      <div className="relative aspect-square w-full max-w-[156px] mx-auto rounded-xl bg-slate-950 border border-slate-800 overflow-hidden">
        {/* Crosshair */}
        <div className="absolute inset-x-0 top-1/2 h-px bg-slate-800" />
        <div className="absolute inset-y-0 left-1/2 w-px bg-slate-800" />
        <div className="absolute inset-4 rounded-full border border-dashed border-slate-800/80" />
        {/* Dot */}
        <div
          className={`absolute w-3.5 h-3.5 -ml-[7px] -mt-[7px] rounded-full ${accentClass} shadow-[0_0_12px_rgba(56,189,248,0.85)] transition-transform duration-75`}
          style={{ left: `${leftPct}%`, top: `${topPct}%` }}
        />
      </div>
    </div>
  );
};

const BatteryCard: React.FC<{ label: string; pack?: BatteryPackSnapshot }> = ({
  label,
  pack,
}) => {
  if (!pack || !pack.present) {
    return (
      <div className="rounded-lg bg-slate-950/70 border border-slate-800/80 p-2.5 text-xs text-slate-500">
        <div className="font-mono text-[11px]">{label}</div>
        <div className="font-semibold mt-0.5">Absent / Unmonitored</div>
      </div>
    );
  }
  const levelNames = ['LOW', 'MED', 'HIGH', 'UNK'];
  const levelBadge =
    pack.level === 0
      ? 'bg-rose-500/20 text-rose-300'
      : pack.level === 1
      ? 'bg-amber-500/20 text-amber-300'
      : 'bg-emerald-500/20 text-emerald-300';

  return (
    <div className="rounded-lg bg-slate-950/90 border border-slate-800 p-2.5 text-xs space-y-1">
      <div className="flex items-center justify-between">
        <span className="font-mono text-[11px] text-slate-400">{label}</span>
        <span className={`px-1.5 py-0.5 rounded font-mono text-[10px] ${levelBadge}`}>
          {levelNames[pack.level] ?? 'UNK'}
        </span>
      </div>
      <div className="flex items-baseline justify-between font-mono">
        <span className="text-sm font-bold text-slate-100">
          {pack.pct <= 100 ? `${pack.pct}%` : '—%'}
        </span>
        <span className="text-[11px] text-slate-400">
          {pack.mv > 0 ? `${(pack.mv / 1000).toFixed(2)} V` : 'Discrete'}
        </span>
      </div>
    </div>
  );
};

export const ConfigureTab: React.FC<ConfigureTabProps> = ({
  role,
  onChangeRole,
  config,
  onReplaceConfig,
  onUpdateConfig,
  activeClient,
  onSetActiveClient,
  connectedInfo,
}) => {
  const [selectedTransport, setSelectedTransport] = useState<TransportKind>('usb_webserial');
  const [wifiEndpoint, setWifiEndpoint] = useState<string>(MAINTENANCE_HOST_PRESETS[0].value);
  const [connecting, setConnecting] = useState(false);
  const [saving, setSaving] = useState(false);
  const [rumbleTesting, setRumbleTesting] = useState(false);
  const [liveStatus, setLiveStatus] = useState<SystemStatusSnapshot | null>(null);
  const [bannerMsg, setBannerMsg] = useState<{
    type: 'ok' | 'err' | 'info';
    text: string;
  } | null>(null);

  // Wi-Fi OTA Firmware Upload state
  const [otaFile, setOtaFile] = useState<{ name: string; bytes: Uint8Array } | null>(null);
  const [otaProgress, setOtaProgress] = useState<number>(0);
  const [otaUploading, setOtaUploading] = useState(false);

  // Raw WebSerial / Transport Console Drawer
  const [consoleOpen, setConsoleOpen] = useState(false);
  const [consoleLogs, setConsoleLogs] = useState<ConsoleLogEntry[]>([]);
  const [showTier2Fields, setShowTier2Fields] = useState(false);
  const logSeqRef = useRef(1);

  const pushConsoleLog = (entry: Omit<ConsoleLogEntry, 'id'>) => {
    const id = logSeqRef.current++;
    setConsoleLogs((prev) => [...prev.slice(-240), { id, ...entry }]);
  };

  // Poll GET_STATUS while connected
  useEffect(() => {
    if (!activeClient) {
      setLiveStatus(null);
      return;
    }
    let cancelled = false;
    const pollMs = activeClient.kind === 'demo_sim' ? 100 : 250;

    const tick = async () => {
      try {
        const st = await activeClient.getStatus();
        if (!cancelled) setLiveStatus(st);
      } catch {
        // Ignore transient status poll misses
      }
    };

    tick();
    const timer = setInterval(tick, pollMs);
    return () => {
      cancelled = true;
      clearInterval(timer);
    };
  }, [activeClient]);

  const configValidation = useMemo(() => validateConfig(config), [config]);

  const handleConnect = async (overrideKind?: TransportKind) => {
    const kind = overrideKind ?? selectedTransport;
    setBannerMsg(null);
    setConnecting(true);

    try {
      if (activeClient) {
        await activeClient.disconnect();
        onSetActiveClient(null, null);
      }

      let client: R2MoteTransportClient;
      if (kind === 'usb_webserial') {
        client = new WebSerialR2MoteTransport(pushConsoleLog);
      } else if (kind === 'wifi_http') {
        client = new MaintenanceHttpTransport(wifiEndpoint, pushConsoleLog);
      } else {
        client = new DemoSimulationTransport(role, pushConsoleLog);
      }

      const info = await client.connect();
      const deviceCfg = await client.getConfig();
      onChangeRole(info.role);
      onReplaceConfig(deviceCfg);
      onSetActiveClient(client, info);
      setBannerMsg({
        type: 'ok',
        text: `Connected to ${info.role} v${info.fw_version} (${info.mode} mode) via ${client.endpointLabel}. Loaded all 26 NVS keys.`,
      });
    } catch (err) {
      setBannerMsg({
        type: 'err',
        text: err instanceof Error ? err.message : String(err),
      });
    } finally {
      setConnecting(false);
    }
  };

  const handleDisconnect = async () => {
    if (!activeClient) return;
    await activeClient.disconnect();
    onSetActiveClient(null, null);
    setLiveStatus(null);
    setBannerMsg({ type: 'info', text: 'Disconnected from board.' });
  };

  const handleCommitNvs = async () => {
    setBannerMsg(null);
    const vr = validateConfig(config);
    if (!vr.ok) {
      setBannerMsg({
        type: 'err',
        text: `Invalid ${vr.field}: ${vr.detail}`,
      });
      return;
    }
    if (!activeClient) {
      setBannerMsg({
        type: 'info',
        text: 'Configuration validated locally! Connect via USB WebSerial / Maintenance Wi-Fi to commit live, or export .json / nvs.bin.',
      });
      return;
    }

    try {
      setSaving(true);
      const updated = await activeClient.setConfig(config);
      onReplaceConfig(updated);
      setBannerMsg({
        type: 'ok',
        text: 'Committed all 26 keys to NVS (0x9000) in < 100 ms! Deadzones, Convention Lock, Rumble toggles, and Failsafe applied live.',
      });
    } catch (err) {
      setBannerMsg({
        type: 'err',
        text: err instanceof Error ? err.message : String(err),
      });
    } finally {
      setSaving(false);
    }
  };

  const handleTestRumble = async () => {
    if (!activeClient) {
      setBannerMsg({
        type: 'info',
        text: 'Connect to R2Mote Lite over USB WebSerial (or enable Demo Simulation) to trigger a live haptic test pulse.',
      });
      return;
    }
    try {
      setRumbleTesting(true);
      const res = await activeClient.testRumble({ weak: 180, strong: 180, duration_ms: 200 });
      if (res.mode === 'maintenance' && !res.triggered) {
        setBannerMsg({
          type: 'info',
          text: 'Maintenance Wi-Fi skips Bluetooth/Bluepad32 to free ESP32 DRAM; test live controller vibration over USB WebSerial in Normal Mode.',
        });
      } else {
        setBannerMsg({
          type: 'ok',
          text: `Sent 200 ms TEST_RUMBLE pulse (gamepad_connected=${Boolean(
            res.gamepad_connected
          )}).`,
        });
      }
    } catch (err) {
      setBannerMsg({
        type: 'err',
        text: err instanceof Error ? err.message : String(err),
      });
    } finally {
      setRumbleTesting(false);
    }
  };

  const handleOtaUpload = async () => {
    if (!activeClient?.uploadOtaFirmware || !otaFile) return;
    const expectedRole = connectedInfo?.role ?? role;
    setBannerMsg(null);
    setOtaUploading(true);
    setOtaProgress(0);
    try {
      await activeClient.uploadOtaFirmware(otaFile.bytes, expectedRole, (pct) =>
        setOtaProgress(pct)
      );
      setBannerMsg({
        type: 'ok',
        text: `Wi-Fi OTA update complete! ${expectedRole} is rebooting into newly flashed slot (${
          connectedInfo?.next_ota_partition ?? 'app1'
        }) with hardware self-test rollback protection.`,
      });
    } catch (err) {
      setBannerMsg({
        type: 'err',
        text: err instanceof Error ? err.message : String(err),
      });
    } finally {
      setOtaUploading(false);
    }
  };

  const otaSentinelPreview = useMemo(() => {
    if (!otaFile) return null;
    return validateFirmwareSentinel(otaFile.bytes, connectedInfo?.role ?? role);
  }, [otaFile, connectedInfo, role]);

  const toggleAxisBit = (mask: number) => {
    onUpdateConfig({ axis_inv_mask: config.axis_inv_mask ^ mask });
  };

  const togglePwmBit = (mask: number) => {
    onUpdateConfig({ pwm_en_mask: config.pwm_en_mask ^ mask });
  };

  const gp = liveStatus?.gamepad;
  const tel = liveStatus?.telemetry;

  return (
    <div className="space-y-6">
      {/* Unified Transport Connection Bar */}
      <section className="rounded-2xl bg-[#0c1322]/90 border border-slate-800 p-5 space-y-4">
        <div className="flex flex-wrap items-center justify-between gap-3">
          <div className="flex flex-wrap items-center gap-2">
            <button
              type="button"
              onClick={() => setSelectedTransport('usb_webserial')}
              className={`inline-flex items-center gap-1.5 px-3 py-1.5 rounded-xl border text-xs font-semibold transition ${
                selectedTransport === 'usb_webserial'
                  ? 'bg-sky-500/20 border-sky-400 text-sky-200'
                  : 'bg-slate-900 border-slate-800 text-slate-400 hover:text-slate-200'
              }`}
            >
              <Usb className="w-3.5 h-3.5" />
              USB WebSerial (115,200)
            </button>

            <button
              type="button"
              onClick={() => setSelectedTransport('wifi_http')}
              className={`inline-flex items-center gap-1.5 px-3 py-1.5 rounded-xl border text-xs font-semibold transition ${
                selectedTransport === 'wifi_http'
                  ? 'bg-sky-500/20 border-sky-400 text-sky-200'
                  : 'bg-slate-900 border-slate-800 text-slate-400 hover:text-slate-200'
              }`}
            >
              <Wifi className="w-3.5 h-3.5" />
              Maintenance Mode Wi-Fi
            </button>

            <button
              type="button"
              onClick={() => {
                setSelectedTransport('demo_sim');
                if (activeClient?.kind !== 'demo_sim') {
                  handleConnect('demo_sim');
                }
              }}
              className={`inline-flex items-center gap-1.5 px-3 py-1.5 rounded-xl border text-xs font-semibold transition ${
                activeClient?.kind === 'demo_sim' || selectedTransport === 'demo_sim'
                  ? 'bg-amber-500/20 border-amber-400 text-amber-200'
                  : 'bg-slate-900 border-slate-800 text-slate-400 hover:text-slate-200'
              }`}
            >
              <Play className="w-3.5 h-3.5" />
              Offline Demo Simulation
            </button>
          </div>

          <div className="flex flex-wrap items-center gap-2">
            {selectedTransport === 'wifi_http' && !activeClient && (
              <div className="flex flex-wrap items-center gap-1.5">
                <select
                  aria-label="Maintenance Preset"
                  value={
                    MAINTENANCE_HOST_PRESETS.some((p) => p.value === wifiEndpoint)
                      ? wifiEndpoint
                      : 'custom'
                  }
                  onChange={(e) => {
                    if (e.target.value !== 'custom') setWifiEndpoint(e.target.value);
                  }}
                  className="rounded-lg bg-slate-950 border border-slate-700 px-2.5 py-1.5 text-xs text-slate-200"
                >
                  {MAINTENANCE_HOST_PRESETS.map((p) => (
                    <option key={p.value} value={p.value}>
                      {p.label}
                    </option>
                  ))}
                  <option value="custom">Custom IP / Hostname</option>
                </select>
                <input
                  type="text"
                  value={wifiEndpoint}
                  onChange={(e) => setWifiEndpoint(e.target.value)}
                  placeholder="http://10.0.0.1"
                  className="w-44 rounded-lg bg-slate-950 border border-slate-700 px-2.5 py-1.5 text-xs font-mono text-slate-100"
                />
              </div>
            )}

            {!activeClient ? (
              <button
                type="button"
                disabled={connecting}
                onClick={() => handleConnect()}
                className="inline-flex items-center gap-2 px-4 py-2 rounded-xl bg-sky-500 hover:bg-sky-400 text-slate-950 font-bold text-xs shadow-[0_0_16px_rgba(56,189,248,0.25)] disabled:opacity-50"
              >
                <RefreshCw className={`w-3.5 h-3.5 ${connecting ? 'animate-spin' : ''}`} />
                {connecting ? 'Connecting...' : 'Connect Board'}
              </button>
            ) : (
              <>
                <button
                  type="button"
                  onClick={async () => {
                    const fresh = await activeClient.getConfig();
                    onReplaceConfig(fresh);
                    setBannerMsg({ type: 'info', text: 'Reloaded active NVS config from board.' });
                  }}
                  className="inline-flex items-center gap-1.5 px-3 py-1.5 rounded-lg bg-slate-900 hover:bg-slate-800 border border-slate-700 text-xs text-slate-200"
                >
                  <RefreshCw className="w-3.5 h-3.5" />
                  Reload NVS
                </button>
                {activeClient.enterMaintenanceMode && connectedInfo?.mode === 'normal' && (
                  <button
                    type="button"
                    onClick={async () => {
                      await activeClient.enterMaintenanceMode!();
                      setBannerMsg({
                        type: 'info',
                        text: 'Board warm-rebooting (<300 ms) into Wi-Fi Maintenance Mode (10.0.0.1).',
                      });
                    }}
                    className="inline-flex items-center gap-1.5 px-3 py-1.5 rounded-lg bg-slate-900 hover:bg-slate-800 border border-slate-700 text-xs text-amber-300"
                  >
                    <Wifi className="w-3.5 h-3.5" />
                    Enter Maintenance AP
                  </button>
                )}
                <button
                  type="button"
                  onClick={async () => {
                    await activeClient.reboot();
                    setBannerMsg({ type: 'info', text: 'Sent clean REBOOT command.' });
                  }}
                  className="inline-flex items-center gap-1.5 px-3 py-1.5 rounded-lg bg-slate-900 hover:bg-slate-800 border border-slate-700 text-xs text-slate-300"
                >
                  <Power className="w-3.5 h-3.5" />
                  Reboot
                </button>
                <button
                  type="button"
                  onClick={handleDisconnect}
                  className="inline-flex items-center gap-1.5 px-3 py-1.5 rounded-lg bg-rose-500/15 hover:bg-rose-500/25 border border-rose-500/35 text-xs text-rose-200 font-semibold"
                >
                  Disconnect
                </button>
              </>
            )}
          </div>
        </div>

        {/* Profile Import/Export + Standalone nvs.bin Synthesis Bar */}
        <div className="flex flex-wrap items-center justify-between gap-2 pt-3 border-t border-slate-800/80 text-xs">
          <div className="flex flex-wrap items-center gap-2">
            <button
              type="button"
              disabled={!configValidation.ok}
              onClick={() => {
                const json = exportConfigProfileJson(config, role);
                triggerBrowserDownload(
                  json,
                  `r2mote-${role === 'R2MOTE_LITE' ? 'lite' : 'rx'}-profile.json`,
                  'application/json'
                );
              }}
              className="inline-flex items-center gap-1.5 px-3 py-1.5 rounded-lg bg-slate-900 hover:bg-slate-800 border border-slate-700 text-slate-200 disabled:opacity-45"
            >
              <FileJson className="w-3.5 h-3.5 text-sky-400" />
              Export .json Profile
            </button>

            <label className="inline-flex items-center gap-1.5 px-3 py-1.5 rounded-lg bg-slate-900 hover:bg-slate-800 border border-slate-700 text-slate-200 cursor-pointer">
              <Upload className="w-3.5 h-3.5 text-sky-400" />
              Import .json Profile
              <input
                type="file"
                accept=".json,application/json"
                className="hidden"
                onChange={async (e) => {
                  const f = e.target.files?.[0];
                  if (!f) return;
                  const txt = await f.text();
                  const res = importConfigProfileJson(txt, role);
                  if (!res.ok || !res.config) {
                    setBannerMsg({
                      type: 'err',
                      text: `Profile import failed: ${res.error ?? 'invalid profile'}`,
                    });
                  } else {
                    if (res.targetRole) onChangeRole(res.targetRole);
                    onReplaceConfig(res.config);
                    setBannerMsg({
                      type: 'ok',
                      text: `Imported and validated "${f.name}" cleanly.`,
                    });
                  }
                  e.target.value = '';
                }}
              />
            </label>

            <button
              type="button"
              disabled={!configValidation.ok}
              onClick={() => {
                const nvsBytes = synthesizeNvsPartition(config);
                triggerBrowserDownload(
                  nvsBytes,
                  `r2mote-${role === 'R2MOTE_LITE' ? 'lite' : 'rx'}-nvs.bin`
                );
              }}
              className="inline-flex items-center gap-1.5 px-3 py-1.5 rounded-lg bg-slate-900 hover:bg-slate-800 border border-slate-700 text-amber-300 font-mono disabled:opacity-45"
            >
              <Download className="w-3.5 h-3.5" />
              Synthesize Standalone nvs.bin (20 KB)
            </button>

            <label className="inline-flex items-center gap-1.5 px-3 py-1.5 rounded-lg bg-slate-900 hover:bg-slate-800 border border-slate-700 text-slate-300 cursor-pointer">
              <Upload className="w-3.5 h-3.5 text-amber-400" />
              Inspect nvs.bin
              <input
                type="file"
                accept=".bin"
                className="hidden"
                onChange={async (e) => {
                  const f = e.target.files?.[0];
                  if (!f) return;
                  try {
                    const bytes = await readBrowserFileBytes(f);
                    const decoded = parseNvsPartition(bytes);
                    onUpdateConfig(decoded);
                    setBannerMsg({
                      type: 'ok',
                      text: `Decoded ${Object.keys(decoded).length} "r2mote" keys from ${f.name} (${bytes.length.toLocaleString()} B).`,
                    });
                  } catch (err) {
                    setBannerMsg({
                      type: 'err',
                      text: err instanceof Error ? err.message : String(err),
                    });
                  }
                  e.target.value = '';
                }}
              />
            </label>
          </div>

          <button
            type="button"
            disabled={saving || !configValidation.ok}
            onClick={handleCommitNvs}
            className="inline-flex items-center gap-2 px-4 py-2 rounded-xl bg-gradient-to-r from-emerald-500 to-teal-400 hover:from-emerald-400 hover:to-teal-300 text-slate-950 font-bold text-xs shadow-[0_0_18px_rgba(16,185,129,0.28)] disabled:opacity-45"
          >
            <Save className="w-3.5 h-3.5" />
            {saving
              ? 'Saving to NVS...'
              : activeClient
              ? 'Save & Apply Live to NVS (<100 ms)'
              : 'Validate Config Staged Locally'}
          </button>
        </div>

        {bannerMsg && (
          <div
            className={`rounded-xl p-3 border text-xs flex items-start gap-2.5 ${
              bannerMsg.type === 'ok'
                ? 'bg-emerald-500/12 border-emerald-500/35 text-emerald-200'
                : bannerMsg.type === 'err'
                ? 'bg-rose-500/12 border-rose-500/40 text-rose-200'
                : 'bg-sky-500/12 border-sky-500/35 text-sky-200'
            }`}
          >
            {bannerMsg.type === 'err' ? (
              <ShieldAlert className="w-4 h-4 text-rose-400 shrink-0 mt-0.5" />
            ) : (
              <CheckCircle2 className="w-4 h-4 text-emerald-400 shrink-0 mt-0.5" />
            )}
            <div>{bannerMsg.text}</div>
          </div>
        )}

        {/* Maintenance Wi-Fi Streaming OTA Firmware Update Panel */}
        {activeClient?.uploadOtaFirmware && (
          <div className="rounded-xl bg-slate-950/85 border border-slate-800 p-3.5 flex flex-wrap items-center justify-between gap-3 text-xs">
            <div className="space-y-0.5">
              <div className="font-semibold text-slate-100 flex items-center gap-2">
                <Wifi className="w-3.5 h-3.5 text-sky-400" />
                Maintenance Wi-Fi OTA Firmware Update (<code className="text-sky-300">POST /update</code>)
              </div>
              <div className="text-slate-400">
                Active slot: <code className="text-slate-200">{connectedInfo?.running_partition ?? 'app0'}</code>{' '}
                → Target inactive slot:{' '}
                <code className="text-emerald-300">{connectedInfo?.next_ota_partition ?? 'app1'}</code>{' '}
                (verifies <code className="text-sky-300">0xBEEFCAFE</code> @ <code className="text-sky-300">0x120</code> before flash erase)
              </div>
            </div>

            <div className="flex flex-wrap items-center gap-2">
              <label className="px-3 py-1.5 rounded-lg bg-slate-900 hover:bg-slate-800 border border-slate-700 text-slate-200 cursor-pointer font-mono">
                {otaFile ? otaFile.name : 'Select firmware.bin...'}
                <input
                  type="file"
                  accept=".bin"
                  className="hidden"
                  onChange={async (e) => {
                    const f = e.target.files?.[0];
                    if (f) {
                      setOtaFile({ name: f.name, bytes: await readBrowserFileBytes(f) });
                    }
                  }}
                />
              </label>

              {otaSentinelPreview && (
                <span
                  className={`px-2 py-1 rounded font-mono text-[11px] ${
                    otaSentinelPreview.ok
                      ? 'bg-emerald-500/15 text-emerald-300'
                      : 'bg-rose-500/15 text-rose-300'
                  }`}
                >
                  {otaSentinelPreview.ok
                    ? `${otaSentinelPreview.sentinel?.role} v${otaSentinelPreview.sentinel?.fwVersion} OK`
                    : 'ROLE MISMATCH BLOCKED'}
                </span>
              )}

              <button
                type="button"
                disabled={!otaFile || !otaSentinelPreview?.ok || otaUploading}
                onClick={handleOtaUpload}
                className="px-3.5 py-1.5 rounded-lg bg-sky-500 hover:bg-sky-400 text-slate-950 font-bold disabled:opacity-40"
              >
                {otaUploading ? `Uploading ${otaProgress}%...` : 'Stream OTA Update'}
              </button>
            </div>
          </div>
        )}
      </section>

      {/* Real-Time Diagnostics Dashboard */}
      <section className="rounded-2xl bg-[#0c1322]/90 border border-slate-800 p-5 space-y-5">
        <div className="flex flex-wrap items-center justify-between gap-2">
          <div className="flex items-center gap-2">
            <Activity className="w-4 h-4 text-sky-400" />
            <h2 className="text-base font-semibold text-slate-100">
              Real-Time Link, Gamepad, &amp; C2B5 Droid Telemetry Dashboard
            </h2>
          </div>

          {!activeClient ? (
            <button
              type="button"
              onClick={() => {
                setSelectedTransport('demo_sim');
                handleConnect('demo_sim');
              }}
              className="inline-flex items-center gap-1.5 px-3 py-1 rounded-lg bg-amber-500/15 hover:bg-amber-500/25 border border-amber-500/35 text-xs text-amber-200 font-medium"
            >
              <Play className="w-3.5 h-3.5" />
              Preview Live Telemetry with Demo Simulation
            </button>
          ) : (
            <div className="flex flex-wrap items-center gap-2 text-xs font-mono">
              <span
                className={`px-2 py-0.5 rounded font-bold ${
                  liveStatus?.failsafe_active
                    ? 'bg-rose-500/20 text-rose-300 border border-rose-500/40'
                    : liveStatus?.armed
                    ? 'bg-emerald-500/20 text-emerald-300 border border-emerald-500/40'
                    : 'bg-slate-800 text-slate-300'
                }`}
              >
                {liveStatus?.failsafe_active
                  ? 'FAILSAFE CUTOFF'
                  : liveStatus?.armed
                  ? 'ARMED'
                  : 'DISARMED'}
              </span>
              <span className="px-2 py-0.5 rounded bg-slate-900 border border-slate-800 text-sky-300">
                LQ: {liveStatus?.rf_lq_pct ?? 0}% · RSSI: {liveStatus?.rf_rssi_dbm ?? -120} dBm
              </span>
              <span className="px-2 py-0.5 rounded bg-slate-900 border border-slate-800 text-slate-300">
                Heap: {((liveStatus?.free_heap_bytes ?? 0) / 1024).toFixed(0)} KB free
              </span>
            </div>
          )}
        </div>

        <div className="grid grid-cols-1 lg:grid-cols-12 gap-5">
          {/* Left: Dual 2D Stick Visualizers + LT/RT Proportional Triggers */}
          <div className="lg:col-span-5 rounded-xl bg-slate-950/70 border border-slate-800 p-4 space-y-4">
            <div className="flex items-center justify-between text-xs">
              <span className="font-semibold text-slate-200 flex items-center gap-1.5">
                <Gamepad2 className="w-4 h-4 text-sky-400" />
                Gamepad Axes &amp; Triggers
              </span>
              <span className="font-mono text-[11px] text-slate-400">
                {gp?.connected
                  ? `${gp.transport.toUpperCase()} · Bat ${
                      gp.battery_pct <= 100 ? `${gp.battery_pct}%` : 'N/A'
                    } · ${gp.age_ms}ms`
                  : 'Disconnected'}
              </span>
            </div>

            <div className="grid grid-cols-2 gap-4">
              <StickPadVisualizer title="Left Stick (LX/LY)" x={gp?.lx ?? 0} y={gp?.ly ?? 0} />
              <StickPadVisualizer
                title="Right Stick (RX/RY)"
                x={gp?.rx ?? 0}
                y={gp?.ry ?? 0}
                accentClass="bg-amber-400"
              />
            </div>

            {/* Proportional 10-bit LT / RT Trigger Bars */}
            <div className="grid grid-cols-2 gap-3 pt-1 text-xs font-mono">
              <div className="space-y-1">
                <div className="flex justify-between text-[11px] text-slate-400">
                  <span>LT / L2 (CH5)</span>
                  <span className="text-sky-300">{gp?.lt ?? 0} / 1023</span>
                </div>
                <div className="h-2 rounded-full bg-slate-900 overflow-hidden border border-slate-800">
                  <div
                    className="h-full bg-sky-400 transition-all duration-75"
                    style={{ width: `${((gp?.lt ?? 0) / 1023) * 100}%` }}
                  />
                </div>
              </div>

              <div className="space-y-1">
                <div className="flex justify-between text-[11px] text-slate-400">
                  <span>RT / R2 (CH6)</span>
                  <span className="text-amber-300">{gp?.rt ?? 0} / 1023</span>
                </div>
                <div className="h-2 rounded-full bg-slate-900 overflow-hidden border border-slate-800">
                  <div
                    className="h-full bg-amber-400 transition-all duration-75"
                    style={{ width: `${((gp?.rt ?? 0) / 1023) * 100}%` }}
                  />
                </div>
              </div>
            </div>

            {/* 16-Button Lossless Bitmask Matrix */}
            <div className="space-y-1.5">
              <div className="flex justify-between text-[11px] font-mono text-slate-400">
                <span>16-Button Atomic Chord Mask (CH7/CH8)</span>
                <span className="text-sky-300">
                  0x{(gp?.buttons ?? 0).toString(16).toUpperCase().padStart(4, '0')}
                </span>
              </div>
              <div className="grid grid-cols-4 gap-1.5">
                {R2_BUTTONS.map((btn) => {
                  const pressed = ((gp?.buttons ?? 0) & btn.mask) !== 0;
                  return (
                    <div
                      key={btn.bit}
                      className={`px-1.5 py-1 rounded text-center font-mono text-[10px] border transition ${
                        pressed
                          ? 'bg-sky-500/25 border-sky-400 text-sky-100 font-bold shadow-[0_0_10px_rgba(56,189,248,0.3)]'
                          : 'bg-slate-900/70 border-slate-800/90 text-slate-500'
                      }`}
                    >
                      {btn.short}
                    </div>
                  );
                })}
              </div>
            </div>
          </div>

          {/* Right: RF Link Quality, Power Rails, C2B5 CAN Nodes, Batteries, & Sound/FX */}
          <div className="lg:col-span-7 rounded-xl bg-slate-950/70 border border-slate-800 p-4 space-y-4">
            {/* RF & Board Power Row */}
            <div className="grid grid-cols-2 sm:grid-cols-4 gap-2.5 text-xs">
              <div className="rounded-lg bg-slate-900/90 border border-slate-800 p-2.5">
                <div className="text-[11px] font-mono text-slate-400 flex items-center gap-1">
                  <Radio className="w-3 h-3 text-sky-400" /> RF Link Quality
                </div>
                <div className="text-base font-mono font-bold text-slate-100 mt-0.5">
                  {liveStatus?.rf_lq_pct ?? 0}%
                </div>
                <div className="h-1.5 mt-1 rounded-full bg-slate-950 overflow-hidden">
                  <div
                    className="h-full bg-emerald-400"
                    style={{ width: `${liveStatus?.rf_lq_pct ?? 0}%` }}
                  />
                </div>
              </div>

              <div className="rounded-lg bg-slate-900/90 border border-slate-800 p-2.5">
                <div className="text-[11px] font-mono text-slate-400">RF RSSI</div>
                <div className="text-base font-mono font-bold text-slate-100 mt-0.5">
                  {liveStatus?.rf_rssi_dbm ?? -120} dBm
                </div>
                <div className="text-[10px] text-slate-500 font-mono mt-0.5">
                  2.4 GHz EU_CE_2400
                </div>
              </div>

              <div className="rounded-lg bg-slate-900/90 border border-slate-800 p-2.5">
                <div className="text-[11px] font-mono text-slate-400 flex items-center gap-1">
                  <BatteryCharging className="w-3 h-3 text-emerald-400" /> Lite 1S Cell
                </div>
                <div className="text-base font-mono font-bold text-slate-100 mt-0.5">
                  {liveStatus && liveStatus.vbat_mv > 0
                    ? `${(liveStatus.vbat_mv / 1000).toFixed(2)} V`
                    : '— V'}
                </div>
                <div className="text-[10px] text-slate-400 font-mono mt-0.5">
                  {liveStatus && liveStatus.vbat_mv > 0 ? `${liveStatus.vbat_pct}% SoC` : 'Lite Only'}
                </div>
              </div>

              <div className="rounded-lg bg-slate-900/90 border border-slate-800 p-2.5">
                <div className="text-[11px] font-mono text-slate-400">RX Vin Rail</div>
                <div className="text-base font-mono font-bold text-amber-300 mt-0.5">
                  {liveStatus && liveStatus.rx_vin_mv > 0
                    ? `${(liveStatus.rx_vin_mv / 1000).toFixed(2)} V`
                    : '— V'}
                </div>
                <div className="text-[10px] text-slate-400 font-mono mt-0.5">11:1 ADC_PWR</div>
              </div>
            </div>

            {/* C2B5 CAN Online Board Pills */}
            <div className="space-y-2">
              <div className="flex items-center justify-between text-xs">
                <span className="font-semibold text-slate-200">
                  C2B5 CAN Bus Online Nodes (<code className="text-sky-300">0x5200</code>)
                </span>
                <span className="font-mono text-[11px] text-slate-400">
                  Mask: 0x{(tel?.online_boards_mask ?? 0).toString(16).toUpperCase().padStart(4, '0')}
                </span>
              </div>
              <div className="flex flex-wrap gap-2">
                {C2B5_CAN_BOARDS.map((node) => {
                  const online = ((tel?.online_boards_mask ?? 0) & node.mask) !== 0;
                  return (
                    <div
                      key={node.id}
                      title={node.role}
                      className={`inline-flex items-center gap-2 px-3 py-1.5 rounded-full border text-xs font-mono ${
                        online
                          ? 'bg-emerald-500/15 border-emerald-500/40 text-emerald-200'
                          : 'bg-slate-900/80 border-slate-800 text-slate-500'
                      }`}
                    >
                      <span
                        className={`w-2 h-2 rounded-full ${
                          online ? 'bg-emerald-400' : 'bg-slate-600'
                        }`}
                      />
                      <span>{node.name}</span>
                    </div>
                  );
                })}
              </div>
            </div>

            {/* C2B5 Droid Batteries (Left, Right, Dome) */}
            <div className="space-y-2">
              <div className="text-xs font-semibold text-slate-200">
                Droid Battery Packs (<code className="text-sky-300">0x5201 / 0x5202</code>)
              </div>
              <div className="grid grid-cols-1 sm:grid-cols-3 gap-2.5">
                <BatteryCard label="Left Body Pack" pack={tel?.battery_left} />
                <BatteryCard label="Right Body Pack" pack={tel?.battery_right} />
                <BatteryCard label="Dome Pack" pack={tel?.battery_dome} />
              </div>
            </div>

            {/* Active FX, Sound & Droid Notify Readout */}
            <div className="grid grid-cols-1 sm:grid-cols-3 gap-2.5 text-xs">
              <div className="rounded-lg bg-slate-900/90 border border-slate-800 p-2.5">
                <div className="text-[11px] font-mono text-slate-400">Active Choreography / FX</div>
                <div className="font-mono font-bold text-sky-300 text-sm mt-0.5">
                  {tel && tel.active_effect_id > 0
                    ? `FX #${tel.active_effect_id} (seq ${tel.fx_seq})`
                    : 'Idle (FX #0)'}
                </div>
                <div className="text-[10px] font-mono text-slate-400 mt-0.5 truncate">
                  0x21: {tel?.flight_mode_label || '—'}
                </div>
              </div>

              <div className="rounded-lg bg-slate-900/90 border border-slate-800 p-2.5">
                <div className="text-[11px] font-mono text-slate-400 flex items-center gap-1">
                  <Volume2 className="w-3 h-3 text-amber-400" /> Active Sound (0x5204)
                </div>
                <div className="font-mono font-bold text-amber-300 text-sm mt-0.5">
                  {tel?.sound_playing
                    ? `PLAYING B${tel.sound_bank} #${tel.sound_track}`
                    : tel && tel.sound_track > 0
                    ? `Idle (Last B${tel.sound_bank} #${tel.sound_track})`
                    : 'Silent'}
                </div>
                <div className="text-[10px] font-mono text-slate-500 mt-0.5">
                  Visual OSD only (zero auto-rumble)
                </div>
              </div>

              <div className="rounded-lg bg-slate-900/90 border border-slate-800 p-2.5">
                <div className="text-[11px] font-mono text-slate-400">Last rx.notify() Haptic</div>
                <div className="font-mono font-bold text-slate-200 text-sm mt-0.5 truncate">
                  {RUMBLE_CMD_LABELS[tel?.rumble_cmd ?? 0] ?? `Cmd #${tel?.rumble_cmd ?? 0}`}
                </div>
                <div className="text-[10px] font-mono text-slate-500 mt-0.5">
                  rumble_seq: {tel?.rumble_seq ?? 0}
                </div>
              </div>
            </div>
          </div>
        </div>
      </section>

      {/* Full 26-Key NVS Configuration Cards */}
      <div className="grid grid-cols-1 lg:grid-cols-2 gap-6">
        {/* Card 1: CAN & End-to-End Failsafe */}
        <section className="rounded-2xl bg-[#0c1322]/90 border border-slate-800 p-5 space-y-4 text-xs">
          <div className="flex items-center justify-between">
            <h3 className="text-sm font-semibold text-slate-100">
              1. CAN Bus &amp; End-to-End Failsafe
            </h3>
            <span className="font-mono text-[11px] text-amber-300">R2Mote RX Primary</span>
          </div>

          <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
            <label className="space-y-1">
              <span className="text-slate-300 font-medium">CAN Bitrate (can_kbps)</span>
              <select
                value={config.can_kbps}
                onChange={(e) => onUpdateConfig({ can_kbps: Number(e.target.value) })}
                className="w-full rounded-lg bg-slate-950 border border-slate-700 px-3 py-2 font-mono text-slate-100"
              >
                {CAN_KBPS_OPTIONS.map((k) => (
                  <option key={k} value={k}>
                    {k} kbps
                  </option>
                ))}
              </select>
            </label>

            <label className="space-y-1">
              <span className="text-slate-300 font-medium">Broadcast Rate (can_rate_hz)</span>
              <select
                value={config.can_rate_hz}
                onChange={(e) => onUpdateConfig({ can_rate_hz: Number(e.target.value) })}
                className="w-full rounded-lg bg-slate-950 border border-slate-700 px-3 py-2 font-mono text-slate-100"
              >
                {CAN_RATE_HZ_OPTIONS.map((hz) => (
                  <option key={hz} value={hz}>
                    {hz} Hz ({Math.round(1000 / hz)} ms continuous)
                  </option>
                ))}
              </select>
            </label>
          </div>

          <label className="block space-y-1.5">
            <div className="flex justify-between">
              <span className="text-slate-300 font-medium">
                Hop-2 End-to-End Failsafe Cutoff (fs_timeout_ms)
              </span>
              <span className="font-mono text-sky-300">{config.fs_timeout_ms} ms</span>
            </div>
            <input
              type="range"
              min={150}
              max={1000}
              step={10}
              value={config.fs_timeout_ms}
              onChange={(e) => onUpdateConfig({ fs_timeout_ms: Number(e.target.value) })}
              className="w-full"
            />
            <div className="flex justify-between text-[10px] font-mono text-slate-500">
              <span>150 ms (Strict)</span>
              <span>250 ms (Convention Default)</span>
              <span>1000 ms</span>
            </div>
          </label>
        </section>

        {/* Card 2: Per-Category Controller Rumble (Including Vital Safety Alerts + Test Button) */}
        <section className="rounded-2xl bg-[#0c1322]/90 border border-slate-800 p-5 space-y-4 text-xs">
          <div className="flex flex-wrap items-center justify-between gap-2">
            <div>
              <h3 className="text-sm font-semibold text-slate-100 flex items-center gap-1.5">
                <Vibrate className="w-4 h-4 text-sky-400" />
                2. Per-Category Controller Rumble
              </h3>
              <p className="text-[11px] text-slate-400">
                Every category — including vital safety alerts — is individually toggleable.
              </p>
            </div>

            <button
              type="button"
              disabled={rumbleTesting || role !== 'R2MOTE_LITE'}
              onClick={handleTestRumble}
              className="inline-flex items-center gap-1.5 px-3 py-1.5 rounded-lg bg-sky-500/20 hover:bg-sky-500/30 border border-sky-400/40 text-sky-200 font-semibold disabled:opacity-40"
            >
              <Vibrate className="w-3.5 h-3.5" />
              {rumbleTesting ? 'Pulsing...' : '1-Click Test Rumble'}
            </button>
          </div>

          <label className="flex items-center justify-between rounded-xl bg-slate-950/90 border border-slate-800 px-3.5 py-2.5 cursor-pointer">
            <div>
              <div className="font-semibold text-slate-100">
                Master Controller Rumble Switch (<code className="text-sky-300">rumble_en</code>)
              </div>
              <div className="text-[11px] text-slate-400">
                Global enable for all gamepad haptic feedback on R2Mote Lite
              </div>
            </div>
            <input
              type="checkbox"
              checked={config.rumble_en === 1}
              onChange={(e) => onUpdateConfig({ rumble_en: e.target.checked ? 1 : 0 })}
              className="w-4 h-4 accent-sky-400"
            />
          </label>

          <div className="space-y-2">
            {[
              {
                key: 'rmb_ready' as const,
                title: 'Link Ready (rmb_ready)',
                desc: '1 × 150 ms crisp Weak pulse when gamepad + ELRS lock',
                vital: false,
              },
              {
                key: 'rmb_failsafe' as const,
                title: 'RF Failsafe Loss (rmb_failsafe)',
                desc: '3 × 120 ms rapid Weak pulses (repeats every 5 s while unbound)',
                vital: true,
              },
              {
                key: 'rmb_droid_alm' as const,
                title: 'Droid Battery / CAN Bus Alarm (rmb_droid_alm)',
                desc: '2 × 400 ms Strong rumble on critical droid pack or CAN node loss',
                vital: true,
              },
              {
                key: 'rmb_op_bat' as const,
                title: 'Operator Low Battery Warning (rmb_op_bat)',
                desc: 'Strong → Weak sweep at < 25% and < 20% controller / Lite 1S cell',
                vital: true,
              },
              {
                key: 'rmb_notify' as const,
                title: 'Explicit Droid Notifications (rmb_notify)',
                desc: 'Honors droid rx.notify() (ShortTick, DoubleTap, Warning, Critical)',
                vital: false,
              },
            ].map((item) => (
              <label
                key={item.key}
                className={`flex items-center justify-between gap-3 rounded-lg px-3 py-2 border cursor-pointer transition ${
                  config.rumble_en === 0
                    ? 'opacity-50 bg-slate-950/50 border-slate-800/70'
                    : 'bg-slate-950/80 border-slate-800 hover:border-slate-700'
                }`}
              >
                <div>
                  <div className="flex items-center gap-2 font-medium text-slate-200">
                    <span>{item.title}</span>
                    {item.vital && (
                      <span className="px-1.5 py-0.2 rounded bg-amber-500/15 text-amber-300 font-mono text-[10px]">
                        SAFETY ALERT
                      </span>
                    )}
                  </div>
                  <div className="text-[11px] text-slate-400">{item.desc}</div>
                </div>
                <input
                  type="checkbox"
                  checked={config[item.key] === 1}
                  onChange={(e) => onUpdateConfig({ [item.key]: e.target.checked ? 1 : 0 })}
                  className="w-4 h-4 accent-sky-400 shrink-0"
                />
              </label>
            ))}
          </div>
        </section>

        {/* Card 3: Gamepad Deadzone, Axis Inversion & Convention Lock */}
        <section className="rounded-2xl bg-[#0c1322]/90 border border-slate-800 p-5 space-y-4 text-xs">
          <div className="flex items-center justify-between">
            <h3 className="text-sm font-semibold text-slate-100">
              3. Gamepad Calibration &amp; Convention Lock
            </h3>
            <span className="font-mono text-[11px] text-sky-300">uni_bt_allowlist</span>
          </div>

          <label className="block space-y-1">
            <div className="flex justify-between">
              <span className="text-slate-300 font-medium">
                Smooth Rescaled Center Deadzone (deadzone_pct)
              </span>
              <span className="font-mono text-sky-300">{config.deadzone_pct}%</span>
            </div>
            <input
              type="range"
              min={0}
              max={30}
              step={1}
              value={config.deadzone_pct}
              onChange={(e) => onUpdateConfig({ deadzone_pct: Number(e.target.value) })}
              className="w-full"
            />
          </label>

          <div className="space-y-1.5">
            <div className="flex justify-between text-slate-300 font-medium">
              <span>Stick Axis Inversion (axis_inv_mask)</span>
              <span className="font-mono text-slate-400">Mask: {config.axis_inv_mask}</span>
            </div>
            <div className="grid grid-cols-2 gap-2">
              {AXIS_INVERT_BITS.map((ax) => (
                <label
                  key={ax.key}
                  className="flex items-center gap-2 rounded-lg bg-slate-950 border border-slate-800 px-3 py-2 cursor-pointer"
                >
                  <input
                    type="checkbox"
                    checked={(config.axis_inv_mask & ax.mask) !== 0}
                    onChange={() => toggleAxisBit(ax.mask)}
                    className="w-4 h-4 accent-sky-400"
                  />
                  <span className="text-slate-200">{ax.label}</span>
                </label>
              ))}
            </div>
          </div>

          <div className="grid grid-cols-1 sm:grid-cols-2 gap-3 pt-1">
            <label className="flex items-center justify-between rounded-lg bg-slate-950 border border-slate-800 px-3 py-2 cursor-pointer">
              <div>
                <div className="font-semibold text-slate-200">Convention Lock</div>
                <div className="text-[11px] text-slate-400">Rejects unbonded gamepads</div>
              </div>
              <input
                type="checkbox"
                checked={config.lock_enabled === 1}
                onChange={(e) => onUpdateConfig({ lock_enabled: e.target.checked ? 1 : 0 })}
                className="w-4 h-4 accent-sky-400"
              />
            </label>

            <label className="space-y-1">
              <span className="text-slate-300 font-medium">Allowlisted MAC (paired_mac)</span>
              <input
                type="text"
                value={config.paired_mac}
                onChange={(e) => onUpdateConfig({ paired_mac: e.target.value.toUpperCase() })}
                placeholder="AA:BB:CC:DD:EE:FF"
                className="w-full rounded-lg bg-slate-950 border border-slate-700 px-3 py-2 font-mono text-slate-100"
              />
            </label>
          </div>
        </section>

        {/* Card 4: Optional Display & Burn-In Sleep */}
        <section className="rounded-2xl bg-[#0c1322]/90 border border-slate-800 p-5 space-y-4 text-xs">
          <div className="flex items-center justify-between">
            <h3 className="text-sm font-semibold text-slate-100">
              4. Optional Display &amp; OLED Burn-In Sleep
            </h3>
            <span className="font-mono text-[11px] text-slate-400">0 B RAM when None</span>
          </div>

          <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
            <label className="space-y-1">
              <span className="text-slate-300 font-medium">Display Driver (disp_type)</span>
              <select
                value={config.disp_type}
                onChange={(e) => onUpdateConfig({ disp_type: Number(e.target.value) })}
                className="w-full rounded-lg bg-slate-950 border border-slate-700 px-3 py-2 text-slate-100"
              >
                {DISPLAY_TYPES.map((d) => (
                  <option key={d.value} value={d.value}>
                    {d.label}
                  </option>
                ))}
              </select>
            </label>

            <label className="space-y-1">
              <span className="text-slate-300 font-medium">Rotation (disp_rot)</span>
              <select
                value={config.disp_rot}
                onChange={(e) => onUpdateConfig({ disp_rot: Number(e.target.value) })}
                className="w-full rounded-lg bg-slate-950 border border-slate-700 px-3 py-2 text-slate-100"
              >
                {DISPLAY_ROTATIONS.map((r) => (
                  <option key={r.value} value={r.value}>
                    {r.label}
                  </option>
                ))}
              </select>
            </label>
          </div>

          <label className="block space-y-1">
            <div className="flex justify-between">
              <span className="text-slate-300 font-medium">
                Contrast / Backlight Duty (disp_bright)
              </span>
              <span className="font-mono text-sky-300">{config.disp_bright} / 255</span>
            </div>
            <input
              type="range"
              min={0}
              max={255}
              value={config.disp_bright}
              onChange={(e) => onUpdateConfig({ disp_bright: Number(e.target.value) })}
              className="w-full"
            />
          </label>

          <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
            <label className="space-y-1">
              <span className="text-slate-300 font-medium">
                Burn-In Dim/Sleep Timeout (disp_sleep_s, 0=Off)
              </span>
              <input
                type="number"
                min={0}
                max={3600}
                value={config.disp_sleep_s}
                onChange={(e) => onUpdateConfig({ disp_sleep_s: Number(e.target.value) })}
                className="w-full rounded-lg bg-slate-950 border border-slate-700 px-3 py-2 font-mono text-slate-100"
              />
            </label>

            <label className="space-y-1">
              <span className="text-slate-300 font-medium">
                OSD Auto-Return / Cycle Seconds (osd_cycle_s)
              </span>
              <input
                type="number"
                min={0}
                max={255}
                value={config.osd_cycle_s}
                onChange={(e) => onUpdateConfig({ osd_cycle_s: Number(e.target.value) })}
                className="w-full rounded-lg bg-slate-950 border border-slate-700 px-3 py-2 font-mono text-slate-100"
              />
            </label>
          </div>
        </section>

        {/* Card 5: ExpressLRS v4 Link Parameters */}
        <section className="rounded-2xl bg-[#0c1322]/90 border border-slate-800 p-5 space-y-4 text-xs">
          <div className="flex items-center justify-between">
            <h3 className="text-sm font-semibold text-slate-100">
              5. Stock ExpressLRS v4 Link Parameters
            </h3>
            <span className="font-mono text-[11px] text-emerald-300">RXOTAConnector FIFO Safe</span>
          </div>

          <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
            <label className="space-y-1">
              <span className="text-slate-300 font-medium">Telemetry Ratio (telem_ratio)</span>
              <select
                value={config.telem_ratio}
                onChange={(e) => onUpdateConfig({ telem_ratio: Number(e.target.value) })}
                className="w-full rounded-lg bg-slate-950 border border-slate-700 px-3 py-2 text-slate-100"
              >
                {TELEM_RATIO_OPTIONS.map((opt) => (
                  <option key={opt.value} value={opt.value}>
                    {opt.label}
                  </option>
                ))}
              </select>
            </label>

            <label className="space-y-1">
              <span className="text-slate-300 font-medium">
                Max Dynamic TX Power (tx_pwr_mw)
              </span>
              <select
                value={config.tx_pwr_mw}
                onChange={(e) => onUpdateConfig({ tx_pwr_mw: Number(e.target.value) })}
                className="w-full rounded-lg bg-slate-950 border border-slate-700 px-3 py-2 font-mono text-slate-100"
              >
                {TX_PWR_MW_OPTIONS.map((mw) => (
                  <option key={mw} value={mw}>
                    {mw} mW {mw === 100 ? '(EU_CE_2400 Max)' : ''}
                  </option>
                ))}
              </select>
            </label>
          </div>
        </section>

        {/* Card 6: Maintenance Wi-Fi + Tier 2 Reserved Keys */}
        <section className="rounded-2xl bg-[#0c1322]/90 border border-slate-800 p-5 space-y-4 text-xs">
          <div className="flex items-center justify-between">
            <h3 className="text-sm font-semibold text-slate-100">
              6. Maintenance Mode Wi-Fi &amp; Tier 2 Outputs
            </h3>
            <span className="font-mono text-[11px] text-slate-400">
              schema_ver: {config.schema_ver}
            </span>
          </div>

          <div className="grid grid-cols-1 sm:grid-cols-3 gap-3">
            <label className="space-y-1">
              <span className="text-slate-300 font-medium">Startup Mode (wifi_mode)</span>
              <select
                value={config.wifi_mode}
                onChange={(e) => onUpdateConfig({ wifi_mode: Number(e.target.value) })}
                className="w-full rounded-lg bg-slate-950 border border-slate-700 px-2.5 py-2 text-slate-100"
              >
                <option value={0}>0 — WPA2 SoftAP (10.0.0.1)</option>
                <option value={1}>1 — Home STA + 8s SoftAP Fallback</option>
              </select>
            </label>

            <label className="space-y-1">
              <span className="text-slate-300 font-medium">Optional STA SSID (wifi_ssid)</span>
              <input
                type="text"
                maxLength={32}
                value={config.wifi_ssid}
                onChange={(e) => onUpdateConfig({ wifi_ssid: e.target.value })}
                placeholder="(Empty = SoftAP only)"
                className="w-full rounded-lg bg-slate-950 border border-slate-700 px-2.5 py-2 font-mono text-slate-100"
              />
            </label>

            <label className="space-y-1">
              <span className="text-slate-300 font-medium">WPA2 Passphrase (wifi_pass)</span>
              <input
                type="text"
                minLength={8}
                maxLength={63}
                value={config.wifi_pass}
                onChange={(e) => onUpdateConfig({ wifi_pass: e.target.value })}
                className="w-full rounded-lg bg-slate-950 border border-slate-700 px-2.5 py-2 font-mono text-slate-100"
              />
            </label>
          </div>

          {/* Collapsible Tier 2 Community RX Keys (serial_mode & pwm_en_mask) */}
          <div className="pt-2 border-t border-slate-800/80">
            <button
              type="button"
              onClick={() => setShowTier2Fields((v) => !v)}
              className="flex items-center justify-between w-full text-left text-slate-400 hover:text-slate-200 font-medium"
            >
              <span>
                Tier 2 Community Output Keys (<code className="font-mono">serial_mode</code>,{' '}
                <code className="font-mono">pwm_en_mask</code>)
              </span>
              {showTier2Fields ? (
                <ChevronUp className="w-4 h-4" />
              ) : (
                <ChevronDown className="w-4 h-4" />
              )}
            </button>

            {showTier2Fields && (
              <div className="grid grid-cols-1 sm:grid-cols-2 gap-3 mt-3">
                <label className="space-y-1">
                  <span className="text-slate-300">UART2 Serial Mode (serial_mode)</span>
                  <select
                    value={config.serial_mode}
                    onChange={(e) => onUpdateConfig({ serial_mode: Number(e.target.value) })}
                    className="w-full rounded-lg bg-slate-950 border border-slate-700 px-2.5 py-2 text-slate-100"
                  >
                    {SERIAL_MODES.map((m) => (
                      <option key={m.value} value={m.value}>
                        {m.label}
                      </option>
                    ))}
                  </select>
                </label>

                <div className="space-y-1">
                  <span className="text-slate-300">50 Hz Servo PWM Channels (pwm_en_mask)</span>
                  <div className="flex items-center gap-2 pt-1">
                    {[0, 1, 2, 3].map((ch) => {
                      const mask = 1 << ch;
                      return (
                        <label
                          key={ch}
                          className="flex items-center gap-1.5 px-2.5 py-1.5 rounded bg-slate-950 border border-slate-800 cursor-pointer"
                        >
                          <input
                            type="checkbox"
                            checked={(config.pwm_en_mask & mask) !== 0}
                            onChange={() => togglePwmBit(mask)}
                            className="accent-sky-400"
                          />
                          <span className="font-mono">CH{ch + 1}</span>
                        </label>
                      );
                    })}
                  </div>
                </div>
              </div>
            )}
          </div>
        </section>
      </div>

      {/* Live Raw WebSerial / HTTP Protocol Console Drawer */}
      <section className="rounded-2xl bg-[#090f1d] border border-slate-800 overflow-hidden">
        <button
          type="button"
          onClick={() => setConsoleOpen((v) => !v)}
          className="w-full flex items-center justify-between px-5 py-3 text-xs font-mono text-slate-300 hover:bg-slate-900/60"
        >
          <span className="flex items-center gap-2">
            <Terminal className="w-4 h-4 text-sky-400" />
            Live Protocol &amp; Raw Boot Log Console (R2MOTE:&lt;json&gt;@&lt;CRC8&gt;)
            <span className="px-1.5 py-0.2 rounded bg-slate-800 text-slate-400">
              {consoleLogs.length} lines
            </span>
          </span>
          {consoleOpen ? <ChevronUp className="w-4 h-4" /> : <ChevronDown className="w-4 h-4" />}
        </button>

        {consoleOpen && (
          <div className="border-t border-slate-800 p-4 space-y-2">
            <div className="flex justify-end">
              <button
                type="button"
                onClick={() => setConsoleLogs([])}
                className="text-[11px] font-mono text-slate-400 hover:text-slate-200"
              >
                Clear Console
              </button>
            </div>
            <div className="max-h-52 overflow-y-auto font-mono text-[11px] space-y-1 bg-slate-950 rounded-xl p-3 border border-slate-800/80">
              {consoleLogs.length === 0 ? (
                <div className="text-slate-500">
                  No frames logged yet. Connect via USB WebSerial, Maintenance Wi-Fi, or Offline
                  Demo Simulation to inspect live CRC-8/DVB-S2 frames and ESP-IDF logs.
                </div>
              ) : (
                consoleLogs.map((entry) => (
                  <div key={entry.id} className="flex gap-2 break-all">
                    <span className="text-slate-600 shrink-0">{entry.timestamp}</span>
                    <span
                      className={`shrink-0 uppercase font-bold ${
                        entry.direction === 'tx'
                          ? 'text-sky-400'
                          : entry.direction === 'rx'
                          ? 'text-emerald-400'
                          : entry.direction === 'err'
                          ? 'text-rose-400'
                          : 'text-amber-300'
                      }`}
                    >
                      [{entry.direction}]
                    </span>
                    <span className="text-slate-300">{entry.text}</span>
                  </div>
                ))
              )}
            </div>
          </div>
        )}
      </section>
    </div>
  );
};
