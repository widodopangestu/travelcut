import { useCallback, useEffect, useRef, useState } from 'react';
import { ApiError, api, call } from '../api/client';
import { applyChange, cacheFromServer, readLocal, recordChange, syncProject, type ChangeInput, type LocalShotList } from './sync';

export type SyncState =
  | 'memuat' // first read
  | 'tersimpan' // everything is on the server
  | 'menyinkronkan'
  | 'menunggu' // changes wait for the connection
  | 'offline'; // no connection, nothing waiting

export interface OfflineShotList extends LocalShotList {
  state: SyncState;
  online: boolean;
  error: ApiError | null; // a server answer that is not about the connection (e.g. no list yet)
  change: (change: ChangeInput) => Promise<void>;
  syncNow: () => Promise<void>;
  reload: () => Promise<void>;
}

const empty: LocalShotList = { list: null, brief: null, fetchedAt: null, pending: [], conflicts: [] };
const RETRY_MS = 30_000;

const isOffline = (e: unknown) => e instanceof ApiError && (e.status === 0 || e.status >= 500);

// Mode Di Lokasi: the shot list lives on the phone (IndexedDB). Ticks are saved there first and
// sent to the server when there is a connection; nothing is lost when the signal drops.
export function useOfflineShotList(project: string, { retryMs = RETRY_MS }: { retryMs?: number } = {}): OfflineShotList {
  const [local, setLocal] = useState<LocalShotList>(empty);
  const [loaded, setLoaded] = useState(false);
  const [online, setOnline] = useState(() => navigator.onLine);
  const [syncing, setSyncing] = useState(false);
  const [reachable, setReachable] = useState(true);
  const [error, setError] = useState<ApiError | null>(null);
  const busy = useRef(false);

  const refresh = useCallback(async () => {
    setLocal(await readLocal(project));
    setLoaded(true);
  }, [project]);

  const syncNow = useCallback(async () => {
    if (busy.current) {
      return;
    }
    busy.current = true;
    setSyncing(true);
    try {
      const sent = await syncProject(project, (changes) =>
        call(api.POST('/api/projects/{id}/shotlist/sync', { params: { path: { id: project } }, body: { changes } })),
      );
      if (sent) {
        setReachable(true); // nothing sent says nothing about the connection
      }
    } catch (e) {
      if (isOffline(e)) {
        setReachable(false);
      } else if (e instanceof ApiError) {
        setError(e);
      }
    } finally {
      busy.current = false;
      setSyncing(false);
      await refresh();
    }
  }, [project, refresh]);

  const reload = useCallback(async () => {
    try {
      const got = await call(api.GET('/api/projects/{id}/shotlist', { params: { path: { id: project } } }));
      let brief = null;
      try {
        brief = await call(api.GET('/api/projects/{id}/brief', { params: { path: { id: project } } }));
      } catch {
        brief = undefined; // keep the cached brief
      }
      await cacheFromServer(project, got.shotlist, brief);
      setReachable(true);
      setError(null);
    } catch (e) {
      if (isOffline(e)) {
        setReachable(false);
      } else if (e instanceof ApiError) {
        setError(e);
      }
    }
    await refresh();
    await syncNow();
  }, [project, refresh, syncNow]);

  useEffect(() => {
    // Read the phone's copy and ask the server once the page is shown (data from an external
    // store: the state is set when the answers arrive, not during the effect).
    void Promise.resolve().then(reload);
  }, [reload]);

  useEffect(() => {
    const up = () => {
      setOnline(true);
      void syncNow();
    };
    const down = () => setOnline(false);
    window.addEventListener('online', up);
    window.addEventListener('offline', down);
    return () => {
      window.removeEventListener('online', up);
      window.removeEventListener('offline', down);
    };
  }, [syncNow]);

  // A weak signal can come back without an "online" event: try again now and then.
  const waiting = local.pending.length > 0;
  useEffect(() => {
    if (!waiting) {
      return;
    }
    const t = setInterval(() => void syncNow(), retryMs);
    return () => clearInterval(t);
  }, [waiting, syncNow, retryMs]);

  const change = useCallback(
    async (c: ChangeInput) => {
      // Shown at once (a tick must feel instant on a phone); IndexedDB catches up right after.
      const changedAt = new Date();
      setLocal((prev) => ({
        ...prev,
        list: prev.list ? applyChange(prev.list, { ...c, changed_at: changedAt.toISOString() }) : prev.list,
      }));
      await recordChange(project, c, changedAt);
      await refresh();
      if (navigator.onLine) {
        await syncNow();
      }
    },
    [project, refresh, syncNow],
  );

  const connected = online && reachable;
  const state: SyncState = !loaded
    ? 'memuat'
    : syncing
      ? 'menyinkronkan'
      : local.pending.length > 0
        ? 'menunggu'
        : connected
          ? 'tersimpan'
          : 'offline';
  return { ...local, state, online: connected, error, change, syncNow, reload };
}
