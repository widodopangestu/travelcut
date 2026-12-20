import type { NarrationSlot, NoiseFilter } from './api/types';

// Same limit as kNarrationMaxSeconds on the server.
export const MAX_NARRATION_S = 180;

export const slotOptions: { value: NarrationSlot; label: string }[] = [
  { value: 'intro', label: 'Intro (sesudah hook)' },
  { value: 'rekap_biaya', label: 'Rekap biaya' },
  { value: 'penutup', label: 'Penutup' },
  { value: 'lainnya', label: 'Lainnya' },
];

export const filterOptions: { value: NoiseFilter; label: string }[] = [
  { value: 'afftdn', label: 'afftdn (bawaan)' },
  { value: 'arnndn', label: 'arnndn (RNNoise)' },
  { value: 'tanpa', label: 'Tanpa peredam' },
];

// "audio/webm;codecs=opus" -> "webm"; Safari records "audio/mp4" -> "m4a".
export function recordingExtension(mime: string): string {
  const type = mime.split(';')[0]?.trim().toLowerCase() ?? '';
  if (type.endsWith('/mp4') || type.endsWith('/aac') || type.endsWith('/x-m4a')) {
    return 'm4a';
  }
  if (type.endsWith('/ogg')) {
    return 'ogg';
  }
  if (type.endsWith('/wav') || type.endsWith('/wave') || type.endsWith('/x-wav')) {
    return 'wav';
  }
  return 'webm';
}

// 75.4 -> "1:15"; 6 -> "0:06".
export function formatDuration(seconds: number): string {
  const s = Math.max(0, Math.round(seconds));
  return `${Math.floor(s / 60)}:${String(s % 60).padStart(2, '0')}`;
}

// A font file the server will take: .ttf or .otf, no folder.
export function fontFileOk(name: string): boolean {
  return /^[^/\\]+\.(ttf|otf)$/i.test(name) && !name.startsWith('.');
}
