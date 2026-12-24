import { act, renderHook } from '@testing-library/react';
import { describe, expect, it } from 'vitest';
import { applyPreferences, loadPreferences, usePreferencesState } from './usePreferences';

describe('preferences', () => {
  it('loads defaults and stored values', () => {
    expect(loadPreferences({ getItem: () => null })).toEqual({
      theme: 'sistem',
      textSize: 'normal',
      tourDone: false,
      trackWork: true,
      reminders: false,
    });
    expect(loadPreferences({ getItem: () => '{"theme":"gelap"}' }).theme).toBe('gelap');
    expect(loadPreferences({ getItem: () => '{rusak' }).theme).toBe('sistem');
  });

  it('applies theme and text size to the page', () => {
    const root = document.createElement('html');
    applyPreferences({ theme: 'gelap', textSize: 'besar', tourDone: true, trackWork: true, reminders: false }, root, false);
    expect(root.classList.contains('dark')).toBe(true);
    expect(root.style.fontSize).toBe('112.5%');
    applyPreferences({ theme: 'sistem', textSize: 'normal', tourDone: true, trackWork: true, reminders: false }, root, true);
    expect(root.classList.contains('dark')).toBe(true);
    applyPreferences({ theme: 'terang', textSize: 'sangat_besar', tourDone: true, trackWork: true, reminders: false }, root, true);
    expect(root.classList.contains('dark')).toBe(false);
    expect(root.style.fontSize).toBe('125%');
  });

  it('remembers changes', () => {
    const { result } = renderHook(() => usePreferencesState());
    act(() => result.current.update({ theme: 'gelap', tourDone: true }));
    expect(result.current.theme).toBe('gelap');
    expect(JSON.parse(localStorage.getItem('travelcut.preferences') ?? '{}')).toMatchObject({ theme: 'gelap', tourDone: true });
    expect(document.documentElement.classList.contains('dark')).toBe(true);
  });
});
