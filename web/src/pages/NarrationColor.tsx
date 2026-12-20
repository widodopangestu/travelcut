import { useEffect, useRef, useState, type ChangeEvent } from 'react';
import { Link, useParams } from 'react-router';
import {
  useColorMatch,
  useColorPreview,
  useDeleteNarration,
  useNarration,
  usePatchColor,
  usePlaceNarration,
  useProject,
  useReprocessNarration,
  useUnplaceNarration,
  useUploadNarration,
} from '../api/queries';
import type { DeviceColor, NarrationSection, NarrationSlot, NarrationTake, NoiseFilter } from '../api/types';
import { Badge, ConfirmDialog, EmptyState, ErrorMessage, Loading, PageHeader, Term, Tooltip } from '../components/ui';
import { ProjectTabs } from './Pipeline';
import { formatDuration, recordingExtension, slotOptions, filterOptions, MAX_NARRATION_S } from '../narration';

export function NarrationColorPage() {
  const { id = '' } = useParams();
  const project = useProject(id);
  return (
    <>
      <PageHeader title="Narasi & Warna" page="narasi" />
      <ProjectTabs id={id} current="narasi" status={project.data?.project.status} />
      <Recorder project={id} />
      <Takes project={id} />
      <ColorPanel project={id} />
    </>
  );
}

// ---------------------------------------------------------------- recording

type RecorderState = { kind: 'idle' } | { kind: 'recording'; started: number } | { kind: 'denied'; message: string };

function canRecord() {
  return typeof window !== 'undefined' && window.isSecureContext && !!navigator.mediaDevices?.getUserMedia && typeof MediaRecorder !== 'undefined';
}

