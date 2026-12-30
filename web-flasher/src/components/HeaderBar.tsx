import React, { useEffect, useState } from 'react';
import {
  ArrowLeft,
  Cpu,
  DownloadCloud,
  Globe,
  HardDrive,
  Radio,
  ShieldCheck,
  ShoppingBag,
  Sliders,
  Sparkles,
  Trash2,
  WifiOff,
  Wrench,
} from 'lucide-react';
import { TRANSLATIONS, type Locale } from '../lib/i18n';
import type { ConfigureMode, PortalView } from '../lib/portalState';
import {
  clearOfflineFirmwareCache,
  getOfflineFirmwareCacheStatus,
  type FirmwareCacheStatus,
} from '../lib/pwaCache';
import type { BoardRole, FirmwareInfoSnapshot } from '../types/r2mote';

export type ActiveTabId = 'install' | 'radio' | 'configure';

interface HeaderBarProps {
  view: PortalView;
  onChangeView: (view: PortalView) => void;
  configureMode: ConfigureMode;
  onChangeConfigureMode: (mode: ConfigureMode) => void;
  activeTab: ActiveTabId;
  onSelectTab: (tab: ActiveTabId) => void;
  locale: Locale;
  onChangeLocale: (locale: Locale) => void;
  selectedRole: BoardRole;
  connectedInfo: FirmwareInfoSnapshot | null;
  transportLabel: string | null;
  onCacheCurrentRelease?: () => Promise<string>;
}

