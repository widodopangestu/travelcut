import { screen, waitFor, within } from '@testing-library/react';
import userEvent from '@testing-library/user-event';
import { beforeEach, describe, expect, it } from 'vitest';
import { allStages, brief, job, project, shotList } from '../test/data';
import { fakeServer, FakeSocket, reply } from '../test/fakeServer';
import { renderApp } from '../test/render';

const detail = (shots = { has_brief: false, has_shotlist: false }, over: object = {}) => ({
  project: project(),
  stages: allStages([]),
  renders: [],
  shots,
  ...over,
});
const templates = {
  templates: [{ id: 'pantai', theme: 'pantai', name: 'Pantai', subtypes: [{ id: 'tebing', name: 'Pantai tebing' }] }],
};

describe('Rencana Rekam', () => {
  beforeEach(() => FakeSocket.reset());

  it('fills and saves the brief, then makes the shot list', async () => {
    let saved = false;
    const server = fakeServer({
      'GET /api/projects/pantai-juli': () => detail({ has_brief: saved, has_shotlist: false }),
      'GET /api/projects/pantai-juli/brief': () => (saved ? brief() : reply(404, { error: { code: 'not_found', message: 'Brief belum diisi.' } })),
      'GET /api/shot-templates': templates,
      'POST /api/projects/pantai-juli/brief': (c) => {
        saved = true;
        return { ...brief(), ...(c.body as object) };
      },
      'POST /api/projects/pantai-juli/shotlist/generate': reply(202, job({ stage: 'shotlist', status: 'antri' })),
    });
    renderApp('/proyek/pantai-juli/rencana');
    expect(await screen.findByText('Belum ada shot list')).toBeInTheDocument();
    expect(server.find('GET', '/api/projects/pantai-juli/brief')).toHaveLength(0); // no expected 404
    expect(screen.getByRole('link', { name: 'Rencana Rekam' })).toHaveAttribute('aria-current', 'page');
    const form = screen.getByRole('form', { name: 'Brief trip' });
    await userEvent.type(within(form).getByLabelText('Tujuan'), 'Pantai Contoh');
    await userEvent.type(within(form).getByLabelText('Tanggal mulai'), '2026-07-10');
    await userEvent.clear(within(form).getByLabelText('Lama (hari)'));
    await userEvent.type(within(form).getByLabelText('Lama (hari)'), '3');
    await userEvent.type(within(form).getByLabelText('Nama anggota 1'), 'Ayah Contoh');
    await userEvent.type(within(form).getByLabelText('Peran anggota 1'), 'Ayah');
    await userEvent.type(within(form).getByLabelText('Umur anggota 1'), '38');
    await userEvent.click(within(form).getByRole('button', { name: '+ Anggota' }));
    await userEvent.type(within(form).getByLabelText('Nama anggota 2'), 'Kakak Contoh');
    await userEvent.type(within(form).getByLabelText('Peran anggota 2'), 'Kakak');
    await userEvent.click(within(form).getByRole('button', { name: '+ Anggota' }));
    await userEvent.click(within(form).getByRole('button', { name: 'Hapus anggota 3' }));
    await userEvent.type(within(form).getByLabelText('Aktivitas yang direncanakan'), 'main pasir, , snorkeling');
    await userEvent.click(await within(form).findByLabelText('Pantai tebing'));
    await userEvent.selectOptions(within(form).getByLabelText('Zona waktu lokasi'), '8');
    await userEvent.click(within(form).getByRole('button', { name: 'Simpan brief' }));
    await waitFor(() => expect(server.find('POST', '/api/projects/pantai-juli/brief')).toHaveLength(1));
    expect(server.find('POST', '/api/projects/pantai-juli/brief')[0]?.body).toEqual({
      destination: 'Pantai Contoh',
      start_date: '2026-07-10',
      days: 3,
      members: [
        { name: 'Ayah Contoh', role: 'Ayah', age: 38 },
        { name: 'Kakak Contoh', role: 'Kakak' },
      ],
      activities: ['main pasir', 'snorkeling'],
      equipment: [],
      location_notes: '',
      subtypes: ['tebing'],
      utc_offset_h: 8,
    });
    // Saved: a short summary instead of the form, and the button to make the list.
    expect(await screen.findByRole('button', { name: 'Ubah brief' })).toBeInTheDocument();
    await userEvent.click(screen.getByLabelText(/Tanpa AI/));
    await userEvent.click(screen.getByRole('button', { name: 'Buat shot list' }));
    await waitFor(() => expect(server.find('POST', '/api/projects/pantai-juli/shotlist/generate')[0]?.body).toEqual({ no_ai: true }));
  });

  it('shows why the brief was refused', async () => {
    fakeServer({
      'GET /api/projects/pantai-juli': detail({ has_brief: false, has_shotlist: false }, { project: project({ theme: 'lainnya' }) }),
      'GET /api/projects/pantai-juli/brief': reply(404, { error: { code: 'not_found', message: 'x' } }),
      'GET /api/shot-templates': templates,
      'POST /api/projects/pantai-juli/brief': reply(400, { error: { code: 'invalid_argument', message: 'Isi minimal satu anggota keluarga.' } }),
    });
    renderApp('/proyek/pantai-juli/rencana');
    expect(await screen.findByRole('note')).toHaveTextContent('lainnya');
    const form = screen.getByRole('form', { name: 'Brief trip' });
    await userEvent.type(within(form).getByLabelText('Tujuan'), 'X');
    await userEvent.type(within(form).getByLabelText('Tanggal mulai'), '2026-07-10');
    await userEvent.click(within(form).getByRole('button', { name: 'Simpan brief' }));
    expect(await within(form).findByRole('alert')).toHaveTextContent('Isi minimal satu anggota keluarga.');
  });

  it('edits the shot list and saves it with its revision', async () => {
    const server = fakeServer({
      'GET /api/projects/pantai-juli': detail({ has_brief: true, has_shotlist: true }),
      'GET /api/projects/pantai-juli/brief': brief(),
      'GET /api/shot-templates': templates,
      'GET /api/projects/pantai-juli/shotlist': {
        shotlist: shotList({ warnings: ['AI belum berhasil menyesuaikan shot list (Ollama mati).'] }),
        brief_changed: true,
      },
      'PUT /api/projects/pantai-juli/shotlist': (c) => reply(409, { error: { code: 'conflict', message: `Shot list sudah diubah di perangkat lain (${(c.body as { revision: number }).revision}).` } }),
    });
    renderApp('/proyek/pantai-juli/rencana');
    const list = await screen.findByRole('region', { name: 'Shot list' });
    expect(screen.getByRole('alert')).toHaveTextContent('Brief sudah diubah');
    expect(within(list).getByRole('note')).toHaveTextContent('Ollama mati');
    expect(screen.getByRole('button', { name: 'Buat ulang shot list' })).toBeInTheDocument();
    expect(within(list).getByRole('link', { name: 'Buka mode Di Lokasi' })).toHaveAttribute('href', '/lokasi/pantai-juli');
    expect(within(list).getByRole('link', { name: 'Unduh checklist' })).toHaveAttribute('href', '/api/projects/pantai-juli/shotlist/export');
    expect(within(list).getByText(/Jumat, 10 Juli/)).toBeInTheDocument();
    // The required template item cannot be removed; the own shot can.
    expect(within(list).queryByRole('button', { name: 'Hapus shot Pemandangan luas pantai' })).not.toBeInTheDocument();
    const save = within(list).getByRole('button', { name: 'Simpan perubahan' });
    expect(save).toBeDisabled();

    await userEvent.selectOptions(within(list).getByLabelText('Prioritas Kerang di pasir'), 'opsional');
    await userEvent.type(within(list).getByLabelText('Shot baru hari ke-1'), 'Payung');
    await userEvent.click(within(list).getAllByRole('button', { name: 'Tambah' })[0] as HTMLElement);
    await userEvent.click(within(list).getByRole('button', { name: 'Hapus shot Payung' }));
    const descriptions = within(list).getAllByLabelText('Deskripsi shot');
    await userEvent.clear(descriptions[0] as HTMLElement);
    await userEvent.type(descriptions[0] as HTMLElement, 'Pantai dari bukit');
    await userEvent.type(within(list).getByLabelText('Shot baru hari ke-2'), 'Layang-layang');
    await userEvent.selectOptions(within(list).getByLabelText('Jenis shot baru hari ke-2'), 'reaksi');
    await userEvent.click(within(list).getAllByRole('button', { name: 'Tambah' })[1] as HTMLElement);
    await userEvent.click(save);
    await waitFor(() => expect(server.find('PUT', '/api/projects/pantai-juli/shotlist')).toHaveLength(1));
    const sent = server.find('PUT', '/api/projects/pantai-juli/shotlist')[0]?.body as { revision: number; items: { description: string; priority: string; category: string }[] };
    expect(sent.revision).toBe(1);
    expect(sent.items.map((i) => i.description)).toEqual(['Pantai dari bukit', 'Kerang di pasir', 'Kesan keluarga', 'Layang-layang']);
    expect(sent.items[1]?.priority).toBe('opsional');
    expect(sent.items[3]?.category).toBe('reaksi');
    expect(within(list).queryByLabelText('Prioritas Kesan keluarga')).not.toBeInTheDocument(); // template item
    expect(await within(list).findByRole('alert')).toHaveTextContent('perangkat lain (1)');
    await userEvent.click(within(list).getByRole('button', { name: 'Batalkan perubahan' }));
    expect(within(list).getAllByLabelText('Deskripsi shot')).toHaveLength(3);
  });

  it('follows the job that makes the list', async () => {
    fakeServer({
      'GET /api/projects/pantai-juli': detail({ has_brief: true, has_shotlist: false }, { active_job: job({ stage: 'shotlist', current_stage: 'shotlist', message: 'AI menyesuaikan shot list' }) }),
      'GET /api/projects/pantai-juli/brief': brief(),
      'GET /api/shot-templates': templates,
    });
    renderApp('/proyek/pantai-juli/rencana');
    const box = await screen.findByRole('region', { name: 'Pekerjaan berjalan' });
    expect(box).toHaveTextContent('Membuat shot list');
    expect(screen.queryByRole('button', { name: 'Buat shot list' })).not.toBeInTheDocument();
    await userEvent.click(screen.getByRole('button', { name: 'Ubah brief' }));
    expect(screen.getByLabelText('Tujuan')).toHaveValue('Pantai Contoh Fiktif');
  });
});
