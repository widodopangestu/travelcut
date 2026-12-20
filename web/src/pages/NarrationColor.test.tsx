import { fireEvent, screen, waitFor, within } from '@testing-library/react';
import userEvent from '@testing-library/user-event';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import type { NarrationOverview, NarrationTake } from '../api/types';
import { allStages, project } from '../test/data';
import { fakeServer, FakeSocket, reply } from '../test/fakeServer';
import { renderApp } from '../test/render';

const detail = { project: project(), stages: allStages([]), renders: [], shots: { has_brief: false, has_shotlist: false } };
const base = '/api/projects/pantai-juli';

const take = (over: Partial<NarrationTake> = {}): NarrationTake => ({
  id: 'intro-1',
  slot: 'intro',
  slot_label: 'Intro',
  label: 'sambutan',
  raw_file: 'narration/intro-1.raw.webm',
  processed_file: 'narration/intro-1.wav',
  noise_filter: 'afftdn',
  duration_s: 6.2,
  loudness_lufs: -20.1,
  target_lufs: -20,
  created_at: '2026-07-20T10:00:00Z',
  url: '/media/pantai-juli/narration/intro-1.wav',
  raw_url: '/media/pantai-juli/narration/intro-1.raw.webm',
  ...over,
});

const sections: NarrationOverview['sections'] = [
  { id: 'hook', title: 'Hook', segments: [{ id: 'h1', kind: 'klip', clip_id: 'a', length_s: 4, narration_id: '' }] },
  {
    id: 'spot',
    title: 'Spot',
    segments: [
      { id: 's1', kind: 'klip', clip_id: 'a', length_s: 20, narration_id: '' },
      { id: 's2', kind: 'klip', clip_id: 'b', length_s: 10, narration_id: '' },
    ],
  },
];

const colors = {
  schema_version: 1,
  enabled: true,
  reference_device: 'Ponsel',
  reference_chosen: false,
  measured_at: '2026-07-20T10:00:00Z',
  keyframes_hash: 'x',
  active: true,
  preview_base: '/media/pantai-juli/color/',
  devices: [
    { device: 'Ponsel', clips: 12, footage_s: 300, frames: 40, mean: [120, 110, 100], stddev: [50, 50, 50], gain: [1, 1, 1], offset: [0, 0, 0], filter: '' },
    { device: 'Kamera Aksi', clips: 4, footage_s: 90, frames: 20, mean: [140, 110, 90], stddev: [40, 45, 50], gain: [1.1, 1, 0.9], offset: [-8, 0, 12], filter: 'lutrgb=...' },
  ],
};

