import { describe, expect, it } from 'vitest';
import { costTotals, kidScore, rupiah } from './trip';

describe('trip helpers', () => {
  it('formats rupiah like the video card', () => {
    expect(rupiah(0)).toBe('Rp 0');
    expect(rupiah(1250000)).toBe('Rp 1.250.000');
    expect(rupiah(-5000)).toBe('-Rp 5.000');
  });

  it('sums costs per category in the card order', () => {
    const t = costTotals(
      [
        { category: 'makan', description: 'Makan', amount: 150000 },
        { category: 'transportasi', description: 'Bensin', amount: 300000 },
        { category: 'makan', description: 'Kelapa', amount: 50000 },
      ],
      4,
    );
    expect(t.perCategory.map((c) => c.label)).toEqual(['Transportasi', 'Makan']);
    expect(t.total).toBe(500000);
    expect(t.perPerson).toBe(125000);
    expect(costTotals([], 0).perPerson).toBeUndefined();
  });

  it('averages fun, food and scenery only', () => {
    expect(kidScore({ fun: 5, food: 4, scenery: 5, tiredness: 1 })).toBe(4.7);
  });
});
