import { useState, type FormEvent } from 'react';
import { useParams } from 'react-router';
import { useCosts, useKidsRating, useProject, useSaveCosts, useSaveKidsRating } from '../api/queries';
import type { CostItem, Costs, KidRating, KidsRating } from '../api/types';
import { BackLink, ErrorMessage, Loading, PageHeader, Tooltip } from '../components/ui';
import { MAX_QUOTE, costCategories, costTotals, kidScore, rupiah, scoreLabels } from '../trip';
import { ProjectTabs } from './Pipeline';

function useProjectShell(id: string) {
  const detail = useProject(id);
  return { name: detail.data?.project.name ?? id, error: detail.error };
}

function CardToggle({ checked, onChange, what }: { checked: boolean; onChange: (v: boolean) => void; what: string }) {
  return (
    <label className="flex items-center gap-2 text-sm">
      <input type="checkbox" checked={checked} onChange={(e) => onChange(e.target.checked)} />
      <Tooltip text={`Kartu ${what} muncul di video panduan pada bagian yang diatur di template format.`}>
        <span>Tampilkan sebagai kartu di video</span>
      </Tooltip>
    </label>
  );
}

// ------------------------------------------------------------------ Biaya Perjalanan

// The save state lives in the page: the form is made again from the saved file, and the
// "Tersimpan" message must survive that.
function CostsForm({ initial, save }: { initial: Costs; save: ReturnType<typeof useSaveCosts> }) {
  const [items, setItems] = useState<CostItem[]>(initial.items);
  const [people, setPeople] = useState<number | undefined>(initial.people);
  const [note, setNote] = useState(initial.note ?? '');
  const [showCard, setShowCard] = useState(initial.show_card ?? true);
  const totals = costTotals(items, people);
  const setItem = (i: number, patch: Partial<CostItem>) =>
    setItems((all) => all.map((it, j) => (j === i ? { ...it, ...patch } : it)));

  const submit = (e: FormEvent) => {
    e.preventDefault();
    save.mutate({
      currency: 'IDR',
      items: items.map((i) => ({ ...i, description: i.description.trim() })),
      ...(people ? { people } : {}),
      note: note.trim(),
      show_card: showCard,
    });
  };

  return (
    <form onSubmit={submit} className="space-y-5">
      <section className="card space-y-3" aria-label="Daftar biaya">
        <h2 className="font-semibold">Daftar biaya</h2>
        {items.length === 0 && (
          <p className="text-sm text-muted">Belum ada biaya. Tambahkan dari struk atau catatan selama trip.</p>
        )}
        <ul className="space-y-2">
          {items.map((item, i) => (
            <li key={i} className="grid grid-cols-2 gap-2 sm:grid-cols-[10rem_minmax(0,1fr)_9rem_auto]">
              <select
                className="input"
                aria-label={`Kategori biaya ${i + 1}`}
                value={item.category}
                onChange={(e) => setItem(i, { category: e.target.value as CostItem['category'] })}
              >
                {costCategories.map((c) => (
                  <option key={c.id} value={c.id}>
                    {c.label}
                  </option>
                ))}
              </select>
              <input
                className="input"
                aria-label={`Keterangan biaya ${i + 1}`}
                placeholder="Keterangan (Bensin, Tiket masuk)"
                required
                value={item.description}
                onChange={(e) => setItem(i, { description: e.target.value })}
              />
              <input
                className="input"
                type="number"
                min={0}
                step={1000}
                inputMode="numeric"
                aria-label={`Jumlah biaya ${i + 1} (rupiah)`}
                placeholder="Rupiah"
                required
                value={Number.isFinite(item.amount) ? item.amount : ''}
                onChange={(e) => setItem(i, { amount: e.target.value === '' ? 0 : Number(e.target.value) })}
              />
              <button
                type="button"
                className="btn px-3"
                aria-label={`Hapus biaya ${i + 1}`}
                onClick={() => setItems((all) => all.filter((_, j) => j !== i))}
              >
                ✕
              </button>
            </li>
          ))}
        </ul>
        <button
          type="button"
          className="btn"
          onClick={() => setItems((all) => [...all, { category: 'lainnya', description: '', amount: 0 }])}
        >
          + Biaya
        </button>
      </section>
      <section className="card grid gap-4 sm:grid-cols-2" aria-label="Rekap">
        <div className="space-y-3">
          <label className="block text-sm font-medium">
            Jumlah orang
            <input
              className="input mt-1 w-full"
              type="number"
              min={1}
              max={50}
              value={people ?? ''}
              placeholder="Untuk biaya per orang"
              onChange={(e) => setPeople(e.target.value === '' ? undefined : Number(e.target.value))}
            />
          </label>
          <label className="block text-sm font-medium">
            Catatan di kartu
            <input
              className="input mt-1 w-full"
              maxLength={120}
              value={note}
              placeholder="Misalnya: harga Juli 2026, belum termasuk oleh-oleh"
              onChange={(e) => setNote(e.target.value)}
            />
          </label>
          <CardToggle checked={showCard} onChange={setShowCard} what="biaya" />
        </div>
        <div aria-label="Pratinjau kartu" className="rounded-xl bg-black/80 p-4 text-sm text-white">
          <p className="mb-2 text-base font-bold text-amber-400">Total biaya trip</p>
          {totals.perCategory.map((c) => (
            <p key={c.id} className="flex justify-between gap-3">
              <span>{c.label}</span>
              <span>{rupiah(c.amount)}</span>
            </p>
          ))}
          <p className="mt-1 flex justify-between gap-3 border-t border-white/40 pt-1 font-semibold text-amber-400">
            <span>Total</span>
            <span data-testid="total">{rupiah(totals.total)}</span>
          </p>
          {totals.perPerson !== undefined && (
            <p className="flex justify-between gap-3">
              <span>Untuk {people} orang</span>
              <span>{rupiah(totals.perPerson)}/orang</span>
            </p>
          )}
          {note.trim() && <p className="mt-1 text-xs opacity-80">{note.trim()}</p>}
        </div>
      </section>
      {save.error && <ErrorMessage error={save.error} title="Biaya belum tersimpan" />}
      {save.isSuccess && (
        <p role="status" className="text-sm text-good">
          Tersimpan. Kartu ikut di render berikutnya.
        </p>
      )}
      <button type="submit" className="btn btn-primary" disabled={save.isPending}>
        {save.isPending ? 'Menyimpan…' : 'Simpan biaya'}
      </button>
    </form>
  );
}

