import { screen, waitFor, within } from '@testing-library/react';
import userEvent from '@testing-library/user-event';
import { beforeEach, describe, expect, it } from 'vitest';
import { doctor, serverInfo, settings } from '../test/data';
import { type Answer, fakeServer, FakeSocket, reply } from '../test/fakeServer';
import { renderApp } from '../test/render';

const base = (over: Record<string, Answer> = {}) => ({
  'GET /api/settings': settings,
  'GET /api/system/doctor': doctor,
  'GET /api/server': serverInfo(false),
  ...over,
});

describe('Settings', () => {
  beforeEach(() => FakeSocket.reset());

  it('shows the system check with fixes', async () => {
    fakeServer(base());
    renderApp('/pengaturan');
    expect(await screen.findByText('Jalankan: ollama pull qwen2.5:14b', { exact: false })).toBeInTheDocument();
    expect(screen.getByText('(merah)')).toBeInTheDocument();
    expect(screen.getByText(/mode lokal/)).toBeInTheDocument();
  });

  it('shows the QR codes in LAN mode', async () => {
    fakeServer(base({ 'GET /api/server': serverInfo(true) }));
    renderApp('/pengaturan');
    expect(await screen.findByAltText('QR untuk membuka TravelCut di HP')).toBeInTheDocument();
    expect(screen.getByAltText('QR untuk mengunduh sertifikat CA')).toHaveAttribute('src', expect.stringContaining('data:image/svg+xml'));
    expect(screen.getByText(/Sidik jari: AA:BB/)).toBeInTheDocument();
  });

  it('saves changed settings and reports a restart', async () => {
    const server = fakeServer(
      base({
        'PUT /api/settings': (c) => ({ ...(c.body as object), restart_needed: true }),
      }),
    );
    renderApp('/pengaturan');
    const save = await screen.findByRole('button', { name: 'Simpan pengaturan' });
    expect(save).toBeDisabled();
    const url = screen.getByLabelText(/Alamat Ollama/);
    await userEvent.clear(url);
    await userEvent.type(url, 'http://192.168.1.5:11434');
    await userEvent.click(screen.getByLabelText(/Mode LAN/));
    await userEvent.selectOptions(screen.getByLabelText(/Encoder video/), 'libx264');
    await userEvent.clear(screen.getByLabelText(/Jumlah thread/));
    await userEvent.type(screen.getByLabelText(/Jumlah thread/), '4');
    await userEvent.click(screen.getByText('Model per tugas'));
    await userEvent.clear(screen.getByLabelText('Rencana edit'));
    await userEvent.type(screen.getByLabelText('Rencana edit'), 'ollama:qwen2.5:7b');
    expect(screen.getByText('Ada perubahan yang belum disimpan.')).toBeInTheDocument();
    await userEvent.click(save);
    expect(await screen.findByText(/Jalankan ulang travelcut-server/)).toBeInTheDocument();
    const body = server.find('PUT', '/api/settings')[0]?.body as { config: Record<string, Record<string, unknown>> };
    expect(body.config.ollama?.url).toBe('http://192.168.1.5:11434');
    expect(body.config.server?.lan).toBe(true);
    expect(body.config.render?.encoder).toBe('libx264');
    expect(body.config.whisper?.threads).toBe(4);
    expect((body.config.llm?.routing as Record<string, string>).story_plan).toBe('ollama:qwen2.5:7b');
    expect(body.config).not.toHaveProperty('schema_version');
  });

  it('chooses who does the premium tasks and shows it per task', async () => {
    const server = fakeServer(base({ 'PUT /api/settings': (c) => ({ ...(c.body as object), restart_needed: false }) }));
    renderApp('/pengaturan');
    const premium = await screen.findByLabelText(/Tugas premium dikerjakan oleh/);
    expect(premium).toHaveValue('manual');
    await userEvent.click(screen.getByText('Model per tugas'));
    const table = screen.getByRole('table');
    expect(within(table).getByRole('row', { name: /Rencana edit/ })).toHaveTextContent('Claude (tempel manual)');
    expect(within(table).getByRole('row', { name: /Ringkasan klip/ })).toHaveTextContent('Lokal: qwen2.5:7b');
    await userEvent.selectOptions(premium, 'none');
    expect(within(table).getByRole('row', { name: /Rencana edit/ })).toHaveTextContent('Lokal: qwen2.5:7b');
    await userEvent.clear(screen.getByLabelText('Ringkasan klip'));
    await userEvent.type(screen.getByLabelText('Ringkasan klip'), 'premium');
    await userEvent.click(screen.getByRole('button', { name: 'Simpan pengaturan' }));
    await waitFor(() => expect(server.find('PUT', '/api/settings')).toHaveLength(1));
    const body = server.find('PUT', '/api/settings')[0]?.body as { config: { llm: { premium_provider: string } } };
    expect(body.config.llm.premium_provider).toBe('none');
  });

  it('marks a picture task routed to premium', async () => {
    fakeServer(
      base({
        'GET /api/settings': {
          ...settings,
          config: { ...settings.config, llm: { ...settings.config.llm, routing: { vision_keyframe: 'premium' } } },
        },
      }),
    );
    renderApp('/pengaturan');
    await userEvent.click(await screen.findByText('Model per tugas'));
    expect(screen.getByText('Tidak boleh premium (mengirim gambar)')).toBeInTheDocument();
  });

  it('keeps the form and explains a refused save; can undo changes', async () => {
    fakeServer(base({ 'PUT /api/settings': reply(422, { error: { code: 'validation', message: 'config.yaml: llm.fallback harus diawali ollama:' } }) }));
    renderApp('/pengaturan');
    const fallback = await screen.findByLabelText(/Model cadangan/);
    await userEvent.clear(fallback);
    await userEvent.type(fallback, 'qwen');
    await userEvent.click(screen.getByRole('button', { name: 'Simpan pengaturan' }));
    expect(await screen.findByText(/harus diawali ollama/)).toBeInTheDocument();
    expect(fallback).toHaveValue('qwen');
    await userEvent.click(screen.getByRole('button', { name: 'Batalkan perubahan' }));
    expect(fallback).toHaveValue('ollama:qwen2.5:7b');
  });

  it('edits style as JSON', async () => {
    const server = fakeServer(base({ 'PUT /api/settings': { style: settings.style, restart_needed: false } }));
    renderApp('/pengaturan');
    const editor = await screen.findByLabelText('Isi style.yaml dalam JSON');
    await userEvent.clear(editor);
    await userEvent.type(editor, '{{rusak');
    await userEvent.click(screen.getByRole('button', { name: 'Simpan gaya' }));
    expect(screen.getByText(/Bukan JSON yang valid/)).toBeInTheDocument();
    await userEvent.clear(editor);
    await userEvent.type(editor, '{{"colors": {{"primary": "#000000"}}');
    await userEvent.click(screen.getByRole('button', { name: 'Simpan gaya' }));
    await waitFor(() => expect(server.find('PUT', '/api/settings')[0]?.body).toEqual({ style: { colors: { primary: '#000000' } } }));
    expect(await screen.findByText('Tersimpan.')).toBeInTheDocument();
  });

  it('changes theme and text size, and reopens the tour', async () => {
    fakeServer(base({ 'GET /api/music': { schema_version: 1, tracks: [] }, 'GET /api/sample-project': { exists: false, project_id: 'contoh-pantai', samples_dir: null } }));
    renderApp('/pengaturan');
    await userEvent.selectOptions(await screen.findByLabelText('Tema'), 'gelap');
    expect(document.documentElement).toHaveClass('dark');
    await userEvent.selectOptions(screen.getByLabelText('Ukuran teks'), 'sangat_besar');
    expect(document.documentElement.style.fontSize).toBe('125%');
    await userEvent.click(screen.getByRole('button', { name: 'Buka tur pertama lagi' }));
    expect(await screen.findByRole('dialog', { name: 'Selamat datang' })).toBeInTheDocument();
    const again = screen.getByRole('button', { name: 'Periksa ulang' });
    await userEvent.click(again);
    expect(within(screen.getByRole('region', { name: 'Cek sistem' })).getByText('FFmpeg')).toBeInTheDocument();
  });
});

