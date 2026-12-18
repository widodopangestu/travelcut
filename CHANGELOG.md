# Changelog

Format mengikuti [Keep a Changelog](https://keepachangelog.com/id-ID/1.1.0/); versi mengikuti
semantic versioning.

## [Unreleased]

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
