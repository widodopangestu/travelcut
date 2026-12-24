import { screen, waitFor } from '@testing-library/react';
import userEvent from '@testing-library/user-event';
import { beforeEach, describe, expect, it } from 'vitest';
import { allStages, doctor, project, serverInfo } from '../test/data';
import { fakeServer, FakeSocket, reply } from '../test/fakeServer';
import { renderApp } from '../test/render';

const routes = (samples: string | null, over: Record<string, unknown> = {}) => ({
  'GET /api/projects': { projects: [] },
  'GET /api/trash': { entries: [] },
  'GET /api/system/doctor': doctor,
  'GET /api/server': serverInfo(false),
  'GET /api/music': { schema_version: 1, tracks: [] },
  'GET /api/sample-project': { exists: false, project_id: 'contoh-pantai', samples_dir: samples },
  'POST /api/sample-project': (c: { body: unknown }) =>
    reply(201, project({ id: (c.body as { use_samples: boolean }).use_samples ? 'contoh-samples' : 'contoh-pantai', name: 'Contoh' })),
  'GET /api/projects/contoh-pantai': { project: project({ id: 'contoh-pantai', name: 'Contoh' }), stages: allStages([]), renders: [] },
  'GET /api/projects/contoh-samples': { project: project({ id: 'contoh-samples', name: 'Contoh' }), stages: allStages([]), renders: [] },
  'GET /api/projects/contoh-pantai/log': { lines: [] },
  'GET /api/jobs': { jobs: [] },
  ...over,
});

describe('first-run tour', () => {
  beforeEach(() => FakeSocket.reset());

  it('walks through the steps and creates the example project', async () => {
    const server = fakeServer(routes(null));
    renderApp('/', { tour: true });
    expect(await screen.findByRole('dialog', { name: 'Selamat datang' })).toBeInTheDocument();
    await userEvent.click(screen.getByRole('button', { name: 'Lanjut' }));
    expect(await screen.findByText(/belum diunduh: qwen2.5:14b/)).toBeInTheDocument();
    await userEvent.click(screen.getByRole('button', { name: 'Kembali' }));
    expect(screen.getByRole('dialog', { name: 'Selamat datang' })).toBeInTheDocument();
    await userEvent.click(screen.getByRole('button', { name: 'Lanjut' }));
    await userEvent.click(screen.getByRole('button', { name: 'Lanjut' }));
    expect(await screen.findByText(/music\/library/)).toBeInTheDocument();
    expect(screen.getByText(/Belum ada lagu/)).toBeInTheDocument();
    await userEvent.click(screen.getByRole('button', { name: 'Lanjut' }));
    expect(screen.queryByRole('button', { name: 'Pakai folder samples/' })).not.toBeInTheDocument();
    await userEvent.click(screen.getByRole('button', { name: 'Buat proyek contoh' }));
    expect(await screen.findByRole('heading', { name: 'Contoh' })).toBeInTheDocument();
    expect(server.find('POST', '/api/sample-project')[0]?.body).toEqual({ use_samples: false });
    expect(screen.queryByRole('dialog', { name: /Proyek contoh/ })).not.toBeInTheDocument();
    expect(JSON.parse(localStorage.getItem('travelcut.preferences') ?? '{}').tourDone).toBe(true);
  });

  it('offers the samples folder and can be skipped', async () => {
    const server = fakeServer(routes('/repo/samples', { 'GET /api/music': { schema_version: 1, tracks: [{}, {}] } }));
    renderApp('/', { tour: true });
    for (let i = 0; i < 2; ++i) {
      await userEvent.click(await screen.findByRole('button', { name: 'Lanjut' }));
    }
    expect(await screen.findByText('2 lagu tercatat')).toBeInTheDocument();
    await userEvent.click(screen.getByRole('button', { name: 'Lanjut' }));
    expect(await screen.findByText('/repo/samples')).toBeInTheDocument();
    await userEvent.click(screen.getByRole('button', { name: 'Pakai folder samples/' }));
    await waitFor(() => expect(server.find('POST', '/api/sample-project')[0]?.body).toEqual({ use_samples: true }));
  });

  it('shows why the example could not be made', async () => {
    fakeServer(routes(null, { 'POST /api/sample-project': reply(500, { error: { code: 'process', message: 'Klip contoh tidak bisa dibuat dengan ffmpeg.' } }) }));
    renderApp('/', { tour: true });
    for (let i = 0; i < 3; ++i) {
      await userEvent.click(await screen.findByRole('button', { name: 'Lanjut' }));
    }
    await userEvent.click(screen.getByRole('button', { name: 'Buat proyek contoh' }));
    expect(await screen.findByText(/tidak bisa dibuat dengan ffmpeg/)).toBeInTheDocument();
    await userEvent.click(screen.getByRole('button', { name: 'Lewati tur' }));
    expect(screen.queryByRole('dialog')).not.toBeInTheDocument();
  });
});
