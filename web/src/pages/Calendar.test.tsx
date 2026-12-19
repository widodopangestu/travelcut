import { fireEvent, screen, waitFor, within } from '@testing-library/react';
import userEvent from '@testing-library/user-event';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { calendarData, project } from '../test/data';
import { fakeServer, FakeSocket, reply } from '../test/fakeServer';
import { renderApp } from '../test/render';

const projects = [
  project({ status: 'tayang', upload_date: '2026-12-05', trip_start: '2026-11-28', trip_end: '2026-12-01' }),
  project({ id: 'curug', name: 'Curug Desember', theme: 'pegunungan', status: 'siap_upload', trip_type: 'santai' }),
  project({ id: 'kebun', name: 'Kebun Teh', status: 'direkam' }),
];

function routes(extra: Record<string, unknown> = {}) {
  return fakeServer({
    'GET /api/calendar': calendarData(),
    'GET /api/projects': { projects },
    ...extra,
  });
}

describe('Kalender', () => {
  beforeEach(() => {
    FakeSocket.reset();
    vi.useFakeTimers({ toFake: ['Date'] });
    vi.setSystemTime(new Date(2026, 11, 14, 10, 0));
  });
  afterEach(() => vi.useRealTimers());

  it('shows the bank, the next upload day, the reminders and the month', async () => {
    const server = routes();
    renderApp('/kalender');
    expect(await screen.findByRole('heading', { name: /Kalender konten/ })).toBeInTheDocument();
    const rhythm = await screen.findByRole('region', { name: 'Ritme konten' });
    expect(rhythm).toHaveTextContent('1 siap tayang (patokan 2)');
    expect(rhythm).toHaveTextContent('Sabtu, 19 Desember 2026');
    expect(rhythm).toHaveTextContent('slot masih kosong');
    expect(rhythm).toHaveTextContent('1 dari 26 video');
    expect(rhythm).toHaveTextContent('targetnya proses');
    const notes = within(rhythm).getByRole('list', { name: 'Pengingat lembut' });
    expect(within(notes).getAllByRole('listitem')).toHaveLength(3);
    expect(within(notes).getByRole('link', { name: 'Buka proyek' })).toHaveAttribute('href', '/proyek/curug');
    expect(within(notes).getByRole('link', { name: 'Mulai evaluasi' })).toHaveAttribute('href', '/evaluasi-3-bulanan');
    expect(server.find('GET', '/api/calendar')[0]?.query.get('month')).toBe('2026-12');
    expect(server.find('GET', '/api/calendar')[0]?.query.get('today')).toBe('2026-12-14');

    const month = screen.getByRole('region', { name: 'Kalender bulanan' });
    expect(within(month).getByRole('heading', { name: 'Desember 2026' })).toBeInTheDocument();
    expect(within(month).getByText('(hari ini)')).toBeInTheDocument();
    expect(month).toHaveTextContent('Sabtu, 19 Des · Slot tayang: masih kosong');
    expect(month).toHaveTextContent('Trip: Pantai Juli (syuting penuh), sampai Selasa, 1 Des');
    expect(month).toHaveTextContent('Sabtu, 5 Des · Tayang: Pantai Juli');
    await userEvent.click(within(month).getByRole('button', { name: 'Bulan berikutnya' }));
    expect(await within(month).findByRole('heading', { name: 'Januari 2027' })).toBeInTheDocument();
    await waitFor(() => expect(server.calls.some((c) => c.query.get('month') === '2027-01')).toBe(true));
    await userEvent.click(within(month).getByRole('button', { name: 'Bulan sebelumnya' }));
    await userEvent.click(within(month).getByRole('button', { name: 'Bulan sebelumnya' }));
    expect(await within(month).findByRole('heading', { name: 'November 2026' })).toBeInTheDocument();
  });

  it('says so when there is nothing to remind and the month is empty', async () => {
    routes({
      'GET /api/calendar': calendarData({
        notes: [],
        events: [],
        slots: [],
        rhythm: { ...calendarData().rhythm, published_this_year: 25, next_slot: { date: '2026-12-19', state: 'terisi', project: 'curug' } },
      }),
    });
    renderApp('/kalender');
    expect(await screen.findByText(/Tidak ada pengingat/)).toBeInTheDocument();
    expect(screen.getByText('Belum ada trip atau jadwal tayang bulan ini.')).toBeInTheDocument();
    expect(screen.getByText('Sesuai ritme.')).toBeInTheDocument();
    expect(screen.getByRole('region', { name: 'Ritme konten' })).toHaveTextContent('Curug Desember');
  });

  it('moves projects on the board with the menu and by dragging', async () => {
    const server = routes({
      'PATCH /api/projects/kebun/status': (c: { body: unknown }) => ({ ...projects[2], ...(c.body as object) }),
      'PATCH /api/projects/curug/status': reply(422, {
        error: { code: 'validation', message: 'Status terjadwal butuh hasil pemeriksa kualitas terbaru.' },
      }),
    });
    renderApp('/kalender');
    await userEvent.click(await screen.findByRole('tab', { name: 'Papan status' }));
    const board = screen.getByRole('region', { name: 'Papan status proyek' });
    const recorded = within(board).getByRole('group', { name: 'Sudah direkam (1)' });
    expect(within(recorded).getByText('Kebun Teh')).toBeInTheDocument();
    expect(within(board).getByRole('group', { name: 'Siap upload (1)' })).toHaveTextContent('Trip santai');

    // The menu on a card.
    await userEvent.selectOptions(within(recorded).getByLabelText('Status proyek'), 'diedit');
    await waitFor(() => expect(server.find('PATCH', '/api/projects/kebun/status')).toHaveLength(1));
    expect(server.find('PATCH', '/api/projects/kebun/status')[0]?.body).toEqual({ status: 'diedit' });

    // Terjadwal asks for the date first.
    const ready = within(board).getByRole('group', { name: 'Siap upload (1)' });
    await userEvent.selectOptions(within(ready).getByLabelText('Status proyek'), 'terjadwal');
    const date = within(ready).getByLabelText('Tanggal tayang');
    fireEvent.change(date, { target: { value: '2026-12-19' } });
    await userEvent.click(within(ready).getByRole('button', { name: 'Jadwalkan' }));
    await waitFor(() => expect(server.find('PATCH', '/api/projects/curug/status')).toHaveLength(1));
    expect(server.find('PATCH', '/api/projects/curug/status')[0]?.body).toEqual({ status: 'terjadwal', upload_date: '2026-12-19' });
    expect(await within(ready).findByText(/pemeriksa kualitas terbaru/)).toBeInTheDocument();
    await userEvent.click(within(ready).getByRole('button', { name: 'Batal' }));
    expect(within(ready).queryByLabelText('Tanggal tayang')).not.toBeInTheDocument();

    // Dragging a card to another column.
    const card = within(recorded).getByText('Kebun Teh').closest('li') as HTMLElement;
    const data = new Map<string, string>();
    const dataTransfer = { setData: (k: string, v: string) => data.set(k, v), getData: (k: string) => data.get(k) ?? '', effectAllowed: '' };
    fireEvent.dragStart(card, { dataTransfer });
    const published = within(board).getByRole('group', { name: 'Tayang (1)' });
    fireEvent.dragOver(published, { dataTransfer });
    fireEvent.drop(published, { dataTransfer });
    await waitFor(() => expect(server.find('PATCH', '/api/projects/kebun/status')).toHaveLength(2));
    expect(server.find('PATCH', '/api/projects/kebun/status')[1]?.body).toEqual({ status: 'tayang' });
    // Terjadwal without a date cannot be dropped: the user is told how.
    fireEvent.dragStart(card, { dataTransfer });
    fireEvent.drop(within(board).getByRole('group', { name: 'Terjadwal (0)' }), { dataTransfer });
    expect(await within(board).findByText(/Pilih dulu tanggal tayang Kebun Teh/)).toBeInTheDocument();
    // Dropping on its own column does nothing.
    fireEvent.drop(recorded, { dataTransfer });
    expect(server.find('PATCH', '/api/projects/kebun/status')).toHaveLength(2);
    fireEvent.dragLeave(published);
  });

  it('edits the trip dates and type of a project', async () => {
    const server = routes({
      'PATCH /api/projects/kebun': (c: { body: unknown }) => ({ ...projects[2], ...(c.body as object) }),
    });
    renderApp('/kalender');
    await userEvent.click(await screen.findByRole('tab', { name: 'Papan status' }));
    const recorded = screen.getByRole('group', { name: 'Sudah direkam (1)' });
    await userEvent.click(within(recorded).getByRole('button', { name: 'Atur jadwal & tipe trip' }));
    const form = within(recorded).getByRole('form', { name: 'Jadwal Kebun Teh' });
    fireEvent.change(within(form).getByLabelText('Trip mulai'), { target: { value: '2026-12-12' } });
    fireEvent.change(within(form).getByLabelText('Trip selesai'), { target: { value: '2026-12-13' } });
    await userEvent.selectOptions(within(form).getByLabelText('Tipe trip'), 'santai');
    await userEvent.click(within(form).getByRole('button', { name: 'Simpan jadwal' }));
    await waitFor(() => expect(server.find('PATCH', '/api/projects/kebun')).toHaveLength(1));
    expect(server.find('PATCH', '/api/projects/kebun')[0]?.body).toEqual({
      trip_start: '2026-12-12',
      trip_end: '2026-12-13',
      upload_date: null,
      trip_type: 'santai',
    });
    await waitFor(() => expect(within(recorded).queryByRole('form')).not.toBeInTheDocument());
    await userEvent.click(within(recorded).getByRole('button', { name: 'Atur jadwal & tipe trip' }));
    await userEvent.click(within(recorded).getByRole('button', { name: 'Batal' }));
    expect(within(recorded).queryByRole('form')).not.toBeInTheDocument();
  });

  it('shows hours per video with a table and records manual work', async () => {
    const server = routes({
      'POST /api/projects/pantai-juli/worklog': { summary: calendarData().work.videos[0] },
    });
    renderApp('/kalender');
    await userEvent.click(await screen.findByRole('tab', { name: 'Jam kerja' }));
    const work = screen.getByRole('region', { name: 'Jam kerja' });
    expect(work).toHaveTextContent('Rata-rata 3,5 jam kerja manual per video dari 1 video tayang (target 4 jam)');
    expect(within(work).getByRole('img', { name: /Grafik jam kerja per video, 1 video/ })).toBeInTheDocument();
    const table = within(work).getByRole('table');
    expect(table).toHaveTextContent('Pantai Juli');
    expect(table).toHaveTextContent('3,5 jam');
    expect(table).toHaveTextContent('Rencana edit (2,0 jam)');
    await userEvent.selectOptions(within(work).getByLabelText('Langkah'), 'publikasi');
    await userEvent.clear(within(work).getByLabelText('Menit'));
    await userEvent.type(within(work).getByLabelText('Menit'), '25');
    await userEvent.click(within(work).getByRole('button', { name: 'Catat' }));
    await waitFor(() => expect(server.find('POST', '/api/projects/pantai-juli/worklog')).toHaveLength(1));
    expect(server.find('POST', '/api/projects/pantai-juli/worklog')[0]?.body).toEqual({
      step: 'publikasi',
      minutes: 25,
      date: '2026-12-14',
      source: 'manual',
    });
    expect(await within(work).findByText('25 menit dicatat.')).toBeInTheDocument();
  });

  it('explains an empty chart and an empty board', async () => {
    routes({
      'GET /api/calendar': calendarData({ work: { videos: [], counted: 0, avg_step_min: {}, target_hours: 4 } }),
      'GET /api/projects': { projects: [] },
    });
    renderApp('/kalender');
    await userEvent.click(await screen.findByRole('tab', { name: 'Jam kerja' }));
    expect(screen.getByText(/Belum ada waktu kerja yang tercatat/)).toBeInTheDocument();
    expect(screen.getByText(/Rata-rata muncul setelah ada video tayang/)).toBeInTheDocument();
    await userEvent.click(screen.getByRole('tab', { name: 'Papan status' }));
    expect(screen.getByText('Belum ada proyek')).toBeInTheDocument();
  });

  it('shows what went wrong when the calendar cannot load', async () => {
    fakeServer({
      'GET /api/calendar': reply(422, { error: { code: 'validation', message: 'config.yaml tidak valid: calendar.cycle_days.' } }),
      'GET /api/projects': { projects },
    });
    renderApp('/kalender');
    expect(await screen.findByText(/calendar.cycle_days/)).toBeInTheDocument();
  });
});
