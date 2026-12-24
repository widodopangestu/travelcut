import { useEffect, useRef, useState, type ChangeEvent, type FormEvent, type KeyboardEvent } from 'react';
import { useSearchParams } from 'react-router';
import { useMusic, useMusicTask, usePatchTrack, useUploadMusic, useUploadProof } from '../api/queries';
import type { MoodStock, MusicBank, MusicJob, MusicSource, MusicTrack, SongSearchList, StoryPart } from '../api/types';
import { Badge, EmptyState, ErrorMessage, Loading, PageHeader, ProgressBar, Term, Tooltip } from '../components/ui';
import {
  creditTemplate,
  durationText,
  emptyFilter,
  filterTracks,
  licenseExamples,
  licenseState,
  licenseStateLabel,
  moodLabel,
  musicFileUrl,
  vocalText,
  waveformBars,
  type TrackFilter,
} from '../music';

const jobLabel: Record<string, string> = { impor: 'Impor lagu', label: 'Label mood', saran: 'Saran lagu' };

const originLabel = { ai: 'Label dari AI', aturan: 'Label dari pengukuran', pengguna: 'Dikoreksi pengguna' } as const;

const fixed1 = (n: number) => n.toFixed(1).replace('.', ',');

// ---------------------------------------------------------------- background work

function JobBanner({ job }: { job?: MusicJob }) {
  if (!job) {
    return null;
  }
  if (job.running) {
    return (
      <div className="card space-y-2" role="status">
        <p className="font-medium">
          {jobLabel[job.kind] ?? job.kind} sedang berjalan{job.message ? `: ${job.message}` : '…'}
        </p>
        <ProgressBar percent={job.percent} label={`Progres ${jobLabel[job.kind] ?? job.kind}`} />
      </div>
    );
  }
  if (!job.last_kind) {
    return null;
  }
  return (
    <p
      role={job.last_ok ? 'status' : 'alert'}
      className={`rounded-lg p-3 text-sm ${job.last_ok ? 'bg-good-soft' : 'border border-bad bg-bad-soft'}`}
    >
      <span className="font-semibold">{jobLabel[job.last_kind] ?? job.last_kind}:</span> {job.last_message}
    </p>
  );
}

// ---------------------------------------------------------------- inbox

function InboxCard({ data }: { data: MusicBank }) {
  const upload = useUploadMusic();
  const task = useMusicTask();
  const input = useRef<HTMLInputElement>(null);
  const [copied, setCopied] = useState(false);
  const songs = data.inbox.filter((f) => f.song);
  const busy = Boolean(data.job?.running);
  const pick = (e: ChangeEvent<HTMLInputElement>) => {
    const files = Array.from(e.target.files ?? []);
    if (files.length > 0) {
      upload.mutate(files, { onSuccess: () => task.mutate({ kind: 'impor' }) });
    }
    e.target.value = '';
  };
  const copy = () => {
    void navigator.clipboard?.writeText(data.inbox_folder).then(() => setCopied(true));
  };
  return (
    <section className="card space-y-3" aria-labelledby="inbox-title">
      <h2 id="inbox-title" className="text-lg font-semibold">
        Tambah lagu
      </h2>
      <p className="text-sm text-muted">
        Unduh lagu dari tombol unduh resmi situsnya (YouTube Audio Library, Pixabay, dan lain-lain), lalu taruh di folder
        inbox atau unggah di sini. TravelCut tidak pernah mengunduh lagu sendiri. Simpan juga tangkapan layar halaman
        lisensinya dengan nama yang sama (misalnya <code>Ombak.png</code>) sebagai bukti.
      </p>
      <div className="flex flex-wrap items-center gap-2 text-sm">
        <span className="text-muted">Folder inbox:</span>
        <code className="break-all rounded bg-surface-2 px-2 py-1">{data.inbox_folder}</code>
        <button type="button" className="btn" onClick={copy}>
          {copied ? 'Tersalin' : 'Salin'}
        </button>
      </div>
      <div className="flex flex-wrap gap-2">
        <input
          ref={input}
          type="file"
          multiple
          accept="audio/*,.mp3,.wav,.m4a,.aac,.ogg,.opus,.flac,.pdf,.png,.jpg,.jpeg,.webp,.txt"
          className="sr-only"
          aria-label="Pilih file lagu atau bukti lisensi"
          onChange={pick}
        />
        <button type="button" className="btn btn-primary" disabled={upload.isPending || busy} onClick={() => input.current?.click()}>
          {upload.isPending ? 'Mengunggah…' : 'Unggah lagu'}
        </button>
        <Tooltip text="Analisis tempo, energi, loudness, dan vokal, lalu beri label mood. Lagu lalu pindah ke music/library/.">
          <button
            type="button"
            className="btn"
            disabled={busy || task.isPending || songs.length === 0}
            onClick={() => task.mutate({ kind: 'impor' })}
          >
            Proses inbox{songs.length > 0 ? ` (${songs.length})` : ''}
          </button>
        </Tooltip>
      </div>
      {data.inbox.length > 0 ? (
        <ul className="space-y-1 text-sm" aria-label="File di inbox">
          {data.inbox.map((f) => (
            <li key={f.name} className="flex flex-wrap items-center gap-2">
              <span className="break-all">{f.name}</span>
              {f.settling ? (
                <Badge tone="neutral">masih disalin</Badge>
              ) : f.song ? (
                <Badge tone="accent">menunggu diproses</Badge>
              ) : (
                <Badge tone="neutral">bukti, ikut lagu bernama sama</Badge>
              )}
            </li>
          ))}
        </ul>
      ) : (
        <p className="text-sm text-muted">Inbox kosong. Lagu baru di folder inbox diproses otomatis dalam setengah menit.</p>
      )}
      {upload.error && <ErrorMessage error={upload.error} title="Unggahan gagal" />}
      {task.error && <ErrorMessage error={task.error} />}
    </section>
  );
}

