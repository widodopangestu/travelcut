# Rancangan TravelCut: editor video otomatis untuk channel YouTube liburan keluarga

Dec 18, 2026 · @Widodo Pangestu

## Ringkasan

TravelCut adalah aplikasi C++ lokal dengan antarmuka web. Masukannya footage mentah liburan keluarga, keluarannya video YouTube siap upload: video, Shorts, subtitle, thumbnail, dan metadata. Semua AI berjalan di komputer sendiri lewat Ollama dan whisper.cpp, tanpa API berbayar.

**Tujuan channel tahap awal:** liburan keluarga ke alam pegunungan dan pantai dekat rumah, trip setiap akhir pekan, upload 1 video panjang per 1–2 minggu ditambah 2–3 Shorts per minggu.

**Target program:** beban kerja manual per video turun ke 2–4 jam, dari footage masuk sampai siap upload.

**Prinsip rancangan:**

- Lokal dan privat: footage keluarga tidak pernah keluar dari komputer.
- Manusia tetap memutuskan: AI menyusun rencana edit, Anda meninjau dan mengoreksinya sebelum render.
- Bertahap dan bisa dilanjutkan: tiap tahap pipeline menyimpan hasil ke disk, jadi bisa diulang atau dilanjutkan tanpa mengulang dari awal.
- Semua bisa diatur tanpa compile ulang: prompt LLM, template shot, format video, dan gaya channel disimpan sebagai file teks/YAML.
- Liburan tetap nomor satu: fitur kalender dan shot list dibuat untuk mengurangi beban, bukan menambah tekanan.

## Ukuran keberhasilan

Program dinilai dari dua hal: seberapa ringan kerja Anda, dan seberapa baik video yang dihasilkan. Angka di bawah adalah target awal; setelah 5 video pertama, ganti dengan angka nyata Anda.

| Ukuran | Target awal | Diukur dari |
| --- | --- | --- |
| Jam kerja manual per video panjang | ≤ 4 jam | Pencatatan waktu kerja otomatis (Fase 10) |
| Rencana edit AI yang dipakai tanpa diubah | ≥ 60% segmen | Selisih edit\_plan awal dan final |
| Video lolos pemeriksa kualitas tanpa perbaikan | ≥ 80% | Laporan pemeriksa kualitas (Fase 6B) |
| Shot wajib terpenuhi per trip | ≥ 85% | Laporan kekurangan footage |
| Jadwal upload terpenuhi | Semua jadwal dalam 3 bulan | Kalender konten |
| Penonton yang bertahan di 30 detik pertama | Naik dari video ke video | Impor CSV YouTube Studio (Fase 14) |
| Rasio klik thumbnail (CTR) | Naik dari video ke video | Impor CSV YouTube Studio |
| Keluarga masih menikmati | “Ya” di setiap evaluasi 3 bulanan | Catatan evaluasi keluarga |

Ukuran channel sengaja dinilai dari **tren**, bukan angka mutlak, karena angka yang wajar berbeda untuk tiap niche dan ukuran channel.

## Arsitektur dan stack teknologi

Program terdiri dari tiga lapisan: library inti C++ (`travelcut_core`), dua program yang memakainya (CLI dan server web), dan frontend React yang dibuka di browser. Pekerjaan berat dijalankan oleh FFmpeg, whisper.cpp, Ollama, dan ImageMagick. Kode C++ hanya mengatur alurnya.

*Diagram: Semua proses berjalan di komputer sendiri; C++ hanya mengatur alurnya (arsitektur TravelCut · 4 lapisan)*

Browser dan HP hanya bicara dengan server; CLI dan server memakai library inti yang sama, dan library inti memanggil lima alat yang melakukan pekerjaan berat.

| Kebutuhan | Pilihan | Catatan |
| --- | --- | --- |
| Bahasa & build | C++20, CMake ≥ 3.24, vcpkg (manifest mode) | Kembangkan dulu di Linux/WSL2, port ke Windows belakangan |
| Transkripsi | whisper.cpp sebagai library | Model `ggml-large-v3-turbo` (GPU) atau `medium` (CPU), bahasa `id`; backend Vulkan (utama) atau CUDA (varian `-cuda`) |
| LLM teks | Ollama REST API, `qwen2.5:7b` | Naikkan ke `qwen2.5:14b` untuk tahap plan jika JSON sering kacau |
| LLM vision | Ollama, `qwen2.5vl:7b` (alternatif `gemma3`, `llava`) | Gambar dikirim base64, diperkecil ke 768 px |
| HTTP ke Ollama | cpr | Structured output lewat field `format` (JSON schema) |
| Video & audio | FFmpeg/ffprobe sebagai proses eksternal lewat reproc | Argumen berupa vector, bukan string shell |
| Analisis gambar | OpenCV | Deteksi scene, blur, goyang, eksposur, crop 9:16, resize keyframe, ukur kontras thumbnail |
| Grafis | ImageMagick 7 (`magick`) sebagai proses eksternal lewat reproc | Thumbnail, teks lokasi, kartu biaya; argumen diuji dengan golden file seperti FFmpeg |
| Data & config | nlohmann-json, json-schema-validator, yaml-cpp |  |
| CLI & log | CLI11, spdlog |  |
| Server web | Drogon | REST, WebSocket, file statis, HTTP Range |
| Frontend | React + Vite + TypeScript + Tailwind + TanStack Query | PWA untuk mode offline di HP |
| Komponen UI | wavesurfer.js, dnd-kit, Leaflet, Dexie | Waveform, drag-and-drop timeline, peta, penyimpanan offline |
| Test | Catch2 (C++), Vitest (frontend) |  |

**Perangkat yang disarankan:** GPU dengan VRAM ≥ 8 GB (NVIDIA disarankan karena render memakai NVENC; GPU AMD/Intel tetap bisa dipakai whisper.cpp lewat Vulkan, render memakai libx264), RAM 16–32 GB, SSD dengan ruang kosong ≥ 200 GB untuk footage dan file kerja. Tanpa GPU program tetap jalan, hanya jauh lebih lambat.

**Catatan VRAM:** `qwen2.5:14b` (q4) butuh sekitar 9–10 GB, jadi tidak muat penuh di GPU 8 GB dan sebagian berjalan di CPU (lambat). Dengan VRAM 8 GB, `doctor` menyarankan fallback `qwen2.5:7b`; model 14B nyaman dipakai mulai VRAM 12 GB.

## Pembagian LLM: lokal dan Claude

Tugas yang banyak dan berulang memakai Ollama di komputer sendiri. Hanya 5–8 tugas per video yang menentukan kualitas cerita dan judul memakai Claude, dan Claude tidak pernah menerima gambar, video, atau suara, hanya ringkasan teks.

| Tugas | Frekuensi per video | Dikerjakan oleh |
| --- | --- | --- |
| Transkripsi, cek kualitas klip | Semua klip | Lokal tanpa LLM (whisper.cpp, OpenCV, FFmpeg) |
| Deskripsi keyframe (vision) | 100–400 gambar | Ollama |
| Klasifikasi jenis shot, pencocokan ke shot list | Ratusan scene | Ollama |
| Ringkasan per klip (tahap map) | Puluhan klip | Ollama |
| Label mood lagu | Per lagu baru | Ollama |
| Rencana edit (tahap reduce) | 1–3 | Claude |
| Shot list dari brief trip | 1 | Claude |
| Laporan kekurangan + saran untuk besok | 1 per malam | Claude |
| Judul, deskripsi, tag, chapter | 1 | Claude |
| Teks thumbnail | 1 | Claude |

**Mode saat ini: tempel manual.** Untuk tugas Claude, program berhenti dengan status “menunggu jawaban” dan menampilkan paket prompt (instruksi, JSON schema, data ringkas). Anda menyalinnya ke chat Claude dengan langganan bulanan, lalu menempel jawabannya kembali. Program memvalidasi JSON dan melanjutkan pipeline. Tidak ada API key dan tidak ada tagihan tambahan.

**Aturan untuk semua tugas Claude:**

- Nama anggota keluarga diganti peran (“Kakak”, “Adik”) di paket prompt, lalu dikembalikan setelah jawaban diterima. Daftar nama dan perannya diambil dari `data/glossary.yaml` (ada sejak Fase 2), ditambah anggota di brief trip jika ada (Fase 8).
- Data dikirim sebagai JSON ringkas, bukan transkrip mentah.
- Jawaban yang tidak valid ditolak dengan pesan yang menjelaskan kesalahannya, supaya bisa ditempel ulang.
- Jika Anda melewati sebuah tugas, program memakai Ollama (`qwen2.5:14b`) sebagai pengganti.

```yaml
llm:
  premium_provider: manual        # manual | none  (nanti: claude_code | anthropic_api)
  fallback: ollama:qwen2.5:14b
  anonymize_names: true
  routing:
    vision_keyframe:  ollama:qwen2.5vl:7b
    clip_summary:     ollama:qwen2.5:7b
    shot_classify:    ollama:qwen2.5:7b
    shot_match:       ollama:qwen2.5:7b
    music_tagging:    ollama:qwen2.5:7b
    story_plan:       premium
    shot_plan:        premium
    gap_report:       premium
    youtube_metadata: premium
    thumbnail_text:   premium
```

**Sebelum Fase 12:** tugas yang nanti bertanda `premium` (rencana edit, metadata, teks thumbnail) dikerjakan Ollama. Sejak Fase 3, semua tugas LLM sudah memanggil interface `ILlmProvider` (dengan `OllamaProvider` sebagai satu-satunya implementasi), sehingga Fase 12 cukup menambah `LlmRouter` dan `ManualProvider` tanpa mengubah tahap pipeline.

**Rencana setelah channel menghasilkan:** tambahkan provider `anthropic_api` (Sonnet untuk rencana edit dan shot list, Haiku untuk metadata dan teks thumbnail) dengan saldo prabayar, isi ulang otomatis dimatikan, batas token per proyek dan per bulan, prompt caching, dan cache jawaban di disk. Karena routing sudah memakai kata `premium`, perpindahannya cukup dengan mengubah `premium_provider`.

## Menjaga kualitas hasil AI

Kualitas AI dijaga dengan data, bukan perasaan: setiap perubahan prompt atau model diuji pada kumpulan proyek contoh yang sama, dan setiap koreksi Anda dicatat sebagai umpan balik.

- **Golden set:** 3–5 proyek contoh di `tests/golden_projects/` (satu pantai, satu pegunungan, satu trip pendek) berisi ringkasan klip dan jawaban yang dianggap bagus. Ukuran file kecil karena hanya berisi JSON, bukan video.
- **Evaluasi otomatis:** perintah `travelcut eval` menjalankan semua prompt pada golden set dan menilai hasilnya dengan aturan yang bisa dihitung: JSON valid, struktur format terpenuhi, durasi sesuai target, shot wajib masuk, tidak ada fakta lokasi karangan, panjang judul sesuai. Skornya dibandingkan dengan versi sebelumnya.
- **Versi prompt:** setiap file di `prompts/` punya nomor versi di bagian atasnya; hasil AI mencatat versi prompt dan model yang dipakai.
- **Umpan balik di GUI:** tombol suka/tidak suka dan kolom catatan pada rencana edit, shot list, judul, dan thumbnail. Selisih antara rencana AI dan hasil akhir Anda dicatat otomatis.
- **Contoh terbaik masuk prompt:** 2–3 hasil yang paling Anda sukai disimpan sebagai contoh di prompt berikutnya (few-shot), sehingga gaya AI makin mirip gaya channel Anda.
- **Tinjauan bulanan:** halaman “Kualitas AI” menampilkan persentase segmen AI yang dipakai tanpa diubah, alasan koreksi yang paling sering, dan skor eval per versi prompt.

Aturan untuk Claude Code: prompt hanya boleh diubah jika skor `travelcut eval` tidak turun. Aturan ini berlaku mulai Fase 15, saat `travelcut eval` tersedia; sebelumnya prompt boleh diubah bebas, tapi nomor versinya tetap dinaikkan di setiap perubahan.

**Data untuk evaluasi dikumpulkan sejak awal:** rencana pertama dari AI disimpan sebagai `edit_plan.<format>.ai.json` sejak Fase 4, dan jam kerja manual dicatat dengan `travelcut worklog` sejak Fase 6. Dengan begitu, video-video pertama sudah punya angka nyata untuk tabel Ukuran keberhasilan, walaupun halaman Kualitas AI dan kalender baru dibuat belakangan.

## Struktur repo dan model data

Repo dipisah menjadi library inti dan program yang memakainya, supaya CLI dan server web berbagi kode yang sama.

```
travelcut/                    # repo GitHub (private) — TANPA data pribadi
├── CLAUDE.md                 # instruksi tetap untuk Claude Code
├── docs/DESIGN.md            # dokumen ini (ekspor Markdown)
├── docs/openapi.yaml         # spesifikasi API server
├── docs/panduan/*.md         # panduan pengguna, tampil di GUI
├── .github/workflows/        # ci.yml (setiap push), release.yml (tag v*)
├── .gitignore, LICENSE, CHANGELOG.md
├── CMakeLists.txt, CMakePresets.json, vcpkg.json
├── src/
│   ├── core/                 # Config, Project, Models (+ to_json/from_json), Paths
│   ├── stages/               # IStage + tahap pipeline
│   ├── services/             # OllamaClient, WhisperEngine, FFmpegRunner,
│   │                         # ImageRenderer, SceneDetector, FootageQuality, SunCalc
│   ├── cli/main.cpp          # travelcut
│   └── server/               # travelcut-server (Drogon), JobManager
├── web/                      # frontend React (PWA)
├── prompts/*.md              # semua prompt LLM, dibaca saat runtime
├── schemas/*.schema.json     # JSON schema semua file JSON/YAML, di-embed ke binary
├── tools/                    # pemeriksa file terlarang, hook git
├── defaults/                 # nilai bawaan yang aman untuk dipublikasikan,
│   │                         # disalin 1:1 ke <DATA> saat pertama jalan
│   ├── config.yaml, style.yaml
│   └── data/
│       ├── quality.yaml, safe_zones.yaml
│       ├── shot_templates/*.yaml # pantai, pegunungan, kuliner, ...
│       └── formats/*.yaml        # panduan_keluarga, shorts, ...
├── packaging/                # AppImage, installer Windows, (opsional) macOS
└── tests/                    # termasuk golden/, golden_projects/, dan
                              # generator media sintetis (data fiktif)

<DATA>/                       # folder data pengguna, di luar repo
├── config.yaml, style.yaml   # salinan defaults/ yang sudah Anda ubah
├── data/                     # quality.yaml, safe_zones.yaml, formats/, shot_templates/
│                             # (dari defaults/data/), locations.json, glossary.yaml,
│                             # shot_history.json, music_history.json,
│                             # eval_history.json, llm_usage.json
├── music/
│   ├── inbox/                # lagu baru yang belum diproses (Fase 11)
│   ├── library/              # lagu yang sudah diproses
│   └── music_library.json
├── brand/                    # logo, intro/outro, font
├── models/                   # model whisper, model deteksi orang (Fase 9)
└── work/<project>/           # hasil tiap tahap per proyek
```

Karena struktur `defaults/` sama dengan `<DATA>`, setiap path `data/...` di dokumen ini berlaku untuk keduanya: program membaca dari `<DATA>`, dan `defaults/` hanya sumber salinan awal. File di `defaults/` yang belum ada di `<DATA>` disalin otomatis saat update, tanpa menimpa file yang sudah Anda ubah.

File hasil kerja per proyek di `work/<project>/`:

| File | Dibuat oleh | Isi utama |
| --- | --- | --- |
| `project.json` | new | nama, folder input, format, tema, status (`rencana`, `direkam`, `diedit`, `siap_upload`, `terjadwal`, `tayang`; ada sejak Fase 1), tanggal trip & upload |
| `brief.json` | Rencana Rekam | destinasi, hari, anggota keluarga, aktivitas, peralatan, catatan lokasi |
| `shotlist.json` | ShotPlanner | item shot: hari, bagian cerita, kategori, prioritas, durasi minimal, tips, status, klip yang cocok |
| `clips.json` | ingest | durasi, waktu rekam, GPS, resolusi, fps, rotasi, path proxy |
| `transcript.json` + `*.srt` | transcribe | segmen dan kata dengan timestamp |
| `scenes.json` | analyze | keyframe, deskripsi AI, kategori shot, skor, masalah kualitas |
| `gap_report.json/.md` | evaluasi | shot terpenuhi, perlu diulang, belum ada, saran untuk besok |
| `clip_summaries.json` | plan | ringkasan per klip, bagian cerita yang cocok, momen terbaik (langkah map; sejak Fase 4) |
| `edit_plan.<format>.json` | plan, editor | segmen (klip, start, end, alasan), bagian cerita, judul bab, teks lokasi, mood musik, area blur (Fase 7C), segmen narasi (Fase 13) |
| `edit_plan.<format>.ai.json` | plan | salinan rencana pertama dari AI, tidak pernah ditimpa (untuk ukuran “dipakai tanpa diubah”) |
| `music.json` | music | lagu per bagian, volume, ducking, sidik jari rencana edit (sejak Fase 5) |
| `render.<format>[.preview].json` | render | file hasil, timeline bagian dan segmen di video (untuk chapter), encoder, loudness, peringatan (sejak Fase 5) |
| `output/` | render, thumbnail | video final, preview, Shorts, 3 thumbnail |
| `youtube.json/.txt` | metadata | 3 opsi judul, deskripsi, tag, chapter, kredit musik |
| `quality_report.json` | check | temuan hijau/kuning/merah dengan detik/bagian bermasalah |
| `backup.json` | backup | daftar salinan footage, checksum SHA-256, tanggal verifikasi |
| `worklog.json` | worklog, server | durasi tiap tahap (mesin) dan jam kerja manual per langkah |
| `costs.json` | Fase 9 | rincian biaya perjalanan untuk kartu rekap |
| `kids_rating.json` | Fase 9 | Nilai dari Anak-Anak: skor per anak dan kutipan |
| `narration/` | Fase 13 | rekaman narasi mentah dan hasil pengurangan noise |
| `analytics/` | Fase 14 | CSV YouTube Studio yang diimpor dan hasil parsingnya |
| `manual/<tugas>.prompt.md`, `.answer.json` | Fase 12 | paket prompt mode tempel manual dan jawaban yang ditempel |
| `logs/` | semua | log per proyek |
| `jobs.json` | server | status job yang sedang/selesai berjalan |

Setiap file JSON di atas punya `schema_version` dan JSON schema di repo.

**Folder data pengguna (`<DATA>`):** `~/.local/share/travelcut` di Linux, `%APPDATA%\TravelCut` di Windows, `~/Library/Application Support/TravelCut` di macOS, dan bisa dipindah ke disk lain lewat pengaturan. Setiap path `data/...`, `music/...`, `brand/...`, dan `work/...` di dokumen ini berada di dalam `<DATA>`, bukan di repo. Saat pertama dijalankan, program menyalin isi `defaults/` ke `<DATA>`; repo hanya berisi nilai bawaan, template, dan data contoh fiktif. File global di `<DATA>`: `music/music_library.json` (file, judul, artis, mood, bpm, durasi, sumber, lisensi, teks kredit), `data/music_history.json` (lagu yang dipakai per proyek), `data/shot_history.json`, `data/locations.json`, dan `data/glossary.yaml` (nama tempat, anggota keluarga beserta perannya untuk anonimisasi, istilah lokal).

## Pipeline 8 tahap

Setiap tahap adalah kelas yang mengimplementasikan `IStage`, menerima callback progress dan token pembatalan, lalu menyimpan hasilnya ke `work/<project>/`. Tahap yang sudah selesai dilewati kecuali diminta ulang (`--from`).

1. **ingest**: memindai folder input, membaca metadata dengan ffprobe, mengurutkan klip secara kronologis, dan membuat proxy 540p H.264 untuk preview di browser (termasuk HEVC dari iPhone dan file .MOV/.MTS). Menangani rotasi video HP dan klip tanpa audio.
2. **transcribe**: whisper.cpp per klip, bahasa Indonesia, timestamp per kata, VAD untuk melewati bagian hening.
3. **analyze**: deteksi scene (OpenCV), 1–3 keyframe per scene, cek kualitas tanpa LLM (blur, goyang, eksposur, audio angin/pecah, durasi, orientasi), lalu model vision memberi deskripsi, kategori shot, dan skor (keindahan, ada keluarga, momen menarik). Frame blur tidak dikirim ke LLM.
4. **plan**: LLM membaca ringkasan klip, transkrip, scene, format video, dan `style.yaml`, lalu menyusun `edit_plan`. Memakai map-reduce: ringkas tiap klip dulu, baru susun cerita. Validasi: timestamp di dalam durasi klip, total durasi ±15% dari target, porsi tiap bagian ±20% dari porsi di format, segmen ≥ 1,5 detik, tidak memotong di tengah kalimat, semua bagian format terisi, 20 detik terakhir disisakan untuk end screen. Jika tidak valid, error dikirim balik ke LLM, maksimal 3 kali. Rencana pertama yang lolos validasi disimpan juga sebagai `edit_plan.<format>.ai.json`.
5. **music**: memilih lagu per bagian berdasarkan mood dan durasi, menghindari lagu yang baru dipakai.
6. **render**: normalisasi ke 1920×1080 30 fps (klip vertikal diberi latar blur), potong segmen ke file sementara, gabung dengan `xfade`, overlay teks lokasi, subtitle opsional, intro/outro, preset warna per tema, ducking musik dengan `sidechaincompress`, `loudnorm` 2-pass ke −14 LUFS. NVENC jika tersedia, fallback libx264. Mode `--preview` 640×360.
7. **thumbnail**: 3 frame dengan skor tertinggi menjadi 3 varian thumbnail 1280×720 lewat ImageMagick (`magick`).
8. **metadata**: 3 opsi judul, deskripsi SEO bahasa Indonesia, tag, chapter dari timestamp render sebenarnya, dan blok kredit musik.

Langkah opsional **evaluasi footage** berjalan setelah analyze: mencocokkan scene dengan shot list dan membuat laporan kekurangan (lihat bagian Saran pengambilan footage).

**Perintah CLI:**

```
travelcut doctor                                               # Fase 1
travelcut new <project> --input <folder> [--format panduan_keluarga] [--tema pantai]
travelcut run <project> [--from <tahap>] [--to <tahap>]
travelcut clock <project> [--set <perangkat>=<selisih>] [--match <klip>@<detik> <klip>@<detik>]  # Fase 2
travelcut diagnose [<project>] --out <file.zip>                # paket diagnosis, Fase 1
travelcut plan-edit <project>                                  # Fase 4
travelcut render <project> [--preview] [--format shorts]       # Fase 5
travelcut backup <project> --to <folder>                       # Fase 6
travelcut clean <project> | travelcut archive <project>        # Fase 6
travelcut worklog <project> <langkah> <menit>                  # Fase 6, diotomatiskan di Fase 10
travelcut check <project>                                      # Fase 6B
travelcut answer <project> <tugas> <file>                      # Fase 12
travelcut eval [--prompt <nama>] [--provider ollama|manual-fixture]  # Fase 15
travelcut shotlist <project>                                   # Fase 8
travelcut gaps <project>                                       # Fase 8
travelcut calendar [--bulan YYYY-MM] [--json]                  # Fase 10
travelcut schedule <project> [--trip-mulai] [--trip-selesai] [--tayang] [--tipe]  # Fase 10
travelcut status <project> terjadwal --tanggal YYYY-MM-DD      # Fase 10
travelcut review [--seru ya|lumayan|tidak --pertahankan --ubah] # Fase 10
travelcut setup [--non-interactive]                            # Fase 16
```

## Server web dan frontend

`travelcut-server` menjalankan API dan menyajikan frontend dari satu binary. Anda membukanya di `http://localhost:8080`, atau dari HP di Wi-Fi yang sama jika mode LAN diaktifkan.

**Aturan server:**

- Default hanya mendengarkan `127.0.0.1`. Mode LAN wajib memakai token yang dibuat acak saat pertama jalan.
- Mode LAN wajib HTTPS. Browser hanya mengizinkan Service Worker (PWA offline), mikrofon (rekam narasi), dan notifikasi di *secure context*, yaitu `https://` atau `localhost`; `http://192.168.x.x` tidak termasuk. Server membuat CA lokal dan sertifikat saat mode LAN diaktifkan, dan halaman Pengaturan menampilkan QR untuk memasang sertifikat CA di HP beserta panduannya. Alternatif yang didukung: Tailscale dengan HTTPS.
- JobManager: satu worker untuk tugas berat, status disimpan ke `jobs.json`, bisa dibatalkan, dan pulih setelah server restart.
- WebSocket `/ws` mengirim progress `{type, project, job_id, stage, percent, message, timestamp}`.
- `/media/...` melayani video dengan HTTP Range supaya bisa di-seek, dan menolak path traversal.
- Frontend hasil build bisa di-embed ke binary (opsi CMake `EMBED_WEB=ON`).

