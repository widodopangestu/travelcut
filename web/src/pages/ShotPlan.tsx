import { useMemo, useState, type FormEvent } from 'react';
import { Link, useParams } from 'react-router';
import {
  useBrief,
  useGenerateShotList,
  useLocations,
  useProject,
  useSaveBrief,
  useSaveShotList,
  useShotList,
  useShotTemplates,
} from '../api/queries';
import type { Brief, Member, Project, ShotCategory, ShotItem, ShotList, ShotPriority } from '../api/types';
import { BackLink, Badge, EmptyState, ErrorMessage, Loading, PageHeader, Term } from '../components/ui';
import { useLiveEvents } from '../hooks/JobEventsContext';
import { categoryLabel, dayDate, itemsByDay, longDate, priorityLabel, removable, sunLine } from '../shots';
import { ActiveJob, ProjectTabs } from './Pipeline';

const splitList = (text: string) =>
  text
    .split(',')
    .map((s) => s.trim())
    .filter(Boolean);

const zones = [
  { value: 7, label: 'WIB (UTC+7)' },
  { value: 8, label: 'WITA (UTC+8)' },
  { value: 9, label: 'WIT (UTC+9)' },
];

interface BriefDraft {
  destination: string;
  start_date: string;
  days: number;
  members: Member[];
  activities: string;
  equipment: string;
  location_notes: string;
  subtypes: string[];
  utc_offset_h: number;
  location_id: string;
}

function draftOf(brief: Brief | null | undefined): BriefDraft {
  return {
    destination: brief?.destination ?? '',
    start_date: brief?.start_date ?? '',
    days: brief?.days ?? 2,
    members: brief?.members?.length ? brief.members : [{ name: '', role: '' }],
    activities: (brief?.activities ?? []).join(', '),
    equipment: (brief?.equipment ?? []).join(', '),
    location_notes: brief?.location_notes ?? '',
    subtypes: brief?.subtypes ?? [],
    utc_offset_h: brief?.utc_offset_h ?? 7,
    location_id: brief?.location_id ?? '',
  };
}