// ---------------------------------------------------------------- stock and suggestions

// Usable songs per mood: one series (accent), a dashed line at the target, the numbers written
// next to each bar so nothing depends on reading the length.
function StockChart({ moods }: { moods: MoodStock[] }) {
  const max = Math.max(1, ...moods.map((m) => Math.max(m.usable + m.incomplete, m.target)));
  return (
    <ul className="space-y-2" aria-label="Stok lagu per mood">
      {moods.map((m) => {
        const text = `${m.label}: ${m.usable} siap dipakai${m.incomplete > 0 ? `, ${m.incomplete} belum lengkap` : ''}; patokan ${m.target}`;
        return (
          <li key={m.id} className="grid grid-cols-[7.5rem_1fr] items-center gap-2 text-sm sm:grid-cols-[10rem_1fr]">
            <span className="truncate" title={m.label}>
              {m.label}
            </span>
            <span className="flex min-w-0 items-center gap-2" title={text} aria-label={text}>
              <span className="relative h-4 min-w-0 flex-1 rounded bg-surface-2">
                <span
                  className="absolute inset-y-0 left-0 rounded bg-accent"
                  style={{ width: `${(m.usable / max) * 100}%` }}
                />
                <span
                  className="absolute inset-y-[-3px] border-l-2 border-dashed border-muted"
                  style={{ left: `${(m.target / max) * 100}%` }}
                />
              </span>
              <span className="w-16 shrink-0 text-right tabular-nums">
                {m.usable}/{m.target}
              </span>
              {m.short_by > 0 ? <Badge tone="warn">kurang {m.short_by}</Badge> : <Badge tone="good">cukup</Badge>}
            </span>
          </li>
        );
      })}
    </ul>
  );
}