**Endpoint utama:**

| Kelompok | Endpoint | Fase |
| --- | --- | --- |
| Proyek | `GET/POST /api/projects`, `GET/DELETE /api/projects/{id}`, `PATCH /api/projects/{id}/status` | 7A |
| Data proyek | `GET /api/projects/{id}/clips`, `/scenes`, `/transcript` | 7A |
| Rencana edit | `GET/PUT /api/projects/{id}/plan` (PUT memvalidasi), `GET /api/projects/{id}/plan/history` | 7A |
| Menjalankan tahap | `POST /api/projects/{id}/stages/{stage}/run` → `job_id` | 7A |
| Job | `GET /api/jobs?project={id}`, `POST /api/jobs/{id}/cancel` | 7A |
| Metadata | `GET/PUT /api/projects/{id}/metadata` | 7A |
| Pemeriksa kualitas | `POST/GET /api/projects/{id}/quality-report` | 7A |
| Backup & diagnosis | `GET/POST /api/projects/{id}/backup`, `POST /api/projects/{id}/diagnose` | 7A |
| Lain-lain | `GET /api/music`, `GET/PUT /api/settings`, `GET /api/fs/browse?path=`, `GET /api/system/doctor` | 7A |
| Kamus & subtitle | `GET/PUT /api/glossary`, `GET/PUT /api/projects/{id}/subtitles` | 7C |
| Mode tempel manual | `GET /api/projects/{id}/manual`, `GET /api/projects/{id}/manual/{tugas}/prompt`, `POST /api/projects/{id}/manual/{tugas}/answer`, `POST /api/projects/{id}/manual/{tugas}/skip` | 12 (API di 7A) |
| Evaluasi AI | `GET /api/eval/history`, `POST /api/feedback`, `GET/POST/DELETE /api/fewshot/{prompt}` | 15 (API di 7A) |
| Shot list | `POST /brief`, `GET/PUT /shotlist`, `POST /shotlist/generate`, `PATCH /shotlist/items/{itemId}`, `POST /shotlist/sync`, `GET /shotlist/export` | 8 |
| Evaluasi footage | `POST/GET /api/projects/{id}/gap-report` | 8 |
| Lokasi, biaya, nilai anak | `GET/PUT /api/locations`, `GET/PUT /api/projects/{id}/costs`, `GET/PUT /api/projects/{id}/kids-rating`, `GET /api/sun?lat=&lon=&date=` | 9 |
| Kalender & waktu kerja | `GET /api/calendar`, `PATCH /api/projects/{id}`, `GET/POST /api/projects/{id}/worklog`, `GET/POST /api/reviews` | 10 |
| Bank musik | `GET/PATCH /api/music/{id}`, `POST /api/music/upload`, `GET /api/music/report` | 11 |
| Narasi | `POST /api/projects/{id}/narration` | 13 |
| Data penonton & upload | `POST /api/projects/{id}/analytics/import`, `GET /api/projects/{id}/analytics`, `GET/PATCH /api/projects/{id}/upload-checklist` | 14 |

Semua endpoint dicatat di `docs/openapi.yaml`; fase yang menambah endpoint juga memperbarui file itu.

**Halaman frontend:**

1. Dashboard proyek dan kalender konten
2. Rencana Rekam: brief trip dan shot list
3. Di Lokasi: checklist offline untuk HP (PWA)
4. Pipeline: 8 tahap, progress, dan log
5. Klip & Scene: grid keyframe, skor, transkrip yang bisa diklik
6. Evaluasi Footage: shot terpenuhi atau kurang, kualitas klip, saran untuk besok
7. Editor Rencana Edit: timeline per bagian cerita, drag-and-drop, waveform untuk start/end, preview urutan, undo/redo
8. Musik: lagu per bagian, cuplikan, volume dan ducking
9. Render: preview dan final, progress, unduh
10. Publikasi: pilih thumbnail, edit judul/deskripsi/tag/chapter, tombol salin
11. Perpustakaan Lokasi: daftar dan peta tempat favorit
12. Pengaturan: model, style, library musik, template format

**Standar UX:**

- Simpan otomatis setiap perubahan, dengan undo/redo di editor dan riwayat versi edit plan.
- Pintasan keyboard ala editor video: Spasi (putar/jeda), J/K/L (mundur/jeda/maju), I/O (titik masuk/keluar), S (potong), Ctrl+Z (undo); daftar pintasan di panel Bantuan.
- Tidak ada aksi yang merusak tanpa konfirmasi; menghapus segmen atau proyek bisa dibatalkan.
- Proses panjang selalu menampilkan progress, perkiraan sisa waktu, dan tombol batal; Anda boleh menutup browser tanpa menghentikan proses.
- Tampilan nyaman di laptop 1366×768 dan HP 375 px, tema terang/gelap, ukuran teks bisa diperbesar.
- Kontras warna dan ukuran tombol memenuhi pedoman aksesibilitas WCAG AA.
- Semua teks antarmuka berbahasa Indonesia sederhana, tanpa istilah teknis yang tidak dijelaskan di glosarium.

## Saran pengambilan footage

Fitur ini memandu perekaman di tiga waktu: sebelum berangkat, di lokasi, dan setiap malam selama trip. Kualitas edit otomatis bergantung pada stok footage, jadi fitur ini menaikkan kualitas semua tahap sesudahnya.

**1. Sebelum berangkat: shot list.** Anda mengisi brief (destinasi, tanggal, jumlah hari, anggota keluarga dan usia, aktivitas, peralatan, catatan lokasi). ShotPlanner memilih template bawaan sesuai tema, lalu LLM menyesuaikannya. Setiap item berisi hari, bagian cerita, kategori, prioritas (wajib/bagus/opsional), durasi minimal, orientasi, dan tips. Kategori shot: establishing, detail/B-roll, reaksi, bicara ke kamera, perjalanan, kuliner, transisi, timelapse, drone, dan penutup.

**2. Di lokasi: checklist di HP.** PWA yang tetap jalan tanpa sinyal (data di IndexedDB), tombol besar untuk dicentang, filter “hari ini” dan “wajib”, kartu tips cepat, dan sinkronisasi otomatis saat kembali tersambung.

**3. Setiap malam: evaluasi dan laporan kekurangan.** Setelah ingest dan analyze, scene dicocokkan dengan item shot list. Laporannya menyebut shot yang sudah ada, yang perlu diulang beserta alasannya, yang belum ada, ketidakseimbangan jenis shot, dan saran konkret untuk besok.

| Masalah kualitas | Cara deteksi (tanpa LLM) |
| --- | --- |
| Goyang | Optical flow OpenCV dari frame sampel |
| Blur / tidak fokus | Variance of Laplacian |
| Terlalu gelap atau terang | Histogram luminans dan persentase piksel terpotong |
| Suara angin, ombak, air terjun, audio pecah | ffmpeg `astats`/`volumedetect`, energi frekuensi rendah dan broadband |
| Terlalu pendek | Durasi < 3 detik |
| Orientasi vertikal | Metadata rotasi / resolusi |

**4. Belajar dari video sebelumnya.** Kategori shot yang dipakai di edit final dicatat ke `shot_history.json` dan dipakai ShotPlanner untuk trip berikutnya.

**Batas LLM lokal:** model tidak punya akses internet dan bisa salah tentang tempat wisata. Prompt melarang LLM mengarang fakta lokasi (jam buka, harga, nama spot) kecuali tertulis di catatan Anda. LLM fokus pada teknik, cerita, dan momen keluarga.

## Format video dan tema pantai/pegunungan

Format utama channel adalah **panduan keluarga** dengan sentuhan **petualangan keluarga**. Formatnya mudah ditemukan lewat pencarian, sementara unsur keluarga membuat penonton berlangganan. Dari satu trip lahir 1 video panjang dan 3–5 Shorts.

Setiap format disimpan di `data/formats/*.yaml`: target durasi, rasio, bagian cerita dengan porsi durasi, aturan editing, pola judul, gaya thumbnail, dan shot wajib tambahan.

| Format | Durasi | Dipakai untuk |
| --- | --- | --- |
| `panduan_keluarga` | 10–15 menit | Video utama: info praktis, biaya, reaksi keluarga |
| `petualangan_keluarga` | 12–20 menit | Trip yang ceritanya kuat (camping, sunrise) |
| `shorts` | 30–60 detik, 9:16 | 3–5 per trip, crop otomatis mengikuti posisi orang |
| `sinematik` | 2–5 menit | Opsional, film tanpa narasi |
| `peringkat_versi_anak` | 8–12 menit | Kompilasi beberapa trip, nilai dari anak-anak |

**Struktur `panduan_keluarga` (±12 menit):**

| Waktu | Bagian |
| --- | --- |
| 0:00–0:30 | Hook: momen terbaik + janji isi video |
| 0:30–1:30 | Perjalanan dan transportasi (biaya, durasi, tips bawa anak) |
| 1:30–3:00 | Penginapan atau persiapan |
| 3:00–9:00 | 3–5 spot: establishing, aktivitas, reaksi anak, info tiket/jam, tips |
| 9:00–10:30 | Kuliner |
| 10:30–11:30 | Rekap total biaya (kartu di layar) |
| 11:30–12:00 | Kesan keluarga + nilai dari anak-anak |

**Tema awal: digilir tiap siklus 2 minggu.**

|  | Pantai | Pegunungan |
| --- | --- | --- |
| Sub-tipe | pasir putih, tebing, muara | kebun teh, curug, danau, camping, bukit sunrise, kawah |
| Shot khas | anak lari ke ombak, jejak kaki, kerang, istana pasir, sunset & siluet | kabut tersingkap, jalan berkelok, embun, napas beruap, api unggun, sunrise |
| Waktu rekam terbaik | 07–09 dan 15.30–sunset | pagi (kabut, sunrise) |
| Audio | angin dan ombak: mic dengan penutup bulu | air terjun keras: bicara agak jauh dari curug |
| Kamera | lindungi dari pasir dan air asin | lensa berembun saat pindah suhu |
| Preset warna | `pantai_cerah` | `gunung_sejuk` |
| Mood musik | `pantai_ceria`, `tropis_santai` | `gunung_tenang`, `petualangan_hutan` |

**Fitur pendukung tema:**

- Kalkulator matahari offline (algoritma NOAA): sunrise, sunset, golden hour, dan blue hour dari koordinat dan tanggal.
- Perpustakaan Lokasi: tempat favorit dengan koordinat, waktu tempuh, tiket, fasilitas, ramah anak/stroller, catatan keselamatan, dan nilai anak-anak, ditampilkan di peta. Data cuaca dan gelombang diisi manual.
- Nilai dari Anak-Anak: skor 1–5 per anak (seru, makanan, pemandangan, capek) dan kutipan lucu, ditampilkan sebagai kartu di akhir video.

**Contoh judul:** “Pantai Tersembunyi Dekat {Kota} – Total Biaya Cuma Rp…”, “Curug Ramah Anak di {Daerah}: Jalurnya Berapa Lama?”, “Kejar Sunrise di Bukit {Nama} Bawa Balita, Kuat Nggak?”

## Standar kualitas video dan pemeriksa otomatis

Setiap video harus lolos pemeriksa kualitas otomatis sebelum berstatus “siap upload”. Standar disimpan di `data/quality.yaml` dan bisa diubah per format, sehingga AI dan Anda memakai ukuran yang sama.

| Aspek | Standar awal |
| --- | --- |
| Hook | Momen terkuat dalam 15 detik pertama; logo channel ≤ 3 detik dan muncul sesudah hook |
| Ritme | B-roll 3–8 detik per segmen; tidak ada gambar tanpa perubahan visual > 20 detik kecuali bicara ke kamera |
| Audio | −14 LUFS terintegrasi, true peak ≤ −1 dBTP; musik turun saat ada suara bicara; tidak ada hening tak sengaja > 2 detik |
| Gambar | Tidak ada frame hitam atau beku yang tak disengaja; resolusi dan fps sesuai format; klip vertikal diberi latar blur |
| Teks di layar | Di dalam area aman (tidak tertutup tombol YouTube, terutama di Shorts), maksimal 2 baris, tampil ≥ 2 detik, terbaca di layar HP |
| Subtitle | Maksimal 42 karakter per baris dan 2 baris, tidak tumpang tindih, nama tempat sesuai kamus istilah |
| Thumbnail | 1280×720, ≤ 4 kata, kontras tinggi, tetap terbaca saat diperkecil seukuran daftar video di HP, gaya konsisten antar video |
| Judul | Kata kunci utama di awal karena judul sering terpotong di HP |
| Chapter | Dimulai di 00:00, minimal 3 bab, tiap bab minimal 10 detik |
| Akhir video | 20 detik terakhir disisakan untuk end screen (video berikutnya + tombol subscribe) |
| Hak & privasi | Semua lagu punya lisensi lengkap, metadata GPS terhapus, area blur sudah diterapkan |

**Cara pemeriksa bekerja (tanpa LLM):** filter ffmpeg `ebur128`, `blackdetect`, `freezedetect`, dan `silencedetect` membaca file hasil render; posisi teks dicek dari koordinat overlay terhadap peta area aman; subtitle, chapter, judul, dan lisensi dicek dari file proyek; keterbacaan thumbnail dicek dengan memperkecil gambar lalu mengukur kontras teks (OpenCV).

**Aturan yang fiturnya belum ada:** aturan yang bergantung pada fitur fase berikutnya (misalnya “area blur sudah diterapkan” sebelum alat blur Fase 7C, atau lisensi lengkap sebelum Bank Musik Fase 11) dilaporkan sebagai “belum berlaku” dan tidak dihitung merah. Aturan itu otomatis aktif setelah datanya tersedia.

Hasilnya laporan berwarna: hijau (lolos), kuning (peringatan, boleh lanjut), merah (harus diperbaiki). Setiap temuan punya tombol yang membawa Anda ke detik atau bagian yang bermasalah di editor.

## Membangun channel di luar editing

Video yang bagus perlu “rumah” yang rapi agar penonton baru menemukan video berikutnya dan berlangganan. Sebagian besar langkah ini dikerjakan sekali di YouTube Studio; program membantu menjaganya tetap konsisten.

**Sekali di awal (sebelum video pertama tayang):**

- [ ] Nama channel, foto profil, dan banner dengan gaya yang sama seperti thumbnail
- [ ] Deskripsi channel berisi siapa kalian, tema (pantai dan pegunungan dekat {kota}), dan jadwal upload
- [ ] Playlist per tema: “Pantai Dekat {Kota}”, “Pegunungan & Curug Ramah Anak”, “Total Biaya Liburan”, “Shorts”
- [ ] Trailer channel 30–60 detik (bisa dibuat dari footage trip latihan)
- [ ] Template deskripsi video: ringkasan, info lokasi, biaya, chapter, kredit musik, ajakan menonton video lain
- [ ] Pengaturan default upload: bahasa, kategori Travel & Events, pernyataan “dibuat untuk anak” sesuai kebijakan YouTube
- [ ] 3–4 video di bank video sebelum video pertama tayang

**Setiap video (dibantu program):**

| Kebiasaan | Bantuan program |
| --- | --- |
| Riset kata kunci sederhana: ketik nama tempat di kolom pencarian YouTube dan catat saran yang muncul | Kolom “Kata kunci dari pencarian” di halaman Publikasi, dipakai LLM saat menyusun judul dan deskripsi |
| Video masuk playlist yang tepat | Saran playlist berdasarkan tema dan format |
| End screen ke video berikutnya | 20 detik terakhir disiapkan otomatis dengan latar yang cocok untuk end screen |
| Shorts mengarah ke video panjang | Setiap Short dicatat dengan video panjang asalnya, dan checklist upload mengingatkan untuk menautkannya |
| Komentar pertama yang di-pin (pertanyaan untuk penonton) | Saran 3 pertanyaan dari LLM di halaman Publikasi |
| Membalas komentar di 24 jam pertama | Pengingat di checklist upload |
| Konsistensi gaya thumbnail | Template thumbnail dari folder brand, dan pratinjau berdampingan dengan 5 thumbnail sebelumnya |

**Ide konten turunan dari arsip:** video peringkat “versi anak-anak” setiap 5–6 trip, kompilasi “5 pantai termurah”, dan video tahunan “Setahun liburan dekat rumah”. Semuanya memakai footage yang sudah ada, jadi tidak menambah beban trip.

## Kalender konten dan ritme anti-burnout

Ritmenya siklus 2 minggu: satu trip “syuting penuh” dan satu trip “santai” (Shorts saja atau tanpa kamera). Sebelum upload pertama, kumpulkan dulu 3–4 video jadi sebagai bank video.

| Hari | Minggu 1 | Minggu 2 |
| --- | --- | --- |
| Sabtu–Minggu | Trip syuting penuh | Trip santai |
| Minggu malam | Copy footage, ingest + evaluasi | — |
| Senin–Rabu | 30 menit/malam: tinjau rencana edit | Upload 2 Shorts |
| Kamis | Render dan tonton sekali | Upload 1 Short |
| Jumat | Thumbnail dan judul | Rencana trip berikutnya + shot list |
| Sabtu pagi | Upload video panjang | — |

**Fitur di program:**

- Status proyek: rencana, direkam, diedit, siap upload, terjadwal, tayang. Tampil sebagai kalender bulanan dan papan kanban.
- Target ritme diatur sendiri. Dashboard menampilkan jumlah video di bank dan peringatan lembut jika bank < 2 atau ada footage > 3 minggu belum diproses.
- Tipe trip “syuting penuh” atau “santai”. Trip santai hanya mendapat shot list ringkas untuk Shorts.
- Pencatatan otomatis waktu kerja per tahap, dan grafik rata-rata jam kerja per video.
- Evaluasi 3 bulanan: ringkasan video tayang, jam kerja, dan catatan keluarga (masih menyenangkan? apa yang mau diubah?).
- Notifikasi PWA opsional dengan bahasa yang ramah dan tidak menekan.

**Aturan keluarga:** kamera maksimal sekitar 2 jam per hari, anak yang sedang tidak mau direkam tidak dipaksa, dan target berupa proses (misalnya 26 video setahun), bukan jumlah subscriber.

## Alur kerja pengguna dari trip sampai tayang

Satu video panjang melewati 10 langkah. Kotak “Langkah berikutnya” di Dashboard selalu menunjuk langkah yang sedang aktif, sehingga Anda tidak perlu mengingat urutannya.

1. **Rencana Rekam (H-3, ±20 menit):** pilih lokasi dari Perpustakaan Lokasi, isi brief, buat shot list (paket prompt ditempel ke Claude), lalu buka checklist di HP.
2. **Di lokasi:** rekam sambil mencentang shot list; tidak perlu laptop.
3. **Malam hari (±15 menit aktif):** salin footage ke laptop, jalankan backup, lalu ingest, transkripsi, analisis, dan evaluasi. Proses panjang berjalan sendiri; baca “Saran untuk besok” sebelum tidur.
4. **Setelah pulang – Klip & Scene (±20 menit):** cek klip bermasalah, koreksi nama tempat di kamus istilah, beri tanda bintang pada momen favorit.
5. **Rencana edit (±30 menit):** tempel paket prompt cerita ke Claude, lalu tinjau timeline, pangkas, dan susun ulang segmen.
6. **Narasi & musik (±30 menit):** rekam intro dan rekap biaya, isi tabel biaya, cek lagu per bagian.
7. **Render preview (±20 menit menonton):** tonton sekali di HP, catat perbaikan, lalu perbaiki di editor.
8. **Render final + pemeriksa kualitas:** perbaiki semua temuan merah.
9. **Publikasi (±30 menit):** pilih thumbnail, rapikan judul, deskripsi, dan chapter; ikuti checklist upload; jadwalkan tayang.
10. **Sesudah tayang:** balas komentar di 24 jam pertama; seminggu kemudian impor CSV YouTube Studio dan baca grafik retensi per bagian.

Total waktu aktif sekitar 3–4 jam per video, tersebar di beberapa malam. Shorts dibuat dari proyek yang sama di langkah 7–9 dan menambah sekitar 30 menit.

## Panduan pengguna di GUI

Setiap fase wajib menghasilkan panduan pengguna berbahasa Indonesia untuk fitur yang dibuatnya. Panduan ditulis sekali di `docs/panduan/*.md`, lalu ditampilkan di GUI dan bisa dicetak sebagai satu dokumen, sehingga isinya selalu sama.

**Bentuk panduan di GUI:**

- **Tur pertama:** saat pertama dibuka, wizard memandu cek sistem (`doctor`), memilih folder musik, dan membuat proyek contoh. Proyek contoh memakai klip sintetis fiktif yang dibuat program dengan ffmpeg (`testsrc`, `sine`), karena folder `samples/` berisi footage pribadi dan tidak ikut di repo maupun di paket rilis. Jika folder `samples/` ada, wizard menawarkan memakainya.
- **Panel Bantuan per halaman:** tombol `?` di setiap halaman membuka panduan untuk halaman itu (bagian yang relevan dari `docs/panduan/`).
- **Tooltip** di setiap tombol, kolom, dan skor, dengan penjelasan satu kalimat.
- **Empty state yang memandu:** halaman kosong selalu menyebut langkah berikutnya, misalnya “Belum ada klip. Pilih folder footage untuk mulai.”
- **Pesan error yang bisa ditindaklanjuti:** apa yang terjadi, kenapa, dan apa yang harus dilakukan.
- **Kotak “Langkah berikutnya”** di Dashboard, mengikuti status proyek.
- **Glosarium:** istilah seperti proxy, B-roll, establishing shot, ducking, LUFS, dan golden hour.
- **Panduan mode Di Lokasi** dibuat sangat ringkas, bisa dibaca sekilas di HP.

Nama file panduan: `docs/panduan/<nn>[a-c]-<topik>.md`, dengan `<nn>` nomor fase dua digit dan huruf kecil untuk sub-fase, misalnya `01-instalasi.md`, `06b-pemeriksa-kualitas.md`, `07a-server.md`.

| Fase | Panduan yang dibuat |
| --- | --- |
| 1. Fondasi | Instalasi, unduh model, membaca hasil `doctor` |
| 2. Ingest & transkripsi | Menyiapkan dan mengimpor footage, format yang didukung |
| 3. Analisis | Membaca deskripsi, kategori, skor, dan masalah kualitas klip |
| 4. Perencanaan | Meninjau dan mengoreksi rencana edit |
| 5. Musik & render | Memilih lagu, preview vs render final, mengatur volume |
| 6. Thumbnail & metadata | Memilih thumbnail, merapikan judul dan deskripsi, alur upload |
| 7A. Server | Menjalankan server, membuka dari HP, mode LAN dan token |
| 7B. Frontend dasar | Tur GUI, halaman Pipeline, Klip & Scene, Pengaturan |
| 7C. Editor | Editor timeline, memangkas segmen, preview urutan, publikasi |
| 8. Saran footage | Membuat shot list, memasang PWA, mode Di Lokasi, evaluasi malam hari |
| 9. Format & tema | Memilih format, biaya perjalanan, perpustakaan lokasi, Shorts |
| 10. Kalender | Kalender, bank video, evaluasi 3 bulanan |
| 11. Bank Musik | Mengimpor lagu, mengisi lisensi, membaca saran lagu |
| 12. Pembagian LLM | Langkah demi langkah mode tempel manual ke chat Claude |
| 13. Audio, warna & brand | Merekam narasi, menyamakan warna kamera, menyiapkan logo dan font berlisensi |
| 14. Data penonton & upload | Mengekspor CSV dari YouTube Studio, membaca grafik retensi, checklist upload |
| 6B. Pemeriksa kualitas | Membaca laporan hijau/kuning/merah, arti tiap standar, cara memperbaiki temuan |
| 15. Evaluasi AI | Memberi umpan balik, menandai contoh terbaik, membaca halaman Kualitas AI |
| 16. GitHub & rilis | Mengunduh dari Releases, memilih varian Vulkan atau CUDA, instalasi per OS, wizard pertama kali, update |

## QA dan unit testing

Setiap fase wajib menyertakan test otomatis, dan sebuah fase baru dianggap selesai jika semua test lulus. Unit test berjalan cepat tanpa GPU, internet, atau Ollama, sehingga bisa dijalankan setiap kali ada perubahan.

