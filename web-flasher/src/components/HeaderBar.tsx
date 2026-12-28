import React, { useEffect, useState } from 'react';
import {
  Cpu,
  DownloadCloud,
  HardDrive,
  Radio,
  ShieldCheck,
  Sliders,
  Trash2,
  WifiOff,
} from 'lucide-react';
import type { BoardRole, FirmwareInfoSnapshot } from '../types/r2mote';
import {
  clearOfflineFirmwareCache,
  getOfflineFirmwareCacheStatus,
  type FirmwareCacheStatus,
} from '../lib/pwaCache';

export type ActiveTabId = 'install' | 'radio' | 'configure';

interface HeaderBarProps {
  activeTab: ActiveTabId;
  onSelectTab: (tab: ActiveTabId) => void;
  selectedRole: BoardRole;
  connectedInfo: FirmwareInfoSnapshot | null;
  transportLabel: string | null;
  onCacheCurrentRelease?: () => Promise<string>;
}

export const HeaderBar: React.FC<HeaderBarProps> = ({
  activeTab,
  onSelectTab,
  selectedRole,
  connectedInfo,
  transportLabel,
  onCacheCurrentRelease,
}) => {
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
      label: 'Install & Update',
      sublabel: 'USB esptool-js + 20 KB nvs.bin',
      icon: <HardDrive className="w-4 h-4" />,
    },
    {
      id: 'radio',
      step: '02',
      label: 'Radio Sub-Module Wizard',
      sublabel: 'Stock ExpressLRS v4 (2.4 GHz)',
      icon: <Radio className="w-4 h-4" />,
    },
    {
      id: 'configure',
      step: '03',
      label: 'Live Configure & Diagnostics',
      sublabel: 'WebSerial USB & Maintenance Wi-Fi',
      icon: <Sliders className="w-4 h-4" />,
    },
  ];

  return (
    <header className="sticky top-0 z-30 border-b border-slate-800/90 bg-[#070c17]/95 backdrop-blur-md">
      <div className="max-w-7xl mx-auto px-4 sm:px-6 pt-3.5 pb-0">
        <div className="flex flex-wrap items-center justify-between gap-3 pb-3">
          {/* Astromech Brand Emblem */}
          <div className="flex items-center gap-3">
            <div className="relative flex items-center justify-center w-10 h-10 rounded-lg bg-gradient-to-br from-sky-500/20 via-slate-900 to-amber-500/20 border border-sky-400/40 shadow-[0_0_18px_rgba(56,189,248,0.18)]">
              <Cpu className="w-5 h-5 text-sky-400" />
              <span className="absolute -bottom-1 -right-1 w-2.5 h-2.5 rounded-full bg-amber-400 ring-2 ring-[#070c17]" />
            </div>
            <div>
              <div className="flex items-center gap-2">
                <h1 className="text-base sm:text-lg font-bold tracking-tight text-slate-100">
                  R2MOTE <span className="text-sky-400">WEB FLASHER</span>
                </h1>
                <span className="px-2 py-0.5 text-[11px] font-mono font-semibold uppercase tracking-wider rounded bg-sky-500/15 text-sky-300 border border-sky-500/30">
                  Tier 1 MVP
                </span>
              </div>
              <p className="text-xs text-slate-400">
                Zero-Backend Astromech Gamepad-to-ELRS Bridge Provisioning &amp; NVS Configurator
              </p>
            </div>
          </div>

          {/* Right Status Badges + Offline Convention PWA Cache Control */}
          <div className="flex flex-wrap items-center gap-2 relative">
            <div className="hidden md:flex items-center gap-1.5 px-2.5 py-1 rounded-md bg-slate-900/90 border border-slate-800 text-xs font-mono text-slate-300">
              <ShieldCheck className="w-3.5 h-3.5 text-emerald-400" />
              <span>Active Role:</span>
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
              <div className="flex items-center gap-1.5 px-2.5 py-1 rounded-md bg-slate-900/90 border border-slate-800 text-xs text-slate-400">
                <span className="w-2 h-2 rounded-full bg-slate-600" />
                <span>No Live Board Attached</span>
              </div>
            )}

            <button
              type="button"
              onClick={() => {
                refreshCache();
                setShowCachePopover((v) => !v);
              }}
              className={`flex items-center gap-1.5 px-2.5 py-1 rounded-md border text-xs font-medium transition ${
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
              <span>{!isOnline ? 'Offline Pit Mode' : 'PWA Cache'}</span>
              {cacheStatus.cachedUrls.length > 0 && (
                <span className="px-1.5 py-0.2 rounded bg-sky-500/20 text-sky-300 font-mono text-[10px]">
                  {cacheStatus.cachedUrls.length}
                </span>
              )}
            </button>

            {showCachePopover && (
              <div className="absolute right-0 top-10 w-80 rounded-xl bg-slate-900 border border-slate-700 shadow-2xl p-4 z-50 text-xs space-y-3">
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

        {/* Navigation Tabs */}
        <nav className="grid grid-cols-1 sm:grid-cols-3 gap-2 -mb-px" aria-label="Primary Tabs">
          {tabs.map((tab) => {
            const active = activeTab === tab.id;
            return (
              <button
                key={tab.id}
                type="button"
                onClick={() => onSelectTab(tab.id)}
                className={`group flex items-center gap-3 px-4 py-2.5 rounded-t-xl border-t border-x text-left transition ${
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
      </div>
    </header>
  );
};
