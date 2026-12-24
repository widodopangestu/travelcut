import type { Brief, DaySun, ShotCategory, ShotItem, ShotPriority, ShotStatus } from './api/types';

export const categoryLabel: Record<ShotCategory, string> = {
  establishing: 'Establishing',
  detail: 'Detail / B-roll',
  reaksi: 'Reaksi',
  bicara_ke_kamera: 'Bicara ke kamera',
  perjalanan: 'Perjalanan',
  kuliner: 'Kuliner',
  transisi: 'Transisi',
  timelapse: 'Timelapse',
  drone: 'Drone',
  penutup: 'Penutup',
};

export const priorityLabel: Record<ShotPriority, string> = { wajib: 'Wajib', bagus: 'Bagus', opsional: 'Opsional' };

export const shotStatusLabel: Record<ShotStatus, string> = {
  belum: 'Belum ada',
  sudah: 'Sudah ada',
  perlu_ulang: 'Perlu diulang',
};

export const orientationLabel: Record<string, string> = { horizontal: 'horizontal', vertikal: 'vertikal', bebas: 'bebas' };

const DAY_MS = 86_400_000;

// "2026-07-10" + day 2 -> "2026-07-11" (dates only: no time zone shifts).
export function dayDate(brief: Pick<Brief, 'start_date'> | null | undefined, day: number): string {
  if (!brief) {
    return '';
  }
  const start = Date.parse(`${brief.start_date}T00:00:00Z`);
  if (Number.isNaN(start)) {
    return '';
  }
  return new Date(start + (day - 1) * DAY_MS).toISOString().slice(0, 10);
}

// Which trip day `today` (local calendar date of the phone) is, kept within 1..days.
export function tripDayOn(brief: Pick<Brief, 'start_date' | 'days'> | null | undefined, today: Date): number {
  if (!brief) {
    return 1;
  }
  const start = Date.parse(`${brief.start_date}T00:00:00Z`);
  const local = Date.UTC(today.getFullYear(), today.getMonth(), today.getDate());
  if (Number.isNaN(start)) {
    return 1;
  }
  const day = Math.floor((local - start) / DAY_MS) + 1;
  return Math.min(Math.max(day, 1), Math.max(brief.days, 1));
}

export function itemsByDay(items: ShotItem[]): Map<number, ShotItem[]> {
  const out = new Map<number, ShotItem[]>();
  for (const item of items) {
    out.set(item.day, [...(out.get(item.day) ?? []), item]);
  }
  return new Map([...out.entries()].sort((a, b) => a[0] - b[0]));
}

// Required items from the template cannot be removed (the server would refuse the list).
export const removable = (item: ShotItem) => !(item.priority === 'wajib' && item.template_item);

export function progressOf(items: ShotItem[]) {
  const required = items.filter((i) => i.priority === 'wajib');
  return {
    checked: items.filter((i) => i.checked).length,
    total: items.length,
    requiredChecked: required.filter((i) => i.checked).length,
    requiredTotal: required.length,
  };
}

const formatter = new Intl.DateTimeFormat('id-ID', { weekday: 'long', day: 'numeric', month: 'long' });

// "Golden 05:41–06:28 · 17:27–18:14": sun times of one trip day for the list and the phone.
export function sunLine(sun: DaySun | undefined): string {
  if (!sun) {
    return '';
  }
  const parts = [
    sun.sunrise && `terbit ${sun.sunrise}`,
    sun.sunset && `terbenam ${sun.sunset}`,
    (sun.golden_morning || sun.golden_evening) &&
      `golden hour ${[sun.golden_morning, sun.golden_evening].filter(Boolean).join(' & ')}`,
  ].filter(Boolean);
  return parts.join(' · ');
}

export function longDate(isoDate: string): string {
  if (!isoDate) {
    return '';
  }
  return formatter.format(new Date(`${isoDate}T12:00:00Z`));
}
