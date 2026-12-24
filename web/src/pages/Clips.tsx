import { useMemo, useRef, useState } from 'react';
import { Link, useParams } from 'react-router';
import { mediaUrl } from '../api/client';
import { useClips, useProject, useScenes, useTranscript } from '../api/queries';
import type { Clip, Scene, TranscriptClip } from '../api/types';
import { BackLink, Badge, EmptyState, ErrorMessage, Loading, PageHeader, Term, Tooltip } from '../components/ui';
import { formatClock } from '../hooks/useEta';
import { ProjectTabs } from './Pipeline';

const issueLabel: Record<string, string> = {
  goyang: 'Goyang',
  blur: 'Buram',
  terlalu_gelap: 'Terlalu gelap',
  terlalu_terang: 'Terlalu terang',
  angin: 'Suara angin',
  bising: 'Bising',
  audio_pecah: 'Audio pecah',
  terlalu_pendek: 'Terlalu pendek',
  vertikal: 'Vertikal',
};

const categoryLabel: Record<string, string> = {
  establishing: 'Establishing',
  detail: 'Detail / B-roll',
  reaksi: 'Reaksi',
  bicara_ke_kamera: 'Bicara ke kamera',
  perjalanan: 'Perjalanan',
  kuliner: 'Kuliner',
  transisi: 'Transisi',
  timelapse: 'Timelapse',
  drone: 'Drone',
  penutup: 'Penutup',
};

const scoreHelp = {
  beauty: 'Indah: seberapa bagus gambarnya (0–10).',
  family: 'Keluarga: seberapa banyak keluarga terlihat dan terlibat (0–10).',
  moment: 'Momen: seberapa berkesan kejadiannya (0–10).',
};

export type SceneFilter = 'semua' | 'masalah' | 'bintang';

export function filterScenes(scenes: Scene[], filter: SceneFilter): Scene[] {
  if (filter === 'masalah') {
    return scenes.filter((s) => (s.issues ?? []).length > 0);
  }
  if (filter === 'bintang') {
    return scenes.filter((s) => s.starred);
  }
  return scenes;
}

function Scores({ scene }: { scene: Scene }) {
  if (!scene.scores) {
    return null;
  }
  const items = [
    ['beauty', 'Indah'],
    ['family', 'Keluarga'],
    ['moment', 'Momen'],
  ] as const;
  return (
    <div className="flex flex-wrap gap-1">
      {items.map(([key, label]) => (
        <Tooltip key={key} text={scoreHelp[key]}>
          <span tabIndex={0} className="badge cursor-help bg-surface-2 text-ink">
            {label} {scene.scores?.[key].toFixed(0)}
          </span>
        </Tooltip>
      ))}
    </div>
  );
}

function SceneCard({ project, scene, onSeek }: { project: string; scene: Scene; onSeek: (t: number) => void }) {
  const keyframe = scene.keyframes?.find((k) => !k.blurry) ?? scene.keyframes?.[0];
  return (
    <li className="card flex flex-col gap-2 p-3">
      <button
        type="button"
        className="group relative overflow-hidden rounded-lg bg-black"
        onClick={() => onSeek(scene.start_s)}
        aria-label={`Putar scene mulai ${formatClock(scene.start_s)}`}
      >
        {keyframe ? (
          <img src={mediaUrl(project, keyframe.path)} alt={scene.description ?? 'Keyframe'} loading="lazy" className="aspect-video w-full object-cover" />
        ) : (
          <div className="aspect-video w-full" />
        )}
        <span className="absolute bottom-1 left-1 rounded bg-black/70 px-1.5 text-xs text-white">
          {formatClock(scene.start_s)}–{formatClock(scene.end_s)}
        </span>
        {scene.starred && <span className="absolute top-1 right-1 text-lg" aria-label="Berbintang">⭐</span>}
      </button>
      <div className="flex flex-wrap gap-1">
        {scene.category && <Badge tone="accent">{categoryLabel[scene.category] ?? scene.category}</Badge>}
        {(scene.issues ?? []).map((i) => (
          <Tooltip key={i.type} text={i.detail ?? `${issueLabel[i.type] ?? i.type} (${i.severity})`}>
            <span tabIndex={0} className={`badge cursor-help ${i.severity === 'berat' ? 'bg-bad-soft text-bad' : 'bg-warn-soft text-warn'}`}>
              {issueLabel[i.type] ?? i.type}
            </span>
          </Tooltip>
        ))}
      </div>
      <Scores scene={scene} />
      {scene.description && <p className="text-sm text-muted">{scene.description}</p>}
    </li>
  );
}

