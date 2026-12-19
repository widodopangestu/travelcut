import { useState } from 'react';
import { useNavigate } from 'react-router';
import { useCreateSample, useDoctor, useMusic, useSampleInfo, useServerInfo } from '../api/queries';
import { Badge, ErrorMessage, Loading, Term } from '../components/ui';
import { DoctorList } from './Settings';

const steps = ['Selamat datang', 'Cek sistem', 'Musik', 'Proyek contoh'] as const;

// First-run wizard: system check, where music goes, and an example project to try.
export function Tour({ onDone }: { onDone: () => void }) {
  const [step, setStep] = useState(0);
  const navigate = useNavigate();
  const doctor = useDoctor(step === 1);
  const music = useMusic();
  const server = useServerInfo();
  const sample = useSampleInfo();
  const create = useCreateSample();

  const makeSample = (useSamples: boolean) =>
    create.mutate(useSamples, {
      onSuccess: (project) => {
        onDone();
        void navigate(`/proyek/${project.id}`);
      },
    });

  return (
    <div className="fixed inset-0 z-50 flex items-end justify-center bg-black/40 p-0 sm:items-center sm:p-4">
      <div role="dialog" aria-modal="true" aria-labelledby="tour-title" className="card flex max-h-[92vh] w-full max-w-xl flex-col rounded-b-none sm:rounded-b-xl">
        <ol className="mb-3 flex gap-1" aria-label="Langkah tur">
          {steps.map((s, i) => (
            <li
              key={s}
              aria-current={i === step ? 'step' : undefined}
              className={`h-1.5 flex-1 rounded-full ${i <= step ? 'bg-accent' : 'bg-surface-2'}`}
              title={s}
            />
          ))}
        </ol>
        <h2 id="tour-title" className="mb-2 text-xl font-bold">
          {steps[step]}
        </h2>
        <div className="mb-4 flex-1 overflow-y-auto text-sm">
          {step === 0 && (
            <div className="space-y-2">
              <p>
                TravelCut mengubah footage liburan menjadi video YouTube: impor klip, transkripsi, analisis, rencana
                edit oleh AI, musik, render, thumbnail, judul, dan pemeriksaan kualitas.
              </p>
              <p>Tur singkat ini memeriksa komputer Anda, menunjukkan tempat lagu, lalu membuat proyek contoh untuk dicoba.</p>
              <p className="text-muted">
                Tombol <strong>?</strong> di setiap halaman membuka panduan. Kata bergaris titik seperti{' '}
                <Term name="proxy" /> bisa diklik untuk melihat artinya.
              </p>
            </div>
          )}
          {step === 1 && (
            <div>
              <p className="mb-2">Hasil pemeriksaan alat yang dibutuhkan. Perbaiki yang merah sebelum memproses footage.</p>
              {doctor.isLoading && <Loading what="hasil cek sistem" />}
              {doctor.error && <ErrorMessage error={doctor.error} />}
              {doctor.data && <DoctorList report={doctor.data} />}
            </div>
          )}
          {step === 2 && (
            <div className="space-y-2">
              <p>
                Lagu untuk video disimpan di folder musik TravelCut. Taruh file lagu bebas royalti di folder ini dan catat
                sumber serta lisensinya (lihat panduan Musik &amp; render).
              </p>
              <p className="rounded bg-surface-2 px-2 py-1 font-mono text-xs break-all">
                {server.data ? `${server.data.data_dir}/music/library` : '…'}
              </p>
              <p>
                {music.data &&
                  (music.data.tracks.length > 0 ? (
                    <Badge tone="good">{music.data.tracks.length} lagu tercatat</Badge>
                  ) : (
                    <Badge tone="warn">Belum ada lagu. Video tetap bisa dibuat tanpa musik.</Badge>
                  ))}
              </p>
            </div>
          )}
          {step === 3 && (
            <div className="space-y-3">
              <p>
                Proyek contoh memakai 3 klip <strong>fiktif</strong> buatan komputer (pola warna dan nada), jadi aman untuk
                dicoba dan tidak memakai footage pribadi.
              </p>
              {sample.data?.samples_dir && (
                <p className="rounded-lg bg-accent-soft p-2">
                  Folder <code>{sample.data.samples_dir}</code> berisi video. Anda juga bisa mencoba dengan footage itu
                  (hanya dibaca, tidak diubah).
                </p>
              )}
              {create.error && <ErrorMessage error={create.error} />}
            </div>
          )}
        </div>
        <div className="flex flex-wrap justify-end gap-2">
          <button type="button" className="btn mr-auto" onClick={onDone}>
            Lewati tur
          </button>
          {step > 0 && (
            <button type="button" className="btn" onClick={() => setStep(step - 1)}>
              Kembali
            </button>
          )}
          {step < steps.length - 1 && (
            <button type="button" className="btn btn-primary" onClick={() => setStep(step + 1)}>
              Lanjut
            </button>
          )}
          {step === steps.length - 1 && (
            <>
              {sample.data?.samples_dir && (
                <button type="button" className="btn" disabled={create.isPending} onClick={() => makeSample(true)}>
                  Pakai folder samples/
                </button>
              )}
              <button type="button" className="btn btn-primary" disabled={create.isPending} onClick={() => makeSample(false)}>
                {create.isPending ? 'Membuat klip contoh…' : 'Buat proyek contoh'}
              </button>
            </>
          )}
        </div>
      </div>
    </div>
  );
}
