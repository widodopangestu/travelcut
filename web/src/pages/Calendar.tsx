import { useState, type DragEvent, type FormEvent } from 'react';
import { Link } from 'react-router';
import { todayLocal, useAddWork, useCalendar, useMoveProject, usePatchProject, useProjects } from '../api/queries';
import type { CalendarResponse, GentleNote, ProjectStatus, ProjectSummary, WorkStep } from '../api/types';
import {
  dayLabel,
  eventLabel,
  eventsOn,
  kanbanColumns,
  monthTitle,
  monthWeeks,
  shiftMonth,
  slotLabel,
  weekdayNames,
  weekdayShort,
} from '../calendar';
import { StatusChanger } from '../components/StatusChanger';
import { WorkChart } from '../components/WorkChart';
import { Badge, EmptyState, ErrorMessage, Loading, PageHeader, Term } from '../components/ui';
import { statusLabel, themeLabel } from '../stages';

const noteIcon: Record<GentleNote['kind'], string> = {
  bank: '📦',
  footage: '🎞',
  jadwal_lewat: '📅',
  slot: '🗓',
  ritme: '🌿',
  evaluasi: '💬',
};

export function GentleNotes({ notes, limit }: { notes: GentleNote[]; limit?: number }) {
  const shown = limit ? notes.slice(0, limit) : notes;
  if (shown.length === 0) {
    return <p className="text-sm text-muted">Tidak ada pengingat. Ritmenya aman; nikmati liburannya.</p>;
  }
  return (
    <ul className="space-y-2" aria-label="Pengingat lembut">
      {shown.map((n) => (
        <li key={n.id} className="flex gap-2 rounded-lg bg-surface-2 px-3 py-2 text-sm">
          <span aria-hidden="true">{noteIcon[n.kind]}</span>
          <span className="flex-1">
            {n.message}
            {n.project && (
              <>
                {' '}
                <Link className="underline" to={`/proyek/${n.project}`}>
                  Buka proyek
                </Link>
              </>
            )}
            {n.kind === 'evaluasi' && (
              <>
                {' '}
                <Link className="underline" to="/evaluasi-3-bulanan">
                  Mulai evaluasi
                </Link>
              </>
            )}
          </span>
        </li>
      ))}
    </ul>
  );
}

// Bank, next upload slot and this year's count; shared with the Dashboard.
export function RhythmSummary({ data }: { data: CalendarResponse }) {
  const { bank, rhythm } = data;
  const next = rhythm.next_slot;
  const nextProject = next?.project ? bank.videos.find((v) => v.project === next.project) : undefined;
  return (
    <dl className="grid gap-3 sm:grid-cols-3">
      <div className="rounded-lg bg-surface-2 p-3">
        <dt className="text-sm text-muted">
          <Term name="Bank video" />
        </dt>
        <dd className="text-2xl font-bold">
          {bank.count} <span className="text-sm font-normal text-muted">siap tayang (patokan {bank.min})</span>
        </dd>
      </div>
      <div className="rounded-lg bg-surface-2 p-3">
        <dt className="text-sm text-muted">Jadwal tayang berikutnya</dt>
        <dd className="font-semibold">
          {next ? dayLabel(next.date, true) : '–'}
          <span className="block text-sm font-normal text-muted">
            {next?.state === 'terisi' ? (nextProject?.name ?? next.project ?? 'sudah ada video') : 'slot masih kosong'}
          </span>
        </dd>
      </div>
      <div className="rounded-lg bg-surface-2 p-3">
        <dt className="text-sm text-muted">Tayang tahun ini</dt>
        <dd className="font-semibold">
          {rhythm.published_this_year} dari {rhythm.yearly_target} video
          <span className="block text-sm font-normal text-muted">
            {rhythm.published_this_year >= rhythm.expected_by_now
              ? 'Sesuai ritme.'
              : 'Santai saja: targetnya proses, bukan angka.'}
          </span>
        </dd>
      </div>
    </dl>
  );
}

