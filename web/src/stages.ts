import type { StageName } from './api/queries';
import type { ProjectStatus, Theme } from './api/types';

export interface StageInfo {
  name: Exclude<StageName, 'semua'>;
  label: string;
  hint: string;
}

// Order and wording of the pipeline, as in docs/panduan.
export const stages: StageInfo[] = [
  { name: 'ingest', label: 'Impor footage', hint: 'Membaca klip, mengurutkan menurut waktu rekam, dan membuat proxy kecil untuk diputar.' },
  { name: 'transcribe', label: 'Transkripsi', hint: 'Mengubah ucapan menjadi teks dengan whisper, lengkap dengan waktu per kata.' },
  { name: 'analyze', label: 'Analisis', hint: 'Memotong klip menjadi scene, memberi skor, dan mencari masalah kualitas seperti goyang atau gelap.' },
  { name: 'plan', label: 'Rencana edit', hint: 'AI menyusun urutan potongan per bagian cerita; Anda bisa memperbaikinya sesudahnya.' },
  { name: 'music', label: 'Musik', hint: 'Memilih lagu dari bank musik untuk tiap bagian cerita.' },
  { name: 'render', label: 'Render', hint: 'Membuat video jadi beserta subtitle dari rencana edit.' },
  { name: 'thumbnail', label: 'Thumbnail', hint: 'Membuat 3 pilihan thumbnail dari frame terbaik.' },
  { name: 'metadata', label: 'Judul & deskripsi', hint: 'Menyusun judul, deskripsi, tag, dan chapter YouTube.' },
  { name: 'check', label: 'Pemeriksa kualitas', hint: 'Memeriksa video terhadap standar channel sebelum upload.' },
];

const otherJobs: Record<string, string> = {
  semua: 'Semua tahap',
  backup: 'Backup',
  shotlist: 'Membuat shot list',
  evaluasi: 'Evaluasi footage',
};

export const stageLabel = (name: string | undefined) =>
  stages.find((s) => s.name === name)?.label ?? otherJobs[name ?? ''] ?? name ?? '';

export const statusLabel: Record<ProjectStatus, string> = {
  rencana: 'Rencana',
  direkam: 'Sudah direkam',
  diedit: 'Diedit',
  siap_upload: 'Siap upload',
  terjadwal: 'Terjadwal',
  tayang: 'Tayang',
};

export const themeLabel: Record<Theme, string> = { pantai: 'Pantai', pegunungan: 'Pegunungan', lainnya: 'Lainnya' };

export const jobStatusLabel: Record<string, string> = {
  antri: 'Antri',
  berjalan: 'Berjalan',
  selesai: 'Selesai',
  gagal: 'Gagal',
  dibatalkan: 'Dibatalkan',
  menunggu_jawaban: 'Menunggu jawaban Claude',
};