function BriefForm({ project, brief, onSaved }: { project: Project; brief: Brief | null; onSaved: () => void }) {
  const [draft, setDraft] = useState<BriefDraft>(() => draftOf(brief));
  const save = useSaveBrief(project.id);
  const templates = useShotTemplates();
  const locations = useLocations();
  const template = templates.data?.templates.find((t) => t.theme === project.theme);
  const set = (patch: Partial<BriefDraft>) => setDraft((d) => ({ ...d, ...patch }));
  const setMember = (i: number, patch: Partial<Member>) =>
    set({ members: draft.members.map((m, j) => (j === i ? { ...m, ...patch } : m)) });

  const submit = (e: FormEvent) => {
    e.preventDefault();
    save.mutate(
      {
        destination: draft.destination.trim(),
        start_date: draft.start_date,
        days: draft.days,
        members: draft.members
          .filter((m) => m.name.trim() || m.role.trim())
          .map((m) => ({ name: m.name.trim(), role: m.role.trim(), ...(m.age !== undefined ? { age: m.age } : {}) })),
        activities: splitList(draft.activities),
        equipment: splitList(draft.equipment),
        location_notes: draft.location_notes.trim(),
        subtypes: draft.subtypes,
        utc_offset_h: draft.utc_offset_h,
        ...(draft.location_id ? { location_id: draft.location_id } : {}),
      },
      { onSuccess: onSaved },
    );
  };

  return (
    <form onSubmit={submit} className="card mb-5 space-y-4" aria-label="Brief trip">
      <div>
        <h2 className="font-semibold">Brief trip</h2>
        <p className="text-sm text-muted">
          Isi sebelum berangkat. Nama anggota hanya disimpan di komputer ini; AI hanya menerima peran dan umur.
        </p>
      </div>
      <div className="grid gap-4 sm:grid-cols-2">
        <label className="block text-sm font-medium">
          Tujuan
          <input
            className="input mt-1 w-full"
            required
            value={draft.destination}
            onChange={(e) => set({ destination: e.target.value })}
            placeholder="Misalnya: Pantai di Gunungkidul"
          />
        </label>
        <div className="grid grid-cols-2 gap-3">
          <label className="block text-sm font-medium">
            Tanggal mulai
            <input
              type="date"
              className="input mt-1 w-full"
              required
              value={draft.start_date}
              onChange={(e) => set({ start_date: e.target.value })}
            />
          </label>
          <label className="block text-sm font-medium">
            Lama (hari)
            <input
              type="number"
              min={1}
              max={60}
              className="input mt-1 w-full"
              required
              value={draft.days}
              onChange={(e) => set({ days: Number(e.target.value) })}
            />
          </label>
        </div>
      </div>
      <fieldset>
        <legend className="text-sm font-medium">Anggota keluarga</legend>
        <ul className="mt-1 space-y-2">
          {draft.members.map((m, i) => (
            <li key={i} className="grid grid-cols-[minmax(0,1fr)_minmax(0,1fr)_5rem_auto] gap-2">
              <input
                className="input"
                aria-label={`Nama anggota ${i + 1}`}
                placeholder="Nama"
                value={m.name}
                onChange={(e) => setMember(i, { name: e.target.value })}
              />
              <input
                className="input"
                aria-label={`Peran anggota ${i + 1}`}
                placeholder="Peran (Ayah, Kakak)"
                value={m.role}
                onChange={(e) => setMember(i, { role: e.target.value })}
              />
              <input
                className="input"
                type="number"
                min={0}
                max={120}
                aria-label={`Umur anggota ${i + 1}`}
                placeholder="Umur"
                value={m.age ?? ''}
                onChange={(e) => setMember(i, { age: e.target.value === '' ? undefined : Number(e.target.value) })}
              />
              <button
                type="button"
                className="btn px-3"
                aria-label={`Hapus anggota ${i + 1}`}
                disabled={draft.members.length === 1}
                onClick={() => set({ members: draft.members.filter((_, j) => j !== i) })}
              >
                ✕
              </button>
            </li>
          ))}
        </ul>
        <button type="button" className="btn mt-2" onClick={() => set({ members: [...draft.members, { name: '', role: '' }] })}>
          + Anggota
        </button>
      </fieldset>
      <div className="grid gap-4 sm:grid-cols-2">
        <label className="block text-sm font-medium">
          Aktivitas yang direncanakan
          <input
            className="input mt-1 w-full"
            value={draft.activities}
            onChange={(e) => set({ activities: e.target.value })}
            placeholder="pisahkan dengan koma: main pasir, snorkeling"
          />
        </label>
        <label className="block text-sm font-medium">
          Peralatan
          <input
            className="input mt-1 w-full"
            value={draft.equipment}
            onChange={(e) => set({ equipment: e.target.value })}
            placeholder="HP, action cam, drone"
          />
        </label>
      </div>
      <label className="block text-sm font-medium">
        Lokasi dari Perpustakaan Lokasi
        <select className="input mt-1 w-full" value={draft.location_id} onChange={(e) => set({ location_id: e.target.value })}>
          <option value="">(tidak dipilih)</option>
          {(locations.data?.locations ?? []).map((l) => (
            <option key={l.id} value={l.id}>
              {l.name}
              {l.latitude === undefined ? ' (belum ada titik peta)' : ''}
            </option>
          ))}
        </select>
        <span className="text-xs text-muted">
          Jika lokasi punya titik peta, jam matahari dan golden hour tiap hari ikut di shot list.{' '}
          <Link to="/lokasi-wisata" className="text-accent underline">
            Kelola lokasi
          </Link>
        </span>
      </label>
      <label className="block text-sm font-medium">
        Catatan lokasi
        <textarea
          className="input mt-1 w-full"
          rows={3}
          value={draft.location_notes}
          onChange={(e) => set({ location_notes: e.target.value })}
          placeholder="Hal yang Anda ketahui: harga tiket, jam buka, spot favorit. AI tidak akan menambah fakta lain."
        />
      </label>
      <div className="grid gap-4 sm:grid-cols-2">
        {template && template.subtypes.length > 0 && (
          <fieldset>
            <legend className="text-sm font-medium">Jenis tempat ({template.name})</legend>
            <p className="text-xs text-muted">Kosongkan agar dipilih otomatis dari aktivitas dan catatan.</p>
            <div className="mt-1 flex flex-wrap gap-2">
              {template.subtypes.map((s) => (
                <label key={s.id} className="flex items-center gap-1 rounded-lg border border-line px-2 py-1 text-sm">
                  <input
                    type="checkbox"
                    checked={draft.subtypes.includes(s.id)}
                    onChange={(e) =>
                      set({
                        subtypes: e.target.checked ? [...draft.subtypes, s.id] : draft.subtypes.filter((x) => x !== s.id),
                      })
                    }
                  />
                  {s.name}
                </label>
              ))}
            </div>
          </fieldset>
        )}
        <label className="block text-sm font-medium">
          Zona waktu lokasi
          <select
            className="input mt-1 w-full"
            value={draft.utc_offset_h}
            onChange={(e) => set({ utc_offset_h: Number(e.target.value) })}
          >
            {zones.map((z) => (
              <option key={z.value} value={z.value}>
                {z.label}
              </option>
            ))}
          </select>
        </label>
      </div>
      {project.theme === 'lainnya' && (
        <p role="note" className="rounded-lg bg-warn-soft p-2 text-sm text-warn">
          Tema proyek ini "lainnya". Template shot list baru ada untuk pantai dan pegunungan; ubah tema saat membuat proyek.
        </p>
      )}
      {save.error && <ErrorMessage error={save.error} title="Brief belum tersimpan" />}
      <button type="submit" className="btn btn-primary" disabled={save.isPending}>
        {save.isPending ? 'Menyimpan…' : 'Simpan brief'}
      </button>
    </form>
  );
}

