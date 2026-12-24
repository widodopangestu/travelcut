import { act, fireEvent, screen, waitFor, within } from '@testing-library/react';
import userEvent from '@testing-library/user-event';
import { beforeEach, describe, expect, it } from 'vitest';
import { musicBank, musicTrack } from '../test/data';
import { fakeServer, FakeSocket, reply } from '../test/fakeServer';
import { renderApp } from '../test/render';

const job = musicBank().job!;
const incomplete = musicTrack({
  id: 'pad-tenang',
  file: 'pad-tenang.wav',
  title: 'Pad Tenang',
  artist: '',
  moods: ['gunung_tenang'],
  moods_by: 'ai',
  mood_reason: 'Pelan dan lembut, cocok untuk pagi di gunung.',
  bpm: null,
  source: '',
  license: '',
  source_url: '',
  proof_file: undefined,
  credit: '',
  source_label: '',
  usable: false,
  license_missing: ['sumber', 'jenis lisensi', 'URL halaman sumber', 'file bukti', 'teks kredit'],
  analysis: { energy: 0.25, energy_variation: 0.1, loudness_lufs: -22.4, vocal_score: 0.05, start_s: 1.5, end_s: 58, waveform: [0.1, 0.4, 0.8, 0.3] },
  duration_s: 60,
});
const warned = musicTrack({
  id: 'lari',
  title: 'Lari Pagi',
  moods: ['energik'],
  bpm: 140,
  license: 'CC BY-NC 4.0',
  license_warnings: ['Lisensi NonCommercial (NC): hanya untuk penggunaan non-komersial.'],
  usage: { uses: 4, projects: 3, overused: true },
});

