import { describe, expect, it } from 'vitest';
import { estimateRemainingS, formatClock, formatDuration } from './useEta';

describe('remaining time', () => {
  const start = '2026-07-01T08:00:00Z';
  const at = (s: number) => Date.parse(start) + s * 1000;
  it('extrapolates from the speed so far', () => {
    expect(estimateRemainingS(start, 25, at(60))).toBeCloseTo(180);
  });
  it('waits for enough progress', () => {
    expect(estimateRemainingS(start, 1, at(60))).toBeNull();
    expect(estimateRemainingS(start, 50, at(2))).toBeNull();
    expect(estimateRemainingS(start, 100, at(60))).toBeNull();
    expect(estimateRemainingS(undefined, 50, at(60))).toBeNull();
    expect(estimateRemainingS('bukan tanggal', 50, at(60))).toBeNull();
  });
  it('formats durations in Indonesian', () => {
    expect(formatDuration(42)).toBe('42 detik');
    expect(formatDuration(300)).toBe('5 menit');
    expect(formatDuration(3600)).toBe('1 jam');
    expect(formatDuration(5400)).toBe('1 jam 30 menit');
    expect(formatDuration(-5)).toBe('0 detik');
    expect(formatClock(75.4)).toBe('1:15');
  });
});