function Suggestions({ data }: { data: MusicBank }) {
  const task = useMusicTask();
  const list: SongSearchList | null = data.suggestions;
  const short = data.stock.moods.filter((m) => m.short_by > 0).length;
  const busy = Boolean(data.job?.running);
  return (
    <section className="card space-y-3" aria-labelledby="saran-title">
      <div className="flex flex-wrap items-center gap-2">
        <h2 id="saran-title" className="mr-auto text-lg font-semibold">
          Saran lagu yang perlu dicari
        </h2>
        <button type="button" className="btn" disabled={busy || task.isPending} onClick={() => task.mutate({ kind: 'saran' })}>
          {list ? 'Perbarui saran' : 'Buat saran'}
        </button>
      </div>
      {!list ? (
        <p className="text-sm text-muted">
          {short > 0
            ? `${short} mood masih kurang lagu. Tekan "Buat saran" untuk daftar tempo, instrumen, dan kata kunci pencarian.`
            : 'Stok lagu sudah cukup untuk semua mood.'}
        </p>
      ) : list.items.length === 0 ? (
        <p className="text-sm text-muted">Stok lagu sudah cukup untuk semua mood.</p>
      ) : (
        <>
          <p className="text-xs text-muted">
            {list.made_by === 'ai' ? 'Dari AI' : 'Dari daftar mood (AI tidak dipakai)'}, dibuat{' '}
            {new Date(list.created_at).toLocaleDateString('id-ID', { day: 'numeric', month: 'long', year: 'numeric' })}. Saran
            ini bukan judul lagu: cari dengan kata kuncinya, dengarkan, lalu pilih sendiri.
          </p>
          <ul className="space-y-3">
            {list.items.map((item) => (
              <li key={item.mood} className="rounded-lg bg-surface-2 p-3 text-sm">
                <p className="font-semibold">
                  {moodLabel(data.moods, item.mood)} · {item.bpm_min}–{item.bpm_max} BPM
                </p>
                <p>Instrumen: {item.instruments.join(', ')}</p>
                <p className="flex flex-wrap items-center gap-1">
                  Kata kunci:
                  {item.keywords.map((k) => (
                    <code key={k} className="rounded bg-surface px-1.5 py-0.5">
                      {k}
                    </code>
                  ))}
                </p>
                <p>Cari di: {item.sources.map((s) => data.sources.find((x) => x.id === s)?.label ?? s).join(', ')}</p>
                {item.note && <p className="text-muted">{item.note}</p>}
              </li>
            ))}
          </ul>
        </>
      )}
      {task.error && <ErrorMessage error={task.error} />}
    </section>
  );
}

// ---------------------------------------------------------------- player

function Player({ track }: { track: MusicTrack }) {
  const audio = useRef<HTMLAudioElement>(null);
  const [time, setTime] = useState(0);
  const duration = track.duration_s ?? 0;
  const peaks = track.analysis?.waveform ?? [];
  const width = 600;
  const height = 64;
  const bars = waveformBars(peaks, width, height);
  const seek = (seconds: number) => {
    if (audio.current && duration > 0) {
      audio.current.currentTime = Math.max(0, Math.min(duration, seconds));
      setTime(audio.current.currentTime);
    }
  };
  const onClick = (e: React.MouseEvent<SVGSVGElement>) => {
    const box = e.currentTarget.getBoundingClientRect();
    seek(((e.clientX - box.left) / Math.max(1, box.width)) * duration);
  };
  const onKey = (e: KeyboardEvent<SVGSVGElement>) => {
    if (e.key === 'ArrowRight') {
      seek(time + 5);
    } else if (e.key === 'ArrowLeft') {
      seek(time - 5);
    }
  };
  const x = (s: number | undefined) => (duration > 0 && s !== undefined ? (s / duration) * width : 0);
  const start = track.analysis?.start_s;
  const end = track.analysis?.end_s;
  return (
    <div className="space-y-2">
      {!track.file_exists && (
        <p role="alert" className="text-sm text-bad">
          File lagu {track.file} tidak ada di music/library/. Kembalikan filenya, atau taruh ulang lewat inbox.
        </p>
      )}
      {bars.length > 0 && (
        <svg
          viewBox={`0 0 ${width} ${height}`}
          preserveAspectRatio="none"
          className="h-16 w-full cursor-pointer rounded bg-surface-2"
          role="slider"
          tabIndex={0}
          aria-label="Waveform lagu; klik atau tekan panah kiri/kanan untuk pindah posisi"
          aria-valuemin={0}
          aria-valuemax={Math.round(duration)}
          aria-valuenow={Math.round(time)}
          aria-valuetext={`${durationText(time) === '–' ? '0:00' : durationText(time)} dari ${durationText(duration)}`}
          onClick={onClick}
          onKeyDown={onKey}
        >
          {bars.map((b) => (
            <rect
              key={b.x}
              x={b.x}
              y={(height - b.height) / 2}
              width={Math.max(1, width / bars.length - 1)}
              height={b.height}
              className={b.x <= x(time) ? 'fill-accent' : 'fill-muted'}
            />
          ))}
          {start !== undefined && start > 0.5 && (
            <line x1={x(start)} x2={x(start)} y1={0} y2={height} strokeDasharray="3 3" className="stroke-ink" />
          )}
          {end !== undefined && end < duration - 0.5 && (
            <line x1={x(end)} x2={x(end)} y1={0} y2={height} strokeDasharray="3 3" className="stroke-ink" />
          )}
        </svg>
      )}
      <audio
        ref={audio}
        controls
        preload="metadata"
        src={musicFileUrl(track.file)}
        className="w-full"
        onTimeUpdate={(e) => setTime(e.currentTarget.currentTime)}
      >
        <track kind="captions" />
      </audio>
      {start !== undefined && end !== undefined && (
        <p className="text-xs text-muted">
          Titik mulai yang bagus {durationText(start) === '–' ? '0:00' : durationText(start)}, titik akhir untuk fade{' '}
          {durationText(end)} (garis putus-putus).
        </p>
      )}
    </div>
  );
}

