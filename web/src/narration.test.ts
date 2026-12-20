import { describe, expect, it } from 'vitest';
import { fontFileOk, formatDuration, recordingExtension } from './narration';

describe('narration helpers', () => {
  it('names the recording after what the browser made', () => {
    expect(recordingExtension('audio/webm;codecs=opus')).toBe('webm');
    expect(recordingExtension('audio/mp4')).toBe('m4a');
    expect(recordingExtension('audio/ogg; codecs=opus')).toBe('ogg');
    expect(recordingExtension('audio/wav')).toBe('wav');
    expect(recordingExtension('')).toBe('webm');
  });

  it('shows durations as minutes and seconds', () => {
    expect(formatDuration(6)).toBe('0:06');
    expect(formatDuration(75.4)).toBe('1:15');
    expect(formatDuration(-1)).toBe('0:00');
  });

  it('accepts only plain font file names', () => {
    expect(fontFileOk('Nunito-Black.ttf')).toBe(true);
    expect(fontFileOk('Font.OTF')).toBe(true);
    expect(fontFileOk('../x.ttf')).toBe(false);
    expect(fontFileOk('font.woff2')).toBe(false);
    expect(fontFileOk('.hidden.ttf')).toBe(false);
  });
});
