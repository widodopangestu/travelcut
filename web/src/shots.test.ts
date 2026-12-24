import { dayDate, itemsByDay, longDate, progressOf, removable, tripDayOn } from './shots';
import { shotItem } from './test/data';

describe('shot helpers', () => {
  it('turns trip days into dates and back', () => {
    const brief = { start_date: '2026-07-10', days: 3 };
    expect(dayDate(brief, 1)).toBe('2026-07-10');
    expect(dayDate(brief, 3)).toBe('2026-07-12');
    expect(dayDate(null, 1)).toBe('');
    expect(dayDate({ start_date: 'kemarin' }, 1)).toBe('');
    expect(tripDayOn(brief, new Date(2026, 6, 11, 23, 30))).toBe(2);
    expect(tripDayOn(brief, new Date(2026, 6, 1))).toBe(1); // before the trip
    expect(tripDayOn(brief, new Date(2026, 7, 1))).toBe(3); // after the trip
    expect(tripDayOn(null, new Date())).toBe(1);
    expect(tripDayOn({ start_date: 'x', days: 2 }, new Date())).toBe(1);
    expect(longDate('2026-07-10')).toMatch(/Jumat.*10 Juli/);
    expect(longDate('')).toBe('');
  });

  it('groups by day, counts progress and protects required template items', () => {
    const items = [shotItem({ id: 'b', day: 2 }), shotItem({ id: 'a', checked: true }), shotItem({ id: 'c', priority: 'bagus' })];
    expect([...itemsByDay(items).keys()]).toEqual([1, 2]);
    expect(progressOf(items)).toEqual({ checked: 1, total: 3, requiredChecked: 1, requiredTotal: 2 });
    expect(removable(shotItem())).toBe(false);
    expect(removable(shotItem({ template_item: undefined }))).toBe(true);
    expect(removable(shotItem({ priority: 'bagus' }))).toBe(true);
  });
});