// ---------------------------------------------------------------- measurements, moods, license

function Measurements({ track }: { track: MusicTrack }) {
  const a = track.analysis;
  const items: [string, string, string][] = [
    ['Tempo', track.bpm ? `${Math.round(track.bpm)} BPM` : 'tidak tetap', 'Ketukan per menit, dihitung dari audio.'],
    ['Durasi', durationText(track.duration_s), 'Panjang lagu.'],
    ['Energi', a?.energy !== undefined ? fixed1(a.energy * 10) + ' / 10' : '–', '0 = pelan dan jarang, 10 = keras dan padat.'],
    [
      'Naik-turun',
      a?.energy_variation !== undefined ? fixed1(a.energy_variation * 10) + ' / 10' : '–',
      'Besar = ada bagian pelan dan bagian klimaks.',
    ],
    [
      'Loudness',
      a?.loudness_lufs !== undefined && a.loudness_lufs !== null ? `${fixed1(a.loudness_lufs)} LUFS` : '–',
      'Kenyaringan rata-rata. Saat render, musik disesuaikan otomatis.',
    ],
    ['Vokal', vocalText(track), 'Perkiraan sederhana; ubah sendiri bila salah.'],
  ];
  return (
    <dl className="grid grid-cols-2 gap-2 sm:grid-cols-3">
      {items.map(([label, value, hint]) => (
        <div key={label} className="rounded-lg bg-surface-2 p-2">
          <dt className="text-xs text-muted">
            <Tooltip text={hint}>
              <span tabIndex={0}>{label}</span>
            </Tooltip>
          </dt>
          <dd className="font-semibold">{value}</dd>
        </div>
      ))}
    </dl>
  );
}

