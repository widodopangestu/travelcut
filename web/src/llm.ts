import type { ManualTask } from './api/types';

// Names of the AI tasks (llm.routing in config.yaml) for people.
export const taskLabel: Record<string, string> = {
  vision_keyframe: 'Membaca gambar keyframe',
  clip_summary: 'Ringkasan klip',
  shot_classify: 'Jenis shot',
  shot_match: 'Mencocokkan shot list',
  music_tagging: 'Label lagu',
  music_search: 'Saran lagu yang perlu dicari',
  story_plan: 'Rencana edit',
  shorts_plan: 'Rencana Shorts',
  shot_plan: 'Shot list',
  gap_report: 'Laporan kekurangan footage',
  youtube_metadata: 'Judul & deskripsi',
  thumbnail_text: 'Teks thumbnail',
};

// Tasks that send pictures: only a local vision model may do them.
export const imageTasks = new Set(['vision_keyframe']);

const knownTasks = Object.keys(taskLabel).sort((a, b) => b.length - a.length);

// "story_plan-shorts-1" -> "Rencana edit (shorts-1)".
export function manualTaskLabel(task: string): string {
  const base = knownTasks.find((t) => task === t || task.startsWith(`${t}-`));
  if (!base) {
    return task;
  }
  const scope = task.slice(base.length + 1);
  return scope ? `${taskLabel[base]} (${scope})` : (taskLabel[base] ?? task);
}

export type PremiumProvider = 'manual' | 'none';

export const premiumLabel: Record<PremiumProvider, string> = {
  manual: 'Claude, tempel manual (tanpa API key)',
  none: 'Model lokal saja (model cadangan)',
};

// Who does a task with these settings.
export function routeOwner(route: string, premium: string, fallback: string): string {
  if (route !== 'premium') {
    return route.startsWith('ollama:') ? `Lokal: ${route.slice('ollama:'.length)}` : route;
  }
  if (premium === 'manual') {
    return 'Claude (tempel manual)';
  }
  return `Lokal: ${fallback.startsWith('ollama:') ? fallback.slice('ollama:'.length) : fallback}`;
}

export const waitingTasks = (tasks: ManualTask[]) => tasks.filter((t) => t.status === 'menunggu');
