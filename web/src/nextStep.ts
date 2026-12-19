import type { StageName } from './api/queries';
import type { Job, Project, StageState } from './api/types';
import { stageLabel, stages } from './stages';

export interface NextStep {
  text: string;
  run?: { stage: StageName; label: string };
  runOnly?: { stage: StageName; label: string };
}

// The "Langkah berikutnya" box: one clear next action from the project's state.
export function nextStep(project: Pick<Project, 'status'>, states: StageState[] | undefined, active?: Job): NextStep {
  if (active) {
    const where = stageLabel(active.current_stage ?? active.stage);
    return {
      text:
        active.status === 'antri'
          ? `Menunggu giliran (${where}). Pekerjaan berjalan satu per satu; Anda boleh menutup browser.`
          : `Sedang diproses: ${where}${active.percent ? ` (${Math.round(active.percent)}%)` : ''}. Anda boleh menutup browser; prosesnya tetap jalan.`,
    };
  }
  if (!states || states.length === 0) {
    return { text: 'Buka Pipeline untuk melihat tahap-tahap proyek ini.' };
  }
  const pending = stages.find((s) => !states.find((st) => st.name === s.name)?.done);
  if (pending) {
    const first = pending.name === 'ingest';
    return {
      text: first
        ? 'Mulai dengan mengimpor footage: TravelCut membaca klip dan membuat salinan kecil (proxy) untuk diputar.'
        : `Berikutnya: ${pending.label}. ${pending.hint}`,
      run: { stage: 'semua', label: first ? 'Proses semua tahap' : 'Lanjutkan semua tahap' },
      runOnly: { stage: pending.name, label: `Hanya ${pending.label.toLowerCase()}` },
    };
  }
  switch (project.status) {
    case 'siap_upload':
      return { text: 'Video siap upload. Salin judul dan deskripsi dari youtube.txt, upload, lalu ubah status ke Terjadwal.' };
    case 'terjadwal':
      return { text: 'Video sudah dijadwalkan. Setelah tayang, ubah status ke Tayang.' };
    case 'tayang':
      return { text: 'Video sudah tayang. Bersihkan file sementara dengan travelcut clean untuk menghemat ruang disk.' };
    default:
      return {
        text: 'Semua tahap selesai. Tonton videonya dan periksa laporan kualitas; jika tidak ada temuan merah, ubah status ke Siap upload.',
      };
  }
}
