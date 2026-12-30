import React, { useEffect, useMemo, useState } from 'react';
import {
  AlertTriangle,
  ArrowLeft,
  ArrowRight,
  CheckCircle2,
  Cpu,
  FolderUp,
  Gamepad2,
  HardDrive,
  Info,
  Link2,
  Play,
  Power,
  Radio,
  Save,
  ShieldCheck,
  SkipForward,
  Usb,
  Vibrate,
  Wifi,
  Wrench,
  Zap,
} from 'lucide-react';
import {
  CAN_KBPS_OPTIONS,
  DISPLAY_TYPES,
  type BoardRole,
  type FirmwareInfoSnapshot,
  type FlashSizeMb,
  type R2MoteConfig,
  type SystemStatusSnapshot,
} from '../types/r2mote';
import {
  ELRS_AUTO_WIFI_INTERVAL,
  ELRS_REGULATORY_DOMAIN,
  ELRS_STOCK_VERSION,
  getCompatibleElrsModules,
  type ElrsModuleId,
} from '../lib/elrsCatalog';
import {
  executeElrsPassthroughFlash,
  executeR2MoteUsbFlash,
  requestBrowserSerialPort,
} from '../lib/espFlasher';
import { TRANSLATIONS, type Locale } from '../lib/i18n';
import {
  hasTier2HardwareSelection,
  type CanKbpsChoice,
  type DisplayChoice,
  type HardwarePlannerState,
  type LiteElrsChoice,
  type WizardStep,
} from '../lib/portalState';
import { readBrowserFileBytes } from '../lib/pwaCache';
import {
  buildUsbFlashPlan,
  getTargetSlug,
  type InstallMode,
  type LoadedTargetBinaries,
  type ReleaseEntry,
} from '../lib/releases';
import { synthesizeInitialOtadata, validateFirmwareSentinel } from '../lib/sentinel';
import {
  DemoSimulationTransport,
  MaintenanceHttpTransport,
  type R2MoteTransportClient,
  WebSerialR2MoteTransport,
} from '../lib/transport';

interface WizardViewProps {
  locale: Locale;
  step: WizardStep;
  onChangeStep: (step: WizardStep) => void;
  role: BoardRole;
  onChangeRole: (role: BoardRole) => void;
  flashMb: FlashSizeMb;
  onChangeFlashMb: (mb: FlashSizeMb) => void;
  planner: HardwarePlannerState;
  onUpdatePlanner: (patch: Partial<HardwarePlannerState>) => void;
  config: R2MoteConfig;
  onUpdateConfig: (patch: Partial<R2MoteConfig>) => void;
  releases: ReleaseEntry[];
  activeClient: R2MoteTransportClient | null;
  onSetActiveClient: (
    client: R2MoteTransportClient | null,
    info: FirmwareInfoSnapshot | null
  ) => void;
  connectedInfo: FirmwareInfoSnapshot | null;
  onSwitchToAdvanced: () => void;
  hasExplicitQuerySelections: boolean;
}