describe('Narasi & Warna', () => {
  beforeEach(() => FakeSocket.reset());
  afterEach(() => vi.unstubAllGlobals());

  it('uploads a recording, places it in the plan, moves and deletes it', async () => {
    let takes: NarrationTake[] = [];
    const server = fakeServer({
      [`GET ${base}`]: detail,
      [`GET ${base}/narration`]: () => ({ takes, sections, rnnoise_available: false, reference_lufs: -20, format: 'panduan_keluarga' }),
      [`POST ${base}/narration`]: (c) => {
        takes = [take({ slot: c.query.get('slot') as NarrationTake['slot'], label: c.query.get('label') ?? '' })];
        return reply(201, takes[0]);
      },
      [`PUT ${base}/narration/intro-1/place`]: (c) => {
        const body = c.body as { section_id?: string; position?: number };
        takes = [take({ place: { section_id: body.section_id ?? 'spot', position: body.position ?? 0 } })];
        return { plan: {}, issues: [] };
      },
      [`DELETE ${base}/narration/intro-1`]: () => {
        takes = [];
        return { deleted: 'intro-1' };
      },
      [`GET ${base}/color`]: colors,
    });
    renderApp('/proyek/pantai-juli/narasi');
    expect(await screen.findByText('Belum ada narasi')).toBeInTheDocument();
    expect(screen.getByRole('link', { name: 'Narasi & Warna' })).toHaveAttribute('aria-current', 'page');
    // jsdom has no microphone: the page offers the file upload instead.
    expect(screen.getByRole('note')).toHaveTextContent('https atau localhost');
    expect(screen.getByRole('option', { name: /arnndn.*model .rnnn belum ada/ })).toBeDisabled();

    await userEvent.type(screen.getByLabelText('Catatan (opsional)'), 'sambutan');
    const file = new File(['rekaman'], 'suara.M4A', { type: 'audio/mp4' });
    await userEvent.upload(screen.getByLabelText('File rekaman'), file);
    await waitFor(() => expect(server.find('POST', `${base}/narration`)).toHaveLength(1));
    const sent = server.find('POST', `${base}/narration`)[0]!;
    expect(sent.query.get('ext')).toBe('m4a');
    expect(sent.query.get('slot')).toBe('intro');
    expect(sent.query.get('filter')).toBe('afftdn');
    expect(sent.query.get('label')).toBe('sambutan');

    const row = await screen.findByRole('listitem', { name: 'Narasi intro-1' });
    expect(row).toHaveTextContent('0:06 · -20.1 LUFS');
    expect(within(row).getByText('Belum ditempatkan')).toBeInTheDocument();
    await userEvent.click(within(row).getByRole('button', { name: 'Tempatkan' }));
    await waitFor(() => expect(server.find('PUT', `${base}/narration/intro-1/place`)).toHaveLength(1));
    expect(server.find('PUT', `${base}/narration/intro-1/place`)[0]!.body).toEqual({});
    expect(await within(row).findByText('Di rencana: Spot')).toBeInTheDocument();
    expect(within(row).getByRole('status')).toHaveTextContent('Narasi ditempatkan');

    // Move to the end of the hook.
    await userEvent.selectOptions(within(row).getByLabelText('Bagian'), 'hook');
    await userEvent.selectOptions(within(row).getByLabelText('Posisi'), 'Paling akhir');
    await userEvent.click(within(row).getByRole('button', { name: 'Pindahkan' }));
    await waitFor(() => expect(server.find('PUT', `${base}/narration/intro-1/place`)).toHaveLength(2));
    expect(server.find('PUT', `${base}/narration/intro-1/place`)[1]!.body).toEqual({ section_id: 'hook', position: 1 });
    expect(await within(row).findByText('Di rencana: Hook')).toBeInTheDocument();

    await userEvent.click(within(row).getByRole('button', { name: 'Hapus' }));
    await userEvent.click(within(screen.getByRole('alertdialog')).getByRole('button', { name: 'Hapus' }));
    expect(await screen.findByText('Belum ada narasi')).toBeInTheDocument();
  });

  it('shows plan problems, refuses with the server message and reprocesses with another filter', async () => {
    const server = fakeServer({
      [`GET ${base}`]: detail,
      [`GET ${base}/narration`]: { takes: [take({ place: { section_id: 'spot', position: 0 } })], sections, rnnoise_available: true },
      [`PUT ${base}/narration/intro-1/place`]: { plan: {}, issues: [{ message: 'Total 95 dtk, lebih panjang dari target.' }] },
      [`POST ${base}/narration/intro-1/reprocess`]: (c) => take({ noise_filter: (c.body as { filter: NarrationTake['noise_filter'] }).filter }),
      [`DELETE ${base}/narration/intro-1/place`]: reply(404, { error: { code: 'not_found', message: 'Narasi intro-1 tidak ada di rencana edit ini.' } }),
      [`GET ${base}/color`]: { ...colors, devices: [] },
    });
    renderApp('/proyek/pantai-juli/narasi');
    const row = await screen.findByRole('listitem', { name: 'Narasi intro-1' });
    await userEvent.click(within(row).getByRole('button', { name: 'Pindahkan' }));
    expect(await within(row).findByText('Total 95 dtk, lebih panjang dari target.')).toBeInTheDocument();
    await userEvent.click(within(row).getByRole('button', { name: 'Keluarkan dari rencana' }));
    expect(await within(row).findByText('Narasi intro-1 tidak ada di rencana edit ini.')).toBeInTheDocument();
    await userEvent.selectOptions(within(row).getByLabelText('Peredam noise'), 'arnndn');
    await waitFor(() => expect(server.find('POST', `${base}/narration/intro-1/reprocess`)).toHaveLength(1));
    expect(server.find('POST', `${base}/narration/intro-1/reprocess`)[0]!.body).toEqual({ filter: 'arnndn' });
    // No analysis yet: the colour panel says what to run.
    expect(screen.getByText('Belum ada profil warna')).toBeInTheDocument();
  });

  it('records with the microphone when the browser allows it', async () => {
    const stop = vi.fn();
    class FakeRecorder {
      mimeType = 'audio/webm;codecs=opus';
      ondataavailable: ((e: { data: Blob }) => void) | null = null;
      onstop: (() => void) | null = null;
      start() {}
      stop() {
        this.ondataavailable?.({ data: new Blob(['abc']) });
        this.onstop?.();
      }
    }
    vi.stubGlobal('MediaRecorder', FakeRecorder);
    vi.stubGlobal('isSecureContext', true);
    Object.defineProperty(navigator, 'mediaDevices', {
      configurable: true,
      value: { getUserMedia: vi.fn().mockResolvedValue({ getTracks: () => [{ stop }] }) },
    });
    const server = fakeServer({
      [`GET ${base}`]: detail,
      [`GET ${base}/narration`]: { takes: [], sections: [], rnnoise_available: false },
      [`POST ${base}/narration`]: reply(201, take()),
      [`GET ${base}/color`]: colors,
    });
    renderApp('/proyek/pantai-juli/narasi');
    await userEvent.selectOptions(await screen.findByLabelText('Untuk bagian'), 'penutup');
    await userEvent.click(screen.getByRole('button', { name: '● Mulai rekam' }));
    expect(await screen.findByText('Merekam…')).toBeInTheDocument();
    fireEvent.click(screen.getByRole('button', { name: /Berhenti/ }));
    await waitFor(() => expect(server.find('POST', `${base}/narration`)).toHaveLength(1));
    expect(server.find('POST', `${base}/narration`)[0]!.query.get('ext')).toBe('webm');
    expect(server.find('POST', `${base}/narration`)[0]!.query.get('slot')).toBe('penutup');
    expect(stop).toHaveBeenCalled();
    Object.defineProperty(navigator, 'mediaDevices', { configurable: true, value: undefined });
  });

  it('explains a refused microphone', async () => {
    vi.stubGlobal('MediaRecorder', class {});
    vi.stubGlobal('isSecureContext', true);
    Object.defineProperty(navigator, 'mediaDevices', {
      configurable: true,
      value: { getUserMedia: vi.fn().mockRejectedValue(new Error('NotAllowedError')) },
    });
    fakeServer({
      [`GET ${base}`]: detail,
      [`GET ${base}/narration`]: { takes: [], sections: [], rnnoise_available: false },
      [`GET ${base}/color`]: colors,
    });
    renderApp('/proyek/pantai-juli/narasi');
    await userEvent.click(await screen.findByRole('button', { name: '● Mulai rekam' }));
    expect(await screen.findByText(/Izinkan akses mikrofon/)).toBeInTheDocument();
    Object.defineProperty(navigator, 'mediaDevices', { configurable: true, value: undefined });
  });

  it('matches camera colours: reference, switch off, before/after', async () => {
    let state = colors;
    const server = fakeServer({
      [`GET ${base}`]: detail,
      [`GET ${base}/narration`]: { takes: [], sections: [], rnnoise_available: false },
      [`GET ${base}/color`]: () => state,
      [`PATCH ${base}/color`]: (c) => {
        const body = c.body as { enabled?: boolean; reference_device?: string };
        state = { ...state, ...body, active: body.enabled ?? state.enabled };
        return state;
      },
      [`POST ${base}/color/preview`]: {
        active: true,
        previews: [{ device: 'Kamera Aksi', before: '/media/pantai-juli/color/perangkat-2-sebelum.jpg', after: '/media/pantai-juli/color/perangkat-2-sesudah.jpg' }],
      },
    });
    renderApp('/proyek/pantai-juli/narasi');
    const table = await screen.findByRole('table', { name: 'Profil warna per perangkat' });
    expect(within(table).getByRole('row', { name: /Ponsel/ })).toHaveTextContent('Acuan');
    expect(within(table).getByRole('row', { name: /Kamera Aksi/ })).toHaveTextContent('Disamakan');
    await userEvent.click(screen.getByLabelText('Samakan warna saat render'));
    await waitFor(() => expect(server.find('PATCH', `${base}/color`)[0]?.body).toEqual({ enabled: false }));
    expect(await within(table).findByText('Tidak dipakai')).toBeInTheDocument();
    await userEvent.selectOptions(screen.getByLabelText('Kamera acuan'), 'Kamera Aksi');
    await waitFor(() => expect(server.find('PATCH', `${base}/color`)[1]?.body).toEqual({ reference_device: 'Kamera Aksi' }));
    expect(await within(table).findByRole('row', { name: /Kamera Aksi.*Acuan/ })).toBeInTheDocument();
    await userEvent.click(screen.getByRole('button', { name: 'Lihat sebelum/sesudah' }));
    const previews = await screen.findByRole('list', { name: 'Pratinjau warna' });
    expect(within(previews).getByAltText('Kamera Aksi sesudah')).toHaveAttribute('src', expect.stringContaining('perangkat-2-sesudah.jpg'));
    await userEvent.click(screen.getByRole('button', { name: 'Ukur ulang' }));
    await waitFor(() => expect(server.find('PATCH', `${base}/color`)[2]?.body).toEqual({ remeasure: true }));
  });
});
