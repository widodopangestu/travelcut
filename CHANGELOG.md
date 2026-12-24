# Changelog

Format mengikuti [Keep a Changelog](https://keepachangelog.com/id-ID/1.1.0/); versi mengikuti
semantic versioning.

## [Unreleased]

### Fase 4 – Perencanaan edit
- Tahap **plan** (map-reduce): ringkasan per klip (`prompts/summarize_clip.md`,
  `clip_summaries.json`, bisa dilanjutkan), lalu rencana cerita (`prompts/plan_story.md`) dengan
  gaya vlog keluarga yang hangat dari `style.yaml`.
- Validator rencana edit: total ±15% dari target, porsi bagian ±20%, segmen ≥ 1,5 detik, tidak
  memotong kalimat, di dalam durasi klip, footage tidak dipakai dua kali, bagian wajib terisi dan
  berurutan, bagian terakhir ≥ 20 detik untuk end screen, teks lokasi hanya dari kamus istilah,
  peringatan untuk footage bermasalah berat.
- Perapian otomatis (titik potong ke batas kalimat, durasi bagian) dan maksimal 3 putaran
  perbaikan ke LLM; rencana valid pertama disimpan sebagai `edit_plan.<format>.ai.json` dan
  tidak pernah ditimpa.
- Format video `data/formats/panduan_keluarga.yaml` dengan bagian opsional; target durasi
  menyesuaikan jumlah footage yang layak pakai.
- Perintah `travelcut plan-edit <proyek> [--cek]`: buka rencana di `$EDITOR`, lalu periksa.
- Pengaturan `ollama.num_ctx` (panjang konteks model, bawaan 12288).
- Daftar masalah validasi kini tampil di layar saat tahap gagal.
- Panduan `docs/panduan/04-rencana-edit.md`.

### Fase 3 – Analisis & kualitas
- Tahap **analyze** (`travelcut run`):
  - deteksi scene dengan OpenCV (scene panjang dibagi per ±30 detik);
  - cek kualitas per scene: goyang, blur, terlalu gelap/terang, suara angin, ombak/air terjun
    keras (jenis baru `bising`), audio pecah, klip terlalu pendek, dan rekaman vertikal, lengkap
    dengan tingkat (ringan/berat) dan saran perbaikan;
  - 1–3 keyframe per scene (768 px JPEG) dari momen paling tajam;
  - deskripsi, kategori shot, dan skor (keindahan, keluarga, momen) dari model vision Ollama;
    keyframe blur tidak pernah dikirim ke AI;
  - `scenes.json` disimpan setelah tiap klip dan tiap deskripsi; hasil cek kualitas tetap
    tersimpan walaupun Ollama tidak bisa dihubungi.
- `OllamaClient` (structured output lewat `format`) dan `OllamaProvider` di balik
  `ILlmProvider`; validasi JSON schema + maksimal 3 percobaan dengan penjelasan kesalahan;
  pemilihan model per tugas dari `llm.routing`.
- Prompt pertama `prompts/describe_keyframe.md` (versi 1) beserta schema jawabannya; prompt
  memakai front matter berversi dan di-embed ke binary.
- Perbaikan: `travelcut run --from <tahap>` kini benar-benar mengulang tahap itu dari awal
  (sebelumnya transkripsi melanjutkan hasil lama); pesan "dilewati" membedakan tahap yang sudah
  selesai dan tahap sebelum `--from`.
- Perbaikan: golden file test dikunci ke akhir baris LF (job Windows gagal karena CRLF).
- CI: job Windows hanya berjalan setelah merge ke `main` atau dijalankan manual, untuk menghemat
  menit GitHub Actions.
- CI: pemicu `push` hanya untuk `main`; cabang fase diuji lewat pull request (sebelumnya CI
  berjalan dua kali per push).
- Panduan `docs/panduan/03-analisis.md`; panduan instalasi diperbarui untuk Ollama di Windows
  (WSL mode mirrored) dan alamat unduhan ImageMagick 7 yang baru.

### Fase 2 – Ingest & transkripsi
- Perintah `travelcut new` (buat proyek dari folder footage), `travelcut run` (pipeline dengan
  progress, Ctrl+C berhenti aman dan bisa dilanjutkan, `--from`/`--to`), dan `travelcut clock`
  (selisih jam per kamera lewat `--set` atau `--match` satu momen di dua kamera).
- Tahap **ingest**:
  - membaca metadata dengan ffprobe: rotasi HP, waktu rekam beserta zona waktunya, nama
    kamera, GPS, dan klip tanpa audio; membaca .MOV/.MP4/.MTS/.M2TS;
  - mengurutkan klip secara kronologis setelah koreksi jam kamera;
  - cek ruang disk dengan perkiraan kebutuhan sebelum mulai;
  - proxy 540p H.264 faststart tanpa metadata GPS;
  - file rusak dilewati dan dilaporkan; folder footage tidak pernah ditulis.
- Tahap **transcribe**:
  - whisper.cpp (vcpkg `whisper-cpp`, fitur `vulkan`/`cuda` untuk varian rilis) dengan
    bahasa Indonesia dan timestamp per kata;
  - VAD berbasis energi untuk melewati hening;
  - kamus istilah `data/glossary.yaml` sebagai initial prompt dan untuk koreksi otomatis;
  - `transcript.json` dan SRT per klip; bisa dilanjutkan per klip.
- `FFmpegRunner` dengan progress dari `-progress pipe:1`; process runner kini mendukung
  pembacaan per baris dan pembatalan.
- Test: fixture ffprobe fiktif, golden file argumen ffmpeg, VAD, SRT, kamus istilah,
  integrasi dengan video sintetis (rotasi, tanpa audio, .MTS, folder read-only), CLI ujung ke
  ujung, dan test `slow` dengan model whisper sungguhan.
- Panduan `docs/panduan/02-ingest.md`.

### Fase 1 – Fondasi
- Sistem build: CMake + vcpkg (manifest mode) dengan preset `linux-release`, `linux-debug`
  (ASan + UBSan), `linux-coverage`, dan `windows-release`; `.clang-format` dan `.clang-tidy`.
- Library `travelcut_core`:
  - model data untuk semua file `work/<proyek>/` (project, brief, shotlist, clips, transcript,
    scenes, gap_report, edit_plan, music, youtube, quality_report, backup, worklog, costs,
    kids_rating, jobs) dengan `schema_version`, JSON schema, dan migrasi otomatis + backup;
  - modul Paths (folder data per OS, `--data-dir`, `TRAVELCUT_DATA_DIR`, salin `defaults/` tanpa
    menimpa);
  - Config loader `config.yaml`/`style.yaml` (nilai bawaan + validasi schema);
  - interface `IStage`, `StageRunner` (lewati tahap selesai, `--from`/`--to`, pembatalan,
    durasi tahap ke `worklog.json`) dan `ILlmProvider`;
  - log global dan log per proyek; penulisan file atomik.
- Perintah `travelcut doctor` (FFmpeg, ImageMagick 7, Ollama + model, model whisper, GPU/NVENC,
  VRAM, RAM, disk) dan `travelcut diagnose` (paket diagnosis tanpa data pribadi).
- Bantuan CLI berbahasa Indonesia.
- Pemeriksa file terlarang (`tools/check_forbidden_files.sh`, hook pre-commit opsional) dan
  workflow CI.
- Panduan pengguna `docs/panduan/01-instalasi.md`.
