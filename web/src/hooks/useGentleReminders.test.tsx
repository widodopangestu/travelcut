import { QueryClient, QueryClientProvider } from '@tanstack/react-query';
import { renderHook, waitFor } from '@testing-library/react';
import type { ReactNode } from 'react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import type { GentleNote } from '../api/types';
import { calendarData } from '../test/data';
import { fakeServer } from '../test/fakeServer';
import { enableReminders, loadReminderLog, pickReminder, showNotification, useGentleReminders } from './useGentleReminders';
import { PreferencesContext } from './usePreferences';

const notes: GentleNote[] = [
  { id: 'bank', kind: 'bank', message: 'Bank video tinggal 1.' },
  { id: 'evaluasi', kind: 'evaluasi', message: 'Waktunya evaluasi.' },
];

describe('pickReminder', () => {
  it('shows at most one a day, never at night, and not the same one again within 3 days', () => {
    const empty = { day: '', shown: {} };
    expect(pickReminder(notes, empty, '2026-12-14', 10)?.id).toBe('bank');
    expect(pickReminder(notes, empty, '2026-12-14', 6)).toBeNull();
    expect(pickReminder(notes, empty, '2026-12-14', 21)).toBeNull();
    expect(pickReminder(notes, { day: '2026-12-14', shown: { bank: '2026-12-14' } }, '2026-12-14', 10)).toBeNull();
    expect(pickReminder(notes, { day: '2026-12-14', shown: { bank: '2026-12-14' } }, '2026-12-15', 10)?.id).toBe('evaluasi');
    const both = { day: '2026-12-15', shown: { bank: '2026-12-14', evaluasi: '2026-12-15' } };
    expect(pickReminder(notes, both, '2026-12-16', 10)).toBeNull();
    expect(pickReminder(notes, both, '2026-12-17', 10)?.id).toBe('bank');
    expect(pickReminder([], empty, '2026-12-14', 10)).toBeNull();
  });

  it('reads a damaged log as empty', () => {
    expect(loadReminderLog({ getItem: () => '{rusak' })).toEqual({ day: '', shown: {} });
    expect(loadReminderLog({ getItem: () => null })).toEqual({ day: '', shown: {} });
  });
});

describe('notifications', () => {
  const original = { isSecureContext: window.isSecureContext };
  beforeEach(() => localStorage.clear());
  afterEach(() => {
    vi.unstubAllGlobals();
    Object.defineProperty(window, 'isSecureContext', { value: original.isSecureContext, configurable: true });
  });

  function stubNotification(permission: NotificationPermission, answer: NotificationPermission = permission) {
    const ctor = vi.fn();
    Object.assign(ctor, { permission, requestPermission: vi.fn(async () => answer) });
    vi.stubGlobal('Notification', ctor);
    Object.defineProperty(window, 'isSecureContext', { value: true, configurable: true });
    return ctor;
  }

  it('asks for permission before turning reminders on', async () => {
    const update = vi.fn();
    stubNotification('default', 'denied');
    expect(await enableReminders(update)).toMatch(/Izin notifikasi tidak diberikan/);
    expect(update).not.toHaveBeenCalled();
    stubNotification('default', 'granted');
    expect(await enableReminders(update)).toBe('');
    expect(update).toHaveBeenCalledWith({ reminders: true });
    Object.defineProperty(window, 'isSecureContext', { value: false, configurable: true });
    expect(await enableReminders(update)).toMatch(/localhost atau mode LAN/);
  });

  it('shows a notification through the page when no service worker is there', async () => {
    const ctor = stubNotification('granted');
    await showNotification('TravelCut', 'Halo', 'bank');
    expect(ctor).toHaveBeenCalledWith('TravelCut', { body: 'Halo', tag: 'bank' });
  });

  it('shows the first reminder of the calendar once', async () => {
    stubNotification('granted');
    const server = fakeServer({ 'GET /api/calendar': calendarData() });
    const notify = vi.fn(async () => {});
    const client = new QueryClient({ defaultOptions: { queries: { retry: false } } });
    const prefs = { theme: 'sistem', textSize: 'normal', tourDone: true, trackWork: true, reminders: true, update: () => {} } as const;
    const wrapper = ({ children }: { children: ReactNode }) => (
      <QueryClientProvider client={client}>
        <PreferencesContext.Provider value={prefs}>{children}</PreferencesContext.Provider>
      </QueryClientProvider>
    );
    const now = () => new Date(2026, 11, 14, 10, 0);
    const first = renderHook(() => useGentleReminders(notify, now), { wrapper });
    await waitFor(() => expect(notify).toHaveBeenCalledTimes(1));
    expect(notify).toHaveBeenCalledWith('TravelCut · pengingat santai', 'Bank video tinggal 1 (patokan santai: 2).', 'bank');
    expect(server.find('GET', '/api/calendar')).toHaveLength(1);
    first.unmount();
    // Same day: nothing new.
    renderHook(() => useGentleReminders(notify, now), { wrapper });
    await new Promise((r) => setTimeout(r, 20));
    expect(notify).toHaveBeenCalledTimes(1);
  });

  it('does not even ask the server while reminders are off', async () => {
    const server = fakeServer({ 'GET /api/calendar': calendarData() });
    const client = new QueryClient();
    const wrapper = ({ children }: { children: ReactNode }) => <QueryClientProvider client={client}>{children}</QueryClientProvider>;
    renderHook(() => useGentleReminders(vi.fn()), { wrapper });
    await new Promise((r) => setTimeout(r, 20));
    expect(server.calls).toHaveLength(0);
  });
});