describe('Settings: ritme dan pengingat', () => {
  beforeEach(() => FakeSocket.reset());

  it('saves the content rhythm', async () => {
    const server = fakeServer(base({ 'PUT /api/settings': (c) => ({ ...(c.body as object), restart_needed: false }) }));
    renderApp('/pengaturan');
    const rhythm = await screen.findByRole('region', { name: 'Ritme konten' });
    await userEvent.selectOptions(within(rhythm).getByLabelText(/Satu video panjang tiap/), '7');
    await userEvent.selectOptions(within(rhythm).getByLabelText(/Hari tayang/), '0');
    await userEvent.clear(within(rhythm).getByLabelText(/Target video setahun/));
    await userEvent.type(within(rhythm).getByLabelText(/Target video setahun/), '12');
    await userEvent.click(screen.getByRole('button', { name: 'Simpan pengaturan' }));
    await waitFor(() => expect(server.find('PUT', '/api/settings')).toHaveLength(1));
    const body = server.find('PUT', '/api/settings')[0]?.body as { config: { calendar: Record<string, number> } };
    expect(body.config.calendar).toMatchObject({ cycle_days: 7, upload_weekday: 0, yearly_target: 12, min_bank: 2 });
  });

  it('turns the work timer off and explains why notifications are not possible here', async () => {
    fakeServer(base());
    renderApp('/pengaturan');
    const box = await screen.findByRole('region', { name: 'Waktu kerja & pengingat' });
    const timer = within(box).getByLabelText(/Catat waktu kerja otomatis/);
    expect(timer).toBeChecked();
    await userEvent.click(timer);
    expect(timer).not.toBeChecked();
    expect(JSON.parse(localStorage.getItem('travelcut.preferences') ?? '{}')).toMatchObject({ trackWork: false });
    // jsdom has no Notification API.
    await userEvent.click(within(box).getByLabelText(/Notifikasi pengingat lembut/));
    expect(await within(box).findByText(/tidak mendukung notifikasi/)).toBeInTheDocument();
  });
});
