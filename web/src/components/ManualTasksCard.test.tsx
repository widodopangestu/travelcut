import { screen, waitFor, within } from '@testing-library/react';
import userEvent from '@testing-library/user-event';
import { beforeEach, describe, expect, it } from 'vitest';
import { allStages, job, project } from '../test/data';
import { fakeServer, FakeSocket, reply, text } from '../test/fakeServer';
import { renderApp } from '../test/render';

const detail = { project: project({ status: 'diedit' }), stages: allStages(['ingest', 'transcribe', 'analyze']), renders: [] };
const waiting = { task: 'story_plan-panduan_keluarga', status: 'menunggu', updated_at: '2026-07-01T10:00:00Z', prompt: 'plan_story', problems: '' };
const routes = (over: Record<string, unknown> = {}) => ({
  'GET /api/projects/pantai-juli': detail,
  'GET /api/projects/pantai-juli/log': { lines: [] },
  'GET /api/jobs': { jobs: [job({ status: 'menunggu_jawaban', stage: 'semua', message: 'Menunggu jawaban Claude.' })] },
  ...over,
});

describe('Menunggu jawaban Claude', () => {
  beforeEach(() => FakeSocket.reset());

  it('copies the prompt, refuses a wrong answer with the list of problems, then continues', async () => {
    const written: string[] = [];
    Object.defineProperty(navigator, 'clipboard', {
      value: { writeText: (t: string) => (written.push(t), Promise.resolve()) },
      configurable: true,
    });
    let answers = 0;
    const server = fakeServer(
      routes({
        'GET /api/projects/pantai-juli/manual': {
          tasks: [waiting, { task: 'thumbnail_text-panduan_keluarga', status: 'dilewati', updated_at: '', prompt: 'thumbnail_text', problems: '' }],
        },
        'GET /api/projects/pantai-juli/manual/story_plan-panduan_keluarga/prompt': text('Buat rencana untuk Kakak.'),
        'POST /api/projects/pantai-juli/manual/story_plan-panduan_keluarga/answer': () =>
          ++answers === 1
            ? reply(422, {
                error: {
                  code: 'validation',
                  message: 'Jawaban belum sesuai format (1 masalah). Minta Claude memperbaikinya.',
                  detail: '- /sections: wajib ada\n',
                },
              })
            : { task: waiting.task, status: 'terjawab', answer: {}, job: job({ status: 'antri' }) },
        'POST /api/projects/pantai-juli/manual/thumbnail_text-panduan_keluarga/reopen': {
          task: 'thumbnail_text-panduan_keluarga',
          status: 'menunggu',
        },
      }),
    );
    renderApp('/proyek/pantai-juli');
    const card = await screen.findByRole('region', { name: 'Menunggu jawaban Claude' });
    expect(screen.getByRole('region', { name: 'Langkah berikutnya' })).toHaveTextContent('menunggu jawaban Claude (1 tugas)');
    const task = within(card).getByRole('listitem', { name: 'Rencana edit (panduan_keluarga)' });
    await userEvent.click(within(task).getByRole('button', { name: 'Salin prompt' }));
    await waitFor(() => expect(written).toEqual(['Buat rencana untuk Kakak.']));
    expect(within(task).getByRole('button', { name: 'Tersalin' })).toBeInTheDocument();
    expect(within(task).getByLabelText('Paket prompt Rencana edit (panduan_keluarga)')).toHaveTextContent('Buat rencana untuk Kakak.');

    const box = within(task).getByLabelText(/Tempel seluruh jawaban Claude/);
    const send = within(task).getByRole('button', { name: 'Kirim jawaban' });
    expect(send).toBeDisabled();
    await userEvent.type(box, 'Ini jawabannya');
    await userEvent.click(send);
    const problem = await within(task).findByRole('alert');
    expect(problem).toHaveTextContent('belum sesuai format');
    expect(problem).toHaveTextContent('/sections: wajib ada');
    await userEvent.click(send);
    expect(await within(card).findByText('Jawaban diterima. Pipeline dilanjutkan otomatis.')).toBeInTheDocument();
    expect(server.find('POST', '/api/projects/pantai-juli/manual/story_plan-panduan_keluarga/answer')[1]?.body).toBe('Ini jawabannya');

    // Done tasks: a skipped one can be asked again.
    await userEvent.click(within(card).getByText('Tugas yang sudah selesai (1)'));
    expect(within(card).getByText('Model lokal')).toBeInTheDocument();
    await userEvent.click(within(card).getByRole('button', { name: 'Tanya Claude lagi' }));
    expect(await within(card).findByText(/Claude akan ditanya lagi/)).toBeInTheDocument();
    expect(screen.getByText('Menunggu jawaban Claude', { selector: 'span' })).toBeInTheDocument(); // job history badge
  });

  it('skips to the local model, and shows the prompt when copying is not possible', async () => {
    Object.defineProperty(navigator, 'clipboard', { value: undefined, configurable: true });
    const server = fakeServer(
      routes({
        'GET /api/projects/pantai-juli/manual': { tasks: [waiting] },
        'GET /api/projects/pantai-juli/manual/story_plan-panduan_keluarga/prompt': text('Paket.'),
        'POST /api/projects/pantai-juli/manual/story_plan-panduan_keluarga/skip': { task: waiting.task, status: 'dilewati', job: null },
      }),
    );
    renderApp('/proyek/pantai-juli');
    const task = await screen.findByRole('listitem', { name: 'Rencana edit (panduan_keluarga)' });
    await userEvent.click(within(task).getByRole('button', { name: 'Salin prompt' }));
    expect(await within(task).findByLabelText(/Paket prompt/)).toHaveTextContent('Paket.');
    await userEvent.click(within(task).getByRole('button', { name: 'Lewati, pakai model lokal' }));
    expect(await screen.findByText(/Dikerjakan model lokal. Jalankan lagi tahapnya/)).toBeInTheDocument();
    expect(server.find('POST', '/api/projects/pantai-juli/manual/story_plan-panduan_keluarga/skip')).toHaveLength(1);
  });

  it('explains a prompt that cannot be read and a refused answer', async () => {
    fakeServer(
      routes({
        'GET /api/projects/pantai-juli/manual': { tasks: [waiting] },
        'GET /api/projects/pantai-juli/manual/story_plan-panduan_keluarga/prompt': reply(404, {
          error: { code: 'not_found', message: 'Tidak ada paket prompt untuk tugas ini.' },
        }),
        'POST /api/projects/pantai-juli/manual/story_plan-panduan_keluarga/answer': reply(404, {
          error: { code: 'not_found', message: 'Tidak ada tugas yang menunggu jawaban.' },
        }),
        'POST /api/projects/pantai-juli/manual/story_plan-panduan_keluarga/skip': reply(500, {
          error: { code: 'io', message: 'Pilihan lewati tidak tersimpan.' },
        }),
      }),
    );
    renderApp('/proyek/pantai-juli');
    const task = await screen.findByRole('listitem', { name: 'Rencana edit (panduan_keluarga)' });
    await userEvent.click(within(task).getByRole('button', { name: 'Lihat prompt' }));
    expect(await within(task).findByText('Tidak ada paket prompt untuk tugas ini.')).toBeInTheDocument();
    await userEvent.type(within(task).getByLabelText(/Tempel seluruh jawaban/), 'jawaban');
    await userEvent.click(within(task).getByRole('button', { name: 'Kirim jawaban' }));
    expect(await within(task).findByText('Jawaban tidak terkirim')).toBeInTheDocument();
    await userEvent.click(within(task).getByRole('button', { name: 'Lewati, pakai model lokal' }));
    expect(await within(task).findByText('Pilihan lewati tidak tersimpan.')).toBeInTheDocument();
  });

  // Regression: the answered task leaves the waiting list; the confirmation must stay visible.
  it('keeps the confirmation after the task is answered', async () => {
    let answered = false;
    fakeServer(
      routes({
        'GET /api/projects/pantai-juli/manual': () => ({ tasks: [{ ...waiting, status: answered ? 'terjawab' : 'menunggu' }] }),
        'POST /api/projects/pantai-juli/manual/story_plan-panduan_keluarga/answer': () => {
          answered = true;
          return { task: waiting.task, status: 'terjawab', answer: {}, job: null };
        },
      }),
    );
    renderApp('/proyek/pantai-juli');
    const task = await screen.findByRole('listitem', { name: 'Rencana edit (panduan_keluarga)' });
    await userEvent.type(within(task).getByLabelText(/Tempel seluruh jawaban/), 'jawaban');
    await userEvent.click(within(task).getByRole('button', { name: 'Kirim jawaban' }));
    const card = await screen.findByRole('region', { name: 'Tugas Claude' });
    expect(within(card).getByRole('status')).toHaveTextContent('Jawaban diterima. Jalankan lagi tahapnya');
    expect(within(card).getByText('Dijawab Claude')).toBeInTheDocument();
  });

  it('lists what to repair and copies the new package, not the old one', async () => {
    const written: string[] = [];
    Object.defineProperty(navigator, 'clipboard', {
      value: { writeText: (t: string) => (written.push(t), Promise.resolve()) },
      configurable: true,
    });
    let repair = false;
    fakeServer(
      routes({
        'GET /api/projects/pantai-juli/manual': () => ({
          tasks: [{ ...waiting, problems: repair ? '- Bagian "kuliner" berdurasi 33.1 dtk; harus 13.1–19.6 dtk.\n' : '' }],
        }),
        'GET /api/projects/pantai-juli/manual/story_plan-panduan_keluarga/prompt': () => text(repair ? 'Paket baru.' : 'Paket lama.'),
        'POST /api/projects/pantai-juli/manual/story_plan-panduan_keluarga/answer': () => {
          repair = true;
          return { task: waiting.task, status: 'terjawab', answer: {}, job: null };
        },
      }),
    );
    renderApp('/proyek/pantai-juli');
    const task = await screen.findByRole('listitem', { name: 'Rencana edit (panduan_keluarga)' });
    expect(within(task).queryByRole('note')).not.toBeInTheDocument();
    await userEvent.click(within(task).getByRole('button', { name: 'Salin prompt' }));
    await waitFor(() => expect(written).toEqual(['Paket lama.']));
    await userEvent.type(within(task).getByLabelText(/Tempel seluruh jawaban/), 'jawaban');
    await userEvent.click(within(task).getByRole('button', { name: 'Kirim jawaban' }));
    expect(await within(task).findByRole('note', { name: 'Yang perlu diperbaiki' })).toHaveTextContent('harus 13.1–19.6 dtk');
    await userEvent.click(within(task).getByRole('button', { name: 'Salin prompt' }));
    await waitFor(() => expect(written).toEqual(['Paket lama.', 'Paket baru.']));
  });

  it('shows nothing without Claude tasks', async () => {
    fakeServer(routes({ 'GET /api/projects/pantai-juli/manual': { tasks: [] } }));
    renderApp('/proyek/pantai-juli');
    await screen.findByRole('region', { name: 'Tahap pipeline' });
    expect(screen.queryByRole('region', { name: /jawaban Claude|Tugas Claude/ })).not.toBeInTheDocument();
  });
});