function ItemEditor({
  item,
  onChange,
  onRemove,
}: {
  item: ShotItem;
  onChange: (patch: Partial<ShotItem>) => void;
  onRemove: () => void;
}) {
  return (
    <li className="space-y-2 border-b border-line py-3 last:border-b-0">
      <div className="flex flex-wrap items-center gap-2">
        <Badge tone={item.priority === 'wajib' ? 'accent' : 'neutral'}>{priorityLabel[item.priority]}</Badge>
        <Badge tone="neutral">{categoryLabel[item.category]}</Badge>
        <span className="text-xs text-muted">
          min. {item.min_duration_s} dtk · {item.orientation}
        </span>
        {item.checked && <Badge tone="good">Dicentang di lokasi</Badge>}
        <span className="ml-auto" />
        {!item.template_item && (
          <select
            className="input py-1 text-sm"
            aria-label={`Prioritas ${item.description}`}
            value={item.priority}
            onChange={(e) => onChange({ priority: e.target.value as ShotPriority })}
          >
            {(['wajib', 'bagus', 'opsional'] as const).map((p) => (
              <option key={p} value={p}>
                {priorityLabel[p]}
              </option>
            ))}
          </select>
        )}
        {removable(item) && (
          <button type="button" className="btn px-3 py-1 text-sm" onClick={onRemove} aria-label={`Hapus shot ${item.description}`}>
            Hapus
          </button>
        )}
      </div>
      <input
        className="input w-full"
        aria-label="Deskripsi shot"
        value={item.description}
        onChange={(e) => onChange({ description: e.target.value })}
      />
      <input
        className="input w-full text-sm"
        aria-label="Tips merekam"
        value={item.tips}
        onChange={(e) => onChange({ tips: e.target.value })}
        placeholder="Tips merekam"
      />
    </li>
  );
}

function AddShot({ day, onAdd }: { day: number; onAdd: (item: ShotItem) => void }) {
  const [text, setText] = useState('');
  const [category, setCategory] = useState<ShotCategory>('detail');
  return (
    <div className="mt-2 flex flex-wrap gap-2">
      <input
        className="input min-w-0 flex-1"
        aria-label={`Shot baru hari ke-${day}`}
        placeholder="Tambah shot sendiri…"
        value={text}
        onChange={(e) => setText(e.target.value)}
      />
      <select
        className="input"
        aria-label={`Jenis shot baru hari ke-${day}`}
        value={category}
        onChange={(e) => setCategory(e.target.value as ShotCategory)}
      >
        {Object.entries(categoryLabel).map(([value, label]) => (
          <option key={value} value={value}>
            {label}
          </option>
        ))}
      </select>
      <button
        type="button"
        className="btn"
        disabled={text.trim().length < 3}
        onClick={() => {
          onAdd({
            id: `h${day}-sendiri-${Date.now().toString(36)}`,
            day,
            story_section: 'spot',
            category,
            priority: 'bagus',
            min_duration_s: 4,
            orientation: 'horizontal',
            description: text.trim(),
            tips: '',
            status: 'belum',
            matched_clips: [],
          });
          setText('');
        }}
      >
        Tambah
      </button>
    </div>
  );
}

