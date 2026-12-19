import type { Brief, ShotList, ShotSyncResult } from '../api/types';
import { db, type PendingChange, type SyncConflict } from './db';

export type ChangeInput = Pick<PendingChange, 'item_id' | 'checked' | 'note'>;
export type SentChange = Omit<PendingChange, 'seq' | 'project'>;

// What the phone shows: the server's list with the changes it has not confirmed yet.
export function applyChange(list: ShotList, change: Omit<PendingChange, 'project' | 'seq'>): ShotList {
  return {
    ...list,
    items: list.items.map((item) => {
      if (item.id !== change.item_id) {
        return item;
      }
      const next = { ...item, updated_at: change.changed_at };
      if (change.checked !== undefined) {
        next.checked = change.checked;
        next.checked_at = change.checked ? change.changed_at : undefined;
      }
      if (change.note !== undefined) {
        next.note = change.note === '' ? undefined : change.note;
      }
      return next;
    }),
  };
}

export interface LocalShotList {
  list: ShotList | null;
  brief: Brief | null;
  fetchedAt: string | null;
  pending: PendingChange[];
  conflicts: SyncConflict[];
}

export async function readLocal(project: string): Promise<LocalShotList> {
  const [cached, pending, conflicts] = await Promise.all([
    db.lists.get(project),
    db.changes.where('project').equals(project).sortBy('seq'),
    db.conflicts.where('project').equals(project).toArray(),
  ]);
  const list = cached ? pending.reduce(applyChange, cached.list) : null;
  return { list, brief: cached?.brief ?? null, fetchedAt: cached?.fetched_at ?? null, pending, conflicts };
}

export async function cacheFromServer(project: string, list: ShotList, brief?: Brief | null) {
  const previous = await db.lists.get(project);
  await db.lists.put({
    project,
    list,
    brief: brief === undefined ? (previous?.brief ?? null) : brief,
    fetched_at: new Date().toISOString(),
  });
}

export async function recordChange(project: string, change: ChangeInput, now = new Date()) {
  await db.changes.add({ ...change, project, changed_at: now.toISOString() });
}

export async function dismissConflict(id: number) {
  await db.conflicts.delete(id);
}

// Sends every waiting change in the order it was made. On success the server's list replaces
// the cached one and refused changes become conflicts; if sending fails (offline), nothing is
// lost and the changes wait for the next try.
export async function syncProject(
  project: string,
  send: (changes: SentChange[]) => Promise<ShotSyncResult>,
): Promise<ShotSyncResult | null> {
  const pending = await db.changes.where('project').equals(project).sortBy('seq');
  if (pending.length === 0) {
    return null;
  }
  const result = await send(pending.map(({ item_id, checked, note, changed_at }) => ({ item_id, checked, note, changed_at })));
  const last = pending[pending.length - 1]?.seq ?? 0;
  await db.transaction('rw', db.lists, db.changes, db.conflicts, async () => {
    await db.changes.where('seq').belowOrEqual(last).and((c) => c.project === project).delete();
    await cacheFromServer(project, result.shotlist);
    for (const c of result.conflicts) {
      await db.conflicts.add({ project, item_id: c.item_id, reason: c.reason });
    }
  });
  return result;
}