function Recorder({ project }: { project: string }) {
  const narration = useNarration(project);
  const upload = useUploadNarration(project);
  const [slot, setSlot] = useState<NarrationSlot>('intro');
  const [label, setLabel] = useState('');
  const [filter, setFilter] = useState<NoiseFilter>('afftdn');
  const [state, setState] = useState<RecorderState>({ kind: 'idle' });
  const [now, setNow] = useState(() => Date.now());
  const recorder = useRef<MediaRecorder | null>(null);
  const fileInput = useRef<HTMLInputElement>(null);
  const rnnoise = narration.data?.rnnoise_available ?? false;

  const send = (blob: Blob, ext: string) => upload.mutate({ blob, ext, slot, label, filter }, { onSuccess: () => setLabel('') });

  useEffect(() => {
    if (state.kind !== 'recording') {
      return;
    }
    const t = setInterval(() => {
      setNow(Date.now());
      if (Date.now() - state.started > MAX_NARRATION_S * 1000) {
        recorder.current?.stop();
      }
    }, 250);
    return () => clearInterval(t);
  }, [state]);

  const start = async () => {
    try {
      const stream = await navigator.mediaDevices.getUserMedia({ audio: { echoCancellation: false, noiseSuppression: false, autoGainControl: true } });
      const rec = new MediaRecorder(stream);
      const chunks: Blob[] = [];
      rec.ondataavailable = (e) => chunks.push(e.data);
      rec.onstop = () => {
        stream.getTracks().forEach((t) => t.stop());
        setState({ kind: 'idle' });
        const blob = new Blob(chunks, { type: rec.mimeType });
        if (blob.size > 0) {
          send(blob, recordingExtension(rec.mimeType));
        }
      };
      recorder.current = rec;
      rec.start();
      setNow(Date.now());
      setState({ kind: 'recording', started: Date.now() });
    } catch {
      setState({
        kind: 'denied',
        message: 'Mikrofon tidak bisa dipakai. Izinkan akses mikrofon untuk situs ini di browser, atau unggah file rekaman dari HP.',
      });
    }
  };

  const pick = (e: ChangeEvent<HTMLInputElement>) => {
    const file = e.target.files?.[0];
    e.target.value = '';
    if (file) {
      send(file, file.name.includes('.') ? (file.name.split('.').pop() ?? '').toLowerCase() : 'webm');
    }
  };

  const recording = state.kind === 'recording';
  return (
    <section className="card mb-5" aria-labelledby="rekam-judul">
      <h2 id="rekam-judul" className="mb-1 font-semibold">
        Rekam narasi
      </h2>
      <p className="mb-3 text-sm text-muted">
        Bicara 5–60 detik di tempat yang tenang, HP 15–20 cm dari mulut. Suaranya dibersihkan dari desis dan disamakan dengan level obrolan
        di klip, lalu bisa ditempatkan di rencana edit. Paling lama {MAX_NARRATION_S / 60} menit per rekaman.
      </p>
      <div className="mb-3 grid gap-3 sm:grid-cols-3">
        <label className="text-sm">
          <span className="mb-1 block font-medium">Untuk bagian</span>
          <select className="input" value={slot} onChange={(e) => setSlot(e.target.value as NarrationSlot)} disabled={recording}>
            {slotOptions.map((o) => (
              <option key={o.value} value={o.value}>
                {o.label}
              </option>
            ))}
          </select>
        </label>
        <label className="text-sm">
          <span className="mb-1 block font-medium">Catatan (opsional)</span>
          <input className="input" value={label} maxLength={60} onChange={(e) => setLabel(e.target.value)} placeholder="mis. sambutan pagi" disabled={recording} />
        </label>
        <label className="text-sm">
          <span className="mb-1 flex items-center gap-1 font-medium">
            Peredam noise
            <Tooltip text="afftdn bekerja di semua komputer. arnndn (RNNoise) lebih kuat untuk angin dan keramaian, tetapi butuh file model .rnnn di folder models.">
              <span aria-hidden="true">ⓘ</span>
            </Tooltip>
          </span>
          <select className="input" value={filter} onChange={(e) => setFilter(e.target.value as NoiseFilter)} disabled={recording}>
            {filterOptions.map((o) => (
              <option key={o.value} value={o.value} disabled={o.value === 'arnndn' && !rnnoise}>
                {o.label}
                {o.value === 'arnndn' && !rnnoise ? ' (model .rnnn belum ada)' : ''}
              </option>
            ))}
          </select>
        </label>
      </div>
      <div className="flex flex-wrap items-center gap-2">
        {canRecord() ? (
          recording ? (
            <button type="button" className="btn btn-danger" onClick={() => recorder.current?.stop()}>
              ■ Berhenti ({formatDuration((now - state.started) / 1000)})
            </button>
          ) : (
            <button type="button" className="btn btn-primary" onClick={() => void start()} disabled={upload.isPending}>
              ● Mulai rekam
            </button>
          )
        ) : (
          <p className="text-sm text-muted" role="note">
            Perekaman langsung butuh alamat https atau localhost. Dari HP lewat mode LAN, buka alamat https-nya; atau unggah file rekaman.
          </p>
        )}
        <button type="button" className="btn" onClick={() => fileInput.current?.click()} disabled={recording || upload.isPending}>
          Unggah file rekaman
        </button>
        <input ref={fileInput} type="file" accept="audio/*,video/webm,.m4a,.wav,.mp3,.ogg,.webm" className="hidden" onChange={pick} aria-label="File rekaman" />
        {upload.isPending && <span className="text-sm text-muted">Membersihkan noise dan menyamakan level…</span>}
      </div>
      {recording && (
        <p className="mt-2 text-sm text-bad" role="status">
          Merekam…
        </p>
      )}
      {state.kind === 'denied' && <ErrorMessage error={new Error(state.message)} title="Tidak bisa merekam" />}
      {upload.error && <ErrorMessage error={upload.error} title="Rekaman tidak bisa diproses" />}
    </section>
  );
}

// ---------------------------------------------------------------- takes and placement