describe('Bank Musik', () => {
  beforeEach(() => FakeSocket.reset());

  it('shows the stock per mood, filters the table and opens a song', async () => {
    fakeServer({ 'GET /api/music': musicBank({ tracks: [musicTrack(), incomplete, warned] }) });
    renderApp('/musik');
    const stock = await screen.findByRole('list', { name: 'Stok lagu per mood' });
    expect(within(stock).getByLabelText('Pantai ceria: 1 siap dipakai; patokan 3')).toBeInTheDocument();
    expect(within(stock).getByLabelText('Gunung tenang: 0 siap dipakai, 1 belum lengkap; patokan 3')).toBeInTheDocument();
    expect(within(stock).getAllByText(/kurang/)).toHaveLength(2);
    expect(within(stock).getByText('cukup')).toBeInTheDocument();

    const list = screen.getByRole('region', { name: /Daftar lagu/ });
    expect(within(list).getAllByRole('row')).toHaveLength(4);
    expect(within(list).getByRole('row', { name: /Pad Tenang/ })).toHaveTextContent('Belum lengkap');
    expect(within(list).getByRole('row', { name: /Lari Pagi/ })).toHaveTextContent('Ada peringatan');
    expect(within(list).getByText('sering')).toBeInTheDocument();
    await userEvent.selectOptions(within(list).getByLabelText('Lisensi'), 'belum');
    expect(within(list).getAllByRole('row')).toHaveLength(2);
    expect(within(list).getByRole('heading')).toHaveTextContent('Daftar lagu (1 dari 3)');
    await userEvent.selectOptions(within(list).getByLabelText('Lisensi'), '');
    await userEvent.selectOptions(within(list).getByLabelText('Mood'), 'energik');
    expect(within(list).getAllByRole('row')).toHaveLength(2);
    await userEvent.selectOptions(within(list).getByLabelText('Mood'), '');
    await userEvent.type(within(list).getByLabelText('BPM dari'), '200');
    expect(within(list).getByText('Tidak ada lagu yang cocok dengan saringan ini.')).toBeInTheDocument();
    await userEvent.clear(within(list).getByLabelText('BPM dari'));
    await userEvent.type(within(list).getByLabelText('Cari'), 'pad');

    await userEvent.click(within(list).getByRole('button', { name: 'Pad Tenang' }));
    const detail = screen.getByRole('region', { name: 'Pad Tenang' });
    expect(detail).toHaveTextContent('Artis tidak tercatat');
    expect(detail).toHaveTextContent('tidak tetap');
    expect(detail).toHaveTextContent('-22,4 LUFS');
    expect(detail).toHaveTextContent('Mungkin instrumental');
    expect(detail).toHaveTextContent('Titik mulai yang bagus 0:02');
    expect(detail).toHaveTextContent('Pelan dan lembut');
    expect(detail).toHaveTextContent('Label dari AI');
    expect(detail).toHaveTextContent('Yang masih kurang: sumber, jenis lisensi, URL halaman sumber, file bukti, teks kredit');
    expect(detail.querySelector('audio')).toHaveAttribute('src', '/media/_musik/pad-tenang.wav');
    const wave = within(detail).getByRole('slider');
    expect(wave.querySelectorAll('rect')).toHaveLength(4);
    expect(wave.querySelectorAll('line')).toHaveLength(2);

    await userEvent.click(within(detail).getByRole('button', { name: 'Tutup' }));
    expect(screen.queryByRole('region', { name: 'Pad Tenang' })).not.toBeInTheDocument();
  });

  it('saves corrected moods and asks the AI again', async () => {
    const server = fakeServer({
      'GET /api/music': musicBank({ tracks: [incomplete] }),
      'PATCH /api/music/pad-tenang': (c) => ({ ...incomplete, ...(c.body as object) }),
      'POST /api/music/pad-tenang/label': reply(202, { ...job, running: true, kind: 'label', track: 'pad-tenang' }),
    });
    renderApp('/musik?lagu=pad-tenang');
    const form = await screen.findByRole('form', { name: 'Mood Pad Tenang' });
    await userEvent.click(within(form).getByLabelText('Gunung tenang'));
    expect(within(form).getByText('Pilih minimal satu mood.')).toBeInTheDocument();
    expect(within(form).getByRole('button', { name: 'Simpan mood' })).toBeDisabled();
    await userEvent.click(within(form).getByLabelText('Energik'));
    await userEvent.click(within(form).getByLabelText('Momen puncak'));
    await userEvent.selectOptions(within(form).getByLabelText('Vokal'), 'tidak');
    await userEvent.click(within(form).getByRole('button', { name: 'Simpan mood' }));
    await waitFor(() => expect(server.find('PATCH', '/api/music/pad-tenang')).toHaveLength(1));
    expect(server.find('PATCH', '/api/music/pad-tenang')[0]?.body).toEqual({ moods: ['energik'], story_parts: ['puncak'], vocal: false });
    expect(await within(form).findByText('Mood tersimpan.')).toBeInTheDocument();

    await userEvent.click(within(form).getByRole('button', { name: 'Minta label AI lagi' }));
    await waitFor(() => expect(server.find('POST', '/api/music/pad-tenang/label')).toHaveLength(1));
  });

  it('fills in the license, makes a credit line and uploads the proof', async () => {
    const server = fakeServer({
      'GET /api/music': musicBank({ tracks: [incomplete] }),
      'PATCH /api/music/pad-tenang': (c) => ({ ...incomplete, ...(c.body as object) }),
      'PUT /api/music/pad-tenang/proof': { ...incomplete, proof_file: 'pad-tenang.lisensi.png' },
    });
    renderApp('/musik?lagu=pad-tenang');
    const form = await screen.findByRole('form', { name: 'Lisensi Pad Tenang' });
    expect(within(form).getByText('Belum lengkap')).toBeInTheDocument();
    await userEvent.selectOptions(within(form).getByLabelText('Sumber'), 'lainnya');
    await userEvent.type(within(form).getByLabelText('Nama situs'), 'Situs Contoh');
    await userEvent.type(within(form).getByLabelText('Jenis lisensi'), 'CC BY 4.0');
    await userEvent.type(within(form).getByLabelText('URL halaman lagu'), 'https://contoh.example/pad');
    await userEvent.click(within(form).getByRole('button', { name: 'Isi dari judul, sumber, dan lisensi' }));
    expect(within(form).getByLabelText(/Teks kredit/)).toHaveValue('"Pad Tenang" (Situs Contoh, CC BY 4.0) https://contoh.example/pad');
    await userEvent.click(within(form).getByRole('button', { name: 'Simpan lisensi' }));
    await waitFor(() => expect(server.find('PATCH', '/api/music/pad-tenang')).toHaveLength(1));
    expect(server.find('PATCH', '/api/music/pad-tenang')[0]?.body).toEqual({
      source: 'lainnya',
      source_name: 'Situs Contoh',
      license: 'CC BY 4.0',
      source_url: 'https://contoh.example/pad',
      credit: '"Pad Tenang" (Situs Contoh, CC BY 4.0) https://contoh.example/pad',
    });
    expect(await within(form).findByText('Lisensi tersimpan.')).toBeInTheDocument();

    const file = new File(['bukti'], 'bukti lisensi.png', { type: 'image/png' });
    await userEvent.upload(within(form).getByLabelText('File bukti lisensi'), file);
    await waitFor(() => expect(server.find('PUT', '/api/music/pad-tenang/proof')).toHaveLength(1));
    const put = server.find('PUT', '/api/music/pad-tenang/proof')[0]!;
    expect(put.query.get('name')).toBe('bukti lisensi.png');
    expect(put.body).toBe('bukti');
  });

  it('shows license warnings and the server message when saving fails', async () => {
    fakeServer({
      'GET /api/music': musicBank({ tracks: [warned] }),
      'PATCH /api/music/lari': reply(400, {
        error: { code: 'invalid_argument', message: 'URL halaman sumber harus diawali https:// (salin dari address bar browser).' },
      }),
    });
    renderApp('/musik?lagu=lari');
    const form = await screen.findByRole('form', { name: 'Lisensi Lari Pagi' });
    expect(within(form).getByText('Ada peringatan')).toBeInTheDocument();
    expect(within(form).getByRole('alert')).toHaveTextContent('NonCommercial');
    expect(within(form).getByRole('link', { name: 'ombak-pagi.lisensi.png' })).toHaveAttribute('href', '/media/_musik/ombak-pagi.lisensi.png');
    await userEvent.click(within(form).getByRole('button', { name: 'Simpan lisensi' }));
    expect(await within(form).findByText(/harus diawali https/)).toBeInTheDocument();
  });

  it('uploads songs into the inbox, then processes them', async () => {
    const server = fakeServer({
      'GET /api/music': musicBank({
        tracks: [],
        inbox: [
          { name: 'Ombak.mp3', size: 10, settling: false, song: true },
          { name: 'Ombak.png', size: 10, settling: false, song: false },
          { name: 'Baru.mp3', size: 10, settling: true, song: true },
        ],
      }),
      'POST /api/music/upload': (c) => reply(201, { name: c.query.get('name') }),
      'POST /api/music/import': reply(202, { ...job, running: true, kind: 'impor' }),
    });
    renderApp('/musik');
    expect(await screen.findByText('Belum ada lagu')).toBeInTheDocument();
    const inbox = screen.getByRole('region', { name: 'Tambah lagu' });
    expect(inbox).toHaveTextContent('/data/music/inbox');
    expect(within(inbox).getByText('menunggu diproses')).toBeInTheDocument();
    expect(within(inbox).getByText('masih disalin')).toBeInTheDocument();
    expect(within(inbox).getByText('bukti, ikut lagu bernama sama')).toBeInTheDocument();

    const files = [new File(['a'], 'Lagu A.mp3'), new File(['b'], 'Lagu A.png')];
    await userEvent.upload(within(inbox).getByLabelText('Pilih file lagu atau bukti lisensi'), files);
    await waitFor(() => expect(server.find('POST', '/api/music/import')).toHaveLength(1));
    expect(server.find('POST', '/api/music/upload').map((c) => c.query.get('name'))).toEqual(['Lagu A.mp3', 'Lagu A.png']);

    await userEvent.click(within(inbox).getByRole('button', { name: 'Proses inbox (2)' }));
    await waitFor(() => expect(server.find('POST', '/api/music/import')).toHaveLength(2));
  });

  it('copies the inbox folder and explains a refused upload', async () => {
    const written: string[] = [];
    Object.defineProperty(navigator, 'clipboard', {
      value: { writeText: (t: string) => (written.push(t), Promise.resolve()) },
      configurable: true,
    });
    fakeServer({
      'GET /api/music': musicBank({ tracks: [] }),
      'POST /api/music/upload': reply(400, { error: { code: 'invalid_argument', message: 'Jenis file ini tidak diterima.' } }),
    });
    renderApp('/musik');
    const inbox = await screen.findByRole('region', { name: 'Tambah lagu' });
    expect(within(inbox).getByRole('button', { name: 'Proses inbox' })).toBeDisabled();
    await userEvent.click(within(inbox).getByRole('button', { name: 'Salin' }));
    expect(written).toEqual(['/data/music/inbox']);
    expect(await within(inbox).findByRole('button', { name: 'Tersalin' })).toBeInTheDocument();
    const input = within(inbox).getByLabelText('Pilih file lagu atau bukti lisensi');
    fireEvent.change(input, { target: { files: [new File(['x'], 'x.exe')] } });
    expect(await within(inbox).findByText('Jenis file ini tidak diterima.')).toBeInTheDocument();
  });

  it('shows running work, then the result, and the song suggestions', async () => {
    let state = { ...job, running: true, kind: 'saran', percent: 40, message: 'Meminta saran ke AI' };
    let suggestions: unknown = null;
    const server = fakeServer({
      'GET /api/music': () => musicBank({ job: state, suggestions } as never),
      'POST /api/music/suggestions': reply(409, { error: { code: 'conflict', message: 'Bank Musik sedang bekerja (saran).' } }),
    });
    renderApp('/musik');
    expect(await screen.findByText(/Saran lagu sedang berjalan: Meminta saran ke AI/)).toBeInTheDocument();
    expect(screen.getByRole('progressbar', { name: 'Progres Saran lagu' })).toHaveAttribute('aria-valuenow', '40');
    const card = screen.getByRole('region', { name: 'Saran lagu yang perlu dicari' });
    expect(card).toHaveTextContent('2 mood masih kurang lagu');
    expect(within(card).getByRole('button', { name: 'Buat saran' })).toBeDisabled();

    state = { ...job, last_kind: 'saran', last_ok: true, last_message: '2 saran lagu dari AI.' };
    suggestions = {
      schema_version: 1,
      created_at: '2026-12-19T10:00:00Z',
      made_by: 'ai',
      items: [
        {
          mood: 'gunung_tenang',
          bpm_min: 60,
          bpm_max: 85,
          instruments: ['piano', 'string pad'],
          keywords: ['calm piano', 'mountain morning'],
          sources: ['youtube_audio_library', 'pixabay'],
          note: 'Untuk pagi berkabut.',
        },
      ],
    };
    await act(async () => {
      await new Promise((r) => setTimeout(r, 2100));
    });
    expect(await screen.findByText('2 saran lagu dari AI.')).toBeInTheDocument();
    expect(card).toHaveTextContent('Gunung tenang · 60–85 BPM');
    expect(card).toHaveTextContent('Instrumen: piano, string pad');
    expect(within(card).getByText('calm piano')).toBeInTheDocument();
    expect(card).toHaveTextContent('Cari di: YouTube Audio Library, Pixabay');
    expect(card).toHaveTextContent('Dari AI, dibuat 19 Desember 2026');
    await userEvent.click(within(card).getByRole('button', { name: 'Perbarui saran' }));
    expect(await within(card).findByText('Bank Musik sedang bekerja (saran).')).toBeInTheDocument();
    expect(server.find('POST', '/api/music/suggestions')).toHaveLength(1);
  });

  it('says when there is enough and when the last work failed', async () => {
    fakeServer({
      'GET /api/music': musicBank({
        stock: { ...musicBank().stock, moods: [{ id: 'energik', label: 'Energik', usable: 3, incomplete: 0, target: 3, short_by: 0 }] },
        suggestions: { schema_version: 1, created_at: '2026-12-19T10:00:00Z', made_by: 'aturan', items: [] },
        job: { ...job, last_kind: 'impor', last_ok: false, last_message: 'File ini tidak berisi audio.' },
      }),
    });
    renderApp('/musik');
    expect(await screen.findByRole('alert')).toHaveTextContent('Impor lagu: File ini tidak berisi audio.');
    expect(screen.getByRole('region', { name: 'Saran lagu yang perlu dicari' })).toHaveTextContent('Stok lagu sudah cukup untuk semua mood.');
  });

  it('explains a missing file and a server that cannot open the bank', async () => {
    fakeServer({ 'GET /api/music': musicBank({ tracks: [musicTrack({ file_exists: false })] }) });
    const { unmount } = renderApp('/musik?lagu=ombak-pagi');
    expect(await screen.findByText(/tidak ada di music\/library/)).toBeInTheDocument();
    unmount();
    fakeServer({
      'GET /api/music': reply(400, { error: { code: 'parse', message: 'music/music_library.json tidak valid.' } }),
    });
    renderApp('/musik');
    expect(await screen.findByText('Bank Musik tidak bisa dibuka')).toBeInTheDocument();
    expect(screen.getByText('music/music_library.json tidak valid.')).toBeInTheDocument();
  });
});
