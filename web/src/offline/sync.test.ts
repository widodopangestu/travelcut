import { shotList } from '../test/data';
import { db } from './db';
import { applyChange, cacheFromServer, dismissConflict, readLocal, recordChange, syncProject } from './sync';

const result = (over = {}) => ({ shotlist: shotList({ revision: 5 }), applied: 1, conflicts: [], ...over });

describe('offline shot list', () => {
  it('applies ticks and notes on top of the cached list', () => {
    const list = shotList();
    const ticked = applyChange(list, { item_id: 'h1-detail', checked: true, changed_at: '2026-07-10T08:00:00Z' });
    expect(ticked.items[1]).toMatchObject({ checked: true, checked_at: '2026-07-10T08:00:00Z' });
    expect(list.items[1]?.checked).toBeUndefined(); // not changed in place
    const unticked = applyChange(ticked, { item_id: 'h1-detail', checked: false, note: 'nanti', changed_at: 't2' });
    expect(unticked.items[1]).toMatchObject({ checked: false, checked_at: undefined, note: 'nanti' });
    expect(applyChange(unticked, { item_id: 'h1-detail', note: '', changed_at: 't3' }).items[1]?.note).toBeUndefined();
  });

  it('keeps changes on the phone until the server confirms them', async () => {
    await cacheFromServer('trip', shotList(), null);
    await recordChange('trip', { item_id: 'h1-detail', checked: true }, new Date('2026-07-10T08:00:00Z'));
    await recordChange('lain', { item_id: 'x', checked: true });
    let local = await readLocal('trip');
    expect(local.pending).toHaveLength(1);
    expect(local.list?.items[1]?.checked).toBe(true);

    // Offline: sending fails, nothing is lost.
    await expect(syncProject('trip', () => Promise.reject(new Error('offline')))).rejects.toThrow('offline');
    expect((await readLocal('trip')).pending).toHaveLength(1);

    // Back online: the server's list replaces the cache, refused changes become conflicts.
    const send = vi.fn().mockResolvedValue(result({ conflicts: [{ item_id: 'h1-detail', reason: 'Diubah di perangkat lain.' }] }));
    await syncProject('trip', send);
    expect(send).toHaveBeenCalledWith([{ item_id: 'h1-detail', checked: true, note: undefined, changed_at: '2026-07-10T08:00:00.000Z' }]);
    local = await readLocal('trip');
    expect(local.pending).toHaveLength(0);
    expect(local.list?.revision).toBe(5);
    expect(local.conflicts).toHaveLength(1);
    expect((await readLocal('lain')).pending).toHaveLength(1); // other projects untouched
    await dismissConflict(local.conflicts[0]?.id ?? -1);
    expect((await readLocal('trip')).conflicts).toHaveLength(0);
    expect(await syncProject('trip', send)).toBeNull(); // nothing to send
  });

  it('a change made while sending waits for the next round', async () => {
    await cacheFromServer('trip', shotList(), null);
    await recordChange('trip', { item_id: 'h1-detail', checked: true });
    await syncProject('trip', async () => {
      await recordChange('trip', { item_id: 'h1-detail', note: 'baru' });
      return result();
    });
    const local = await readLocal('trip');
    expect(local.pending).toHaveLength(1);
    expect(local.list?.items[1]?.note).toBe('baru');
    expect(local.brief).toBeNull();
  });

  it('keeps the cached brief when the server did not send one', async () => {
    await cacheFromServer('trip', shotList(), { schema_version: 1, destination: 'X', start_date: '2026-07-10', days: 1, trip_type: 'santai', members: [] });
    await cacheFromServer('trip', shotList({ revision: 9 }));
    const cached = await db.lists.get('trip');
    expect(cached?.brief?.destination).toBe('X');
    expect(cached?.list.revision).toBe(9);
  });
});