function Takes({ project }: { project: string }) {
  const narration = useNarration(project);
  if (narration.isLoading) {
    return <Loading what="rekaman narasi" />;
  }
  if (narration.error || !narration.data) {
    return <ErrorMessage error={narration.error} />;
  }
  const { takes, sections, reference_lufs: reference } = narration.data;
  return (
    <section className="card mb-5" aria-labelledby="daftar-narasi">
      <h2 id="daftar-narasi" className="mb-1 font-semibold">
        Rekaman ({takes.length})
      </h2>
      {reference !== undefined && (
        <p className="mb-3 text-sm text-muted">
          Level obrolan di klip: {reference.toFixed(1)} <Term name="LUFS" />. Narasi disamakan ke level itu, lalu seluruh video disamakan ke
          −14 LUFS saat render.
        </p>
      )}
      {takes.length === 0 ? (
        <EmptyState title="Belum ada narasi">
          Rekam sambutan pembuka, rekap biaya, atau penutup di atas. Video tetap bisa dirender tanpa narasi.
        </EmptyState>
      ) : sections.length === 0 ? (
        <p className="mb-3 text-sm text-warn" role="note">
          Rencana edit belum ada, jadi narasi belum bisa ditempatkan. Jalankan tahap Rencana edit di halaman{' '}
          <Link className="text-accent underline" to={`/proyek/${project}`}>
            Pipeline
          </Link>
          .
        </p>
      ) : null}
      <ul className="space-y-3">
        {takes.map((t) => (
          <TakeRow key={t.id} project={project} take={t} sections={sections} rnnoise={narration.data.rnnoise_available} />
        ))}
      </ul>
    </section>
  );
}

