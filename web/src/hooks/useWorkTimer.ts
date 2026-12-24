import { useEffect, useRef } from 'react';
import { api } from '../api/client';
import { todayLocal } from '../api/queries';
import { usePreferences } from './usePreferences';

// The user counts as working while the page is visible and they touched it in the last 2 minutes,
// or while a video plays (watching a preview is work too).
export const IDLE_AFTER_MS = 120_000;
export const FLUSH_EVERY_S = 60;
const MAX_REPORT_S = 300; // the server refuses longer reports

export interface ActivityProbe {
  visible: () => boolean;
  playing: () => boolean;
}

const browserProbe: ActivityProbe = {
  visible: () => document.visibilityState === 'visible',
  playing: () => Array.from(document.querySelectorAll('video')).some((v) => !v.paused && !v.ended),
};

export function sendActiveTime(project: string, step: string, seconds: number, keepalive = false) {
  const body = { step, seconds: Math.min(MAX_REPORT_S, Math.round(seconds)), source: 'otomatis' as const };
  // Lost reports only lose a minute; never bother the user with it.
  return api
    .POST('/api/projects/{id}/worklog', { params: { path: { id: project }, query: { today: todayLocal() } }, body, keepalive })
    .catch(() => undefined);
}

// Records active minutes of a project page under its workflow step (Pengaturan can turn it off).
export function useWorkTimer(project: string, step: string | null, probe: ActivityProbe = browserProbe) {
  const { trackWork } = usePreferences();
  const pending = useRef(0);
  const lastInput = useRef(0); // set when the timer starts

  useEffect(() => {
    if (!trackWork || !step || !project) {
      return;
    }
    const flush = (keepalive = false) => {
      if (pending.current >= 5) {
        void sendActiveTime(project, step, pending.current, keepalive);
      }
      pending.current = 0;
    };
    const touched = () => {
      lastInput.current = Date.now();
    };
    const tick = window.setInterval(() => {
      const active = probe.visible() && (Date.now() - lastInput.current < IDLE_AFTER_MS || probe.playing());
      if (active) {
        pending.current += 1;
      }
      if (pending.current >= FLUSH_EVERY_S) {
        flush();
      }
    }, 1000);
    const hidden = () => {
      if (!probe.visible()) {
        flush(true);
      }
    };
    const leave = () => flush(true);
    const events = ['pointerdown', 'keydown', 'scroll', 'touchstart', 'wheel'] as const;
    events.forEach((e) => window.addEventListener(e, touched, { passive: true }));
    document.addEventListener('visibilitychange', hidden);
    window.addEventListener('pagehide', leave);
    lastInput.current = Date.now();
    return () => {
      window.clearInterval(tick);
      events.forEach((e) => window.removeEventListener(e, touched));
      document.removeEventListener('visibilitychange', hidden);
      window.removeEventListener('pagehide', leave);
      flush(true);
    };
  }, [project, step, trackWork, probe]);
}
