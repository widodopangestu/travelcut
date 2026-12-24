import type { CalendarEvent, ProjectStatus, UploadSlot } from './api/types';

// Indonesian calendars start the week on Monday.
export const weekdayShort = ['Sen', 'Sel', 'Rab', 'Kam', 'Jum', 'Sab', 'Min'];
export const weekdayNames = ['Minggu', 'Senin', 'Selasa', 'Rabu', 'Kamis', 'Jumat', 'Sabtu'];
export const monthNames = [
  'Januari',
  'Februari',
  'Maret',
  'April',
  'Mei',
  'Juni',
  'Juli',
  'Agustus',
  'September',
  'Oktober',
  'November',
  'Desember',
];

const pad = (n: number) => String(n).padStart(2, '0');

function parts(date: string): [number, number, number] {
  const [y = 1970, m = 1, d = 1] = date.split('-').map(Number);
  return [y, m, d];
}

// Dates are plain calendar days: computed in UTC so no time zone can shift them.
function utc(date: string): Date {
  const [y, m, d] = parts(date);
  return new Date(Date.UTC(y, m - 1, d));
}

export function dayText(d: Date): string {
  return `${d.getUTCFullYear()}-${pad(d.getUTCMonth() + 1)}-${pad(d.getUTCDate())}`;
}

export function addDays(date: string, days: number): string {
  const d = utc(date);
  d.setUTCDate(d.getUTCDate() + days);
  return dayText(d);
}

export function daysBetween(from: string, to: string): number {
  return Math.round((utc(to).getTime() - utc(from).getTime()) / 86_400_000);
}

// "2026-12" + 1 -> "2027-01"
export function shiftMonth(month: string, delta: number): string {
  const [y, m] = parts(month);
  const d = new Date(Date.UTC(y, m - 1 + delta, 1));
  return `${d.getUTCFullYear()}-${pad(d.getUTCMonth() + 1)}`;
}

export function monthTitle(month: string): string {
  const [y, m] = parts(month);
  return `${monthNames[m - 1]} ${y}`;
}

// "Sabtu, 26 Des"
export function dayLabel(date: string, withYear = false): string {
  const d = utc(date);
  const month = monthNames[d.getUTCMonth()] ?? '';
  return `${weekdayNames[d.getUTCDay()]}, ${d.getUTCDate()} ${withYear ? month : month.slice(0, 3)}${
    withYear ? ` ${d.getUTCFullYear()}` : ''
  }`;
}

// The weeks of a month as 7-day rows (Monday first); days of other months are null.
export function monthWeeks(month: string): (string | null)[][] {
  const first = utc(`${month}-01`);
  const lead = (first.getUTCDay() + 6) % 7;
  const [y, m] = parts(month);
  const count = new Date(Date.UTC(y, m, 0)).getUTCDate();
  const cells: (string | null)[] = [...Array<null>(lead).fill(null)];
  for (let d = 1; d <= count; d++) {
    cells.push(`${month}-${pad(d)}`);
  }
  while (cells.length % 7 !== 0) {
    cells.push(null);
  }
  const weeks: (string | null)[][] = [];
  for (let i = 0; i < cells.length; i += 7) {
    weeks.push(cells.slice(i, i + 7));
  }
  return weeks;
}

// Events that happen on a day; a trip covers every day from its start to its end.
export function eventsOn(day: string, events: CalendarEvent[]): CalendarEvent[] {
  return events.filter((e) => (e.end ? e.date <= day && day <= e.end : e.date === day));
}

export const slotLabel: Record<UploadSlot['state'], string> = {
  terisi: 'Slot tayang: sudah ada video',
  kosong: 'Slot tayang: masih kosong',
  terpenuhi: 'Slot tayang: terpenuhi',
  terlewat: 'Slot tayang: dilewati',
};

export const eventLabel: Record<CalendarEvent['kind'], string> = {
  trip: 'Trip',
  jadwal: 'Jadwal tayang',
  tayang: 'Tayang',
};

export const kanbanColumns: ProjectStatus[] = ['rencana', 'direkam', 'diedit', 'siap_upload', 'terjadwal', 'tayang'];

// "2.5 jam", "45 menit"
export function hoursText(minutes: number): string {
  if (minutes < 60) {
    return `${Math.round(minutes)} menit`;
  }
  return `${(minutes / 60).toFixed(1).replace('.', ',')} jam`;
}

// The workflow step a page belongs to, for the automatic work timer. null: not counted.
export function stepForPage(page: string, status: ProjectStatus): string | null {
  switch (page) {
    case 'rencana':
      return 'rencana_rekam';
    case 'evaluasi':
      return 'malam';
    case 'klip':
      return 'klip_scene';
    case 'biaya':
    case 'nilai-anak':
    case 'narasi':
      return 'narasi_musik';
    case 'pipeline':
      return (
        {
          rencana: 'rencana_rekam',
          direkam: 'malam',
          diedit: 'rencana_edit',
          siap_upload: 'publikasi',
          terjadwal: 'publikasi',
          tayang: 'sesudah_tayang',
        } as const
      )[status];
    default:
      return null;
  }
}
