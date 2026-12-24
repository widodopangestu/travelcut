import { useEffect } from 'react';
import { useQuery } from '@tanstack/react-query';
import { api, call } from '../api/client';
import { calendarKeys, todayLocal } from '../api/queries';
import type { GentleNote } from '../api/types';
import { daysBetween } from '../calendar';
import { usePreferences } from './usePreferences';

const STORAGE_KEY = 'travelcut.reminders';
export const QUIET_FROM = 21; // no notifications from 21:00 ...
export const QUIET_UNTIL = 7; // ... until 07:00
export const REPEAT_AFTER_DAYS = 3;

export interface ReminderLog {
  day: string; // the last day a notification was shown
  shown: Record<string, string>; // note id -> day
}

export function loadReminderLog(storage: Pick<Storage, 'getItem'> = localStorage): ReminderLog {
  try {
    const raw = storage.getItem(STORAGE_KEY);
    return raw ? (JSON.parse(raw) as ReminderLog) : { day: '', shown: {} };
  } catch {
    return { day: '', shown: {} };
  }
}

// At most one friendly notification a day, never in the evening or at night, and the same
// reminder not again within 3 days.
export function pickReminder(notes: GentleNote[], log: ReminderLog, today: string, hour: number): GentleNote | null {
  if (hour < QUIET_UNTIL || hour >= QUIET_FROM || log.day === today) {
    return null;
  }
  return notes.find((n) => !log.shown[n.id] || daysBetween(log.shown[n.id] ?? today, today) >= REPEAT_AFTER_DAYS) ?? null;
}

export async function showNotification(title: string, body: string, tag: string) {
  const registration = await navigator.serviceWorker?.getRegistration?.();
  if (registration) {
    await registration.showNotification(title, { body, tag, icon: '/icons/icon-192.png' });
  } else {
    new Notification(title, { body, tag });
  }
}

export function notificationsSupported(): boolean {
  return typeof window !== 'undefined' && 'Notification' in window && window.isSecureContext;
}

// Turns reminders on; returns an Indonesian explanation when the browser does not allow it.
export async function enableReminders(update: (change: { reminders: boolean }) => void): Promise<string> {
  if (typeof window === 'undefined' || !('Notification' in window)) {
    return 'Browser ini tidak mendukung notifikasi. Pengingat tetap tampil di Dashboard dan Kalender.';
  }
  if (!window.isSecureContext) {
    return 'Notifikasi hanya bisa dari http://localhost atau mode LAN dengan HTTPS. Pengingat tetap tampil di Dashboard.';
  }
  const permission = await Notification.requestPermission();
  if (permission !== 'granted') {
    return 'Izin notifikasi tidak diberikan. Izinkan lewat ikon gembok di samping alamat, lalu coba lagi.';
  }
  update({ reminders: true });
  return '';
}

// Shows the calendar's gentle reminders as browser notifications, when the user turned them on.
export function useGentleReminders(notify = showNotification, now: () => Date = () => new Date()) {
  const { reminders } = usePreferences();
  const allowed = reminders && notificationsSupported() && Notification.permission === 'granted';
  const calendar = useQuery({
    enabled: allowed,
    queryKey: calendarKeys.month('pengingat'),
    queryFn: () => call(api.GET('/api/calendar', { params: { query: { today: todayLocal() } } })),
    refetchInterval: 30 * 60_000,
  });
  useEffect(() => {
    if (!allowed || !calendar.data) {
      return;
    }
    const today = todayLocal(now());
    const log = loadReminderLog();
    const note = pickReminder(calendar.data.notes, log, today, now().getHours());
    if (!note) {
      return;
    }
    localStorage.setItem(STORAGE_KEY, JSON.stringify({ day: today, shown: { ...log.shown, [note.id]: today } }));
    void notify('TravelCut · pengingat santai', note.message, note.id).catch(() => undefined);
  }, [allowed, calendar.data, notify, now]);
}
