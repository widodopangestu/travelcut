import { useState, type FormEvent } from 'react';
import { Link } from 'react-router';
import { useReviews, useSaveReview } from '../api/queries';
import type { FunAnswer, Review as ReviewEntry, ReviewPeriod } from '../api/types';
import { dayLabel } from '../calendar';
import { Badge, ErrorMessage, Loading, PageHeader } from '../components/ui';

export const funLabel: Record<FunAnswer, string> = {
  ya: 'Ya, masih menyenangkan',
  lumayan: 'Lumayan, ada yang melelahkan',
  tidak: 'Tidak, terasa jadi beban',
};

function Stats({ period }: { period: ReviewPeriod }) {
  const s = period.stats;
  const items = [
    ['Video tayang', `${s.published}`],
    ['Slot tayang terpenuhi', `${s.slots_met} dari ${s.slots_total}`],
    ['Kerja manual', `${String(s.manual_hours).replace('.', ',')} jam`],
    ['Rata-rata per video', s.avg_hours_per_video !== undefined ? `${String(s.avg_hours_per_video).replace('.', ',')} jam` : '–'],
    ['Trip', `${s.trips_full} syuting penuh, ${s.trips_casual} santai`],
  ];
  return (
    <dl className="grid gap-3 sm:grid-cols-3 lg:grid-cols-5">
      {items.map(([label, value]) => (
        <div key={label} className="rounded-lg bg-surface-2 p-3">
          <dt className="text-sm text-muted">{label}</dt>
          <dd className="font-semibold">{value}</dd>
        </div>
      ))}
    </dl>
  );
}

function ReviewForm({ onSaved }: { onSaved: (r: ReviewEntry) => void }) {
  const save = useSaveReview();
  const [fun, setFun] = useState<FunAnswer>('ya');
  const [keep, setKeep] = useState('');
  const [change, setChange] = useState('');
  const [notes, setNotes] = useState('');
  const submit = (e: FormEvent) => {
    e.preventDefault();
    save.mutate({ still_fun: fun, keep, change, notes }, { onSuccess: onSaved });
  };
  return (
    <form className="card space-y-4" onSubmit={submit} aria-label="Evaluasi keluarga">
      <h2 className="text-lg font-semibold">Ngobrol bersama keluarga (±15 menit)</h2>
      <fieldset>
        <legend className="label">Membuat video liburan masih menyenangkan?</legend>
        <div className="flex flex-col gap-2 sm:flex-row sm:gap-4">
          {(Object.keys(funLabel) as FunAnswer[]).map((value) => (
            <label key={value} className="flex items-center gap-2 text-sm">
              <input type="radio" name="masih-seru" className="h-5 w-5" checked={fun === value} onChange={() => setFun(value)} />
              {funLabel[value]}
            </label>
          ))}
        </div>
      </fieldset>
      <div>
        <label className="label" htmlFor="rev-keep">
          Apa yang mau dipertahankan?
        </label>
        <textarea id="rev-keep" className="input min-h-20" maxLength={2000} value={keep} onChange={(e) => setKeep(e.target.value)} placeholder="Misalnya: trip santai tiap dua minggu, anak memilih lagu" />
      </div>
      <div>
        <label className="label" htmlFor="rev-change">
          Apa yang mau diubah?
        </label>
        <textarea id="rev-change" className="input min-h-20" maxLength={2000} value={change} onChange={(e) => setChange(e.target.value)} placeholder="Misalnya: kamera cukup 1 jam per hari, tidak rekam saat makan" />
      </div>
      <div>
        <label className="label" htmlFor="rev-notes">
          Catatan lain (opsional)
        </label>
        <textarea id="rev-notes" className="input min-h-16" maxLength={4000} value={notes} onChange={(e) => setNotes(e.target.value)} />
      </div>
      <p className="text-xs text-muted">Jawaban disimpan di komputer ini saja (folder data TravelCut), tidak dikirim ke AI.</p>
      {save.error && <ErrorMessage error={save.error} title="Evaluasi belum tersimpan" />}
      <button type="submit" className="btn btn-primary" disabled={save.isPending}>
        Simpan evaluasi
      </button>
    </form>
  );
}

export function ReviewPage() {
  const reviews = useReviews();
  const [saved, setSaved] = useState<ReviewEntry | null>(null);
  return (
    <>
      <PageHeader title="Evaluasi 3 bulanan" page="evaluasi-3-bulanan">
        <Link to="/kalender" className="btn">
          Kalender
        </Link>
      </PageHeader>
      {reviews.isLoading && <Loading what="evaluasi" />}
      {reviews.error && <ErrorMessage error={reviews.error} />}
      {reviews.data && (
        <div className="space-y-5">
          <section className="card space-y-3" aria-label="Periode ini">
            <div className="flex flex-wrap items-center gap-2">
              <h2 className="mr-auto text-lg font-semibold">
                Periode {dayLabel(reviews.data.current.start, true)} – {dayLabel(reviews.data.current.end, true)}
              </h2>
              {reviews.data.current.due ? <Badge tone="accent">Sudah waktunya</Badge> : <Badge tone="neutral">Belum 3 bulan</Badge>}
            </div>
            <Stats period={reviews.data.current} />
            <p className="text-sm text-muted">
              Angka ini hanya bahan obrolan. Ukuran yang paling penting: keluarga masih menikmati liburannya.
            </p>
          </section>
          {saved && (
            <div role="status" className="card border-good bg-good-soft text-sm">
              <p className="font-semibold text-good">Evaluasi tersimpan. Terima kasih sudah meluangkan waktu.</p>
              {saved.still_fun !== 'ya' && (
                <p className="mt-1">
                  Coba ringankan ritmenya: kurangi target di{' '}
                  <Link className="underline" to="/pengaturan#set-ritme">
                    Pengaturan
                  </Link>
                  , atau jadikan trip berikutnya trip santai tanpa kamera.
                </p>
              )}
            </div>
          )}
          <ReviewForm onSaved={setSaved} />
          <section className="card space-y-2" aria-label="Evaluasi sebelumnya">
            <h2 className="text-lg font-semibold">Evaluasi sebelumnya</h2>
            {reviews.data.reviews.length === 0 ? (
              <p className="text-sm text-muted">Belum ada. Evaluasi pertama dianjurkan 3 bulan setelah proyek pertama.</p>
            ) : (
              <ul className="space-y-3">
                {reviews.data.reviews.map((r) => (
                  <li key={r.id} className="rounded-lg bg-surface-2 p-3 text-sm">
                    <p className="font-semibold">
                      {dayLabel(r.period_start, true)} – {dayLabel(r.period_end, true)}: {funLabel[r.still_fun]}
                    </p>
                    <p className="text-muted">
                      {r.stats.published} video tayang · {String(r.stats.manual_hours).replace('.', ',')} jam kerja
                    </p>
                    {r.keep && <p>Dipertahankan: {r.keep}</p>}
                    {r.change && <p>Diubah: {r.change}</p>}
                    {r.notes && <p>Catatan: {r.notes}</p>}
                  </li>
                ))}
              </ul>
            )}
          </section>
        </div>
      )}
    </>
  );
}
