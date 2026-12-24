import { useEffect, useRef, useState } from 'react';
import { Link, useNavigate, useParams } from 'react-router';
import { useCancelJob, useChangeStatus, useDeleteProject, useJobs, useProject, useProjectLog, useRunStage } from '../api/queries';
import type { Job, JobEvent, ProjectStatus, StageState } from '../api/types';
import { NextStepBox } from '../components/NextStepBox';
import {
  BackLink,
  Badge,
  ConfirmDialog,
  ErrorMessage,
  Loading,
  PageHeader,
  ProgressBar,
  Term,
  Tooltip,
} from '../components/ui';
import { useLiveEvents } from '../hooks/JobEventsContext';
import { estimateRemainingS, formatDuration } from '../hooks/useEta';
import { jobStatusLabel, stageLabel, stages, statusLabel } from '../stages';

export function ProjectTabs({ id, current }: { id: string; current: 'pipeline' | 'klip' | 'rencana' | 'evaluasi' }) {
  const tab = (to: string, label: string, active: boolean) => (
    <Link
      to={to}
      aria-current={active ? 'page' : undefined}
      className={`shrink-0 whitespace-nowrap rounded-t-lg border-b-2 px-3 py-2 text-sm font-medium sm:px-4 ${active ? 'border-accent text-accent' : 'border-transparent hover:border-line'}`}
    >
      {label}
    </Link>
  );
  return (
    <nav aria-label="Bagian proyek" className="mb-5 flex gap-1 overflow-x-auto border-b border-line">
      {tab(`/proyek/${id}/rencana`, 'Rencana Rekam', current === 'rencana')}
      {tab(`/proyek/${id}`, 'Pipeline', current === 'pipeline')}
      {tab(`/proyek/${id}/klip`, 'Klip & Scene', current === 'klip')}
      {tab(`/proyek/${id}/evaluasi`, 'Evaluasi', current === 'evaluasi')}
    </nav>
  );
}

function useNow(active: boolean) {
  const [now, setNow] = useState(() => Date.now());
  useEffect(() => {
    if (!active) {
      return;
    }
    const t = setInterval(() => setNow(Date.now()), 1000);
    return () => clearInterval(t);
  }, [active]);
  return now;
}

// Live view of the running job: progress, message, time left, cancel.
export function ActiveJob({ job, event }: { job: Job; event?: JobEvent }) {
  const cancel = useCancelJob();
  const live = event && event.job_id === job.id ? event : undefined;
  const percent = live?.percent ?? job.percent ?? 0;
  const message = live?.message ?? job.message ?? '';
  const stage = live?.stage ?? job.current_stage ?? job.stage;
  const now = useNow(job.status === 'berjalan');
  const remaining = job.status === 'berjalan' ? estimateRemainingS(job.started_at, percent, now) : null;
  return (
    <section className="card mb-5 space-y-3" aria-label="Pekerjaan berjalan" aria-live="polite">
      <div className="flex flex-wrap items-center gap-2">
        <h2 className="mr-auto font-semibold">
          {job.status === 'antri' ? 'Menunggu giliran' : 'Sedang diproses'}: {stageLabel(stage)}
        </h2>
        <Badge tone="accent">{jobStatusLabel[job.status]}</Badge>
      </div>
      <ProgressBar percent={percent} label={`Progres ${stageLabel(stage)}`} />
      <div className="flex flex-wrap gap-x-4 gap-y-1 text-sm text-muted">
        <span>{Math.round(percent)}%</span>
        {message && <span>{message}</span>}
        {remaining !== null && <span>Perkiraan sisa: ±{formatDuration(remaining)}</span>}
      </div>
      <div className="flex flex-wrap items-center gap-2">
        <button
          type="button"
          className="btn btn-danger"
          disabled={cancel.isPending}
          onClick={() => cancel.mutate(job.id)}
        >
          Batalkan
        </button>
        <span className="text-xs text-muted">
          Anda boleh menutup browser; proses tetap berjalan di server. Hasil yang sudah selesai tidak hilang saat dibatalkan.
        </span>
      </div>
      {cancel.error && <ErrorMessage error={cancel.error} />}
    </section>
  );
}

