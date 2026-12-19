import { screen, waitFor, within } from '@testing-library/react';
import userEvent from '@testing-library/user-event';
import { beforeEach, describe, expect, it } from 'vitest';
import { allStages, gapReport, job, project, shotItem, shotList } from '../test/data';
import { fakeServer, FakeSocket, reply } from '../test/fakeServer';
import { renderApp } from '../test/render';

const detail = (shots: object, done = ['ingest', 'transcribe', 'analyze'], over: object = {}) => ({
  project: project(),
  stages: allStages(done),
  renders: [],
  shots,
  ...over,
});

describe('Evaluasi footage', () => {
  beforeEach(() => FakeSocket.reset());

  it('asks for a shot list first', async () => {
    fakeServer({ 'GET /api/projects/pantai-juli': detail({ has_brief: false, has_shotlist: false }) });
    renderApp('/proyek/pantai-juli/evaluasi');
    expect(await screen.findByText('Belum ada shot list')).toBeInTheDocument();
    expect(screen.getByRole('link', { name: 'Buat di Rencana Rekam' })).toHaveAttribute('href', '/proyek/pantai-juli/rencana');
  });

  it('waits for the analysis, then runs the evaluation', async () => {
    const server = fakeServer({
      'GET /api/projects/pantai-juli': detail({ has_brief: true, has_shotlist: true }, ['ingest']),
      'GET /api/projects/pantai-juli/shotlist': { shotlist: shotList(), brief_changed: false },
      'POST /api/projects/pantai-juli/gap-report': reply(202, job({ stage: 'evaluasi', status: 'antri' })),
    });
    renderApp('/proyek/pantai-juli/evaluasi');
    expect(await screen.findByRole('note')).toHaveTextContent('Footage belum dianalisis');
    expect(screen.getByRole('button', { name: 'Evaluasi footage' })).toBeDisabled();
    expect(screen.getByText('Belum ada laporan')).toBeInTheDocument();
    expect(server.find('GET', '/api/projects/pantai-juli/gap-report')).toHaveLength(0); // no expected 404
  });

  it('shows the report: suggestions first, then what to retake', async () => {
    const server = fakeServer({
      'GET /api/projects/pantai-juli': detail({ has_brief: true, has_shotlist: true, gap_report_at: '2026-07-10T20:00:00Z' }),
      'GET /api/projects/pantai-juli/shotlist': {
        shotlist: shotList({
          items: [
            shotItem({ status: 'sudah', match_reason: 'IMG_0001.MOV 0:00–0:10' }),
            shotItem({ id: 'h1-detail', category: 'detail', priority: 'bagus', description: 'Kerang di pasir' }),
            shotItem({ id: 'h2-kesan_keluarga', day: 2, category: 'penutup', description: 'Kesan keluarga' }),
          ],
        }),
        brief_changed: false,
      },
      'GET /api/projects/pantai-juli/gap-report': { report: gapReport({ checked_not_found: ['tidak-ada'] }), markdown: '# x' },
      'POST /api/projects/pantai-juli/gap-report': reply(409, { error: { code: 'conflict', message: 'Proyek ini sedang diproses.' } }),
    });
    renderApp('/proyek/pantai-juli/evaluasi');
    const suggestions = await screen.findByRole('region', { name: 'Saran' });
    expect(within(suggestions).getByRole('heading')).toHaveTextContent('Saran untuk hari ke-2');
    expect(within(suggestions).getAllByRole('listitem')).toHaveLength(2);
    expect(screen.getByRole('region', { name: 'Ringkasan' })).toHaveTextContent('footage hari ke-1');
    const retake = screen.getByRole('region', { name: 'Perlu diulang' });
    expect(retake).toHaveTextContent('Kerang di pasir · hari ke-1 · Detail / B-roll');
    expect(retake).toHaveTextContent('goyang berat');
    expect(screen.getByRole('region', { name: 'Sudah ada' })).toHaveTextContent('IMG_0001.MOV 0:00–0:10');
    expect(screen.getByRole('region', { name: 'Dicentang di lokasi, belum ditemukan' })).toHaveTextContent('tidak-ada');
    expect(screen.getByRole('region', { name: 'Untuk hari berikutnya' })).toHaveTextContent('Kesan keluarga');
    expect(screen.queryByRole('region', { name: 'Belum ada' })).not.toBeInTheDocument();
    const balance = screen.getByRole('region', { name: 'Keseimbangan jenis shot' });
    expect(balance).toHaveTextContent('Shot reaksi baru 0%');
    expect(within(balance).getByRole('table')).toHaveTextContent('Establishing110 dtk (100%)');

    await userEvent.click(screen.getByLabelText(/Tanpa AI/));
    await userEvent.click(screen.getByRole('button', { name: 'Evaluasi ulang' }));
    await waitFor(() => expect(server.find('POST', '/api/projects/pantai-juli/gap-report')[0]?.body).toEqual({ no_ai: true }));
    expect(await screen.findByText('Proyek ini sedang diproses.')).toBeInTheDocument();
  });

  it('follows a running evaluation', async () => {
    fakeServer({
      'GET /api/projects/pantai-juli': detail({ has_brief: true, has_shotlist: true }, undefined, {
        active_job: job({ stage: 'evaluasi', current_stage: 'evaluasi', message: 'Mencocokkan footage' }),
      }),
      'GET /api/projects/pantai-juli/shotlist': { shotlist: shotList(), brief_changed: false },
    });
    renderApp('/proyek/pantai-juli/evaluasi');
    expect(await screen.findByRole('region', { name: 'Pekerjaan berjalan' })).toHaveTextContent('Evaluasi footage');
    expect(screen.getByRole('button', { name: 'Evaluasi footage' })).toBeDisabled();
  });
});
