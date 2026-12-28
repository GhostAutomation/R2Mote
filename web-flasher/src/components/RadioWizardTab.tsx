import React, { useEffect, useState } from 'react';
import {
  AlertOctagon,
  CheckCircle2,
  Cpu,
  ExternalLink,
  FolderUp,
  Info,
  Radio,
  RefreshCw,
  ShieldAlert,
  Wifi,
  Wrench,
  Zap,
} from 'lucide-react';
import type { BoardRole } from '../types/r2mote';
import {
  buildElrsOptionsPayload,
  ELRS_AUTO_WIFI_INTERVAL,
  ELRS_REGULATORY_DOMAIN,
  ELRS_STOCK_VERSION,
  getCompatibleElrsModules,
  getExcludedElrsModules,
  type ElrsModuleId,
} from '../lib/elrsCatalog';
import { executeElrsPassthroughFlash, requestBrowserSerialPort } from '../lib/espFlasher';
import { readBrowserFileBytes } from '../lib/pwaCache';
import {
  MAINTENANCE_HOST_PRESETS,
  MaintenanceHttpTransport,
  type R2MoteTransportClient,
  WebSerialR2MoteTransport,
} from '../lib/transport';

interface RadioWizardTabProps {
  role: BoardRole;
  onChangeRole: (role: BoardRole) => void;
  activeClient: R2MoteTransportClient | null;
}