function MoodForm({ track, data }: { track: MusicTrack; data: MusicBank }) {
  const patch = usePatchTrack();
  const task = useMusicTask();
  const [moods, setMoods] = useState<string[]>(track.moods);
  const [parts, setParts] = useState<string[]>(track.story_parts ?? []);
  const [vocal, setVocal] = useState(track.vocal === undefined ? 'otomatis' : track.vocal ? 'ya' : 'tidak');
  const [saved, setSaved] = useState(false);
  const toggle = (list: string[], id: string) => (list.includes(id) ? list.filter((x) => x !== id) : [...list, id]);
  const submit = (e: FormEvent) => {
    e.preventDefault();
    setSaved(false);
    patch.mutate(
      {
        id: track.id,
        change: { moods, story_parts: parts, vocal: vocal === 'otomatis' ? null : vocal === 'ya' },
      },
      { onSuccess: () => setSaved(true) },
    );
  };
  const busy = Boolean(data.job?.running);
  return (
    <form className="space-y-3" onSubmit={submit} aria-label={`Mood ${track.title ?? track.id}`}>
      <div className="flex flex-wrap items-center gap-2">
        <h3 className="mr-auto font-semibold">Mood dan bagian cerita</h3>
        {track.moods_by && <Badge tone={track.moods_by === 'pengguna' ? 'good' : 'neutral'}>{originLabel[track.moods_by]}</Badge>}
      </div>
      {track.mood_reason && <p className="text-sm text-muted">{track.mood_reason}</p>}
      <fieldset>
        <legend className="label">Mood (pilih 1–3)</legend>
        <div className="flex flex-wrap gap-x-4 gap-y-2">
          {data.moods.map((m) => (
            <label key={m.id} className="flex items-center gap-2 text-sm">
              <input type="checkbox" className="h-5 w-5" checked={moods.includes(m.id)} onChange={() => setMoods(toggle(moods, m.id))} />
              {m.label}
            </label>
          ))}
        </div>
      </fieldset>
      <fieldset>
        <legend className="label">Cocok untuk bagian</legend>
        <div className="flex flex-wrap gap-x-4 gap-y-2">
          {data.story_parts.map((p: StoryPart) => (
            <label key={p.id} className="flex items-center gap-2 text-sm">
              <input type="checkbox" className="h-5 w-5" checked={parts.includes(p.id)} onChange={() => setParts(toggle(parts, p.id))} />
              {p.label}
            </label>
          ))}
        </div>
      </fieldset>
      <div>
        <label className="label" htmlFor={`vokal-${track.id}`}>
          Vokal
        </label>
        <select id={`vokal-${track.id}`} className="input" value={vocal} onChange={(e) => setVocal(e.target.value)}>
          <option value="otomatis">Otomatis ({vocalText({ ...track, vocal: undefined })})</option>
          <option value="ya">Ada vokal</option>
          <option value="tidak">Instrumental</option>
        </select>
      </div>
      <div className="flex flex-wrap gap-2">
        <button type="submit" className="btn btn-primary" disabled={patch.isPending || moods.length === 0}>
          Simpan mood
        </button>
        <Tooltip text="AI membaca hasil pengukuran lalu memilih mood dari daftar. Koreksi Anda akan diganti.">
          <button type="button" className="btn" disabled={busy || task.isPending} onClick={() => task.mutate({ kind: 'label', track: track.id })}>
            Minta label AI lagi
          </button>
        </Tooltip>
      </div>
      {moods.length === 0 && <p className="text-sm text-warn">Pilih minimal satu mood.</p>}
      {saved && <p role="status" className="text-sm text-good">Mood tersimpan.</p>}
      {patch.error && <ErrorMessage error={patch.error} />}
      {task.error && <ErrorMessage error={task.error} />}
    </form>
  );
}

