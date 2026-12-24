import { useState } from 'react';
import { ApiError } from '../api/client';
import { fetchManualPrompt, useManualAnswer, useManualReopen, useManualSkip, useManualTasks } from '../api/queries';
import type { ManualTask } from '../api/types';
import { manualTaskLabel, waitingTasks } from '../llm';
import { Badge, ErrorMessage, GuideLink, Term, Tooltip } from './ui';

// The answer was not accepted: the message and, for format problems, the list to show Claude.
function AnswerProblem({ error }: { error: unknown }) {
  if (error instanceof ApiError && error.detail && (error.status === 400 || error.status === 422)) {
    return (
      <div role="alert" className="rounded-lg border border-bad bg-bad-soft p-3 text-sm">
        <p className="font-semibold">{error.message}</p>
        <pre className="mt-1 whitespace-pre-wrap text-xs">{error.detail}</pre>
      </div>
    );
  }
  return <ErrorMessage error={error} title="Jawaban tidak terkirim" />;
}

// onDone: the outcome message; the card shows it, because the task leaves the waiting list once answered.
function WaitingTask({ project, task, onDone }: { project: string; task: ManualTask; onDone: (message: string) => void }) {
  const answer = useManualAnswer();
  const skip = useManualSkip();
  const [text, setText] = useState('');
  const [prompt, setPrompt] = useState<string | null>(null);
  const [promptError, setPromptError] = useState<unknown>(null);
  const [copied, setCopied] = useState(false);
  const label = manualTaskLabel(task.task);
  const id = `jawaban-${task.task}`;

  const load = async () => {
    try {
      const value = prompt ?? (await fetchManualPrompt(project, task.task));
      setPrompt(value);
      setPromptError(null);
      return value;
    } catch (e) {
      setPromptError(e);
      return null;
    }
  };
  const copy = async () => {
    const value = await load();
    if (value !== null && navigator.clipboard) {
      try {
        await navigator.clipboard.writeText(value);
        setCopied(true);
      } catch {
        setCopied(false); // the prompt is shown below to copy by hand
      }
    }
  };
  const resumed = (job: unknown) =>
    job ? 'Pipeline dilanjutkan otomatis.' : 'Jalankan lagi tahapnya dari daftar Tahap untuk melanjutkan.';
  const send = () => {
    onDone('');
    answer.mutate(
      { project, task: task.task, text },
      {
        onSuccess: (r) => {
          setText('');
          setPrompt(null); // a repair round has a new package
          setCopied(false);
          onDone(`Jawaban diterima. ${resumed(r.job)}`);
        },
      },
    );
  };
  return (
    <li className="space-y-3 rounded-lg bg-surface-2 p-3" aria-label={label}>
      <p className="font-semibold">{label}</p>
      {task.problems && (
        <div role="note" aria-label="Yang perlu diperbaiki" className="rounded-lg border border-warn bg-warn-soft p-3 text-sm">
          <p className="font-semibold">Jawaban sebelumnya sudah terbaca, tetapi perlu diperbaiki:</p>
          <pre className="mt-1 font-sans text-xs whitespace-pre-wrap">{task.problems}</pre>
          <p className="mt-1">Paket prompt baru di bawah sudah berisi daftar ini. Salin lagi, jangan kirim jawaban yang lama.</p>
        </div>
      )}
      <ol className="list-decimal space-y-3 pl-5 text-sm">
        <li>
          <p>
            Salin <Term name="Paket prompt">paket prompt</Term>, lalu tempel ke chat Claude.
          </p>
          <div className="mt-1 flex flex-wrap gap-2">
            <button type="button" className="btn btn-primary" onClick={() => void copy()}>
              {copied ? 'Tersalin' : 'Salin prompt'}
            </button>
            <button type="button" className="btn" onClick={() => void load()}>
              Lihat prompt
            </button>
          </div>
          {promptError !== null && <ErrorMessage error={promptError} title="Paket prompt tidak terbaca" />}
          {prompt !== null && (
            <pre
              tabIndex={0}
              aria-label={`Paket prompt ${label}`}
              className="mt-2 max-h-64 overflow-auto rounded bg-surface p-2 text-xs whitespace-pre-wrap"
            >
              {prompt}
            </pre>
          )}
        </li>
        <li>
          <label htmlFor={id}>Tempel seluruh jawaban Claude di sini (teks di luar blok JSON diabaikan).</label>
          <textarea id={id} className="input mt-1 min-h-32 font-mono text-xs" value={text} onChange={(e) => setText(e.target.value)} />
          <div className="mt-2 flex flex-wrap gap-2">
            <button type="button" className="btn btn-primary" disabled={!text.trim() || answer.isPending} onClick={send}>
              {answer.isPending ? 'Memeriksa…' : 'Kirim jawaban'}
            </button>
            <Tooltip text="Tugas ini dikerjakan model lokal (model cadangan). Hasilnya biasanya kurang bagus.">
              <button
                type="button"
                className="btn"
                disabled={skip.isPending}
                onClick={() =>
                  skip.mutate(
                    { project, task: task.task },
                    {
                      onSuccess: (r) => onDone(`Dikerjakan model lokal. ${resumed(r.job)}`),
                    },
                  )
                }
              >
                Lewati, pakai model lokal
              </button>
            </Tooltip>
          </div>
        </li>
      </ol>
      {answer.error && <AnswerProblem error={answer.error} />}
      {skip.error && <ErrorMessage error={skip.error} />}
    </li>
  );
}