function TranscriptView({ clip, time, onSeek }: { clip?: TranscriptClip; time: number; onSeek: (t: number) => void }) {
  if (!clip || clip.segments.length === 0) {
    return <p className="text-sm text-muted">Tidak ada ucapan di klip ini.</p>;
  }
  return (
    <div className="max-h-72 space-y-2 overflow-y-auto pr-1 text-sm" aria-label="Transkrip">
      {clip.segments.map((s) => {
        const current = time >= s.start_s && time < s.end_s;
        return (
          <p key={`${s.start_s}-${s.end_s}`} className={`rounded px-1 ${current ? 'bg-accent-soft' : ''}`}>
            <button type="button" className="mr-1 font-mono text-xs text-accent underline" onClick={() => onSeek(s.start_s)}>
              {formatClock(s.start_s)}
            </button>
            {s.words && s.words.length > 0
              ? s.words.map((w, i) => (
                  <button
                    key={`${w.start_s}-${i}`}
                    type="button"
                    className={`rounded hover:bg-surface-2 ${time >= w.start_s && time < w.end_s ? 'font-semibold text-accent' : ''}`}
                    onClick={() => onSeek(w.start_s)}
                  >
                    {w.text}{' '}
                  </button>
                ))
              : s.text}
          </p>
        );
      })}
    </div>
  );
}

function ClipDetail({
  project,
  clip,
  scenes,
  transcript,
}: {
  project: string;
  clip: Clip;
  scenes: Scene[];
  transcript?: TranscriptClip;
}) {
  const video = useRef<HTMLVideoElement>(null);
  const [time, setTime] = useState(0);
  const [filter, setFilter] = useState<SceneFilter>('semua');
  const seek = (t: number) => {
    if (video.current) {
      video.current.currentTime = t;
      void video.current.play?.()?.catch?.(() => {});
    }
    setTime(t);
  };
  const shown = filterScenes(scenes, filter);
  return (
    <div className="space-y-4">
      <div className="grid grid-cols-[minmax(0,1fr)] gap-4 lg:grid-cols-[minmax(0,3fr)_minmax(0,2fr)]">
        <div>
          {clip.proxy_path ? (
            <video
              ref={video}
              src={mediaUrl(project, clip.proxy_path)}
              controls
              preload="metadata"
              className="w-full rounded-lg bg-black"
              onTimeUpdate={(e) => setTime(e.currentTarget.currentTime)}
            />
          ) : (
            <p className="text-sm text-muted">Proxy belum ada. Ulangi tahap Impor footage.</p>
          )}
          <p className="mt-1 text-xs text-muted">
            {clip.source_path.split('/').pop()} · {formatClock(clip.duration_s)} · {clip.width}×{clip.height} · {Math.round(clip.fps)} fps
            {clip.device ? ` · ${clip.device}` : ''}
          </p>
        </div>
        <div className="card">
          <h3 className="mb-2 font-semibold">Transkrip</h3>
          {transcript === undefined ? (
            <p className="text-sm text-muted">Belum ditranskripsi. Jalankan tahap Transkripsi di Pipeline.</p>
          ) : (
            <TranscriptView clip={transcript} time={time} onSeek={seek} />
          )}
        </div>
      </div>
      <div className="flex flex-wrap items-center gap-2">
        <h3 className="mr-auto font-semibold">Scene ({scenes.length})</h3>
        <label className="text-sm" htmlFor="scene-filter">
          Tampilkan
        </label>
        <select id="scene-filter" className="input w-auto" value={filter} onChange={(e) => setFilter(e.target.value as SceneFilter)}>
          <option value="semua">Semua scene</option>
          <option value="masalah">Yang bermasalah</option>
          <option value="bintang">Berbintang</option>
        </select>
      </div>
      {scenes.length === 0 ? (
        <EmptyState title="Belum ada scene untuk klip ini.">Jalankan tahap Analisis di Pipeline untuk memotong klip menjadi scene dan memberi skor.</EmptyState>
      ) : shown.length === 0 ? (
        <p className="text-sm text-muted">Tidak ada scene yang cocok dengan pilihan ini.</p>
      ) : (
        <ul className="grid gap-3 sm:grid-cols-2 xl:grid-cols-3">
          {shown.map((s) => (
            <SceneCard key={s.id} project={project} scene={s} onSeek={seek} />
          ))}
        </ul>
      )}
    </div>
  );
}

