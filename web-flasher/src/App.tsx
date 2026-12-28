import React, { useCallback, useEffect, useState } from 'react';
import { ConfigureTab } from './components/ConfigureTab';
import { HeaderBar, type ActiveTabId } from './components/HeaderBar';
import { InstallTab } from './components/InstallTab';
import { RadioWizardTab } from './components/RadioWizardTab';
import { cacheUrlsForConventionOffline } from './lib/pwaCache';
import {
  FALLBACK_RELEASES,
  fetchGitHubReleases,
  getTargetSlug,
  type ReleaseEntry,
} from './lib/releases';
import type { R2MoteTransportClient } from './lib/transport';
import {
  type BoardRole,
  createDefaultConfig,
  type FirmwareInfoSnapshot,
  type FlashSizeMb,
  type R2MoteConfig,
} from './types/r2mote';

export const App: React.FC = () => {
  const [activeTab, setActiveTab] = useState<ActiveTabId>('install');
  const [role, setRole] = useState<BoardRole>('R2MOTE_LITE');
  const [flashMb, setFlashMb] = useState<FlashSizeMb>(4);
  const [config, setConfig] = useState<R2MoteConfig>(() => createDefaultConfig('R2MOTE_LITE'));

  const [releases, setReleases] = useState<ReleaseEntry[]>([...FALLBACK_RELEASES]);
  const [releasesFromFallback, setReleasesFromFallback] = useState<boolean>(true);
  const [releaseWarning, setReleaseWarning] = useState<string | undefined>();

  const [activeClient, setActiveClient] = useState<R2MoteTransportClient | null>(null);
  const [connectedInfo, setConnectedInfo] = useState<FirmwareInfoSnapshot | null>(null);

  const refreshReleases = useCallback(async () => {
    const res = await fetchGitHubReleases();
    setReleases(res.releases);
    setReleasesFromFallback(res.fromCacheFallback);
    setReleaseWarning(res.warning);
  }, []);

  useEffect(() => {
    refreshReleases();
  }, [refreshReleases]);

  const handleUpdateConfig = useCallback((patch: Partial<R2MoteConfig>) => {
    setConfig((prev) => ({ ...prev, ...patch }));
  }, []);

  const handleSetClient = useCallback(
    (client: R2MoteTransportClient | null, info: FirmwareInfoSnapshot | null) => {
      setActiveClient(client);
      setConnectedInfo(info);
    },
    []
  );

  const handleCacheCurrentRelease = useCallback(async (): Promise<string> => {
    const rel = releases[0];
    if (!rel) return 'No release manifest available.';
    const slug = getTargetSlug(role, flashMb);
    const target = rel.targets[slug];
    if (!target) return `No remote URLs listed for ${slug}.`;
    const urls = [target.bootloaderUrl, target.partitionsUrl, target.firmwareUrl];
    const out = await cacheUrlsForConventionOffline(urls);
    if (out.cached === urls.length) {
      return `Cached all ${out.cached} binaries for ${slug} (${rel.tagName}) offline!`;
    }
    return `Cached ${out.cached}/${urls.length} files (local .bin override remains available offline).`;
  }, [releases, role, flashMb]);

  return (
    <div className="min-h-screen flex flex-col">
      <HeaderBar
        activeTab={activeTab}
        onSelectTab={setActiveTab}
        selectedRole={role}
        connectedInfo={connectedInfo}
        transportLabel={activeClient?.endpointLabel ?? null}
        onCacheCurrentRelease={handleCacheCurrentRelease}
      />

      <main className="flex-1 max-w-7xl w-full mx-auto px-4 sm:px-6 py-6">
        {activeTab === 'install' && (
          <InstallTab
            role={role}
            onChangeRole={setRole}
            flashMb={flashMb}
            onChangeFlashMb={setFlashMb}
            config={config}
            onUpdateConfig={handleUpdateConfig}
            releases={releases}
            releasesFromFallback={releasesFromFallback}
            releaseWarning={releaseWarning}
            onRefreshReleases={refreshReleases}
          />
        )}

        {activeTab === 'radio' && (
          <RadioWizardTab
            role={role}
            onChangeRole={setRole}
            activeClient={activeClient}
          />
        )}

        {activeTab === 'configure' && (
          <ConfigureTab
            role={role}
            onChangeRole={setRole}
            config={config}
            onReplaceConfig={setConfig}
            onUpdateConfig={handleUpdateConfig}
            activeClient={activeClient}
            onSetActiveClient={handleSetClient}
            connectedInfo={connectedInfo}
          />
        )}
      </main>

      <footer className="border-t border-slate-800/80 bg-[#070b14]/90 py-4 px-4 sm:px-6 text-xs text-slate-500">
        <div className="max-w-7xl mx-auto flex flex-wrap items-center justify-between gap-2">
          <div>
            <strong className="text-slate-300">R2Mote Web Flasher</strong> · Zero-Backend Static PWA
            · Stock ExpressLRS v4 (2.4 GHz EU_CE_2400) · ESP-IDF NVS v2 (0x9000)
          </div>
          <div className="font-mono text-[11px] text-slate-500">
            GhostAutomation/R2Mote · Tier 1 C2B5 Convention MVP
          </div>
        </div>
      </footer>
    </div>
  );
};
