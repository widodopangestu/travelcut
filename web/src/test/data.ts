import type { Job, Project } from '../api/types';

export const project = (over: Partial<Project> = {}): Project => ({
  schema_version: 1,
  id: 'pantai-juli',
  name: 'Pantai Juli',
  input_dirs: ['/footage/juli'],
  format: 'panduan_keluarga',
  theme: 'pantai',
  trip_type: 'syuting_penuh',
  status: 'rencana',
  created_at: '2026-07-01T08:00:00Z',
  ...over,
});

export const job = (over: Partial<Job> = {}): Job => ({
  id: 'job-1',
  project: 'pantai-juli',
  stage: 'semua',
  status: 'berjalan',
  created_at: '2026-07-01T08:00:00Z',
  started_at: '2026-07-01T08:00:00Z',
  percent: 40,
  message: 'Transkripsi 1/3',
  current_stage: 'transcribe',
  ...over,
});

export const allStages = (done: string[]) =>
  ['ingest', 'transcribe', 'analyze', 'plan', 'music', 'render', 'thumbnail', 'metadata', 'check'].map((name) => ({
    name,
    done: done.includes(name),
  }));

export const settings = {
  config: {
    schema_version: 1,
    tools: { ffmpeg: 'ffmpeg', ffprobe: 'ffprobe', magick: 'magick' },
    ollama: { url: 'http://127.0.0.1:11434', timeout_s: 300, num_ctx: 12288 },
    whisper: { model: 'ggml-large-v3-turbo-q5_0.bin', language: 'id', threads: 0 },
    llm: {
      premium_provider: 'manual',
      fallback: 'ollama:qwen2.5:7b',
      anonymize_names: true,
      routing: { clip_summary: 'ollama:qwen2.5:7b', story_plan: 'premium' },
    },
    render: { encoder: 'auto', burn_subtitles: false, transition_s: 0.5 },
    server: { port: 8080, lan: false },
  },
  style: { schema_version: 1, colors: { primary: '#0e6b7c' } },
};

export const doctor = {
  travelcut_version: '0.1.0',
  ok: false,
  checks: [
    { id: 'ffmpeg', title: 'FFmpeg', level: 'hijau', detail: 'versi 6.1', fix: '' },
    { id: 'model', title: 'Model Ollama', level: 'merah', detail: 'belum diunduh: qwen2.5:14b', fix: 'Jalankan: ollama pull qwen2.5:14b' },
  ],
};

export const serverInfo = (lan = false) => ({
  version: '0.1.0',
  lan,
  https: lan,
  port: 8080,
  urls: [lan ? 'https://192.168.1.20:8080' : 'http://localhost:8080'],
  data_dir: '/home/contoh/.local/share/travelcut',
  ...(lan
    ? {
        open_url: 'https://192.168.1.20:8080/?token=abc',
        open_qr_svg: '<svg/>',
        ca: { download_url: 'https://192.168.1.20:8080/ca.crt', fingerprint: 'AA:BB', qr_svg: '<svg/>' },
      }
    : {}),
});
