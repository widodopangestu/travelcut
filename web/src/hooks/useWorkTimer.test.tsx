import { renderHook } from '@testing-library/react';
import type { ReactNode } from 'react';
import { act } from 'react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { fakeServer } from '../test/fakeServer';
import { PreferencesContext, type PreferencesValue } from './usePreferences';
import { FLUSH_EVERY_S, IDLE_AFTER_MS, useWorkTimer, type ActivityProbe } from './useWorkTimer';

const prefs = (trackWork: boolean): PreferencesValue => ({
  theme: 'sistem',
  textSize: 'normal',
  tourDone: true,
  trackWork,
  reminders: false,
  update: () => {},
});

const wrapper =
  (trackWork = true) =>
  ({ children }: { children: ReactNode }) => <PreferencesContext.Provider value={prefs(trackWork)}>{children}</PreferencesContext.Provider>;

describe('useWorkTimer', () => {
  let visible = true;
  let playing = false;
  const probe: ActivityProbe = { visible: () => visible, playing: () => playing };

  beforeEach(() => {
    vi.useFakeTimers();
    vi.setSystemTime(new Date(2026, 11, 14, 20, 0));
    visible = true;
    playing = false;
  });
  afterEach(() => vi.useRealTimers());

  const flushed = (server: ReturnType<typeof fakeServer>) =>
    server.find('POST', '/api/projects/pantai-juli/worklog').map((c) => c.body as { step: string; seconds: number });

  it('reports a minute of active time under the step of the page', async () => {
    const server = fakeServer({ 'POST /api/projects/pantai-juli/worklog': { summary: {} } });
    renderHook(() => useWorkTimer('pantai-juli', 'klip_scene', probe), { wrapper: wrapper() });
    await act(async () => {
      vi.advanceTimersByTime(FLUSH_EVERY_S * 1000);
    });
    expect(flushed(server)).toEqual([{ step: 'klip_scene', seconds: 60, source: 'otomatis' }]);
    expect(server.find('POST', '/api/projects/pantai-juli/worklog')[0]?.query.get('today')).toBe('2026-12-14');
  });

  it('stops counting when the user is away, unless a video plays', async () => {
    const server = fakeServer({ 'POST /api/projects/pantai-juli/worklog': { summary: {} } });
    const { unmount } = renderHook(() => useWorkTimer('pantai-juli', 'preview', probe), { wrapper: wrapper() });
    await act(async () => {
      vi.advanceTimersByTime(IDLE_AFTER_MS + 30_000); // 2 minutes active, then idle
    });
    // About 2 minutes counted: one report sent, the rest waits for the next report.
    expect(flushed(server).reduce((s, c) => s + c.seconds, 0)).toBe(60);
    playing = true; // watching the preview counts
    await act(async () => {
      vi.advanceTimersByTime(20_000);
    });
    visible = false; // a hidden tab never counts, and hiding sends what is pending
    await act(async () => {
      document.dispatchEvent(new Event('visibilitychange'));
      vi.advanceTimersByTime(30_000);
    });
    const total = flushed(server).reduce((s, c) => s + c.seconds, 0);
    expect(total).toBeGreaterThanOrEqual(135);
    expect(total).toBeLessThanOrEqual(141);
    visible = true;
    playing = false;
    window.dispatchEvent(new Event('pointerdown'));
    await act(async () => {
      vi.advanceTimersByTime(10_000);
    });
    unmount(); // leaving the page sends the last seconds
    await vi.waitFor(() => expect(flushed(server).at(-1)?.seconds).toBe(10));
  });

  it('does nothing when turned off, on pages without a step, or for tiny amounts', async () => {
    const server = fakeServer({});
    renderHook(() => useWorkTimer('pantai-juli', 'klip_scene', probe), { wrapper: wrapper(false) });
    renderHook(() => useWorkTimer('pantai-juli', null, probe), { wrapper: wrapper() });
    const short = renderHook(() => useWorkTimer('pantai-juli', 'klip_scene', probe), { wrapper: wrapper() });
    await act(async () => {
      vi.advanceTimersByTime(3_000);
    });
    short.unmount();
    expect(server.calls).toHaveLength(0);
  });

  it('ignores a server that cannot be reached', async () => {
    const server = fakeServer({});
    vi.mocked(server.fetchMock).mockRejectedValueOnce(new Error('offline'));
    renderHook(() => useWorkTimer('pantai-juli', 'klip_scene', probe), { wrapper: wrapper() });
    await act(async () => {
      vi.advanceTimersByTime(FLUSH_EVERY_S * 1000);
    });
    expect(server.fetchMock).toHaveBeenCalled();
  });
});