function TakeRow({ project, take, sections, rnnoise }: { project: string; take: NarrationTake; sections: NarrationSection[]; rnnoise: boolean }) {
  const place = usePlaceNarration(project);
  const unplace = useUnplaceNarration(project);
  const reprocess = useReprocessNarration(project);
  const remove = useDeleteNarration(project);
  // The user's choice while editing; null follows the place the server reports.
  const [choice, setChoice] = useState<{ section: string; position: number } | null>(null);
  const section = choice?.section ?? take.place?.section_id ?? '';
  const position = choice?.position ?? take.place?.position ?? 0;
  const [confirm, setConfirm] = useState(false);

  const current = sections.find((s) => s.id === section);
  // Positions without the take itself, so moving it inside its section counts right.
  const others = current ? current.segments.filter((s) => s.narration_id !== take.id) : [];
  const issues = place.data?.issues ?? [];
  const busy = place.isPending || unplace.isPending || reprocess.isPending || remove.isPending;
  return (
    <li className="rounded-lg border border-line p-3" aria-label={`Narasi ${take.id}`}>
      <div className="mb-2 flex flex-wrap items-center gap-2">
        <strong>{take.slot_label}</strong>
        {take.label && <span className="text-sm text-muted">“{take.label}”</span>}
        <span className="text-sm text-muted">
          {formatDuration(take.duration_s)} · {take.loudness_lufs.toFixed(1)} LUFS
        </span>
        {take.place ? (
          <Badge tone="good">Di rencana: {sections.find((s) => s.id === take.place?.section_id)?.title ?? take.place.section_id}</Badge>
        ) : (
          <Badge tone="neutral">Belum ditempatkan</Badge>
        )}
      </div>
      <audio controls preload="none" src={take.url} className="mb-2 w-full" aria-label={`Putar narasi ${take.id}`} />
      <div className="flex flex-wrap items-end gap-2">
        <label className="text-sm">
          <span className="mb-1 block">Peredam noise</span>
          <select
            className="input"
            value={take.noise_filter}
            disabled={busy}
            onChange={(e) => reprocess.mutate({ take: take.id, filter: e.target.value as NoiseFilter })}
          >
            {filterOptions.map((o) => (
              <option key={o.value} value={o.value} disabled={o.value === 'arnndn' && !rnnoise}>
                {o.label}
              </option>
            ))}
          </select>
        </label>
        {sections.length > 0 && (
          <>
            <label className="text-sm">
              <span className="mb-1 block">Bagian</span>
              <select
                className="input"
                value={section}
                disabled={busy}
                onChange={(e) => setChoice({ section: e.target.value, position: 0 })}
              >
                <option value="">Otomatis ({take.slot_label})</option>
                {sections.map((s) => (
                  <option key={s.id} value={s.id}>
                    {s.title}
                  </option>
                ))}
              </select>
            </label>
            {current && (
              <label className="text-sm">
                <span className="mb-1 block">Posisi</span>
                <select className="input" value={position} disabled={busy} onChange={(e) => setChoice({ section, position: Number(e.target.value) })}>
                  {Array.from({ length: others.length + 1 }, (_, i) => (
                    <option key={i} value={i}>
                      {i === 0 ? 'Paling awal' : i === others.length ? 'Paling akhir' : `Sesudah potongan ${i}`}
                    </option>
                  ))}
                </select>
              </label>
            )}
            <button
              type="button"
              className="btn btn-primary"
              disabled={busy}
              onClick={() =>
                place.mutate(
                  { take: take.id, section_id: section || undefined, position: section ? position : undefined },
                  { onSuccess: () => setChoice(null) },
                )
              }
            >
              {take.place ? 'Pindahkan' : 'Tempatkan'}
            </button>
            {take.place && (
              <button type="button" className="btn" disabled={busy} onClick={() => unplace.mutate(take.id, { onSuccess: () => setChoice(null) })}>
                Keluarkan dari rencana
              </button>
            )}
          </>
        )}
        <button type="button" className="btn btn-danger ml-auto" disabled={busy} onClick={() => setConfirm(true)}>
          Hapus
        </button>
      </div>
      {reprocess.isPending && <p className="mt-2 text-sm text-muted">Memproses ulang…</p>}
      {place.isSuccess && issues.length === 0 && (
        <p className="mt-2 text-sm text-good" role="status">
          Narasi ditempatkan. Panjang bagian lain dirapikan otomatis; render ulang untuk melihat hasilnya.
        </p>
      )}
      {issues.length > 0 && (
        <div className="mt-2 text-sm text-warn" role="status">
          <p>Narasi ditempatkan, tetapi rencana edit masih perlu dicek:</p>
          <ul className="list-disc pl-5">
            {issues.map((i, n) => (
              <li key={n}>{(i as { message?: string }).message}</li>
            ))}
          </ul>
        </div>
      )}
      {[place.error, unplace.error, reprocess.error, remove.error].map((e, i) => e && <ErrorMessage key={i} error={e} />)}
      {confirm && (
        <ConfirmDialog
          title="Hapus rekaman ini?"
          confirmLabel="Hapus"
          danger
          onCancel={() => setConfirm(false)}
          onConfirm={() => {
            setConfirm(false);
            remove.mutate(take.id);
          }}
        >
          Rekaman {take.id} dan segmennya di rencana edit dihapus. Footage tidak disentuh.
        </ConfirmDialog>
      )}
    </li>
  );
}

// ---------------------------------------------------------------- colour between cameras