| Lapisan | Alat | Dijalankan |
| --- | --- | --- |
| Unit test C++ (label `unit`) | Catch2, mock untuk Ollama/whisper/FFmpeg | Setiap perubahan, target < 1 menit |
| Integrasi C++ (label `integration`) | Video & audio sintetis dari ffmpeg `testsrc`/`sine`, server HTTP palsu untuk Ollama | Setiap fase selesai dan di CI |
| Uji nyata (label `slow`) | whisper.cpp model kecil, Ollama sungguhan, folder `samples/` | Manual sebelum rilis |
| API server | Klien HTTP Drogon di test | Setiap perubahan server |
| Frontend unit | Vitest + React Testing Library | Setiap perubahan frontend |
| End-to-end | Playwright (alur proyek baru sampai render preview, viewport desktop dan 375 px) | Setiap fase GUI selesai |

**Aturan QA:**

- Cakupan kode minimal 80% baris untuk `travelcut_core` (llvm-cov/gcov) dan 70% untuk frontend.
- Builder argumen FFmpeg/ImageMagick diuji dengan *golden file*: daftar argumen yang diharapkan disimpan di `tests/golden/`.
- Setiap JSON (model data, jawaban LLM, config) diuji terhadap JSON schema-nya, termasuk contoh yang sengaja salah.
- Setiap prompt LLM punya test dengan jawaban contoh (valid, tidak valid, berisi teks tambahan).
- Build debug memakai AddressSanitizer dan UndefinedBehaviorSanitizer; clang-tidy dan clang-format wajib bersih.
- Setiap bug yang diperbaiki mendapat test regresi lebih dulu.
- CI (GitHub Actions) di setiap push: build Linux, test `unit` + `integration`, lint, build frontend, test frontend.

| Fase | Test wajib |
| --- | --- |
| 1. Fondasi | Serialisasi semua model (bolak-balik JSON), loader config, `doctor` dengan alat yang hilang |
| 2. Ingest & transkripsi | Parsing ffprobe (rotasi, tanpa audio, .MOV/.MTS), urutan kronologis, pembuatan proxy, format SRT |
| 3. Analisis | Skor blur/goyang/eksposur/angin pada video sintetis, deteksi scene, retry OllamaClient |
| 4. Perencanaan | Validator rencana edit (durasi, segmen pendek, potong kalimat), loop perbaikan dengan mock LLM |
| 5. Musik & render | Pemilihan lagu dan riwayat, golden file filter graph, render preview pendek, loudness ≈ −14 LUFS |
| 6. Thumbnail & metadata | Ukuran 1280×720, chapter cocok dengan timestamp render, blok kredit musik |
| 7A. Server | Semua endpoint, path traversal, HTTP Range, token mode LAN, pemulihan job setelah restart |
| 7B. Frontend dasar | Komponen halaman, hook WebSocket (reconnect), E2E proyek baru sampai pipeline jalan |
| 7C. Editor | Drag-and-drop urutan, start/end, undo/redo, validasi simpan, E2E edit sampai render |
| 8. Saran footage | Pemilihan template, validasi shot list, matcher, sinkron offline dan konflik, E2E mode offline |
| 9. Format & tema | Validator struktur format, porsi durasi, kalkulator matahari (dibandingkan nilai referensi), crop 9:16 |
| 10. Kalender | Status proyek, hitungan bank video, peringatan ritme |
| 11. Bank Musik | Analisis BPM pada audio sintetis, blokir lagu tanpa lisensi, peringatan NC/ND |
| 12. Pembagian LLM | Routing, fallback, anonimisasi bolak-balik, ekstraksi JSON dari jawaban yang ditempel |
| 13. Audio, warna & brand | Filter noise dan level narasi pada audio sintetis, penyamaan warna pada gambar uji, penolakan font tanpa lisensi |
| 14. Data penonton & upload | Parser CSV (kolom berubah, file rusak), pemetaan retensi ke bagian edit plan, perubahan status dari checklist |
| 6B. Pemeriksa kualitas | Satu video sintetis per aturan yang dilanggar (loudness, frame hitam/beku, hening, teks di luar area aman, chapter, GPS, lisensi), plus satu video yang lolos semua |
| 15. Evaluasi AI | Aturan penilaian eval, perbandingan skor antar versi, few-shot maksimal 3, perhitungan selisih edit plan awal vs final |
| 16. GitHub & rilis | Modul Paths per OS, pemeriksa file terlarang, perbandingan versi, migrasi dengan backup, instalasi di VM bersih |

**Definition of Done tiap fase:**

- [ ] Semua test baru dan lama lulus (`ctest` dan `npm test`), cakupan tidak turun
- [ ] Panduan pengguna fase ini ditulis di `docs/panduan/` dan tampil di panel Bantuan (fase GUI)
- [ ] Tooltip, empty state, dan pesan error fitur baru berbahasa Indonesia
- [ ] Kriteria “Selesai bila” di tabel roadmap terpenuhi
- [ ] Ringkasan fase dan catatan implementasi diperbarui

## Data, privasi, dan perangkat

Lima hal ini masuk sebelum MVP karena menyangkut footage yang tidak bisa direkam ulang dan keamanan keluarga. Semuanya disisipkan ke Fase 2, 5, 6, dan 7C.

| Hal | Isi | Fase |
| --- | --- | --- |
| Backup & disk | Pola 3-2-1 (laptop, HDD eksternal, salinan di tempat lain); salin footage dengan checksum (SHA-256) dan verifikasi; status backup per proyek; pengingat jika footage belum punya 2 salinan; cek ruang disk sebelum ingest dan render; pembersihan file sementara dan proxy setelah tayang; arsip proyek lama | 2 (cek disk), 6 (backup, arsip) |
| Kamus istilah & subtitle | `data/glossary.yaml` berisi nama tempat, anggota keluarga, dan istilah lokal; dipakai sebagai petunjuk awal (initial prompt) whisper.cpp dan untuk koreksi otomatis; editor subtitle di GUI yang menyimpan koreksi kembali ke kamus | 2 (kamus), 7C (editor) |
| Privasi video hasil | Semua metadata (termasuk GPS) dihapus dari file output; alat blur area di editor (kotak blur dengan durasi, dipakai untuk wajah orang asing, pelat nomor, seragam sekolah); peringatan jika teks overlay atau judul menyebut lokasi rumah; aturan upload setelah pulang | 5 (metadata), 7C (blur) |
| Sinkron jam kamera | Selisih waktu per perangkat (HP, action cam, drone) dideteksi dari model kamera di metadata; pengguna bisa mengatur selisihnya, misalnya dengan menyamakan satu momen yang terekam dua kamera; urutan klip dihitung ulang | 2 |
| Manajemen GPU | JobManager menjalankan tugas GPU satu per satu; Ollama diminta melepas model (`keep_alive: 0`) sebelum transkripsi dan render; pengecekan VRAM di `doctor`; fallback ke CPU jika VRAM tidak cukup | 5 |

## Kualitas channel lanjutan

Lima fitur ini menaikkan kualitas setelah channel berjalan, dan dikerjakan sebagai Fase 13 dan 14.

- **Rekam narasi (Fase 13):** rekam voiceover langsung di GUI untuk intro, rekap biaya, dan penutup; pengurangan noise dengan filter ffmpeg `afftdn` atau `arnndn`; level suara otomatis disamakan dengan audio klip.
- **Penyamaan warna antar kamera (Fase 13):** profil warna per perangkat; klip dari kamera berbeda disamakan ke satu acuan sebelum preset tema diterapkan; preview sebelum dan sesudah.
- **Aset brand (Fase 13):** folder `brand/` berisi logo, intro/outro, palet warna, dan font. Hanya font berlisensi bebas (misalnya OFL) yang boleh dipakai, dan lisensinya disimpan di samping file font.
- **Belajar dari data penonton (Fase 14):** impor CSV ekspor YouTube Studio (retensi, CTR, sumber trafik) tanpa API; grafik retensi ditumpuk dengan bagian-bagian edit plan, sehingga terlihat bagian mana yang membuat penonton pergi; saran perubahan porsi durasi di template format.
- **Checklist upload (Fase 14):** daftar langkah upload manual (file video, judul, deskripsi, tag, thumbnail, file SRT, pengaturan “dibuat untuk anak”, jadwal tayang, playlist) yang bisa dicentang; status proyek berubah menjadi “terjadwal” atau “tayang”. YouTube Data API bisa ditambahkan nanti.

## GitHub, rilis, dan distribusi

Kode disimpan di repo GitHub **private**. Setiap tag versi (`v0.3.0`) otomatis menghasilkan binary untuk tiap OS di halaman Releases, dan data pribadi keluarga tidak pernah masuk ke repo.

**Isi rilis:**

| OS | File | Catatan |
| --- | --- | --- |
| Linux | `TravelCut-<versi>-x86_64.AppImage`, `.tar.gz` | Target utama |
| Windows | Installer `.exe` dan `.zip` portable | Belum ditandatangani: SmartScreen menampilkan peringatan, pilih “Run anyway” |
| macOS (opsional) | `.dmg` | Whisper memakai Metal, render memakai VideoToolbox |
| Varian CUDA | File berakhiran `-cuda` (Linux & Windows) | Untuk GPU NVIDIA; rilis utama memakai backend Vulkan whisper.cpp yang jalan di GPU NVIDIA, AMD, dan Intel |

Setiap rilis menyertakan `SHA256SUMS.txt`, catatan rilis dari `CHANGELOG.md`, dan lisensi pihak ketiga. Satu paket berisi dua program, `travelcut` (CLI) dan `travelcut-server` (dengan GUI web yang di-embed), yang memakai library inti yang sama.

**Yang tidak ada di paket** dan disiapkan oleh wizard saat pertama dibuka: Ollama (diinstal dari situs resminya), model whisper, model Ollama, dan model deteksi orang OpenCV DNN untuk crop Shorts (diunduh dengan progress dan checksum), serta FFmpeg dan ImageMagick 7 (dicek; jika belum ada, wizard menunjukkan cara instal untuk OS tersebut, dan paket Windows boleh menyertakan keduanya).

**Alur kerja GitHub:**

- Cabang `main` selalu bisa di-build; fitur dikerjakan di cabang `fase-NN-nama`, lalu digabung lewat pull request setelah CI hijau.
- `ci.yml` di setiap push dan pull request: build Linux (release, debug dengan ASan + UBSan, coverage) dan Windows, test `unit` + `integration`, clang-tidy, clang-format, build dan test frontend, cek cakupan, dan pemeriksa file terlarang. Job Windows ditandai `continue-on-error` (tidak memblokir merge) sampai Fase 16, karena build vcpkg untuk OpenCV, Drogon, dan whisper.cpp di Windows berat dan pengembangan dimulai di Linux/WSL2.
- `release.yml` saat tag `v*`: build semua OS dan varian, jalankan test, buat paket, hitung checksum, unggah ke Releases.
- Pemeriksa file terlarang menolak commit yang berisi video, audio, model, file > 5 MB, `.env`, atau file dari folder data pengguna.
- Versi mengikuti semantic versioning: angka kedua naik untuk fitur baru, angka ketiga untuk perbaikan; `schema_version` data naik jika format file berubah.
- Program mengecek halaman Releases (bisa dimatikan) dan memberi tahu jika ada versi baru; pembaruan tidak pernah dipasang tanpa persetujuan Anda.
- Runner GitHub tidak punya GPU: kode GPU di-compile di CI, tapi test label `slow` dijalankan di komputer Anda sebelum membuat tag rilis.

**Jika suatu saat repo dibuat public:** pilih lisensi (misalnya MIT atau Apache-2.0), periksa ulang seluruh riwayat commit dari data pribadi, dan pastikan contoh di `tests/` dan `defaults/` memakai nama dan lokasi fiktif.

## Roadmap fase dan kriteria selesai

Titik penting pertama adalah akhir Fase 6: satu video utuh berhasil dibuat lewat CLI. Web, shot list, format, dan kalender dibangun di atas fondasi itu. Jangan lanjut ke fase berikutnya sebelum kriteria fase sekarang terpenuhi, termasuk Definition of Done di bagian QA dan unit testing: semua test lulus dan panduan pengguna fase itu sudah ditulis.

| Fase | Isi | Selesai bila |
| --- | --- | --- |
| 0. Persiapan | Instal alat, unduh model, siapkan 15–20 lagu + `music_library.json`, folder `samples/` berisi 5–10 klip pendek | `ffmpeg`, `magick -version` (ImageMagick 7), `ollama list` jalan, model whisper ada |
| 1. Fondasi | CMake, vcpkg, Models, Config, perintah `doctor` | Build sukses di Linux/WSL2, `travelcut doctor` semua hijau |
| 2. Ingest & transkripsi | FFmpegRunner, proxy, WhisperEngine | `samples/` menghasilkan `clips.json`, proxy, dan SRT yang terbaca benar |
| 3. Analisis | SceneDetector, FootageQuality, OllamaClient, vision | `scenes.json` berisi deskripsi, kategori, skor, dan masalah kualitas |
| 4. Perencanaan | Map-reduce, validator, loop perbaikan | `edit_plan.panduan_keluarga.json` valid untuk `samples/` tanpa koreksi manual, dan `edit_plan.panduan_keluarga.ai.json` tersimpan |
| 5. Musik & render | Pemilihan musik, render, ducking, loudnorm | Preview dan final terputar normal, loudness ≈ −14 LUFS |
| 6. Thumbnail & metadata | Thumbnail lewat `magick`, generator metadata, backup/clean/archive, worklog manual | **MVP:** satu video lengkap dari footage trip latihan (lalu lanjut ke 6B) |
| 6B. Pemeriksa kualitas | data/quality.yaml, pemeriksaan audio/gambar/teks/subtitle/chapter/thumbnail/lisensi, ruang end screen | Perintah travelcut check memberi laporan hijau/kuning/merah; video dengan temuan merah tidak bisa berstatus siap upload |
| 7A. Server | Drogon, JobManager, API, media Range, HTTPS untuk mode LAN | Semua endpoint bertanda 7A lulus test dan contoh curl; HP di Wi-Fi yang sama bisa membuka GUI lewat HTTPS |
| 7B. Frontend dasar | Dashboard, Pipeline, Klip & Scene, Pengaturan | Pipeline penuh bisa dijalankan dan dipantau dari browser |
| 7C. Editor | Timeline, musik, render, publikasi | Rencana edit bisa dikoreksi dan dirender tanpa menyentuh file JSON |
| 8. Saran footage | Brief, ShotPlanner, checklist PWA offline, evaluasi | Shot list dipakai di trip nyata, laporan kekurangan muncul malam harinya |
| 9. Format & tema | Template format, tema pantai/pegunungan, kalkulator matahari, lokasi, biaya, Shorts 9:16 | Satu trip menghasilkan video panduan + 3 Shorts |
| 10. Kalender | Kalender, bank video, catatan waktu kerja, evaluasi 3 bulanan | Dashboard menampilkan bank video dan jadwal upload |
| 11. Bank Musik | Folder inbox, analisis audio, label mood oleh LLM, lisensi wajib, laporan kekurangan lagu | Lagu tanpa lisensi lengkap tidak bisa dipakai render; halaman Bank Musik menampilkan stok per mood |
| 12. Pembagian LLM | LlmRouter, routing per tugas, mode tempel manual, anonimisasi nama (boleh dikerjakan setelah Fase 6) | Rencana edit dan metadata satu video dibuat lewat paket prompt yang ditempel ke Claude, tanpa API key |
| 13. Audio, warna & brand | Rekam narasi + pengurangan noise, penyamaan warna antar kamera, folder brand dengan font berlisensi | Video dengan narasi dan footage dua kamera tampil seragam, memakai logo dan font channel |
| 14. Data penonton & upload | Impor CSV YouTube Studio, grafik retensi per bagian, saran template, checklist upload | Retensi video yang sudah tayang terbaca per bagian, dan upload dicentang dari checklist |
| 15. Evaluasi AI | Golden set, perintah travelcut eval, versi prompt, umpan balik di GUI, contoh terbaik ke prompt, halaman Kualitas AI | Skor eval tercatat per versi prompt, dan perubahan prompt yang menurunkan skor ditolak |
| 16. GitHub & rilis | Workflow rilis, paket AppImage/installer Windows, varian Vulkan & CUDA, wizard pertama kali, cek versi baru | Tag v0.x menghasilkan binary di Releases yang bisa diinstal di komputer bersih dan lolos wizard sampai proyek contoh |

Sambil menunggu Fase 8, shot list untuk trip pertama bisa dibuat manual dari tabel tema di bagian Format video. Trip pertama anggap sebagai latihan: uji kamera, mic, dan pipeline, tanpa kewajiban upload.

**Urutan pengerjaan yang disarankan** tidak sama dengan nomor fase. Nomor fase dipertahankan agar prompt mudah dirujuk, tapi kerjakan dalam lima tahap ini:

| Tahap | Fase | Hasil |
| --- | --- | --- |
| M1. MVP CLI | 0, 1, 2, 3, 4, 5, 6, 6B | Satu video lolos pemeriksa kualitas dari footage trip latihan |
| M2. AI terkendali | 12, 15 | Mode tempel manual jalan dan kualitas prompt terukur |
| M3. GUI lengkap | 7A, 7B, 7C, 16 | Seluruh alur dikerjakan dari browser, termasuk panduan pengguna |
| M4. Siap launching channel | 8, 9, 11 | Shot list di lokasi, format panduan keluarga, bank musik; launching setelah 3–4 video di bank |
| M5. Pertumbuhan | 10, 13, 14 | Kalender, narasi dan brand, belajar dari data penonton |

## Cara eksekusi dengan Claude Code

Dokumen ini menjadi sumber kebenaran di repo. `CLAUDE.md` memberi aturan tetap, dan setiap fase dijalankan dengan satu prompt pendek yang merujuk ke dokumen ini.

**Persiapan repo:**

1. Buat folder `travelcut`, lalu jalankan `git init`.
2. Ekspor dokumen ini sebagai Markdown dan simpan sebagai `docs/DESIGN.md`.
3. Buat file `CLAUDE.md` di root repo dengan isi blok di bawah.
4. Jalankan `claude` di folder itu, lalu kirim prompt fase satu per satu.
5. Setelah tiap fase: periksa hasil, jalankan sendiri dengan `samples/`, lalu `git commit`. Mulai sesi baru (`/clear`) sebelum fase berikutnya agar konteks tetap ringan.

**Menghubungkan ke GitHub:** buat repo baru berstatus **private** di github.com tanpa README, lalu di folder `travelcut` jalankan `git remote add origin <url-repo>`, `git add . && git commit -m "Rancangan awal"`, dan `git push -u origin main`. Setelah Fase 1, setiap push otomatis dicek oleh CI.

### Isi CLAUDE.md

```markdown
# TravelCut

Editor video otomatis untuk channel YouTube liburan keluarga (pantai & pegunungan).
Sumber kebenaran rancangan: docs/DESIGN.md. Baca bagian yang relevan sebelum
mengerjakan sebuah fase. Jika implementasi harus menyimpang dari rancangan,
jelaskan alasannya dan tambahkan catatan di bagian "Catatan implementasi"
di akhir docs/DESIGN.md (baca juga keputusan yang sudah tercatat di sana).

## Stack
- C++20, CMake >= 3.24, vcpkg manifest mode; preset linux-release, linux-debug (ASan + UBSan),
  linux-coverage, dan windows-release
- whisper.cpp (submodule/FetchContent): backend GGML_VULKAN (rilis utama) atau GGML_CUDA
  (varian -cuda), fallback CPU; Ollama via REST (cpr)
- FFmpeg/ffprobe & ImageMagick 7 (`magick`) sebagai proses eksternal lewat reproc;
  pengolahan gambar internal (resize, skor, kontras) lewat OpenCV
- OpenCV, nlohmann-json, json-schema-validator, yaml-cpp, CLI11, spdlog, Drogon, Catch2
- Frontend: web/ (React + Vite + TypeScript + Tailwind + TanStack Query, PWA)

## Aturan kode
- Nama kode & komentar dalam bahasa Inggris; semua pesan untuk pengguna dalam bahasa Indonesia.
- RAII, tanpa raw new/delete, std::filesystem, std::expected (atau tl::expected) untuk error.
- Perintah eksternal selalu vector<string>, tidak pernah string shell; catat di log saat --verbose.
- Setiap stage mengimplementasikan IStage, menerima callback progress dan std::stop_token,
  dan menyimpan hasil ke work/<project>/ agar bisa dilanjutkan.
- Semua path lewat modul Paths; isi defaults/ disalin 1:1 ke <DATA> saat pertama jalan.
- Prompt LLM hanya di prompts/*.md; output LLM selalu structured (JSON schema) + validasi + retry maks 3x.
- Semua panggilan LLM lewat interface ILlmProvider, tidak pernah memanggil OllamaClient langsung dari stage.
- LLM tidak boleh mengarang fakta lokasi (jam buka, harga, nama spot) di luar catatan pengguna.
- Folder footage input bersifat read-only: jangan pernah mengubah, memindahkan, atau menghapus file pengguna.

## Panduan pengguna (wajib tiap fase)
- Tulis/perbarui docs/panduan/<nn>[a-c]-<topik>.md (mis. 02-ingest.md, 06b-pemeriksa-kualitas.md)
  dalam bahasa Indonesia sederhana untuk fitur fase ini.
- Fase GUI: panel Bantuan (tombol ?) per halaman membaca file itu, plus tooltip, empty state
  dengan langkah berikutnya, dan pesan error yang menyebut apa yang harus dilakukan.
- Fase CLI: `--help` setiap perintah berbahasa Indonesia dan sesuai dengan panduan.

## QA & unit test (wajib tiap fase)
- Tulis test untuk setiap fitur baru sesuai tabel "Test wajib" di docs/DESIGN.md (bagian QA).
- Label ctest: unit (cepat, tanpa GPU/internet/Ollama), integration (ffmpeg, media sintetis),
  slow (model sungguhan, dijalankan manual).
- Cakupan minimal 80% untuk travelcut_core dan 70% untuk frontend; jangan sampai turun
  (diukur dengan preset linux-coverage).
- Golden file untuk builder argumen ffmpeg/magick; JSON schema test untuk semua JSON.
- Bug diperbaiki dengan menulis test regresi lebih dulu.
- Preset linux-debug memakai ASan + UBSan; clang-tidy dan clang-format harus bersih.

## Kualitas hasil
- Standar video ada di data/quality.yaml; render baru dianggap selesai jika lolos
  `travelcut check` tanpa temuan merah (mulai Fase 6B).
- Naikkan nomor versi prompt setiap perubahan. Mulai Fase 15, prompt di prompts/ hanya
  boleh diubah jika skor `travelcut eval` tidak turun.
- Rencana edit pertama dari AI disimpan sebagai edit_plan.<format>.ai.json dan tidak pernah
  ditimpa, untuk mengukur selisih AI vs hasil akhir.
- Sebelum menyatakan fase selesai, cek ulang bagian "Ukuran keberhasilan" dan
  "Alur kerja pengguna" di docs/DESIGN.md: fitur baru harus mempercepat alur itu.

## Teknis jangka panjang
- Setiap file JSON punya schema_version; sediakan migrasi otomatis dari versi lama
  (dengan backup file lama) dan test migrasi.
- Log per proyek di work/<project>/logs/ dan perintah/tombol "paket diagnosis"
  (log + config + versi alat, TANPA footage atau data pribadi) untuk debugging.
- Siapkan paket instal (AppImage Linux, installer Windows), cara update, dan opsi
  menjalankan server otomatis saat komputer menyala.
- Catat durasi tiap tahap untuk perkiraan waktu proses; sediakan benchmark dengan
  footage 4K panjang (label slow).

## GitHub & data pribadi
- Repo hanya berisi kode, defaults/, prompts/, docs/, dan data contoh FIKTIF.
- Semua data pengguna (lokasi, nama keluarga, kamus istilah, riwayat, musik, brand,
  model, work/) disimpan di folder data pengguna <DATA> lewat modul Paths, tidak
  pernah di folder repo. Jangan pernah meng-commit footage, audio, model, atau .env.
- Kerjakan tiap fase di cabang fase-NN-nama; CI harus hijau sebelum digabung ke main
  (job Windows boleh gagal tanpa memblokir sampai Fase 16).
- Perbarui CHANGELOG.md di setiap fase.

## Alur kerja
- Kerjakan satu fase per sesi, sesuai prompt fase. Di awal, tulis rencana singkat dulu.
- Setelah perubahan: build (cmake --build --preset linux-release) dan jalankan test (ctest).
  Perbaiki semua error sebelum menyatakan selesai.
- Test tidak boleh membutuhkan GPU, internet, atau Ollama (pakai mock / video sintetis ffmpeg testsrc).
- Di akhir fase: ringkas apa yang dibuat, cara mencobanya, dan kriteria selesai yang sudah/belum terpenuhi.
- Jangan commit work/, music/, models/, samples/, web/dist, atau file *:Zone.Identifier.
```

