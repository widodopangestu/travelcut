import type { CostCategory, CostItem, KidRating } from './api/types';

// Same wording and order as the video card (src/core/Cards.cpp).
export const costCategories: { id: CostCategory; label: string }[] = [
  { id: 'transportasi', label: 'Transportasi' },
  { id: 'penginapan', label: 'Penginapan' },
  { id: 'tiket', label: 'Tiket masuk' },
  { id: 'makan', label: 'Makan' },
  { id: 'lainnya', label: 'Lain-lain' },
];

export function rupiah(amount: number): string {
  const sign = amount < 0 ? '-' : '';
  const digits = Math.round(Math.abs(amount))
    .toString()
    .replace(/\B(?=(\d{3})+(?!\d))/g, '.');
  return `${sign}Rp ${digits}`;
}

export function costTotals(items: CostItem[], people?: number) {
  const perCategory = costCategories
    .map((c) => ({ ...c, amount: items.filter((i) => i.category === c.id).reduce((s, i) => s + (i.amount || 0), 0) }))
    .filter((c) => c.amount !== 0);
  const total = perCategory.reduce((s, c) => s + c.amount, 0);
  return { perCategory, total, perPerson: people && people > 0 ? Math.round(total / people) : undefined };
}

export const scoreLabels: { key: keyof KidRating['scores']; label: string; hint: string }[] = [
  { key: 'fun', label: 'Seru', hint: '1 = membosankan, 5 = seru sekali' },
  { key: 'food', label: 'Makanan', hint: '1 = tidak enak, 5 = enak sekali' },
  { key: 'scenery', label: 'Pemandangan', hint: '1 = biasa, 5 = indah sekali' },
  { key: 'tiredness', label: 'Capek', hint: '1 = tidak capek, 5 = capek sekali (tidak masuk nilai rata-rata)' },
];

// Mean of fun, food and scenery, one decimal (tiredness is shown, not averaged).
export function kidScore(scores: KidRating['scores']): number {
  return Math.round(((scores.fun + scores.food + scores.scenery) / 3) * 10) / 10;
}

export const MAX_QUOTE = 160;