function LicenseForm({ track, data }: { track: MusicTrack; data: MusicBank }) {
  const patch = usePatchTrack();
  const proof = useUploadProof();
  const [source, setSource] = useState<MusicSource>(track.source ?? '');
  const [sourceName, setSourceName] = useState(track.source_name ?? '');
  const [license, setLicense] = useState(track.license ?? '');
  const [url, setUrl] = useState(track.source_url ?? '');
  const [credit, setCredit] = useState(track.credit ?? '');
  const [saved, setSaved] = useState(false);
  const id = (field: string) => `${field}-${track.id}`;
  const sourceLabel = source === 'lainnya' ? sourceName : (data.sources.find((s) => s.id === source)?.label ?? '');
  const submit = (e: FormEvent) => {
    e.preventDefault();
    setSaved(false);
    patch.mutate(
      { id: track.id, change: { source, source_name: sourceName, license, source_url: url, credit } },
      { onSuccess: () => setSaved(true) },
    );
  };
  const pickProof = (e: ChangeEvent<HTMLInputElement>) => {
    const file = e.target.files?.[0];
    if (file) {
      proof.mutate({ id: track.id, file });
    }
    e.target.value = '';
  };
  const examples = licenseExamples[source || 'lainnya'] ?? [];
  return (
    <form className="space-y-3" onSubmit={submit} aria-label={`Lisensi ${track.title ?? track.id}`}>
      <div className="flex flex-wrap items-center gap-2">
        <h3 className="mr-auto font-semibold">
          <Term name="Lisensi lagu">Lisensi</Term>
        </h3>
        <Badge tone={track.usable ? (track.license_warnings.length > 0 ? 'warn' : 'good') : 'bad'}>
          {licenseStateLabel[licenseState(track)]}
        </Badge>
      </div>
      {track.license_missing.length > 0 && (
        <p className="text-sm">
          Lagu ini belum bisa dipakai tahap musik dan render. Yang masih kurang: <strong>{track.license_missing.join(', ')}</strong>.
        </p>
      )}
      {track.license_warnings.map((w) => (
        <p key={w} role="alert" className="rounded-lg bg-warn-soft p-2 text-sm">
          ⚠ {w}
        </p>
      ))}
      <div className="grid gap-3 sm:grid-cols-2">
        <div>
          <label className="label" htmlFor={id('sumber')}>
            Sumber
          </label>
          <select id={id('sumber')} className="input" value={source} onChange={(e) => setSource(e.target.value as MusicSource)}>
            <option value="">Pilih sumber…</option>
            {data.sources.map((s) => (
              <option key={s.id} value={s.id}>
                {s.label}
              </option>
            ))}
          </select>
        </div>
        {source === 'lainnya' && (
          <div>
            <label className="label" htmlFor={id('nama-sumber')}>
              Nama situs
            </label>
            <input id={id('nama-sumber')} className="input" value={sourceName} onChange={(e) => setSourceName(e.target.value)} />
          </div>
        )}
        <div>
          <label className="label" htmlFor={id('lisensi')}>
            Jenis lisensi
          </label>
          <input
            id={id('lisensi')}
            className="input"
            list={id('contoh-lisensi')}
            value={license}
            placeholder="misalnya CC BY 4.0"
            onChange={(e) => setLicense(e.target.value)}
          />
          <datalist id={id('contoh-lisensi')}>
            {examples.map((x) => (
              <option key={x} value={x} />
            ))}
          </datalist>
        </div>
        <div className="sm:col-span-2">
          <label className="label" htmlFor={id('url')}>
            URL halaman lagu
          </label>
          <input
            id={id('url')}
            className="input"
            type="url"
            inputMode="url"
            placeholder="https://…"
            value={url}
            onChange={(e) => setUrl(e.target.value)}
          />
        </div>
        <div className="sm:col-span-2">
          <label className="label" htmlFor={id('kredit')}>
            Teks kredit (masuk ke deskripsi video)
          </label>
          <textarea id={id('kredit')} className="input min-h-16" value={credit} onChange={(e) => setCredit(e.target.value)} />
          <button
            type="button"
            className="mt-1 text-sm text-accent underline"
            onClick={() => setCredit(creditTemplate({ ...track, license, source_url: url }, sourceLabel))}
          >
            Isi dari judul, sumber, dan lisensi
          </button>
        </div>
      </div>
      <div className="flex flex-wrap items-center gap-2 text-sm">
        <span className="text-muted">File bukti:</span>
        {track.proof_file ? (
          <a className="text-accent underline" href={musicFileUrl(track.proof_file)} target="_blank" rel="noreferrer">
            {track.proof_file}
          </a>
        ) : (
          <span>belum ada</span>
        )}
        <label className="btn cursor-pointer">
          {proof.isPending ? 'Mengunggah…' : track.proof_file ? 'Ganti bukti' : 'Unggah bukti'}
          <input
            type="file"
            className="sr-only"
            accept=".pdf,.png,.jpg,.jpeg,.webp,.txt,.html,.htm"
            aria-label="File bukti lisensi"
            onChange={pickProof}
          />
        </label>
      </div>
      <button type="submit" className="btn btn-primary" disabled={patch.isPending}>
        Simpan lisensi
      </button>
      {saved && <p role="status" className="text-sm text-good">Lisensi tersimpan.</p>}
      {patch.error && <ErrorMessage error={patch.error} />}
      {proof.error && <ErrorMessage error={proof.error} title="Bukti gagal diunggah" />}
    </form>
  );
}