function ColorPanel({ project }: { project: string }) {
  const color = useColorMatch(project);
  const patch = usePatchColor(project);
  const preview = useColorPreview(project);
  if (color.isLoading) {
    return <Loading what="profil warna" />;
  }
  if (color.error || !color.data) {
    return <ErrorMessage error={color.error} />;
  }
  const match = color.data;
  const devices = match.devices as DeviceColor[];
  return (
    <section className="card mb-5" aria-labelledby="warna-judul">
      <h2 id="warna-judul" className="mb-1 font-semibold">
        Warna antar kamera
      </h2>
      <p className="mb-3 text-sm text-muted">
        Footage dari HP dan kamera aksi biasanya beda warna. Sebelum preset tema dipakai, warna tiap perangkat disamakan dengan satu kamera
        acuan, supaya pergantian potongan tidak terasa loncat.
      </p>
      {devices.length === 0 ? (
        <EmptyState title="Belum ada profil warna">
          Profil warna diukur dari keyframe. Jalankan tahap Analisis di halaman{' '}
          <Link className="text-accent underline" to={`/proyek/${project}`}>
            Pipeline
          </Link>{' '}
          dulu.
        </EmptyState>
      ) : (
        <>
          <div className="mb-3 flex flex-wrap items-end gap-3">
            <label className="flex items-center gap-2 text-sm">
              <input type="checkbox" checked={match.enabled} disabled={patch.isPending} onChange={(e) => patch.mutate({ enabled: e.target.checked })} />
              Samakan warna saat render
            </label>
            <label className="text-sm">
              <span className="mb-1 block">Kamera acuan</span>
              <select
                className="input"
                value={match.reference_device}
                disabled={patch.isPending || devices.length < 2}
                onChange={(e) => patch.mutate({ reference_device: e.target.value })}
              >
                {devices.map((d) => (
                  <option key={d.device} value={d.device}>
                    {d.device}
                  </option>
                ))}
              </select>
            </label>
            <button type="button" className="btn" disabled={preview.isPending} onClick={() => preview.mutate()}>
              {preview.isPending ? 'Membuat pratinjau…' : 'Lihat sebelum/sesudah'}
            </button>
            <button type="button" className="btn" disabled={patch.isPending} onClick={() => patch.mutate({ remeasure: true })}>
              Ukur ulang
            </button>
          </div>
          {devices.length < 2 && <p className="mb-3 text-sm text-muted">Hanya satu perangkat: tidak ada yang perlu disamakan.</p>}
          <table className="mb-3 w-full text-sm">
            <caption className="sr-only">Profil warna per perangkat</caption>
            <thead>
              <tr className="text-left text-muted">
                <th className="py-1">Perangkat</th>
                <th>Klip</th>
                <th>Footage</th>
                <th>Koreksi</th>
              </tr>
            </thead>
            <tbody>
              {devices.map((d) => (
                <tr key={d.device} className="border-t border-line">
                  <td className="py-1">{d.device}</td>
                  <td>{d.clips}</td>
                  <td>{formatDuration(d.footage_s)}</td>
                  <td>
                    {d.device === match.reference_device ? (
                      <Badge tone="accent">Acuan</Badge>
                    ) : d.filter ? (
                      <Badge tone={match.enabled ? 'good' : 'neutral'}>{match.enabled ? 'Disamakan' : 'Tidak dipakai'}</Badge>
                    ) : (
                      <Badge tone="neutral">Sudah mirip</Badge>
                    )}
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        </>
      )}
      {preview.data && (
        <ul className="grid gap-3 md:grid-cols-2" aria-label="Pratinjau warna">
          {preview.data.previews.map((p) => (
            <li key={p.device} className="rounded-lg border border-line p-2">
              <p className="mb-1 text-sm font-medium">{p.device}</p>
              <div className="grid grid-cols-2 gap-2">
                <figure>
                  <img src={`${p.before}?v=${preview.submittedAt}`} alt={`${p.device} sebelum`} className="w-full rounded" />
                  <figcaption className="text-xs text-muted">Sebelum</figcaption>
                </figure>
                <figure>
                  <img src={`${p.after}?v=${preview.submittedAt}`} alt={`${p.device} sesudah`} className="w-full rounded" />
                  <figcaption className="text-xs text-muted">Sesudah{preview.data.active ? '' : ' (penyamaan mati)'}</figcaption>
                </figure>
              </div>
            </li>
          ))}
        </ul>
      )}
      {[patch.error, preview.error].map((e, i) => e && <ErrorMessage key={i} error={e} />)}
    </section>
  );
}
