import { describe, expect, it } from 'vitest';
import { todayLocal } from './api/queries';
import {
  addDays,
  dayLabel,
  daysBetween,
  eventsOn,
  hoursText,
  monthTitle,
  monthWeeks,
  shiftMonth,
  stepForPage,
} from './calendar';
import { calendarData } from './test/data';

describe('calendar helpers', () => {
  it('lays a month out in Monday-first weeks', () => {
    const weeks = monthWeeks('2026-12');
    expect(weeks).toHaveLength(5);
    expect(weeks[0]).toEqual([null, '2026-12-01', '2026-12-02', '2026-12-03', '2026-12-04', '2026-12-05', '2026-12-06']);
    expect(weeks[4]?.slice(0, 4)).toEqual(['2026-12-28', '2026-12-29', '2026-12-30', '2026-12-31']);
    expect(weeks[4]?.[4]).toBeNull();
    // February 2027 starts on a Monday: no empty cells in front.
    expect(monthWeeks('2027-02')[0]?.[0]).toBe('2027-02-01');
  });

  it('moves between months and days', () => {
    expect(shiftMonth('2026-12', 1)).toBe('2027-01');
    expect(shiftMonth('2026-01', -1)).toBe('2025-12');
    expect(monthTitle('2027-01')).toBe('Januari 2027');
    expect(addDays('2026-12-30', 3)).toBe('2027-01-02');
    expect(daysBetween('2026-12-14', '2026-12-19')).toBe(5);
    expect(dayLabel('2026-12-19')).toBe('Sabtu, 19 Des');
    expect(dayLabel('2026-12-19', true)).toBe('Sabtu, 19 Desember 2026');
    expect(todayLocal(new Date(2026, 6, 4, 23, 30))).toBe('2026-07-04');
  });

  it('finds the events of a day, trips over several days', () => {
    const { events } = calendarData();
    expect(eventsOn('2026-11-30', events).map((e) => e.kind)).toEqual(['trip']);
    expect(eventsOn('2026-12-05', events).map((e) => e.kind)).toEqual(['tayang']);
    expect(eventsOn('2026-12-06', events)).toEqual([]);
  });

  it('writes work time and picks the step of a page', () => {
    expect(hoursText(45)).toBe('45 menit');
    expect(hoursText(210)).toBe('3,5 jam');
    expect(stepForPage('klip', 'diedit')).toBe('klip_scene');
    expect(stepForPage('rencana', 'tayang')).toBe('rencana_rekam');
    expect(stepForPage('biaya', 'rencana')).toBe('narasi_musik');
    expect(stepForPage('evaluasi', 'direkam')).toBe('malam');
    expect(stepForPage('pipeline', 'diedit')).toBe('rencana_edit');
    expect(stepForPage('pipeline', 'terjadwal')).toBe('publikasi');
    expect(stepForPage('pipeline', 'tayang')).toBe('sesudah_tayang');
    expect(stepForPage('pengaturan', 'rencana')).toBeNull();
  });
});
