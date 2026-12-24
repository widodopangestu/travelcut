import { useMemo, useState } from 'react';
import { useFormat, useFormats, useResetFormat, useSaveFormat } from '../api/queries';
import type { FormatIssue, FormatSection, VideoFormat } from '../api/types';
import { Badge, ConfirmDialog, ErrorMessage, HelpButton, Loading, Term, Tooltip } from './ui';

// The same checks the server runs, so most mistakes show while typing.
export function formatProblems(f: VideoFormat): FormatIssue[] {
  const out: FormatIssue[] = [];
  const total = f.sections.reduce((s, x) => s + (x.share || 0), 0);
  if (Math.abs(total - 1) > 0.01) {
    out.push({ field: 'sections', message: `Jumlah porsi semua bagian harus 100%, sekarang ${Math.round(total * 100)}%.` });
  }
  const ids = new Set<string>();
  f.sections.forEach((s, i) => {
    if (!/^[a-z0-9_-]+$/.test(s.id)) {
      out.push({ field: `sections.${i}.id`, message: `Id bagian ke-${i + 1} hanya boleh huruf kecil, angka, - dan _.` });
    }
    if (ids.has(s.id)) {
      out.push({ field: `sections.${i}.id`, message: `Id bagian "${s.id}" dipakai lebih dari sekali.` });
    }
    ids.add(s.id);
  });
  if (f.sections.length > 0 && f.sections.every((s) => s.optional)) {
    out.push({ field: 'sections', message: 'Minimal satu bagian harus wajib (bukan opsional).' });
  }
  if ((f.min_duration_s ?? 0) > f.target_duration_s) {
    out.push({ field: 'min_duration_s', message: 'Durasi minimum lebih panjang dari target.' });
  }
  if (f.max_duration_s !== undefined && f.max_duration_s < f.target_duration_s) {
    out.push({ field: 'max_duration_s', message: 'Durasi maksimum lebih pendek dari target.' });
  }
  return out;
}

const minutes = (s: number) => (s >= 60 ? `${Math.floor(s / 60)} mnt ${Math.round(s % 60)} dtk` : `${Math.round(s)} dtk`);

function SectionRows({ format, onChange }: { format: VideoFormat; onChange: (sections: FormatSection[]) => void }) {
  const set = (i: number, patch: Partial<FormatSection>) =>
    onChange(format.sections.map((s, j) => (j === i ? { ...s, ...patch } : s)));
  const move = (i: number, by: number) => {
    const next = [...format.sections];
    const [item] = next.splice(i, 1);
    if (item) {
      next.splice(i + by, 0, item);
    }
    onChange(next);
  };
  return (
    <fieldset className="space-y-2">
      <legend className="text-sm font-medium">
        Bagian cerita (porsi dari total durasi)
      </legend>
      <ul className="space-y-2">
        {format.sections.map((s, i) => (
          <li key={i} className="grid grid-cols-[minmax(0,1fr)_5.5rem] gap-2 rounded-lg border border-line p-2 sm:grid-cols-[8rem_minmax(0,1fr)_5.5rem_auto_auto]">
            <input className="input" aria-label={`Id bagian ${i + 1}`} value={s.id} onChange={(e) => set(i, { id: e.target.value })} />
            <input className="input" aria-label={`Judul bagian ${i + 1}`} value={s.title} onChange={(e) => set(i, { title: e.target.value })} />
            <label className="flex items-center gap-1 text-sm">
              <input
                className="input w-16"
                type="number"
                min={0}
                max={100}
                aria-label={`Porsi bagian ${i + 1} (persen)`}
                value={Math.round(s.share * 1000) / 10}
                onChange={(e) => set(i, { share: Number(e.target.value) / 100 })}
              />
              %
            </label>
            <label className="flex items-center gap-1 text-sm">
              <input type="checkbox" checked={s.optional ?? false} onChange={(e) => set(i, { optional: e.target.checked })} />
              opsional
            </label>
            <div className="flex gap-1">
              <button type="button" className="btn px-2" aria-label={`Naikkan bagian ${i + 1}`} disabled={i === 0} onClick={() => move(i, -1)}>
                ↑
              </button>
              <button
                type="button"
                className="btn px-2"
                aria-label={`Turunkan bagian ${i + 1}`}
                disabled={i === format.sections.length - 1}
                onClick={() => move(i, 1)}
              >
                ↓
              </button>
              <button
                type="button"
                className="btn px-2"
                aria-label={`Hapus bagian ${i + 1}`}
                disabled={format.sections.length <= 1}
                onClick={() => onChange(format.sections.filter((_, j) => j !== i))}
              >
                ✕
              </button>
            </div>
            <p className="col-span-full text-xs text-muted">≈ {minutes(s.share * format.target_duration_s)}</p>
          </li>
        ))}
      </ul>
      <button
        type="button"
        className="btn"
        onClick={() => onChange([...format.sections, { id: `bagian_${format.sections.length + 1}`, title: 'Bagian baru', share: 0 }])}
      >
        + Bagian
      </button>
    </fieldset>
  );
}

