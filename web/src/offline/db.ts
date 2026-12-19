import Dexie, { type EntityTable } from 'dexie';
import type { Brief, ShotList } from '../api/types';

// The shot list as last received from the server, kept on the phone for mode Di Lokasi.
export interface CachedShotList {
  project: string;
  list: ShotList;
  brief: Brief | null;
  fetched_at: string;
}

// A tick or note made on the phone that the server has not confirmed yet (maybe offline).
export interface PendingChange {
  seq?: number;
  project: string;
  item_id: string;
  checked?: boolean;
  note?: string;
  changed_at: string;
}

// A change the server refused because a newer one exists; shown until the user dismisses it.
export interface SyncConflict {
  id?: number;
  project: string;
  item_id: string;
  reason: string;
}

export class OfflineDb extends Dexie {
  lists!: EntityTable<CachedShotList, 'project'>;
  changes!: EntityTable<PendingChange, 'seq'>;
  conflicts!: EntityTable<SyncConflict, 'id'>;

  constructor(name = 'travelcut-offline') {
    super(name);
    this.version(1).stores({ lists: 'project', changes: '++seq, project', conflicts: '++id, project' });
  }
}

export const db = new OfflineDb();
