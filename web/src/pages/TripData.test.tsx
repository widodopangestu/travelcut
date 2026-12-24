import { screen, waitFor, within } from '@testing-library/react';
import userEvent from '@testing-library/user-event';
import { beforeEach, describe, expect, it } from 'vitest';
import { allStages, project } from '../test/data';
import { fakeServer, FakeSocket, reply } from '../test/fakeServer';
import { renderApp } from '../test/render';

const detail = { project: project(), stages: allStages([]), renders: [], shots: { has_brief: false, has_shotlist: false } };

describe('Biaya Perjalanan', () => {
  beforeEach(() => FakeSocket.reset());

  it('adds costs, previews the card and saves', async () => {
    // Stateful like the real server: the saved file comes back with a new updated_at.
    let stored: object = { schema_version: 1, currency: 'IDR', items: [{ category: 'transportasi', description: 'Bensin', amount: 300000 }] };
    const server = fakeServer({
      'GET /api/projects/pantai-juli': detail,
      'GET /api/projects/pantai-juli/costs': () => ({
        costs: stored,
        summary: { per_category: [], total: 0, total_text: 'Rp 0' },
      }),
      'PUT /api/projects/pantai-juli/costs': (c) => {
        stored = { schema_version: 1, ...(c.body as object), updated_at: '2026-07-20T10:00:00Z' };
        return stored;
      },
    });
    renderApp('/proyek/pantai-juli/biaya');
    expect(await screen.findByRole('heading', { name: /Biaya Perjalanan/ })).toBeInTheDocument();
    expect(screen.getByRole('link', { name: 'Biaya' })).toHaveAttribute('aria-current', 'page');
    await userEvent.click(await screen.findByRole('button', { name: '+ Biaya' }));
    await userEvent.selectOptions(screen.getByLabelText('Kategori biaya 2'), 'tiket');
    await userEvent.type(screen.getByLabelText('Keterangan biaya 2'), 'Tiket masuk');
    await userEvent.type(screen.getByLabelText('Jumlah biaya 2 (rupiah)'), '40000');
    await userEvent.type(screen.getByLabelText('Jumlah orang'), '4');
    const card = screen.getByLabelText('Pratinjau kartu');
    expect(within(card).getByTestId('total')).toHaveTextContent('Rp 340.000');
    expect(card).toHaveTextContent('Rp 85.000/orang');
    expect(card).toHaveTextContent('Tiket masuk');
    await userEvent.click(screen.getByRole('button', { name: 'Simpan biaya' }));
    await waitFor(() => expect(server.find('PUT', '/api/projects/pantai-juli/costs')).toHaveLength(1));
    expect(server.find('PUT', '/api/projects/pantai-juli/costs')[0]?.body).toMatchObject({
      currency: 'IDR',
      people: 4,
      show_card: true,
      items: [
        { category: 'transportasi', description: 'Bensin', amount: 300000 },
        { category: 'tiket', description: 'Tiket masuk', amount: 40000 },
      ],
    });
    expect(await screen.findByText(/Tersimpan. Kartu ikut/)).toBeInTheDocument();
  });

  it('shows what the server refused', async () => {
    fakeServer({
      'GET /api/projects/pantai-juli': detail,
      'GET /api/projects/pantai-juli/costs': {
        costs: { schema_version: 1, currency: 'IDR', items: [] },
        summary: { per_category: [], total: 0, total_text: 'Rp 0' },
      },
      'PUT /api/projects/pantai-juli/costs': reply(422, { error: { code: 'validation', message: 'Biaya 1: jumlah tidak boleh negatif.' } }),
    });
    renderApp('/proyek/pantai-juli/biaya');
    expect(await screen.findByText(/Belum ada biaya/)).toBeInTheDocument();
    await userEvent.click(screen.getByRole('checkbox', { name: /Tampilkan sebagai kartu/ }));
    await userEvent.click(screen.getByRole('button', { name: 'Simpan biaya' }));
    expect(await screen.findByRole('alert')).toHaveTextContent('jumlah tidak boleh negatif');
  });
});

describe('Nilai dari Anak-Anak', () => {
  beforeEach(() => FakeSocket.reset());

  it('rates each child and saves without real names', async () => {
    let stored: object = { schema_version: 1, kids: [] };
    const server = fakeServer({
      'GET /api/projects/pantai-juli': detail,
      'GET /api/projects/pantai-juli/kids-rating': () => stored,
      'PUT /api/projects/pantai-juli/kids-rating': (c) => {
        stored = { schema_version: 1, ...(c.body as object), updated_at: '2026-07-20T10:00:00Z' };
        return stored;
      },
    });
    renderApp('/proyek/pantai-juli/nilai-anak');
    const first = await screen.findByRole('region', { name: 'Anak 1' });
    await userEvent.type(within(first).getByLabelText('Panggilan'), 'Kakak');
    await userEvent.type(within(first).getByLabelText('Umur'), '9');
    await userEvent.click(within(first).getByLabelText('Seru 5'));
    await userEvent.click(within(first).getByLabelText('Pemandangan 5'));
    await userEvent.click(within(first).getByLabelText('Makanan 4'));
    expect(within(first).getByLabelText('Nilai rata-rata anak 1')).toHaveTextContent('4.7');
    await userEvent.type(within(first).getByLabelText(/Kata mereka sendiri/), 'Ombaknya seru!');
    expect(within(first).getByText(/14\/160/)).toBeInTheDocument();
    await userEvent.click(screen.getByRole('button', { name: '+ Anak' }));
    const second = screen.getByRole('region', { name: 'Anak 2' });
    await userEvent.type(within(second).getByLabelText('Panggilan'), 'Adik');
    await userEvent.click(within(second).getByRole('button', { name: 'Hapus anak 2' }));
    expect(screen.queryByRole('region', { name: 'Anak 2' })).not.toBeInTheDocument();
    await userEvent.click(screen.getByRole('button', { name: 'Simpan nilai' }));
    await waitFor(() => expect(server.find('PUT', '/api/projects/pantai-juli/kids-rating')).toHaveLength(1));
    expect(server.find('PUT', '/api/projects/pantai-juli/kids-rating')[0]?.body).toEqual({
      kids: [{ role: 'Kakak', age: 9, quote: 'Ombaknya seru!', scores: { fun: 5, food: 4, scenery: 5, tiredness: 3 } }],
      show_card: true,
    });
    expect(await screen.findByText(/Tersimpan. Kartu ikut/)).toBeInTheDocument();
  });
});