export function CostsPage() {
  const { id = '' } = useParams();
  const shell = useProjectShell(id);
  const costs = useCosts(id);
  const save = useSaveCosts(id);
  return (
    <>
      <BackLink to="/">Semua proyek</BackLink>
      <PageHeader title={`Biaya Perjalanan · ${shell.name}`} page="biaya" />
      <ProjectTabs id={id} current="biaya" />
      <p className="mb-4 max-w-prose text-sm text-muted">
        Catat biaya trip ini. Totalnya tampil sebagai kartu rekap di video panduan, jadi penonton tahu kira-kira biayanya.
        Hanya angka dari Anda yang dipakai; AI tidak menambah harga.
      </p>
      {costs.isLoading && <Loading what="biaya" />}
      {costs.error && <ErrorMessage error={costs.error} />}
      {costs.data && <CostsForm key={costs.data.costs.updated_at ?? 'baru'} initial={costs.data.costs} save={save} />}
    </>
  );
}

// ------------------------------------------------------------------ Nilai dari Anak-Anak

function ScorePicker({
  label,
  hint,
  value,
  onChange,
  name,
}: {
  label: string;
  hint: string;
  value: number;
  onChange: (v: number) => void;
  name: string;
}) {
  return (
    <fieldset className="min-w-0">
      <legend className="text-sm font-medium">
        <Tooltip text={hint}>
          <span>{label}</span>
        </Tooltip>
      </legend>
      <div className="mt-1 flex gap-1">
        {[1, 2, 3, 4, 5].map((n) => (
          <label
            key={n}
            className={`flex h-11 w-11 cursor-pointer items-center justify-center rounded-lg border text-sm font-semibold ${
              value === n ? 'border-accent bg-accent-soft text-accent' : 'border-line'
            }`}
          >
            <input
              type="radio"
              className="sr-only"
              name={name}
              aria-label={`${label} ${n}`}
              checked={value === n}
              onChange={() => onChange(n)}
            />
            {n}
          </label>
        ))}
      </div>
    </fieldset>
  );
}

const newKid = (): KidRating => ({ role: '', scores: { fun: 3, food: 3, scenery: 3, tiredness: 3 }, quote: '' });

