# Changelog

Format mengikuti [Keep a Changelog](https://keepachangelog.com/id-ID/1.1.0/); versi mengikuti
semantic versioning.

## [Unreleased]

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