function MonthView({ data, month, onMonth }: { data: CalendarResponse; month: string; onMonth: (m: string) => void }) {
  const weeks = monthWeeks(month);
  const slotOn = (day: string) => data.slots.find((s) => s.date === day);
  const agenda = [
    ...data.slots.map((s) => ({ date: s.date, text: slotLabel[s.state] + (s.project ? ` (${s.project})` : '') })),
    ...data.events.map((e) => ({
      date: e.date,
      text: `${eventLabel[e.kind]}: ${e.name} (${e.detail})${e.end ? `, sampai ${dayLabel(e.end)}` : ''}`,
    })),
  ].sort((a, b) => a.date.localeCompare(b.date));
  return (
    <section aria-label="Kalender bulanan" className="card space-y-3">
      <div className="flex items-center gap-2">
        <button type="button" className="btn" onClick={() => onMonth(shiftMonth(month, -1))} aria-label="Bulan sebelumnya">
          ◀
        </button>
        <h2 className="flex-1 text-center text-lg font-semibold">{monthTitle(month)}</h2>
        <button type="button" className="btn" onClick={() => onMonth(shiftMonth(month, 1))} aria-label="Bulan berikutnya">
          ▶
        </button>
      </div>
      <table className="w-full table-fixed border-collapse text-xs">
        <caption className="sr-only">
          Kalender {monthTitle(month)}. Agenda lengkap ada di daftar di bawahnya.
        </caption>
        <thead>
          <tr>
            {weekdayShort.map((d, i) => (
              <th key={d} scope="col" className="py-1 font-medium text-muted">
                <abbr title={weekdayNames[(i + 1) % 7]} className="no-underline">
                  {d}
                </abbr>
              </th>
            ))}
          </tr>
        </thead>
        <tbody>
          {weeks.map((week, w) => (
            <tr key={w}>
              {week.map((day, i) => {
                if (!day) {
                  return <td key={i} className="h-14 border border-line/40 bg-surface-2/40" />;
                }
                const slot = slotOn(day);
                const events = eventsOn(day, data.events);
                const today = day === data.today;
                return (
                  <td key={day} className={`h-14 border border-line/60 p-1 align-top ${today ? 'bg-accent-soft' : ''}`}>
                    <span className={`block ${today ? 'font-bold text-accent' : ''}`}>
                      {Number(day.slice(8))}
                      {today && <span className="sr-only"> (hari ini)</span>}
                    </span>
                    {slot && (
                      <span
                        title={slotLabel[slot.state]}
                        className={`mt-0.5 block truncate rounded px-0.5 ${
                          slot.state === 'kosong' ? 'border border-dashed border-accent text-accent' : 'bg-accent text-accent-ink'
                        }`}
                      >
                        ▶<span className="hidden sm:inline"> slot</span>
                      </span>
                    )}
                    {events.map((e) => (
                      <span
                        key={`${e.kind}-${e.project}`}
                        title={`${eventLabel[e.kind]}: ${e.name}`}
                        className={`mt-0.5 block truncate rounded px-0.5 ${
                          e.kind === 'trip' ? 'bg-surface-2' : 'bg-good-soft text-good'
                        }`}
                      >
                        {e.kind === 'trip' ? '⛰' : '✓'}
                        <span className="hidden sm:inline"> {e.name}</span>
                      </span>
                    ))}
                  </td>
                );
              })}
            </tr>
          ))}
        </tbody>
      </table>
      <div>
        <h3 className="mb-1 font-semibold">Agenda {monthTitle(month)}</h3>
        {agenda.length === 0 ? (
          <p className="text-sm text-muted">Belum ada trip atau jadwal tayang bulan ini.</p>
        ) : (
          <ul className="space-y-1 text-sm">
            {agenda.map((a, i) => (
              <li key={i}>
                <span className="font-medium">{dayLabel(a.date)}</span> · {a.text}
              </li>
            ))}
          </ul>
        )}
      </div>
    </section>
  );
}

