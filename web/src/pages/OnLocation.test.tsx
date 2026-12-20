import { screen, waitFor, within } from '@testing-library/react';
import userEvent from '@testing-library/user-event';
import { describe, expect, it, vi } from 'vitest';
import { db } from '../offline/db';
import { cacheFromServer, recordChange } from '../offline/sync';
import { brief, shotItem, shotList } from '../test/data';
import { fakeServer, reply, type Call } from '../test/fakeServer';
import { renderApp } from '../test/render';

const offline = () => vi.stubGlobal('fetch', vi.fn().mockRejectedValue(new TypeError('Failed to fetch')));

function server(list = shotList()) {
  return fakeServer({
    'GET /api/projects/pantai-juli/shotlist': { shotlist: list, brief_changed: false },
    'GET /api/projects/pantai-juli/brief': brief(),
    'POST /api/projects/pantai-juli/shotlist/sync': (c: Call) => {
      const changes = (c.body as { changes: { item_id: string; checked?: boolean; note?: string }[] }).changes;
      let next = list;
      for (const ch of changes) {
        next = {
          ...next,
          revision: (next.revision ?? 0) + 1,
          items: next.items.map((i) => (i.id === ch.item_id ? { ...i, checked: ch.checked ?? i.checked, note: ch.note ?? i.note } : i)),
        };
      }
      return { shotlist: next, applied: changes.length, conflicts: [] };
    },
  });
}