### Prompt per fase

Kirim satu blok per sesi. Setiap prompt diakhiri permintaan untuk berhenti, supaya Anda bisa memeriksa hasilnya dulu.

**Fase 0 – Persiapan** (dikerjakan sendiri, Claude Code hanya membantu mengecek)

```
Bantu saya mengecek kesiapan Fase 0 sesuai tabel roadmap di docs/DESIGN.md, tanpa
mengubah file apa pun: versi ffmpeg/ffprobe, `magick -version` (harus ImageMagick 7),
`ollama list` (qwen2.5:7b, qwen2.5vl:7b, dan qwen2.5:14b jika VRAM >= 12 GB), model
whisper di folder models, GPU dan VRAM (nvidia-smi atau vulkaninfo), cmake >= 3.24,
compiler C++20, vcpkg, Node.js LTS, dan ruang disk kosong. Laporkan dalam tabel
siap/belum beserta cara memperbaikinya, lalu berhenti.
```

**Fase 1 – Fondasi**

```
Baca CLAUDE.md dan docs/DESIGN.md (Ringkasan, Arsitektur, Struktur repo, Pipeline,
Catatan implementasi). Kerjakan Fase 1: buat struktur repo, CMakeLists.txt,
CMakePresets.json (linux-release, linux-debug dengan ASan + UBSan, linux-coverage,
windows-release), vcpkg.json, .clang-format, .clang-tidy, library travelcut_core,
src/core/Models (semua struct untuk file di tabel "File hasil kerja" + schema_version +
serialisasi JSON + JSON schema; status proyek sebagai enum), Config loader (config.yaml,
style.yaml contoh), interface IStage, interface ILlmProvider (kosong, diisi Fase 3),
pencatatan durasi tahap ke worklog.json, log per proyek, perintah `travelcut diagnose`,
dan perintah `travelcut doctor` (cek ffmpeg, ffprobe, magick versi 7, Ollama hidup,
model Ollama & whisper tersedia, GPU Vulkan/CUDA, NVENC, VRAM). Siapkan juga repo
GitHub: .gitignore ketat (footage, audio, model, work/, build/, web/dist, .env,
*:Zone.Identifier), modul Paths (folder data pengguna <DATA> per OS, salin defaults/
1:1 saat pertama jalan tanpa menimpa file yang sudah diubah; tidak ada data pribadi di
repo), ci.yml dasar (build + test Linux release/debug/coverage, clang-tidy,
clang-format; Windows continue-on-error), dan pemeriksa file terlarang. Tulis rencana
dulu, lalu implementasi, build, test, dan berhenti.
```

**Fase 2 – Ingest & transkripsi**

```
Kerjakan Fase 2 sesuai docs/DESIGN.md: FFmpegRunner (reproc, progress dari
`-progress pipe:1`), tahap ingest (ffprobe, rotasi HP, .MOV/.MP4/.MTS, klip tanpa audio,
proxy 540p H.264 faststart) dan WhisperEngine + tahap transcribe (whisper.cpp sebagai
library, bahasa id, timestamp kata, VAD). Tambahkan juga (bagian "Data, privasi, dan perangkat"):
- cek ruang disk sebelum ingest, dengan perkiraan kebutuhan (proxy + file kerja)
- sinkron jam kamera: selisih waktu per perangkat (dikenali dari model kamera di
  metadata), bisa diatur pengguna, lalu urutan klip dihitung ulang
- data/glossary.yaml (nama tempat, anggota keluarga, istilah lokal) dipakai sebagai
  initial prompt whisper.cpp dan untuk koreksi otomatis transkrip
Uji dengan folder samples/. Build, test, berhenti.
```

**Fase 3 – Analisis & kualitas**

```
Kerjakan Fase 3: SceneDetector (OpenCV), FootageQuality (goyang, blur, eksposur, audio
angin/ombak/pecah, durasi, orientasi — lihat tabel di bagian Saran pengambilan footage),
OllamaClient (cpr, structured output, retry), OllamaProvider yang mengimplementasikan
ILlmProvider (stage hanya memanggil ILlmProvider), dan tahap analyze dengan model vision
(deskripsi, kategori shot, skor). Keyframe diperkecil ke 768 px dengan OpenCV; frame blur
tidak dikirim ke LLM. Test kualitas memakai video sintetis ffmpeg. Build, test, berhenti.
```

**Fase 4 – Perencanaan edit**

```
Kerjakan Fase 4: tahap plan dengan prompts/summarize_clip.md dan prompts/plan_story.md
(gaya vlog keluarga yang hangat, bahasa Indonesia), map-reduce, validator lengkap sesuai
bagian Pipeline (termasuk porsi bagian ±20% dan 20 detik end screen), dan loop perbaikan
ke LLM. Simpan rencana pertama yang valid sebagai edit_plan.<format>.ai.json (tidak pernah
ditimpa). Tambahkan `travelcut plan-edit <project>` yang membuka edit_plan.<format>.json
di $EDITOR lalu memvalidasinya. Build, test, berhenti.
```

**Fase 5 – Musik & render**

```
Kerjakan Fase 5: tahap music (mood, durasi, riwayat lagu) dan render sesuai bagian
Pipeline (normalisasi, latar blur untuk klip vertikal, file sementara per segmen, xfade,
overlay PNG teks lokasi, subtitle opsional, sidechaincompress, loudnorm 2-pass -14 LUFS,
NVENC dengan fallback libx264, mode --preview). Overlay teks lokasi dibuat sebagai PNG
lewat `magick` (argumen diuji golden file). Laporkan progress.
Tambahkan juga: hapus semua metadata termasuk GPS dari file output (-map_metadata -1,
verifikasi dengan ffprobe di test), cek ruang disk sebelum render, dan manajemen GPU
(tugas GPU satu per satu, minta Ollama melepas model dengan keep_alive 0 sebelum
render/transkripsi, cek VRAM di doctor, fallback CPU). Build, test, berhenti.
```

**Fase 6 – Thumbnail, metadata, MVP**

```
Kerjakan Fase 6: tahap thumbnail (`magick` lewat reproc, 3 varian 1280x720, gaya dari
style.yaml) dan metadata (3 judul, deskripsi, tag, chapter dari timestamp render, kredit
musik). Tambahkan `travelcut worklog <project> <langkah> <menit>` untuk mencatat jam kerja
manual ke worklog.json sampai pencatatan otomatis Fase 10 tersedia. Perbarui
README: instalasi di Linux/WSL2 & Windows, build dengan CUDA, unduh model, pull model
Ollama, alur kerja lengkap. Tambahkan juga backup: perintah `travelcut backup <project> --to <folder>` yang menyalin
footage asli dengan checksum SHA-256 dan verifikasi, status backup per proyek (jumlah
salinan), peringatan jika footage belum punya 2 salinan, perintah `travelcut clean`
(hapus file sementara & proxy proyek yang sudah tayang, dengan konfirmasi) dan
`travelcut archive`. Footage asli tidak pernah dihapus oleh program.
Jalankan pipeline penuh pada samples/. Build, test, berhenti.
```

**Fase 6B – Pemeriksa kualitas**

```
Kerjakan Fase 6B sesuai bagian "Standar kualitas video dan pemeriksa otomatis" di
docs/DESIGN.md.
1. data/quality.yaml berisi semua standar di tabel, bisa ditimpa per format.
2. QualityChecker (tanpa LLM): ebur128 (LUFS & true peak), blackdetect, freezedetect,
   silencedetect pada file render; posisi teks overlay terhadap peta area aman
   (16:9 dan 9:16, disimpan di data/safe_zones.yaml); aturan subtitle; aturan chapter
   (00:00, minimal 3, tiap bab >= 10 detik); panjang judul; keterbacaan thumbnail
   (diperkecil lalu ukur kontras teks); lisensi musik lengkap; metadata GPS kosong;
   area blur diterapkan; 20 detik terakhir tersedia untuk end screen.
3. Tahap plan dan render menyisakan 20 detik akhir untuk end screen (latar dari brand).
4. `travelcut check <project>` mencetak laporan hijau/kuning/merah dengan detik/bagian
   bermasalah; simpan ke work/<project>/quality_report.json. Status "siap upload"
   ditolak jika ada temuan merah.
5. Aturan yang fiturnya belum ada (area blur sebelum Fase 7C, lisensi lengkap sebelum
   Fase 11) dilaporkan "belum berlaku", bukan merah.
6. Test dengan video sintetis yang sengaja melanggar setiap aturan.
Test, panduan pengguna, build, berhenti. (Tampilan laporan di GUI dikerjakan di Fase 7C.)
```

**Fase 7A – Server**

```
Kerjakan Fase 7A sesuai bagian Server web dan frontend: target travelcut-server (Drogon),
JobManager (1 worker, jobs.json, cancel, pulih saat restart), WebSocket /ws, semua endpoint
bertanda 7A di tabel endpoint (termasuk API untuk mode tempel manual dan evaluasi AI dari
Fase 12 dan 15), /media dengan HTTP Range dan pencegahan path traversal, mode LAN dengan
token dan HTTPS (CA lokal + sertifikat dibuat otomatis, QR untuk memasang CA di HP),
opsi EMBED_WEB, docs/openapi.yaml. Test endpoint, path traversal, token, dan HTTPS;
beri contoh curl. Berhenti.
```

**Fase 7B – Frontend dasar**

```
Kerjakan Fase 7B: frontend di web/ (React + Vite + TypeScript + Tailwind + TanStack Query +
React Router), klien API dari docs/openapi.yaml (openapi-typescript), hook useJobEvents
(WebSocket, reconnect), halaman Dashboard, Pipeline, Klip & Scene, Pengaturan. UI bahasa
Indonesia, tema terang/gelap, responsif. Vite proxy ke :8080; target CMake `web`.
Bangun juga sistem panduan pengguna sesuai bagian "Panduan pengguna di GUI":
tur pertama, panel Bantuan per halaman yang membaca docs/panduan/*.md (render markdown),
tooltip, empty state, kotak Langkah berikutnya, dan glosarium. Tambahkan Vitest + React
Testing Library dan Playwright (E2E desktop & 375 px) ke CI.
Build, uji alur dengan samples/, berhenti.
```

**Fase 7C – Editor, musik, render, publikasi**

```
Kerjakan Fase 7C: Editor Rencana Edit (timeline per bagian cerita, dnd-kit, panel segmen
dengan proxy + wavesurfer.js regions untuk start/end, kata transkrip, peringatan potong
kalimat, tambah/hapus segmen, preview urutan, undo/redo, total durasi vs target), halaman
Musik, Render, dan Publikasi (pilih thumbnail, edit metadata, tombol salin, peringatan
panjang judul > 100 dan deskripsi > 5000 karakter). Tambahkan juga: editor subtitle (koreksi teks per baris dengan preview, koreksi
disimpan ke data/glossary.yaml) dan alat blur area (gambar kotak di preview, atur
durasi, render memakai filter boxblur; untuk wajah orang asing, pelat nomor, seragam
sekolah), serta peringatan jika teks overlay/judul menyebut lokasi rumah.
Tambahkan juga halaman laporan pemeriksa kualitas (temuan bisa diklik menuju detik
bermasalah di editor) dan halaman "Kualitas AI" (data dari Fase 15, tombol suka/tidak
suka di setiap hasil AI). Terapkan semua poin "Standar UX" di docs/DESIGN.md.
Uji alur penuh, berhenti.
```

**Fase 8 – Saran pengambilan footage**

```
Kerjakan Fase 8 sesuai bagian Saran pengambilan footage: model TripBrief/ShotItem/ShotList,
template data/shot_templates/*.yaml (minimal pantai dan pegunungan dengan sub-tipe
kebun_teh, curug, danau, camping, bukit_sunrise, kawah, termasuk tips teknis dan checklist
keselamatan), ShotPlanner (prompts/shot_plan.md), ShotClassifier, ShotMatcher, GapReport
(prompts/gap_report.md), ShotStats, endpoint shot list & evaluasi, CLI `shotlist` dan `gaps`.
Frontend: halaman Rencana Rekam, mode Di Lokasi (PWA offline dengan Dexie + sinkronisasi),
dan Evaluasi Footage. Pastikan Service Worker terpasang lewat HTTPS mode LAN. Uji di
viewport 375 px dan offline. Build, test, berhenti.
```

**Fase 9 – Format video & tema**

```
Kerjakan Fase 9 sesuai bagian Format video dan tema pantai/pegunungan: data/formats/*.yaml
untuk semua format di tabel, validator struktur, total durasi (±15%) & porsi tiap bagian
(±20%), multi-output (edit_plan.<format>.json), Shorts 9:16 dengan crop mengikuti orang
(OpenCV DNN; model disimpan di <DATA>/models, dicek oleh doctor, fallback crop tengah
jika model tidak ada), halaman
Biaya Perjalanan + kartu rekap biaya, kalkulator matahari offline (NOAA), Perpustakaan
Lokasi dengan peta Leaflet, preset warna pantai_cerah & gunung_sejuk, Nilai dari Anak-Anak,
mood musik baru, dan editor template di Pengaturan. Build, test, berhenti.
```

**Fase 10 – Kalender konten**

```
Kerjakan Fase 10 sesuai bagian Kalender konten dan ritme anti-burnout: status proyek,
kalender bulanan + kanban, target ritme, bank video dan peringatan lembut, tipe trip
syuting penuh/santai, pencatatan waktu kerja per tahap + grafik, halaman Evaluasi
3 Bulanan, notifikasi PWA opsional dengan bahasa yang ramah. Build, test, berhenti.
```

**Fase 11 – Bank Musik**

```
Kerjakan Fase 11 sesuai lampiran Musik bebas royalti di docs/DESIGN.md: fitur Bank Musik
(core, API, frontend).
1. Folder music/inbox/: file baru dideteksi, dipindah ke music/library/ setelah diproses,
   dan dicatat di music_library.json.
2. Analisis audio tanpa LLM: BPM, energi rata-rata dan variasinya, loudness (LUFS), deteksi
   vokal sederhana, durasi, titik awal/akhir yang bagus untuk fade (aubio atau ffmpeg
   ebur128/astats).
3. LLM (prompts/music_tagging.md, structured output) memberi label mood dari daftar tetap
   di config (pantai_ceria, tropis_santai, gunung_tenang, petualangan_hutan, haru, epik),
   bagian cerita yang cocok, dan alasan singkat. Pengguna bisa mengoreksi.
4. Lisensi wajib: sumber (YouTube Audio Library, NCS, Pixabay, FMA, Incompetech, lainnya),
   jenis lisensi, URL halaman sumber, file bukti, teks kredit. Lagu berstatus "belum
   lengkap" tidak boleh dipilih tahap music/render. Peringatan jika lisensi CC mengandung
   NC atau ND.
5. Laporan kekurangan bank: jumlah lagu per mood, frekuensi pemakaian (data/music_history.json), dan
   saran pencarian dari LLM (mood, BPM, instrumen, kata kunci).
6. Frontend: halaman Bank Musik (tabel dengan filter mood/BPM/status lisensi, pemutar
   cuplikan + waveform, form lisensi, kartu "Saran lagu yang perlu dicari").
Jangan menambahkan fitur pengunduhan dari YouTube atau situs lain; semua lagu masuk lewat
folder inbox atau upload manual. Build, test, berhenti.
```

**Fase 12 – Pembagian LLM (mode tempel manual)**

```
Kerjakan Fase 12 sesuai bagian "Pembagian LLM: lokal dan Claude" di docs/DESIGN.md.
1. Lengkapi interface ILlmProvider yang sudah ada sejak Fase 1/3 (chat, structured output
   JSON schema, gambar opsional) dan buat LlmRouter yang membaca llm.routing di
   config.yaml. Semua tugas LLM yang sudah ada dipindah memakai router. Nilai "premium"
   diarahkan ke llm.premium_provider.
2. Provider yang diimplementasikan sekarang: OllamaProvider (yang sudah ada) dan
   ManualProvider. Mode "none" = semua tugas premium memakai llm.fallback.
   Siapkan tempat untuk provider claude_code dan anthropic_api nanti, tapi JANGAN
   implementasikan dan jangan tambahkan dependensi API apa pun sekarang.
3. ManualProvider: tugas premium berhenti dengan status "menunggu jawaban" dan
   menyimpan work/<project>/manual/<tugas>.prompt.md berisi instruksi, JSON schema,
   data ringkas, dan contoh format jawaban, dirancang agar mudah ditempel ke chat
   Claude. Jawaban ditempel di frontend atau disimpan sebagai <tugas>.answer.json
   (CLI: `travelcut answer <project> <tugas> <file>`). Ekstrak JSON dari teks jawaban
   (abaikan teks di luar blok JSON), validasi, tampilkan error yang jelas jika gagal,
   lalu lanjutkan pipeline. Tombol "Lewati, pakai model lokal" memakai llm.fallback.
4. Anonimisasi: nama anggota keluarga dari data/glossary.yaml (dan dari brief jika sudah
   ada, Fase 8) diganti peran sebelum masuk paket prompt, lalu dikembalikan di jawaban.
5. Validasi config: tugas yang mengirim gambar tidak boleh diarahkan ke premium.
6. Frontend: kartu "Menunggu jawaban Claude" di halaman Pipeline (tombol Salin prompt,
   kotak tempel jawaban, status validasi, tombol Lewati) dan halaman Pengaturan > AI
   untuk melihat routing dan memilih premium_provider (manual/none).
7. Test: router, anonimisasi bolak-balik, ekstraksi & validasi JSON dari jawaban
   yang berisi teks tambahan. Build, test, berhenti.
```

**Fase 13 – Audio, warna & brand**

```
Kerjakan Fase 13 sesuai bagian "Kualitas channel lanjutan" di docs/DESIGN.md:
1. Rekam narasi di GUI (MediaRecorder di browser, upload ke server), pengurangan noise
   dengan ffmpeg afftdn/arnndn (bisa dipilih), penyamaan level ke audio klip, dan
   penempatan narasi sebagai segmen di editor (intro, rekap biaya, penutup).
2. Profil warna per perangkat dan penyamaan warna antar kamera ke satu acuan sebelum
   preset tema; preview sebelum/sesudah di frontend.
3. Folder brand/ (logo, intro/outro, palet, font) yang dipakai render, thumbnail, dan
   overlay. Tolak font tanpa file lisensi; sertakan panduan memilih font OFL.
Test, panduan pengguna, build, berhenti.
```

**Fase 14 – Data penonton & checklist upload**

```
Kerjakan Fase 14 sesuai bagian "Kualitas channel lanjutan" di docs/DESIGN.md:
0. Sebelum menulis kode, minta saya mengekspor CSV nyata dari YouTube Studio dan cek
   kolom yang benar-benar tersedia (terutama kurva retensi). Sesuaikan rancangan dan
   catat di "Catatan implementasi" jika data yang dibutuhkan tidak ada.
1. Impor CSV ekspor YouTube Studio (retensi penonton, CTR, sumber trafik) per video,
   tanpa API; parser toleran terhadap perubahan nama kolom, disertai contoh file test
   (fiktif).
2. Grafik retensi ditumpuk dengan pita bagian dari edit_plan final; tandai penurunan
   tajam dan bagian penyebabnya.
3. Saran perubahan porsi durasi dan pola judul di template format, dibuat dari data
   beberapa video (LLM premium lewat mode tempel manual, data diringkas dulu).
4. Checklist upload yang bisa dicentang (video, judul, deskripsi, tag, thumbnail, SRT,
   pengaturan dibuat untuk anak, jadwal tayang, playlist) yang mengubah status proyek.
5. Alat channel di halaman Publikasi: kolom kata kunci dari pencarian YouTube (dipakai
   LLM untuk judul/deskripsi), saran playlist, 3 saran komentar pin, pratinjau
   thumbnail berdampingan dengan 5 thumbnail sebelumnya, tautan Short ke video panjang
   asalnya, dan pengingat membalas komentar 24 jam pertama.
Test, panduan pengguna, build, berhenti.
```

**Fase 15 – Evaluasi AI** (dikerjakan setelah Fase 12, sebelum GUI)

```
Kerjakan Fase 15 sesuai bagian "Menjaga kualitas hasil AI" di docs/DESIGN.md.
1. tests/golden_projects/ berisi 3 proyek contoh (pantai, pegunungan, trip pendek)
   dalam bentuk JSON ringkas + jawaban acuan; tanpa file video.
2. `travelcut eval [--prompt <nama>] [--provider ollama|manual-fixture]`: jalankan
   prompt pada golden set, nilai dengan aturan terukur (JSON valid, struktur format,
   durasi, shot wajib, tidak ada fakta lokasi di luar catatan, panjang judul), simpan
   skor per versi prompt & model ke data/eval_history.json, bandingkan dengan versi
   sebelumnya. Mode manual-fixture memakai jawaban tersimpan agar bisa jalan di CI.
3. Nomor versi di bagian atas setiap file prompts/*.md; setiap hasil AI mencatat versi
   prompt dan model.
4. Umpan balik: simpan suka/tidak suka + catatan per hasil AI, dan hitung selisih
   edit_plan awal vs final (segmen dipakai, diubah, dihapus, ditambah).
5. Few-shot: pengguna bisa menandai hasil terbaik sebagai contoh; maksimal 3 contoh
   per prompt disisipkan otomatis.
6. Endpoint API untuk data di atas (halaman "Kualitas AI" dibuat di Fase 7B/7C).
Test, panduan pengguna, build, berhenti.
```

**Fase 16 – GitHub, rilis & distribusi** (setelah Fase 7C)

```
Kerjakan Fase 16 sesuai bagian "GitHub, rilis, dan distribusi" di docs/DESIGN.md.
1. .github/workflows/release.yml (tag v*): build Linux & Windows (opsional macOS),
   varian whisper.cpp Vulkan (utama) dan CUDA (-cuda), jalankan test unit+integration,
   paket AppImage + tar.gz (Linux), installer .exe (NSIS atau Inno Setup) + zip
   (Windows), SHA256SUMS.txt, catatan rilis dari CHANGELOG.md, lisensi pihak ketiga.
2. Wizard pertama kali (GUI + CLI `travelcut setup`): pilih lokasi <DATA>, salin
   defaults/, cek & panduan instal FFmpeg, ImageMagick 7, dan Ollama, unduh model
   whisper dan model deteksi orang dengan progress + checksum, pull model Ollama
   (sesuai VRAM), cek GPU/VRAM, buat proyek contoh dari klip sintetis fiktif.
3. Cek versi baru dari GitHub Releases (bisa dimatikan di Pengaturan), tampilkan
   catatan rilis, tidak memasang otomatis; migrasi data berdasarkan schema_version
   dengan backup otomatis.
4. Uji paket di container/VM bersih (Ubuntu LTS & Windows) lewat job CI terpisah:
   instal, jalankan `travelcut doctor` dan `travelcut setup --non-interactive`
   dengan model dummy.
Test, panduan pengguna (cara mengunduh dari Releases, instal, update), build, berhenti.
```

**Tips:** jika Claude Code tersesat atau build terus gagal, mulai sesi baru, minta dia membaca `docs/DESIGN.md` dan `git diff`, lalu lanjutkan dari kriteria selesai yang belum terpenuhi.

## Lampiran

### Musik bebas royalti

Sumber yang umum dipakai: YouTube Audio Library (paling aman untuk YouTube), Pixabay Music, Free Music Archive (cek jenis lisensi CC tiap lagu), dan Incompetech (CC-BY, wajib kredit). Syarat lisensi bisa berubah, jadi baca ulang syaratnya saat mengunduh.

- Simpan bukti lisensi tiap lagu (tangkapan layar halaman atau file lisensi) di samping file lagunya.
- Lagu “no copyright” dari pihak ketiga tetap bisa terkena klaim Content ID. Bukti lisensi dipakai untuk mengajukan sengketa.
- Isi kolom `teks_kredit` agar kredit masuk ke deskripsi video secara otomatis.

**Bank Musik (Fase 11):** lagu diunduh manual dari tombol unduh resmi tiap sumber, lalu ditaruh di `music/inbox/`. Program menganalisis audionya, LLM memberi label mood, dan lagu baru bisa dipakai setelah data lisensinya lengkap. LLM juga memberi saran lagu yang perlu dicari berdasarkan stok per mood.

