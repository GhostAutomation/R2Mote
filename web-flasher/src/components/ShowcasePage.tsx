import React, { Suspense, useEffect, useMemo, useRef, useState } from 'react';
import {
  AlertOctagon,
  ArrowRight,
  Boxes,
  CheckCircle2,
  Cpu,
  Download,
  ExternalLink,
  FileSpreadsheet,
  FolderGit2,
  Gamepad2,
  Info,
  Layers,
  Lock,
  Radio,
  RotateCcw,
  ShieldCheck,
  Sliders,
  Sparkles,
  Vibrate,
  Zap,
} from 'lucide-react';
import { DISPLAY_TYPES, type BoardRole } from '../types/r2mote';
import { getCompatibleElrsModules, type ElrsModuleId } from '../lib/elrsCatalog';
import {
  buildTailoredShoppingList,
  formatShoppingListCsv,
  HARDWARE_TRAP_WARNINGS,
  REPO_RESOURCE_LINKS,
} from '../lib/hardwareCatalog';
import { TRANSLATIONS, type Locale } from '../lib/i18n';
import {
  createDefaultPlannerState,
  type DisplayChoice,
  type DroidBusChoice,
  type GamepadChoice,
  type HardwarePlannerState,
  type LiteBatteryChoice,
  type LiteElrsChoice,
} from '../lib/portalState';
import { triggerBrowserDownload } from '../lib/pwaCache';
import type { InspectBoardTarget } from './Showcase3DScene';

const LazyShowcase3DScene = React.lazy(() => import('./Showcase3DScene'));

interface ShowcasePageProps {
  locale: Locale;
  planner: HardwarePlannerState;
  onUpdatePlanner: (patch: Partial<HardwarePlannerState>) => void;
  onResetPlanner: () => void;
  onOpenConfigure: (preferredRole?: BoardRole) => void;
}

const SceneFallback: React.FC<{ label: string; heightClass: string }> = ({
  label,
  heightClass,
}) => (
  <div
    className={`w-full ${heightClass} rounded-2xl border border-slate-800/90 bg-slate-950/70 flex flex-col items-center justify-center gap-2 text-xs font-mono text-slate-400`}
  >
    <Cpu className="w-6 h-6 text-sky-400 animate-pulse" />
    <span>{label}</span>
  </div>
);