describe('Di Lokasi', () => {
  it('shows today and sends a tick straight away when online', async () => {
    vi.useFakeTimers({ toFake: ['Date'] });
    const now = new Date(2026, 6, 11, 9, 0); // day 2 of the trip, in the machine's own time zone
    vi.setSystemTime(now);
    const api = server();
    renderApp('/lokasi/pantai-juli');
    expect(await screen.findByRole('heading', { name: /Di Lokasi · Pantai Contoh Fiktif/ })).toBeInTheDocument();
    expect(screen.getByRole('button', { name: 'Hari 2' })).toHaveAttribute('aria-pressed', 'true');
    expect(screen.getByText(/Sabtu, 11 Juli · 0\/1 direkam · wajib 0\/1/)).toBeInTheDocument();
    expect(screen.getByRole('status')).toHaveTextContent('Tersimpan di server');
    expect(screen.queryByRole('link', { name: 'Proyek' })).not.toBeInTheDocument(); // no menu: light frame

    await userEvent.click(screen.getByRole('button', { name: 'Hari 1' }));
    await userEvent.click(screen.getByRole('checkbox', { name: /Kerang di pasir/ }));
    await waitFor(() => expect(api.find('POST', '/api/projects/pantai-juli/shotlist/sync')).toHaveLength(1));
    expect(api.find('POST', '/api/projects/pantai-juli/shotlist/sync')[0]?.body).toMatchObject({
      changes: [{ item_id: 'h1-detail', checked: true, changed_at: now.toISOString() }],
    });
    await waitFor(() => expect(screen.getByRole('checkbox', { name: /Kerang di pasir/ })).toBeChecked());
    await waitFor(() => expect(screen.getByRole('status')).toHaveTextContent('Tersimpan di server'));
    expect((await db.lists.get('pantai-juli'))?.list.revision).toBe(2);

    await userEvent.click(screen.getByRole('button', { name: 'Tambah catatan untuk Kerang di pasir' }));
    await userEvent.type(screen.getByLabelText('Catatan untuk Kerang di pasir'), '  ombak besar ');
    await userEvent.click(screen.getByRole('button', { name: 'Simpan' }));
    expect(await screen.findByRole('button', { name: /^Catatan: ombak besar\. Ubah catatan untuk Kerang di pasir/ })).toBeInTheDocument();
    await waitFor(() => expect(api.find('POST', '/api/projects/pantai-juli/shotlist/sync')).toHaveLength(2));
  });

  it('works offline from the copy on the phone and sends later', async () => {
    await cacheFromServer('pantai-juli', shotList({ items: [shotItem({ status: 'perlu_ulang', match_reason: 'goyang berat' })] }), brief());
    offline();
    renderApp('/lokasi/pantai-juli');
    const box = await screen.findByRole('checkbox', { name: /Pemandangan luas pantai/ });
    expect(screen.getByText('Perlu diulang: goyang berat')).toBeInTheDocument();
    await waitFor(() => expect(screen.getByRole('status')).toHaveTextContent('Offline · tersimpan di HP'));
    await userEvent.click(box);
    await waitFor(() => expect(screen.getByRole('status')).toHaveTextContent('Belum terkirim · 1 perubahan menunggu sinyal'));
    expect(screen.getByRole('checkbox', { name: /Pemandangan luas pantai/ })).toBeChecked();
    expect(screen.getByText(/1\/1 direkam/)).toBeInTheDocument();

    // Signal is back.
    vi.unstubAllGlobals();
    const api = server(shotList({ items: [shotItem()] }));
    await userEvent.click(screen.getByRole('button', { name: 'Kirim sekarang' }));
    await waitFor(() => expect(screen.getByRole('status')).toHaveTextContent('Tersimpan di server'));
    expect(api.find('POST', '/api/projects/pantai-juli/shotlist/sync')[0]?.body).toMatchObject({ changes: [{ item_id: 'h1-establishing_pantai', checked: true }] });
    expect(await db.changes.count()).toBe(0);
  });

  it('sends waiting changes when the phone comes back online', async () => {
    await cacheFromServer('pantai-juli', shotList(), brief());
    await recordChange('pantai-juli', { item_id: 'h1-detail', checked: true });
    offline();
    renderApp('/lokasi/pantai-juli');
    await waitFor(() => expect(screen.getByRole('status')).toHaveTextContent('1 perubahan menunggu sinyal'));
    vi.unstubAllGlobals();
    const api = server();
    window.dispatchEvent(new Event('online'));
    await waitFor(() => expect(api.find('POST', '/api/projects/pantai-juli/shotlist/sync')).toHaveLength(1));
    await waitFor(() => expect(screen.getByRole('status')).toHaveTextContent('Tersimpan di server'));
    window.dispatchEvent(new Event('offline'));
    await waitFor(() => expect(screen.getByRole('status')).toHaveTextContent('Offline'));
  });

  it('shows changes the server did not take', async () => {
    fakeServer({
      'GET /api/projects/pantai-juli/shotlist': { shotlist: shotList(), brief_changed: false },
      'GET /api/projects/pantai-juli/brief': reply(404, { error: { code: 'not_found', message: 'x' } }),
      'POST /api/projects/pantai-juli/shotlist/sync': {
        shotlist: shotList({ revision: 3 }),
        applied: 0,
        conflicts: [{ item_id: 'h1-detail', reason: 'Shot ini sudah diubah di perangkat lain setelah perubahan Anda.' }],
      },
    });
    renderApp('/lokasi/pantai-juli');
    await userEvent.click(await screen.findByRole('checkbox', { name: /Kerang di pasir/ }));
    const conflicts = await screen.findByRole('list', { name: 'Perubahan yang tidak dipakai' });
    expect(conflicts).toHaveTextContent('Kerang di pasir: Shot ini sudah diubah di perangkat lain');
    expect(screen.getByRole('checkbox', { name: /Kerang di pasir/ })).not.toBeChecked();
    await userEvent.click(within(conflicts).getByRole('button', { name: 'Mengerti' }));
    await waitFor(() => expect(screen.queryByRole('list', { name: 'Perubahan yang tidak dipakai' })).not.toBeInTheDocument());
    expect(screen.getByRole('heading', { name: 'Di Lokasi' })).toBeInTheDocument(); // no brief: no destination
  });

  it('explains what to do when the phone has no copy yet', async () => {
    offline();
    renderApp('/lokasi/pantai-juli');
    expect(await screen.findByText(/Buka halaman ini sekali saat ada sinyal/)).toBeInTheDocument();
    expect(screen.getByRole('link', { name: 'Ke Rencana Rekam' })).toHaveAttribute('href', '/proyek/pantai-juli/rencana');
  });

  it('passes on the server message when there is no shot list', async () => {
    fakeServer({
      'GET /api/projects/pantai-juli/shotlist': reply(404, { error: { code: 'not_found', message: 'Shot list proyek pantai-juli belum dibuat.' } }),
    });
    renderApp('/lokasi/pantai-juli');
    expect(await screen.findByText('Shot list proyek pantai-juli belum dibuat.')).toBeInTheDocument();
    await userEvent.click(screen.getByRole('button', { name: 'Bantuan untuk halaman ini' }));
    expect(await screen.findByRole('dialog')).toHaveTextContent('Mode Di Lokasi');
  });
});