export const RadioWizardTab: React.FC<RadioWizardTabProps> = ({
  role,
  onChangeRole,
  activeClient,
}) => {
  const compatibleModules = getCompatibleElrsModules(role);
  const excludedModules = getExcludedElrsModules(role);

  const [selectedModuleId, setSelectedModuleId] = useState<ElrsModuleId>(
    compatibleModules[0].id
  );
  const [liteWorkflow, setLiteWorkflow] = useState<'initial_usb' | 'subsequent_wifi'>(
    'initial_usb'
  );
  const [binarySource, setBinarySource] = useState<'bundled' | 'custom'>('bundled');
  const [customElrsBin, setCustomElrsBin] = useState<{
    name: string;
    bytes: Uint8Array;
  } | null>(null);

  // Subsequent Wi-Fi trigger state (Lite Workflow B)
  const [wifiTriggerMode, setWifiTriggerMode] = useState<'usb' | 'http'>('usb');
  const [maintHost, setMaintHost] = useState<string>(MAINTENANCE_HOST_PRESETS[0].value);
  const [busy, setBusy] = useState(false);
  const [progressPct, setProgressPct] = useState(0);
  const [logs, setLogs] = useState<string[]>([]);
  const [errorMsg, setErrorMsg] = useState<string | null>(null);
  const [successMsg, setSuccessMsg] = useState<string | null>(null);

  // Keep selectedModuleId valid when switching Lite <-> RX
  useEffect(() => {
    const allowed = getCompatibleElrsModules(role);
    if (!allowed.some((m) => m.id === selectedModuleId)) {
      setSelectedModuleId(allowed[0].id);
    }
  }, [role, selectedModuleId]);

  const activeModule =
    compatibleModules.find((m) => m.id === selectedModuleId) ?? compatibleModules[0];
  const bundledFileName = activeModule.bundledFirmwareFileByRole[role] ?? '';
  const optionsJsonPreview = JSON.stringify(buildElrsOptionsPayload(), null, 2);

  const appendLog = (line: string) => {
    setLogs((prev) => [...prev.slice(-140), line]);
  };

  const handlePassthroughFlash = async () => {
    setErrorMsg(null);
    setSuccessMsg(null);
    setLogs([]);
    setProgressPct(0);

    try {
      setBusy(true);
      let elrsBytes: Uint8Array;

      if (binarySource === 'custom') {
        if (!customElrsBin) {
          throw new Error('Select a custom ExpressLRS v4 .bin file first.');
        }
        elrsBytes = customElrsBin.bytes;
        appendLog(`Loaded custom ELRS binary: ${customElrsBin.name} (${elrsBytes.length.toLocaleString()} B)`);
      } else {
        const url = `./elrs/${bundledFileName}`;
        appendLog(`Fetching bundled Stock ExpressLRS v${ELRS_STOCK_VERSION} preset: ${url}`);
        const res = await fetch(url);
        if (!res.ok) {
          throw new Error(
            `Bundled preset "${bundledFileName}" is not yet populated in public/elrs/ (HTTP ${res.status}). Build via ExpressLRS Configurator v${ELRS_STOCK_VERSION} (${ELRS_REGULATORY_DOMAIN}, wifi-on-interval=${ELRS_AUTO_WIFI_INTERVAL}) and select "Advanced Custom .bin Upload".`
          );
        }
        elrsBytes = new Uint8Array(await res.arrayBuffer());
      }

      const port = await requestBrowserSerialPort();
      const result = await executeElrsPassthroughFlash({
        port,
        elrsFirmware: elrsBytes,
        moduleName: activeModule.name,
        onLog: appendLog,
        onProgress: (pct) => setProgressPct(pct),
      });

      setProgressPct(100);
      setSuccessMsg(
        `Flashed ${activeModule.name} (${result.chipName}) over 420,000-baud UART passthrough! Power-cycle the board to return to normal 333 Hz CRSF operation.`
      );
    } catch (err) {
      setErrorMsg(err instanceof Error ? err.message : String(err));
    } finally {
      setBusy(false);
    }
  };

  const handleTriggerElrsTxWifi = async () => {
    setErrorMsg(null);
    setSuccessMsg(null);
    setLogs([]);

    try {
      setBusy(true);
      if (activeClient) {
        appendLog(`Sending TRIGGER_ELRS_WIFI via active ${activeClient.endpointLabel} session...`);
        await activeClient.triggerElrsWifi();
      } else if (wifiTriggerMode === 'http') {
        const http = new MaintenanceHttpTransport(maintHost, (e) =>
          appendLog(`[${e.direction.toUpperCase()}] ${e.text}`)
        );
        await http.triggerElrsWifi();
      } else {
        const usb = new WebSerialR2MoteTransport((e) =>
          appendLog(`[${e.direction.toUpperCase()}] ${e.text}`)
        );
        try {
          await usb.connect();
          await usb.triggerElrsWifi();
        } finally {
          await usb.disconnect();
        }
      }

      setSuccessMsg(
        'Sent CRSF 0x2D PARAMETER_WRITE to 0xEE! Connect to Wi-Fi SSID "ExpressLRS TX" (password: "expresslrs") and open http://10.0.0.1 to upload your new Internal RX_AS_TX .bin.'
      );
    } catch (err) {
      setErrorMsg(err instanceof Error ? err.message : String(err));
    } finally {
      setBusy(false);
    }
  };

  const showPassthroughPanel = role === 'R2MOTE_RX' || liteWorkflow === 'initial_usb';

  return (
    <div className="space-y-6">
      {/* Top Role Selector & Hardware Matrix Enforcement */}
      <section className="rounded-2xl bg-[#0c1322]/90 border border-slate-800 p-5 space-y-4">
        <div className="flex flex-wrap items-center justify-between gap-3">
          <div>
            <div className="flex items-center gap-2">
              <Radio className="w-4 h-4 text-sky-400" />
              <h2 className="text-base font-semibold text-slate-100">
                Stock ExpressLRS v{ELRS_STOCK_VERSION} Radio Sub-Module Provisioning
              </h2>
            </div>
            <p className="text-xs text-slate-400 mt-0.5">
              2.4 GHz ISM (<code className="text-sky-300">{ELRS_REGULATORY_DOMAIN}</code> LBT) ·{' '}
              <code className="text-sky-300">333Hz Full</code> ·{' '}
              <code className="text-sky-300">Full Res 12ch Mixed</code> ·{' '}
              <code className="text-sky-300">wifi-on-interval = -1</code>
            </p>
          </div>

          {/* Role Toggle */}
          <div className="inline-flex rounded-xl bg-slate-950 p-1 border border-slate-800 text-xs">
            <button
              type="button"
              onClick={() => onChangeRole('R2MOTE_LITE')}
              className={`px-3.5 py-1.5 rounded-lg font-semibold transition ${
                role === 'R2MOTE_LITE'
                  ? 'bg-sky-500 text-slate-950'
                  : 'text-slate-400 hover:text-slate-200'
              }`}
            >
              R2Mote Lite (Internal RX_AS_TX · 100 mW)
            </button>
            <button
              type="button"
              onClick={() => onChangeRole('R2MOTE_RX')}
              className={`px-3.5 py-1.5 rounded-lg font-semibold transition ${
                role === 'R2MOTE_RX'
                  ? 'bg-amber-400 text-slate-950'
                  : 'text-slate-400 hover:text-slate-200'
              }`}
            >
              R2Mote RX (Droid Receiver)
            </button>
          </div>
        </div>

        {/* Compatible Module Cards */}
        <div className="grid grid-cols-1 md:grid-cols-2 gap-3">
          {compatibleModules.map((mod) => {
            const selected = mod.id === activeModule.id;
            return (
              <button
                key={mod.id}
                type="button"
                onClick={() => setSelectedModuleId(mod.id)}
                className={`text-left rounded-xl p-4 border transition space-y-2 ${
                  selected
                    ? 'bg-sky-500/12 border-sky-400 shadow-[0_0_20px_rgba(56,189,248,0.12)]'
                    : 'bg-slate-900/60 border-slate-800 hover:border-slate-700'
                }`}
              >
                <div className="flex items-center justify-between gap-2">
                  <span className="font-bold text-sm text-slate-100">{mod.name}</span>
                  <div className="flex items-center gap-1.5">
                    <span className="px-2 py-0.5 rounded text-[10px] font-mono bg-slate-800 text-slate-300">
                      {mod.mcu}
                    </span>
                    <span
                      className={`px-2 py-0.5 rounded text-[10px] font-mono font-semibold ${
                        mod.hasExternalPa
                          ? 'bg-emerald-500/20 text-emerald-300 border border-emerald-500/30'
                          : 'bg-amber-500/15 text-amber-300 border border-amber-500/30'
                      }`}
                    >
                      {mod.maxPowerMw} mW {mod.hasExternalPa ? 'PA Verified' : 'No PA'}
                    </span>
                  </div>
                </div>
                <div className="text-xs font-mono text-sky-300/90">{mod.rfChip}</div>
                <div className="text-xs text-slate-400">{mod.recommendedUse}</div>
                <div className="text-[11px] font-mono text-slate-500">
                  ELRS Target:{' '}
                  <span className="text-slate-300">
                    {role === 'R2MOTE_LITE' ? mod.elrsTargetRxAsTx : mod.elrsTargetRx}
                  </span>
                </div>
              </button>
            );
          })}
        </div>

        {/* Explicit Hardware Exclusion Badge when R2Mote Lite is selected */}
        {excludedModules.length > 0 && (
          <div className="rounded-xl bg-amber-500/10 border border-amber-500/35 p-3.5 text-xs text-amber-200 flex items-start gap-3">
            <AlertOctagon className="w-4 h-4 text-amber-400 shrink-0 mt-0.5" />
            <div className="space-y-1">
              <div className="flex flex-wrap items-center gap-2">
                <span className="font-semibold text-amber-100">
                  Hardware Matrix Enforced — Excluded from R2Mote Lite:
                </span>
                {excludedModules.map((ex) => (
                  <span
                    key={ex.id}
                    className="px-2 py-0.5 rounded bg-rose-500/20 border border-rose-500/35 text-rose-200 font-mono text-[11px]"
                  >
                    {ex.name} ({ex.maxPowerMw} mW — RX Only)
                  </span>
                ))}
              </div>
              <p className="text-amber-200/85 leading-relaxed">
                Per <strong>ADR 0001</strong>, <code className="text-amber-100">RadioMaster RP1</code>{' '}
                and <code className="text-amber-100">RP2</code> omit an external RF Power Amplifier
                and cap out at <code className="text-amber-100">10 mW (+10 dBm)</code>. R2Mote Lite
                strictly requires <code className="text-amber-100">100 mW (+20 dBm)</code> PA-equipped{' '}
                <code className="text-amber-100">XR1</code> or{' '}
                <code className="text-amber-100">RP3 V2</code> modules for reliable 8-hour convention
                operation.
              </p>
            </div>
          </div>
        )}
      </section>

      {/* Workflow Selector for R2Mote Lite (ADR 0003 Asymmetric 'b','l' Bootloader Rule) */}
      {role === 'R2MOTE_LITE' && (
        <section className="rounded-2xl bg-[#0c1322]/90 border border-slate-800 p-5 space-y-4">
          <div className="flex items-center justify-between">
            <h3 className="text-sm font-semibold text-slate-100">
              Select R2Mote Lite Radio Provisioning Workflow (ADR 0003)
            </h3>
            <span className="text-xs font-mono text-sky-300">TARGET_RX vs TARGET_TX Rule</span>
          </div>

          <div className="grid grid-cols-1 md:grid-cols-2 gap-3">
            <button
              type="button"
              onClick={() => setLiteWorkflow('initial_usb')}
              className={`text-left rounded-xl p-4 border transition space-y-1.5 ${
                liteWorkflow === 'initial_usb'
                  ? 'bg-sky-500/12 border-sky-400'
                  : 'bg-slate-900/60 border-slate-800 hover:border-slate-700'
              }`}
            >
              <div className="flex items-center justify-between">
                <span className="font-bold text-sm text-slate-100">
                  Workflow A — Initial Factory Conversion (USB)
                </span>
                <span className="px-2 py-0.5 rounded bg-sky-500/20 text-sky-300 font-mono text-[10px]">
                  RX → Internal RX_AS_TX
                </span>
              </div>
              <p className="text-xs text-slate-400 leading-relaxed">
                For brand-new factory <code className="text-slate-200">XR1</code> or{' '}
                <code className="text-slate-200">RP3 V2</code> modules still running factory RX
                firmware. Sends <code className="text-sky-300">ENTER_ELRS_PASSTHROUGH</code> + CRSF{' '}
                <code className="text-sky-300">[&apos;b&apos;,&apos;l&apos;]</code> over USB and flashes{' '}
                <code className="text-sky-300">Internal RX_AS_TX</code>.
              </p>
            </button>

            <button
              type="button"
              onClick={() => setLiteWorkflow('subsequent_wifi')}
              className={`text-left rounded-xl p-4 border transition space-y-1.5 ${
                liteWorkflow === 'subsequent_wifi'
                  ? 'bg-emerald-500/12 border-emerald-400'
                  : 'bg-slate-900/60 border-slate-800 hover:border-slate-700'
              }`}
            >
              <div className="flex items-center justify-between">
                <span className="font-bold text-sm text-slate-100">
                  Workflow B — Subsequent Radio Updates (1-Click Wi-Fi)
                </span>
                <span className="px-2 py-0.5 rounded bg-emerald-500/20 text-emerald-300 font-mono text-[10px]">
                  CRSF 0x2D → 0xEE
                </span>
              </div>
              <p className="text-xs text-slate-400 leading-relaxed">
                Because Stock ExpressLRS compiles <code className="text-slate-200">&apos;b&apos;,&apos;l&apos;</code>{' '}
                only under <code className="text-slate-200">TARGET_RX</code>, subsequent updates on
                Lite send <code className="text-emerald-300">TRIGGER_ELRS_WIFI</code> in 1 click to
                open <code className="text-emerald-300">http://10.0.0.1</code>.
              </p>
            </button>
          </div>
        </section>
      )}

      {/* Execution Card: USB Serial Passthrough OR 1-Click ELRS TX Wi-Fi Trigger */}
      {showPassthroughPanel ? (
        <section className="rounded-2xl bg-[#0c1322]/90 border border-slate-800 p-5 space-y-4">
          <div className="flex flex-wrap items-center justify-between gap-3">
            <div>
              <h3 className="text-sm font-semibold text-slate-100 flex items-center gap-2">
                <Cpu className="w-4 h-4 text-sky-400" />
                {role === 'R2MOTE_LITE'
                  ? `Initial Factory Conversion: ${activeModule.name} → Internal RX_AS_TX`
                  : `1-Click USB Serial Passthrough Update: ${activeModule.name} (RX)`}
              </h3>
              <p className="text-xs text-slate-400">
                Bridges R2Mote <code className="text-sky-300">UART0 ↔ UART1</code> at{' '}
                <code className="text-sky-300">420,000</code> baud and transmits{' '}
                <code className="text-sky-300">[0xEC, 0x04, 0x32, &apos;b&apos;, &apos;l&apos;, CRC8]</code>{' '}
                automatically over the board&apos;s single USB port.
              </p>
            </div>

            <div className="inline-flex rounded-lg bg-slate-950 p-0.5 border border-slate-800 text-xs">
              <button
                type="button"
                onClick={() => setBinarySource('bundled')}
                className={`px-3 py-1 rounded-md font-medium transition ${
                  binarySource === 'bundled'
                    ? 'bg-sky-500/20 text-sky-300'
                    : 'text-slate-400 hover:text-slate-200'
                }`}
              >
                Pre-Bundled Stock ELRS v{ELRS_STOCK_VERSION}
              </button>
              <button
                type="button"
                onClick={() => setBinarySource('custom')}
                className={`px-3 py-1 rounded-md font-medium transition ${
                  binarySource === 'custom'
                    ? 'bg-sky-500/20 text-sky-300'
                    : 'text-slate-400 hover:text-slate-200'
                }`}
              >
                Advanced Custom .bin Upload
              </button>
            </div>
          </div>

          <div className="grid grid-cols-1 lg:grid-cols-12 gap-4">
            <div className="lg:col-span-7 space-y-3">
              {binarySource === 'bundled' ? (
                <div className="rounded-xl bg-slate-950/80 border border-slate-800 p-4 space-y-2 text-xs">
                  <div className="flex items-center justify-between font-mono">
                    <span className="text-slate-400">Bundled Preset Image:</span>
                    <span className="text-sky-300 font-semibold">{bundledFileName}</span>
                  </div>
                  <ul className="space-y-1 text-slate-300 list-disc list-inside">
                    <li>
                      Regulatory Domain: <code className="text-emerald-300">EU_CE_2400</code> (ETSI
                      EN 300 328 LBT compliant for 8-hour conventions)
                    </li>
                    <li>
                      Auto Wi-Fi Interval:{' '}
                      <code className="text-emerald-300">wifi-on-interval = -1</code> (never opens a
                      rogue AP on the convention floor)
                    </li>
                    <li>
                      Binding Method: Physical <code className="text-sky-300">BIND / WIFI</code>{' '}
                      short press (CRSF <code className="text-sky-300">0x32/0x10/0x01</code> — no
                      Binding Phrase needed)
                    </li>
                  </ul>
                </div>
              ) : (
                <div className="rounded-xl bg-slate-950/80 border border-slate-800 p-4 space-y-3 text-xs">
                  <label className="flex items-center justify-between gap-3 rounded-lg bg-slate-900 border border-slate-700 hover:border-sky-400 px-3.5 py-2.5 cursor-pointer">
                    <span className="flex items-center gap-2 text-slate-200 font-medium">
                      <FolderUp className="w-4 h-4 text-sky-400" />
                      Select Custom Stock ExpressLRS v4 <code className="text-sky-300">.bin</code>
                    </span>
                    <span className="font-mono text-slate-400 truncate max-w-[200px]">
                      {customElrsBin
                        ? `${customElrsBin.name} (${(customElrsBin.bytes.length / 1024).toFixed(
                            1
                          )} KB)`
                        : 'Choose file...'}
                    </span>
                    <input
                      type="file"
                      accept=".bin"
                      className="hidden"
                      onChange={async (e) => {
                        const f = e.target.files?.[0];
                        if (f) {
                          setCustomElrsBin({
                            name: f.name,
                            bytes: await readBrowserFileBytes(f),
                          });
                        }
                      }}
                    />
                  </label>
                  <p className="text-slate-400">
                    When building custom binaries in ExpressLRS Configurator, always set{' '}
                    <code className="text-sky-300">AUTO_WIFI_ON_INTERVAL</code> to{' '}
                    <strong className="text-slate-200">Disabled (-1)</strong> and{' '}
                    <code className="text-sky-300">Regulatory_Domain_EU_CE_2400</code>.
                  </p>
                </div>
              )}

              <button
                type="button"
                disabled={busy || (binarySource === 'custom' && !customElrsBin)}
                onClick={handlePassthroughFlash}
                className="w-full sm:w-auto inline-flex items-center justify-center gap-2 px-5 py-2.5 rounded-xl bg-gradient-to-r from-sky-500 to-cyan-400 hover:from-sky-400 hover:to-cyan-300 text-slate-950 font-bold text-sm shadow-[0_0_20px_rgba(56,189,248,0.28)] disabled:opacity-45"
              >
                {busy ? (
                  <>
                    <RefreshCw className="w-4 h-4 animate-spin" />
                    Flashing Radio ({progressPct}%)...
                  </>
                ) : (
                  <>
                    <Zap className="w-4 h-4" />
                    Enter Passthrough &amp; Flash {activeModule.name}
                  </>
                )}
              </button>
            </div>

            {/* Canonical ELRS Options JSON Preview */}
            <div className="lg:col-span-5 rounded-xl bg-slate-950 border border-slate-800 p-3.5 space-y-1.5">
              <div className="flex items-center justify-between text-[11px] font-mono text-slate-400">
                <span>Canonical ELRS v4 Options Trailer</span>
                <span className="text-emerald-400">420,000 baud CRSF</span>
              </div>
              <pre className="text-[11px] font-mono text-sky-300/90 overflow-x-auto leading-relaxed">
                {optionsJsonPreview}
              </pre>
            </div>
          </div>
        </section>
      ) : (
        /* Lite Subsequent Radio Updates: 1-Click ELRS TX Wi-Fi Trigger + JP_ELRS_BOOT Recovery Guide */
        <div className="grid grid-cols-1 lg:grid-cols-12 gap-6">
          <section className="lg:col-span-7 rounded-2xl bg-[#0c1322]/90 border border-slate-800 p-5 space-y-4">
            <div className="flex items-center gap-2">
              <Wifi className="w-4 h-4 text-emerald-400" />
              <h3 className="text-sm font-semibold text-slate-100">
                1-Click Start ELRS TX Wi-Fi Update (Subsequent R2Mote Lite Updates)
              </h3>
            </div>

            <p className="text-xs text-slate-400 leading-relaxed">
              Once <code className="text-slate-200">{activeModule.name}</code> is converted to{' '}
              <code className="text-sky-300">Internal RX_AS_TX</code>, R2Mote Lite can command it
              into ExpressLRS Wi-Fi Update Mode over UART1 using CRSF{' '}
              <code className="text-emerald-300">PARAMETER_WRITE (0x2D → 0xEE)</code> while disarmed.
            </p>

            {!activeClient && (
              <div className="flex flex-wrap items-center gap-3 text-xs">
                <div className="inline-flex rounded-lg bg-slate-950 p-0.5 border border-slate-800">
                  <button
                    type="button"
                    onClick={() => setWifiTriggerMode('usb')}
                    className={`px-3 py-1.5 rounded-md font-medium ${
                      wifiTriggerMode === 'usb'
                        ? 'bg-sky-500/20 text-sky-300'
                        : 'text-slate-400'
                    }`}
                  >
                    Via USB WebSerial
                  </button>
                  <button
                    type="button"
                    onClick={() => setWifiTriggerMode('http')}
                    className={`px-3 py-1.5 rounded-md font-medium ${
                      wifiTriggerMode === 'http'
                        ? 'bg-sky-500/20 text-sky-300'
                        : 'text-slate-400'
                    }`}
                  >
                    Via Maintenance Wi-Fi (POST /api/elrs/wifi)
                  </button>
                </div>

                {wifiTriggerMode === 'http' && (
                  <input
                    type="text"
                    value={maintHost}
                    onChange={(e) => setMaintHost(e.target.value)}
                    placeholder="http://10.0.0.1 or http://r2mote-lite.local"
                    className="flex-1 min-w-[210px] rounded-lg bg-slate-950 border border-slate-700 px-3 py-1.5 font-mono text-slate-100"
                  />
                )}
              </div>
            )}

            <button
              type="button"
              disabled={busy}
              onClick={handleTriggerElrsTxWifi}
              className="inline-flex items-center gap-2 px-5 py-2.5 rounded-xl bg-gradient-to-r from-emerald-500 to-teal-400 hover:from-emerald-400 hover:to-teal-300 text-slate-950 font-bold text-sm shadow-[0_0_20px_rgba(16,185,129,0.25)] disabled:opacity-50"
            >
              <Wifi className="w-4 h-4" />
              {busy ? 'Sending CRSF 0x2D Trigger...' : 'Start ELRS TX Wi-Fi Update'}
            </button>

            {/* Step-by-Step Portal Instructions */}
            <ol className="rounded-xl bg-slate-950/80 border border-slate-800 p-4 space-y-2 text-xs text-slate-300 list-decimal list-inside">
              <li>
                Ensure <strong>R2Mote Lite</strong> is disarmed and click{' '}
                <strong className="text-emerald-300">Start ELRS TX Wi-Fi Update</strong> above.
              </li>
              <li>
                Join Wi-Fi network <code className="text-sky-300 font-semibold">ExpressLRS TX</code>{' '}
                (default password: <code className="text-sky-300">expresslrs</code>).
              </li>
              <li>
                Open{' '}
                <a
                  href="http://10.0.0.1"
                  target="_blank"
                  rel="noreferrer"
                  className="inline-flex items-center gap-1 text-sky-400 hover:text-sky-300 underline font-mono"
                >
                  http://10.0.0.1 <ExternalLink className="w-3 h-3" />
                </a>{' '}
                and upload the <code className="text-slate-200">{activeModule.name}</code>{' '}
                <code className="text-sky-300">Internal RX_AS_TX</code> binary.
              </li>
              <li>
                Power-cycle R2Mote Lite once upload finishes; host ESP32 will automatically verify{' '}
                <code className="text-emerald-300">333Hz Full</code> &amp;{' '}
                <code className="text-emerald-300">Full Res 12ch Mixed</code> on boot!
              </li>
            </ol>
          </section>

          {/* Wired JP_ELRS_BOOT Jumper Recovery Guide */}
          <section className="lg:col-span-5 rounded-2xl bg-[#0c1322]/90 border border-slate-800 p-5 space-y-3">
            <div className="flex items-center gap-2 text-amber-300">
              <Wrench className="w-4 h-4" />
              <h3 className="text-sm font-semibold">
                Wired Recovery Guide (<code className="font-mono">JP_ELRS_BOOT</code>)
              </h3>
            </div>
            <p className="text-xs text-slate-400 leading-relaxed">
              If an <code className="text-slate-200">Internal RX_AS_TX</code> sub-module ever suffers
              an interrupted Wi-Fi flash and cannot start its AP, use the Stage 1 Carrier Board
              recovery pads (<strong>ADR 0007</strong>):
            </p>
            <ol className="space-y-2 text-xs text-slate-300 list-decimal list-inside rounded-xl bg-slate-950/80 border border-slate-800 p-3.5">
              <li>Unplug USB and slide the 1S battery switch OFF.</li>
              <li>
                Bridge the 2-pin <code className="text-amber-300 font-semibold">JP_ELRS_BOOT</code>{' '}
                pad on the R2Mote Lite Carrier PCB with tweezers (pulls sub-module{' '}
                <code className="text-slate-200">GPIO9</code> on XR1 /{' '}
                <code className="text-slate-200">GPIO0</code> on RP3 V2 LOW).
              </li>
              <li>
                Plug in USB while bridged (enters mask ROM bootloader at{' '}
                <code className="text-sky-300">115,200</code> /{' '}
                <code className="text-sky-300">420,000</code> baud), release tweezers, and run{' '}
                <strong>Workflow A</strong> to re-flash cleanly!
              </li>
            </ol>
            <div className="rounded-lg bg-sky-500/10 border border-sky-500/25 p-2.5 text-[11px] text-sky-200 flex items-start gap-2">
              <Info className="w-3.5 h-3.5 text-sky-400 shrink-0 mt-0.5" />
              <span>
                On <strong>R2Mote RX</strong>, the module stays <code className="font-mono">TARGET_RX</code>{' '}
                permanently, so 1-click USB <code className="font-mono">&apos;b&apos;,&apos;l&apos;</code>{' '}
                passthrough works on every single update without jumpers or Wi-Fi!
              </span>
            </div>
          </section>
        </div>
      )}

      {/* Status & Console Feedback */}
      {(busy || progressPct > 0) && showPassthroughPanel && (
        <div className="rounded-2xl bg-[#0c1322]/90 border border-slate-800 p-4 space-y-2">
          <div className="flex justify-between text-xs font-mono text-slate-300">
            <span>ELRS Passthrough Progress</span>
            <span>{progressPct}%</span>
          </div>
          <div className="h-2 w-full rounded-full bg-slate-900 overflow-hidden">
            <div
              className="h-full bg-gradient-to-r from-sky-500 to-emerald-400 transition-all"
              style={{ width: `${progressPct}%` }}
            />
          </div>
        </div>
      )}

      {errorMsg && (
        <div className="rounded-xl bg-rose-500/12 border border-rose-500/40 p-3.5 text-xs text-rose-200 flex items-start gap-2.5">
          <ShieldAlert className="w-4 h-4 text-rose-400 shrink-0 mt-0.5" />
          <div>{errorMsg}</div>
        </div>
      )}

      {successMsg && (
        <div className="rounded-xl bg-emerald-500/12 border border-emerald-500/40 p-3.5 text-xs text-emerald-200 flex items-start gap-2.5">
          <CheckCircle2 className="w-4 h-4 text-emerald-400 shrink-0 mt-0.5" />
          <div>{successMsg}</div>
        </div>
      )}

      {logs.length > 0 && (
        <div className="rounded-xl bg-slate-950 border border-slate-800 p-3 max-h-40 overflow-y-auto font-mono text-[11px] text-slate-300 space-y-0.5">
          {logs.map((ln, idx) => (
            <div key={idx}>{ln}</div>
          ))}
        </div>
      )}
    </div>
  );
};
