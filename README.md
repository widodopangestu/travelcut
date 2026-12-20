# TravelCut

Editor video otomatis untuk channel YouTube liburan keluarga (pantai & pegunungan). Footage mentah
masuk, keluar video siap upload: video panjang, subtitle, 3 pilihan thumbnail, judul, deskripsi
dengan chapter, dan tag. Semua AI berjalan di komputer sendiri (whisper.cpp dan Ollama); footage
keluarga tidak pernah dikirim ke internet.

- Rancangan lengkap: [docs/DESIGN.md](docs/DESIGN.md)
- Panduan pengguna langkah demi langkah: [docs/panduan/](docs/panduan/)
- Perubahan per versi: [CHANGELOG.md](CHANGELOG.md)

## Kebutuhan

| Kebutuhan | Minimal | Disarankan |
| --- | --- | --- |
| Sistem | Ubuntu 22.04/24.04, atau Windows 10/11 (lewat WSL2 atau build Windows) | Ubuntu 24.04 / WSL2 |
| RAM | 8 GB | 16–32 GB |
| Disk kosong | 20 GB | 200 GB (SSD) |
| GPU | tidak wajib | NVIDIA dengan VRAM ≥ 8 GB (NVENC untuk render, CUDA/Vulkan untuk whisper) |
| Alat luar | FFmpeg + ffprobe, ImageMagick 7 (`magick`), Ollama | |

Tanpa GPU semuanya tetap jalan, hanya lebih lambat.

## Instalasi di Linux atau WSL2

Di Windows, buka aplikasi **Ubuntu** (WSL2) dan ikuti langkah Linux ini. Panduan rinci beserta
penjelasan setiap langkah ada di [01-instalasi.md](docs/panduan/01-instalasi.md).

```bash
# 1. Alat dasar
sudo apt update
sudo apt install -y ffmpeg cmake build-essential g++-13 ninja-build pkg-config curl zip unzip tar git

# 2. ImageMagick 7 (Ubuntu baru menyediakan versi 6): ambil AppImage dari
#    https://github.com/ImageMagick/ImageMagick/releases/latest
mkdir -p ~/.local/bin ~/.local/opt
curl -fL -o /tmp/magick.AppImage <alamat-file-AppImage>
chmod +x /tmp/magick.AppImage
cd ~/.local/opt && /tmp/magick.AppImage --appimage-extract && mv squashfs-root imagemagick && cd -
ln -sf ~/.local/opt/imagemagick/AppRun ~/.local/bin/magick

# 3. vcpkg (pengelola library C++)
git clone https://github.com/microsoft/vcpkg ~/vcpkg && ~/vcpkg/bootstrap-vcpkg.sh -disableMetrics
echo 'export VCPKG_ROOT="$HOME/vcpkg"' >> ~/.bashrc && source ~/.bashrc

# 4. Build dan test
git clone <url-repo> travelcut && cd travelcut
cmake --preset linux-release
cmake --build --preset linux-release
ctest --preset linux-release
build/linux-release/src/travelcut doctor
```

Build pertama lama karena semua library ikut dikompilasi. Program hasilnya ada di
`build/linux-release/src/travelcut`. Salin atau buat tautan ke `~/.local/bin/travelcut` supaya
bisa dipanggil dari mana saja.

Preset lain: `linux-debug` (ASan + UBSan), `linux-coverage` (gcov), `windows-release`.

## Instalasi di Windows (tanpa WSL)

1. Pasang Visual Studio 2022 (workload *Desktop development with C++*), CMake, Git, dan Ninja.
2. Pasang FFmpeg (misalnya `winget install Gyan.FFmpeg`) dan ImageMagick 7
   (`winget install ImageMagick.ImageMagick`), lalu pastikan `ffmpeg`, `ffprobe`, dan `magick`
   bisa dijalankan dari PowerShell. Jika tidak ada di PATH, isi path lengkapnya di bagian `tools`
   pada `config.yaml`.
3. Pasang vcpkg: `git clone https://github.com/microsoft/vcpkg C:\vcpkg`, lalu
   `C:\vcpkg\bootstrap-vcpkg.bat -disableMetrics` dan atur variabel `VCPKG_ROOT=C:\vcpkg`.
