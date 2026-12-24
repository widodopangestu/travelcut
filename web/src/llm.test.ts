import { describe, expect, it } from 'vitest';
import { manualTaskLabel, routeOwner, waitingTasks } from './llm';
import { nextStep } from './nextStep';

describe('LLM helpers', () => {
  it('names paste-mode tasks, with the output they belong to', () => {
    expect(manualTaskLabel('story_plan')).toBe('Rencana edit');
    expect(manualTaskLabel('story_plan-shorts-1')).toBe('Rencana edit (shorts-1)');
    expect(manualTaskLabel('shorts_plan-shorts')).toBe('Rencana Shorts (shorts)');
    expect(manualTaskLabel('youtube_metadata-panduan_keluarga')).toBe('Judul & deskripsi (panduan_keluarga)');
    expect(manualTaskLabel('tugas_baru')).toBe('tugas_baru');
  });

  it('tells who does a task', () => {
    expect(routeOwner('ollama:qwen2.5:7b', 'manual', 'ollama:qwen2.5:14b')).toBe('Lokal: qwen2.5:7b');
    expect(routeOwner('premium', 'manual', 'ollama:qwen2.5:14b')).toBe('Claude (tempel manual)');
    expect(routeOwner('premium', 'none', 'ollama:qwen2.5:14b')).toBe('Lokal: qwen2.5:14b');
    expect(routeOwner('premium', 'none', 'lain')).toBe('Lokal: lain');
    expect(routeOwner('gpt', 'manual', 'x')).toBe('gpt');
  });

  it('picks the waiting tasks and puts them first in the next step', () => {
    const tasks = [
      { task: 'a', status: 'menunggu' as const, updated_at: '', prompt: '', problems: '' },
      { task: 'b', status: 'terjawab' as const, updated_at: '', prompt: '', problems: '' },
    ];
    expect(waitingTasks(tasks).map((t) => t.task)).toEqual(['a']);
    const step = nextStep({ status: 'diedit' }, [{ name: 'ingest', done: true }], undefined, undefined, 1);
    expect(step.text).toContain('menunggu jawaban Claude (1 tugas)');
    expect(step.run).toBeUndefined();
  });
});