function ScheduleForm({ project, onDone }: { project: ProjectSummary; onDone: () => void }) {
  const patch = usePatchProject(project.id);
  const [tripStart, setTripStart] = useState(project.trip_start ?? '');
  const [tripEnd, setTripEnd] = useState(project.trip_end ?? '');
  const [upload, setUpload] = useState(project.upload_date ?? '');
  const [type, setType] = useState(project.trip_type);
  const id = `jadwal-${project.id}`;
  const submit = (e: FormEvent) => {
    e.preventDefault();
    patch.mutate(
      { trip_start: tripStart || null, trip_end: tripEnd || null, upload_date: upload || null, trip_type: type },
      { onSuccess: onDone },
    );
  };
  return (
    <form onSubmit={submit} className="mt-2 space-y-2 rounded-lg bg-surface-2 p-2" aria-label={`Jadwal ${project.name}`}>
      <div className="grid grid-cols-2 gap-2">
        <div>
          <label className="label" htmlFor={`${id}-mulai`}>
            Trip mulai
          </label>
          <input id={`${id}-mulai`} type="date" className="input" value={tripStart} onChange={(e) => setTripStart(e.target.value)} />
        </div>
        <div>
          <label className="label" htmlFor={`${id}-selesai`}>
            Trip selesai
          </label>
          <input id={`${id}-selesai`} type="date" className="input" value={tripEnd} onChange={(e) => setTripEnd(e.target.value)} />
        </div>
        <div>
          <label className="label" htmlFor={`${id}-tayang`}>
            Tanggal tayang
          </label>
          <input id={`${id}-tayang`} type="date" className="input" value={upload} onChange={(e) => setUpload(e.target.value)} />
        </div>
        <div>
          <label className="label" htmlFor={`${id}-tipe`}>
            Tipe trip
          </label>
          <select id={`${id}-tipe`} className="input" value={type} onChange={(e) => setType(e.target.value as typeof type)}>
            <option value="syuting_penuh">Syuting penuh</option>
            <option value="santai">Santai (Shorts saja)</option>
          </select>
        </div>
      </div>
      {patch.error && <ErrorMessage error={patch.error} />}
      <div className="flex gap-2">
        <button type="submit" className="btn btn-primary" disabled={patch.isPending}>
          Simpan jadwal
        </button>
        <button type="button" className="btn" onClick={onDone}>
          Batal
        </button>
      </div>
    </form>
  );
}

function BoardCard({ project }: { project: ProjectSummary }) {
  const [editing, setEditing] = useState(false);
  return (
    <li
      className="rounded-lg border border-line bg-surface p-2 text-sm"
      draggable
      onDragStart={(e) => {
        e.dataTransfer.setData('text/plain', project.id);
        e.dataTransfer.effectAllowed = 'move';
      }}
    >
      <Link to={`/proyek/${project.id}`} className="font-semibold underline-offset-4 hover:underline">
        {project.name}
      </Link>
      <div className="mt-1 flex flex-wrap gap-1">
        <Badge tone="neutral">{themeLabel[project.theme]}</Badge>
        {project.trip_type === 'santai' && <Badge tone="accent">Trip santai</Badge>}
      </div>
      <p className="mt-1 text-xs text-muted">
        {project.trip_start ? `Trip ${dayLabel(project.trip_start)}` : 'Tanggal trip belum diisi'}
        {project.upload_date ? ` · tayang ${dayLabel(project.upload_date)}` : ''}
      </p>
      <div className="mt-2">
        <StatusChanger project={project.id} status={project.status} uploadDate={project.upload_date} compact />
      </div>
      {editing ? (
        <ScheduleForm project={project} onDone={() => setEditing(false)} />
      ) : (
        <button type="button" className="mt-2 text-xs underline" onClick={() => setEditing(true)}>
          Atur jadwal & tipe trip
        </button>
      )}
    </li>
  );
}