4. Dari *Developer PowerShell for VS 2022* di folder repo:

   ```powershell
   cmake --preset windows-release
   cmake --build --preset windows-release
   .\build\windows-release\src\travelcut.exe doctor
   ```

Folder data di Windows: `%APPDATA%\TravelCut`. Paket installer Windows dan AppImage Linux
menyusul di fase paket instal.

## Build dengan GPU (whisper.cpp)

Build bawaan menjalankan whisper di CPU. Untuk GPU, pilih fitur vcpkg saat konfigurasi
(hapus folder `build/linux-release` lebih dulu jika sudah pernah dikonfigurasi):

```bash
# NVIDIA dengan CUDA (pasang dulu CUDA Toolkit 12 dari developer.nvidia.com; di WSL pakai paket
# "WSL-Ubuntu", JANGAN pasang driver NVIDIA di dalam WSL)
cmake --preset linux-release -DVCPKG_MANIFEST_FEATURES="tests;cuda"

# GPU apa saja (NVIDIA/AMD/Intel) lewat Vulkan: pasang dulu libvulkan-dev dan glslc
cmake --preset linux-release -DVCPKG_MANIFEST_FEATURES="tests;vulkan"

cmake --build --preset linux-release
```

Di Windows sama: `cmake --preset windows-release -DVCPKG_MANIFEST_FEATURES="tests;cuda"`.
`travelcut doctor` menampilkan GPU yang terdeteksi, VRAM bebas, dan apakah NVENC bisa dipakai
untuk render.

## Unduh model

**Whisper** (suara → teks, ±550 MB):

```bash
mkdir -p ~/.local/share/travelcut/models
curl -fL -o ~/.local/share/travelcut/models/ggml-large-v3-turbo-q5_0.bin \
  https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-large-v3-turbo-q5_0.bin
```

Di Windows simpan file yang sama ke `%APPDATA%\TravelCut\models\`.

**Ollama** (model bahasa dan model penglihatan): pasang dari ollama.com, lalu

```bash
ollama pull qwen2.5:7b      # teks: ringkasan, rencana edit, judul, thumbnail
ollama pull qwen2.5vl:7b    # gambar: deskripsi dan skor scene (VRAM < 12 GB: qwen2.5vl:3b)
```

**Deteksi orang untuk Shorts** (opsional, ±30 MB): tanpa model ini, crop 9:16 selalu di tengah.
Cara mengunduh `ssd_mobilenet_v1_coco_2017_11_17.pb` dan `.pbtxt` ke folder `models` ada di
[09-format-tema.md](docs/panduan/09-format-tema.md#crop-916-yang-mengikuti-orang).

Jika TravelCut berjalan di WSL dan Ollama di Windows, aktifkan jaringan *mirrored* di
`%USERPROFILE%\.wslconfig` atau isi `ollama.url` dengan alamat Windows; caranya ada di
[01-instalasi.md](docs/panduan/01-instalasi.md#langkah-3--pasang-ollama-dan-model-ai). Model yang
dipakai diatur di `config.yaml` (`llm.fallback` dan `llm.routing`). Jalankan
`travelcut doctor` sampai tidak ada baris merah.

## Alur kerja lengkap

```bash
# 1. Buat proyek dari folder footage (folder footage hanya dibaca, tidak pernah diubah)
travelcut new pantai-juli --input /media/kartu-sd/DCIM --tema pantai --nama "Pantai Juli" \
  --tambahan shorts                    # opsional: 3 Shorts 9:16 dari footage yang sama

#    Sebelum berangkat: shot list dari brief trip, dicentang di HP (mode Di Lokasi, juga offline)
travelcut shotlist --contoh-brief > brief.yaml # ubah isinya
travelcut shotlist pantai-juli --brief brief.yaml
#    Tiap malam selama trip: salin footage, analisis, lalu laporan kekurangan dan saran untuk besok
travelcut run pantai-juli --to analyze && travelcut gaps pantai-juli

# 2. Malam itu juga: backup footage ke 2 tempat (dicek dengan SHA-256)
travelcut backup pantai-juli --to /media/hdd-eksternal
travelcut backup pantai-juli --to /mnt/nas/travelcut