const lines = (text: string) =>
  text
    .split('\n')
    .map((l) => l.trim())
    .filter(Boolean);

function Editor({
  initial,
  builtin,
  serverIssues,
  save,
  reset,
}: {
  initial: VideoFormat;
  builtin: boolean;
  serverIssues: FormatIssue[];
  save: ReturnType<typeof useSaveFormat>;
  reset: ReturnType<typeof useResetFormat>;
}) {
  const [format, setFormat] = useState<VideoFormat>(initial);
  const [confirmReset, setConfirmReset] = useState(false);
  const problems = useMemo(() => formatProblems(format), [format]);
  const set = (patch: Partial<VideoFormat>) => setFormat((f) => ({ ...f, ...patch }));
  const total = Math.round(format.sections.reduce((s, x) => s + (x.share || 0), 0) * 1000) / 10;

  return (
    <div className="space-y-4">
      {serverIssues.length > 0 && (
        <div role="alert" className="rounded-lg border border-bad bg-bad-soft p-3 text-sm">
          <p className="font-semibold">File format ini belum benar, jadi belum bisa dipakai:</p>
          <ul className="list-disc pl-5">
            {serverIssues.map((i) => (
              <li key={i.field + i.message}>{i.message}</li>
            ))}
          </ul>
        </div>
      )}
      <div className="grid gap-3 sm:grid-cols-3">
        <label className="block text-sm font-medium">
          Nama
          <input className="input mt-1 w-full" value={format.name} onChange={(e) => set({ name: e.target.value })} />
        </label>
        <label className="block text-sm font-medium">
          Target durasi (detik)
          <input
            className="input mt-1 w-full"
            type="number"
            min={10}
            value={format.target_duration_s}
            onChange={(e) => set({ target_duration_s: Number(e.target.value) })}
          />
        </label>
        <label className="block text-sm font-medium">
          <Tooltip text="Rencana edit yang lebih panjang dari ini ditolak. Kosongkan jika tidak ada batas.">
            <span>Durasi maksimum (detik)</span>
          </Tooltip>
          <input
            className="input mt-1 w-full"
            type="number"
            min={10}
            value={format.max_duration_s ?? ''}
            onChange={(e) => set({ max_duration_s: e.target.value === '' ? undefined : Number(e.target.value) })}
          />
        </label>
      </div>
      <p className="text-sm text-muted">
        Rasio {format.aspect}
        {format.outputs && format.outputs > 1 ? ` · ${format.outputs} video per trip` : ''} · durasi akhir boleh ±15%, tiap bagian ±20%.
      </p>
      <SectionRows format={format} onChange={(sections) => set({ sections })} />
      <p className={`text-sm ${Math.abs(total - 100) > 1 ? 'text-bad' : 'text-muted'}`} aria-live="polite">
        Jumlah porsi: {total}%
      </p>
      <label className="block text-sm font-medium">
        <Term name="mood musik">Mood musik</Term> (pisahkan dengan koma)
        <input
          className="input mt-1 w-full"
          value={(format.music_moods ?? []).join(', ')}
          onChange={(e) => set({ music_moods: e.target.value.split(',').map((x) => x.trim()).filter(Boolean) })}
        />
      </label>
      <label className="block text-sm font-medium">
        Aturan edit untuk AI (satu per baris)
        <textarea
          className="input mt-1 w-full"
          rows={3}
          value={(format.editing_rules ?? []).join('\n')}
          onChange={(e) => set({ editing_rules: lines(e.target.value) })}
        />
      </label>
      <label className="block text-sm font-medium">
        Pola judul (satu per baris)
        <textarea
          className="input mt-1 w-full"
          rows={3}
          value={(format.title_patterns ?? []).join('\n')}
          onChange={(e) => set({ title_patterns: lines(e.target.value) })}
        />
      </label>
      {problems.length > 0 && (
        <ul role="alert" className="list-disc rounded-lg bg-warn-soft p-3 pl-8 text-sm text-warn">
          {problems.map((p) => (
            <li key={p.field + p.message}>{p.message}</li>
          ))}
        </ul>
      )}
      {save.error && <ErrorMessage error={save.error} title="Format belum tersimpan" />}
      {reset.error && <ErrorMessage error={reset.error} />}
      {save.isSuccess && (
        <p role="status" className="text-sm text-good">
          Tersimpan. Dipakai saat rencana edit dibuat ulang.
        </p>
      )}
      <div className="flex flex-wrap gap-2">
        <button type="button" className="btn btn-primary" disabled={problems.length > 0 || save.isPending} onClick={() => save.mutate(format)}>
          {save.isPending ? 'Menyimpan…' : 'Simpan format'}
        </button>
        {builtin && (
          <button type="button" className="btn" onClick={() => setConfirmReset(true)}>
            Kembalikan ke bawaan
          </button>
        )}
      </div>
      {confirmReset && (
        <ConfirmDialog
          title={`Kembalikan "${format.name}" ke bawaan?`}
          confirmLabel="Kembalikan"
          onCancel={() => setConfirmReset(false)}
          onConfirm={() => reset.mutate(format.id, { onSettled: () => setConfirmReset(false) })}
        >
          Perubahan Anda pada format ini dihapus. Rencana edit yang sudah ada tidak diubah.
        </ConfirmDialog>
      )}
    </div>
  );
}