function Board({ projects }: { projects: ProjectSummary[] }) {
  const move = useMoveProject();
  const [over, setOver] = useState<ProjectStatus | null>(null);
  const [hint, setHint] = useState('');
  const drop = (status: ProjectStatus) => (e: DragEvent) => {
    e.preventDefault();
    setOver(null);
    const project = projects.find((p) => p.id === e.dataTransfer.getData('text/plain'));
    if (!project || project.status === status) {
      return;
    }
    if (status === 'terjadwal' && !project.upload_date) {
      setHint(`Pilih dulu tanggal tayang ${project.name}: buka menu status di kartunya lalu pilih Terjadwal.`);
      return;
    }
    setHint('');
    move.mutate({ project: project.id, status });
  };
  if (projects.length === 0) {
    return (
      <EmptyState title="Belum ada proyek" action={<Link className="btn btn-primary" to="/">Buat proyek</Link>}>
        Papan ini menampilkan setiap proyek per status, dari rencana sampai tayang.
      </EmptyState>
    );
  }
  return (
    <section aria-label="Papan status proyek" className="space-y-2">
      <p className="text-sm text-muted">
        Geser kartu ke kolom lain, atau ubah statusnya lewat menu di kartu (lebih mudah di HP).
      </p>
      {hint && (
        <p role="status" className="rounded-lg bg-warn-soft px-3 py-2 text-sm text-warn">
          {hint}
        </p>
      )}
      {move.error && <ErrorMessage error={move.error} title="Status tidak diubah" />}
      <div className="flex gap-3 overflow-x-auto pb-2">
        {kanbanColumns.map((status) => {
          const cards = projects.filter((p) => p.status === status);
          return (
            <div
              key={status}
              role="group"
              aria-label={`${statusLabel[status]} (${cards.length})`}
              className={`w-60 shrink-0 rounded-xl border p-2 ${over === status ? 'border-accent bg-accent-soft' : 'border-line bg-surface-2/60'}`}
              onDragOver={(e) => {
                e.preventDefault();
                setOver(status);
              }}
              onDragLeave={() => setOver(null)}
              onDrop={drop(status)}
            >
              <h3 className="mb-2 font-semibold">
                {statusLabel[status]} <span className="text-sm font-normal text-muted">{cards.length}</span>
              </h3>
              <ul className="space-y-2">
                {cards.map((p) => (
                  <BoardCard key={p.id} project={p} />
                ))}
              </ul>
            </div>
          );
        })}
      </div>
    </section>
  );
}

function AddWorkForm({ projects, steps }: { projects: ProjectSummary[]; steps: WorkStep[] }) {
  const [project, setProject] = useState(projects[0]?.id ?? '');
  const [step, setStep] = useState(steps[0]?.id ?? 'lainnya');
  const [minutes, setMinutes] = useState(30);
  const [date, setDate] = useState(todayLocal());
  const [done, setDone] = useState('');
  const add = useAddWork(project);
  if (projects.length === 0) {
    return null;
  }
  return (
    <form
      className="space-y-2"
      aria-label="Catat kerja manual"
      onSubmit={(e) => {
        e.preventDefault();
        setDone('');
        add.mutate({ step, minutes, date }, { onSuccess: () => setDone(`${minutes} menit dicatat.`) });
      }}
    >
      <h3 className="font-semibold">Catat kerja di luar TravelCut</h3>
      <p className="text-sm text-muted">
        Misalnya merekam narasi, membalas komentar, atau upload di YouTube Studio.
      </p>
      <div className="grid gap-2 sm:grid-cols-4">
        <div>
          <label className="label" htmlFor="work-project">
            Proyek
          </label>
          <select id="work-project" className="input" value={project} onChange={(e) => setProject(e.target.value)}>
            {projects.map((p) => (
              <option key={p.id} value={p.id}>
                {p.name}
              </option>
            ))}
          </select>
        </div>
        <div>
          <label className="label" htmlFor="work-step">
            Langkah
          </label>
          <select id="work-step" className="input" value={step} onChange={(e) => setStep(e.target.value)}>
            {steps.map((s) => (
              <option key={s.id} value={s.id}>
                {s.label}
              </option>
            ))}
          </select>
        </div>
        <div>
          <label className="label" htmlFor="work-minutes">
            Menit
          </label>
          <input
            id="work-minutes"
            type="number"
            min={1}
            max={1440}
            className="input"
            value={minutes}
            onChange={(e) => setMinutes(Number(e.target.value))}
          />
        </div>
        <div>
          <label className="label" htmlFor="work-date">
            Tanggal
          </label>
          <input id="work-date" type="date" className="input" value={date} onChange={(e) => setDate(e.target.value)} />
        </div>
      </div>
      {add.error && <ErrorMessage error={add.error} />}
      <div className="flex items-center gap-3">
        <button type="submit" className="btn btn-primary" disabled={add.isPending || !project}>
          Catat
        </button>
        {done && (
          <span role="status" className="text-sm text-good">
            {done}
          </span>
        )}
      </div>
    </form>
  );
}