Lagu tidak diambil dari video YouTube dengan youtube-dl/yt-dlp. Cara itu melanggar Ketentuan Layanan YouTube, bukti lisensinya lemah saat ada klaim Content ID, dan kualitas audionya sudah turun karena kompresi.

### Keselamatan dan privasi keluarga

- Pantai: waspadai arus balik (rip current). Anak selalu dalam jangkauan tangan orang dewasa saat di air. Pilih pantai yang ada penjaga atau bendera tanda aman, dan cek prakiraan gelombang dan cuaca BMKG sebelum berangkat.
- Pegunungan: curug bisa banjir bandang saat hujan di hulu. Hindari saat langit gelap atau musim hujan deras. Bawa jaket dan obat-obatan, dan pilih jalur sesuai kemampuan anak terkecil.
- Orang dewasa yang merekam bukan orang yang menjaga anak di air.
- Cek aturan drone dan larangan merekam di setiap lokasi, terutama kawasan konservasi.
- Jangan tampilkan nama sekolah, seragam, alamat rumah, atau pelat nomor kendaraan.
- Saat upload, YouTube meminta pernyataan apakah video dibuat untuk anak-anak. Vlog keluarga biasanya bukan konten untuk anak walaupun ada anak di dalamnya.

### Risiko dan mitigasi

| Risiko | Mitigasi |
| --- | --- |
| LLM 7B menghasilkan JSON atau rencana yang kacau | Structured output + validator + retry; model 14B khusus tahap plan; koreksi manual di editor |
| LLM mengarang fakta tempat wisata | Larangan di prompt; fakta lokasi hanya dari catatan pengguna dan Perpustakaan Lokasi |
| Render lambat atau gagal tanpa GPU | Mode preview, NVENC dengan fallback, file sementara per segmen agar bisa dilanjutkan |
| Browser tidak bisa memutar file HEVC/.MOV | Proxy 540p H.264 dibuat saat ingest |
| Build C++ sulit di Windows | Kembangkan di Linux/WSL2 dulu, vcpkg + preset untuk Windows belakangan |
| Klaim hak cipta musik | Library lokal dengan bukti lisensi dan kredit otomatis |
| Footage keluarga bocor | Semua proses lokal, server default hanya 127.0.0.1, mode LAN wajib token dan HTTPS |
| PWA offline atau rekam narasi tidak jalan di HP | Mode LAN memakai HTTPS dengan CA lokal (secure context), alternatif Tailscale HTTPS |
| Ekspor CSV YouTube Studio tidak memuat data yang dibutuhkan | Cek dengan ekspor nyata sebelum Fase 14; parser toleran terhadap kolom yang berubah |
| Burnout keluarga | Siklus 2 minggu, trip santai, bank video, evaluasi 3 bulanan |
| Footage keluarga hilang karena disk rusak | Backup 3-2-1 dengan checksum, peringatan jika belum ada 2 salinan, program tidak pernah menghapus footage asli |
| Lokasi rumah bocor lewat video | Metadata GPS dihapus dari output, peringatan teks lokasi rumah, upload setelah pulang |
| VRAM habis saat Whisper, Ollama, dan render berjalan bersamaan | Tugas GPU satu per satu, Ollama melepas model sebelum render, fallback CPU |
| Proyek lama tidak terbuka setelah program diperbarui | schema\_version di setiap JSON dan migrasi otomatis dengan test |
| Data pribadi keluarga ikut ter-commit ke GitHub | Folder data pengguna terpisah dari repo, .gitignore ketat, pemeriksa file terlarang di CI, repo private |

### Catatan implementasi

Bagian ini diisi oleh Claude Code selama pengembangan: keputusan yang menyimpang dari rancangan, beserta alasannya.

**2026-12-18 – Revisi rancangan sebelum Fase 1.** Hasil telaah `CLAUDE.md` dan dokumen ini; semua perubahan sudah diterapkan di bagian terkait di atas.

1. **HTTPS untuk mode LAN.** Service Worker, mikrofon, dan notifikasi hanya jalan di secure context, jadi PWA offline (Fase 8) dan rekam narasi (Fase 13) tidak akan jalan dari HP lewat `http://<ip-lan>`. Mode LAN kini wajib HTTPS dengan CA lokal (Fase 7A); alternatif Tailscale.
2. **ImageMagick lewat CLI `magick`, bukan Magick++.** Sama seperti FFmpeg: argumen bisa diuji dengan golden file (sesuai aturan QA), `doctor` cukup mengecek satu executable, dan kita tidak bergantung pada ketersediaan ImageMagick 7 di vcpkg (terutama Windows). Pengolahan gambar internal (resize keyframe, kontras thumbnail) memakai OpenCV.
3. **Struktur `defaults/` dibuat sama dengan `<DATA>`** (`defaults/data/quality.yaml`, `defaults/data/formats/`, dst.), sehingga semua path `data/...` di dokumen berlaku dan penyalinan cukup 1:1. Musik: `music/inbox/`, `music/library/`, `music/music_library.json`; riwayat lagu diganti nama menjadi `data/music_history.json`.
4. **Backend whisper.cpp:** Vulkan untuk rilis utama, CUDA untuk varian `-cuda`. `doctor` mengecek Vulkan/CUDA, NVENC, dan VRAM. Render tetap NVENC dengan fallback libx264.
5. **VRAM:** `qwen2.5:14b` tidak muat penuh di 8 GB; dengan VRAM < 12 GB, fallback disarankan `qwen2.5:7b`.
6. **Data ukuran keberhasilan dikumpulkan sejak M1:** snapshot `edit_plan.<format>.ai.json` sejak Fase 4 dan `travelcut worklog` sejak Fase 6, supaya video pertama sudah punya angka nyata.
7. **`ILlmProvider` sejak Fase 1/3.** Tahap pipeline tidak memanggil Ollama langsung, sehingga Fase 12 hanya menambah router dan `ManualProvider`.
8. **Sumber nama untuk anonimisasi** adalah `data/glossary.yaml` (Fase 2), karena Fase 12 (M2) dikerjakan sebelum brief Fase 8 (M4).
9. **Status proyek sebagai enum di `project.json` sejak Fase 1,** karena Fase 6B sudah menolak status `siap_upload`; kalender dan kanban tetap di Fase 10.
10. **Aturan pemeriksa kualitas yang fiturnya belum ada** (blur, lisensi Bank Musik) dilaporkan “belum berlaku”, bukan merah.
11. **Aturan eval prompt berlaku mulai Fase 15;** sebelumnya hanya kewajiban menaikkan nomor versi.
12. **Toleransi durasi:** total ±15% dari target, porsi tiap bagian ±20% (sebelumnya terlihat bertentangan).
13. **CI Windows `continue-on-error` sampai Fase 16;** preset `linux-debug` (ASan + UBSan) dan `linux-coverage` dibuat di Fase 1.
14. **Proyek contoh wizard memakai klip sintetis fiktif,** karena `samples/` berisi footage pribadi dan tidak ikut di repo/paket.
15. **Model deteksi orang (OpenCV DNN) untuk crop Shorts** diunduh oleh wizard dan dicek `doctor`; tanpa model, crop jatuh ke tengah.
16. **Daftar CLI, tabel endpoint (dengan kolom fase), dan tabel file proyek dilengkapi;** nama panduan `docs/panduan/<nn>[a-c]-<topik>.md`; prompt Fase 0 ditambahkan.
17. **Ekspor CSV YouTube Studio perlu dicek dengan file nyata** sebelum Fase 14, karena belum pasti kurva retensi tersedia di ekspor.

**2026-12-18 – Fase 0 (perangkat pengembangan).** Laptop pengembangan: Ryzen 7 5800H, iGPU AMD Radeon (tanpa NVIDIA), RAM 12,9 GB (WSL dibatasi 10 GB). Akibatnya semua AI berjalan di CPU dan render memakai libx264. Nilai bawaan di `defaults/config.yaml` tetap mengikuti rancangan (`qwen2.5vl:7b`, fallback `qwen2.5:14b`); di komputer ini `config.yaml` pengguna diubah ke `qwen2.5vl:3b` dan fallback `qwen2.5:7b`, dan `doctor` memberi peringatan kuning untuk model 14B tanpa VRAM ≥ 12 GB. Model whisper bawaan: `ggml-large-v3-turbo-q5_0.bin` (cepat di CPU maupun GPU). TravelCut hanya memakai REST ke Ollama, jadi lokasi Ollama cukup diatur lewat `ollama.url`. Awalnya Ollama dipasang di WSL; sejak Fase 3 Ollama berjalan langsung di Windows (lihat catatan Fase 3).

**2026-12-18 – Fase 1 (fondasi).**

1. **Dependensi ditambahkan per fase.** `vcpkg.json` Fase 1 hanya berisi yang dipakai sekarang (CLI11, cpr, json-schema-validator, nlohmann-json, reproc, spdlog, tl-expected, yaml-cpp, Catch2). OpenCV, Drogon, dan whisper.cpp ditambahkan di fasenya, supaya build awal dan CI tetap ringan.
2. **cpr tanpa fitur SSL.** Ollama diakses lewat `http://127.0.0.1`; SSL baru dibutuhkan untuk cek versi di GitHub Releases (Fase 16).
3. **`tl::expected`**, bukan `std::expected`, karena proyek memakai C++20 (`std::expected` baru ada di C++23).
4. **Schema di `schemas/`** (draft-07, satu file per jenis dokumen + `common.schema.json`) dan **`defaults/`** di-embed ke binary lewat `cmake/EmbedFiles.cmake`. Binary tidak perlu mencari file di disk, cocok untuk AppImage/installer, dan `defaults/` tetap disalin 1:1 ke `<DATA>`.
5. **Dokumen data ketat:** `additionalProperties: false` di semua schema supaya salah ketik terdeteksi. Menambah kolom opsional tidak perlu migrasi; mengubah atau menghapus kolom wajib menaikkan `schema_version` dan menambah langkah di `Migrator`. Saat migrasi, file lama dibackup sebagai `<file>.v<N>.bak`.
6. **YAML pengaturan divalidasi dengan JSON schema** (YAML → JSON). Nilai yang tidak ditulis pengguna diambil dari `defaults/` (deep merge), jadi `config.yaml` lama tetap jalan setelah update. File YAML pengguna tidak pernah ditulis ulang oleh program, agar komentar pengguna tidak hilang; migrasi YAML dilakukan di memori.
7. **Lokasi `<DATA>`** bisa diganti dengan `--data-dir` atau `TRAVELCUT_DATA_DIR`. Pengaturan lewat GUI menyusul di Fase 7B/16.
8. **Log global** di `<DATA>/logs/travelcut.log` (untuk perintah tanpa proyek, misalnya `doctor`), selain log per proyek di `work/<project>/logs/`.
9. **`travelcut diagnose [<project>]`**: proyek opsional. Zip ditulis dengan penulis ZIP sederhana (tanpa kompresi) di `core/Zip`, jadi tidak perlu library kompresi. Isi disensor dengan `RedactionRules` (path rumah, folder data, nama keluarga dari `data/glossary.yaml` kunci `family: [{name, role}]`, e-mail).
10. **Deteksi GPU di `doctor`:** pengecekan GPU memakai `nvidia-smi` lalu `vulkaninfo`; GPU Direct3D12 di WSL (dzn) dilaporkan kuning "eksperimental". Tanpa GPU dan tanpa NVENC hasilnya kuning, bukan merah, karena program tetap jalan di CPU.
11. **`StageRunner`**: tahap yang sudah selesai dilewati, kecuali tahap mulai dari `--from` yang selalu dijalankan ulang; durasi dan status (`berhasil`/`gagal`/`dibatalkan`) dicatat di `worklog.json`.

**2026-12-18 – Fase 2 (ingest & transkripsi).**

1. **whisper.cpp lewat port vcpkg `whisper-cpp`**, bukan submodule/FetchContent: versinya terkunci oleh baseline vcpkg, ikut binary cache CI, dan backend dipilih dengan fitur manifest (`vulkan` untuk rilis utama, `cuda` untuk varian `-cuda`; tanpa fitur = CPU). Build pengembangan dan CI memakai CPU.
2. **VAD berbasis energi** (`core/Speech`) sebagai pengganti model VAD Silero bawaan whisper.cpp, supaya tidak perlu mengunduh model tambahan dan bisa diuji dengan audio sintetis. Ambang = lantai noise klip + 10 dB, dibatasi −50…−35 dBFS sehingga klip yang berisi suara dari awal sampai akhir tidak terlewat. Hanya bagian bersuara yang dikirim ke whisper; waktu hasil digeser kembali ke waktu klip.
3. **Audio untuk whisper** diambil ffmpeg sebagai float 32-bit mentah 16 kHz mono ke `work/<proyek>/tmp/`, lalu langsung dihapus setelah klip ditranskripsi.
4. **ID klip** = nama file yang diringkas + hash 8 digit dari path sumber (`img-0001-9e145f33`), stabil walaupun urutan klip berubah karena koreksi jam kamera, sehingga transkrip dan rencana edit tetap menunjuk klip yang sama.
5. **Waktu rekam**: `com.apple.quicktime.creationdate` (dengan zona waktu kamera) diutamakan, lalu `creation_time`; disimpan dalam UTC. Tahun sebelum 1980 dianggap jam kamera belum diatur. Tanpa metadata waktu (sering pada `.MTS`), dipakai tanggal file dan ditandai `time_source: waktu_file`. Kolom baru di `clips.json`: `time_source` dan `skipped` (file yang dilewati beserta alasannya); keduanya tambahan opsional, jadi `schema_version` tetap 1.
6. **Selisih jam kamera** disimpan per perangkat di `project.json` (`camera_offsets_s`, kunci = merek + model dari metadata, atau "Kamera tanpa nama (.EXT)"). `travelcut clock` mengubahnya dan langsung mengurutkan ulang `clips.json` tanpa membaca ulang footage. `--match` menghitung selisih dari satu momen yang terekam dua kamera.
7. **Lebar/tinggi klip** di `clips.json` adalah ukuran tampil (setelah rotasi), karena itu yang dipakai untuk orientasi dan render; nilai rotasi asli tetap disimpan.
8. **`data/glossary.yaml`** punya JSON schema (`schemas/glossary.schema.json`) dan template kosong di `defaults/data/`. Koreksi otomatis: huruf besar/kecil, kata terpisah/tergabung, salah ketik kecil hanya untuk nama ≥ 6 huruf dengan jumlah kata yang sama (supaya kata biasa seperti "bagus" tidak berubah menjadi nama), dan `corrections` eksplisit.
9. **Subtitle per klip** di `work/<proyek>/subtitles/<klip>.srt` (maks. baris dan huruf dari `style.yaml`, maks. 6 detik per tampilan, min. 0,8 detik tanpa menimpa subtitle berikutnya). Subtitle untuk video hasil render dibuat ulang dari transkrip di Fase 5.
10. **Kriteria "samples/ menghasilkan SRT yang terbaca benar"** butuh footage nyata berbahasa Indonesia; test otomatis memakai video sintetis dan mesin suara palsu, ditambah test `slow` yang memuat model whisper sungguhan.

**2026-12-18 – Fase 3 (analisis & kualitas).**

1. **OpenCV minimal dari vcpkg** (`opencv4` tanpa fitur bawaan, hanya `jpeg`, `thread`, `intrinsics`; dipakai modul core, imgproc, imgcodecs). Tanpa `videoio`/FFmpeg di dalam OpenCV: frame dibaca dari ffmpeg eksternal sebagai gray mentah lewat stdout (`ProcessOptions::on_stdout_data`), jadi tidak ada file sementara besar dan tidak ada FFmpeg kedua. Keyframe sementara ditulis ffmpeg sebagai BMP (selalu bisa dibaca OpenCV tanpa codec), lalu diperkecil ke 768 px dan disimpan JPEG oleh OpenCV.
2. **Analisis frame** pada 6 fps, sisi panjang 320 px, luma full range dari proxy (rotasi sudah diterapkan). Per frame: ketajaman (variance of Laplacian), kecerahan, persentase piksel hitam/putih terpotong, gerakan global (phase correlation), dan skor potongan (jarak histogram + selisih piksel setelah gerakan kamera dikompensasi).
3. **SceneDetector** memotong jika skor > 0,35 dan > 3× rata-rata 6 frame sebelumnya (pan cepat tidak dihitung), scene minimal 1 detik, scene > 30 detik dibagi rata.
4. **Goyang** = median selisih gerakan antar-frame terhadap rata-rata bergeraknya (5 langkah), dalam % lebar frame; median dipakai supaya objek bergerak sesaat tidak terbaca sebagai goyang. **Blur** tidak dinilai pada gambar yang terlalu gelap (yang dilaporkan gelapnya). Ambang di `QualityThresholds` masih awal, disetel dengan video sintetis; disetel ulang dengan footage nyata dan dipindah ke `data/quality.yaml` di Fase 6B.
5. **Audio** dianalisis dari file sumber (16 kHz mono, jendela 0,5 detik): angin = energi < 200 Hz > 65% dan > −40 dBFS; ombak/air terjun = spectral flatness > 0,35 dan > −30 dBFS; audio pecah = ≥ 3 sampel berturut-turut di batas maksimum. Jenis masalah baru **`bising`** (ombak/air terjun) ditambahkan ke `scenes.json` (kolom enum baru, tidak perlu migrasi).
6. **Keyframe**: 1 (scene < 4 dtk), 2 (< 12 dtk) atau 3, masing-masing frame paling tajam dalam ±0,5 detik. `Keyframe` mendapat kolom opsional `sharpness` dan `blurry`. **Hanya keyframe tertajam yang dikirim ke LLM** (satu gambar per scene) supaya waktu proses di CPU bisa diperkirakan; keyframe di bawah ambang blur berat tidak pernah dikirim, dan scene tanpa keyframe tajam tidak dideskripsikan.
7. **Prompt** di `prompts/<nama>.md` dengan front matter (`name`, `version`, `schema`) dan bagian `# System`/`# User` berisi `{{placeholder}}`; di-embed ke binary seperti `schemas/`. Schema jawaban LLM di `schemas/llm/`. Placeholder yang tidak terisi adalah error, sehingga prompt setengah jadi tidak pernah terkirim.
8. **Validasi + retry LLM** di `request_json()` (bukan di provider), supaya berlaku juga untuk provider Fase 12: jawaban bukan JSON atau melanggar schema diulang maksimal 3 kali dengan masalahnya ditambahkan ke prompt; masalah koneksi tidak diulang. Ollama menerima schema sebagai `format` (structured output). Tahap pipeline hanya menerima `LlmProviderFactory`; `LlmProviders` membaca `llm.routing` (tugas `premium` memakai `llm.fallback` sampai Fase 12).
9. **Analisis dua bagian**: cek kualitas + keyframe untuk semua klip dulu (tanpa LLM), lalu deskripsi. Jika Ollama tidak bisa dihubungi, hasil cek kualitas tetap tersimpan dan pesan error menyebut cara melanjutkan.
10. **`--from` sekarang benar-benar mengulang dari awal** (perbaikan bug Fase 2): `StageRunner` memberi `StageContext::fresh` hanya untuk tahap yang disebut di `--from`; tahap itu mengabaikan hasil lamanya, tahap sesudahnya dijalankan dalam mode lanjut. Melanjutkan pekerjaan yang terputus cukup dengan `travelcut run <proyek>`.
11. **Ollama di Windows**: pengguna memasang Ollama langsung di Windows; TravelCut di WSL menjangkaunya lewat jaringan WSL mode *mirrored* (`ollama.url` bawaan tetap) atau alamat host Windows. Panduan `01-instalasi.md` diperbarui; tidak ada perubahan kode.
12. **Batas paralel build**: preset build memakai `jobs: 6` dan clang-tidy `-j 4`, karena WSL 10 GB sempat kehabisan memori saat build debug, coverage, dan clang-tidy berjalan bersamaan.
13. **Golden file** dikunci ke akhir baris LF lewat `.gitattributes` (job Windows gagal karena checkout CRLF).
14. **Job Windows di CI hanya berjalan setelah merge ke `main`** atau saat dijalankan manual (Actions → CI → Run workflow, `workflow_dispatch`), tidak di setiap PR, karena menit Windows dihitung dua kali lipat dan kuota Actions repo private terbatas. Job ini tetap belum wajib sampai Fase 16.
15. **Pemicu `push` CI dibatasi ke `main`.** Cabang fase diuji lewat event `pull_request`; sebelumnya setiap push ke cabang ber-PR menjalankan CI dua kali (push + pull_request). Push ke cabang tanpa PR tidak lagi memicu CI; jalankan manual lewat `workflow_dispatch` jika perlu.

**2026-12-18 – Fase 4 (perencanaan edit).**

1. **Format video** di `data/formats/<id>.yaml` dengan schema `format.schema.json`: target durasi, durasi minimum, `end_screen_s`, `min_segment_s`, `max_footage_use`, bagian cerita (`share` berjumlah 1, `optional`), dan daftar `music_moods`. Fase 4 hanya membawa `panduan_keluarga`; format lain di Fase 9. File format pengguna dipakai utuh (tidak digabung dengan bawaan) supaya porsi bagian tetap konsisten.
2. **Target durasi efektif** = target format, tetapi paling banyak `max_footage_use` (60%) dari footage yang layak pakai (scene tanpa masalah berat), dan paling sedikit `min_duration_s` (60 detik). Tanpa ini, footage `samples/` atau trip pendek tidak akan pernah lolos aturan ±15% dari 12 menit. Target disimpan di rencana (`target_duration_s`) dan dipakai lagi saat memeriksa hasil edit pengguna.
3. **Bagian opsional** (perjalanan, penginapan, kuliner, rekap) boleh kosong jika tidak ada footage-nya; porsi bagian yang ada dihitung ulang. "Semua bagian format terisi" berlaku untuk bagian wajib. **End screen**: bagian terakhir harus bagian penutup format dan minimal `end_screen_s`; jika porsinya lebih kecil (video pendek), targetnya dinaikkan ke 20 detik dan bagian lain dikecilkan.
4. **Momen**: LLM tidak menulis ID klip atau timestamp bebas, tetapi memilih ID momen pendek (`m12`) dari daftar scene dan sorotan ringkasan klip, lalu memberi detik di dalam klip momen itu. Daftar dibatasi 150 momen (skor tertinggi, ucapan dihitung lebih).
5. **Perapian mekanis sebelum validasi** (`tidy_plan`): potongan dijepit ke durasi klip, digeser keluar dari kalimat (batas kalimat dari segmen transkrip), lalu segmen dipendekkan/dipanjangkan (ujung akhir, lalu awal; tidak melewati pemakaian lain klip yang sama dan tidak berhenti di tengah kalimat) agar tiap bagian mendekati targetnya. Masalah yang tersisa baru dikirim ke LLM. Ini membuat model 7B di CPU lebih sering menghasilkan rencana valid tanpa koreksi manual.
6. **Loop perbaikan**: rencana pertama + maksimal 3 putaran perbaikan (jawaban sebelumnya + daftar masalah ditambahkan ke prompt), di atas retry schema `request_json`. Jika tetap tidak valid, rencana dengan masalah paling sedikit disimpan sebagai `edit_plan.<format>.json` dan tahap gagal dengan pesan yang menyarankan `travelcut plan-edit`; tahap plan dianggap selesai jika file itu valid, jadi `travelcut run` melanjutkan setelah pengguna memperbaikinya.
7. **Teks lokasi** hanya boleh nama dari `data/glossary.yaml` (`places`), dicek validator (tidak peka huruf besar/kecil), sesuai larangan mengarang fakta lokasi.
8. **Footage bermasalah berat** hanya peringatan, bukan error, supaya trip dengan footage terbatas tetap bisa dibuat videonya.
9. **`edit_plan.<format>.ai.json`** ditulis sekali dari rencana valid pertama dan tidak pernah ditimpa, termasuk oleh `--from plan`.
10. **`travelcut plan-edit <proyek> [--cek]`**: editor dari `VISUAL`/`EDITOR` (dipisah per spasi, tanpa shell), bawaan `nano` atau Notepad; proses editor memakai terminal langsung (`ProcessOptions::inherit_stdio`). Salinan `.bak` dibuat sebelum diedit; jika tidak valid dan berjalan di terminal, pengguna ditanya untuk membuka editor lagi.
11. **`ollama.num_ctx`** (bawaan 12288) dikirim ke Ollama karena konteks bawaan Ollama terlalu kecil untuk daftar momen.
12. **Pesan error validasi** (`ErrorCode::Validation`) kini menampilkan daftar masalahnya di CLI, tidak hanya di log.