export function FormatEditor() {
  const formats = useFormats();
  const [chosen, setChosen] = useState<string | null>(null);
  const id = chosen ?? formats.data?.[0]?.id ?? null;
  const doc = useFormat(id);
  // Kept here: the editor is made again from the saved file.
  const save = useSaveFormat();
  const reset = useResetFormat();
  return (
    <section className="card space-y-3" aria-labelledby="set-format">
      <div className="flex items-center gap-2">
        <h2 id="set-format" className="mr-auto text-lg font-semibold">
          Template format video
        </h2>
        <HelpButton page="format" />
      </div>
      <p className="text-sm text-muted">
        Susunan bagian, durasi, dan aturan tiap format. Perubahan disimpan sebagai file sendiri; format bawaan bisa dikembalikan kapan saja.
      </p>
      {formats.isLoading && <Loading what="format" />}
      {formats.error && <ErrorMessage error={formats.error} />}
      {formats.data && (
        <div className="flex flex-wrap gap-2" role="tablist" aria-label="Pilih format">
          {formats.data.map((f) => (
            <button
              key={f.id}
              type="button"
              role="tab"
              aria-selected={f.id === id}
              className={`btn ${f.id === id ? 'btn-primary' : ''}`}
              onClick={() => {
                setChosen(f.id);
                save.reset();
                reset.reset();
              }}
            >
              {f.name}
              {f.customized && <Badge tone="accent">diubah</Badge>}
              {!f.valid && <Badge tone="bad">rusak</Badge>}
            </button>
          ))}
        </div>
      )}
      {doc.isLoading && <Loading what="isi format" />}
      {doc.error && <ErrorMessage error={doc.error} />}
      {doc.data && (
        <Editor
          key={`${id}-${JSON.stringify(doc.data.format)}`}
          initial={doc.data.format}
          builtin={doc.data.builtin}
          serverIssues={doc.data.issues}
          save={save}
          reset={reset}
        />
      )}
    </section>
  );
}
