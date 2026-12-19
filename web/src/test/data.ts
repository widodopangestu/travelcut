import type { Brief, CalendarResponse, GapReport, Job, MusicBank, MusicTrack, Project, ShotItem, ShotList } from '../api/types';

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
    calendar: {
      cycle_days: 14,
      upload_weekday: 6,
      long_videos_per_cycle: 1,
      shorts_per_cycle: 3,
      yearly_target: 26,
      min_bank: 2,
      stale_footage_days: 21,
      review_every_days: 90,
      target_hours_per_video: 4,
    },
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

export const brief = (over: Partial<Brief> = {}): Brief => ({
  schema_version: 1,
  destination: 'Pantai Contoh Fiktif',
  start_date: '2026-07-10',
  days: 2,
  trip_type: 'syuting_penuh',
  members: [{ name: 'Ayah Contoh', role: 'Ayah', age: 38 }],
  activities: ['main pasir'],
  equipment: ['HP'],
  location_notes: 'Tiket Rp10.000.',
  ...over,
});

export const shotItem = (over: Partial<ShotItem> = {}): ShotItem => ({
  id: 'h1-establishing_pantai',
  day: 1,
  story_section: 'spot',
  category: 'establishing',
  priority: 'wajib',
  min_duration_s: 6,
  orientation: 'horizontal',
  description: 'Pemandangan luas pantai',
  tips: 'Rekam 10 detik tanpa bergerak.',
  status: 'belum',
  matched_clips: [],
  template_item: 'establishing_pantai',
  ...over,
});

export const shotList = (over: Partial<ShotList> = {}): ShotList => ({
  schema_version: 1,
  template_id: 'pantai',
  revision: 1,
  items: [
    shotItem(),
    shotItem({ id: 'h1-detail', category: 'detail', priority: 'bagus', description: 'Kerang di pasir', template_item: undefined }),
    shotItem({ id: 'h2-kesan_keluarga', day: 2, category: 'penutup', description: 'Kesan keluarga', template_item: 'kesan_keluarga' }),
  ],
  tech_tips: ['Pasang penutup angin di mic.'],
  safety: ['Anak selalu dalam jangkauan tangan.'],
  ...over,
});

export const gapReport = (over: Partial<GapReport> = {}): GapReport => ({
  schema_version: 1,
  created_at: '2026-07-10T20:00:00Z',
  shotlist_revision: 2,
  days_with_footage: [1],
  next_day: 2,
  summary: 'Shot wajib terpenuhi 1 dari 2 (50%) untuk hari 1.',
  fulfilled: ['h1-establishing_pantai'],
  retake: [{ item_id: 'h1-detail', reason: 'goyang berat' }],
  missing: [],
  upcoming: ['h2-kesan_keluarga'],
  checked_not_found: [],
  imbalance: ['Shot reaksi baru 0%; idealnya minimal 15%.'],
  suggestions: ['Ulangi "Kerang di pasir": goyang berat.', 'Hari ke-2: 1 shot wajib.'],
  stats: { establishing: { count: 1, seconds: 10 } },
  ...over,
});

export const workSteps = [
  { id: 'rencana_rekam', label: 'Rencana rekam (brief, shot list)' },
  { id: 'klip_scene', label: 'Cek klip & scene' },
  { id: 'rencana_edit', label: 'Rencana edit' },
  { id: 'publikasi', label: 'Publikasi (thumbnail, judul, upload)' },
];

