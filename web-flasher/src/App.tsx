import React, { useCallback, useEffect, useState } from 'react';
import { ConfigureTab } from './components/ConfigureTab';
import { HeaderBar, type ActiveTabId } from './components/HeaderBar';
import { InstallTab } from './components/InstallTab';
import { RadioWizardTab } from './components/RadioWizardTab';
import { ShowcasePage } from './components/ShowcasePage';
import { WizardView } from './components/WizardView';
import { REPO_RESOURCE_LINKS } from './lib/hardwareCatalog';
import { persistLocale, TRANSLATIONS, type Locale } from './lib/i18n';
import {
  applyPlannerToNvsConfig,
  createDefaultPlannerState,
  parsePortalHash,
  serializePortalHash,
  type ConfigureMode,
  type HardwarePlannerState,
  type PortalUrlState,
  type PortalView,
  type WizardStep,
} from './lib/portalState';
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

export const App: React.FC<{ initialHash?: string; initialLocale?: Locale }> = ({
  initialHash,
  initialLocale,
}) => {
  const [portalState, setPortalState] = useState<PortalUrlState>(() => {
    const rawHash =
      initialHash !== undefined
        ? initialHash
        : typeof window !== 'undefined'
          ? window.location.hash
          : '#/';
    const parsed = parsePortalHash(rawHash);
    return initialLocale ? { ...parsed, locale: initialLocale } : parsed;
  });

  const [config, setConfig] = useState<R2MoteConfig>(() =>
    applyPlannerToNvsConfig(
      createDefaultConfig(portalState.role),
      portalState.role,
      portalState.planner
    )
  );

  const [releases, setReleases] = useState<ReleaseEntry[]>([...FALLBACK_RELEASES]);
  const [releasesFromFallback, setReleasesFromFallback] = useState<boolean>(true);
  const [releaseWarning, setReleaseWarning] = useState<string | undefined>();

  const [activeClient, setActiveClient] = useState<R2MoteTransportClient | null>(null);
  const [connectedInfo, setConnectedInfo] = useState<FirmwareInfoSnapshot | null>(null);

  // Sync state -> URL hash so browser refresh (`F5`) and shared links preserve every active choice
  useEffect(() => {
    if (typeof window === 'undefined') return;
    const nextHash = serializePortalHash(portalState);
    if (window.location.hash !== nextHash) {
      window.history.replaceState(null, '', nextHash);
    }
  }, [portalState]);

  // Listen to browser Back/Forward hash navigation
  useEffect(() => {
    if (typeof window === 'undefined') return;
    const onHashChange = () => {
      const parsed = parsePortalHash(window.location.hash);
      setPortalState(parsed);
      setConfig((prev) => applyPlannerToNvsConfig(prev, parsed.role, parsed.planner));
    };
    window.addEventListener('hashchange', onHashChange);
    return () => window.removeEventListener('hashchange', onHashChange);
  }, []);

  const refreshReleases = useCallback(async () => {
    const res = await fetchGitHubReleases();
    setReleases(res.releases);
    setReleasesFromFallback(res.fromCacheFallback);
    setReleaseWarning(res.warning);
  }, []);

  useEffect(() => {
    refreshReleases();
  }, [refreshReleases]);

  const handleChangeView = useCallback((view: PortalView) => {
    setPortalState((prev) => ({ ...prev, view }));
    if (typeof window !== 'undefined') {
      window.scrollTo({ top: 0, behavior: 'smooth' });
    }
  }, []);

  const handleChangeConfigureMode = useCallback((configureMode: ConfigureMode) => {
    setPortalState((prev) => ({ ...prev, configureMode }));
  }, []);

  const handleChangeWizardStep = useCallback((wizardStep: WizardStep) => {
    setPortalState((prev) => ({ ...prev, wizardStep }));
  }, []);

  const handleChangeAdvTab = useCallback((advTab: ActiveTabId) => {
    setPortalState((prev) => ({ ...prev, advTab }));
  }, []);

  const handleChangeLocale = useCallback((locale: Locale) => {
    persistLocale(locale);
    setPortalState((prev) => ({ ...prev, locale }));
  }, []);

  const handleChangeRole = useCallback((role: BoardRole) => {
    setPortalState((prev) => {
      setConfig((curr) => applyPlannerToNvsConfig(curr, role, prev.planner));
      return { ...prev, role };
    });
  }, []);

  const handleChangeFlashMb = useCallback((flashMb: FlashSizeMb) => {
    setPortalState((prev) => ({ ...prev, flashMb }));
  }, []);

  const handleUpdatePlanner = useCallback((patch: Partial<HardwarePlannerState>) => {
    setPortalState((prev) => {
      const nextPlanner = { ...prev.planner, ...patch };
      setConfig((curr) => applyPlannerToNvsConfig(curr, prev.role, nextPlanner));
      return {
        ...prev,
        planner: nextPlanner,
        hasExplicitQuerySelections: true,
      };
    });
  }, []);

  const handleResetPlanner = useCallback(() => {
    const fresh = createDefaultPlannerState();
    setPortalState((prev) => {
      setConfig(applyPlannerToNvsConfig(createDefaultConfig(prev.role), prev.role, fresh));
      return {
        ...prev,
        planner: fresh,
        hasExplicitQuerySelections: false,
      };
    });
  }, []);

  const handleOpenConfigureFromShowcase = useCallback((preferredRole?: BoardRole) => {
    setPortalState((prev) => {
      const targetRole = preferredRole ?? prev.role;
      setConfig((curr) => applyPlannerToNvsConfig(curr, targetRole, prev.planner));
      return {
        ...prev,
        view: 'configure',
        configureMode: 'wizard',
        wizardStep: 1,
        role: targetRole,
      };
    });
    if (typeof window !== 'undefined') {
      window.scrollTo({ top: 0, behavior: 'smooth' });
    }
  }, []);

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
    const slug = getTargetSlug(portalState.role, portalState.flashMb);
    const target = rel.targets[slug];
    if (!target) return `No remote URLs listed for ${slug}.`;
    const urls = [target.bootloaderUrl, target.partitionsUrl, target.firmwareUrl];
    const out = await cacheUrlsForConventionOffline(urls);
    if (out.cached === urls.length) {
      return `Cached all ${out.cached} binaries for ${slug} (${rel.tagName}) offline!`;
    }
    return `Cached ${out.cached}/${urls.length} files (local .bin override remains available offline).`;
  }, [releases, portalState.role, portalState.flashMb]);

  const tf = TRANSLATIONS[portalState.locale].footer;

  return (
    <div className="min-h-screen flex flex-col">
      <HeaderBar
        view={portalState.view}
        onChangeView={handleChangeView}
        configureMode={portalState.configureMode}
        onChangeConfigureMode={handleChangeConfigureMode}
        activeTab={portalState.advTab}
        onSelectTab={handleChangeAdvTab}
        locale={portalState.locale}
        onChangeLocale={handleChangeLocale}
        selectedRole={portalState.role}
        connectedInfo={connectedInfo}
        transportLabel={activeClient?.endpointLabel ?? null}
        onCacheCurrentRelease={handleCacheCurrentRelease}
      />

      <main className="flex-1 max-w-7xl w-full mx-auto px-4 sm:px-6 py-6">
        {portalState.view === 'showcase' ? (
          <ShowcasePage
            locale={portalState.locale}
            planner={portalState.planner}
            onUpdatePlanner={handleUpdatePlanner}
            onResetPlanner={handleResetPlanner}
            onOpenConfigure={handleOpenConfigureFromShowcase}
          />
        ) : portalState.configureMode === 'wizard' ? (
          <WizardView
            locale={portalState.locale}
            step={portalState.wizardStep}
            onChangeStep={handleChangeWizardStep}
            role={portalState.role}
            onChangeRole={handleChangeRole}
            flashMb={portalState.flashMb}
            onChangeFlashMb={handleChangeFlashMb}
            planner={portalState.planner}
            onUpdatePlanner={handleUpdatePlanner}
            config={config}
            onUpdateConfig={handleUpdateConfig}
            releases={releases}
            activeClient={activeClient}
            onSetActiveClient={handleSetClient}
            connectedInfo={connectedInfo}
            onSwitchToAdvanced={() => handleChangeConfigureMode('advanced')}
            hasExplicitQuerySelections={portalState.hasExplicitQuerySelections}
          />
        ) : (
          <>
            {portalState.advTab === 'install' && (
              <InstallTab
                role={portalState.role}
                onChangeRole={handleChangeRole}
                flashMb={portalState.flashMb}
                onChangeFlashMb={handleChangeFlashMb}
                config={config}
                onUpdateConfig={handleUpdateConfig}
                releases={releases}
                releasesFromFallback={releasesFromFallback}
                releaseWarning={releaseWarning}
                onRefreshReleases={refreshReleases}
              />
            )}

            {portalState.advTab === 'radio' && (
              <RadioWizardTab
                role={portalState.role}
                onChangeRole={handleChangeRole}
                activeClient={activeClient}
              />
            )}

            {portalState.advTab === 'configure' && (
              <ConfigureTab
                role={portalState.role}
                onChangeRole={handleChangeRole}
                config={config}
                onReplaceConfig={setConfig}
                onUpdateConfig={handleUpdateConfig}
                activeClient={activeClient}
                onSetActiveClient={handleSetClient}
                connectedInfo={connectedInfo}
              />
            )}
          </>
        )}
      </main>

      <footer className="border-t border-slate-800/80 bg-[#070b14]/90 py-4 px-4 sm:px-6 text-xs text-slate-500">
        <div className="max-w-7xl mx-auto flex flex-wrap items-center justify-between gap-2">
          <div>
            <strong className="text-slate-300">R2Mote Portal</strong> · {tf.tagline}
          </div>
          <a
            href={REPO_RESOURCE_LINKS.repoRoot}
            target="_blank"
            rel="noreferrer"
            className="font-mono text-[11px] text-slate-400 hover:text-sky-300 transition"
          >
            {tf.repoLinkLabel}
          </a>
        </div>
      </footer>
    </div>
  );
};
