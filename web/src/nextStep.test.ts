import { describe, expect, it } from 'vitest';
import { nextStep } from './nextStep';
import { allStages, job } from './test/data';

describe('next step', () => {
  it('starts new projects with the whole pipeline', () => {
    const s = nextStep({ status: 'rencana' }, allStages([]));
    expect(s.text).toMatch(/mengimpor footage/);
    expect(s.run).toEqual({ stage: 'semua', label: 'Proses semua tahap' });
    expect(s.runOnly?.stage).toBe('ingest');
  });
  it('suggests a shot list before the trip', () => {
    const s = nextStep({ status: 'rencana', id: 'p' }, allStages([]), undefined, { has_shotlist: false });
    expect(s.link).toEqual({ to: '/proyek/p/rencana', label: 'Buat shot list' });
    expect(s.text).toMatch(/mengimpor footage.*Belum berangkat\?/);
    expect(s.run?.stage).toBe('semua');
    expect(s.runOnly?.stage).toBe('ingest');
    expect(nextStep({ status: 'rencana', id: 'p' }, allStages([]), undefined, { has_shotlist: true }).link).toBeUndefined();
    expect(nextStep({ status: 'direkam', id: 'p' }, allStages([]), undefined, { has_shotlist: false }).link).toBeUndefined();
  });

  it('continues at the first unfinished stage', () => {
    const s = nextStep({ status: 'rencana' }, allStages(['ingest', 'transcribe']));
    expect(s.text).toMatch(/Berikutnya: Analisis/);
    expect(s.run?.label).toBe('Lanjutkan semua tahap');
    expect(s.runOnly?.stage).toBe('analyze');
  });
  it('describes a running or queued job', () => {
    expect(nextStep({ status: 'rencana' }, [], job()).text).toMatch(/Sedang diproses: Transkripsi \(40%\)/);
    expect(nextStep({ status: 'rencana' }, [], job({ status: 'antri', percent: 0 })).text).toMatch(/Menunggu giliran/);
  });
  it('follows the project status when everything is done', () => {
    const done = allStages(['ingest', 'transcribe', 'analyze', 'plan', 'music', 'render', 'thumbnail', 'metadata', 'check']);
    expect(nextStep({ status: 'diedit' }, done).text).toMatch(/Siap upload/);
    expect(nextStep({ status: 'siap_upload' }, done).text).toMatch(/Terjadwal/);
    expect(nextStep({ status: 'terjadwal' }, done).text).toMatch(/Tayang/);
    expect(nextStep({ status: 'tayang' }, done).text).toMatch(/travelcut clean/);
    expect(nextStep({ status: 'rencana' }, undefined).text).toMatch(/Pipeline/);
  });
});
