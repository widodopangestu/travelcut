import { useChangeFormats, useFormats, useOutputs } from '../api/queries';
import type { Project, VideoOutput } from '../api/types';
import { Badge, ErrorMessage, Loading, Term, Tooltip } from './ui';

const seconds = (s: number) => (s >= 60 ? `${Math.floor(s / 60)}:${String(Math.round(s % 60)).padStart(2, '0')}` : `${Math.round(s)} dtk`);

function OutputRow({ output }: { output: VideoOutput }) {
  const final = output.renders.find((r) => !r.preview);
  const preview = output.renders.find((r) => r.preview);
  const shown = final ?? preview;
  const portrait = output.aspect === '9:16';
  return (
    <li className="space-y-2 rounded-lg border border-line p-3">
      <div className="flex flex-wrap items-center gap-2">
        <p className="mr-auto font-medium">
          {output.label}
          {output.title && <span className="block text-sm font-normal text-muted">{output.title}</span>}
        </p>
        <Badge tone="neutral">{output.aspect}</Badge>
        {output.main && <Badge tone="accent">utama</Badge>}
        {output.plan ? (
          <Badge tone="good">rencana {seconds(output.plan.duration_s)}</Badge>
        ) : (
          <Badge tone="warn">belum ada rencana</Badge>
        )}
        {final ? <Badge tone="good">video akhir</Badge> : preview ? <Badge tone="neutral">preview</Badge> : null}
      </div>
      {shown && (
        <>
          <video
            src={shown.url}
            controls
            preload="metadata"
            aria-label={`Video ${output.label}`}
            className={`rounded-lg bg-black ${portrait ? 'max-h-[28rem] w-auto max-w-full' : 'w-full max-w-2xl'}`}
          />
          <a href={shown.url} download className="text-sm text-accent underline">
            Unduh {final ? 'video akhir' : 'preview'}
          </a>
        </>
      )}
    </li>
  );
}

export function OutputsPanel({ project, busy }: { project: Project; busy: boolean }) {
  const outputs = useOutputs(project.id);
  const formats = useFormats();
  const change = useChangeFormats(project.id);
  const extras = project.extra_formats ?? [];
  const others = (formats.data ?? []).filter((f) => f.id !== project.format && f.valid);
  const toggle = (id: string, on: boolean) =>
    change.mutate({ extra_formats: on ? [...extras, id] : extras.filter((x) => x !== id) });

  return (
    <section className="card mb-5 space-y-3" aria-label="Video yang dibuat">
      <h2 className="font-semibold">Video yang dibuat</h2>
      <p className="text-sm text-muted">
        Dari footage yang sama, TravelCut bisa membuat beberapa video. <Term name="Shorts" /> membuat 3 video vertikal 9:16
        yang di-crop mengikuti orang.
      </p>
      {formats.data && (
        <fieldset className="flex flex-wrap gap-2" disabled={busy || change.isPending}>
          <legend className="sr-only">Format tambahan</legend>
          <span className="text-sm">
            Utama: <b>{formats.data.find((f) => f.id === project.format)?.name ?? project.format}</b>
          </span>
          {others.map((f) => (
            <Tooltip key={f.id} text={`${f.aspect ?? ''}${f.outputs && f.outputs > 1 ? `, ${f.outputs} video` : ''}`}>
              <label className="flex items-center gap-1 rounded-lg border border-line px-2 py-1 text-sm">
                <input type="checkbox" checked={extras.includes(f.id)} onChange={(e) => toggle(f.id, e.target.checked)} />+ {f.name}
              </label>
            </Tooltip>
          ))}
        </fieldset>
      )}
      {change.error && <ErrorMessage error={change.error} />}
      {outputs.isLoading && <Loading what="daftar video" />}
      {outputs.error && <ErrorMessage error={outputs.error} />}
      {outputs.data && (
        <ul className="space-y-3">
          {outputs.data.map((o) => (
            <OutputRow key={o.id} output={o} />
          ))}
        </ul>
      )}
      {extras.length > 0 && (
        <p className="text-xs text-muted">
          Format tambahan ikut dibuat saat tahap Rencana edit, Musik, Render, dan Cek dijalankan.
        </p>
      )}
    </section>
  );
}
