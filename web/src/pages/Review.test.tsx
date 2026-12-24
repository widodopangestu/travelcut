import { screen, waitFor, within } from '@testing-library/react';
import userEvent from '@testing-library/user-event';
import { beforeEach, describe, expect, it } from 'vitest';
import { fakeServer, FakeSocket, reply } from '../test/fakeServer';
import { renderApp } from '../test/render';

const current = {
  start: '2026-09-01',
  end: '2026-12-14',
  due: true,
  stats: { published: 3, slots_total: 7, slots_met: 5, manual_hours: 11.5, avg_hours_per_video: 3.8, trips_full: 3, trips_casual: 2 },
};
const past = {
  id: 'evaluasi-2026-08-31',
  created_at: '2026-08-31T12:00:00Z',
  period_start: '2026-06-01',
  period_end: '2026-08-31',
  still_fun: 'ya',
  keep: 'trip santai',
  change: 'kurangi drone',
  notes: 'anak suka memilih lagu',
  stats: { published: 2, slots_total: 6, slots_met: 2, manual_hours: 9, trips_full: 2, trips_casual: 1 },
};

describe('Evaluasi 3 bulanan', () => {
  beforeEach(() => FakeSocket.reset());

  it('shows the numbers of the period and saves the answers of the family', async () => {
    const server = fakeServer({
      'GET /api/reviews': { reviews: [past], current },
      'POST /api/reviews': (c) => reply(201, { ...past, id: 'evaluasi-2026-12-14', ...(c.body as object) }),
    });
    renderApp('/evaluasi-3-bulanan');
    const period = await screen.findByRole('region', { name: 'Periode ini' });
    expect(period).toHaveTextContent('Periode Selasa, 1 September 2026 – Senin, 14 Desember 2026');
    expect(period).toHaveTextContent('Sudah waktunya');
    expect(period).toHaveTextContent('5 dari 7');
    expect(period).toHaveTextContent('11,5 jam');
    expect(period).toHaveTextContent('3,8 jam');
    expect(period).toHaveTextContent('3 syuting penuh, 2 santai');
    const history = screen.getByRole('region', { name: 'Evaluasi sebelumnya' });
    expect(history).toHaveTextContent('Ya, masih menyenangkan');
    expect(history).toHaveTextContent('Diubah: kurangi drone');
    expect(history).toHaveTextContent('Catatan: anak suka memilih lagu');

    const form = screen.getByRole('form', { name: 'Evaluasi keluarga' });
    await userEvent.click(within(form).getByLabelText('Tidak, terasa jadi beban'));
    await userEvent.type(within(form).getByLabelText('Apa yang mau dipertahankan?'), 'pantai dekat rumah');
    await userEvent.type(within(form).getByLabelText('Apa yang mau diubah?'), 'kamera 1 jam per hari');
    await userEvent.click(within(form).getByRole('button', { name: 'Simpan evaluasi' }));
    await waitFor(() => expect(server.find('POST', '/api/reviews')).toHaveLength(1));
    expect(server.find('POST', '/api/reviews')[0]?.body).toEqual({
      still_fun: 'tidak',
      keep: 'pantai dekat rumah',
      change: 'kamera 1 jam per hari',
      notes: '',
    });
    expect(await screen.findByText(/Evaluasi tersimpan/)).toBeInTheDocument();
    expect(screen.getByText(/Coba ringankan ritmenya/)).toBeInTheDocument();
  });

  it('starts without past reviews and explains a refused save', async () => {
    fakeServer({
      'GET /api/reviews': { reviews: [], current: { ...current, due: false, stats: { ...current.stats, avg_hours_per_video: undefined } } },
      'POST /api/reviews': reply(400, { error: { code: 'invalid_argument', message: 'Catatan evaluasi terlalu panjang.' } }),
    });
    renderApp('/evaluasi-3-bulanan');
    expect(await screen.findByText('Belum 3 bulan')).toBeInTheDocument();
    expect(screen.getByText(/Belum ada. Evaluasi pertama/)).toBeInTheDocument();
    await userEvent.click(screen.getByRole('button', { name: 'Simpan evaluasi' }));
    expect(await screen.findByText('Catatan evaluasi terlalu panjang.')).toBeInTheDocument();
  });

  it('thanks without advice when it is still fun', async () => {
    fakeServer({
      'GET /api/reviews': { reviews: [], current },
      'POST /api/reviews': (c) => reply(201, { ...past, ...(c.body as object) }),
    });
    renderApp('/evaluasi-3-bulanan');
    await userEvent.click(await screen.findByRole('button', { name: 'Simpan evaluasi' }));
    expect(await screen.findByText(/Evaluasi tersimpan/)).toBeInTheDocument();
    expect(screen.queryByText(/Coba ringankan ritmenya/)).not.toBeInTheDocument();
  });
});