export const calendarData = (over: Partial<CalendarResponse> = {}): CalendarResponse => ({
  month: '2026-12',
  today: '2026-12-14',
  events: [
    {
      kind: 'trip',
      date: '2026-11-28',
      end: '2026-12-01',
      project: 'pantai-juli',
      name: 'Pantai Juli',
      detail: 'syuting penuh',
    },
    { kind: 'tayang', date: '2026-12-05', project: 'pantai-juli', name: 'Pantai Juli', detail: 'sudah tayang' },
  ],
  slots: [
    { date: '2026-12-05', state: 'terpenuhi', project: 'pantai-juli' },
    { date: '2026-12-19', state: 'kosong' },
  ],
  bank: { count: 1, min: 2, videos: [{ project: 'curug', name: 'Curug Desember', status: 'siap_upload' }] },
  rhythm: {
    cycle_days: 14,
    upload_weekday: 6,
    long_videos_per_cycle: 1,
    shorts_per_cycle: 3,
    yearly_target: 26,
    published_this_year: 1,
    expected_by_now: 24,
    next_slot: { date: '2026-12-19', state: 'kosong' },
  },
  notes: [
    { id: 'bank', kind: 'bank', message: 'Bank video tinggal 1 (patokan santai: 2).' },
    {
      id: 'slot:2026-12-19',
      kind: 'slot',
      message: 'Slot tayang Sabtu, 19 Desember 2026 masih kosong. Curug Desember sudah siap.',
      project: 'curug',
    },
    { id: 'evaluasi', kind: 'evaluasi', message: 'Sudah sekitar 3 bulan sejak evaluasi terakhir.' },
  ],
  work: {
    videos: [
      {
        project: 'pantai-juli',
        name: 'Pantai Juli',
        status: 'tayang',
        upload_date: '2026-12-05',
        manual_min: 210,
        auto_min: 90,
        machine_min: 45,
        steps: { rencana_edit: 120, klip_scene: 90 },
      },
      { project: 'curug', name: 'Curug Desember', status: 'siap_upload', manual_min: 0, auto_min: 0, machine_min: 20, steps: {} },
    ],
    counted: 1,
    avg_hours: 3.5,
    avg_step_min: { rencana_edit: 120, klip_scene: 90 },
    target_hours: 4,
  },
  steps: workSteps,
  ...over,
});

export const musicTrack = (over: Partial<MusicTrack> = {}): MusicTrack => ({
  id: 'ombak-pagi',
  file: 'ombak-pagi.mp3',
  title: 'Ombak Pagi',
  artist: 'Artis Contoh',
  moods: ['pantai_ceria'],
  bpm: 120,
  duration_s: 125,
  source: 'pixabay',
  license: 'Pixabay Content License',
  source_url: 'https://contoh.example/ombak',
  proof_file: 'ombak-pagi.lisensi.png',
  credit: 'Ombak Pagi oleh Artis Contoh',
  source_label: 'Pixabay',
  usable: true,
  file_exists: true,
  license_missing: [],
  license_warnings: [],
  usage: { uses: 0, projects: 0, overused: false },
  ...over,
});

const moodIds = [
  ['pantai_ceria', 'Pantai ceria', 100, 130],
  ['gunung_tenang', 'Gunung tenang', 60, 90],
  ['energik', 'Energik', 115, 150],
] as const;

export const musicBank = (over: Partial<MusicBank> = {}): MusicBank => ({
  schema_version: 2,
  tracks: [musicTrack()],
  stock: {
    moods: [
      { id: 'pantai_ceria', label: 'Pantai ceria', usable: 1, incomplete: 0, target: 3, short_by: 2 },
      { id: 'gunung_tenang', label: 'Gunung tenang', usable: 0, incomplete: 1, target: 3, short_by: 3 },
      { id: 'energik', label: 'Energik', usable: 3, incomplete: 0, target: 3, short_by: 0 },
    ],
    usable: 1,
    incomplete: 0,
    untagged: [],
  },
  moods: moodIds.map(([id, label, bpm_min, bpm_max]) => ({ id, label, bpm_min, bpm_max })),
  story_parts: [
    { id: 'pembuka', label: 'Pembuka' },
    { id: 'puncak', label: 'Momen puncak' },
  ],
  sources: [
    { id: 'youtube_audio_library', label: 'YouTube Audio Library' },
    { id: 'pixabay', label: 'Pixabay' },
    { id: 'lainnya', label: 'Lainnya' },
  ],
  inbox: [],
  inbox_folder: '/data/music/inbox',
  suggestions: null,
  job: {
    running: false,
    kind: '',
    track: '',
    percent: 0,
    message: '',
    last_kind: '',
    last_ok: true,
    last_message: '',
    finished_at: '',
  },
  ...over,
});