#    Siapkan lagu bebas royalti: taruh di <DATA>/music/inbox/, lalu lengkapi lisensinya
travelcut music import && travelcut music list
travelcut music license ombak-pagi --sumber pixabay --lisensi "Pixabay Content License" \
  --url https://contoh.example/ombak-pagi --bukti bukti.png --kredit "Ombak Pagi oleh Artis Contoh"

# 3. Proses semua tahap: ingest → transkripsi → analisis → rencana edit → musik → render
#    → thumbnail → metadata → check. Bisa dihentikan dan dilanjutkan kapan saja.
travelcut run pantai-juli
#    Rencana edit, teks thumbnail, dan judul dikerjakan Claude lewat mode tempel manual (tanpa
#    API key): pipeline berhenti (kode keluar 3), salin paket prompt ke chat Claude, simpan
#    jawabannya, lalu lanjutkan. Nama keluarga diganti perannya sebelum dikirim.
travelcut answer pantai-juli story_plan-panduan_keluarga --prompt   # tempel ke claude.ai
travelcut answer pantai-juli story_plan-panduan_keluarga jawaban.txt
travelcut run pantai-juli
travelcut clock pantai-juli            # bila jam kamera berbeda (lihat 02-ingest.md)

# 4. Periksa dan perbaiki rencana edit, lalu tonton preview cepat
travelcut plan-edit pantai-juli
#    Opsional: narasi sendiri, warna antar kamera, dan font/logo channel (lihat 13-audio-warna-brand.md)
travelcut narration import pantai-juli sambutan.m4a --tempat intro && travelcut narration place pantai-juli intro-1
travelcut color pantai-juli
travelcut brand font Nunito-Black.ttf --lisensi OFL.txt
travelcut render pantai-juli --preview

# 5. Render akhir 1080p, lalu thumbnail, judul, deskripsi, chapter, dan pemeriksa kualitas
travelcut run pantai-juli
#    hasil: work/pantai-juli/output/*.mp4, *.srt, *.thumb-1..3.jpg dan work/pantai-juli/youtube.txt
travelcut check pantai-juli                    # laporan hijau/kuning/merah
travelcut check pantai-juli --format shorts-1  # tiap Short diperiksa sendiri
travelcut status pantai-juli siap_upload       # hanya jika tidak ada temuan merah
travelcut status pantai-juli terjadwal --tanggal 2026-07-18
travelcut calendar                             # bank video, slot tayang, pengingat lembut

# 6. Setelah upload
travelcut worklog pantai-juli publikasi 30     # kerja di luar TravelCut (di web tercatat otomatis)
travelcut status pantai-juli tayang
travelcut clean pantai-juli                    # hapus file sementara dan proxy
travelcut archive pantai-juli                  # pindahkan proyek lama ke arsip