function StageRow({
  index,
  state,
  project,
  busy,
}: {
  index: number;
  state: StageState | undefined;
  project: string;
  busy: boolean;
}) {
  const info = stages[index];
  const run = useRunStage(project);
  if (!info) {
    return null;
  }
  const done = state?.done ?? false;
  return (
    <li className="flex flex-wrap items-center gap-3 border-b border-line py-3 last:border-b-0">
      <span
        aria-hidden="true"
        className={`flex h-8 w-8 shrink-0 items-center justify-center rounded-full text-sm font-bold ${done ? 'bg-good-soft text-good' : 'bg-surface-2 text-muted'}`}
      >
        {done ? '✓' : index + 1}
      </span>
      <div className="min-w-0 flex-1">
        <p className="font-medium">
          {info.label} <span className="sr-only">{done ? '(selesai)' : '(belum)'}</span>
        </p>
        <p className="text-sm text-muted">{info.hint}</p>
      </div>
      <Tooltip text={done ? 'Ulangi tahap ini (hasil lama diganti)' : 'Jalankan sampai tahap ini; tahap sebelumnya yang belum selesai ikut dijalankan'}>
        <button
          type="button"
          className="btn"
          disabled={busy || run.isPending}
          onClick={() => run.mutate({ stage: info.name, rerun: done })}
        >
          {done ? 'Ulangi' : 'Jalankan'}
        </button>
      </Tooltip>
      {run.error && (
        <div className="w-full">
          <ErrorMessage error={run.error} />
        </div>
      )}
    </li>
  );
}

function LogPanel({ project, active }: { project: string; active: boolean }) {
  const log = useProjectLog(project, active);
  const box = useRef<HTMLPreElement>(null);
  useEffect(() => {
    box.current?.scrollTo?.({ top: box.current.scrollHeight });
  }, [log.data]);
  return (
    <details className="card" open={active}>
      <summary className="cursor-pointer font-semibold">Log proses</summary>
      {log.error && <ErrorMessage error={log.error} />}
      {log.data && log.data.lines.length === 0 && <p className="mt-2 text-sm text-muted">Belum ada log. Log muncul setelah tahap pertama dijalankan.</p>}
      {log.data && log.data.lines.length > 0 && (
        <pre ref={box} className="mt-2 max-h-80 overflow-auto rounded bg-surface-2 p-2 text-xs leading-snug whitespace-pre-wrap">
          {log.data.lines.join('\n')}
        </pre>
      )}
    </details>
  );
}

function History({ project }: { project: string }) {
  const jobs = useJobs(project);
  const finished = (jobs.data?.jobs ?? []).filter((j) => j.status !== 'antri' && j.status !== 'berjalan').slice(0, 8);
  if (finished.length === 0) {
    return null;
  }
  return (
    <section className="card">
      <h2 className="mb-2 font-semibold">Pekerjaan terakhir</h2>
      <ul className="space-y-2 text-sm">
        {finished.map((j) => (
          <li key={j.id} className="flex flex-wrap items-baseline gap-2">
            <Badge tone={j.status === 'selesai' ? 'good' : j.status === 'gagal' ? 'bad' : 'neutral'}>{jobStatusLabel[j.status]}</Badge>
            <span>{stageLabel(j.stage)}</span>
            {j.finished_at && <span className="text-xs text-muted">{new Date(j.finished_at).toLocaleString('id-ID')}</span>}
            {j.status === 'gagal' && j.message && <p className="w-full text-bad">{j.message}</p>}
          </li>
        ))}
      </ul>
    </section>
  );
}

