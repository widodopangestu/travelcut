import { screen, waitFor, within } from '@testing-library/react';
import userEvent from '@testing-library/user-event';
import { beforeEach, describe, expect, it } from 'vitest';
import type { VideoFormat } from '../api/types';
import { doctor, serverInfo, settings } from '../test/data';
import { fakeServer, FakeSocket, reply } from '../test/fakeServer';
import { renderApp } from '../test/render';
import { formatProblems } from './FormatEditor';

const sinematik: VideoFormat = {
  schema_version: 1,
  id: 'sinematik',
  name: 'Sinematik',
  aspect: '16:9',
  target_duration_s: 180,
  sections: [
    { id: 'pembuka', title: 'Pembuka', share: 0.2 },
    { id: 'isi', title: 'Perjalanan', share: 0.6 },
    { id: 'penutup', title: 'Penutup', share: 0.2, optional: true },
  ],
  music_moods: ['epik', 'haru'],
  editing_rules: ['Tanpa narasi.'],
  title_patterns: ['{Tempat} dalam 3 Menit'],
};

const routes = (over: Record<string, unknown> = {}) => ({
  'GET /api/settings': settings,
  'GET /api/system/doctor': doctor,
  'GET /api/server': serverInfo(false),
  'GET /api/formats': [
    { id: 'sinematik', name: 'Sinematik', aspect: '16:9', outputs: 1, builtin: true, customized: true, valid: true },
    { id: 'rusak', name: 'rusak', builtin: false, customized: true, valid: false, error: 'x' },
  ],
  'GET /api/formats/sinematik': { format: sinematik, builtin: true, issues: [] },
  'GET /api/formats/rusak': {
    format: { ...sinematik, id: 'rusak', name: 'Rusak' },
    builtin: false,
    issues: [{ field: 'sections', message: 'Jumlah porsi semua bagian harus 100%, sekarang 90%.' }],
  },
  ...over,
});

describe('Template format', () => {
  beforeEach(() => FakeSocket.reset());

  it('checks like the server', () => {
    expect(formatProblems(sinematik)).toEqual([]);
    const broken: VideoFormat = {
      ...sinematik,
      min_duration_s: 500,
      max_duration_s: 100,
      sections: [
        { id: 'A b', title: 'x', share: 0.5, optional: true },
        { id: 'A b', title: 'y', share: 0.2, optional: true },
      ],
    };
    const text = formatProblems(broken).map((p) => p.message).join('\n');
    expect(text).toContain('sekarang 70%');
    expect(text).toContain('huruf kecil');
    expect(text).toContain('dipakai lebih dari sekali');
    expect(text).toContain('Minimal satu bagian harus wajib');
    expect(text).toContain('Durasi minimum');
    expect(text).toContain('Durasi maksimum');
  });

  it('edits sections, blocks a wrong total and saves', async () => {
    const server = fakeServer(
      routes({
        'PUT /api/formats/sinematik': (c: { body: unknown }) => ({ format: c.body, builtin: true, issues: [] }),
        'DELETE /api/formats/sinematik': { id: 'sinematik', reset: true },
      }),
    );
    renderApp('/pengaturan');
    const editor = await screen.findByRole('region', { name: 'Template format video' });
    expect(await within(editor).findByDisplayValue('Sinematik')).toBeInTheDocument();
    expect(within(editor).getByRole('tab', { name: /Sinematik/ })).toHaveTextContent('diubah');
    const share = within(editor).getByLabelText('Porsi bagian 2 (persen)');
    await userEvent.clear(share);
    await userEvent.type(share, '50');
    expect(within(editor).getByText('Jumlah porsi: 90%')).toBeInTheDocument();
    expect(within(editor).getByRole('button', { name: 'Simpan format' })).toBeDisabled();
    await userEvent.click(within(editor).getByRole('button', { name: '+ Bagian' }));
    const added = within(editor).getByLabelText('Porsi bagian 4 (persen)');
    await userEvent.clear(added);
    await userEvent.type(added, '10');
    await userEvent.click(within(editor).getByRole('button', { name: 'Naikkan bagian 4' }));
    expect(within(editor).getByLabelText('Judul bagian 3')).toHaveValue('Bagian baru');
    await userEvent.click(within(editor).getByRole('button', { name: 'Simpan format' }));
    await waitFor(() => expect(server.find('PUT', '/api/formats/sinematik')).toHaveLength(1));
    const body = server.find('PUT', '/api/formats/sinematik')[0]?.body as VideoFormat;
    expect(body.sections.map((s) => s.id)).toEqual(['pembuka', 'isi', 'bagian_4', 'penutup']);
    expect(body.sections[1]?.share).toBe(0.5);

    await userEvent.click(await within(editor).findByRole('button', { name: 'Kembalikan ke bawaan' }));
    await userEvent.click(within(screen.getByRole('alertdialog')).getByRole('button', { name: 'Kembalikan' }));
    await waitFor(() => expect(server.find('DELETE', '/api/formats/sinematik')).toHaveLength(1));
  });

  it('shows why a broken user format cannot be used, and a save error', async () => {
    fakeServer(
      routes({
        'PUT /api/formats/rusak': reply(422, { error: { code: 'validation', message: 'Format video di format rusak belum benar.' } }),
      }),
    );
    renderApp('/pengaturan');
    const editor = await screen.findByRole('region', { name: 'Template format video' });
    await userEvent.click(await within(editor).findByRole('tab', { name: /rusak/ }));
    expect(await within(editor).findByText(/sekarang 90%/)).toBeInTheDocument();
    expect(within(editor).queryByRole('button', { name: 'Kembalikan ke bawaan' })).not.toBeInTheDocument();
    await userEvent.click(within(editor).getByRole('button', { name: 'Simpan format' }));
    expect(await within(editor).findByText('Format video di format rusak belum benar.')).toBeInTheDocument();
  });
});
