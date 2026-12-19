import { describe, expect, it } from 'vitest';
import {
  creditTemplate,
  durationText,
  emptyFilter,
  filterTracks,
  licenseState,
  moodLabel,
  musicFileUrl,
  vocalText,
  waveformBars,
} from './music';
import { musicTrack as track } from './test/data';

describe('Bank Musik helpers', () => {
  it('writes durations as minutes and seconds', () => {
    expect(durationText(125)).toBe('2:05');
    expect(durationText(59.6)).toBe('1:00');
    expect(durationText(0)).toBe('–');
    expect(durationText(undefined)).toBe('–');
    expect(durationText(Number.NaN)).toBe('–');
  });

  it('tells the license state', () => {
    expect(licenseState(track())).toBe('siap');
    expect(licenseState(track({ usable: false, license_missing: ['file bukti'] }))).toBe('belum');
    expect(licenseState(track({ license_warnings: ['NC'] }))).toBe('peringatan');
  });

  it('names moods and vocals', () => {
    const moods = [{ id: 'pantai_ceria', label: 'Pantai ceria' }];
    expect(moodLabel(moods, 'pantai_ceria')).toBe('Pantai ceria');
    expect(moodLabel(moods, 'lain')).toBe('lain');
    expect(vocalText(track({ vocal: true }))).toBe('Ada vokal');
    expect(vocalText(track({ vocal: false }))).toBe('Instrumental');
    expect(vocalText(track())).toBe('–');
    expect(vocalText(track({ analysis: { vocal_score: 0.6 } }))).toBe('Mungkin ada vokal');
    expect(vocalText(track({ analysis: { vocal_score: 0.1 } }))).toBe('Mungkin instrumental');
  });

  it('filters by text, mood, tempo and license', () => {
    const tracks = [
      track(),
      track({ id: 'pad', title: 'Pad Tenang', moods: ['gunung_tenang'], bpm: null, usable: false }),
      track({ id: 'cepat', title: 'Cepat', moods: ['energik', 'pantai_ceria'], bpm: 140, license_warnings: ['ND'] }),
    ];
    const ids = (f: Partial<typeof emptyFilter>) => filterTracks(tracks, { ...emptyFilter, ...f }).map((t) => t.id);
    expect(ids({})).toEqual(['ombak-pagi', 'pad', 'cepat']);
    expect(ids({ text: 'tenang' })).toEqual(['pad']);
    expect(ids({ text: 'ARTIS' })).toEqual(['ombak-pagi', 'pad', 'cepat']);
    expect(ids({ mood: 'pantai_ceria' })).toEqual(['ombak-pagi', 'cepat']);
    expect(ids({ bpmMin: '130' })).toEqual(['cepat']);
    expect(ids({ bpmMax: '125' })).toEqual(['ombak-pagi']);
    expect(ids({ bpmMin: '100', bpmMax: '150' })).toEqual(['ombak-pagi', 'cepat']);
    expect(ids({ license: 'belum' })).toEqual(['pad']);
    expect(ids({ license: 'peringatan' })).toEqual(['cepat']);
    expect(ids({ license: 'siap' })).toEqual(['ombak-pagi']);
  });

  it('builds a credit line from what is known', () => {
    expect(creditTemplate(track(), 'Pixabay')).toBe(
      '"Ombak Pagi" oleh Artis Contoh (Pixabay, Pixabay Content License) https://contoh.example/ombak',
    );
    expect(creditTemplate(track({ title: ' ', artist: '', license: '', source_url: '' }), '')).toBe('"ombak-pagi"');
  });

  it('scales the waveform and builds the media address', () => {
    expect(waveformBars([], 100, 10)).toEqual([]);
    const bars = waveformBars([0, 0.5, 2, -1], 100, 10);
    expect(bars.map((b) => b.x)).toEqual([0, 25, 50, 75]);
    expect(bars.map((b) => b.height)).toEqual([1, 5, 10, 1]);
    expect(musicFileUrl('lagu satu.mp3')).toBe('/media/_musik/lagu%20satu.mp3');
  });
});