function StatusSelect({ project, status }: { project: string; status: ProjectStatus }) {
  const change = useChangeStatus(project);
  return (
    <div className="flex flex-col items-end">
      <label className="sr-only" htmlFor="project-status">
        Status proyek
      </label>
      <Tooltip text="Siap upload dan Terjadwal hanya bisa dipilih jika laporan kualitas terbaru tidak punya temuan merah.">
        <select
          id="project-status"
          className="input w-auto"
          value={status}
          disabled={change.isPending}
          onChange={(e) => change.mutate(e.target.value as ProjectStatus)}
        >
          {Object.entries(statusLabel).map(([value, label]) => (
            <option key={value} value={value}>
              {label}
            </option>
          ))}
        </select>
      </Tooltip>
      {change.error && (
        <div className="mt-2 max-w-sm">
          <ErrorMessage error={change.error} />
        </div>
      )}
    </div>
  );
}

export function Pipeline() {
  const { id = '' } = useParams();
  const detail = useProject(id);
  const live = useLiveEvents().latest[id];
  const remove = useDeleteProject();
  const navigate = useNavigate();
  const [confirmDelete, setConfirmDelete] = useState(false);

  if (detail.isLoading) {
    return <Loading what="proyek" />;
  }
  if (detail.error || !detail.data) {
    return (
      <>
        <BackLink to="/">Semua proyek</BackLink>
        <ErrorMessage error={detail.error} />
      </>
    );
  }
  const { project, stages: states, active_job: active, renders, shots } = detail.data;
  return (
    <>
      <BackLink to="/">Semua proyek</BackLink>
      <PageHeader title={project.name} page="pipeline">
        <StatusSelect project={id} status={project.status} />
      </PageHeader>
      <ProjectTabs id={id} current="pipeline" />
      {active && <ActiveJob job={active} event={live} />}
      <div className="mb-5">
        <NextStepBox project={project} stages={states} active={active} shots={shots} />
      </div>
      <section className="card mb-5" aria-label="Tahap pipeline">
        <h2 className="mb-1 font-semibold">Tahap</h2>
        <p className="mb-2 text-sm text-muted">
          Tahap berjalan berurutan dan hasilnya disimpan, jadi proses bisa dilanjutkan kapan saja. Klip diputar dari{' '}
          <Term name="proxy" />, bukan file asli.
        </p>
        <ol>
          {stages.map((s, i) => (
            <StageRow key={s.name} index={i} state={states?.find((st) => st.name === s.name)} project={id} busy={!!active} />
          ))}
        </ol>
      </section>
      {renders.length > 0 && (
        <section className="card mb-5">
          <h2 className="mb-2 font-semibold">Video hasil render</h2>
          <ul className="space-y-3">
            {renders.map((r) => (
              <li key={r.output}>
                <p className="text-sm font-medium">{r.preview ? 'Preview (cepat, resolusi kecil)' : 'Video akhir'}</p>
                <video src={r.url} controls preload="metadata" className="mt-1 w-full max-w-2xl rounded-lg bg-black" />
                <a href={r.url} download className="text-sm text-accent underline">
                  Unduh
                </a>
              </li>
            ))}
          </ul>
        </section>
      )}
      <div className="mb-5 grid gap-5 lg:grid-cols-2">
        <LogPanel project={id} active={!!active} />
        <History project={id} />
      </div>
      <section className="card border-bad/40">
        <h2 className="mb-1 font-semibold">Hapus proyek</h2>
        <p className="mb-2 text-sm text-muted">Proyek dipindah ke tempat sampah dan bisa dipulihkan. Footage asli tidak disentuh.</p>
        <button type="button" className="btn btn-danger" disabled={!!active} onClick={() => setConfirmDelete(true)}>
          Pindahkan ke tempat sampah
        </button>
        {remove.error && <ErrorMessage error={remove.error} />}
      </section>
      {confirmDelete && (
        <ConfirmDialog
          title={`Hapus proyek "${project.name}"?`}
          confirmLabel="Pindahkan ke tempat sampah"
          danger
          onCancel={() => setConfirmDelete(false)}
          onConfirm={() =>
            remove.mutate(id, {
              onSuccess: () => void navigate('/'),
              onSettled: () => setConfirmDelete(false),
            })
          }
        >
          Proyek bisa dipulihkan dari tempat sampah di halaman Proyek. Folder footage tidak diubah.
        </ConfirmDialog>
      )}
    </>
  );
}