// Paste mode: Claude tasks of the project. Waiting ones come first, with the steps to answer them.
export function ManualTasksCard({ project }: { project: string }) {
  const tasks = useManualTasks(project);
  const reopen = useManualReopen();
  const [done, setDone] = useState('');
  const list = tasks.data?.tasks ?? [];
  if (list.length === 0) {
    return null;
  }
  const waiting = waitingTasks(list);
  const others = list.filter((t) => t.status !== 'menunggu');
  return (
    <section className={`card mb-5 space-y-3 ${waiting.length > 0 ? 'border-accent' : ''}`} aria-labelledby="claude-title">
      <h2 id="claude-title" className="font-semibold">
        {waiting.length > 0 ? 'Menunggu jawaban Claude' : 'Tugas Claude'}
      </h2>
      {waiting.length > 0 && (
        <>
          <p className="text-sm text-muted">
            Pipeline berhenti di tugas ini. Nama keluarga di paket prompt sudah diganti perannya, dan dikembalikan otomatis saat
            jawaban diterima. <GuideLink topic="tempel-manual">Cara memakai mode tempel manual</GuideLink>
          </p>
          <ul className="space-y-3">
            {waiting.map((t) => (
              <WaitingTask key={t.task} project={project} task={t} onDone={setDone} />
            ))}
          </ul>
        </>
      )}
      {done && (
        <p role="status" className="text-sm text-good">
          {done}
        </p>
      )}
      {others.length > 0 && (
        <details open={waiting.length === 0}>
          <summary className="cursor-pointer text-sm font-medium">Tugas yang sudah selesai ({others.length})</summary>
          <ul className="mt-2 space-y-2 text-sm">
            {others.map((t) => (
              <li key={t.task} className="flex flex-wrap items-center gap-2">
                <span>{manualTaskLabel(t.task)}</span>
                <Badge tone={t.status === 'terjawab' ? 'good' : 'neutral'}>
                  {t.status === 'terjawab' ? 'Dijawab Claude' : 'Model lokal'}
                </Badge>
                {t.status === 'dilewati' && (
                  <button
                    type="button"
                    className="text-accent underline"
                    disabled={reopen.isPending}
                    onClick={() => reopen.mutate({ project, task: t.task })}
                  >
                    Tanya Claude lagi
                  </button>
                )}
              </li>
            ))}
          </ul>
          {reopen.error && <ErrorMessage error={reopen.error} />}
          {reopen.isSuccess && (
            <p role="status" className="mt-2 text-sm text-muted">
              Claude akan ditanya lagi saat tahap itu dijalankan ulang.
            </p>
          )}
        </details>
      )}
      {tasks.error && <ErrorMessage error={tasks.error} />}
    </section>
  );
}