function KidsForm({ initial, save }: { initial: KidsRating; save: ReturnType<typeof useSaveKidsRating> }) {
  const [kids, setKids] = useState<KidRating[]>(initial.kids.length ? initial.kids : [newKid()]);
  const [showCard, setShowCard] = useState(initial.show_card ?? true);
  const setKid = (i: number, patch: Partial<KidRating>) =>
    setKids((all) => all.map((k, j) => (j === i ? { ...k, ...patch } : k)));

  const submit = (e: FormEvent) => {
    e.preventDefault();
    save.mutate({
      kids: kids.map((k) => ({
        role: k.role.trim(),
        scores: k.scores,
        quote: (k.quote ?? '').trim(),
        ...(k.age !== undefined ? { age: k.age } : {}),
      })),
      show_card: showCard,
    });
  };

  return (
    <form onSubmit={submit} className="space-y-5">
      {kids.map((kid, i) => (
        <section key={i} className="card space-y-3" aria-label={`Anak ${i + 1}`}>
          <div className="flex flex-wrap items-end gap-3">
            <label className="block min-w-0 flex-1 text-sm font-medium">
              Panggilan
              <input
                className="input mt-1 w-full"
                required
                maxLength={30}
                placeholder="Kakak, Adik (bukan nama asli)"
                value={kid.role}
                onChange={(e) => setKid(i, { role: e.target.value })}
              />
            </label>
            <label className="block w-24 text-sm font-medium">
              Umur
              <input
                className="input mt-1 w-full"
                type="number"
                min={1}
                max={17}
                value={kid.age ?? ''}
                onChange={(e) => setKid(i, { age: e.target.value === '' ? undefined : Number(e.target.value) })}
              />
            </label>
            <p className="text-sm text-muted" aria-label={`Nilai rata-rata anak ${i + 1}`}>
              Nilai: <span className="font-semibold text-ink">{kidScore(kid.scores).toFixed(1)}</span>/5
            </p>
            <button
              type="button"
              className="btn px-3"
              aria-label={`Hapus anak ${i + 1}`}
              disabled={kids.length === 1}
              onClick={() => setKids((all) => all.filter((_, j) => j !== i))}
            >
              ✕
            </button>
          </div>
          <div className="grid gap-3 sm:grid-cols-2">
            {scoreLabels.map((s) => (
              <ScorePicker
                key={s.key}
                name={`anak-${i}-${s.key}`}
                label={s.label}
                hint={s.hint}
                value={kid.scores[s.key]}
                onChange={(v) => setKid(i, { scores: { ...kid.scores, [s.key]: v } })}
              />
            ))}
          </div>
          <label className="block text-sm font-medium">
            Kata mereka sendiri
            <input
              className="input mt-1 w-full"
              maxLength={MAX_QUOTE}
              placeholder="Misalnya: Ombaknya kayak ngajak main!"
              value={kid.quote ?? ''}
              onChange={(e) => setKid(i, { quote: e.target.value })}
            />
            <span className="text-xs text-muted">
              {(kid.quote ?? '').length}/{MAX_QUOTE} huruf. Di kartu, kutipan hanya tampil jika anak paling banyak dua.
            </span>
          </label>
        </section>
      ))}
      <div className="flex flex-wrap items-center gap-3">
        <button type="button" className="btn" disabled={kids.length >= 8} onClick={() => setKids((all) => [...all, newKid()])}>
          + Anak
        </button>
        <CardToggle checked={showCard} onChange={setShowCard} what="nilai anak" />
      </div>
      {save.error && <ErrorMessage error={save.error} title="Nilai belum tersimpan" />}
      {save.isSuccess && (
        <p role="status" className="text-sm text-good">
          Tersimpan. Kartu ikut di render berikutnya.
        </p>
      )}
      <button type="submit" className="btn btn-primary" disabled={save.isPending}>
        {save.isPending ? 'Menyimpan…' : 'Simpan nilai'}
      </button>
    </form>
  );
}

export function KidsRatingPage() {
  const { id = '' } = useParams();
  const shell = useProjectShell(id);
  const rating = useKidsRating(id);
  const save = useSaveKidsRating(id);
  return (
    <>
      <BackLink to="/">Semua proyek</BackLink>
      <PageHeader title={`Nilai dari Anak-Anak · ${shell.name}`} page="nilai-anak" />
      <ProjectTabs id={id} current="nilai-anak" />
      <p className="mb-4 max-w-prose text-sm text-muted">
        Tanyakan ke anak-anak setelah trip: seberapa seru, enak, indah, dan capek (1–5). Nilainya tampil sebagai kartu di
        akhir video. Pakai panggilan seperti "Kakak", bukan nama asli.
      </p>
      {rating.isLoading && <Loading what="nilai" />}
      {rating.error && <ErrorMessage error={rating.error} />}
      {rating.data && <KidsForm key={rating.data.updated_at ?? 'baru'} initial={rating.data} save={save} />}
    </>
  );
}
