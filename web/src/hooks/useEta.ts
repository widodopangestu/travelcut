// Remaining time from the progress so far: elapsed × (100 − p) / p, once there is enough
// progress for a sensible guess.
export function estimateRemainingS(startedAt: string | undefined, percent: number, nowMs = Date.now()): number | null {
  if (!startedAt || percent < 3 || percent >= 100) {
    return null;
  }
  const started = Date.parse(startedAt);
  if (Number.isNaN(started)) {
    return null;
  }
  const elapsed = (nowMs - started) / 1000;
  if (elapsed < 5) {
    return null;
  }
  return (elapsed * (100 - percent)) / percent;
}

export function formatDuration(seconds: number): string {
  const s = Math.max(0, Math.round(seconds));
  if (s < 60) {
    return `${s} detik`;
  }
  const m = Math.round(s / 60);
  if (m < 60) {
    return `${m} menit`;
  }
  const h = Math.floor(m / 60);
  const rest = m % 60;
  return rest === 0 ? `${h} jam` : `${h} jam ${rest} menit`;
}

export function formatClock(seconds: number): string {
  const s = Math.max(0, Math.floor(seconds));
  const m = Math.floor(s / 60);
  return `${m}:${String(s % 60).padStart(2, '0')}`;
}
