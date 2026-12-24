# TravelCut

Editor video otomatis untuk channel YouTube liburan keluarga (pantai & pegunungan). Footage mentah
masuk, keluar video siap upload: video panjang, Shorts, subtitle, thumbnail, dan metadata. Semua
AI berjalan di komputer sendiri (whisper.cpp dan Ollama).

- Rancangan lengkap: [docs/DESIGN.md](docs/DESIGN.md)
- Panduan pengguna: [docs/panduan/](docs/panduan/), mulai dari
  [01-instalasi.md](docs/panduan/01-instalasi.md)
- Perubahan per versi: [CHANGELOG.md](CHANGELOG.md)

## Build singkat (Linux/WSL2)

```bash
export VCPKG_ROOT=~/vcpkg
cmake --preset linux-release
cmake --build --preset linux-release
ctest --preset linux-release
build/linux-release/src/travelcut doctor
```

Preset lain: `linux-debug` (ASan + UBSan), `linux-coverage` (gcov), `windows-release`.

Pasang hook pre-commit yang menolak footage, audio, model, dan file pribadi:

```bash
tools/install_git_hooks.sh
```