export const WizardView: React.FC<WizardViewProps> = ({
  locale,
  step,
  onChangeStep,
  role,
  onChangeRole,
  flashMb,
  onChangeFlashMb,
  planner,
  onUpdatePlanner,
  config,
  onUpdateConfig,
  releases,
  activeClient,
  onSetActiveClient,
  connectedInfo,
  onSwitchToAdvanced,
  hasExplicitQuerySelections,
}) => {
  const t = TRANSLATIONS[locale].wizard;

  // Step 2 — ESP32 USB Flashing state
  const [installMode, setInstallMode] = useState<InstallMode>('clean_install');
  const [showLocalBinDrawer, setShowLocalBinDrawer] = useState(false);
  const [localBoot, setLocalBoot] = useState<{ name: string; bytes: Uint8Array } | null>(null);
  const [localPart, setLocalPart] = useState<{ name: string; bytes: Uint8Array } | null>(null);
  const [localFw, setLocalFw] = useState<{ name: string; bytes: Uint8Array } | null>(null);
  const [usbBusy, setUsbBusy] = useState(false);
  const [usbPct, setUsbPct] = useState(0);
  const [usbLogs, setUsbLogs] = useState<string[]>([]);
  const [usbError, setUsbError] = useState<string | null>(null);
  const [usbSuccess, setUsbSuccess] = useState<string | null>(null);

  // Step 3 — ELRS Radio Provisioning state
  const [customElrsBin, setCustomElrsBin] = useState<{
    name: string;
    bytes: Uint8Array;
  } | null>(null);
  const [elrsBusy, setElrsBusy] = useState(false);
  const [elrsPct, setElrsPct] = useState(0);
  const [elrsLogs, setElrsLogs] = useState<string[]>([]);
  const [elrsError, setElrsError] = useState<string | null>(null);
  const [elrsSuccess, setElrsSuccess] = useState<string | null>(null);

  // Step 5 — Live Readiness Check state
  const [liveStatus, setLiveStatus] = useState<SystemStatusSnapshot | null>(null);
  const [liveBusy, setLiveBusy] = useState(false);
  const [liveNotice, setLiveNotice] = useState<string | null>(null);
  const [liveError, setLiveError] = useState<string | null>(null);

  const compatibleRadios = useMemo(() => getCompatibleElrsModules(role), [role]);
  const selectedRadioId: ElrsModuleId =
    role === 'R2MOTE_LITE' ? planner.liteElrs : planner.rxElrs;
  const activeRadioModule =
    compatibleRadios.find((m) => m.id === selectedRadioId) ?? compatibleRadios[0];

  const activeDisplayChoice: DisplayChoice =
    role === 'R2MOTE_LITE' ? planner.liteDisplay : planner.rxDisplay;

  const tier2Selected = hasTier2HardwareSelection(role, planner);

  // Poll live status when on Step 5 and connected
  useEffect(() => {
    if (step !== 5 || !activeClient) {
      setLiveStatus(null);
      return;
    }
    let cancelled = false;
    const poll = async () => {
      try {
        const st = await activeClient.getStatus();
        if (!cancelled) setLiveStatus(st);
      } catch {
        // Ignore transient poll errors
      }
    };
    poll();
    const id = setInterval(poll, 280);
    return () => {
      cancelled = true;
      clearInterval(id);
    };
  }, [step, activeClient]);

  const handleSelectRadio = (moduleId: ElrsModuleId) => {
    if (role === 'R2MOTE_LITE') {
      if (moduleId === 'radiomaster_xr1' || moduleId === 'radiomaster_rp3_v2') {
        onUpdatePlanner({ liteElrs: moduleId as LiteElrsChoice });
      }
    } else {
      onUpdatePlanner({ rxElrs: moduleId });
    }
  };

  const handleSelectDisplay = (disp: DisplayChoice) => {
    if (role === 'R2MOTE_LITE') {
      onUpdatePlanner({ liteDisplay: disp });
    } else {
      onUpdatePlanner({ rxDisplay: disp });
    }
    onUpdateConfig({ disp_type: disp });
  };

  const handleSelectCanKbps = (kbps: CanKbpsChoice) => {
    onUpdatePlanner({ canKbps: kbps });
    onUpdateConfig({ can_kbps: kbps });
  };

  // Step 2: Execute ESP32 USB Flash
  const handleFlashEsp32 = async () => {
    setUsbError(null);
    setUsbSuccess(null);
    setUsbLogs([]);
    setUsbPct(0);

    const logLine = (l: string) => setUsbLogs((prev) => [...prev.slice(-80), l]);

    try {
      setUsbBusy(true);
      if (activeClient) {
        await activeClient.disconnect().catch(() => {});
        onSetActiveClient(null, null);
      }

      let binaries: LoadedTargetBinaries;
      if (showLocalBinDrawer && localBoot && localPart && localFw) {
        binaries = {
          bootloader: localBoot.bytes,
          partitions: localPart.bytes,
          firmware: localFw.bytes,
          otadata: synthesizeInitialOtadata(),
        };
      } else {
        const slug = getTargetSlug(role, flashMb);
        const rel = releases[0];
        const target = rel?.targets[slug];
        if (!target) {
          throw new Error(`No release binaries found for ${slug}.`);
        }
        logLine(`Downloading ${slug} (${rel.tagName}) release artifacts...`);
        const [bRes, pRes, fRes] = await Promise.all([
          fetch(target.bootloaderUrl),
          fetch(target.partitionsUrl),
          fetch(target.firmwareUrl),
        ]);
        if (!bRes.ok || !pRes.ok || !fRes.ok) {
          throw new Error(
            `Release binary download returned HTTP ${bRes.status}/${pRes.status}/${fRes.status}. Open the offline .bin drawer below to select local build files.`
          );
        }
        binaries = {
          bootloader: new Uint8Array(await bRes.arrayBuffer()),
          partitions: new Uint8Array(await pRes.arrayBuffer()),
          firmware: new Uint8Array(await fRes.arrayBuffer()),
          otadata: synthesizeInitialOtadata(),
        };
      }

      const plan = buildUsbFlashPlan({
        role,
        flashMb,
        installMode,
        binaries,
        config,
      });

      const port = await requestBrowserSerialPort();
      const res = await executeR2MoteUsbFlash(port, plan, 460800, {
        onLog: logLine,
        onSegmentProgress: (_idx, _lbl, _w, _t, pct) => setUsbPct(pct),
      });

      setUsbPct(100);
      setUsbSuccess(
        locale === 'fr'
          ? `Firmware ${role} v${plan.fwVersion} flashé avec succès sur ${res.chipName} ! Passe à l’étape 3.`
          : `Successfully flashed ${role} v${plan.fwVersion} onto ${res.chipName}! Continue to Step 3.`
      );
    } catch (err) {
      setUsbError(err instanceof Error ? err.message : String(err));
    } finally {
      setUsbBusy(false);
    }
  };

  // Step 3: Execute ELRS USB Passthrough or TX Wi-Fi Trigger
  const handleFlashElrsUsb = async () => {
    setElrsError(null);
    setElrsSuccess(null);
    setElrsLogs([]);
    setElrsPct(0);

    const logLine = (l: string) => setElrsLogs((prev) => [...prev.slice(-80), l]);

    try {
      setElrsBusy(true);
      if (activeClient) {
        await activeClient.disconnect().catch(() => {});
        onSetActiveClient(null, null);
      }

      let elrsBytes: Uint8Array;
      if (customElrsBin) {
        elrsBytes = customElrsBin.bytes;
        logLine(`Using custom ELRS .bin: ${customElrsBin.name} (${elrsBytes.length} B)`);
      } else {
        const bundledName = activeRadioModule.bundledFirmwareFileByRole[role];
        const url = `./elrs/${bundledName}`;
        logLine(`Loading Stock ExpressLRS v${ELRS_STOCK_VERSION} preset (${url})...`);
        const res = await fetch(url);
        if (!res.ok) {
          throw new Error(
            `Preset "${bundledName}" not yet bundled in public/elrs/ (HTTP ${res.status}). Upload your ExpressLRS v${ELRS_STOCK_VERSION} (${ELRS_REGULATORY_DOMAIN}, wifi-on-interval=${ELRS_AUTO_WIFI_INTERVAL}) .bin below.`
          );
        }
        elrsBytes = new Uint8Array(await res.arrayBuffer());
      }

      const port = await requestBrowserSerialPort();
      const out = await executeElrsPassthroughFlash({
        port,
        elrsFirmware: elrsBytes,
        moduleName: activeRadioModule.name,
        onLog: logLine,
        onProgress: (pct) => setElrsPct(pct),
      });

      setElrsPct(100);
      setElrsSuccess(
        locale === 'fr'
          ? `${activeRadioModule.name} (${out.chipName}) flashé par passthrough USB ! Débranche/rebranche la carte puis passe à l’étape 4.`
          : `Flashed ${activeRadioModule.name} (${out.chipName}) via USB passthrough! Power-cycle the board and continue to Step 4.`
      );
    } catch (err) {
      setElrsError(err instanceof Error ? err.message : String(err));
    } finally {
      setElrsBusy(false);
    }
  };

  const handleTriggerLiteElrsWifi = async () => {
    setElrsError(null);
    setElrsSuccess(null);
    try {
      setElrsBusy(true);
      if (activeClient) {
        await activeClient.triggerElrsWifi();
      } else {
        const usb = new WebSerialR2MoteTransport();
        try {
          await usb.connect();
          await usb.triggerElrsWifi();
        } finally {
          await usb.disconnect();
        }
      }
      setElrsSuccess(
        locale === 'fr'
          ? 'Portail Wi-Fi "ExpressLRS TX" activé (mot de passe : expresslrs) -> ouvre http://10.0.0.1.'
          : 'Activated "ExpressLRS TX" Wi-Fi portal (password: expresslrs) -> open http://10.0.0.1.'
      );
    } catch (err) {
      setElrsError(err instanceof Error ? err.message : String(err));
    } finally {
      setElrsBusy(false);
    }
  };

  // Step 5: Connect Live Board
  const handleConnectLive = async (kind: 'usb' | 'wifi' | 'demo') => {
    setLiveError(null);
    setLiveNotice(null);
    try {
      setLiveBusy(true);
      if (activeClient) {
        await activeClient.disconnect().catch(() => {});
        onSetActiveClient(null, null);
      }
      const client: R2MoteTransportClient =
        kind === 'usb'
          ? new WebSerialR2MoteTransport()
          : kind === 'wifi'
            ? new MaintenanceHttpTransport('http://10.0.0.1')
            : new DemoSimulationTransport(role);
      const info = await client.connect();
      onSetActiveClient(client, info);
      const st = await client.getStatus();
      setLiveStatus(st);
    } catch (err) {
      setLiveError(err instanceof Error ? err.message : String(err));
    } finally {
      setLiveBusy(false);
    }
  };

  const handleDisconnectLive = async () => {
    if (!activeClient) return;
    await activeClient.disconnect().catch(() => {});
    onSetActiveClient(null, null);
    setLiveStatus(null);
  };

  const handleSaveStep1ChoicesLive = async () => {
    if (!activeClient) return;
    setLiveError(null);
    setLiveNotice(null);
    try {
      setLiveBusy(true);
      await activeClient.setConfig({
        disp_type: activeDisplayChoice,
        can_kbps: planner.canKbps,
      });
      setLiveNotice(
        locale === 'fr'
          ? 'Réglages Étape 1 enregistrés dans la NVS de la carte (< 100 ms) !'
          : 'Saved Step 1 settings directly to board NVS (< 100 ms)!'
      );
    } catch (err) {
      setLiveError(err instanceof Error ? err.message : String(err));
    } finally {
      setLiveBusy(false);
    }
  };

  const handleTestRumble = async () => {
    if (!activeClient) return;
    setLiveError(null);
    try {
      await activeClient.testRumble({ weak: 200, strong: 180, duration_ms: 220 });
      setLiveNotice(
        locale === 'fr'
          ? 'Impulsion de test envoyée à la manette !'
          : 'Sent test rumble pulse to controller!'
      );
    } catch (err) {
      setLiveError(err instanceof Error ? err.message : String(err));
    }
  };

  const stepsMeta: { id: WizardStep; short: string; icon: React.ReactNode }[] = [
    { id: 1, short: t.step1Short, icon: <Cpu className="w-4 h-4" /> },
    { id: 2, short: t.step2Short, icon: <HardDrive className="w-4 h-4" /> },
    { id: 3, short: t.step3Short, icon: <Radio className="w-4 h-4" /> },
    { id: 4, short: t.step4Short, icon: <Gamepad2 className="w-4 h-4" /> },
    { id: 5, short: t.step5Short, icon: <ShieldCheck className="w-4 h-4" /> },
  ];

  return (
    <div className="max-w-4xl mx-auto space-y-6">
      {/* Top Status Strip: URL Persistence Confirmation + Jump Shortcut */}
      <div className="flex flex-wrap items-center justify-between gap-2 text-xs">
        <div className="inline-flex items-center gap-1.5 px-3 py-1 rounded-full bg-slate-900/90 border border-slate-800 text-slate-300 font-mono">
          <Link2 className="w-3.5 h-3.5 text-sky-400" />
          <span>{t.urlSavedBadge}</span>
        </div>

        {step < 5 && (
          <button
            type="button"
            onClick={() => onChangeStep(5)}
            className="inline-flex items-center gap-1.5 text-sky-400 hover:text-sky-300 font-medium cursor-pointer"
          >
            <span>{t.alreadyFlashedJumpBtn}</span>
            <ArrowRight className="w-3.5 h-3.5" />
          </button>
        )}
      </div>

      {hasExplicitQuerySelections && step === 1 && (
        <div className="flex items-center gap-2 rounded-xl bg-sky-500/10 border border-sky-500/30 px-4 py-2.5 text-xs text-sky-200">
          <Info className="w-4 h-4 text-sky-400 shrink-0" />
          <span>{t.prefilledNotice}</span>
        </div>
      )}

      {/* Horizontal 5-Step Stepper */}
      <ol className="grid grid-cols-5 gap-2" aria-label="Wizard Progress">
        {stepsMeta.map((s) => {
          const isCurrent = step === s.id;
          const isDone = step > s.id;
          return (
            <li key={s.id}>
              <button
                type="button"
                onClick={() => onChangeStep(s.id)}
                className={`w-full flex flex-col sm:flex-row items-center justify-center sm:justify-start gap-2 px-2.5 py-2.5 rounded-xl border text-xs transition cursor-pointer ${
                  isCurrent
                    ? 'bg-sky-500/20 border-sky-400 text-slate-100 font-bold shadow-[0_0_16px_rgba(56,189,248,0.18)]'
                    : isDone
                      ? 'bg-emerald-500/10 border-emerald-500/35 text-emerald-200 font-medium'
                      : 'bg-slate-900/60 border-slate-800 text-slate-400 hover:text-slate-200'
                }`}
              >
                <span
                  className={`flex items-center justify-center w-6 h-6 rounded-full font-mono text-[11px] shrink-0 ${
                    isCurrent
                      ? 'bg-sky-400 text-slate-950 font-bold'
                      : isDone
                        ? 'bg-emerald-500/30 text-emerald-200'
                        : 'bg-slate-800 text-slate-400'
                  }`}
                >
                  {isDone ? '✓' : s.id}
                </span>
                <span className="truncate text-[11px] sm:text-xs">{s.short}</span>
              </button>
            </li>
          );
        })}
      </ol>

      {/* ==================== FOCUSED SINGLE-STEP CARD ==================== */}
      <div className="rounded-2xl border border-slate-800 bg-[#0b1220]/95 p-6 sm:p-7 space-y-6 shadow-xl">
        {/* ---------- STEP 1: HARDWARE & BOARD SELECTION ---------- */}
        {step === 1 && (
          <div className="space-y-6">
            <div>
              <h2 className="text-xl font-bold text-slate-100">{t.step1Title}</h2>
              <p className="text-xs sm:text-sm text-slate-400 mt-1">{t.step1Subtitle}</p>
            </div>

            {tier2Selected && (
              <div className="flex items-start gap-2.5 rounded-xl bg-purple-500/10 border border-purple-500/35 p-3.5 text-xs text-purple-200">
                <AlertTriangle className="w-4 h-4 text-purple-400 shrink-0 mt-0.5" />
                <div>
                  <div className="font-bold">{t.tier2SelectionNoticeTitle}</div>
                  <p className="text-purple-200/85 mt-0.5">{t.tier2SelectionNoticeBody}</p>
                </div>
              </div>
            )}

            {/* Board Role Cards */}
            <div className="space-y-2">
              <label className="block text-xs font-bold uppercase tracking-wider text-slate-300">
                {t.chooseBoardLabel}
              </label>
              <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
                <button
                  type="button"
                  onClick={() => onChangeRole('R2MOTE_LITE')}
                  className={`text-left rounded-xl p-4 border transition cursor-pointer ${
                    role === 'R2MOTE_LITE'
                      ? 'bg-sky-500/15 border-sky-400 text-slate-100'
                      : 'bg-slate-950/70 border-slate-800 text-slate-300 hover:border-slate-700'
                  }`}
                >
                  <div className="text-sm font-bold text-sky-300">{t.liteCardTitle}</div>
                  <p className="text-xs text-slate-400 mt-1">{t.liteCardDesc}</p>
                </button>

                <button
                  type="button"
                  onClick={() => onChangeRole('R2MOTE_RX')}
                  className={`text-left rounded-xl p-4 border transition cursor-pointer ${
                    role === 'R2MOTE_RX'
                      ? 'bg-emerald-500/15 border-emerald-400 text-slate-100'
                      : 'bg-slate-950/70 border-slate-800 text-slate-300 hover:border-slate-700'
                  }`}
                >
                  <div className="text-sm font-bold text-emerald-300">{t.rxCardTitle}</div>
                  <p className="text-xs text-slate-400 mt-1">{t.rxCardDesc}</p>
                </button>
              </div>
            </div>

            {/* Flash Size + Radio Module */}
            <div className="grid grid-cols-1 sm:grid-cols-2 gap-4">
              <div className="space-y-1.5">
                <label className="block text-xs font-bold uppercase tracking-wider text-slate-300">
                  {t.flashSizeLabel}
                </label>
                <select
                  value={flashMb}
                  onChange={(e) => onChangeFlashMb(Number(e.target.value) as FlashSizeMb)}
                  className="w-full rounded-xl bg-slate-950 border border-slate-700 px-3.5 py-2.5 text-xs text-slate-100"
                >
                  <option value={4}>4 MB — {t.flash4MbDesc}</option>
                  <option value={8}>8 MB — {t.flash8MbDesc}</option>
                </select>
              </div>

              <div className="space-y-1.5">
                <label className="block text-xs font-bold uppercase tracking-wider text-slate-300">
                  {t.radioModuleLabel}
                </label>
                <select
                  value={activeRadioModule.id}
                  onChange={(e) => handleSelectRadio(e.target.value as ElrsModuleId)}
                  className="w-full rounded-xl bg-slate-950 border border-slate-700 px-3.5 py-2.5 text-xs text-slate-100"
                >
                  {compatibleRadios.map((m) => (
                    <option key={m.id} value={m.id}>
                      {m.name} ({m.maxPowerMw} mW)
                    </option>
                  ))}
                </select>
              </div>
            </div>

            {/* Optional Display + CAN Speed (if RX) */}
            <div className="grid grid-cols-1 sm:grid-cols-2 gap-4">
              <div className="space-y-1.5">
                <label className="block text-xs font-bold uppercase tracking-wider text-slate-300">
                  {t.displayOptionLabel}
                </label>
                <select
                  value={activeDisplayChoice}
                  onChange={(e) =>
                    handleSelectDisplay(Number(e.target.value) as DisplayChoice)
                  }
                  className="w-full rounded-xl bg-slate-950 border border-slate-700 px-3.5 py-2.5 text-xs text-slate-100"
                >
                  {DISPLAY_TYPES.map((d) => (
                    <option key={d.value} value={d.value}>
                      {d.label}
                    </option>
                  ))}
                </select>
              </div>

              {role === 'R2MOTE_RX' && (
                <div className="space-y-1.5">
                  <label className="block text-xs font-bold uppercase tracking-wider text-slate-300">
                    {t.canSpeedLabel}
                  </label>
                  <select
                    value={planner.canKbps}
                    onChange={(e) =>
                      handleSelectCanKbps(Number(e.target.value) as CanKbpsChoice)
                    }
                    className="w-full rounded-xl bg-slate-950 border border-slate-700 px-3.5 py-2.5 text-xs text-slate-100"
                  >
                    {CAN_KBPS_OPTIONS.map((kbps) => (
                      <option key={kbps} value={kbps}>
                        {kbps} kbps {kbps === 125 ? '(C2B5 Transitional)' : kbps === 500 ? '(C2B5 Target)' : ''}
                      </option>
                    ))}
                  </select>
                </div>
              )}
            </div>

            <div className="flex justify-end pt-2">
              <button
                type="button"
                onClick={() => onChangeStep(2)}
                className="inline-flex items-center gap-2 px-5 py-2.5 rounded-xl bg-sky-500 hover:bg-sky-400 text-slate-950 font-bold text-sm transition cursor-pointer"
              >
                <span>{t.nextBtn}</span>
                <ArrowRight className="w-4 h-4" />
              </button>
            </div>
          </div>
        )}

        {/* ---------- STEP 2: FLASH R2MOTE ESP32 FIRMWARE ---------- */}
        {step === 2 && (
          <div className="space-y-6">
            <div>
              <h2 className="text-xl font-bold text-slate-100">{t.step2Title}</h2>
              <p className="text-xs sm:text-sm text-slate-400 mt-1">{t.step2Subtitle}</p>
            </div>

            <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
              <button
                type="button"
                onClick={() => setInstallMode('clean_install')}
                className={`text-left rounded-xl p-4 border transition cursor-pointer ${
                  installMode === 'clean_install'
                    ? 'bg-sky-500/15 border-sky-400 text-slate-100'
                    : 'bg-slate-950/70 border-slate-800 text-slate-300'
                }`}
              >
                <div className="text-sm font-bold text-sky-300">{t.cleanInstallTitle}</div>
                <p className="text-xs text-slate-400 mt-1">{t.cleanInstallDesc}</p>
              </button>

              <button
                type="button"
                onClick={() => setInstallMode('firmware_only')}
                className={`text-left rounded-xl p-4 border transition cursor-pointer ${
                  installMode === 'firmware_only'
                    ? 'bg-amber-500/15 border-amber-400 text-slate-100'
                    : 'bg-slate-950/70 border-slate-800 text-slate-300'
                }`}
              >
                <div className="text-sm font-bold text-amber-300">{t.updateOnlyTitle}</div>
                <p className="text-xs text-slate-400 mt-1">{t.updateOnlyDesc}</p>
              </button>
            </div>

            {/* Collapsible Local .bin Override */}
            <div className="rounded-xl bg-slate-950/70 border border-slate-800 p-3.5 space-y-3">
              <button
                type="button"
                onClick={() => setShowLocalBinDrawer((v) => !v)}
                className="flex items-center gap-2 text-xs font-mono text-slate-300 hover:text-sky-300 cursor-pointer"
              >
                <FolderUp className="w-4 h-4 text-sky-400" />
                <span>{t.localOverrideToggle}</span>
              </button>

              {showLocalBinDrawer && (
                <div className="grid grid-cols-1 sm:grid-cols-3 gap-2.5 pt-2 text-xs">
                  {(
                    [
                      { label: 'bootloader.bin', state: localBoot, setter: setLocalBoot },
                      { label: 'partitions.bin', state: localPart, setter: setLocalPart },
                      { label: 'firmware.bin', state: localFw, setter: setLocalFw },
                    ] as const
                  ).map((slot) => (
                    <label
                      key={slot.label}
                      className="flex flex-col gap-1 rounded-lg bg-slate-900 border border-slate-700 p-2.5 cursor-pointer"
                    >
                      <span className="font-mono text-[11px] text-slate-300">{slot.label}</span>
                      <span className="truncate text-[11px] text-sky-300">
                        {slot.state ? slot.state.name : 'Choose .bin...'}
                      </span>
                      <input
                        type="file"
                        accept=".bin"
                        className="hidden"
                        onChange={async (e) => {
                          const f = e.target.files?.[0];
                          if (!f) return;
                          const bytes = await readBrowserFileBytes(f);
                          if (slot.label === 'firmware.bin') {
                            const check = validateFirmwareSentinel(bytes, role, flashMb);
                            if (!check.ok) {
                              setUsbError(check.message);
                              return;
                            }
                          }
                          slot.setter({ name: f.name, bytes });
                        }}
                      />
                    </label>
                  ))}
                </div>
              )}
            </div>

            {/* Primary USB Flash Action */}
            <div className="space-y-3">
              <button
                type="button"
                disabled={usbBusy}
                onClick={handleFlashEsp32}
                className="w-full inline-flex items-center justify-center gap-2 px-5 py-3.5 rounded-xl bg-gradient-to-r from-sky-500 to-cyan-400 hover:from-sky-400 hover:to-cyan-300 text-slate-950 font-bold text-sm disabled:opacity-50 transition cursor-pointer"
              >
                <Zap className="w-4 h-4" />
                <span>{usbBusy ? `${t.flashingUsbBusy} (${usbPct}%)` : t.flashUsbBtn}</span>
              </button>

              {usbBusy && (
                <div className="h-2 rounded-full bg-slate-900 overflow-hidden">
                  <div
                    className="h-full bg-sky-400 transition-all"
                    style={{ width: `${usbPct}%` }}
                  />
                </div>
              )}

              {usbError && (
                <div className="rounded-xl bg-rose-500/10 border border-rose-500/40 p-3 text-xs text-rose-200">
                  {usbError}
                </div>
              )}

              {usbSuccess && (
                <div className="rounded-xl bg-emerald-500/15 border border-emerald-500/40 p-3 text-xs text-emerald-200 font-semibold">
                  {usbSuccess}
                </div>
              )}

              {usbLogs.length > 0 && (
                <pre className="max-h-32 overflow-auto rounded-xl bg-slate-950 border border-slate-800 p-3 text-[11px] font-mono text-slate-400">
                  {usbLogs.join('\n')}
                </pre>
              )}
            </div>

            <div className="flex flex-wrap items-center justify-between gap-3 pt-2 border-t border-slate-800">
              <button
                type="button"
                onClick={() => onChangeStep(1)}
                className="inline-flex items-center gap-1.5 px-4 py-2 rounded-xl bg-slate-900 hover:bg-slate-800 text-xs text-slate-200 cursor-pointer"
              >
                <ArrowLeft className="w-3.5 h-3.5" />
                <span>{t.backBtn}</span>
              </button>

              <div className="flex items-center gap-2">
                <button
                  type="button"
                  onClick={() => onChangeStep(3)}
                  className="inline-flex items-center gap-1.5 px-4 py-2 rounded-xl bg-slate-800 hover:bg-slate-700 text-xs text-slate-200 cursor-pointer"
                >
                  <SkipForward className="w-3.5 h-3.5" />
                  <span>{t.skipStepBtn}</span>
                </button>
                <button
                  type="button"
                  onClick={() => onChangeStep(3)}
                  className="inline-flex items-center gap-1.5 px-5 py-2 rounded-xl bg-sky-500 hover:bg-sky-400 text-slate-950 font-bold text-xs cursor-pointer"
                >
                  <span>{t.nextBtn}</span>
                  <ArrowRight className="w-3.5 h-3.5" />
                </button>
              </div>
            </div>
          </div>
        )}

        {/* ---------- STEP 3: PROVISION EXPRESSLRS SUB-MODULE ---------- */}
        {step === 3 && (
          <div className="space-y-6">
            <div>
              <h2 className="text-xl font-bold text-slate-100">{t.step3Title}</h2>
              <p className="text-xs sm:text-sm text-slate-400 mt-1">{t.step3Subtitle}</p>
            </div>

            <div className="rounded-xl bg-slate-950/80 border border-slate-800 p-4 space-y-3">
              <div className="flex flex-wrap items-center justify-between gap-2">
                <span className="text-xs font-bold text-sky-300">{t.elrsUsbCardTitle}</span>
                <span className="px-2 py-0.5 rounded font-mono text-[11px] bg-sky-500/15 text-sky-200 border border-sky-500/30">
                  {activeRadioModule.name}
                </span>
              </div>
              <p className="text-xs text-slate-400">{t.elrsUsbCardDesc}</p>

              <label className="inline-flex items-center gap-2 text-xs text-slate-300 cursor-pointer">
                <FolderUp className="w-4 h-4 text-sky-400" />
                <span>
                  {customElrsBin
                    ? `Custom .bin: ${customElrsBin.name}`
                    : locale === 'fr'
                      ? 'Optionnel : charger un fichier ExpressLRS .bin personnalisé'
                      : 'Optional: upload a custom ExpressLRS .bin file'}
                </span>
                <input
                  type="file"
                  accept=".bin"
                  className="hidden"
                  onChange={async (e) => {
                    const f = e.target.files?.[0];
                    if (!f) return;
                    setCustomElrsBin({ name: f.name, bytes: await readBrowserFileBytes(f) });
                  }}
                />
              </label>

              <button
                type="button"
                disabled={elrsBusy}
                onClick={handleFlashElrsUsb}
                className="w-full inline-flex items-center justify-center gap-2 px-5 py-3 rounded-xl bg-gradient-to-r from-sky-500 to-cyan-400 hover:from-sky-400 hover:to-cyan-300 text-slate-950 font-bold text-sm disabled:opacity-50 transition cursor-pointer"
              >
                <Radio className="w-4 h-4" />
                <span>
                  {elrsBusy ? `${elrsPct}%...` : `${t.flashElrsUsbBtn} (${activeRadioModule.name})`}
                </span>
              </button>
            </div>

            {role === 'R2MOTE_LITE' && (
              <div className="rounded-xl bg-slate-950/60 border border-slate-800 p-4 space-y-2.5">
                <div className="text-xs font-bold text-amber-300">{t.elrsWifiCardTitle}</div>
                <p className="text-xs text-slate-400">{t.elrsWifiCardDesc}</p>
                <button
                  type="button"
                  disabled={elrsBusy}
                  onClick={handleTriggerLiteElrsWifi}
                  className="inline-flex items-center gap-2 px-4 py-2 rounded-lg bg-amber-500/20 hover:bg-amber-500/30 border border-amber-400/40 text-xs font-semibold text-amber-200 cursor-pointer"
                >
                  <Wifi className="w-3.5 h-3.5" />
                  <span>{t.triggerElrsWifiBtn}</span>
                </button>
              </div>
            )}

            {elrsError && (
              <div className="rounded-xl bg-rose-500/10 border border-rose-500/40 p-3 text-xs text-rose-200">
                {elrsError}
              </div>
            )}
            {elrsSuccess && (
              <div className="rounded-xl bg-emerald-500/15 border border-emerald-500/40 p-3 text-xs text-emerald-200 font-semibold">
                {elrsSuccess}
              </div>
            )}
            {elrsLogs.length > 0 && (
              <pre className="max-h-28 overflow-auto rounded-xl bg-slate-950 border border-slate-800 p-3 text-[11px] font-mono text-slate-400">
                {elrsLogs.join('\n')}
              </pre>
            )}

            <div className="flex flex-wrap items-center justify-between gap-3 pt-2 border-t border-slate-800">
              <button
                type="button"
                onClick={() => onChangeStep(2)}
                className="inline-flex items-center gap-1.5 px-4 py-2 rounded-xl bg-slate-900 hover:bg-slate-800 text-xs text-slate-200 cursor-pointer"
              >
                <ArrowLeft className="w-3.5 h-3.5" />
                <span>{t.backBtn}</span>
              </button>

              <div className="flex items-center gap-2">
                <button
                  type="button"
                  onClick={() => onChangeStep(4)}
                  className="inline-flex items-center gap-1.5 px-4 py-2 rounded-xl bg-slate-800 hover:bg-slate-700 text-xs text-slate-200 cursor-pointer"
                >
                  <SkipForward className="w-3.5 h-3.5" />
                  <span>{t.skipStepBtn}</span>
                </button>
                <button
                  type="button"
                  onClick={() => onChangeStep(4)}
                  className="inline-flex items-center gap-1.5 px-5 py-2 rounded-xl bg-sky-500 hover:bg-sky-400 text-slate-950 font-bold text-xs cursor-pointer"
                >
                  <span>{t.nextBtn}</span>
                  <ArrowRight className="w-3.5 h-3.5" />
                </button>
              </div>
            </div>
          </div>
        )}

        {/* ---------- STEP 4: PHYSICAL RF & GAMEPAD PAIRING GUIDE ---------- */}
        {step === 4 && (
          <div className="space-y-6">
            <div>
              <h2 className="text-xl font-bold text-slate-100">{t.step4Title}</h2>
              <p className="text-xs sm:text-sm text-slate-400 mt-1">{t.step4Subtitle}</p>
            </div>

            <div className="grid grid-cols-1 md:grid-cols-2 gap-4">
              {/* Card A: RF Bind */}
              <div className="rounded-xl bg-slate-950/80 border border-amber-500/30 p-4 space-y-3">
                <div className="flex items-center justify-between">
                  <span className="text-sm font-bold text-amber-300">{t.bindRfTitle}</span>
                  <span className="px-2 py-0.5 rounded font-mono text-[10px] bg-amber-500/15 text-amber-200 animate-pulse">
                    BIND / WIFI &lt; 1s
                  </span>
                </div>
                <ol className="space-y-2 text-xs text-slate-300 list-decimal list-inside">
                  <li>{t.bindRfStep1}</li>
                  <li>{t.bindRfStep2}</li>
                  <li className="text-emerald-300 font-medium">{t.bindRfStep3}</li>
                </ol>
              </div>

              {/* Card B: Convention Lock Gamepad Pairing */}
              <div className="rounded-xl bg-slate-950/80 border border-sky-500/30 p-4 space-y-3">
                <div className="flex items-center justify-between">
                  <span className="text-sm font-bold text-sky-300">{t.pairPadTitle}</span>
                  <span className="px-2 py-0.5 rounded font-mono text-[10px] bg-sky-500/15 text-sky-200">
                    PAIR 3s Hold
                  </span>
                </div>
                {role === 'R2MOTE_RX' && (
                  <p className="rounded-lg bg-slate-900 p-2 text-[11px] text-amber-200">
                    {t.rxPairPadNote}
                  </p>
                )}
                <ol className="space-y-2 text-xs text-slate-300 list-decimal list-inside">
                  <li>{t.pairPadStep1}</li>
                  <li>{t.pairPadStep2}</li>
                  <li className="text-emerald-300 font-medium">{t.pairPadStep3}</li>
                </ol>
              </div>
            </div>

            <div className="flex items-center justify-between pt-2 border-t border-slate-800">
              <button
                type="button"
                onClick={() => onChangeStep(3)}
                className="inline-flex items-center gap-1.5 px-4 py-2 rounded-xl bg-slate-900 hover:bg-slate-800 text-xs text-slate-200 cursor-pointer"
              >
                <ArrowLeft className="w-3.5 h-3.5" />
                <span>{t.backBtn}</span>
              </button>

              <button
                type="button"
                onClick={() => onChangeStep(5)}
                className="inline-flex items-center gap-1.5 px-5 py-2.5 rounded-xl bg-sky-500 hover:bg-sky-400 text-slate-950 font-bold text-xs sm:text-sm cursor-pointer"
              >
                <span>{t.nextBtn}</span>
                <ArrowRight className="w-4 h-4" />
              </button>
            </div>
          </div>
        )}

        {/* ---------- STEP 5: LIVE READINESS CHECK ---------- */}
        {step === 5 && (
          <div className="space-y-6">
            <div>
              <h2 className="text-xl font-bold text-slate-100">{t.step5Title}</h2>
              <p className="text-xs sm:text-sm text-slate-400 mt-1">{t.step5Subtitle}</p>
            </div>

            {/* Connection Toolbar */}
            <div className="flex flex-wrap items-center gap-2.5">
              {!activeClient ? (
                <>
                  <button
                    type="button"
                    disabled={liveBusy}
                    onClick={() => handleConnectLive('usb')}
                    className="inline-flex items-center gap-2 px-4 py-2.5 rounded-xl bg-sky-500 hover:bg-sky-400 text-slate-950 font-bold text-xs cursor-pointer"
                  >
                    <Usb className="w-4 h-4" />
                    <span>{t.connectUsbBtn}</span>
                  </button>
                  <button
                    type="button"
                    disabled={liveBusy}
                    onClick={() => handleConnectLive('wifi')}
                    className="inline-flex items-center gap-2 px-4 py-2.5 rounded-xl bg-slate-800 hover:bg-slate-700 border border-slate-700 text-slate-100 font-semibold text-xs cursor-pointer"
                  >
                    <Wifi className="w-4 h-4 text-amber-400" />
                    <span>{t.connectWifiBtn}</span>
                  </button>
                  <button
                    type="button"
                    disabled={liveBusy}
                    onClick={() => handleConnectLive('demo')}
                    className="inline-flex items-center gap-2 px-4 py-2.5 rounded-xl bg-slate-900 hover:bg-slate-800 border border-slate-700 text-slate-300 text-xs cursor-pointer"
                  >
                    <Play className="w-4 h-4 text-emerald-400" />
                    <span>{t.connectDemoBtn}</span>
                  </button>
                </>
              ) : (
                <>
                  <button
                    type="button"
                    onClick={handleDisconnectLive}
                    className="inline-flex items-center gap-2 px-4 py-2 rounded-xl bg-rose-500/20 hover:bg-rose-500/30 border border-rose-500/40 text-rose-200 text-xs font-semibold cursor-pointer"
                  >
                    <Power className="w-4 h-4" />
                    <span>{t.disconnectBtn}</span>
                  </button>

                  <button
                    type="button"
                    disabled={liveBusy}
                    onClick={handleSaveStep1ChoicesLive}
                    className="inline-flex items-center gap-2 px-4 py-2 rounded-xl bg-emerald-500/20 hover:bg-emerald-500/30 border border-emerald-400/40 text-emerald-200 text-xs font-semibold cursor-pointer"
                  >
                    <Save className="w-4 h-4" />
                    <span>{t.applyStep1ToBoardBtn}</span>
                  </button>

                  {(connectedInfo?.role ?? role) === 'R2MOTE_LITE' && (
                    <button
                      type="button"
                      onClick={handleTestRumble}
                      className="inline-flex items-center gap-2 px-4 py-2 rounded-xl bg-purple-500/20 hover:bg-purple-500/30 border border-purple-400/40 text-purple-200 text-xs font-semibold cursor-pointer"
                    >
                      <Vibrate className="w-4 h-4" />
                      <span>{t.testRumbleBtn}</span>
                    </button>
                  )}
                </>
              )}
            </div>

            {liveError && (
              <div className="rounded-xl bg-rose-500/10 border border-rose-500/40 p-3 text-xs text-rose-200">
                {liveError}
              </div>
            )}
            {liveNotice && (
              <div className="rounded-xl bg-emerald-500/15 border border-emerald-500/40 p-3 text-xs text-emerald-200">
                {liveNotice}
              </div>
            )}

            {/* 4-Card Green-Light Health Summary */}
            <div className="grid grid-cols-1 sm:grid-cols-2 gap-3.5">
              {/* 1. Firmware & NVS */}
              <div className="rounded-xl bg-slate-950/80 border border-slate-800 p-4 space-y-1">
                <div className="flex items-center justify-between text-xs font-bold text-slate-200">
                  <span>{t.checkFirmware}</span>
                  {liveStatus?.self_test_passed ? (
                    <span className="inline-flex items-center gap-1 text-emerald-400 font-mono">
                      <CheckCircle2 className="w-4 h-4" /> {t.statusReady}
                    </span>
                  ) : (
                    <span className="text-slate-500 font-mono text-[11px]">{t.statusWaiting}</span>
                  )}
                </div>
                <div className="text-xs font-mono text-slate-400">
                  {connectedInfo
                    ? `${connectedInfo.role} v${connectedInfo.fw_version} (${connectedInfo.running_partition})`
                    : '—'}
                </div>
              </div>

              {/* 2. Gamepad */}
              <div className="rounded-xl bg-slate-950/80 border border-slate-800 p-4 space-y-1">
                <div className="flex items-center justify-between text-xs font-bold text-slate-200">
                  <span>{t.checkGamepad}</span>
                  {liveStatus?.gamepad.connected ? (
                    <span className="inline-flex items-center gap-1 text-emerald-400 font-mono">
                      <CheckCircle2 className="w-4 h-4" /> {liveStatus.gamepad.battery_pct}%
                    </span>
                  ) : (
                    <span className="text-slate-500 font-mono text-[11px]">{t.statusWaiting}</span>
                  )}
                </div>
                <div className="text-xs font-mono text-slate-400">
                  {liveStatus
                    ? `LX:${liveStatus.gamepad.lx} LY:${liveStatus.gamepad.ly} · Btns:0x${liveStatus.gamepad.buttons.toString(16).toUpperCase()}`
                    : '—'}
                </div>
              </div>

              {/* 3. RF Link */}
              <div className="rounded-xl bg-slate-950/80 border border-slate-800 p-4 space-y-1">
                <div className="flex items-center justify-between text-xs font-bold text-slate-200">
                  <span>{t.checkRfLink}</span>
                  {liveStatus?.rf_linked ? (
                    <span className="inline-flex items-center gap-1 text-emerald-400 font-mono">
                      <CheckCircle2 className="w-4 h-4" /> LQ {liveStatus.rf_lq_pct}%
                    </span>
                  ) : (
                    <span className="text-slate-500 font-mono text-[11px]">{t.statusWaiting}</span>
                  )}
                </div>
                <div className="text-xs font-mono text-slate-400">
                  {liveStatus
                    ? `RSSI ${liveStatus.rf_rssi_dbm} dBm · 333 Hz Full Res`
                    : '—'}
                </div>
              </div>

              {/* 4. Droid Bus & Failsafe */}
              <div className="rounded-xl bg-slate-950/80 border border-slate-800 p-4 space-y-1">
                <div className="flex items-center justify-between text-xs font-bold text-slate-200">
                  <span>{t.checkDroidBus}</span>
                  {liveStatus && !liveStatus.failsafe_active ? (
                    <span className="inline-flex items-center gap-1 text-emerald-400 font-mono">
                      <CheckCircle2 className="w-4 h-4" /> {t.statusReady}
                    </span>
                  ) : (
                    <span className="text-slate-500 font-mono text-[11px]">{t.statusWaiting}</span>
                  )}
                </div>
                <div className="text-xs font-mono text-slate-400">
                  {liveStatus
                    ? `CAN mask 0b${liveStatus.telemetry.online_boards_mask.toString(2)} · VIN ${(liveStatus.telemetry.rx_vin_mv / 1000).toFixed(1)} V`
                    : '—'}
                </div>
              </div>
            </div>

            {/* Bridge to Full Advanced Mode */}
            <div className="flex flex-wrap items-center justify-between gap-3 pt-3 border-t border-slate-800">
              <button
                type="button"
                onClick={() => onChangeStep(4)}
                className="inline-flex items-center gap-1.5 px-4 py-2 rounded-xl bg-slate-900 hover:bg-slate-800 text-xs text-slate-200 cursor-pointer"
              >
                <ArrowLeft className="w-3.5 h-3.5" />
                <span>{t.backBtn}</span>
              </button>

              <button
                type="button"
                onClick={onSwitchToAdvanced}
                className="inline-flex items-center gap-2 px-4 py-2.5 rounded-xl bg-amber-500/20 hover:bg-amber-500/30 border border-amber-400/50 text-amber-200 text-xs font-bold transition cursor-pointer"
              >
                <Wrench className="w-4 h-4" />
                <span>{t.openAdvancedFullBtn}</span>
              </button>
            </div>
          </div>
        )}
      </div>
    </div>
  );
};
