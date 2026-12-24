import { mediaUrl } from './api/client';
import type { MusicMood, MusicTrack } from './api/types';

// Pure helpers of the Bank Musik page (tested in music.test.ts).

export const MUSIC_FOLDER = '_musik'; // "/media/_musik/<file>" on the server

export const musicFileUrl = (file: string) => mediaUrl(MUSIC_FOLDER, file);

export function durationText(seconds: number | undefined): string {
  if (seconds === undefined || !Number.isFinite(seconds) || seconds <= 0) {
    return '–';
  }
  const whole = Math.round(seconds);
  return `${Math.floor(whole / 60)}:${String(whole % 60).padStart(2, '0')}`;
}

export type LicenseState = 'siap' | 'belum' | 'peringatan';

export function licenseState(track: MusicTrack): LicenseState {
  if (!track.usable) {
    return 'belum';
  }
  return track.license_warnings.length > 0 ? 'peringatan' : 'siap';
}

export const licenseStateLabel: Record<LicenseState, string> = {
  siap: 'Siap dipakai',
  belum: 'Belum lengkap',
  peringatan: 'Ada peringatan',
};

export function moodLabel(moods: MusicMood[], id: string): string {
  return moods.find((m) => m.id === id)?.label ?? id;
}

export function vocalText(track: MusicTrack): string {
  if (track.vocal !== undefined) {
    return track.vocal ? 'Ada vokal' : 'Instrumental';
  }
  const score = track.analysis?.vocal_score;
  if (score === undefined) {
    return '–';
  }
  return score >= 0.3 ? 'Mungkin ada vokal' : 'Mungkin instrumental';
}

export interface TrackFilter {
  text: string;
  mood: string; // '' = all
  bpmMin: string;
  bpmMax: string;
  license: '' | LicenseState;
}

export const emptyFilter: TrackFilter = { text: '', mood: '', bpmMin: '', bpmMax: '', license: '' };

export function filterTracks(tracks: MusicTrack[], f: TrackFilter): MusicTrack[] {
  const text = f.text.trim().toLowerCase();
  const min = f.bpmMin === '' ? undefined : Number(f.bpmMin);
  const max = f.bpmMax === '' ? undefined : Number(f.bpmMax);
  return tracks.filter((t) => {
    if (text && !`${t.title ?? ''} ${t.artist ?? ''} ${t.id}`.toLowerCase().includes(text)) {
      return false;
    }
    if (f.mood && !t.moods.includes(f.mood)) {
      return false;
    }
    if (min !== undefined || max !== undefined) {
      const bpm = t.bpm ?? undefined;
      if (bpm === undefined || bpm === null) {
        return false;
      }
      if ((min !== undefined && bpm < min) || (max !== undefined && bpm > max)) {
        return false;
      }
    }
    return !(f.license && licenseState(t) !== f.license);
  });
}

// A credit line the user can start from; they check it against the source's own wording.
export function creditTemplate(track: MusicTrack, sourceLabel: string): string {
  const title = track.title?.trim() || track.id;
  const parts = [`"${title}"`];
  if (track.artist?.trim()) {
    parts.push(`oleh ${track.artist.trim()}`);
  }
  let line = parts.join(' ');
  const extra = [sourceLabel, track.license?.trim()].filter(Boolean).join(', ');
  if (extra) {
    line += ` (${extra})`;
  }
  if (track.source_url?.trim()) {
    line += ` ${track.source_url.trim()}`;
  }
  return line;
}

// Common license names for the source; the user may write any other text.
export const licenseExamples: Record<string, string[]> = {
  youtube_audio_library: ['YouTube Audio Library', 'CC BY 4.0'],
  ncs: ['NCS (NoCopyrightSounds)'],
  pixabay: ['Pixabay Content License'],
  fma: ['CC BY 4.0', 'CC BY-SA 4.0', 'CC0 1.0', 'CC BY-NC 4.0'],
  incompetech: ['CC BY 4.0'],
  lainnya: ['CC BY 4.0', 'CC0 1.0', 'Royalty free'],
};

export interface WaveformPoint {
  x: number;
  height: number;
}

// Bars of the waveform in a box `width` x `height` (centred vertically).
export function waveformBars(peaks: number[], width: number, height: number): WaveformPoint[] {
  if (peaks.length === 0) {
    return [];
  }
  const step = width / peaks.length;
  return peaks.map((p, i) => ({ x: i * step, height: Math.max(1, Math.min(1, Math.max(0, p)) * height) }));
}
