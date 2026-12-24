import { useState, type FormEvent } from 'react';
import { Link, useNavigate } from 'react-router';
import { useQuery } from '@tanstack/react-query';
import { api, call } from '../api/client';
import { useCalendar, useCreateProject, useProjects, useRestoreProject, useProject } from '../api/queries';
import type { ProjectSummary, Theme } from '../api/types';
import { FolderPicker } from '../components/FolderPicker';
import { NextStepBox } from '../components/NextStepBox';
import { GentleNotes, RhythmSummary } from './Calendar';
import { Badge, EmptyState, ErrorMessage, Loading, PageHeader, ProgressBar, Term, Tooltip } from '../components/ui';
import { useLiveEvents } from '../hooks/JobEventsContext';
import { stageLabel, statusLabel, themeLabel } from '../stages';

// "Pantai Juli 2026" -> "pantai-juli-2026"
export function projectIdFrom(name: string): string {
  return name
    .toLowerCase()
    .normalize('NFD')
    .replace(/[\u0300-\u036f]/g, '')
    .replace(/[^a-z0-9]+/g, '-')
    .replace(/^-+|-+$/g, '')
    .slice(0, 64);
}

export function NewProjectForm({ onDone }: { onDone: () => void }) {
  const [name, setName] = useState('');
  const [id, setId] = useState('');
  const [idTouched, setIdTouched] = useState(false);
  const [inputs, setInputs] = useState<string[]>([]);
  const [theme, setTheme] = useState<Theme>('pantai');
  const [casual, setCasual] = useState(false);
  const [picking, setPicking] = useState(false);
  const create = useCreateProject();
  const navigate = useNavigate();
  const effectiveId = idTouched ? id : projectIdFrom(name);

  const submit = (e: FormEvent) => {
    e.preventDefault();
    create.mutate(
      { id: effectiveId, name: name || undefined, inputs, theme, casual },
      {
        onSuccess: (project) => {
          onDone();
          void navigate(`/proyek/${project.id}`);
        },
      },
    );
  };

  return (
    <form onSubmit={submit} className="card mb-6 space-y-4" aria-label="Proyek baru">
      <h2 className="text-lg font-semibold">Proyek baru</h2>
      <div className="grid gap-4 sm:grid-cols-2">
        <div>
          <label className="label" htmlFor="np-name">
            Nama proyek
          </label>
          <input
            id="np-name"
            className="input"
            placeholder="Pantai Juli 2026"
            value={name}
            onChange={(e) => setName(e.target.value)}
            required
          />
        </div>
        <div>
          <label className="label" htmlFor="np-id">
            ID proyek{' '}
            <Tooltip text="Nama folder proyek: huruf kecil, angka, dan tanda hubung. Dibuat otomatis dari nama.">
              <span className="cursor-help text-muted" aria-hidden="true">
                ⓘ
              </span>
            </Tooltip>
          </label>
          <input
            id="np-id"
            className="input font-mono"
            value={effectiveId}
            onChange={(e) => {
              setIdTouched(true);
              setId(e.target.value);
            }}
            pattern="[a-z0-9][a-z0-9_-]*"
            required
          />
        </div>
      </div>
      <div>
        <span className="label">Folder footage</span>
        {inputs.length === 0 && (
          <p className="mb-2 text-sm text-muted">Belum ada folder. Pilih folder berisi video dari kamera atau HP.</p>
        )}
        <ul className="mb-2 space-y-1">
          {inputs.map((dir) => (
            <li key={dir} className="flex items-center gap-2 rounded bg-surface-2 px-2 py-1 font-mono text-xs">
              <span className="flex-1 break-all">{dir}</span>
              <button
                type="button"
                className="text-bad"
                aria-label={`Hapus folder ${dir} dari daftar`}
                onClick={() => setInputs(inputs.filter((d) => d !== dir))}
              >
                ✕
              </button>
            </li>
          ))}
        </ul>
        <button type="button" className="btn" onClick={() => setPicking(true)}>
          + Pilih folder
        </button>
        <p className="mt-1 text-xs text-muted">Folder footage hanya dibaca; TravelCut tidak pernah mengubah atau menghapus isinya.</p>
      </div>
      <div className="grid gap-4 sm:grid-cols-2">
        <div>
          <label className="label" htmlFor="np-theme">
            Tema trip
          </label>
          <select id="np-theme" className="input" value={theme} onChange={(e) => setTheme(e.target.value as Theme)}>
            {Object.entries(themeLabel).map(([value, label]) => (
              <option key={value} value={value}>
                {label}
              </option>
            ))}
          </select>
        </div>
        <label className="flex items-center gap-2 self-end pb-3 text-sm">
          <input type="checkbox" className="h-5 w-5" checked={casual} onChange={(e) => setCasual(e.target.checked)} />
          Trip santai (tanpa <Term name="shot list" />)
        </label>
      </div>
      {create.error && <ErrorMessage error={create.error} />}
      <div className="flex justify-end gap-2">
        <button type="button" className="btn" onClick={onDone}>
          Batal
        </button>
        <button type="submit" className="btn btn-primary" disabled={create.isPending || inputs.length === 0 || !effectiveId}>
          Buat proyek
        </button>
      </div>
      {picking && (
        <FolderPicker
          onClose={() => setPicking(false)}
          onPick={(path) => {
            setInputs(inputs.includes(path) ? inputs : [...inputs, path]);
            setPicking(false);
          }}
        />
      )}
    </form>
  );
}