function ShotListEditor({ project, list, brief }: { project: string; list: ShotList; brief: Brief | null }) {
  const [base, setBase] = useState(list);
  const [draft, setDraft] = useState(list);
  const save = useSaveShotList(project);
  const dirty = useMemo(() => JSON.stringify(draft) !== JSON.stringify(base), [draft, base]);
  if (list !== base) {
    // A newer list arrived (ticks from a phone, an evaluation): take it unless the user is editing;
    // then saving is refused with a clear message (revision check) instead of losing either side.
    setBase(list);
    if (!dirty) {
      setDraft(list);
    }
  }
  const days = itemsByDay(draft.items);
  const update = (id: string, patch: Partial<ShotItem>) =>
    setDraft((d) => ({ ...d, items: d.items.map((i) => (i.id === id ? { ...i, ...patch } : i)) }));

  return (
    <section className="card mb-5" aria-label="Shot list">
      <div className="mb-3 flex flex-wrap items-center gap-2">
        <h2 className="mr-auto font-semibold">
          <Term name="shot list">Shot list</Term> · {draft.items.length} shot
        </h2>
        <Link to={`/lokasi/${project}`} className="btn btn-primary">
          Buka mode Di Lokasi
        </Link>
        <a href={`/api/projects/${encodeURIComponent(project)}/shotlist/export`} download={`shotlist-${project}.md`} className="btn">
          Unduh checklist
        </a>
      </div>
      {draft.warnings && draft.warnings.length > 0 && (
        <ul className="mb-3 space-y-1 rounded-lg bg-warn-soft p-2 text-sm text-warn" role="note">
          {draft.warnings.map((w) => (
            <li key={w}>{w}</li>
          ))}
        </ul>
      )}
      {[...days.entries()].map(([day, items]) => (
        <div key={day} className="mb-4">
          <h3 className="font-medium">
            Hari ke-{day} <span className="text-sm font-normal text-muted">{longDate(dayDate(brief, day))}</span>
          </h3>
          {sunLine(draft.sun?.find((s) => s.day === day)) && (
            <p className="text-sm text-muted">☀ {sunLine(draft.sun?.find((s) => s.day === day))}</p>
          )}
          <ul>
            {items.map((item) => (
              <ItemEditor
                key={item.id}
                item={item}
                onChange={(patch) => update(item.id, patch)}
                onRemove={() => setDraft((d) => ({ ...d, items: d.items.filter((i) => i.id !== item.id) }))}
              />
            ))}
          </ul>
          <AddShot day={day} onAdd={(item) => setDraft((d) => ({ ...d, items: [...d.items, item] }))} />
        </div>
      ))}
      {save.error && <ErrorMessage error={save.error} title="Perubahan belum tersimpan" />}
      <div className="sticky bottom-0 flex flex-wrap gap-2 bg-surface py-2">
        <button type="button" className="btn btn-primary" disabled={!dirty || save.isPending} onClick={() => save.mutate(draft)}>
          {save.isPending ? 'Menyimpan…' : 'Simpan perubahan'}
        </button>
        <button type="button" className="btn" disabled={!dirty} onClick={() => setDraft(base)}>
          Batalkan perubahan
        </button>
      </div>
      {(list.tech_tips?.length || list.safety?.length) && (
        <div className="mt-3 grid gap-3 sm:grid-cols-2">
          {list.tech_tips && list.tech_tips.length > 0 && (
            <details className="rounded-lg border border-line p-2">
              <summary className="cursor-pointer font-medium">Tips teknis</summary>
              <ul className="mt-2 list-disc space-y-1 pl-5 text-sm">
                {list.tech_tips.map((t) => (
                  <li key={t}>{t}</li>
                ))}
              </ul>
            </details>
          )}
          {list.safety && list.safety.length > 0 && (
            <details className="rounded-lg border border-line p-2" open>
              <summary className="cursor-pointer font-medium">Keselamatan</summary>
              <ul className="mt-2 list-disc space-y-1 pl-5 text-sm">
                {list.safety.map((t) => (
                  <li key={t}>{t}</li>
                ))}
              </ul>
            </details>
          )}
        </div>
      )}
    </section>
  );
}