export function Clips() {
  const { id = '' } = useParams();
  const project = useProject(id);
  const ran = (stage: string) => project.data?.stages?.some((s) => s.name === stage && s.done) ?? false;
  const clips = useClips(id, ran('ingest'));
  const scenes = useScenes(id, ran('analyze'));
  const transcript = useTranscript(id, ran('transcribe'));
  const [selected, setSelected] = useState<string | null>(null);

  const byClip = useMemo(() => {
    const map = new Map<string, Scene[]>();
    for (const s of scenes.data?.scenes ?? []) {
      map.set(s.clip_id, [...(map.get(s.clip_id) ?? []), s]);
    }
    return map;
  }, [scenes.data]);

  if (project.isLoading || clips.isLoading) {
    return <Loading what="klip" />;
  }
  const error = project.error ?? clips.error ?? scenes.error ?? transcript.error;
  const list = clips.data?.clips ?? [];
  const current = list.find((c) => c.id === selected) ?? list[0];
  return (
    <>
      <BackLink to="/">Semua proyek</BackLink>
      <PageHeader title={project.data?.project.name ?? id} page="klip" />
      <ProjectTabs id={id} current="klip" />
      {error && <ErrorMessage error={error} />}
      {list.length === 0 && !error && (
        <EmptyState
          title="Belum ada klip."
          action={
            <Link to={`/proyek/${id}`} className="btn btn-primary">
              Buka Pipeline
            </Link>
          }
        >
          Jalankan tahap Impor footage untuk membaca klip dari folder footage dan membuat <Term name="proxy" />.
        </EmptyState>
      )}
      {list.length > 0 && current && (
        <div className="grid grid-cols-[minmax(0,1fr)] gap-5 lg:grid-cols-[16rem_minmax(0,1fr)]">
          <nav aria-label="Daftar klip" className="lg:max-h-[80vh] lg:overflow-y-auto">
            <ul className="flex gap-2 overflow-x-auto pb-2 lg:flex-col lg:overflow-visible">
              {list.map((c, i) => {
                const clipScenes = byClip.get(c.id) ?? [];
                const thumb = clipScenes[0]?.keyframes?.[0];
                const problems = clipScenes.reduce((n, s) => n + (s.issues?.length ?? 0), 0);
                return (
                  <li key={c.id} className="w-40 shrink-0 lg:w-auto">
                    <button
                      type="button"
                      aria-current={c.id === current.id ? 'true' : undefined}
                      onClick={() => setSelected(c.id)}
                      className={`flex w-full items-center gap-2 rounded-lg border p-1.5 text-left text-sm ${c.id === current.id ? 'border-accent bg-accent-soft' : 'border-line hover:bg-surface-2'}`}
                    >
                      {thumb ? (
                        <img src={mediaUrl(id, thumb.path)} alt="" className="h-10 w-16 shrink-0 rounded object-cover" loading="lazy" />
                      ) : (
                        <span className="h-10 w-16 shrink-0 rounded bg-surface-2" />
                      )}
                      <span className="min-w-0">
                        <span className="block truncate font-medium">
                          {i + 1}. {c.source_path.split('/').pop()}
                        </span>
                        <span className="block text-xs text-muted">
                          {formatClock(c.duration_s)}
                          {problems > 0 ? ` · ${problems} masalah` : ''}
                        </span>
                      </span>
                    </button>
                  </li>
                );
              })}
            </ul>
          </nav>
          <ClipDetail
            key={current.id}
            project={id}
            clip={current}
            scenes={byClip.get(current.id) ?? []}
            transcript={transcript.data ? (transcript.data.clips.find((t) => t.clip_id === current.id) ?? { clip_id: current.id, segments: [] }) : undefined}
          />
        </div>
      )}
    </>
  );
}