function ProjectCard({ project }: { project: ProjectSummary }) {
  const live = useLiveEvents().latest[project.id];
  const detail = useProject(project.id);
  const active = detail.data?.active_job ?? project.active_job;
  const percent = live && active && live.job_id === active.id ? (live.percent ?? 0) : (active?.percent ?? 0);
  return (
    <li className="card flex flex-col gap-3">
      <div className="flex flex-wrap items-start gap-2">
        <div className="mr-auto">
          <Link to={`/proyek/${project.id}`} className="text-lg font-semibold underline-offset-4 hover:underline">
            {project.name}
          </Link>
          <p className="font-mono text-xs text-muted">{project.id}</p>
        </div>
        <Badge tone="neutral">{themeLabel[project.theme]}</Badge>
        <Badge tone={project.status === 'siap_upload' || project.status === 'tayang' ? 'good' : 'accent'}>
          {statusLabel[project.status]}
        </Badge>
      </div>
      {active && (
        <div>
          <p className="mb-1 text-sm">
            {stageLabel(live?.stage ?? active.current_stage ?? active.stage)}: {Math.round(percent)}%
          </p>
          <ProgressBar percent={percent} label={`Progres ${project.name}`} />
        </div>
      )}
      <NextStepBox project={project} stages={detail.data?.stages} active={active} showPipelineLink />
    </li>
  );
}

function Trash() {
  const trash = useQuery({ queryKey: ['trash'], queryFn: () => call(api.GET('/api/trash')) });
  const restore = useRestoreProject();
  if (!trash.data || trash.data.entries.length === 0) {
    return null;
  }
  return (
    <details className="mt-8">
      <summary className="cursor-pointer text-sm text-muted">Tempat sampah ({trash.data.entries.length})</summary>
      <ul className="mt-2 space-y-2">
        {trash.data.entries.map((e) => (
          <li key={e.entry} className="card flex flex-wrap items-center gap-2 py-2">
            <span className="mr-auto">
              {e.project} <span className="text-xs text-muted">dihapus {new Date(e.deleted_at).toLocaleString('id-ID')}</span>
            </span>
            <button
              type="button"
              className="btn"
              onClick={() => restore.mutate(e.entry, { onSuccess: () => void trash.refetch() })}
            >
              Pulihkan
            </button>
          </li>
        ))}
      </ul>
      {restore.error && <ErrorMessage error={restore.error} />}
    </details>
  );
}

// Video bank, next upload day and up to two gentle reminders; the rest is on the Kalender page.
function RhythmCard() {
  const calendar = useCalendar();
  if (!calendar.data) {
    return null; // the project list matters more than a missing calendar
  }
  return (
    <section className="card mb-6 space-y-3" aria-label="Bank video dan jadwal tayang">
      <div className="flex items-center gap-2">
        <h2 className="mr-auto text-lg font-semibold">Ritme konten</h2>
        <Link to="/kalender" className="btn">
          Buka kalender
        </Link>
      </div>
      <RhythmSummary data={calendar.data} />
      <GentleNotes notes={calendar.data.notes} limit={2} />
    </section>
  );
}

export function Dashboard() {
  const projects = useProjects();
  const [creating, setCreating] = useState(false);
  return (
    <>
      <PageHeader title="Proyek" page="dashboard">
        {!creating && (
          <button type="button" className="btn btn-primary" onClick={() => setCreating(true)}>
            + Proyek baru
          </button>
        )}
      </PageHeader>
      {creating && <NewProjectForm onDone={() => setCreating(false)} />}
      {projects.isLoading && <Loading what="proyek" />}
      {projects.error && <ErrorMessage error={projects.error} />}
      {projects.data && projects.data.projects.length === 0 && !creating && (
        <EmptyState
          title="Belum ada proyek."
          action={
            <button type="button" className="btn btn-primary" onClick={() => setCreating(true)}>
              Buat proyek dari folder footage
            </button>
          }
        >
          Pilih folder footage satu trip untuk mulai. Ingin mencoba dulu? Buka Pengaturan → <em>Tur pertama</em> untuk
          membuat proyek contoh dengan klip fiktif.
        </EmptyState>
      )}
      {projects.data && projects.data.projects.length > 0 && <RhythmCard />}
      {projects.data && projects.data.projects.length > 0 && (
        <ul className="grid gap-4 md:grid-cols-2">
          {projects.data.projects.map((p) => (
            <ProjectCard key={p.id} project={p} />
          ))}
        </ul>
      )}
      <Trash />
    </>
  );
}

