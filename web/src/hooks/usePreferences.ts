import { createContext, useCallback, useContext, useEffect, useMemo, useState } from 'react';

export type ThemeChoice = 'sistem' | 'terang' | 'gelap';
export type TextSize = 'normal' | 'besar' | 'sangat_besar';

export interface Preferences {
  theme: ThemeChoice;
  textSize: TextSize;
  tourDone: boolean;
  trackWork: boolean; // count active minutes per workflow step (stays on this computer's server)
  reminders: boolean; // gentle notifications from the calendar (opt-in)
}

const STORAGE_KEY = 'travelcut.preferences';
const defaults: Preferences = { theme: 'sistem', textSize: 'normal', tourDone: false, trackWork: true, reminders: false };

export function loadPreferences(storage: Pick<Storage, 'getItem'> = localStorage): Preferences {
  try {
    const raw = storage.getItem(STORAGE_KEY);
    return raw ? { ...defaults, ...(JSON.parse(raw) as Partial<Preferences>) } : defaults;
  } catch {
    return defaults;
  }
}

const textScale: Record<TextSize, string> = { normal: '100%', besar: '112.5%', sangat_besar: '125%' };

export function applyPreferences(p: Preferences, root: HTMLElement = document.documentElement, dark?: boolean) {
  const systemDark = dark ?? window.matchMedia?.('(prefers-color-scheme: dark)').matches ?? false;
  const isDark = p.theme === 'gelap' || (p.theme === 'sistem' && systemDark);
  root.classList.toggle('dark', isDark);
  root.style.fontSize = textScale[p.textSize];
}

export interface PreferencesValue extends Preferences {
  update: (change: Partial<Preferences>) => void;
}

export const PreferencesContext = createContext<PreferencesValue>({ ...defaults, update: () => {} });

export function usePreferencesState(): PreferencesValue {
  const [prefs, setPrefs] = useState<Preferences>(() => loadPreferences());
  useEffect(() => {
    applyPreferences(prefs);
    localStorage.setItem(STORAGE_KEY, JSON.stringify(prefs));
    const media = window.matchMedia?.('(prefers-color-scheme: dark)');
    const onChange = () => applyPreferences(prefs);
    media?.addEventListener?.('change', onChange);
    return () => media?.removeEventListener?.('change', onChange);
  }, [prefs]);
  const update = useCallback((change: Partial<Preferences>) => setPrefs((p) => ({ ...p, ...change })), []);
  return useMemo(() => ({ ...prefs, update }), [prefs, update]);
}

export const usePreferences = () => useContext(PreferencesContext);