function TrackDetail({ track, data, onClose }: { track: MusicTrack; data: MusicBank; onClose: () => void }) {
  const heading = useRef<HTMLHeadingElement>(null);
  useEffect(() => heading.current?.focus(), [track.id]);
  return (
    <section className="card space-y-5" aria-labelledby="lagu-judul">
      <div className="flex flex-wrap items-start gap-2">
        <div className="mr-auto min-w-0">
          <h2 id="lagu-judul" ref={heading} tabIndex={-1} className="break-words text-lg font-semibold">
            {track.title || track.id}
          </h2>
          <p className="text-sm text-muted">
            {track.artist || 'Artis tidak tercatat'} · {track.file} · dipakai {track.usage.uses} kali
            {track.usage.projects > 0 ? ` di ${track.usage.projects} proyek` : ''}
          </p>
        </div>
        <button type="button" className="btn" onClick={onClose}>
          Tutup
        </button>
      </div>
      <Player track={track} />
      <Measurements track={track} />
      <div className="grid gap-6 lg:grid-cols-2">
        <MoodForm key={`mood-${track.id}-${track.moods.join()}`} track={track} data={data} />
        <LicenseForm key={`lisensi-${track.id}`} track={track} data={data} />
      </div>
    </section>
  );
}

// ---------------------------------------------------------------- table

function Filters({ data, filter, onChange }: { data: MusicBank; filter: TrackFilter; onChange: (f: TrackFilter) => void }) {
  const set = (patch: Partial<TrackFilter>) => onChange({ ...filter, ...patch });
  return (
    <div className="grid grid-cols-2 gap-2 sm:grid-cols-5" role="search" aria-label="Saring lagu">
      <div className="col-span-2 sm:col-span-1">
        <label className="label" htmlFor="saring-teks">
          Cari
        </label>
        <input id="saring-teks" className="input" value={filter.text} onChange={(e) => set({ text: e.target.value })} />
      </div>
      <div>
        <label className="label" htmlFor="saring-mood">
          Mood
        </label>
        <select id="saring-mood" className="input" value={filter.mood} onChange={(e) => set({ mood: e.target.value })}>
          <option value="">Semua</option>
          {data.moods.map((m) => (
            <option key={m.id} value={m.id}>
              {m.label}
            </option>
          ))}
        </select>
      </div>
      <div>
        <label className="label" htmlFor="saring-lisensi">
          Lisensi
        </label>
        <select
          id="saring-lisensi"
          className="input"
          value={filter.license}
          onChange={(e) => set({ license: e.target.value as TrackFilter['license'] })}
        >
          <option value="">Semua</option>
          <option value="siap">Siap dipakai</option>
          <option value="belum">Belum lengkap</option>
          <option value="peringatan">Ada peringatan</option>
        </select>
      </div>
      <div>
        <label className="label" htmlFor="saring-bpm-min">
          BPM dari
        </label>
        <input
          id="saring-bpm-min"
          className="input"
          type="number"
          inputMode="numeric"
          min={0}
          value={filter.bpmMin}
          onChange={(e) => set({ bpmMin: e.target.value })}
        />
      </div>
      <div>
        <label className="label" htmlFor="saring-bpm-max">
          BPM sampai
        </label>
        <input
          id="saring-bpm-max"
          className="input"
          type="number"
          inputMode="numeric"
          min={0}
          value={filter.bpmMax}
          onChange={(e) => set({ bpmMax: e.target.value })}
        />
      </div>
    </div>
  );
}