export const HeaderBar: React.FC<HeaderBarProps> = ({
  view,
  onChangeView,
  configureMode,
  onChangeConfigureMode,
  activeTab,
  onSelectTab,
  locale,
  onChangeLocale,
  selectedRole,
  connectedInfo,
  transportLabel,
  onCacheCurrentRelease,
}) => {
  const t = TRANSLATIONS[locale].nav;

  const [isOnline, setIsOnline] = useState<boolean>(
    typeof navigator !== 'undefined' ? navigator.onLine : true
  );
  const [showCachePopover, setShowCachePopover] = useState(false);
  const [cacheStatus, setCacheStatus] = useState<FirmwareCacheStatus>({
    supported: false,
    swActive: false,
    cachedUrls: [],
  });
  const [cacheNotice, setCacheNotice] = useState<string | null>(null);
  const [cachingBusy, setCachingBusy] = useState(false);

  const refreshCache = async () => {
    const st = await getOfflineFirmwareCacheStatus();
    setCacheStatus(st);
  };

  useEffect(() => {
    refreshCache();
    const handleOnline = () => setIsOnline(true);
    const handleOffline = () => setIsOnline(false);
    window.addEventListener('online', handleOnline);
    window.addEventListener('offline', handleOffline);
    return () => {
      window.removeEventListener('online', handleOnline);
      window.removeEventListener('offline', handleOffline);
    };
  }, []);

  const tabs: {
    id: ActiveTabId;
    step: string;
    label: string;
    sublabel: string;
    icon: React.ReactNode;
  }[] = [
    {
      id: 'install',
      step: '01',
      label: t.tabInstallLabel,
      sublabel: t.tabInstallSub,
      icon: <HardDrive className="w-4 h-4" />,
    },
    {
      id: 'radio',
      step: '02',
      label: t.tabRadioLabel,
      sublabel: t.tabRadioSub,
      icon: <Radio className="w-4 h-4" />,
    },
    {
      id: 'configure',
      step: '03',
      label: t.tabConfigureLabel,
      sublabel: t.tabConfigureSub,
      icon: <Sliders className="w-4 h-4" />,
    },
  ];

  const scrollToPlanner = () => {
    if (view !== 'showcase') {
      onChangeView('showcase');
      setTimeout(() => {
        document.getElementById('hardware-planner')?.scrollIntoView({ behavior: 'smooth' });
      }, 80);
      return;
    }
    document.getElementById('hardware-planner')?.scrollIntoView({ behavior: 'smooth' });
  };

  return (
    <header className="sticky top-0 z-30 border-b border-slate-800/90 bg-[#070c17]/95 backdrop-blur-md">
      <div className="max-w-7xl mx-auto px-4 sm:px-6 pt-3 pb-0">
        <div className="flex flex-wrap items-center justify-between gap-3 pb-3">
          {/* Astromech Brand Emblem (returns to Showcase) */}
          <button
            type="button"
            onClick={() => onChangeView('showcase')}
            className="flex items-center gap-3 text-left group cursor-pointer"
          >
            <div className="relative flex items-center justify-center w-10 h-10 rounded-lg bg-gradient-to-br from-sky-500/25 via-slate-900 to-amber-500/20 border border-sky-400/40 shadow-[0_0_18px_rgba(56,189,248,0.18)] group-hover:border-sky-300/70 transition">
              <Cpu className="w-5 h-5 text-sky-400" />
              <span className="absolute -bottom-1 -right-1 w-2.5 h-2.5 rounded-full bg-amber-400 ring-2 ring-[#070c17]" />
            </div>
            <div>
              <div className="flex flex-wrap items-center gap-2">
                <span className="text-base sm:text-lg font-bold tracking-tight text-slate-100">
                  R2MOTE <span className="text-sky-400">PORTAL</span>
                </span>
                <span className="px-2 py-0.5 text-[10px] font-mono font-semibold uppercase tracking-wider rounded bg-amber-500/15 text-amber-300 border border-amber-500/35">
                  {t.earlyDevBadge}
                </span>
              </div>
              <p className="text-xs text-slate-400 hidden sm:block">{t.brandSubtitle}</p>
            </div>
          </button>

          {/* Right Navigation, Language Switcher & Top "Configure" CTA */}
          <div className="flex flex-wrap items-center gap-2 relative">
            {view === 'showcase' ? (
              <>
                <button
                  type="button"
                  onClick={scrollToPlanner}
                  className="inline-flex items-center gap-1.5 px-3 py-1.5 rounded-lg bg-slate-900/90 hover:bg-slate-800 border border-slate-700/80 text-xs font-medium text-slate-200 transition cursor-pointer"
                >
                  <ShoppingBag className="w-3.5 h-3.5 text-amber-400" />
                  <span>{t.hardwareNavBtn}</span>
                </button>

                <button
                  type="button"
                  onClick={() => onChangeView('configure')}
                  className="inline-flex items-center gap-2 px-4 py-1.5 rounded-lg bg-gradient-to-r from-sky-500 to-cyan-400 hover:from-sky-400 hover:to-cyan-300 text-slate-950 text-xs sm:text-sm font-bold shadow-[0_0_20px_rgba(56,189,248,0.35)] transition cursor-pointer"
                >
                  <Sliders className="w-4 h-4" />
                  <span>{t.configureCta}</span>
                </button>
              </>
            ) : (
              <>
                <button
                  type="button"
                  onClick={() => onChangeView('showcase')}
                  className="inline-flex items-center gap-1.5 px-3 py-1.5 rounded-lg bg-slate-900/90 hover:bg-slate-800 border border-slate-700/80 text-xs font-medium text-slate-200 transition cursor-pointer"
                >
                  <ArrowLeft className="w-3.5 h-3.5 text-sky-400" />
                  <span>{t.showcaseBtn}</span>
                </button>

                <div className="hidden lg:flex items-center gap-1.5 px-2.5 py-1 rounded-md bg-slate-900/90 border border-slate-800 text-xs font-mono text-slate-300">
                  <ShieldCheck className="w-3.5 h-3.5 text-emerald-400" />
                  <span>{t.activeRole}</span>
                  <span
                    className={
                      selectedRole === 'R2MOTE_LITE'
                        ? 'text-sky-300 font-semibold'
                        : 'text-amber-300 font-semibold'
                    }
                  >
                    {selectedRole}
                  </span>
                </div>

                {connectedInfo ? (
                  <div className="flex items-center gap-2 px-2.5 py-1 rounded-md bg-emerald-500/10 border border-emerald-500/30 text-xs text-emerald-200">
                    <span className="w-2 h-2 rounded-full bg-emerald-400 animate-pulse" />
                    <span className="font-mono font-semibold">
                      {connectedInfo.role} v{connectedInfo.fw_version}
                    </span>
                    {transportLabel && (
                      <span className="hidden sm:inline text-emerald-300/80">
                        · {transportLabel}
                      </span>
                    )}
                  </div>
                ) : (
                  <div className="hidden md:flex items-center gap-1.5 px-2.5 py-1 rounded-md bg-slate-900/90 border border-slate-800 text-xs text-slate-400">
                    <span className="w-2 h-2 rounded-full bg-slate-600" />
                    <span>{t.noBoardAttached}</span>
                  </div>
                )}

                <button
                  type="button"
                  onClick={() => {
                    refreshCache();
                    setShowCachePopover((v) => !v);
                  }}
                  className={`flex items-center gap-1.5 px-2.5 py-1.5 rounded-lg border text-xs font-medium transition cursor-pointer ${
                    !isOnline
                      ? 'bg-amber-500/15 border-amber-500/40 text-amber-200'
                      : 'bg-slate-900/90 border-slate-700/80 text-slate-200 hover:border-sky-500/50'
                  }`}
                  title="Offline Convention Hall PWA Cache"
                >
                  {!isOnline ? (
                    <WifiOff className="w-3.5 h-3.5 text-amber-400" />
                  ) : (
                    <DownloadCloud className="w-3.5 h-3.5 text-sky-400" />
                  )}
                  <span className="hidden sm:inline">
                    {!isOnline ? t.offlinePitMode : t.pwaCache}
                  </span>
                  {cacheStatus.cachedUrls.length > 0 && (
                    <span className="px-1.5 py-0.2 rounded bg-sky-500/20 text-sky-300 font-mono text-[10px]">
                      {cacheStatus.cachedUrls.length}
                    </span>
                  )}
                </button>
              </>
            )}

            {/* Bilingual FR / EN Toggle */}
            <div
              className="inline-flex items-center rounded-lg bg-slate-900/95 border border-slate-700/80 p-0.5 text-[11px] font-mono"
              role="group"
              aria-label="Language Switcher"
            >
              <Globe className="w-3.5 h-3.5 text-slate-400 ml-1.5 mr-1" />
              {(['fr', 'en'] as const).map((lang) => {
                const active = locale === lang;
                return (
                  <button
                    key={lang}
                    type="button"
                    onClick={() => onChangeLocale(lang)}
                    className={`px-2 py-0.5 rounded-md font-semibold uppercase transition cursor-pointer ${
                      active
                        ? 'bg-sky-500/25 text-sky-200 border border-sky-400/40'
                        : 'text-slate-400 hover:text-slate-200'
                    }`}
                  >
                    {lang}
                  </button>
                );
              })}
            </div>

            {/* Offline Convention PWA Cache Popover */}
            {showCachePopover && (
              <div className="absolute right-0 top-11 w-80 rounded-xl bg-slate-900 border border-slate-700 shadow-2xl p-4 z-50 text-xs space-y-3">
                <div className="flex items-center justify-between">
                  <span className="font-semibold text-slate-100">
                    Convention Hall Offline PWA
                  </span>
                  <span
                    className={`px-1.5 py-0.5 rounded font-mono text-[10px] ${
                      cacheStatus.swActive
                        ? 'bg-emerald-500/15 text-emerald-300'
                        : 'bg-slate-800 text-slate-400'
                    }`}
                  >
                    {cacheStatus.swActive ? 'SW Active' : 'SW Ready on Reload'}
                  </span>
                </div>
                <p className="text-slate-400 leading-relaxed">
                  App shell assets and local <code className="text-sky-300">.bin</code> overrides
                  work 100% offline. You can also pre-cache release binaries before entering a
                  venue without Wi-Fi.
                </p>
                <div className="rounded-lg bg-slate-950/80 border border-slate-800 p-2.5 font-mono text-[11px] text-slate-300">
                  Cached binaries: {cacheStatus.cachedUrls.length}
                </div>
                {cacheNotice && (
                  <p className="text-sky-300 bg-sky-500/10 border border-sky-500/25 rounded p-2">
                    {cacheNotice}
                  </p>
                )}
                <div className="flex items-center gap-2">
                  {onCacheCurrentRelease && (
                    <button
                      type="button"
                      disabled={cachingBusy}
                      onClick={async () => {
                        setCachingBusy(true);
                        setCacheNotice(null);
                        try {
                          const msg = await onCacheCurrentRelease();
                          setCacheNotice(msg);
                          await refreshCache();
                        } finally {
                          setCachingBusy(false);
                        }
                      }}
                      className="flex-1 inline-flex items-center justify-center gap-1.5 px-3 py-1.5 rounded-lg bg-sky-500 hover:bg-sky-400 text-slate-950 font-semibold disabled:opacity-50"
                    >
                      <DownloadCloud className="w-3.5 h-3.5" />
                      {cachingBusy ? 'Caching...' : 'Pre-Cache Release'}
                    </button>
                  )}
                  <button
                    type="button"
                    onClick={async () => {
                      await clearOfflineFirmwareCache();
                      setCacheNotice('Cleared cached firmware binaries.');
                      await refreshCache();
                    }}
                    className="inline-flex items-center gap-1 px-2.5 py-1.5 rounded-lg bg-slate-800 hover:bg-slate-700 text-slate-300"
                  >
                    <Trash2 className="w-3.5 h-3.5" />
                    Clear
                  </button>
                </div>
              </div>
            )}
          </div>
        </div>

        {/* Configure Workspace Dual-Mode Selector (`Wizard` default | `Advanced` 3-Tab) */}
        {view === 'configure' && (
          <div className="space-y-2.5 pb-2.5">
            <div className="grid grid-cols-1 sm:grid-cols-2 gap-2">
              <button
                type="button"
                onClick={() => onChangeConfigureMode('wizard')}
                className={`flex items-center gap-3 px-4 py-2.5 rounded-xl border text-left transition cursor-pointer ${
                  configureMode === 'wizard'
                    ? 'bg-sky-500/15 border-sky-400/60 text-slate-100 shadow-[0_0_18px_rgba(56,189,248,0.14)]'
                    : 'bg-slate-900/50 border-slate-800 text-slate-400 hover:text-slate-200 hover:border-slate-700'
                }`}
              >
                <span
                  className={`flex items-center justify-center w-8 h-8 rounded-lg ${
                    configureMode === 'wizard'
                      ? 'bg-sky-500 text-slate-950'
                      : 'bg-slate-800 text-slate-400'
                  }`}
                >
                  <Sparkles className="w-4 h-4" />
                </span>
                <div className="min-w-0">
                  <div className="text-sm font-bold">{t.wizardModeLabel}</div>
                  <div className="text-[11px] text-slate-400 truncate">{t.wizardModeSub}</div>
                </div>
              </button>

              <button
                type="button"
                onClick={() => onChangeConfigureMode('advanced')}
                className={`flex items-center gap-3 px-4 py-2.5 rounded-xl border text-left transition cursor-pointer ${
                  configureMode === 'advanced'
                    ? 'bg-amber-500/15 border-amber-400/60 text-slate-100 shadow-[0_0_18px_rgba(245,158,11,0.14)]'
                    : 'bg-slate-900/50 border-slate-800 text-slate-400 hover:text-slate-200 hover:border-slate-700'
                }`}
              >
                <span
                  className={`flex items-center justify-center w-8 h-8 rounded-lg ${
                    configureMode === 'advanced'
                      ? 'bg-amber-400 text-slate-950'
                      : 'bg-slate-800 text-slate-400'
                  }`}
                >
                  <Wrench className="w-4 h-4" />
                </span>
                <div className="min-w-0">
                  <div className="text-sm font-bold">{t.advancedModeLabel}</div>
                  <div className="text-[11px] text-slate-400 truncate">{t.advancedModeSub}</div>
                </div>
              </button>
            </div>

            {/* Existing 3-Tab Bar preserved intact inside Advanced Mode */}
            {configureMode === 'advanced' && (
              <nav
                className="grid grid-cols-1 sm:grid-cols-3 gap-2 -mb-2.5 pt-1"
                aria-label="Advanced Mode Tabs"
              >
                {tabs.map((tab) => {
                  const active = activeTab === tab.id;
                  return (
                    <button
                      key={tab.id}
                      type="button"
                      onClick={() => onSelectTab(tab.id)}
                      className={`group flex items-center gap-3 px-4 py-2.5 rounded-t-xl border-t border-x text-left transition cursor-pointer ${
                        active
                          ? 'bg-[#0c1322] border-sky-500/50 text-slate-100 shadow-[0_-4px_16px_rgba(14,165,233,0.12)]'
                          : 'bg-slate-900/40 border-slate-800/70 text-slate-400 hover:text-slate-200 hover:bg-slate-900/70'
                      }`}
                    >
                      <span
                        className={`flex items-center justify-center w-7 h-7 rounded-lg font-mono text-xs font-bold ${
                          active
                            ? 'bg-sky-500/20 text-sky-300 border border-sky-400/40'
                            : 'bg-slate-800/80 text-slate-400 group-hover:text-slate-200'
                        }`}
                      >
                        {tab.icon}
                      </span>
                      <div className="min-w-0">
                        <div className="flex items-center gap-1.5">
                          <span className="text-[10px] font-mono text-sky-400/80">{tab.step}</span>
                          <span className="text-sm font-semibold truncate">{tab.label}</span>
                        </div>
                        <div className="text-[11px] text-slate-400 truncate">{tab.sublabel}</div>
                      </div>
                    </button>
                  );
                })}
              </nav>
            )}
          </div>
        )}
      </div>
    </header>
  );
};