export function ShotPlan() {
  const { id = '' } = useParams();
  const detail = useProject(id);
  const hasBrief = detail.data?.shots?.has_brief ?? false;
  const brief = useBrief(id, hasBrief);
  const hasList = detail.data?.shots?.has_shotlist ?? false;
  const shotlist = useShotList(id, hasList);
  const generate = useGenerateShotList(id);
  const [noAi, setNoAi] = useState(false);
  const [editBrief, setEditBrief] = useState(false);
  const live = useLiveEvents().latest[id];

  if (detail.isPending || (hasBrief && brief.isPending)) {
    return <Loading what="rencana rekam" />;
  }
  if (detail.error || !detail.data) {
    return (
      <>
        <BackLink to="/">Semua proyek</BackLink>
        <ErrorMessage error={detail.error} />
      </>
    );
  }
  const project = detail.data.project;
  const active = detail.data.active_job;
  const making = active?.stage === 'shotlist';
  const showForm = !brief.data || editBrief;
  return (
    <>
      <BackLink to="/">Semua proyek</BackLink>
      <PageHeader title={`Rencana Rekam · ${project.name}`} page="rencana" />
      <ProjectTabs id={id} current="rencana" />
      {brief.error && <ErrorMessage error={brief.error} />}
      {showForm ? (
        <BriefForm project={project} brief={brief.data ?? null} onSaved={() => setEditBrief(false)} />
      ) : (
        <section className="card mb-5 flex flex-wrap items-center gap-3" aria-label="Brief trip">
          <div className="mr-auto min-w-0">
            <h2 className="font-semibold">{brief.data?.destination}</h2>
            <p className="text-sm text-muted">
              {brief.data?.days} hari mulai {longDate(brief.data?.start_date ?? '')} · {brief.data?.members.length} anggota
            </p>
          </div>
          <button type="button" className="btn" onClick={() => setEditBrief(true)}>
            Ubah brief
          </button>
        </section>
      )}
      {active && <ActiveJob job={active} event={live} />}
      {brief.data && !making && (
        <section className="card mb-5 space-y-2" aria-label="Buat shot list">
          {shotlist.data?.brief_changed && (
            <p role="alert" className="rounded-lg bg-warn-soft p-2 text-sm text-warn">
              Brief sudah diubah sejak shot list dibuat. Buat ulang agar shot list sesuai; centang yang sudah ada tetap
              dibawa.
            </p>
          )}
          <p className="text-sm text-muted">
            {hasList
              ? 'Membuat ulang mengganti shot list dengan versi baru dari brief. Versi lama disimpan sebagai cadangan.'
              : 'TravelCut menyusun daftar shot dari template tema proyek, lalu AI menyesuaikannya dengan brief Anda.'}
          </p>
          <div className="flex flex-wrap items-center gap-3">
            <button type="button" className="btn btn-primary" disabled={generate.isPending || !!active} onClick={() => generate.mutate(noAi)}>
              {hasList ? 'Buat ulang shot list' : 'Buat shot list'}
            </button>
            <label className="flex items-center gap-2 text-sm">
              <input type="checkbox" checked={noAi} onChange={(e) => setNoAi(e.target.checked)} />
              Tanpa AI (template saja, cepat)
            </label>
          </div>
          {generate.error && <ErrorMessage error={generate.error} />}
        </section>
      )}
      {!brief.data && (
        <EmptyState title="Belum ada shot list">
          Isi brief trip di atas lalu simpan. Setelah itu tekan <strong>Buat shot list</strong>, dan buka mode Di Lokasi di HP
          saat berangkat.
        </EmptyState>
      )}
      {shotlist.error && <ErrorMessage error={shotlist.error} />}
      {shotlist.data && (
        <ShotListEditor project={id} list={shotlist.data.shotlist} brief={brief.data ?? null} />
      )}
    </>
  );
}