function TrackTable({ data, tracks, selected, onSelect }: { data: MusicBank; tracks: MusicTrack[]; selected?: string; onSelect: (id: string) => void }) {
  if (tracks.length === 0) {
    return <p className="text-sm text-muted">Tidak ada lagu yang cocok dengan saringan ini.</p>;
  }
  return (
    <div className="overflow-x-auto">
      <table className="w-full min-w-[40rem] text-left text-sm">
        <caption className="sr-only">Daftar lagu di Bank Musik</caption>
        <thead>
          <tr className="border-b border-line">
            <th className="py-2 pr-3">Lagu</th>
            <th className="py-2 pr-3">Mood</th>
            <th className="py-2 pr-3">BPM</th>
            <th className="py-2 pr-3">Durasi</th>
            <th className="py-2 pr-3">Vokal</th>
            <th className="py-2 pr-3">Lisensi</th>
            <th className="py-2">Dipakai</th>
          </tr>
        </thead>
        <tbody>
          {tracks.map((t) => {
            const state = licenseState(t);
            return (
              <tr key={t.id} className={`border-b border-line/60 ${selected === t.id ? 'bg-accent-soft' : ''}`}>
                <td className="py-2 pr-3">
                  <button type="button" className="text-left font-medium text-accent underline" onClick={() => onSelect(t.id)}>
                    {t.title || t.id}
                  </button>
                  {t.artist && <span className="block text-xs text-muted">{t.artist}</span>}
                </td>
                <td className="py-2 pr-3">{t.moods.map((m) => moodLabel(data.moods, m)).join(', ') || '–'}</td>
                <td className="py-2 pr-3 tabular-nums">{t.bpm ? Math.round(t.bpm) : '–'}</td>
                <td className="py-2 pr-3 tabular-nums">{durationText(t.duration_s)}</td>
                <td className="py-2 pr-3">{vocalText(t)}</td>
                <td className="py-2 pr-3">
                  <Badge tone={state === 'siap' ? 'good' : state === 'peringatan' ? 'warn' : 'bad'}>{licenseStateLabel[state]}</Badge>
                </td>
                <td className="py-2">
                  {t.usage.uses}×{t.usage.overused && <Badge tone="warn">sering</Badge>}
                </td>
              </tr>
            );
          })}
        </tbody>
      </table>
    </div>
  );
}

// ---------------------------------------------------------------- page

export function MusicPage() {
  const music = useMusic(true);
  const [params, setParams] = useSearchParams();
  const [filter, setFilter] = useState<TrackFilter>(emptyFilter);
  if (music.isPending) {
    return (
      <>
        <PageHeader title="Bank Musik" page="musik" />
        <Loading what="Bank Musik" />
      </>
    );
  }
  if (music.isError) {
    return (
      <>
        <PageHeader title="Bank Musik" page="musik" />
        <ErrorMessage error={music.error} title="Bank Musik tidak bisa dibuka" />
      </>
    );
  }
  const data = music.data;
  const selectedId = params.get('lagu') ?? undefined;
  const selected = data.tracks.find((t) => t.id === selectedId);
  const select = (id?: string) => {
    const next = new URLSearchParams(params);
    if (id) {
      next.set('lagu', id);
    } else {
      next.delete('lagu');
    }
    setParams(next, { replace: true });
  };
  const shown = filterTracks(data.tracks, filter);
  return (
    <>
      <PageHeader title="Bank Musik" page="musik">
        <span className="text-sm text-muted">
          {data.stock.usable} siap dipakai · {data.stock.incomplete} belum lengkap
        </span>
      </PageHeader>
      <div className="space-y-5">
        <JobBanner job={data.job} />
        <div className="grid gap-5 lg:grid-cols-2">
          <InboxCard data={data} />
          <section className="card space-y-3" aria-labelledby="stok-title">
            <h2 id="stok-title" className="text-lg font-semibold">
              Stok per mood
            </h2>
            <p className="text-xs text-muted">
              Batang: lagu yang lisensinya lengkap. Garis putus-putus: patokan {data.stock.moods[0]?.target ?? 0} lagu per mood.
            </p>
            <StockChart moods={data.stock.moods} />
          </section>
        </div>
        {selected && <TrackDetail key={selected.id} track={selected} data={data} onClose={() => select(undefined)} />}
        {data.tracks.length === 0 ? (
          <EmptyState title="Belum ada lagu">
            Taruh lagu bebas royalti di folder inbox atau tekan <strong>Unggah lagu</strong>. Setelah diproses, isi data
            lisensinya; lagu baru dipakai saat render setelah lisensinya lengkap.
          </EmptyState>
        ) : (
          <section className="card space-y-3" aria-labelledby="daftar-title">
            <h2 id="daftar-title" className="text-lg font-semibold">
              Daftar lagu ({shown.length} dari {data.tracks.length})
            </h2>
            <Filters data={data} filter={filter} onChange={setFilter} />
            <TrackTable data={data} tracks={shown} selected={selected?.id} onSelect={select} />
          </section>
        )}
        <Suggestions data={data} />
      </div>
    </>
  );
}