# Tiap 3 bulan: evaluasi bersama keluarga (masih menyenangkan?)
travelcut review --seru ya --pertahankan "trip santai" --ubah "kamera 1 jam per hari"
```

### Lewat browser dan HP

```bash
travelcut-server            # http://localhost:8080 (hanya komputer ini)
travelcut-server --lan      # HTTPS + token, dibuka dari HP di Wi-Fi yang sama (pindai QR-nya)
```

Buka alamatnya di browser. Saat pertama kali, tur singkat memeriksa sistem, menunjukkan folder
musik, dan membuat proyek contoh dari klip fiktif agar Anda bisa mencoba pipeline tanpa footage
sendiri. Dari browser Anda bisa membuat proyek, menjalankan dan memantau tiap tahap (dengan
perkiraan sisa waktu dan tombol batal), melihat klip, scene, dan transkrip, membuat shot list
(Rencana Rekam), mencentangnya di HP tanpa sinyal (mode Di Lokasi, bisa dipasang sebagai aplikasi),
mengevaluasi footage tiap malam, mengelola Bank Musik (impor lagu, lisensi, stok per mood), menempel jawaban
Claude untuk tugas premium, serta mengubah pengaturan. Tombol **?** di tiap halaman membuka panduannya. Pekerjaan berjalan satu per satu dan
dilanjutkan otomatis jika server dimulai ulang. Lihat [07b-gui.md](docs/panduan/07b-gui.md);
contoh `curl` dan cara memasang sertifikat di HP ada di [07a-server.md](docs/panduan/07a-server.md);
daftar endpoint di [docs/openapi.yaml](docs/openapi.yaml).

`travelcut <perintah> --help` menampilkan bantuan berbahasa Indonesia untuk setiap perintah.
Panduan per tahap:

| Panduan | Isi |
| --- | --- |
| [01-instalasi.md](docs/panduan/01-instalasi.md) | Instalasi, `doctor`, folder data, paket diagnosis |
| [02-ingest.md](docs/panduan/02-ingest.md) | Proyek baru, ingest, jam kamera, transkripsi |
| [03-analisis.md](docs/panduan/03-analisis.md) | Scene, keyframe, kualitas footage |
| [04-rencana-edit.md](docs/panduan/04-rencana-edit.md) | Rencana edit dan `plan-edit` |
| [05-musik-render.md](docs/panduan/05-musik-render.md) | Pemilihan lagu, render, subtitle |
| [06-thumbnail-metadata.md](docs/panduan/06-thumbnail-metadata.md) | Thumbnail, judul, chapter, backup, jam kerja, bersih-bersih |
| [06b-pemeriksa-kualitas.md](docs/panduan/06b-pemeriksa-kualitas.md) | Laporan kualitas, standar video, end screen, status siap upload |
| [07a-server.md](docs/panduan/07a-server.md) | Server web, membuka dari HP, mode LAN, token, contoh `curl` |
| [07b-gui.md](docs/panduan/07b-gui.md) | Tur pertama, Dashboard, Pipeline, Klip & Scene, Pengaturan |
| [07b-glosarium.md](docs/panduan/07b-glosarium.md) | Arti istilah (proxy, LUFS, B-roll, …) |
| [08-saran-footage.md](docs/panduan/08-saran-footage.md) | Brief trip, shot list, memasang aplikasi di HP, mode Di Lokasi, evaluasi malam hari |
| [09-format-tema.md](docs/panduan/09-format-tema.md) | Format video, Shorts, tema pantai/pegunungan, biaya, nilai anak, perpustakaan lokasi |
| [10-kalender.md](docs/panduan/10-kalender.md) | Kalender konten, papan status, jam kerja, evaluasi 3 bulanan |
| [11-bank-musik.md](docs/panduan/11-bank-musik.md) | Mengimpor lagu, mengisi lisensi, stok per mood, saran lagu yang perlu dicari |
| [12-pembagian-llm.md](docs/panduan/12-pembagian-llm.md) | Model lokal vs Claude, langkah demi langkah mode tempel manual, nama keluarga disamarkan |
| [13-audio-warna-brand.md](docs/panduan/13-audio-warna-brand.md) | Merekam narasi, peredam noise, penyamaan warna antar kamera, logo/intro/outro, memilih font OFL |

## Untuk pengembang

Pasang hook pre-commit yang menolak footage, audio, model, dan file pribadi:

```bash
tools/install_git_hooks.sh
```

Frontend (`web/`, React + Vite + TypeScript + Tailwind + TanStack Query):

```bash
cmake --build --preset linux-release --target web   # npm ci + npm run build -> web/dist
travelcut-server --web-dir web/dist                  # atau -DEMBED_WEB=ON untuk menanamnya

cd web
npm run dev        # http://localhost:5173, proxy /api dan /ws ke travelcut-server :8080
npm run gen:api    # perbarui src/api/schema.d.ts setelah mengubah docs/openapi.yaml
npm run lint && npm run typecheck && npm run coverage   # Vitest, cakupan minimal 70%
npx playwright install chromium && npx playwright test # E2E desktop dan HP 375 px
```

E2E menjalankan `build/linux-release/src/travelcut-server` sendiri dengan folder data sementara
(ubah dengan `TRAVELCUT_SERVER_BIN`); butuh ffmpeg, tetapi tidak butuh GPU, internet, atau Ollama.

Repo hanya berisi kode, `defaults/`, `prompts/`, `docs/`, dan data contoh fiktif. Data pengguna
ada di folder data (`~/.local/share/travelcut` atau `%APPDATA%\TravelCut`). Aturan kode, test, dan
cabang per fase ada di [CLAUDE.md](CLAUDE.md).
