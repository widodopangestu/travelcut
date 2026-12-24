import { act, screen, waitFor, within } from '@testing-library/react';
import userEvent from '@testing-library/user-event';
import { beforeEach, describe, expect, it } from 'vitest';
import { allStages, job, project } from '../test/data';
import { fakeServer, FakeSocket, reply } from '../test/fakeServer';
import { renderApp } from '../test/render';

const detail = (over: object = {}) => ({ project: project(), stages: allStages(['ingest']), renders: [], ...over });

describe('Pipeline', () => {
  beforeEach(() => FakeSocket.reset());

  it('lists stages and runs or repeats one', async () => {
    const server = fakeServer({
      'GET /api/projects/pantai-juli': detail(),
      'GET /api/projects/pantai-juli/log': { lines: [] },
      'GET /api/jobs': { jobs: [job({ status: 'gagal', message: 'Model whisper tidak ada.', finished_at: '2026-07-01T09:00:00Z' })] },
      'POST /api/projects/pantai-juli/stages/ingest/run': reply(202, job({ status: 'antri' })),
      'POST /api/projects/pantai-juli/stages/analyze/run': reply(409, { error: { code: 'conflict', message: 'Proyek ini sedang diproses.' } }),
    });
    renderApp('/proyek/pantai-juli');
    const stages = await screen.findByRole('region', { name: 'Tahap pipeline' });
    const items = within(stages).getAllByRole('listitem');
    expect(items).toHaveLength(9);
    expect(within(items[0] as HTMLElement).getByText('(selesai)')).toBeInTheDocument();
    await userEvent.click(within(items[0] as HTMLElement).getByRole('button', { name: 'Ulangi' }));
    await waitFor(() => expect(server.find('POST', '/api/projects/pantai-juli/stages/ingest/run')[0]?.body).toEqual({ rerun: true, preview: false }));
    await userEvent.click(within(items[2] as HTMLElement).getByRole('button', { name: 'Jalankan' }));
    expect(await within(items[2] as HTMLElement).findByRole('alert')).toHaveTextContent('sedang diproses');
    expect(await screen.findByText('Model whisper tidak ada.')).toBeInTheDocument();
    expect(screen.getByText(/Belum ada log/)).toBeInTheDocument();
  });

  it('follows a running job live and cancels it', async () => {
    const server = fakeServer({
      'GET /api/projects/pantai-juli': detail({ active_job: job() }),
      'GET /api/projects/pantai-juli/log': { lines: ['[info] Tahap transcribe dimulai.'] },
      'GET /api/jobs': { jobs: [] },
      'POST /api/jobs/job-1/cancel': job({ message: 'Membatalkan…' }),
    });
    renderApp('/proyek/pantai-juli');
    const box = await screen.findByRole('region', { name: 'Pekerjaan berjalan' });
    expect(within(box).getByText(/Sedang diproses: Transkripsi/)).toBeInTheDocument();
    expect(within(box).getByRole('progressbar')).toHaveAttribute('aria-valuenow', '40');
    expect(within(box).getByText(/Perkiraan sisa/)).toBeInTheDocument();
    expect(await screen.findByText(/Tahap transcribe dimulai/)).toBeInTheDocument();
    // All run buttons wait while a job runs.
    for (const b of within(screen.getByRole('region', { name: 'Tahap pipeline' })).getAllByRole('button', { name: /Jalankan|Ulangi/ })) {
      expect(b).toBeDisabled();
    }

    const socket = FakeSocket.latest();
    act(() => socket?.open());
    act(() => socket?.send({ type: 'progress', project: 'pantai-juli', job_id: 'job-1', stage: 'analyze', percent: 72, message: 'Analisis 2/3' }));
    expect(within(box).getByText(/Sedang diproses: Analisis/)).toBeInTheDocument();
    expect(within(box).getByText('Analisis 2/3')).toBeInTheDocument();
    expect(screen.getByRole('region', { name: 'Langkah berikutnya' })).toHaveTextContent('Analisis (72%)');

    await userEvent.click(within(box).getByRole('button', { name: 'Batalkan' }));
    await waitFor(() => expect(server.find('POST', '/api/jobs/job-1/cancel')).toHaveLength(1));
  });

  it('changes the status and shows why it was refused', async () => {
    const server = fakeServer({
      'GET /api/projects/pantai-juli': detail(),
      'GET /api/projects/pantai-juli/log': { lines: [] },
      'GET /api/jobs': { jobs: [] },
      'PATCH /api/projects/pantai-juli/status': (c) =>
        (c.body as { status: string }).status === 'direkam'
          ? project({ status: 'direkam' })
          : reply(422, { error: { code: 'validation', message: 'Jalankan pemeriksa kualitas dulu.' } }),
    });
    renderApp('/proyek/pantai-juli');
    const select = await screen.findByLabelText('Status proyek');
    await userEvent.selectOptions(select, 'direkam');
    await waitFor(() => expect(server.find('PATCH', '/api/projects/pantai-juli/status')).toHaveLength(1));
    await userEvent.selectOptions(select, 'siap_upload');
    expect(await screen.findByText('Jalankan pemeriksa kualitas dulu.')).toBeInTheDocument();
  });

  it('shows renders and deletes after confirmation', async () => {
    const server = fakeServer({
      'GET /api/projects/pantai-juli': detail({
        stages: allStages(['ingest', 'transcribe', 'analyze', 'plan', 'music', 'render', 'thumbnail', 'metadata', 'check']),
        renders: [{ preview: true, output: 'output/a.preview.mp4', url: '/media/pantai-juli/output/a.preview.mp4', duration_s: 60, rendered_at: 'x' }],
      }),
      'GET /api/projects/pantai-juli/log': { lines: [] },
      'GET /api/projects/pantai-juli/outputs': [
        {
          id: 'panduan_keluarga',
          format: 'panduan_keluarga',
          label: 'Panduan Keluarga',
          aspect: '16:9',
          main: true,
          plan: { duration_s: 735, sections: 7 },
          renders: [{ preview: true, output: 'output/a.preview.mp4', url: '/media/pantai-juli/output/a.preview.mp4', duration_s: 60, rendered_at: 'x' }],
        },
        { id: 'shorts-1', format: 'shorts', label: 'Shorts 1', aspect: '9:16', main: false, title: 'Ombak pertama', renders: [] },
      ],
      'GET /api/formats': [
        { id: 'panduan_keluarga', name: 'Panduan Keluarga', aspect: '16:9', outputs: 1, builtin: true, customized: false, valid: true },
        { id: 'shorts', name: 'Shorts', aspect: '9:16', outputs: 3, builtin: true, customized: false, valid: true },
      ],
      'PATCH /api/projects/pantai-juli/formats': (c) => ({ ...project(), extra_formats: (c.body as { extra_formats: string[] }).extra_formats }),
      'GET /api/jobs': { jobs: [] },
      'DELETE /api/projects/pantai-juli': { trash_entry: 'pantai-juli--1', deleted_at: 'x', message: 'ok' },
      'GET /api/projects': { projects: [] },
      'GET /api/trash': { entries: [] },
    });
    renderApp('/proyek/pantai-juli');
    const videos = await screen.findByRole('region', { name: 'Video yang dibuat' });
    expect(await within(videos).findByLabelText('Video Panduan Keluarga')).toHaveAttribute('src', '/media/pantai-juli/output/a.preview.mp4');
    expect(within(videos).getByText('Ombak pertama')).toBeInTheDocument();
    expect(within(videos).getByText('belum ada rencana')).toBeInTheDocument();
    await userEvent.click(await within(videos).findByRole('checkbox', { name: /Shorts/ }));
    await waitFor(() => expect(server.find('PATCH', '/api/projects/pantai-juli/formats')).toHaveLength(1));
    expect(server.find('PATCH', '/api/projects/pantai-juli/formats')[0]?.body).toEqual({ extra_formats: ['shorts'] });
    expect(screen.getByRole('region', { name: 'Langkah berikutnya' })).toHaveTextContent('Semua tahap selesai');
    await userEvent.click(screen.getByRole('button', { name: 'Pindahkan ke tempat sampah' }));
    const dialog = screen.getByRole('alertdialog');
    await userEvent.click(within(dialog).getByRole('button', { name: 'Batal' }));
    expect(server.find('DELETE', '/api/projects/pantai-juli')).toHaveLength(0);
    await userEvent.click(screen.getByRole('button', { name: 'Pindahkan ke tempat sampah' }));
    await userEvent.click(within(screen.getByRole('alertdialog')).getByRole('button', { name: 'Pindahkan ke tempat sampah' }));
    expect(await screen.findByText('Belum ada proyek.')).toBeInTheDocument();
  });

  it('explains a missing project', async () => {
    fakeServer({});
    renderApp('/proyek/tidak-ada');
    expect(await screen.findByRole('alert')).toHaveTextContent('tidak ada');
  });
});