export const ShowcasePage: React.FC<ShowcasePageProps> = ({
  locale,
  planner,
  onUpdatePlanner,
  onResetPlanner,
  onOpenConfigure,
}) => {
  const t = TRANSLATIONS[locale];

  // Act 2: Scroll-driven Exploded View state + manual scrub override
  const explodeSectionRef = useRef<HTMLDivElement | null>(null);
  const [explodeAmount, setExplodeAmount] = useState<number>(0.35);
  const [manualExplode, setManualExplode] = useState<boolean>(false);
  const [explodedBoardTab, setExplodedBoardTab] = useState<InspectBoardTarget>('lite');

  // Act 3: Hardware Planner 3D inspection state
  const [plannerBoardPreview, setPlannerBoardPreview] = useState<'lite' | 'rx'>('lite');
  const [plannerExploded, setPlannerExploded] = useState<boolean>(false);
  const [hoveredPart, setHoveredPart] = useState<string | null>(null);

  useEffect(() => {
    if (manualExplode || typeof window === 'undefined') return;
    const handleScroll = () => {
      const el = explodeSectionRef.current;
      if (!el) return;
      const rect = el.getBoundingClientRect();
      const vh = window.innerHeight || 800;
      // Progress 0 when section enters bottom, peaking around center of viewport
      const raw = (vh * 0.85 - rect.top) / Math.max(rect.height * 0.85, 320);
      const clamped = Math.max(0, Math.min(1, raw));
      // Smooth bell/ramp curve: 0 -> 1 -> 0.65
      const shaped =
        clamped <= 0.68
          ? clamped / 0.68
          : Math.max(0.45, 1 - (clamped - 0.68) * 1.1);
      setExplodeAmount(Number(shaped.toFixed(3)));
    };
    handleScroll();
    window.addEventListener('scroll', handleScroll, { passive: true });
    return () => window.removeEventListener('scroll', handleScroll);
  }, [manualExplode]);

  const liteRadioModules = useMemo(() => getCompatibleElrsModules('R2MOTE_LITE'), []);
  const rxRadioModules = useMemo(() => getCompatibleElrsModules('R2MOTE_RX'), []);
  const shoppingList = useMemo(() => buildTailoredShoppingList(planner), [planner]);
  const liteItems = useMemo(
    () => shoppingList.filter((i) => i.board === 'R2MOTE_LITE'),
    [shoppingList]
  );
  const rxItems = useMemo(
    () => shoppingList.filter((i) => i.board === 'R2MOTE_RX'),
    [shoppingList]
  );

  const applyPreset = (preset: 'c2b5' | 'shadow' | 'oled') => {
    const base = createDefaultPlannerState();
    if (preset === 'c2b5') {
      onUpdatePlanner({
        ...base,
        gamepad: 'ble_wireless',
        liteBattery: '18650',
        liteElrs: 'radiomaster_xr1',
        rxElrs: 'radiomaster_rp3_v2',
        droidBus: 'c2b5_can',
        canKbps: 500,
      });
    } else if (preset === 'shadow') {
      onUpdatePlanner({
        ...base,
        gamepad: 'usb_xbox360',
        liteBattery: '18650',
        liteElrs: 'radiomaster_xr1',
        rxElrs: 'radiomaster_rp1',
        droidBus: 'framed_uart',
      });
    } else {
      onUpdatePlanner({
        liteDisplay: 2,
        rxDisplay: 2,
      });
    }
  };

  const handleDownloadCsv = () => {
    const csv = formatShoppingListCsv(shoppingList, locale);
    triggerBrowserDownload(
      `r2mote-shopping-list-${locale}.csv`,
      new TextEncoder().encode(csv),
      'text/csv;charset=utf-8'
    );
  };

  return (
    <div className="space-y-20 pb-12">
      {/* ==================== ACT 1: HERO + 3D RF BRIDGE ==================== */}
      <section className="pt-4 sm:pt-8">
        <div className="grid grid-cols-1 lg:grid-cols-12 gap-8 items-center">
          <div className="lg:col-span-6 space-y-6">
            <div className="inline-flex items-center gap-2 px-3 py-1 rounded-full bg-sky-500/10 border border-sky-400/30 text-xs font-mono text-sky-300">
              <Radio className="w-3.5 h-3.5 text-sky-400 animate-pulse" />
              <span>{t.hero.eyebrow}</span>
            </div>

            <h1 className="text-3xl sm:text-4xl lg:text-[2.65rem] font-extrabold tracking-tight text-slate-100 leading-[1.15]">
              {t.hero.titleStart}{' '}
              <span className="bg-gradient-to-r from-sky-400 via-cyan-300 to-amber-300 bg-clip-text text-transparent">
                {t.hero.titleHighlight}
              </span>{' '}
              {t.hero.titleEnd}
            </h1>

            <p className="text-sm sm:text-base text-slate-300/90 leading-relaxed">
              {t.hero.subtitle}
            </p>

            <div className="flex flex-wrap items-center gap-3 pt-1">
              <button
                type="button"
                onClick={() => onOpenConfigure()}
                className="inline-flex items-center gap-2 px-5 py-3 rounded-xl bg-gradient-to-r from-sky-500 to-cyan-400 hover:from-sky-400 hover:to-cyan-300 text-slate-950 font-bold text-sm shadow-[0_0_26px_rgba(56,189,248,0.35)] transition cursor-pointer"
              >
                <Sliders className="w-4 h-4" />
                <span>{t.hero.configureBtn}</span>
                <ArrowRight className="w-4 h-4" />
              </button>

              <button
                type="button"
                onClick={() =>
                  document
                    .getElementById('hardware-planner')
                    ?.scrollIntoView({ behavior: 'smooth' })
                }
                className="inline-flex items-center gap-2 px-4 py-3 rounded-xl bg-slate-900/90 hover:bg-slate-800 border border-slate-700 text-slate-100 font-semibold text-sm transition cursor-pointer"
              >
                <Boxes className="w-4 h-4 text-amber-400" />
                <span>{t.hero.whatToBuyBtn}</span>
              </button>
            </div>

            <div className="grid grid-cols-1 sm:grid-cols-2 gap-3 pt-2">
              <div className="rounded-xl bg-[#0b1220]/90 border border-slate-800/90 p-3.5">
                <div className="flex items-center gap-2 text-xs font-bold text-sky-300">
                  <Zap className="w-4 h-4 text-sky-400" />
                  <span>{t.hero.metricRateTitle}</span>
                </div>
                <p className="text-xs text-slate-400 mt-1">{t.hero.metricRateSub}</p>
              </div>

              <div className="rounded-xl bg-[#0b1220]/90 border border-slate-800/90 p-3.5">
                <div className="flex items-center gap-2 text-xs font-bold text-emerald-300">
                  <ShieldCheck className="w-4 h-4 text-emerald-400" />
                  <span>{t.hero.metricFailsafeTitle}</span>
                </div>
                <p className="text-xs text-slate-400 mt-1">{t.hero.metricFailsafeSub}</p>
              </div>

              <div className="rounded-xl bg-[#0b1220]/90 border border-slate-800/90 p-3.5">
                <div className="flex items-center gap-2 text-xs font-bold text-amber-300">
                  <Lock className="w-4 h-4 text-amber-400" />
                  <span>{t.hero.metricLockTitle}</span>
                </div>
                <p className="text-xs text-slate-400 mt-1">{t.hero.metricLockSub}</p>
              </div>

              <div className="rounded-xl bg-[#0b1220]/90 border border-slate-800/90 p-3.5">
                <div className="flex items-center gap-2 text-xs font-bold text-purple-300">
                  <Vibrate className="w-4 h-4 text-purple-400" />
                  <span>{t.hero.metricRumbleTitle}</span>
                </div>
                <p className="text-xs text-slate-400 mt-1">{t.hero.metricRumbleSub}</p>
              </div>
            </div>
          </div>

          {/* 3D Hero RF Bridge Canvas */}
          <div className="lg:col-span-6">
            <div className="relative rounded-2xl border border-sky-500/30 bg-gradient-to-b from-[#08101f] via-[#070c17] to-[#0a1324] shadow-[0_0_45px_rgba(14,165,233,0.14)] overflow-hidden">
              <div className="flex items-center justify-between px-4 py-2.5 border-b border-slate-800/80 text-[11px] font-mono text-slate-400">
                <span className="flex items-center gap-2">
                  <span className="w-2 h-2 rounded-full bg-sky-400 animate-ping" />
                  <span className="text-slate-200">2.4 GHz EU_CE_2400</span>
                  <span className="hidden sm:inline text-sky-400">Uplink 333 Hz</span>
                  <span className="hidden sm:inline text-amber-400">· CRSF 0x80 Telem</span>
                </span>
                <span>{t.hero.dragHint}</span>
              </div>

              <Suspense
                fallback={
                  <SceneFallback
                    label="Loading 3D RF Bridge..."
                    heightClass="h-[350px] sm:h-[420px]"
                  />
                }
              >
                <LazyShowcase3DScene
                  mode="hero"
                  planner={planner}
                  locale={locale}
                  className="w-full h-[350px] sm:h-[420px]"
                />
              </Suspense>

              <div className="px-4 py-2.5 border-t border-slate-800/80 bg-slate-950/60 text-[11px] font-mono text-slate-400 flex flex-wrap items-center justify-between gap-2">
                <span>{t.hero.sceneCaption}</span>
                <span className="text-amber-300/90">{t.planner.badgeEarlyDev}</span>
              </div>
            </div>
          </div>
        </div>
      </section>

      {/* ==================== WHY R2MOTE + ACT 2: EXPLODED VIEW ==================== */}
      <section className="space-y-10" ref={explodeSectionRef}>
        <div className="max-w-3xl space-y-2">
          <h2 className="text-2xl sm:text-3xl font-bold text-slate-100">
            {t.story.whyTitle}
          </h2>
          <p className="text-sm sm:text-base text-slate-400 leading-relaxed">
            {t.story.whySubtitle}
          </p>
        </div>

        <div className="grid grid-cols-1 md:grid-cols-3 gap-4">
          <div className="rounded-2xl bg-[#0b1220]/90 border border-slate-800 p-5 space-y-2">
            <div className="w-9 h-9 rounded-lg bg-sky-500/15 border border-sky-400/30 flex items-center justify-center text-sky-400">
              <Gamepad2 className="w-5 h-5" />
            </div>
            <h3 className="text-base font-bold text-slate-100">{t.story.cardProblemTitle}</h3>
            <p className="text-xs sm:text-sm text-slate-400 leading-relaxed">
              {t.story.cardProblemBody}
            </p>
          </div>

          <div className="rounded-2xl bg-[#0b1220]/90 border border-slate-800 p-5 space-y-2">
            <div className="w-9 h-9 rounded-lg bg-amber-500/15 border border-amber-400/30 flex items-center justify-center text-amber-400">
              <Radio className="w-5 h-5" />
            </div>
            <h3 className="text-base font-bold text-slate-100">{t.story.cardBridgeTitle}</h3>
            <p className="text-xs sm:text-sm text-slate-400 leading-relaxed">
              {t.story.cardBridgeBody}
            </p>
          </div>

          <div className="rounded-2xl bg-[#0b1220]/90 border border-slate-800 p-5 space-y-2">
            <div className="w-9 h-9 rounded-lg bg-emerald-500/15 border border-emerald-400/30 flex items-center justify-center text-emerald-400">
              <Cpu className="w-5 h-5" />
            </div>
            <h3 className="text-base font-bold text-slate-100">{t.story.cardSafetyTitle}</h3>
            <p className="text-xs sm:text-sm text-slate-400 leading-relaxed">
              {t.story.cardSafetyBody}
            </p>
          </div>
        </div>

        {/* Scroll-Animated + Interactive 3D Exploded View Card */}
        <div className="rounded-2xl border border-slate-800 bg-[#080e1b]/95 p-5 sm:p-6 space-y-5">
          <div className="flex flex-wrap items-start justify-between gap-4">
            <div className="max-w-2xl space-y-1">
              <div className="inline-flex items-center gap-1.5 text-xs font-mono text-sky-400">
                <Layers className="w-4 h-4" />
                <span>Stage 1 CAD · KiCad 8 / EasyEDA Pro + OpenSCAD PETG</span>
              </div>
              <h3 className="text-xl font-bold text-slate-100">{t.story.explodedTitle}</h3>
              <p className="text-xs sm:text-sm text-slate-400">{t.story.explodedSubtitle}</p>
            </div>

            <div className="flex flex-wrap items-center gap-1.5 bg-slate-900/90 p-1 rounded-xl border border-slate-800 text-xs">
              {(
                [
                  { id: 'lite', label: t.story.boardLiteTab },
                  { id: 'rx', label: t.story.boardRxTab },
                  { id: 'both', label: t.story.boardBothTab },
                ] as const
              ).map((tab) => (
                <button
                  key={tab.id}
                  type="button"
                  onClick={() => setExplodedBoardTab(tab.id)}
                  className={`px-3 py-1.5 rounded-lg font-medium transition cursor-pointer ${
                    explodedBoardTab === tab.id
                      ? 'bg-sky-500/20 text-sky-200 border border-sky-400/40'
                      : 'text-slate-400 hover:text-slate-200'
                  }`}
                >
                  {tab.label}
                </button>
              ))}
            </div>
          </div>

          <div className="grid grid-cols-1 lg:grid-cols-12 gap-6 items-center">
            <div className="lg:col-span-8 rounded-xl border border-slate-800/90 bg-[#050912] overflow-hidden">
              <Suspense
                fallback={
                  <SceneFallback
                    label="Loading Exploded 3D Assembly..."
                    heightClass="h-[360px] sm:h-[430px]"
                  />
                }
              >
                <LazyShowcase3DScene
                  mode="exploded"
                  inspectTarget={explodedBoardTab}
                  explodeAmount={explodeAmount}
                  planner={planner}
                  highlightPart={hoveredPart}
                  locale={locale}
                  className="w-full h-[360px] sm:h-[430px]"
                />
              </Suspense>
            </div>

            {/* Interactive Explode Scrub + Layer Stack Legend */}
            <div className="lg:col-span-4 space-y-4">
              <div className="rounded-xl bg-slate-900/80 border border-slate-800 p-4 space-y-2.5">
                <div className="flex items-center justify-between text-xs">
                  <span className="font-semibold text-slate-200">
                    {t.story.explodeSliderLabel}
                  </span>
                  <span className="font-mono text-sky-300">
                    {Math.round(explodeAmount * 100)}%
                  </span>
                </div>
                <input
                  type="range"
                  min={0}
                  max={100}
                  value={Math.round(explodeAmount * 100)}
                  onChange={(e) => {
                    setManualExplode(true);
                    setExplodeAmount(Number(e.target.value) / 100);
                  }}
                  className="w-full cursor-pointer"
                />
                <div className="flex justify-between text-[11px] font-mono text-slate-400">
                  <span>{t.story.assembledLabel}</span>
                  <span>{t.story.explodedLabel}</span>
                </div>
              </div>

              <div className="space-y-2 text-xs">
                {[
                  { part: 'enclosure', step: 'L+2', label: t.story.layerLid, color: 'text-sky-300' },
                  { part: 'esp32', step: 'L+1', label: t.story.layerModules, color: 'text-cyan-300' },
                  { part: 'pcb', step: 'L0', label: t.story.layerPcb, color: 'text-emerald-300' },
                  { part: 'battery', step: 'L-1', label: t.story.layerBattery, color: 'text-amber-300' },
                  { part: 'enclosure', step: 'L-2', label: t.story.layerEnclosure, color: 'text-slate-300' },
                ].map((layer, idx) => (
                  <div
                    key={idx}
                    onMouseEnter={() => setHoveredPart(layer.part)}
                    onMouseLeave={() => setHoveredPart(null)}
                    className="flex items-center gap-2.5 p-2.5 rounded-lg bg-slate-900/60 hover:bg-slate-800/80 border border-slate-800/90 transition"
                  >
                    <span className={`font-mono font-bold text-[11px] w-8 ${layer.color}`}>
                      {layer.step}
                    </span>
                    <span className="text-slate-200">{layer.label}</span>
                  </div>
                ))}
              </div>
            </div>
          </div>
        </div>
      </section>

      {/* ==================== ACT 3: NON-BLOCKING HARDWARE PLANNER ==================== */}
      <section id="hardware-planner" className="scroll-mt-24 space-y-8">
        <div className="space-y-3">
          <div className="inline-flex items-center gap-2 px-3 py-1 rounded-full bg-amber-500/10 border border-amber-500/30 text-xs font-mono text-amber-300">
            <Sparkles className="w-3.5 h-3.5" />
            <span>{t.planner.eyebrow}</span>
          </div>
          <h2 className="text-2xl sm:text-3xl font-bold text-slate-100">
            {t.planner.title}
          </h2>
          <p className="text-sm sm:text-base text-slate-400 max-w-3xl">
            {t.planner.subtitle}
          </p>

          {/* Explicit Non-Blocking Guarantee Banner */}
          <div className="flex items-start gap-2.5 rounded-xl bg-sky-500/10 border border-sky-500/30 p-3.5 text-xs sm:text-sm text-sky-200">
            <Info className="w-4 h-4 text-sky-400 shrink-0 mt-0.5" />
            <span>{t.planner.nonBlockingNotice}</span>
          </div>
        </div>

        {/* Quick Presets */}
        <div className="space-y-2">
          <div className="flex items-center justify-between">
            <span className="text-xs font-mono uppercase tracking-wider text-slate-400">
              {t.planner.presetsLabel}
            </span>
            <button
              type="button"
              onClick={onResetPlanner}
              className="inline-flex items-center gap-1.5 text-xs text-slate-400 hover:text-slate-200 cursor-pointer"
            >
              <RotateCcw className="w-3.5 h-3.5" />
              <span>{t.planner.presetReset}</span>
            </button>
          </div>
          <div className="grid grid-cols-1 md:grid-cols-3 gap-3">
            <button
              type="button"
              onClick={() => applyPreset('c2b5')}
              className="text-left rounded-xl bg-[#0c1424] hover:bg-slate-900 border border-slate-800 hover:border-sky-500/50 p-3.5 transition cursor-pointer"
            >
              <div className="flex items-center justify-between gap-2">
                <span className="text-sm font-bold text-slate-100">
                  {t.planner.presetC2b5Title}
                </span>
                <span className="px-2 py-0.5 rounded text-[10px] font-mono bg-amber-500/15 text-amber-300 border border-amber-500/30">
                  {t.planner.badgeEarlyDev}
                </span>
              </div>
              <p className="text-xs text-slate-400 mt-1">{t.planner.presetC2b5Desc}</p>
            </button>

            <button
              type="button"
              onClick={() => applyPreset('shadow')}
              className="text-left rounded-xl bg-[#0c1424] hover:bg-slate-900 border border-slate-800 hover:border-purple-500/50 p-3.5 transition cursor-pointer"
            >
              <div className="flex items-center justify-between gap-2">
                <span className="text-sm font-bold text-slate-100">
                  {t.planner.presetShadowTitle}
                </span>
                <span className="px-2 py-0.5 rounded text-[10px] font-mono bg-purple-500/15 text-purple-300 border border-purple-500/30">
                  Tier 2 PCB
                </span>
              </div>
              <p className="text-xs text-slate-400 mt-1">{t.planner.presetShadowDesc}</p>
            </button>

            <button
              type="button"
              onClick={() => applyPreset('oled')}
              className="text-left rounded-xl bg-[#0c1424] hover:bg-slate-900 border border-slate-800 hover:border-emerald-500/50 p-3.5 transition cursor-pointer"
            >
              <div className="flex items-center justify-between gap-2">
                <span className="text-sm font-bold text-slate-100">
                  {t.planner.presetOledTitle}
                </span>
                <span className="px-2 py-0.5 rounded text-[10px] font-mono bg-amber-500/15 text-amber-300 border border-amber-500/30">
                  {t.planner.badgeEarlyDev}
                </span>
              </div>
              <p className="text-xs text-slate-400 mt-1">{t.planner.presetOledDesc}</p>
            </button>
          </div>
        </div>

        {/* Interactive Selectors (Left) + Live 3D Board Preview (Right) */}
        <div className="grid grid-cols-1 lg:grid-cols-12 gap-6 items-start">
          <div className="lg:col-span-7 space-y-5 rounded-2xl bg-[#0b1220]/95 border border-slate-800 p-5">
            {/* 1. Operator Controller */}
            <div className="space-y-2">
              <label className="block text-xs font-bold uppercase tracking-wider text-slate-300">
                {t.planner.gamepadLabel}
              </label>
              <div className="grid grid-cols-1 sm:grid-cols-2 gap-2.5">
                {(
                  [
                    {
                      id: 'ble_wireless' as GamepadChoice,
                      title: t.planner.gamepadBle,
                      sub: t.planner.gamepadBleSub,
                      tier: 'early_dev',
                    },
                    {
                      id: 'usb_xbox360' as GamepadChoice,
                      title: t.planner.gamepadUsb360,
                      sub: t.planner.gamepadUsb360Sub,
                      tier: 'tier2',
                    },
                  ] as const
                ).map((opt) => {
                  const active = planner.gamepad === opt.id;
                  return (
                    <button
                      key={opt.id}
                      type="button"
                      onClick={() => {
                        setPlannerBoardPreview('lite');
                        onUpdatePlanner({ gamepad: opt.id });
                      }}
                      className={`text-left rounded-xl p-3 border transition cursor-pointer ${
                        active
                          ? 'bg-sky-500/15 border-sky-400/60 text-slate-100'
                          : 'bg-slate-950/60 border-slate-800 text-slate-300 hover:border-slate-700'
                      }`}
                    >
                      <div className="flex flex-wrap items-center justify-between gap-1 mb-1">
                        <span className="text-xs font-bold">{opt.title}</span>
                        <span
                          className={`px-1.5 py-0.5 rounded text-[10px] font-mono ${
                            opt.tier === 'early_dev'
                              ? 'bg-amber-500/15 text-amber-300 border border-amber-500/30'
                              : 'bg-purple-500/15 text-purple-300 border border-purple-500/30'
                          }`}
                        >
                          {opt.tier === 'early_dev'
                            ? t.planner.badgeEarlyDev
                            : t.planner.badgeTier2Planned}
                        </span>
                      </div>
                      <p className="text-[11px] text-slate-400">{opt.sub}</p>
                    </button>
                  );
                })}
              </div>
            </div>

            {/* 2. R2Mote Lite Battery */}
            <div className="space-y-2">
              <label className="block text-xs font-bold uppercase tracking-wider text-slate-300">
                {t.planner.liteBatLabel}
              </label>
              <div className="grid grid-cols-1 sm:grid-cols-2 gap-2.5">
                {(
                  [
                    {
                      id: '18650' as LiteBatteryChoice,
                      title: t.planner.liteBat18650,
                      sub: t.planner.liteBat18650Sub,
                    },
                    {
                      id: 'lipo_jst' as LiteBatteryChoice,
                      title: t.planner.liteBatLipo,
                      sub: t.planner.liteBatLipoSub,
                    },
                  ] as const
                ).map((opt) => {
                  const active = planner.liteBattery === opt.id;
                  return (
                    <button
                      key={opt.id}
                      type="button"
                      onClick={() => {
                        setPlannerBoardPreview('lite');
                        onUpdatePlanner({ liteBattery: opt.id });
                      }}
                      className={`text-left rounded-xl p-3 border transition cursor-pointer ${
                        active
                          ? 'bg-sky-500/15 border-sky-400/60 text-slate-100'
                          : 'bg-slate-950/60 border-slate-800 text-slate-300 hover:border-slate-700'
                      }`}
                    >
                      <div className="flex items-center justify-between gap-1 mb-1">
                        <span className="text-xs font-bold">{opt.title}</span>
                        <span className="px-1.5 py-0.5 rounded text-[10px] font-mono bg-amber-500/15 text-amber-300 border border-amber-500/30">
                          {t.planner.badgeEarlyDev}
                        </span>
                      </div>
                      <p className="text-[11px] text-slate-400">{opt.sub}</p>
                    </button>
                  );
                })}
              </div>
            </div>

            {/* 3 & 4. Lite & RX Radio Modules */}
            <div className="grid grid-cols-1 sm:grid-cols-2 gap-4">
              <div className="space-y-1.5">
                <label className="block text-xs font-bold uppercase tracking-wider text-slate-300">
                  {t.planner.liteRadioLabel}
                </label>
                <select
                  value={planner.liteElrs}
                  onChange={(e) => {
                    setPlannerBoardPreview('lite');
                    onUpdatePlanner({ liteElrs: e.target.value as LiteElrsChoice });
                  }}
                  className="w-full rounded-lg bg-slate-950 border border-slate-700 px-3 py-2 text-xs text-slate-100"
                >
                  {liteRadioModules.map((m) => (
                    <option key={m.id} value={m.id}>
                      {m.name} ({m.maxPowerMw} mW PA)
                    </option>
                  ))}
                </select>
              </div>

              <div className="space-y-1.5">
                <label className="block text-xs font-bold uppercase tracking-wider text-slate-300">
                  {t.planner.rxRadioLabel}
                </label>
                <select
                  value={planner.rxElrs}
                  onChange={(e) => {
                    setPlannerBoardPreview('rx');
                    onUpdatePlanner({ rxElrs: e.target.value as ElrsModuleId });
                  }}
                  className="w-full rounded-lg bg-slate-950 border border-slate-700 px-3 py-2 text-xs text-slate-100"
                >
                  {rxRadioModules.map((m) => (
                    <option key={m.id} value={m.id}>
                      {m.name} ({m.maxPowerMw} mW)
                    </option>
                  ))}
                </select>
              </div>
            </div>

            {/* 5. Droid Brain Interface */}
            <div className="space-y-2">
              <label className="block text-xs font-bold uppercase tracking-wider text-slate-300">
                {t.planner.droidBusLabel}
              </label>
              <div className="grid grid-cols-1 sm:grid-cols-2 gap-2.5">
                {(
                  [
                    {
                      id: 'c2b5_can' as DroidBusChoice,
                      title: t.planner.busCan,
                      sub: t.planner.busCanSub,
                      tier: 'early_dev',
                    },
                    {
                      id: 'framed_uart' as DroidBusChoice,
                      title: t.planner.busUart,
                      sub: t.planner.busUartSub,
                      tier: 'tier2',
                    },
                    {
                      id: 'sbus_ibus' as DroidBusChoice,
                      title: t.planner.busSbus,
                      sub: t.planner.busSbusSub,
                      tier: 'tier2',
                    },
                    {
                      id: 'pwm_servo' as DroidBusChoice,
                      title: t.planner.busPwm,
                      sub: t.planner.busPwmSub,
                      tier: 'tier2',
                    },
                  ] as const
                ).map((opt) => {
                  const active = planner.droidBus === opt.id;
                  return (
                    <button
                      key={opt.id}
                      type="button"
                      onClick={() => {
                        setPlannerBoardPreview('rx');
                        onUpdatePlanner({ droidBus: opt.id });
                      }}
                      className={`text-left rounded-xl p-3 border transition cursor-pointer ${
                        active
                          ? 'bg-emerald-500/15 border-emerald-400/60 text-slate-100'
                          : 'bg-slate-950/60 border-slate-800 text-slate-300 hover:border-slate-700'
                      }`}
                    >
                      <div className="flex flex-wrap items-center justify-between gap-1 mb-1">
                        <span className="text-xs font-bold">{opt.title}</span>
                        <span
                          className={`px-1.5 py-0.5 rounded text-[10px] font-mono ${
                            opt.tier === 'early_dev'
                              ? 'bg-amber-500/15 text-amber-300 border border-amber-500/30'
                              : 'bg-purple-500/15 text-purple-300 border border-purple-500/30'
                          }`}
                        >
                          {opt.tier === 'early_dev'
                            ? t.planner.badgeEarlyDev
                            : t.planner.badgeTier2Planned}
                        </span>
                      </div>
                      <p className="text-[11px] text-slate-400">{opt.sub}</p>
                    </button>
                  );
                })}
              </div>
            </div>

            {/* 6 & 7. Optional Displays */}
            <div className="grid grid-cols-1 sm:grid-cols-2 gap-4">
              <div className="space-y-1.5">
                <label className="block text-xs font-bold uppercase tracking-wider text-slate-300">
                  {t.planner.liteDispLabel}
                </label>
                <select
                  value={planner.liteDisplay}
                  onChange={(e) => {
                    setPlannerBoardPreview('lite');
                    onUpdatePlanner({ liteDisplay: Number(e.target.value) as DisplayChoice });
                  }}
                  className="w-full rounded-lg bg-slate-950 border border-slate-700 px-3 py-2 text-xs text-slate-100"
                >
                  {DISPLAY_TYPES.map((d) => (
                    <option key={d.value} value={d.value}>
                      {d.label}
                    </option>
                  ))}
                </select>
              </div>

              <div className="space-y-1.5">
                <label className="block text-xs font-bold uppercase tracking-wider text-slate-300">
                  {t.planner.rxDispLabel}
                </label>
                <select
                  value={planner.rxDisplay}
                  onChange={(e) => {
                    setPlannerBoardPreview('rx');
                    onUpdatePlanner({ rxDisplay: Number(e.target.value) as DisplayChoice });
                  }}
                  className="w-full rounded-lg bg-slate-950 border border-slate-700 px-3 py-2 text-xs text-slate-100"
                >
                  {DISPLAY_TYPES.map((d) => (
                    <option key={d.value} value={d.value}>
                      {d.label}
                    </option>
                  ))}
                </select>
              </div>
            </div>
          </div>

          {/* Live Synced 3D Configurator Preview */}
          <div className="lg:col-span-5 lg:sticky lg:top-24 rounded-2xl border border-slate-800 bg-[#070d19] overflow-hidden">
            <div className="flex flex-wrap items-center justify-between gap-2 px-4 py-3 border-b border-slate-800 bg-slate-950/70">
              <div className="flex items-center gap-1.5 text-xs">
                <span className="text-slate-400">{t.planner.previewBoardLabel}</span>
                <button
                  type="button"
                  onClick={() => setPlannerBoardPreview('lite')}
                  className={`px-2.5 py-1 rounded-md font-mono font-semibold cursor-pointer ${
                    plannerBoardPreview === 'lite'
                      ? 'bg-sky-500/25 text-sky-200 border border-sky-400/40'
                      : 'text-slate-400 hover:text-slate-200'
                  }`}
                >
                  Lite
                </button>
                <button
                  type="button"
                  onClick={() => setPlannerBoardPreview('rx')}
                  className={`px-2.5 py-1 rounded-md font-mono font-semibold cursor-pointer ${
                    plannerBoardPreview === 'rx'
                      ? 'bg-emerald-500/25 text-emerald-200 border border-emerald-400/40'
                      : 'text-slate-400 hover:text-slate-200'
                  }`}
                >
                  RX
                </button>
              </div>

              <button
                type="button"
                onClick={() => setPlannerExploded((v) => !v)}
                className={`px-2.5 py-1 rounded-md text-xs font-mono border transition cursor-pointer ${
                  plannerExploded
                    ? 'bg-amber-500/20 border-amber-400/50 text-amber-200'
                    : 'bg-slate-900 border-slate-700 text-slate-300'
                }`}
              >
                {plannerExploded ? t.story.assembledLabel : t.story.explodedLabel}
              </button>
            </div>

            <Suspense
              fallback={
                <SceneFallback
                  label="Loading Live 3D Board Preview..."
                  heightClass="h-[340px]"
                />
              }
            >
              <LazyShowcase3DScene
                mode="planner"
                inspectTarget={plannerBoardPreview}
                explodeAmount={plannerExploded ? 0.82 : 0.08}
                planner={planner}
                highlightPart={hoveredPart}
                locale={locale}
                className="w-full h-[340px]"
              />
            </Suspense>

            <div className="p-4 border-t border-slate-800 space-y-2.5 bg-slate-950/70">
              <button
                type="button"
                onClick={() =>
                  onOpenConfigure(
                    plannerBoardPreview === 'rx' ? 'R2MOTE_RX' : 'R2MOTE_LITE'
                  )
                }
                className="w-full inline-flex items-center justify-center gap-2 px-4 py-2.5 rounded-xl bg-gradient-to-r from-sky-500 to-cyan-400 hover:from-sky-400 hover:to-cyan-300 text-slate-950 font-bold text-xs sm:text-sm transition cursor-pointer"
              >
                <Sliders className="w-4 h-4" />
                <span>{t.planner.openConfigureWithChoicesBtn}</span>
                <ArrowRight className="w-4 h-4" />
              </button>
              <p className="text-[11px] text-slate-400 text-center">
                {t.planner.openConfigureBlankNote}
              </p>
            </div>
          </div>
        </div>

        {/* 5 Critical Hardware Trap Warnings */}
        <div className="rounded-2xl border border-rose-500/35 bg-rose-950/15 p-5 space-y-4">
          <div className="flex items-start gap-3">
            <AlertOctagon className="w-5 h-5 text-rose-400 shrink-0 mt-0.5" />
            <div>
              <h3 className="text-base sm:text-lg font-bold text-rose-200">
                {t.planner.trapsTitle}
              </h3>
              <p className="text-xs text-rose-200/80">{t.planner.trapsSubtitle}</p>
            </div>
          </div>

          <div className="grid grid-cols-1 md:grid-cols-2 lg:grid-cols-3 gap-3">
            {HARDWARE_TRAP_WARNINGS.map((trap) => (
              <div
                key={trap.id}
                className="rounded-xl bg-slate-950/85 border border-rose-500/25 p-3.5 space-y-1.5"
              >
                <div className="text-xs font-bold text-rose-300">{trap.title[locale]}</div>
                <div className="text-[11px] font-mono text-rose-400 line-through">
                  {trap.bannedPart}
                </div>
                <div className="text-[11px] font-mono text-emerald-300 font-semibold">
                  ✓ {trap.useInstead}
                </div>
                <p className="text-[11px] text-slate-400 leading-relaxed">
                  {trap.reason[locale]}
                </p>
              </div>
            ))}
          </div>
        </div>

        {/* Generated Tailored Shopping List + CAD / CSV Downloads */}
        <div className="rounded-2xl border border-slate-800 bg-[#0b1220]/95 p-5 sm:p-6 space-y-6">
          <div className="flex flex-wrap items-center justify-between gap-4">
            <div>
              <h3 className="text-lg sm:text-xl font-bold text-slate-100">
                {t.planner.shoppingListTitle}
              </h3>
              <p className="text-xs text-slate-400 mt-0.5">{t.planner.shoppingListSubtitle}</p>
            </div>

            <button
              type="button"
              onClick={handleDownloadCsv}
              className="inline-flex items-center gap-2 px-4 py-2 rounded-xl bg-slate-800 hover:bg-slate-700 border border-slate-700 text-xs font-semibold text-slate-100 transition cursor-pointer"
            >
              <Download className="w-4 h-4 text-sky-400" />
              <span>{t.planner.downloadCsvBtn}</span>
            </button>
          </div>

          <div className="grid grid-cols-1 lg:grid-cols-2 gap-5">
            {/* Lite Column */}
            <div className="space-y-3">
              <div className="flex items-center justify-between border-b border-slate-800 pb-2">
                <span className="text-sm font-bold text-sky-300">
                  {t.planner.liteListHeader}
                </span>
                <span className="text-xs font-mono text-slate-400">
                  {liteItems.length} items
                </span>
              </div>
              {liteItems.map((item) => (
                <div
                  key={item.id}
                  onMouseEnter={() => {
                    setPlannerBoardPreview('lite');
                    setHoveredPart(item.highlight3dPart ?? null);
                  }}
                  onMouseLeave={() => setHoveredPart(null)}
                  className="rounded-xl bg-slate-950/75 border border-slate-800/90 hover:border-sky-500/40 p-3.5 space-y-1.5 transition"
                >
                  <div className="flex flex-wrap items-center justify-between gap-1.5">
                    <span className="text-xs font-bold text-slate-100">
                      <span className="font-mono text-sky-400 mr-1.5">
                        [{item.designator}]
                      </span>
                      {item.name[locale]}
                    </span>
                    <div className="flex items-center gap-1.5">
                      <span className="px-1.5 py-0.5 rounded text-[10px] font-mono bg-slate-800 text-slate-300">
                        ×{item.qty} ·{' '}
                        {item.required ? t.planner.badgeRequired : t.planner.badgeOptional}
                      </span>
                      <span
                        className={`px-1.5 py-0.5 rounded text-[10px] font-mono ${
                          item.tier === 'early_dev'
                            ? 'bg-amber-500/15 text-amber-300 border border-amber-500/30'
                            : 'bg-purple-500/15 text-purple-300 border border-purple-500/30'
                        }`}
                      >
                        {item.tier === 'early_dev'
                          ? t.planner.badgeEarlyDev
                          : t.planner.badgeTier2Planned}
                      </span>
                    </div>
                  </div>
                  <div className="text-[11px] font-mono text-slate-300">{item.partSpec}</div>
                  <p className="text-[11px] text-slate-400">{item.note[locale]}</p>
                </div>
              ))}
            </div>

            {/* RX Column */}
            <div className="space-y-3">
              <div className="flex items-center justify-between border-b border-slate-800 pb-2">
                <span className="text-sm font-bold text-emerald-300">
                  {t.planner.rxListHeader}
                </span>
                <span className="text-xs font-mono text-slate-400">
                  {rxItems.length} items
                </span>
              </div>
              {rxItems.map((item) => (
                <div
                  key={item.id}
                  onMouseEnter={() => {
                    setPlannerBoardPreview('rx');
                    setHoveredPart(item.highlight3dPart ?? null);
                  }}
                  onMouseLeave={() => setHoveredPart(null)}
                  className="rounded-xl bg-slate-950/75 border border-slate-800/90 hover:border-emerald-500/40 p-3.5 space-y-1.5 transition"
                >
                  <div className="flex flex-wrap items-center justify-between gap-1.5">
                    <span className="text-xs font-bold text-slate-100">
                      <span className="font-mono text-emerald-400 mr-1.5">
                        [{item.designator}]
                      </span>
                      {item.name[locale]}
                    </span>
                    <div className="flex items-center gap-1.5">
                      <span className="px-1.5 py-0.5 rounded text-[10px] font-mono bg-slate-800 text-slate-300">
                        ×{item.qty} ·{' '}
                        {item.required ? t.planner.badgeRequired : t.planner.badgeOptional}
                      </span>
                      <span
                        className={`px-1.5 py-0.5 rounded text-[10px] font-mono ${
                          item.tier === 'early_dev'
                            ? 'bg-amber-500/15 text-amber-300 border border-amber-500/30'
                            : 'bg-purple-500/15 text-purple-300 border border-purple-500/30'
                        }`}
                      >
                        {item.tier === 'early_dev'
                          ? t.planner.badgeEarlyDev
                          : t.planner.badgeTier2Planned}
                      </span>
                    </div>
                  </div>
                  <div className="text-[11px] font-mono text-slate-300">{item.partSpec}</div>
                  <p className="text-[11px] text-slate-400">{item.note[locale]}</p>
                </div>
              ))}
            </div>
          </div>

          {/* Direct CAD / BOM Repository Links */}
          <div className="pt-3 border-t border-slate-800 space-y-3">
            <div className="text-xs font-bold uppercase tracking-wider text-slate-400">
              {t.planner.cadLinksTitle}
            </div>
            <div className="grid grid-cols-1 sm:grid-cols-2 lg:grid-cols-3 gap-2.5 text-xs">
              {[
                {
                  href: REPO_RESOURCE_LINKS.liteBomCsv,
                  label: t.planner.linkLiteBom,
                  icon: <FileSpreadsheet className="w-4 h-4 text-sky-400" />,
                },
                {
                  href: REPO_RESOURCE_LINKS.rxBomCsv,
                  label: t.planner.linkRxBom,
                  icon: <FileSpreadsheet className="w-4 h-4 text-emerald-400" />,
                },
                {
                  href: REPO_RESOURCE_LINKS.liteKicadDir,
                  label: t.planner.linkLiteKicad,
                  icon: <FolderGit2 className="w-4 h-4 text-sky-400" />,
                },
                {
                  href: REPO_RESOURCE_LINKS.rxKicadDir,
                  label: t.planner.linkRxKicad,
                  icon: <FolderGit2 className="w-4 h-4 text-emerald-400" />,
                },
                {
                  href: REPO_RESOURCE_LINKS.stlDir,
                  label: t.planner.linkStlFolder,
                  icon: <Boxes className="w-4 h-4 text-amber-400" />,
                },
                {
                  href: REPO_RESOURCE_LINKS.adrDir,
                  label: t.planner.linkAdrDocs,
                  icon: <CheckCircle2 className="w-4 h-4 text-purple-400" />,
                },
              ].map((lnk) => (
                <a
                  key={lnk.href}
                  href={lnk.href}
                  target="_blank"
                  rel="noreferrer"
                  className="flex items-center justify-between gap-2 rounded-xl bg-slate-950/80 hover:bg-slate-900 border border-slate-800 px-3.5 py-2.5 text-slate-200 transition"
                >
                  <span className="flex items-center gap-2 truncate">
                    {lnk.icon}
                    <span className="truncate">{lnk.label}</span>
                  </span>
                  <ExternalLink className="w-3.5 h-3.5 text-slate-500 shrink-0" />
                </a>
              ))}
            </div>
          </div>
        </div>
      </section>
    </div>
  );
};