**2026-12-18 – Fase 5 (musik & render).**

1. **Bank lagu sederhana**: `music/music_library.json` (schema `music_library.schema.json`: id, file relatif ke `music/library/`, judul, artis, mood, bpm, durasi, sumber, lisensi, kredit) diisi manual sampai Bank Musik Fase 11. Durasi 0 diukur dengan ffprobe. Lagu tanpa lisensi hanya diberi peringatan; pemblokiran mulai Fase 11.
2. **Pemilihan lagu** (`MusicPicker`, tanpa LLM): mood harus sama; lagu yang cukup panjang didahulukan; lagu dari 5 proyek lain terakhir (`data/music_history.json`) dan lagu yang sudah dipakai di video yang sama dihindari. Jika tidak ada pilihan lain, lagu tetap dipakai dengan peringatan. Bagian berurutan dengan mood sama meneruskan lagu yang sama (offset bersambung) tanpa fade. Tanpa lagu sama sekali, video dirender tanpa musik dengan peringatan, bukan error.
3. **`music.json`** mendapat `format`, `plan_hash`, dan `warnings` (opsional di schema, jadi file lama tetap valid tanpa migrasi). Rencana edit yang berubah membuat tahap music dan render dianggap belum selesai.
4. **Render bertahap**: tiap segmen menjadi file antara `.mkv` (H.264 + PCM) bernama hash argumennya di `work/<proyek>/render/<format>[-preview]/`. Render ulang setelah mengedit rencana hanya membuat segmen yang berubah. Segmen per bagian digabung tanpa encode ulang (concat demuxer). File gabungan dan timeline dihapus setelah selesai; segmen disimpan untuk render ulang (dibersihkan oleh `travelcut clean`, Fase 6).
5. **Transisi**: `xfade`/`acrossfade` (fade 0,5 detik, `render.transition_s`) hanya antarbagian cerita; di dalam bagian dipotong langsung, sesuai gaya vlog dan agar filter graph tetap kecil. Durasi video berkurang (jumlah bagian − 1) × transisi; transisi maksimal seperempat bagian terpendek. Timeline hasil (awal/akhir tiap bagian dan segmen) disimpan di `render.<format>[.preview].json` untuk chapter di Fase 6.
6. **Latar blur** dipakai untuk semua klip yang rasionya berbeda lebih dari 2% dari format (klip vertikal, 4:3), bukan hanya klip vertikal; selisih kecil dipotong. Latar dibuat dari salinan klip yang diperkecil seperempat, di-blur (`gblur`), lalu diperbesar dan digelapkan sedikit.
7. **Preset warna** per tema dengan `eq` + `colorbalance`: `pantai_cerah` (saturasi 1,12, sedikit hangat) dan `gunung_sejuk` (kontras 1,06, sedikit dingin); tema lain tanpa preset.
8. **Teks lokasi**: PNG transparan dari `magick ... caption:` dengan bayangan, tinggi huruf 5% tinggi video, kiri 6%, dasar di 86% tinggi (dalam area aman), tampil mulai 0,5 detik selama `style.location_text.duration_s` dengan fade. Font: `style.fonts.body`, bawaan DejaVu-Sans-Bold (Linux) atau Arial-Bold (Windows); jika font bawaan tidak ada, dicoba ulang dengan font bawaan ImageMagick. Teks di-escape (`%`, `\`, `@` di awal). Jika `magick` gagal, video tetap dirender tanpa teks lokasi dengan peringatan.
9. **Subtitle**: selalu dibuat sebagai `output/<proyek>.<format>[.preview].srt` dari transkrip yang dipindah ke timeline render (kata di luar segmen dibuang; tanpa timestamp kata hanya kalimat utuh). Dibakar ke video dengan filter `subtitles` hanya jika `render.burn_subtitles: true` atau `--subtitle`, karena untuk YouTube file `.srt` terpisah lebih baik.
10. **Ducking**: `sidechaincompress` dengan threshold 0,015 (≈ −36 dBFS); rasio dihitung dari `ducking_db` (bawaan −10 dB → rasio 2) dengan asumsi suara bicara ±20 dB di atas threshold. Volume musik bawaan −18 dB, fade masuk 1 detik dan keluar 2 detik.
11. **Loudness**: `loudnorm` 2-pass linear, I −14, **TP −1,5** (sedikit di bawah −1 dBTP karena encode AAC bisa menaikkan puncak), LRA 11. Audio yang sepenuhnya hening tidak dinormalisasi.
12. **Metadata**: file akhir dibuat dengan `-map_metadata -1` (juga untuk stream), `-map_chapters -1`, dan `handler_name` kosong; file antara juga tanpa metadata. Test integrasi memastikan tag `location` dan `creation_time` dari klip sumber tidak ada di hasil.
13. **Encoder**: `auto` mencoba encode NVENC kecil (0,2 detik) lebih dulu, karena `ffmpeg -encoders` bisa mencantumkan NVENC tanpa GPU NVIDIA; jika gagal, libx264. `nvenc` yang gagal juga jatuh ke libx264 dengan peringatan. Kualitas: file antara CRF 16 (preview 24), hasil akhir CRF 20 preset medium (preview CRF 28).
14. **Cek disk**: perkiraan 9 MB per detik video (akhir) atau 1,5 MB per detik (preview), ditambah margin 20%, dari ruang kosong di folder proyek.
15. **Manajemen GPU**: `GpuScheduler` (mutex dalam proses) menjalankan transkripsi dan render satu per satu dan sebelumnya meminta Ollama melepas semua model (`/api/ps`, lalu `keep_alive: 0`). Ollama yang tidak jalan bukan error. Antar-proses akan diatur JobManager (Fase 7A). `doctor` kini juga menampilkan VRAM bebas. Fallback CPU: whisper.cpp memakai CPU jika backend GPU tidak ada; render memakai libx264.
16. **Intro/outro** belum dikerjakan; menunggu folder brand di Fase 13.
17. **CLI**: `travelcut run` kini berakhir dengan tahap music dan render (versi akhir). `travelcut render <proyek> [--preview] [--format] [--subtitle]` menjalankan tahap yang belum selesai lalu render, dan menampilkan file hasil, durasi, loudness, dan peringatan.
18. **Perbaikan bug**: `ReprocProcessRunner` tidak pernah menangkap stderr, karena bawaan reproc meneruskan stderr ke terminal. Akibatnya detail error ffmpeg/ffprobe tidak masuk log dan hasil ukur `loudnorm` tidak terbaca. Diperbaiki dengan test regresi.

**2026-12-18 – Fase 6 (thumbnail, metadata, backup).**

1. **Pemilihan frame thumbnail** tanpa LLM (`ThumbnailPicker`): keyframe tidak buram dari scene yang beririsan dengan segmen rencana edit, skor = indah + keluarga + momen (+5 untuk scene berbintang), scene dengan masalah berat dilewati. Diutamakan bagian cerita dan klip berbeda; segmen tanpa scene memakai frame tengahnya. Frame diambil ulang dari footage asli dalam resolusi penuh (PNG di `tmp/`, dihapus setelahnya).
2. **Teks thumbnail** dari LLM (tugas `thumbnail_text`): tepat 3 teks, schema membatasi 4 kata dan 32 karakter; program tetap memotong ke `thumbnail.max_words` dan mengubahnya ke huruf besar. Satu teks per thumbnail, tidak ada kombinasi 3×3, agar pengguna cukup memilih dari 3 gambar.
3. **Komposisi thumbnail**: satu perintah `magick` per thumbnail (golden test): `-resize 1280x720^ -extent` (isi penuh 16:9), saturasi +15% dan kontras sigmoid ringan, teks `caption:` 118 pt dengan garis hitam dan bayangan, 3 tata letak (`kiri_bawah` + garis aksen, `kiri_atas` warna aksen, `kanan_kotak` di kotak warna utama), `-strip`, JPEG kualitas 90. Font `fonts.title`, bawaan sama dengan teks lokasi; jika font bawaan tidak ada, diulang tanpa font. Ukuran > 2 MB diberi peringatan.
4. **Metadata**: LLM hanya menulis judul, paragraf pembuka, dan tag. Chapter, kredit musik, dan kalimat penutup disusun program agar tidak bisa dikarang. Chapter dari `render.<format>.json` (render akhir, atau preview bila render akhir tidak cocok), dicocokkan lewat `plan_hash` baru di RenderInfo (opsional di schema, tanpa migrasi). Tanpa render yang cocok, tahap metadata gagal dengan saran `travelcut render --preview`.
5. **Aturan chapter YouTube**: pertama `0:00`, bab < 10 detik digabung ke bab sebelumnya (bab pertama ke bab berikutnya), < 3 bab = tanpa daftar chapter + peringatan. Batas: judul 100 karakter (prompt meminta ≤ 70), deskripsi 5000, tag total 500 karakter; `<` dan `>` diganti tanda kurung karena ditolak YouTube.
6. **`youtube.json`** mendapat `format`, `plan_hash`, `warnings` (opsional di schema); dokumen baru `thumbnails.json` (schema `thumbnails.schema.json`). Rencana edit yang berubah membuat kedua tahap dianggap belum selesai.
7. **SHA-256 ditulis sendiri** (`core/Sha256`, diuji dengan vektor FIPS 180-4) agar tidak menambah OpenSSL ke build Linux dan Windows; kecepatannya cukup karena backup dibatasi kecepatan disk.
8. **Backup**: tujuan `<--to>/<proyek>/<nama folder input>/<path relatif>` (nama folder ganda diberi akhiran `-2`). Salin ke `.part` sambil menghitung hash, baca ulang dan bandingkan, lalu rename. File yang sudah ada dengan ukuran dan hash sama dilewati, jadi backup bisa dilanjutkan. Tujuan di dalam folder footage (atau folder induknya) ditolak. Salinan dicatat di `backup.json` per folder tujuan; aslinya tidak dihitung sebagai salinan, jadi peringatan muncul sampai ada 2 salinan.
9. **`travelcut clean`** menghapus `render/`, `proxy/`, `keyframes/`, `tmp/` di folder proyek; hanya untuk proyek berstatus `tayang` kecuali `--paksa`, dan selalu bertanya kecuali `--ya` (tanpa terminal = tidak). `travelcut archive` menjalankan clean lalu memindahkan `work/<proyek>` ke `<DATA>/archive/<proyek>` (`Paths::archive_dir`), `--pulihkan` memindahkannya kembali. Footage asli tidak disentuh oleh keduanya.
10. **`travelcut status <proyek> [<status>]`** ditambahkan karena clean/archive bergantung pada status `tayang`, sedangkan kalender (Fase 10) dan checklist upload (Fase 14) belum ada. Status `tayang` mengisi `upload_date` jika kosong.
11. **`travelcut worklog`**: daftar langkah tetap mengikuti "Alur kerja pengguna" (`rencana_rekam` … `sesudah_tayang`, `lainnya`), 0 < menit ≤ 1440, tanggal bawaan hari ini (UTC). Tanpa langkah/menit, perintah menampilkan ringkasan manual dan waktu proses mesin dari `stage_runs`.
12. **Pipeline**: `travelcut run` kini berakhir dengan thumbnail dan metadata, menampilkan lokasi thumbnail dan `youtube.txt`, lalu peringatan backup.
13. **Belum bisa diuji di sini**: pipeline penuh pada `samples/` (folder belum ada dan Ollama di Windows belum terhubung dari lingkungan pengembangan). Tahap thumbnail dan metadata diuji dengan LLM palsu, ffmpeg, dan magick sungguhan pada video sintetis.

**2026-12-18 – Fase 6B (pemeriksa kualitas).**

1. **Standar** di `data/quality.yaml` (schema `quality.schema.json`) dengan ambang kuning dan merah per aturan; `formats.<id>` digabung di atas nilai umum. Panjang end screen tidak diduplikasi di sini: tetap `end_screen_s` di file format, yang juga dipakai rencana edit dan render. Ambang awal: loudness ±1 LU kuning / ±2 LU merah, true peak > −1 kuning / > 0 merah, hening ≥ 2 kuning / ≥ 5 merah, hitam ≥ 0,5 kuning / ≥ 1,5 merah, beku ≥ 3 kuning / ≥ 6 merah (beku 2 detik terlalu sering mengenai shot pemandangan yang memang diam).
2. **Area aman** di `data/safe_zones.yaml` (pecahan frame): 16:9 = 5% tepi dan 12% bawah (bilah kontrol); 9:16 = 15% atas, 20% kanan (tombol), 32% bawah (judul Shorts). Nilai awal, disetel ulang dengan pengamatan di Fase 9 (Shorts). Render menaruh teks lokasi video vertikal di 64% tinggi dan 8% kiri agar masuk area ini.
3. **Satu kali decode** dengan `ebur128=peak=true:framelog=verbose`, `blackdetect`, `freezedetect`, dan `silencedetect` (durasi minimum = ambang kuning) di `-loglevel info`; span yang belum ditutup di akhir file berakhir di durasi video. Hasil dianalisis oleh fungsi murni `check_quality` (tanpa I/O) sehingga setiap aturan diuji dengan data buatan, dan oleh test integrasi dengan satu video sintetis per pelanggaran (pelan, hitam, beku, hening, GPS) plus teks di luar area aman, chapter rusak, dan lagu tanpa lisensi.
4. **Teks di layar** dicek dari `overlays` baru di `render.json` (jenis, teks, waktu, x/y/lebar/tinggi dalam piksel video, perkiraan jumlah baris = tinggi PNG / 1,3 × ukuran huruf). Teks yang dibakar sebelum versi ini tidak tercatat; render ulang untuk memeriksanya.
5. **Subtitle** dibaca dari `.srt` hasil render (parser baru `parse_srt`). Nama tempat: kata-kata subtitle dibandingkan dengan nama di kamus istilah sepanjang jumlah kata yang sama; beda huruf besar/kecil atau jarak Levenshtein ≤ `place_max_typos` (huruf pertama sama, nama ≥ 5 huruf) diberi kuning.
6. **Ritme**: potongan dengan ucapan < 20% panjangnya dianggap B-roll; > 8 detik kuning, > 20 detik merah. Potongan yang seluruhnya di area end screen dilewati. "Tanpa perubahan visual" diwakili oleh aturan gambar beku. **Hook**: bagian pertama harus berakhir ≤ 15 detik (kuning); logo menunggu Fase 13.
7. **Keterbacaan thumbnail**: tahap thumbnail membuat juga versi tanpa teks dan mencatat kotak perubahan (`text_box` di `thumbnails.json`; baris garis aksen diabaikan). Pemeriksa memperkecil thumbnail ke lebar 168 px, memisah isi kotak dengan Otsu, lalu menghitung rasio kontras WCAG antara rata-rata kedua kelas; tinggi huruf = tinggi kotak / perkiraan jumlah baris (130 px per baris di 720p).
8. **Lisensi musik**: lengkap (sumber, lisensi, kredit) = hijau; tidak lengkap = "belum berlaku" sampai Bank Musik Fase 11, sesuai aturan fitur yang belum ada. Area blur (Fase 7C), logo, dan gaya thumbnail (Fase 13) selalu "belum berlaku" untuk saat ini.
9. **End screen**: render menambah latar di `end_screen_s` detik terakhir: salinan video yang di-blur (sigma 18), digelapkan, dan sedikit dikurangi saturasinya muncul dengan fade alpha 1,5 detik di atas footage; jika `<DATA>/brand/end_screen.png` ada, gambar itu yang dipakai. Pemeriksa: bagian terakhir < `end_screen_s` = merah, render tanpa latar (lama) = kuning. Versi render naik ke 2 sehingga render lama dianggap belum selesai.
10. **Status**: `siap_upload` dan `terjadwal` butuh `quality_report.json` untuk video akhir (bukan preview) yang masih baru (sama dengan `rendered_at` render dan lebih baru dari `youtube.json`, `thumbnails.json`, bank lagu, kamus istilah, `quality.yaml`, `safe_zones.yaml`) tanpa temuan merah. `tayang` tidak diblokir karena bisa dicatat sesudah upload.
11. **Tahap `check`** ditambahkan di akhir pipeline. Temuan merah tidak menggagalkan tahap; ringkasannya dicetak di akhir `travelcut run`. `travelcut check` menjalankan pemeriksaan ulang tanpa menjalankan tahap lain dan keluar dengan kode 1 jika ada merah.
12. **`quality_report.json`** mendapat `format`, `preview`, `rendered_at`, dan `fix` per temuan; `render.json` mendapat `end_screen_s` dan `overlays`; `thumbnails.json` mendapat `text_box`. Semua opsional di schema, jadi file lama tetap valid tanpa migrasi.
13. **Perbaikan bug**: OpenCV di build ini hanya mendukung JPEG, sehingga ukuran PNG teks lokasi terbaca 0. Ukuran PNG kini dibaca dari header (`png_size`) dan gambar pembanding thumbnail ditulis sebagai JPEG kualitas 95. Ada test regresi.
14. **Ambang footage** (`QualityThresholds` dari Fase 3) kini dibaca dari bagian `footage` di `data/quality.yaml` (nilai bawaan sama dengan kode; test memastikan keduanya sama). Mengubahnya tidak otomatis mengulang analisis; jalankan `travelcut run <proyek> --from analyze`.

**2026-12-18 – Fase 7A (server).**

1. **`jobs.json` per proyek** (`work/<proyek>/jobs.json`), bukan satu file global, supaya riwayat job ikut saat proyek dipindah ke tempat sampah atau arsip, dan file rusak hanya memengaruhi satu proyek (dilewati dengan peringatan). Satu worker untuk semua proyek; satu job aktif per proyek (409 jika sudah ada); 50 job selesai terakhir disimpan. Progres ditulis ke disk paling sering tiap 2 detik; WebSocket menerima setiap perubahan ≥ 1% atau pesan baru.
2. **Pemulihan**: saat server mulai, job `berjalan` dikembalikan ke `antri` (pesan "Dilanjutkan setelah server dimulai ulang") lalu dijalankan menurut `created_at`. Saat server dihentikan dengan Ctrl+C, job yang berjalan dihentikan di titik aman dan juga dikembalikan ke antrean. Pipeline sudah melanjutkan dari tahap yang belum selesai, jadi pekerjaan yang sudah selesai tidak diulang.
3. **`POST …/stages/{stage}/run`** = `travelcut run --to <stage>` (tahap sebelumnya yang belum selesai ikut dijalankan); `{"rerun": true}` = `--from <stage>`; `semua` = seluruh pipeline; `check` hanya menjalankan pemeriksa kualitas (seperti `travelcut check`). Respons 202 berisi job lengkap dan `job_id`. Backup dan pemeriksa kualitas lewat endpoint-nya sendiri juga menjadi job.
4. **Kunci lintas proses**: `work/<proyek>/.lock` (flock/LockFileEx) dipegang selama tahap berjalan, baik dari CLI maupun server, sehingga keduanya tidak memproses proyek yang sama. `<DATA>/gpu.lock` dipegang bersama kunci GPU di dalam proses; ini menyelesaikan catatan Fase 3 tentang koordinasi GPU antar proses. Pipeline (`run_pipeline`, `make_stages`) dan status proyek dipindah dari CLI ke `travelcut_core` (`app/`) supaya CLI dan server memakai kode yang sama.
5. **`DELETE /api/projects/{id}`** memindahkan proyek ke `<DATA>/trash/<id>--<waktu>` (tidak pernah menghapus, footage tidak disentuh) dan ditolak jika proyek sedang diproses. Ditambah `GET /api/trash` dan `POST /api/trash/{entry}/restore` agar penghapusan dari GUI bisa dibatalkan.
6. **Endpoint tambahan** di luar tabel: `GET /api/health`, `GET /api/server` (mode, alamat, tautan bertoken dan QR SVG untuk GUI 7B, sidik jari CA), `GET /api/jobs/{id}`, `GET /api/projects/{id}/plan/history/{versi}` (`ai` = `edit_plan.<format>.ai.json`), dan `GET /api/feedback?project=`. Riwayat rencana edit: setiap PUT menyimpan versi sebelumnya ke `work/<proyek>/history/edit_plan.<format>/` (50 versi). PUT ditolak (422 + daftar masalah) jika schema atau aturan validator rencana dilanggar. `/api/settings` PUT menggabung sebagian isi, memvalidasi, menyimpan `.bak`, lalu menulis ulang YAML; komentar file hilang dan ini dicatat di panduan. Perubahan bagian `server` baru berlaku setelah restart (`restart_needed`).
7. **Mode tempel manual & evaluasi AI**: API dan penyimpanannya dibuat sekarang (`work/<proyek>/manual/<tugas>.prompt.md|.schema.json|.answer.json|.skipped`, `work/<proyek>/feedback.json`, `data/fewshot/<prompt>.json` maksimal 3 contoh, `data/eval_history.json`), masing-masing dengan schema. Pembuat paket prompt (Fase 12) dan `travelcut eval` (Fase 15) mengisinya nanti. Jawaban tempel diambil dari blok ```json pertama, atau objek/array JSON pertama yang valid, lalu divalidasi dengan schema tugasnya.
8. **Keamanan**: mode lokal hanya menerima Host `localhost`/`127.0.0.1`/`[::1]` (421 untuk yang lain, mencegah DNS rebinding). Header `Origin` dari host lain selalu ditolak (403), termasuk upgrade WebSocket; port localhost lain diizinkan di mode lokal untuk server dev Vite. Mode LAN hanya HTTPS, jadi komputer sendiri juga memakai `https://localhost`. Token 32 byte acak (`RAND_bytes`) disimpan di `<DATA>/server/token` (0600), dibandingkan dalam waktu konstan, diterima lewat Bearer, cookie `tc_token` (HttpOnly, Secure, SameSite=Strict), atau `?token=` (GET halaman dengan token dijawab 303 + cookie agar token tidak tertinggal di alamat). Tanpa token yang terbuka hanya file frontend dan `/ca.crt`. Paket diagnosis mengganti token dengan `<TOKEN>`.
9. **CA lokal** dibuat dengan OpenSSL (bukan mkcert, supaya tidak ada alat tambahan): CA EC P-256 10 tahun (`CA:TRUE, pathlen:0`), sertifikat server 397 hari dengan SAN `localhost`, `127.0.0.1`, `::1`, nama komputer, `<nama>.local`, dan semua IPv4 LAN. Dibuat ulang otomatis jika ada alamat baru, kurang dari 30 hari lagi habis, atau CA berganti. QR di terminal berisi tautan bertoken; tautan unduh CA dan sidik jarinya dicetak di bawahnya.
10. **`/media/<proyek>/<path>`** hanya melayani file di dalam `work/<proyek>/`. Ditolak (404, tanpa membedakan "tidak ada" dan "dilarang"): `..`, `.`, segmen tersembunyi (`.lock`, `.tmp`), backslash, titik dua, NUL, dan symlink yang mengarah ke luar (dicek dengan path kanonik). Range: satu rentang (`a-b`, `a-`, `-n`); rentang ganda dilayani sebagai 200 penuh; rentang di luar file dijawab 416 dengan `Content-Range: bytes */<ukuran>`.
11. **Frontend**: dengan `EMBED_WEB=ON` isi `web/dist` ditanam ke binary (configure gagal dengan pesan jelas jika `web/dist` belum di-build); `--web-dir` melayani folder lain. Tanpa keduanya, server menampilkan halaman sementara sampai Fase 7B. Rute yang tidak dikenal dijawab `index.html` (SPA), kecuali `/assets/…` yang tidak ada (404).
12. **Drogon**: upload sementara di `<DATA>/server/uploads` (bawaannya membuat `uploads/` di folder kerja); Drogon menangani SIGINT/SIGTERM sendiri. Saat klien memutus koneksi di tengah video, trantor mencetak "Transport endpoint is not connected"; ini tidak berbahaya.
13. **Belum bisa diuji di sini**: membuka GUI dari HP sungguhan lewat HTTPS. Lingkungan pengembangan adalah WSL2 dengan jaringan NAT, sehingga perlu `networkingMode=mirrored` dan aturan firewall Windows (langkahnya ada di panduan 07a). HTTPS, verifikasi rantai CA, token, cookie, dan unduh CA diuji otomatis di `travelcut_server_tests` dengan klien sungguhan.
14. **Perbaikan bug: halusinasi whisper.** Uji coba dengan model sungguhan (whisper large-v3-turbo di CPU, Ollama di Windows) menunjukkan nada stabil tanpa ucapan lolos dari VAD energi Fase 2 dan ditranskripsi sebagai "Terima kasih telah menonton!", dengan waktu kata yang mustahil (satu kata 3,6 detik, kata lain 0 detik). Segmen dibuang (`drop_hallucinations` di `core/Speech`) jika teksnya hanya terdiri dari frasa penutup yang dikenal (Indonesia dan Inggris; huruf besar/kecil dan tanda baca diabaikan; boleh berulang) **dan** waktunya mustahil: ≥ separuh kata berdurasi < 0,02 detik, ada kata > 2,5 detik, atau < 1 kata/detik pada segmen ≥ 2 detik. Kedua syarat harus terpenuhi, supaya ucapan sungguhan "terima kasih sudah menonton" ke kamera tetap ada. VAD model (silero lewat whisper.cpp) tidak dipakai karena butuh model tambahan; versi whisper.cpp ini juga tidak menyediakan `no_speech_prob` per segmen. Daftar frasa ada di kode, bukan di `data/`, karena ini sifat model, bukan data pengguna.


**2026-12-19 – Fase 7B (tampilan web).**

1. **OpenAPI 3.1**: `docs/openapi.yaml` naik dari 3.0 ke 3.1 agar komponen bisa langsung `$ref` ke `schemas/*.schema.json` (JSON Schema 2020-12) tanpa salinan. Klien TypeScript `web/src/api/schema.d.ts` dibuat dengan openapi-typescript dan di-commit; CI menjalankan `npm run gen:api` dan gagal jika hasilnya berbeda, seperti golden file.
2. **Endpoint baru**: `GET /api/projects/{id}/log?lines=N` (baris terakhir `work/<proyek>/logs/travelcut.log`, bawaan 200, maks 2000) untuk panel Log proses; `GET`/`POST /api/sample-project` untuk tur pertama. Proyek contoh `contoh-pantai` berisi 3 klip fiktif 6 detik (ffmpeg `testsrc2`/`smptehdbars`/`mandelbrot` + `sine`, argumen dikunci golden file) di `<DATA>/contoh/footage`; `contoh-samples` memakai folder `samples/` apa adanya (read-only, hanya sebagai `input_dirs`). `samples/` dicari relatif terhadap folder kerja server, karena itulah tempat pengembang menjalankannya; pengguna biasa tidak punya folder itu dan pilihannya tidak muncul.
3. **Folder musik di tur**: rancangan menyebut "pilih folder musik", tetapi bank lagu Fase 5 memakai folder tetap `<DATA>/music/library`. Tur menampilkan folder itu dan jumlah lagu yang tercatat, bukan pemilih folder; memilih folder lain menunggu Bank Musik Fase 11.
4. **Panduan di GUI**: `docs/panduan/*.md` dibundel saat build (Vite `import.meta.glob`, `?raw`), sehingga panel Bantuan selalu sama dengan versi program dan bekerja offline. Glosarium dibaca dari tabel di `07b-glosarium.md` dan dipakai juga untuk tooltip istilah. Test memastikan setiap halaman menunjuk bagian panduan yang ada.
5. **Preferensi tampilan** (tema, ukuran teks, tur selesai) disimpan di `localStorage` per browser, bukan di `config.yaml`: HP dan laptop bisa berbeda, dan tidak perlu menulis file di server.
6. **Perkiraan sisa waktu** dihitung di browser dari `started_at` dan persentase (tidak ditampilkan sebelum 3% atau 5 detik). Data durasi tahap dari jam kerja Fase 6 belum dipakai; perkiraan berbasis riwayat menunggu benchmark.
7. **Progres langsung**: event WebSocket memperbarui kartu dan kotak Langkah berikutnya tanpa menunggu polling; saat tahap berganti, detail proyek dimuat ulang sehingga tanda ✓ muncul segera. Data klip, scene, dan transkrip baru diminta setelah tahap yang membuatnya selesai (tidak ada 404 yang diharapkan di konsol).
8. **Perbaikan bug: log kosong selama job.** spdlog menulis ke file hanya saat buffer penuh atau program berhenti, sehingga panel Log proses kosong selama server berjalan. Logger global dan per proyek kini `flush_on(debug)` (volume log kecil).
9. **Perbaikan bug: dua server, job gagal.** Saat server dijalankan ulang ketika yang lama masih menghentikan transkripsi, keduanya berjalan bersamaan: job yang dipulihkan gagal karena `.lock` proyek masih dipegang. Kini `<DATA>/server/server.lock` memastikan satu server per folder data (server baru menunggu sampai 3 menit), dan job di server memakai `FileLock::lock` yang menunggu (pesan "Menunggu program TravelCut lain…", bisa dibatalkan) alih-alih langsung gagal. CLI tetap langsung berhenti dengan pesan yang sama seperti sebelumnya.
10. **Pengaturan** ditulis lewat `PUT /api/settings` yang ada (komentar YAML hilang, `.bak` disimpan; dicatat di panduan). Editor gaya memakai JSON karena isinya bebas; formulir khusus menyusul bersama editor brand Fase 13.
11. **Versi alat**: TypeScript dikunci `~5.9` karena openapi-typescript 7 dan typescript-eslint belum mendukung TS 6/7. Bundel JS ±650 kB (±205 kB gzip) dalam satu chunk; cukup untuk aplikasi lokal/LAN, pemecahan per halaman bisa dilakukan jika HP terasa lambat.
12. **E2E**: Playwright menjalankan dua `travelcut-server` sendiri (satu per proyek browser, folder data kosong, folder kerja tanpa `samples/`) lewat `globalSetup`, bukan `webServer`: pemeriksaan port bawaan Playwright menggantung di WSL2 *mirrored* karena koneksi ke port localhost yang tertutup tidak ditolak. Alur E2E berhenti setelah Impor footage agar tidak butuh model whisper, GPU, internet, atau Ollama. E2E menemukan dua masalah tata letak di 375 px (menu header dan tooltip tersembunyi melebarkan halaman, grid Klip & Scene) yang sudah diperbaiki; test memeriksa tidak ada scroll horizontal.
13. **Status proyek** bisa diubah dari halaman Pipeline (kotak Langkah berikutnya menyuruh mengubahnya), memakai `PATCH /api/projects/{id}/status` dari Fase 7A beserta aturan pemeriksa kualitas Fase 6B.
14. **Perbaikan bug: alamat Ollama yang menggantung.** Saat verifikasi, test integrasi "analyze tanpa Ollama" (port 9) gagal di WSL2 *mirrored*: koneksi menggantung 142 detik lalu dilaporkan sebagai "Ollama tidak menjawab dalam 300 detik". Hal yang sama terjadi pada IP LAN yang mati. `CprHttpClient` kini memakai `ConnectTimeout` maksimal 10 detik, dan timeout saat menyambung dipetakan ke `ErrorCode::Network` ("tidak bisa dihubungi … cek dengan: travelcut doctor"); hanya timeout saat menunggu jawaban yang tetap `Timeout`.


**2026-12-19 – Fase 8 (saran pengambilan footage).**

1. **Urutan roadmap**: rancangan menaruh Fase 8 di M4 setelah 7C dan 12. Fase ini dikerjakan lebih dulu atas permintaan pengguna. Akibatnya, `shot_plan` dan `gap_report` (routing `premium`) memakai `config.llm.fallback` lewat `LlmProviders::for_task`, karena ManualProvider/LlmRouter baru ada di Fase 12. Setelah Fase 12, keduanya otomatis mengikuti routing.
2. **Template**: `defaults/data/shot_templates/{pantai,pegunungan}.yaml` disalin ke `<DATA>/data/shot_templates/`. Isinya:
   - item dengan `day` = `pertama`/`setiap`/`sekali`/`terakhir` (`sekali` = hari ke-2 jika trip ≥ 3 hari);
   - sub-tipe dengan kata kunci;
   - `balance` (porsi minimal per jenis shot, jenis yang wajib ada tiap hari).

   Jenis tempat dipilih dari brief, atau dari kata kunci di tujuan, aktivitas, dan catatan. Tema "lainnya" belum punya template; pesannya menjelaskan cara menambahkannya. Template tidak berisi fakta lokasi.
3. **ShotPlanner**:
   - Jawaban LLM hanya berisi **perubahan** terhadap shot list template: `changes` (deskripsi/tips baru, atau `remove` untuk shot bukan wajib, berdasarkan id) dan `added` (maksimal 5 shot baru). Shot yang tidak disebut dipakai apa adanya.
     - Alasannya: uji coba dengan Ollama sungguhan (qwen2.5:7b di CPU, ±7 token/detik) melewati batas 300 detik ketika LLM harus menulis ulang seluruh daftar (±2.000 token). Dengan format perubahan, jawaban selesai dalam 125–166 detik dan langsung valid.
     - Shot wajib juga tidak mungkin hilang tanpa sengaja.
     - Id dibuat program (`h<hari>-<template_item>` atau `h<hari>-<kata awal deskripsi>`), supaya centang tetap terbawa saat shot list dibuat ulang.
   - Hasil uji (data fiktif, kebun teh + curug, 2 hari):
     - tips berisi cara merekam;
     - anggota disebut dengan perannya;
     - tidak ada fakta karangan.
   - Kekurangan model 7b: kadang mengusulkan shot yang mirip shot yang sudah ada atau timelapse orang bermain. Pengguna memperbaikinya di Rencana Rekam. Kualitasnya diukur nanti dengan model premium (Fase 12) dan `travelcut eval` (Fase 15).
   - Validator (`core/ShotListRules`) memeriksa:
     - shot wajib dari template tetap ada di hari yang sama;
     - hari dalam rentang;
     - durasi 0–120 detik;
     - maksimal 20 shot per hari;
     - trip santai maksimal 12 shot vertikal;
     - fakta karangan: regex harga (Rp/ribu/rb/juta), jarak/ketinggian (km/mdpl), dan jam hanya bila kalimatnya menyebut buka/tutup/tiket/loket. Fakta yang sama persis dengan catatan pengguna atau template diizinkan.
   - Masalahnya dikirim balik ke LLM, maksimal 3 kali. Bila tetap tidak valid, dipakai shot list template dengan peringatan yang menyebut sebabnya.
   - Prompt hanya menerima peran dan umur anggota, tanpa nama.
   - Membuat ulang menyimpan versi lama sebagai `shotlist.prev.json` dan membawa centang/catatan item ber-id sama.
4. **Hari rekam**: `recorded_at` disimpan dalam UTC, jadi brief mendapat `utc_offset_h` (bawaan 7/WIB; GUI menawarkan WIB/WITA/WIT). Waktu sebelum trip dihitung hari 1, sesudah trip dihitung hari terakhir. Jam kamera yang dikoreksi (`recorded_at_corrected`, Fase 2) didahulukan.
5. **Pencocokan**:
   - Kandidat dipilih tanpa AI berdasarkan:
     - jenis shot yang sama (drone dihitung establishing; scene dengan ucapan ≥ 50% tanpa jenis dianggap bicara ke kamera);
     - hari yang sama (hari tak diketahui cocok ke hari mana pun);
     - satu scene hanya untuk satu item;
     - item wajib dipilih lebih dulu.
   - Scene yang memenuhi durasi, orientasi, dan tanpa masalah berat → **sudah**. Hanya ada yang kurang → **perlu ulang** dengan alasannya (dipakai di saran dan mode Di Lokasi). Tidak ada → **belum**.
   - Dengan AI:
     - `shot_match` memilih di antara maksimal 8 kandidat (atau menolak semuanya dengan alasan);
     - `shot_classify` hanya untuk scene yang belum punya jenis;
     - kegagalan LLM tidak menggagalkan evaluasi: hasil berbasis aturan dipakai dan alasannya dicatat di log.
6. **Laporan kekurangan**:
   - `gap_report.json` ditambah `next_day`, `upcoming` (shot hari yang belum lewat), `checked_not_found` (dicentang di lokasi tetapi tidak ditemukan), `stats`, `summary`, dan `shotlist_revision`.
   - Saran dibuat program (maksimal 6). `gap_report` LLM hanya menulis ulang ringkasan dan saran, dan harus lolos cek fakta yang sama dengan ShotPlanner (maksimal 3 percobaan).
   - Status tiap shot ditulis kembali ke `shotlist.json`.
7. **Sinkronisasi offline**:
   - Perubahan dari HP berupa `{item_id, checked?, note?, changed_at}`, diterapkan per item berurutan waktu.
   - Perubahan yang lebih tua dari `updated_at` server dengan nilai berbeda → bentrok (nilai server dipakai, HP diberi tahu). Item yang sudah tidak ada → bentrok.
   - `PUT /shotlist` (edit seluruh daftar) harus menyebut `revision` yang tersimpan (409 jika tidak).
   - Semua penulisan `shotlist.json` (GUI, HP, evaluasi, pembuatan ulang) memakai kunci pendek `work/<proyek>/shotlist.lock`, bukan kunci proyek. Dengan begitu centang tetap bisa disimpan saat video sedang dirender, dan centang yang masuk selama evaluasi tidak tertimpa (ada test regresinya).
8. **Job**:
   - "shotlist" dan "evaluasi" adalah jenis job di luar pipeline (`app/ShotJobs`, dipakai CLI dan server). `POST …/stages/{stage}/run` menolaknya karena keduanya punya endpoint sendiri.
   - `Job` mendapat `no_ai`.
   - Field baru di `brief`, `shotlist`, `gap_report`, dan `jobs` semuanya opsional, jadi `schema_version` tetap 1 dan file lama tetap valid tanpa migrasi.
9. **Riwayat shot**:
   - `<DATA>/data/shot_history.json` diisi saat status proyek menjadi Tayang (CLI atau GUI), satu entri per proyek (diganti jika dicatat ulang).
   - Isinya detik per jenis shot di rencana edit akhir (irisan segmen dengan scene) dan jumlah shot wajib yang terpenuhi.
   - Prompt `shot_plan` menerima ringkasan 5 video terakhir bertema sama.
   - Kegagalan mencatat tidak menggagalkan perubahan status.
10. **API tambahan**: `GET /api/projects/{id}/brief`, `GET /api/shot-templates` (jenis tempat untuk formulir), dan `shots` di detail proyek (`has_brief`, `has_shotlist`, `gap_report_at`) supaya GUI tidak meminta file yang belum ada. `trip_type` brief diambil dari proyek bila tidak diisi.
11. **PWA**:
   - vite-plugin-pwa (`generateSW`) hanya menyimpan app shell; `/api`, `/media`, `/ws`, dan `/ca.crt` tidak pernah dilayani dari cache.
   - Data mode Di Lokasi disimpan aplikasi sendiri di IndexedDB lewat Dexie: salinan shot list, antrean perubahan, dan bentrok.
   - Centang langsung tampil, lalu dikirim saat online. Pengiriman diulang tiap 30 detik selama ada yang menunggu, karena sinyal lemah tidak selalu memicu event `online`.
   - Mode Di Lokasi punya bingkai sendiri yang ringan, tanpa menu dan WebSocket.
   - Service worker hanya dipasang di secure context (localhost, atau HTTPS mode LAN dengan CA lokal terpasang).
   - Ikon PNG dibuat dari `favicon.svg` dengan ImageMagick dan di-commit.
   - `npm audit` melaporkan kerentanan sedang di `minimatch` milik workbox-build. Paket itu hanya dipakai saat build dan tidak dikirim ke browser.
12. **Verifikasi PWA**:
   - E2E Playwright (1366 px dan 375 px) menguji brief → shot list → mode Di Lokasi → service worker aktif → offline → muat ulang → centang dan catatan → online → tersinkron ke server.
   - Mode LAN diuji manual dengan Chromium yang mempercayai sertifikat server (SPKI): token menjadi cookie, secure context, service worker aktif dan mengendalikan halaman, API tetap berjalan, halaman terbuka offline.
   - HP sungguhan belum diuji (lihat catatan 7A no. 13).
13. **Belum terpenuhi**: kriteria selesai "shot list dipakai di trip nyata, laporan kekurangan muncul malam harinya" butuh trip sungguhan oleh pengguna.


**2026-12-19 – Fase 9 (format video dan tema).**

1. **Output id**:
   - Satu proyek punya format utama dan `extra_formats`. Format dengan `outputs: N > 1` (Shorts) menghasilkan output `<format>-1 … <format>-N`.
   - Nama file per output: `edit_plan.<output>.json`, `render.<output>[.preview].json`, `output/<proyek>.<output>.mp4`.
   - Untuk output selain format utama, id disisipkan sebelum ekstensi: `music.shorts-1.json`, `quality_report.shorts-1.json`. File format utama tetap bernama sama, jadi proyek lama tidak perlu migrasi.
   - `load_format("shorts-2")` memuat format `shorts`.
2. **PerOutputStage**:
   - Tahap plan, music, render, dan check membungkus satu tahap per output.
   - Tahap selesai jika semua output selesai; saat dijalankan, hanya output yang belum selesai yang dikerjakan (kecuali `--from`).
   - Pesan progres dan error diberi label output ("Shorts 2: …").
   - Thumbnail dan metadata YouTube tetap untuk video utama saja. Shorts memakai judul dari rencananya (`edit_plan.title`, field baru yang opsional) dan frame otomatis YouTube.
   - `render --format shorts` memilih ketiga Shorts; `shorts-2` hanya satu.
3. **Ringkasan klip dipakai bersama**: `clip_summaries.json` dibuat sekali untuk semua format. Rencana format tambahan tidak meminta ringkasan ulang ke AI.
4. **Penyusun Shorts**:
   - Satu panggilan AI (`prompts/shorts_plan.md`, schema `llm/shorts_plan`) memilih momen untuk semua Shorts sekaligus, supaya tiap Short mendapat momen berbeda.
   - Durasi segmen dihitung program, bukan AI: AI cukup memilih id momen (lebih ringan untuk model 7B di CPU).
   - Diperbaiki maksimal 3 kali. Jika AI gagal, momen dipilih per Short dengan aturan:
     - hook dari momen paling menarik di klip yang berbeda;
     - isi dari momen di dekatnya;
     - penutup dari shot tenang yang indah.
   - Hook dan penutup diisi beberapa momen jika klip HP lebih pendek dari bagiannya (ada test regresinya).
   - Short yang sudah valid tidak ditimpa kecuali `--from plan`.
5. **Crop 9:16**:
   - Model SSD MobileNet v1 COCO (TensorFlow) lewat `cv::dnn`, dipilih karena kecil (±30 MB), berjalan cepat di CPU, dan bisa dibaca OpenCV tanpa dependensi lain.
   - Frame diambil 2 per detik dari proxy (320 px). Pusat orang dihaluskan, kecepatan geser dibatasi 12% lebar per detik, dan jalurnya menjadi ekspresi `x` filter `crop` ffmpeg (linear per potongan).
   - Model tidak ada, atau `wide_clips: tengah` → crop tengah dengan peringatan (doctor kuning, bukan merah).
   - Deteksi diulang tiap render; frame disimpan di folder render sementara agar render ulang cepat.
   - Format bisa memilih `wide_clips: latar_blur | tengah | ikuti_orang`; bawaan latar blur (perilaku lama).
   - OpenCV dnn butuh fitur vcpkg `dnn` (protobuf ikut terpasang).
6. **Kartu biaya dan nilai anak**:
   - Dibuat dengan `magick` (PNG transparan, panel gelap membulat), lalu ditempel di tengah layar 8 detik.
   - Posisinya pada potongan terpanjang bagian yang disebut `cards:` di format. Potongan tanpa teks lokasi diutamakan, dan kartu tidak boleh masuk area end screen.
   - Jika bagiannya tidak ada di rencana edit, kartu dilewati dengan peringatan.
   - Kartu dicatat sebagai overlay (`kartu_biaya`, `kartu_nilai_anak`) sehingga pemeriksa kualitas mengecek area aman. Batas 2 baris hanya berlaku untuk teks lokasi.
   - Kartu nilai anak memuat kutipan hanya untuk ≤ 2 anak, maksimal 4 anak, agar muat di area aman 16:9.
   - `costs.json` dan `kids_rating.json` mendapat `show_card`, `people`, `note`, `updated_at`, `age`. Semua field opsional, jadi `schema_version` tetap 1.
7. **Kalkulator matahari**:
   - Persamaan NOAA (deklinasi dan equation of time dari abad Julian), sunrise/sunset pada −0,833°, golden hour −4°…+6°, blue hour −6°…−4°.
   - Nilai referensi test diambil dari implementasi algoritma USNO Almanac 1990 yang terpisah (skrip di luar repo), karena situs tabel matahari tidak bisa diakses dari lingkungan pengembangan. Test menuntut selisih < 2 menit di 5 lokasi (termasuk Oslo saat solstis).
   - Tidak memperhitungkan ketinggian dan bukit: ditulis di panduan (±2 menit).
   - Hari kutub mengembalikan "tidak terbit/terbenam".
8. **Perpustakaan Lokasi**:
   - `<DATA>/data/locations.json` (schema `locations`); id unik; lintang dan bujur wajib bersamaan; `updated_at` diganti hanya untuk lokasi yang berubah.
   - Brief bisa menunjuk `location_id`. Shot list lalu memuat `location_name` dan `sun[]` per hari (jam dalam teks HH:MM sesuai zona waktu brief).
   - Peta Leaflet dengan tile OpenStreetMap butuh internet. Ini satu-satunya bagian GUI yang online: tanpa internet peta disembunyikan dan isian tetap jalan. E2E mencegat permintaan tile, jadi test tetap tanpa internet.
9. **Validator format**:
   - Selain JSON schema, `validate_format` memeriksa:
     - jumlah porsi 100% ±1%;
     - id bagian unik, bagian ≥ 1 detik, minimal satu bagian wajib;
     - min ≤ target ≤ max;
     - end screen tidak lebih panjang dari bagian terakhir;
     - `min_segment_s × 3 ≤ target`;
     - penyusun Shorts hanya 9:16, `outputs > 1` hanya untuk penyusun Shorts;
     - bagian kartu ada, id shot tambahan unik.
   - `PlanValidator` menolak rencana yang melebihi `max_duration_s`.
   - Id format dibatasi `[a-z0-9_-]` agar id dari API tidak bisa keluar dari `data/formats/`.
10. **Editor template di Pengaturan**:
    - Disimpan sebagai `<DATA>/data/formats/<id>.yaml` lewat `json_to_yaml`, dengan komentar pembuka. Komentar file bawaan tidak ikut.
    - "Kembalikan ke bawaan" menghapus file pengguna.
    - Format buatan sendiri yang masih dipakai proyek tidak bisa dihapus (409).
11. **Shot tambahan per format** (`extra_shots`, mis. 3 momen vertikal untuk Shorts) ditambahkan ke shot list sekali per trip, di bagian `spot`.
12. **Prompt**: `plan_story` v2 (`{{rules}}` dari `editing_rules` format), `youtube_metadata` v2 (`{{title_patterns}}`), `shorts_plan` v2 (routing `premium`; v2: bagian boleh berisi beberapa momen bila klip pendek).
13. **Menyimpang dari tabel format**:
    - `peringkat_versi_anak` dibuat dari footage satu trip (nilai anak per tempat di trip itu), bukan kompilasi beberapa trip; kompilasi lintas proyek butuh fitur yang belum ada.
    - "Gaya thumbnail" per format belum ada: thumbnail tetap memakai gaya `style.yaml`.
    - Jumlah Shorts bawaan 3 (bisa 1–5 lewat `outputs`).
14. **Kriteria selesai** "satu trip menghasilkan video panduan + 3 Shorts" diuji dengan test integrasi: footage sintetis, penyusun Shorts tanpa AI, musik dan render nyata untuk 4 output. Belum dicoba dengan footage trip sungguhan.

**2026-12-19 – Fase 10 (kalender konten).**

1. **Slot tayang**:
   - Hari tayang dihitung dari ritme di `config.yaml` (`calendar:`; bawaan tiap 14 hari, hari Sabtu).
   - Tanpa `cycle_start`, siklus dihitung dari hari tayang pertama setelah 1970-01-01, sehingga tanggalnya tetap walaupun program dijalankan ulang. `cycle_start` menggeser siklus.
   - `cycle_days` hanya kelipatan 7 (7/14/21/28), agar slot selalu jatuh di hari yang sama.
   - Video dengan `upload_date` ±3 hari dari slot dan berstatus terjadwal/tayang mengisi slot itu. Satu video hanya mengisi satu slot (yang terdekat).
   - Status slot: terisi/kosong (hari ini ke depan), terpenuhi/terlewat (sudah lewat).
2. **Bank video** = proyek `siap_upload`, ditambah `terjadwal` dengan tanggal tayang hari ini atau sesudahnya.
3. **Pengingat lembut**:
   - Dihitung tanpa LLM di `core/Calendar`, dengan id stabil (`footage:<proyek>`, `slot:<tanggal>`) agar web bisa menampilkan tiap pengingat sekali.
   - Jenisnya: bank kurang dari patokan (dengan pesan khusus sebelum video pertama tayang), footage menunggu ≥ 21 hari sejak trip selesai, jadwal terlewat tapi status masih terjadwal, slot dalam 7 hari masih kosong, dua trip syuting penuh berturut-turut dalam satu siklus, dan evaluasi keluarga sudah ≥ 90 hari.
   - Tidak ada pengingat "tertinggal dari target". Angka tahunan ditampilkan sebagai "sesuai ritme" atau "santai saja", tidak pernah merah.
4. **Status terjadwal wajib punya tanggal tayang**:
   - `PATCH /status` dan `travelcut status` menerima `upload_date` / `--tanggal`.
   - Tanggal hanya disimpan jika perubahan status berhasil.
   - `PATCH /api/projects/{id}` (tidak ada di tabel API awal) mengubah nama, tanggal trip, tanggal tayang, dan tipe trip. Field lain ditolak. Tanggal tayang video terjadwal tidak bisa dikosongkan.
5. **Tanggal "hari ini"**:
   - Web mengirim tanggal perangkat (`?today=`), karena server bisa berjalan di WSL dengan zona UTC sementara keluarga di WIB.
   - CLI memakai `today_local()` (zona waktu komputer, jatuh ke UTC jika database zona waktu tidak ada).
   - Status tayang kini mengisi tanggal lokal, bukan UTC.
6. **Waktu kerja otomatis**:
   - Halaman proyek di web menghitung detik aktif: halaman terlihat dan ada input dalam 2 menit terakhir, atau video sedang diputar.
   - Langkah kerja ditentukan oleh halaman (dan status proyek untuk halaman Pipeline).
   - Laporan dikirim tiap 60 detik dan saat halaman ditinggalkan; laporan di bawah 5 detik tidak dikirim. Server menolak laporan > 300 detik.
   - Detik aktif digabung ke satu entri `otomatis` per langkah per hari di `worklog.json` (field baru `source`, opsional, sehingga `schema_version` tetap 1).
   - Semua penulis `worklog.json` (StageRunner, CLI, API) kini memakai kunci pendek `worklog.lock` (ada test dengan beberapa thread).
   - Bisa dimatikan per perangkat di Pengaturan (localStorage).
7. **Rata-rata jam kerja** dihitung dari video berstatus tayang yang punya catatan waktu, karena video yang sedang dikerjakan akan menurunkan rata-rata. Waktu proses mesin ditampilkan terpisah.
8. **Evaluasi 3 bulanan**:
   - Disimpan di `<DATA>/data/reviews.json` (data keluarga, tidak ikut paket diagnosis, tidak dikirim ke AI).
   - Periodenya dimulai sehari setelah evaluasi terakhir, atau sejak proyek pertama dibuat. Angkanya dihitung program saat disimpan.
   - Menyimpan dua kali di hari yang sama mengganti jawaban hari itu.
9. **Notifikasi PWA**:
   - Tanpa Web Push (butuh layanan push di internet). Notifikasi dibuat oleh halaman atau service worker selama TravelCut terbuka atau terpasang.
   - Maksimal 1 per hari, tidak pukul 21.00–07.00, dan pengingat yang sama tidak diulang dalam 3 hari.
   - Hanya setelah pengguna mencentang dan memberi izin; perlu secure context.
10. **Kanban**: geser-taruh (HTML5) di desktop dan menu status di tiap kartu untuk HP/keyboard, karena drag-and-drop HTML5 tidak berjalan di layar sentuh. Menaruh kartu di kolom Terjadwal tanpa tanggal tidak mengubah apa pun; pengguna diberi tahu cara memilih tanggal.
11. **Grafik jam kerja**: SVG sederhana tanpa pustaka grafik. Satu seri (warna aksen), garis target putus-putus, tooltip per batang, dan tabel angka yang sama untuk pembaca layar.
12. **Trip santai**: shot list ringkas khusus Shorts sudah ada sejak Fase 8. Fase ini menambahkan cara mengubah tipe trip setelah proyek dibuat (Papan status, `travelcut schedule --tipe`), tanda di kalender, dan pengingat ritme bergantian.
13. **Shorts per siklus** baru berupa patokan yang ditampilkan. Status tayang per Short belum dilacak, karena checklist upload per video baru ada di Fase 14.
14. **Kriteria selesai** "Dashboard menampilkan bank video dan jadwal upload" diuji di test komponen dan E2E (desktop + 375 px).

**2026-12-19 – Fase 11 (Bank Musik).**

1. **Analisis audio tanpa aubio**:
   - ffmpeg mengubah lagu menjadi PCM mono 16 kHz, lalu `AudioAnalyzer` (OpenCV `cv::dft`) menghitung semuanya dalam satu kali baca. Tidak ada dependensi baru.
   - Tempo: autokorelasi onset (spectral flux) pada 60–200 BPM, dengan prior log-Gaussian di sekitar 120 BPM agar tidak terpeleset ke setengah atau dua kali tempo. BPM hanya disimpan bila keyakinannya ≥ 0,2; lagu tanpa ketukan tetap ditulis "tidak tetap".
   - LUFS dan true peak memakai pengukuran `loudnorm` yang sudah dipakai render.
   - Titik mulai/akhir: frame pertama dan terakhir yang tidak lebih dari 25 dB di bawah persentil-95 level lagu. Pemilih lagu memakai titik mulai sebagai `start_offset_s` bila ≥ 0,5 detik.
2. **Perkiraan vokal** berupa heuristik, tanpa model. Sebuah jendela 2,56 detik dianggap nyanyian bila keempat syarat ini terpenuhi:
   - porsi energi di pita suara 300–3400 Hz besar;
   - suaranya bernada (bukan derau);
   - selubungnya sering naik-turun;
   - modulasi suku kata 3–8 Hz dominan.
   Hasilnya disebut "mungkin ada vokal" di GUI, dan pengguna bisa menimpanya (`vocal`). Klik metronom, petikan, dan pad tidak lolos (ada test sintetisnya).
3. **9 mood, bukan 6**. Format Fase 9 sudah memakai `haru`, `epik`, dan `energik`, jadi daftar mood di `config.yaml` (`music.moods`) mengikuti format. Tiap mood punya rentang BPM, petunjuk berbahasa Indonesia, dan kata kunci pencarian berbahasa Inggris (situs sumber berbahasa Inggris; tanpa contoh kata kunci, model 7B membuat kata kunci yang buruk). Bagian cerita (`music.story_parts`) dipetakan ke id bagian format, sehingga pemilih lagu bisa mendahulukan lagu yang cocok untuk bagian itu.
4. **`music_library.json` v2**:
   - Sumber menjadi enum: 5 sumber + `lainnya` dengan `source_name`. Field baru: `source_url`, `proof_file`, `analysis`, `story_parts`, `mood_reason`, `moods_by`, `vocal`, `sha256`, `added_at`.
   - Migrasi v1→v2 mengenali nama sumber lama dari teks bebas (cadangan `.v1.bak`).
   - Menulis memakai kunci `music/music_library.lock`, karena CLI, server, dan watcher inbox bisa menulis bersamaan.
5. **Lisensi lengkap** = sumber, jenis lisensi, URL http(s), file bukti yang benar-benar ada, dan teks kredit. Lagu yang belum lengkap:
   - tidak dimasukkan ke pilihan tahap music (jumlahnya ditulis di peringatan);
   - dilewati render bila lisensinya berubah setelah dipilih (bagian itu tanpa musik, dengan peringatan);
   - membuat aturan `hak.lisensi_musik` merah (sebelumnya "belum berlaku").
   NC/ND dikenali dari token kata (CC BY-NC, NonCommercial, NoDerivs, dan sebagainya; "NCS" tidak dihitung) dan diberi kuning, bukan diblokir, karena keputusan monetisasi ada di tangan keluarga.
6. **Bukti lisensi disimpan di samping lagu** sebagai `<id>.lisensi.<ext>`, sesuai lampiran musik. Bukti di inbox dikenali dari nama yang sama dengan lagunya (boleh berakhiran `.lisensi`, `.license`, atau `.bukti`). `music license --bukti` menyalin file, tidak memindahkannya.
7. **Inbox**:
   - File dianggap siap 5 detik setelah terakhir berubah, agar salinan yang belum selesai tidak dibaca.
   - Duplikat (SHA-256 sama) dipindah ke `inbox/duplikat/`, file rusak atau lebih dari 20 menit ke `inbox/gagal/`. Folder `music/` adalah data TravelCut, bukan footage pengguna, jadi boleh dipindah.
   - Lagu yang ditaruh langsung di `music/library/` tanpa catatan ikut diimpor.
   - Server memeriksa inbox tiap 30 detik; unggahan dari web langsung diproses.
8. **`MusicJobs` terpisah dari `JobManager` proyek**: satu thread dengan antrean satu pekerjaan (impor, label, saran). Pekerjaan musik tidak terikat proyek dan tidak boleh menunggu render yang panjang. Permintaan saat sedang bekerja dijawab 409.
9. **Media musik** dilayani di `/media/_musik/<file>` (hanya `music/library/`, tanpa subfolder) dengan HTTP Range untuk pemutar. Semua media kini memakai `X-Content-Type-Options: nosniff`, dan `/media/_musik/` juga memakai `Content-Security-Policy: sandbox`, karena bukti lisensi bisa berupa file HTML unggahan.
10. **Saran lagu**:
    - AI (`prompts/music_search.md`) hanya boleh memberi rentang BPM, instrumen, kata kunci, dan 1–3 sumber untuk mood yang kurang. Judul, artis, dan URL dilarang di prompt dan tidak ada di schema, sehingga AI tidak mengarang lagu.
    - Mood yang dilewati AI diisi dari daftar mood. Tanpa AI, seluruh saran dibuat dari daftar mood.
    - "Sering dipakai" = dipakai di ≥ 3 dari 5 proyek terakhir.
11. **Waveform** disimpan sebagai 120 titik puncak di `analysis.waveform`, jadi GUI tidak perlu mendekode audio.
12. **Kriteria selesai**:
    - "Lagu tanpa lisensi lengkap tidak bisa dipakai render" diuji di test unit pemilih dan stage, di test integrasi render nyata, dan di test CLI.
    - "Halaman Bank Musik menampilkan stok per mood" diuji di test komponen dan E2E (desktop + 375 px).
    - Analisis BPM dan vokal baru dicoba pada audio sintetis; akurasinya pada lagu sungguhan perlu diamati.

**2026-12-20 – Fase 12 (Pembagian LLM dan mode tempel manual).**

1. **`LlmRouter`** menggantikan `LlmProviders`. Stage tetap menerima `LlmProviderFactory`, jadi tidak ada stage yang tahu penyedia mana yang dipakai.
   - `premium_provider` `claude_code` dan `anthropic_api` dikenali tetapi ditolak dengan pesan "belum tersedia". Tidak ada kode atau dependensi API.
   - Tanpa konteks proyek (misalnya label lagu dan saran lagu di Bank Musik), tugas premium memakai `llm.fallback`, karena tidak ada halaman Pipeline untuk menempel jawaban.
2. **Nama tugas memuat cakupannya**: `<tugas>-<format/output>`, misalnya `story_plan-panduan_keluarga` dan `shorts_plan-shorts`. Rancangan menyebut `<tugas>.prompt.md`, tetapi satu proyek bisa punya beberapa format dan Shorts; tanpa cakupan, paketnya saling menimpa. `LlmRequest.scope` diisi oleh stage.
3. **Jawaban disimpan per hash permintaan** (`answers/<hash>.json`; hash = SHA-256 dari prompt, versi, data setelah anonimisasi, dan schema).
   - Tahap yang diulang dengan data sama memakai jawaban lama tanpa bertanya lagi.
   - Putaran perbaikan rencana edit (maks. 3) tetap jalan: setiap putaran adalah permintaan baru, jadi muncul paket baru yang memuat daftar perbaikan.
   - `<tugas>.answer.json` tetap ditulis sesuai rancangan, sebagai jawaban terakhir yang lolos pemeriksaan.
4. **Paket prompt dibungkus `prompts/manual_package.md`** (v1), supaya teks untuk LLM tetap hanya ada di `prompts/`. File ini tidak punya schema sendiri; schema jawabannya milik tugas yang dibungkus, dan test prompt mengecualikannya. Hash permintaan tidak memakai teks pembungkus, jadi mengubah pembungkus tidak membuang jawaban lama.
5. **"Lewati" berlaku tetap** (`<tugas>.skipped`) sampai "Tanya Claude lagi" (`/reopen`, `travelcut answer --tanya-lagi`). Tanpa itu, tugas yang dilewati akan bertanya lagi setiap kali tahap dijalankan ulang.
6. **Status baru `menunggu_jawaban`** untuk pekerjaan dan catatan `worklog`.
   - Pekerjaan yang menunggu tidak dianggap aktif, jadi antrean proyek lain tetap jalan.
   - Jawaban atau lewati lewat API melanjutkan pekerjaan yang menunggu (`resume_waiting`). Jika ada pekerjaan lain yang sedang berjalan, pengguna menjalankan ulang tahapnya.
   - Di CLI, `travelcut run` keluar dengan kode 3 (bukan 1), karena tidak ada yang gagal.
7. **Anonimisasi**:
   - Nama dari kamus istilah dan brief digabung per nama (huruf kecil) dan ejaan lain ikut diganti.
   - Peran yang sama diberi nomor ("Anak 1", "Anak 2") agar jawaban bisa dikembalikan tanpa salah orang. Penggantian memakai batas kata (huruf UTF-8 dihitung sebagai huruf), nama terpanjang lebih dulu.
   - File di `manual/` dan `answers/` hanya berisi peran; nama asli dimasukkan kembali saat jawaban dipakai. Kunci JSON tidak diubah.
8. **Validasi config** (`validate_llm_config`) dijalankan saat memuat `config.yaml` dan saat menyimpan dari Pengaturan. Satu-satunya tugas gambar sekarang `vision_keyframe`, tercatat di `kImageTasks`. Frontend menyimpan salinan daftar itu (`imageTasks`) hanya untuk tanda di tabel; penolakannya tetap dari server. Selain itu, `LlmRouter` menolak permintaan bergambar ke premium apa pun isi config.
9. **`ManualTasks` pindah ke `services/llm/`**, karena dipakai oleh `ManualProvider` di lapisan layanan, bukan hanya oleh API.
10. **Paket prompt di HP**: menyalin ke clipboard butuh HTTPS atau localhost. Karena itu kartu selalu menampilkan isi paket agar bisa disalin manual saat browser menolak.
11. **Kriteria selesai** "Rencana edit dan metadata satu video dibuat lewat paket prompt yang ditempel ke Claude, tanpa API key":
    - Rencana edit diuji di test unit `PlanStage`: jawaban ditempel, satu putaran perbaikan, nama dikembalikan.
    - Metadata diuji di test integrasi `MetadataStage` setelah render nyata, tanpa satu pun panggilan HTTP.
    - Alurnya di web diuji di E2E (desktop + 375 px). Belum dicoba dengan chat Claude sungguhan pada footage sungguhan.

**2026-12-20 – Fase 13 (Audio, warna, dan brand).**

1. **Panel penempatan narasi sederhana.** Rancangan menyebut penempatan narasi di editor timeline, tetapi tidak ada fase yang membangun editor itu. Karena itu tab **Narasi & Warna** punya panel sendiri: pilih bagian dan posisi, atau tempat bawaan menurut jenis narasi (intro → sesudah hook, rekap biaya → bagian dengan kartu biaya, penutup → awal bagian terakhir). CLI juga bisa menempatkan di klip dan detik tertentu (`--klip --mulai`).
   - Narasi menjadi segmen `narasi` dengan `narration_id`. Gambarnya dipilih `pick_broll` dari scene tanpa obrolan yang belum dipakai.
   - `tidy_plan` dijalankan sesudahnya agar target bagian tetap terpenuhi. Jika rencana masih bermasalah, peringatannya dikembalikan dan penempatan tetap disimpan.
   - Penempatan yang gagal tidak mengubah rencana (posisi divalidasi lebih dulu).
   - `edit_plan.<format>.ai.json` tidak pernah disentuh.
2. **afftdn butuh lantai noise yang tepat.** Dengan nilai bawaan, afftdn hampir tidak meredam (SNR 7,6 → 8,1 dB pada audio uji). Karena itu ada satu langkah ukur lebih dulu dengan `astats` (`RMS_trough` per jendela 50 ms) untuk mendapat `nf`.
   - Lantai noise hanya dipercaya bila level keseluruhan ≥ 6 dB di atasnya. Tanpa jeda, misalnya pada nada terus-menerus, lantai = level suara dan afftdn akan menghapus suaranya sendiri; di situ dipakai −50 dB.
   - `tn=1` (pelacakan noise) tidak dipakai karena mematikan peredaman pada uji.
3. **Model RNNoise tidak dibundel.** `arnndn` memakai file `.rnnn` pertama (urut abjad) di `models/`. GUI menonaktifkan pilihan itu bila filenya tidak ada, dan panduan menunjuk ke `GregorR/rnnoise-models`.
4. **Level narasi** disamakan dengan median loudness obrolan dari paling banyak 4 klip yang paling banyak bicara (masing-masing maks. 60 detik). Hasilnya dibatasi −30..−12 LUFS, cadangannya −18 LUFS, dan nilainya disimpan di `narration.json`. Di render, suara klip di bawah narasi diturunkan 20 dB lalu digabung dengan `amix normalize=0`. Loudnorm akhir tetap −14 LUFS.
5. **Durasi WAV dibaca dari header RIFF.** `FFmpegRunner::probe` menolak file tanpa video, dan memanggil ffprobe lagi untuk file yang baru kita tulis sendiri tidak perlu.
6. **Rekaman asli disimpan** (`narration/<id>.raw.<ext>`) supaya filter bisa diganti tanpa kehilangan kualitas. Rekaman di bawah 0,5 detik, di atas 180 detik, atau tanpa suara ditolak, dan file mentahnya dihapus.
7. **Penyamaan warna** disimpan di `color_match.json` (schema baru):
   - Isinya rata-rata dan sebaran RGB per perangkat dari keyframe tajam; piksel yang terlalu gelap atau terang tidak dihitung.
   - Koreksinya gain/offset per kanal (dibatasi) lewat `lutrgb`, dipasang sebelum preset tema.
   - Hasil diukur ulang otomatis bila hash daftar keyframe berubah. Acuan pilihan pengguna (`reference_chosen`) dipertahankan.
   - Pratinjau sebelum/sesudah dibuat dengan LUT OpenCV yang sama; bedanya dengan `lutrgb` ffmpeg ≤ 3 level pada test.
8. **Logo, intro, outro:**
   - Logo diam muncul 2,5 detik di kanan atas pada awal bagian kedua (sesudah hook). Intro animasi (≤ 3 detik) dipusatkan di waktu yang sama.
   - Outro adalah input dengan `-stream_loop -1` untuk latar end screen dan lebih diutamakan daripada `end_screen.png`. Tanpa keduanya, latar end screen tetap footage yang diburamkan.
   - Logo tidak mengubah timeline. QC `hook.logo`: kuning bila logo ada di folder brand tetapi tidak di video, lebih dari `logo_max_s`, atau sebelum hook selesai.
9. **Perbaikan bug end screen (sejak Fase 6B):**
   - Gejala: ffmpeg 6.1 memotong audio diam-diam bila cabang `split` di-`trim` dengan `setpts` tertunda. Test baru menemukan video 11,5 detik dengan audio hanya 5 detik.
   - Perbaikan: kedua cabang kini berjalan dari frame 0; `gblur` dan `eq` diberi `enable='gte(t,at)'`.
   - Test regresi: render preview sekarang memeriksa panjang audio ≈ panjang video.
10. **Font dipilih dengan nama di `brand/fonts/`** (`fonts.title`, `fonts.body` di `style.yaml`): path relatif seperti `Nunito/Nunito-Black.ttf`, atau cukup nama filenya bila tidak ada yang kembar. Path di luar folder brand tidak diterima, karena lisensinya tidak bisa diperiksa.
    - Lisensi dikenali dari isi file: OFL, Apache 2.0, Ubuntu Font Licence, Bitstream Vera, MIT, atau CC0.
    - File lisensi bisa `<nama>.license.txt` untuk satu font, atau `OFL.txt` / `LICENSE*` di folder yang sama.
    - Lisensi diperiksa di empat tempat: saat unggah (font tanpa lisensi ditolak), saat menyimpan Pengaturan, saat render/thumbnail (diganti font bawaan + peringatan), dan di `doctor` (kuning).
11. **Media brand** dilayani di `/media/_brand/` dan hanya untuk `logo.png`, `end_screen.png`, `intro.*`, `outro.*` (tanpa subfolder). Font tidak dilayani.
12. **Thumbnail tidak dibuat ulang otomatis** saat brand berubah. Thumbnail adalah pilihan pengguna, jadi menimpanya diam-diam tidak diinginkan. QC `thumbnail.gaya` memberi tanda dan panduan menjelaskan cara membuat ulang. Sebaliknya, render dibuat ulang otomatis: kunci cache render memuat file brand, filter warna, dan cap waktu WAV narasi.
13. **Kriteria selesai** "Video dengan narasi dan footage dua kamera tampil seragam, memakai logo dan font channel":
    - Diuji di test integrasi render nyata dengan video sintetis dua "kamera" (warna berbeda), satu narasi, logo, dan font DejaVu berlisensi Bitstream Vera. Test memeriksa bahwa kamera kedua mendapat koreksi warna, pita suara narasi, logo di pojok, panjang audio = video, loudness akhir, dan `hook.logo` hijau. Hasil koreksi warnanya sendiri diukur di test terpisah (gambar uji lewat ffmpeg `lutrgb`).
    - Belum dicoba dengan rekaman mikrofon sungguhan di HP lewat mode LAN.
14. **Panjang audio dikunci setelah loudnorm** (`apad,atrim=duration=<panjang timeline>`). Dengan ffmpeg 6.1 (Ubuntu 24.04, dipakai CI) hasil loudnorm bisa berbeda 0,1 detik dari videonya, sehingga test render gagal di CI walaupun lulus dengan ffmpeg yang lebih baru.

**2026-12-24 – Dukungan macOS (tambahan di luar rancangan).** Target resmi tetap Linux dan Windows; macOS (Apple Silicon) didukung supaya program bisa dikembangkan dan dipakai di Mac.

1. **Fungsi waktu C++20** yang belum ada di libc++ Apple (`clock_cast`, `current_zone`) dibungkus di `core/TimeUtil`; Linux dan Windows tetap memakai jalur lama.
2. **Preset `macos-release`** dengan `ffmpeg-full` dari Homebrew, karena paket `ffmpeg` biasa tidak punya filter `subtitles`.
3. **Belum ada job macOS di CI**, jadi build macOS diuji manual.
4. **Font bawaan di macOS berupa path file** (Arial Bold milik sistem), karena ImageMagick dari Homebrew tidak mengenal nama font.
5. **ffmpeg 9 menulis `RMS through dB`** (sebelumnya `RMS trough dB`) di keluaran `astats`; `parse_noise_floor` menerima keduanya.

**2026-12-24 – Lompatan di klip yang sama dan ucapan palsu.** Ditemukan pada video sungguhan pertama.

1. **Lompatan (jump cut)** adalah dua segmen berurutan di satu bagian dari klip yang sama dengan jarak di bawah 10 detik. `join_jump_cuts` menggabungkannya sebelum `tidy_plan`, hanya untuk rencana yang baru dibuat AI; potongan buatan pengguna tidak diubah.
   - Tidak digabung bila bagian di antaranya dipakai di tempat lain atau bermasalah berat, teks lokasinya berbeda, atau hasilnya lebih dari 20 detik (batas merah ritme B-roll). Potongan 8–20 detik tanpa ucapan bisa mendapat tanda kuning; itu dianggap lebih baik daripada gambar yang melompat.
   - Di `validate_plan` hanya peringatan. Jika menjadi error, rencana lama dianggap tidak selesai dan AI ditanya lagi. Format 9:16 dikecualikan karena jump cut lazim di Shorts.
2. **Saringan halusinasi whisper** ditambah frasa "like, share, dan subscribe", "channel ini", dan "selamat menikmati", tetap dengan syarat waktu mustahil. Segmen yang seluruhnya keterangan suara (`*..*`, `[..]`, `(..)`) dibuang tanpa syarat waktu, karena bukan ucapan.