function WorkView({ data, projects }: { data: CalendarResponse; projects: ProjectSummary[] }) {
  const { work } = data;
  return (
    <section aria-label="Jam kerja" className="card space-y-4">
      <div>
        <h2 className="text-lg font-semibold">Jam kerja per video</h2>
        <p className="text-sm text-muted">
          {work.avg_hours !== undefined
            ? `Rata-rata ${String(work.avg_hours).replace('.', ',')} jam kerja manual per video dari ${work.counted} video tayang (target ${work.target_hours} jam).`
            : `Rata-rata muncul setelah ada video tayang yang waktu kerjanya tercatat. Target: ${work.target_hours} jam per video.`}
        </p>
      </div>
      <WorkChart work={work} steps={data.steps} />
      <AddWorkForm projects={projects} steps={data.steps} />
      <p className="text-xs text-muted">
        Waktu aktif di halaman proyek dicatat otomatis per langkah (hanya di komputer ini). Bisa dimatikan di Pengaturan.
      </p>
    </section>
  );
}

type View = 'bulan' | 'papan' | 'jam';
const viewLabel: Record<View, string> = { bulan: 'Bulan', papan: 'Papan status', jam: 'Jam kerja' };

export function CalendarPage() {
  const [month, setMonth] = useState(() => todayLocal().slice(0, 7));
  const [view, setView] = useState<View>('bulan');
  const calendar = useCalendar(month);
  const projects = useProjects();
  return (
    <>
      <PageHeader title="Kalender konten" page="kalender">
        <Link to="/evaluasi-3-bulanan" className="btn">
          Evaluasi 3 bulanan
        </Link>
      </PageHeader>
      {calendar.isLoading && <Loading what="kalender" />}
      {calendar.error && <ErrorMessage error={calendar.error} />}
      {calendar.data && (
        <div className="space-y-5">
          <section className="card space-y-3" aria-label="Ritme konten">
            <RhythmSummary data={calendar.data} />
            <GentleNotes notes={calendar.data.notes} />
            <p className="text-xs text-muted">
              Ritme: 1 video panjang tiap {calendar.data.rhythm.cycle_days} hari, tayang hari{' '}
              {weekdayNames[calendar.data.rhythm.upload_weekday]}, plus {calendar.data.rhythm.shorts_per_cycle} Shorts.{' '}
              <Link className="underline" to="/pengaturan#set-ritme">
                Ubah ritme
              </Link>
            </p>
          </section>
          <div role="tablist" aria-label="Tampilan kalender" className="flex gap-1">
            {(Object.keys(viewLabel) as View[]).map((v) => (
              <button
                key={v}
                type="button"
                role="tab"
                aria-selected={view === v}
                className={`rounded-lg px-3 py-2 text-sm font-medium ${view === v ? 'bg-accent-soft text-accent' : 'hover:bg-surface-2'}`}
                onClick={() => setView(v)}
              >
                {viewLabel[v]}
              </button>
            ))}
          </div>
          {view === 'bulan' && <MonthView data={calendar.data} month={month} onMonth={setMonth} />}
          {view === 'papan' && <Board projects={projects.data?.projects ?? []} />}
          {view === 'jam' && <WorkView data={calendar.data} projects={projects.data?.projects ?? []} />}
        </div>
      )}
    </>
  );
}
