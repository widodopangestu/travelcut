import { screen, waitFor, within } from '@testing-library/react';
import userEvent from '@testing-library/user-event';
import { beforeEach, describe, expect, it } from 'vitest';
import { allStages, calendarData, job, project } from '../test/data';
import { fakeServer, FakeSocket, reply } from '../test/fakeServer';
import { renderApp } from '../test/render';
import { projectIdFrom } from './Dashboard';

describe('Dashboard', () => {
  beforeEach(() => FakeSocket.reset());

  it('derives project ids from names', () => {
    expect(projectIdFrom('Pantai Juli 2026')).toBe('pantai-juli-2026');
    expect(projectIdFrom('  Gunung Bromo!! ')).toBe('gunung-bromo');
    expect(projectIdFrom('Café Ñ')).toBe('cafe-n');
  });

  it('guides an empty start', async () => {
    fakeServer({ 'GET /api/projects': { projects: [] }, 'GET /api/trash': { entries: [] } });
    renderApp('/');
    expect(await screen.findByText('Belum ada proyek.')).toBeInTheDocument();
    expect(screen.getByRole('button', { name: 'Buat proyek dari folder footage' })).toBeInTheDocument();
  });

  it('shows projects with progress and the next step, and runs it', async () => {
    const server = fakeServer({
      'GET /api/projects': {
        projects: [project(), { ...project({ id: 'gunung', name: 'Gunung', theme: 'pegunungan' }), active_job: job({ project: 'gunung' }) }],
      },
      'GET /api/projects/pantai-juli': { project: project(), stages: allStages(['ingest']), renders: [] },
      'GET /api/projects/gunung': { project: project({ id: 'gunung', name: 'Gunung' }), stages: allStages([]), renders: [], active_job: job({ project: 'gunung' }) },
      'POST /api/projects/pantai-juli/stages/semua/run': reply(202, { ...job({ status: 'antri' }), job_id: 'job-1' }),
      'GET /api/trash': { entries: [{ entry: 'lama--1', project: 'lama', deleted_at: '2026-07-01T08:00:00Z' }] },
      'POST /api/trash/lama--1/restore': project({ id: 'lama' }),
      'GET /api/calendar': calendarData(),
    });
    renderApp('/');
    const rhythm = await screen.findByRole('region', { name: 'Bank video dan jadwal tayang' });
    expect(rhythm).toHaveTextContent('1 siap tayang (patokan 2)');
    expect(rhythm).toHaveTextContent('Sabtu, 19 Desember 2026');
    expect(within(rhythm).getAllByRole('listitem')).toHaveLength(2); // the two most useful reminders
    expect(within(rhythm).getByRole('link', { name: 'Buka kalender' })).toHaveAttribute('href', '/kalender');
    const card = (await screen.findByRole('link', { name: 'Pantai Juli' })).closest('li') as HTMLElement;
    await within(card).findByText(/Berikutnya: Transkripsi/);
    await userEvent.click(within(card).getByRole('button', { name: 'Lanjutkan semua tahap' }));
    await waitFor(() => expect(server.find('POST', '/api/projects/pantai-juli/stages/semua/run')).toHaveLength(1));

    const busy = screen.getByRole('link', { name: 'Gunung' }).closest('li') as HTMLElement;
    expect(within(busy).getByRole('progressbar')).toHaveAttribute('aria-valuenow', '40');
    expect(within(busy).getByText(/Transkripsi: 40%/)).toBeInTheDocument();

    await userEvent.click(screen.getByText(/Tempat sampah/));
    await userEvent.click(screen.getByRole('button', { name: 'Pulihkan' }));
    await waitFor(() => expect(server.find('POST', '/api/trash/lama--1/restore')).toHaveLength(1));
  });

  it('creates a project from picked folders', async () => {
    const server = fakeServer({
      'GET /api/projects': { projects: [] },
      'GET /api/trash': { entries: [] },
      'GET /api/fs/browse': (c) =>
        c.query.get('path') === '/home/kami/footage'
          ? { path: '/home/kami/footage', parent: '/home/kami', home: '/home/kami', videos: 12, dirs: [] }
          : { path: '/home/kami', home: '/home/kami', videos: 0, dirs: [{ name: 'footage', path: '/home/kami/footage' }] },
      'POST /api/projects': (c) =>
        (c.body as { id: string }).id === 'pantai-juli-2026'
          ? reply(201, project({ id: 'pantai-juli-2026' }))
          : reply(400, { error: { code: 'invalid', message: 'ID salah.' } }),
      'GET /api/projects/pantai-juli-2026': { project: project({ id: 'pantai-juli-2026' }), stages: allStages([]), renders: [] },
    });
    renderApp('/');
    await userEvent.click(await screen.findByRole('button', { name: '+ Proyek baru' }));
    await userEvent.type(screen.getByLabelText('Nama proyek'), 'Pantai Juli 2026');
    expect(screen.getByLabelText(/ID proyek/)).toHaveValue('pantai-juli-2026');
    expect(screen.getByRole('button', { name: 'Buat proyek' })).toBeDisabled();

    await userEvent.click(screen.getByRole('button', { name: '+ Pilih folder' }));
    const picker = await screen.findByRole('dialog', { name: 'Pilih folder footage' });
    await userEvent.click(await within(picker).findByRole('button', { name: /footage/ }));
    expect(await within(picker).findByText('12 video di folder ini.')).toBeInTheDocument();
    await userEvent.click(within(picker).getByRole('button', { name: 'Pakai folder ini' }));
    expect(screen.getByText('/home/kami/footage')).toBeInTheDocument();

    await userEvent.selectOptions(screen.getByLabelText('Tema trip'), 'pegunungan');
    await userEvent.click(screen.getByRole('checkbox'));
    await userEvent.click(screen.getByRole('button', { name: 'Buat proyek' }));
    await waitFor(() => expect(server.find('POST', '/api/projects')).toHaveLength(1));
    expect(server.find('POST', '/api/projects')[0]?.body).toEqual({
      id: 'pantai-juli-2026',
      name: 'Pantai Juli 2026',
      inputs: ['/home/kami/footage'],
      theme: 'pegunungan',
      casual: true,
    });
    expect(await screen.findByRole('heading', { name: 'Pantai Juli' })).toBeInTheDocument();
  });

  it('shows the server message when creating fails', async () => {
    fakeServer({
      'GET /api/projects': { projects: [] },
      'GET /api/trash': { entries: [] },
      'GET /api/fs/browse': { path: '/f', home: '/f', videos: 1, dirs: [] },
      'POST /api/projects': reply(400, { error: { code: 'invalid', message: 'Proyek "x" sudah ada.', detail: 'detail' } }),
    });
    renderApp('/');
    await userEvent.click(await screen.findByRole('button', { name: '+ Proyek baru' }));
    await userEvent.type(screen.getByLabelText('Nama proyek'), 'x');
    await userEvent.click(screen.getByRole('button', { name: '+ Pilih folder' }));
    await userEvent.click(await screen.findByRole('button', { name: 'Pakai folder ini' }));
    await userEvent.click(screen.getByRole('button', { name: /Hapus folder/ }));
    expect(screen.getByRole('button', { name: 'Buat proyek' })).toBeDisabled();
    await userEvent.click(screen.getByRole('button', { name: '+ Pilih folder' }));
    await userEvent.click(await screen.findByRole('button', { name: 'Pakai folder ini' }));
    await userEvent.click(screen.getByRole('button', { name: 'Buat proyek' }));
    expect(await screen.findByRole('alert')).toHaveTextContent('Proyek "x" sudah ada.');
    await userEvent.click(screen.getByRole('button', { name: 'Batal' }));
    expect(screen.queryByRole('form', { name: 'Proyek baru' })).not.toBeInTheDocument();
  });

  it('explains a server that is down', async () => {
    globalThis.fetch = (() => Promise.reject(new TypeError('offline'))) as typeof fetch;
    renderApp('/');
    expect(await screen.findByRole('alert')).toHaveTextContent('Tidak bisa menghubungi travelcut-server');
  });
});
