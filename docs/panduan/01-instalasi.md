# 01 · Instalasi dan cek sistem

Panduan ini menjelaskan cara memasang TravelCut di Linux, Windows lewat WSL2, atau macOS (lihat
bagian *macOS* setelah Langkah 5), mengunduh
model AI, lalu memastikan semuanya siap dengan perintah `travelcut doctor`.

## Yang dibutuhkan

| Kebutuhan | Minimal | Disarankan |
| --- | --- | --- |
| Sistem | Ubuntu 22.04/24.04 atau Windows 10/11 dengan WSL2 | Ubuntu 24.04 |
| RAM | 8 GB | 16–32 GB |
| Ruang disk kosong | 20 GB | 200 GB atau lebih |
| GPU | Tidak wajib | NVIDIA dengan VRAM 8 GB atau lebih |

Tanpa GPU, TravelCut tetap jalan, hanya lebih lambat. Semua proses berjalan di komputer Anda
sendiri: footage keluarga tidak pernah dikirim ke internet.

## Langkah 1 · Pasang alat dasar

Buka terminal (di Windows: buka aplikasi **Ubuntu** dari menu Start), lalu jalankan:

```bash
sudo apt update
sudo apt install -y ffmpeg cmake build-essential g++-13 ninja-build pkg-config curl zip unzip tar git
```

## Langkah 2 · Pasang ImageMagick 7

Ubuntu baru menyediakan ImageMagick versi 6, padahal TravelCut butuh versi 7 (perintah `magick`).
Pasang versi resmi (AppImage dari halaman rilis ImageMagick di GitHub) tanpa perlu hak admin.
Buka https://github.com/ImageMagick/ImageMagick/releases/latest, salin alamat file
`ImageMagick-<versi>-x86_64.AppImage`, lalu:

```bash
mkdir -p ~/.local/bin ~/.local/opt
curl -fL -o /tmp/magick.AppImage <alamat-file-AppImage>
chmod +x /tmp/magick.AppImage
cd ~/.local/opt && /tmp/magick.AppImage --appimage-extract && mv squashfs-root imagemagick
ln -sf ~/.local/opt/imagemagick/AppRun ~/.local/bin/magick
magick -version
```

Baris pertama hasilnya harus berbunyi `Version: ImageMagick 7...`.

## Langkah 3 · Pasang Ollama dan model AI

Ollama menjalankan model AI di komputer Anda. TravelCut hanya menghubunginya lewat alamat
`ollama.url` di `config.yaml`, jadi Ollama boleh berjalan di Linux yang sama atau, jika
TravelCut berjalan di WSL, langsung di Windows.

**Linux biasa:** ikuti petunjuk di ollama.com, lalu:

```bash
ollama serve &          # biarkan berjalan
ollama pull qwen2.5:7b
ollama pull qwen2.5vl:7b
```

**WSL dengan Ollama di Windows (disarankan untuk WSL):**

1. Pasang aplikasi Ollama untuk Windows dari ollama.com. Ollama menyala otomatis di tray.
2. Di PowerShell: `ollama pull qwen2.5:7b` dan `ollama pull qwen2.5vl:3b`.
3. Supaya WSL bisa menjangkau Ollama di Windows lewat `127.0.0.1`, aktifkan jaringan *mirrored*
   (Windows 11 22H2 atau lebih baru). Tambahkan ke `C:\Users\<nama>\.wslconfig`:

   ```
   [wsl2]
   networkingMode=mirrored
   ```

   lalu jalankan `wsl --shutdown` di PowerShell dan buka WSL lagi. `ollama.url` bawaan
   (`http://127.0.0.1:11434`) langsung bisa dipakai.
4. Tanpa mode mirrored: di Windows, atur variabel lingkungan `OLLAMA_HOST=0.0.0.0`, mulai ulang
   Ollama, dan izinkan di firewall. Lalu isi `ollama.url` dengan alamat Windows yang terlihat
   dari WSL (`ip route show default | cut -d' ' -f3`), misalnya `http://172.29.16.1:11434`.

**Komputer tanpa GPU besar** (VRAM di bawah 12 GB, atau tanpa GPU NVIDIA): pakai model yang
lebih ringan. Buka `config.yaml` di folder data (lihat bagian *Folder data* di bawah) dan ubah:

```yaml
llm:
  fallback: "ollama:qwen2.5:7b"
  routing:
    vision_keyframe: "ollama:qwen2.5vl:3b"
```

lalu unduh `ollama pull qwen2.5vl:3b`.

## Langkah 4 · Unduh model whisper (pengubah suara jadi teks)

```bash
mkdir -p ~/.local/share/travelcut/models
curl -fL -o ~/.local/share/travelcut/models/ggml-large-v3-turbo-q5_0.bin \
  https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-large-v3-turbo-q5_0.bin
```

Ukurannya sekitar 550 MB. Jika koneksi terputus, jalankan ulang dengan tambahan `-C -` setelah
`curl` agar unduhan dilanjutkan.

## Langkah 5 · Build TravelCut

```bash
git clone https://github.com/microsoft/vcpkg ~/vcpkg && ~/vcpkg/bootstrap-vcpkg.sh -disableMetrics
echo 'export VCPKG_ROOT="$HOME/vcpkg"' >> ~/.bashrc && source ~/.bashrc

cd travelcut
cmake --preset linux-release
cmake --build --preset linux-release
```

Build pertama bisa lama karena library pendukung ikut dikompilasi. Program hasilnya ada di
`build/linux-release/src/travelcut`.

## macOS (Apple Silicon)

Dukungan macOS bersifat tambahan: whisper berjalan di CPU, dan render memakai
libx264. Langkah 1, 2, 4, dan 5 di atas diganti dengan perintah berikut (Homebrew dari brew.sh dan
Xcode Command Line Tools harus sudah ada: `xcode-select --install`).

```bash
brew install cmake ninja pkg-config autoconf automake libtool autoconf-archive nasm \
  imagemagick ffmpeg-full ollama
git clone https://github.com/microsoft/vcpkg ~/vcpkg && ~/vcpkg/bootstrap-vcpkg.sh -disableMetrics
echo 'export VCPKG_ROOT="$HOME/vcpkg"' >> ~/.zshrc
echo 'export PATH="/opt/homebrew/opt/ffmpeg-full/bin:$PATH"' >> ~/.zshrc
source ~/.zshrc

cd travelcut
cmake --preset macos-release
cmake --build --preset macos-release
ctest --preset macos-release

M="$HOME/Library/Application Support/TravelCut/models"
mkdir -p "$M"
curl -fL -o "$M/ggml-large-v3-turbo-q5_0.bin" \
  https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-large-v3-turbo-q5_0.bin
```

`ffmpeg-full` dibutuhkan karena paket `ffmpeg` biasa dari Homebrew tidak punya filter untuk
menempelkan subtitle ke video. Programnya ada di `build/macos-release/src/travelcut`; di Langkah 6,
ganti `linux-release` dengan `macos-release`.

## Langkah 6 · Cek sistem dengan `travelcut doctor`

```bash
build/linux-release/src/travelcut doctor
```

Saat pertama dijalankan, TravelCut membuat **folder data** dan menyalin pengaturan bawaan ke
sana. Lalu setiap kebutuhan dicek dan diberi warna:

| Tanda | Warna | Artinya |
| --- | --- | --- |
| ✔ | hijau | Siap |
| ! | kuning | Boleh lanjut, tapi ada yang kurang ideal (misalnya tanpa GPU: lebih lambat) |
| ✖ | merah | Harus diperbaiki sebelum memproses footage |

Di bawah setiap temuan kuning atau merah ada baris **→** yang menyebut apa yang harus dilakukan.
Contoh:

```
  ✖ ImageMagick 7      versi 6.9.12-98 (perlu versi 7)
      → Pasang ImageMagick 7 dan pastikan perintah "magick" bisa dijalankan. ...
```

Yang dicek:

| Baris | Apa yang dicek |
| --- | --- |
| Folder data | Folder data bisa ditulis |
| FFmpeg, ffprobe | Program pengolah video terpasang |
| ImageMagick 7 | Program grafis versi 7 terpasang |
| Ollama | Ollama sedang berjalan |
| Model Ollama | Semua model di `config.yaml` sudah diunduh |
| Model whisper | File model whisper ada di folder `models/` |
| GPU | GPU yang bisa dipakai (NVIDIA lewat CUDA, atau lewat Vulkan) |
| Encoder video | NVENC (GPU NVIDIA) atau libx264 (CPU) untuk render |
| VRAM untuk model | Model besar (14B) hanya disarankan dengan VRAM 12 GB ke atas |
| RAM | Total memori |
| Ruang disk | Ruang kosong di disk folder data |

Ulangi `travelcut doctor` setelah memperbaiki sesuatu, sampai tidak ada yang merah. Tambahkan
`--json` jika ingin hasilnya dalam format JSON.

## Folder data

Semua data Anda (pengaturan, model, musik, proyek) disimpan di **folder data**, terpisah dari
kode program:

| Sistem | Lokasi bawaan |
| --- | --- |
| Linux / WSL | `~/.local/share/travelcut` |
| Windows | `%APPDATA%\TravelCut` |
| macOS | `~/Library/Application Support/TravelCut` |

Isinya:

| Folder/file | Isi |
| --- | --- |
| `config.yaml` | Pengaturan program (alat, Ollama, model AI, render) |
| `style.yaml` | Gaya channel (warna, font, gaya bahasa) |
| `data/` | Kamus istilah, lokasi favorit, riwayat |
| `models/` | Model whisper |
| `music/`, `brand/` | Musik dan aset channel |
| `logs/` | Catatan program |
| `work/` | Hasil kerja tiap proyek |

Ingin memakai disk lain? Tambahkan `--data-dir <folder>` di setiap perintah, atau atur variabel
`TRAVELCUT_DATA_DIR`. Pengaturan yang tidak Anda tulis di `config.yaml` otomatis memakai nilai
bawaan, jadi cukup tulis yang ingin diubah. TravelCut tidak pernah menimpa file pengaturan Anda.

## Paket diagnosis

Jika ada masalah dan Anda ingin meminta bantuan, buat paket diagnosis:

```bash
travelcut diagnose --out ~/diagnosis-travelcut.zip
travelcut diagnose nama-proyek --out ~/diagnosis-travelcut.zip   # sertakan log satu proyek
```

Paketnya berisi log, pengaturan, dan hasil `doctor`. **Tidak** berisi footage, audio, musik,
transkrip, kamus istilah, atau lokasi. Path folder rumah diganti `~`, nama anggota keluarga
diganti perannya, dan alamat e-mail disensor. Tetap periksa isinya sebelum mengirim ke orang lain.

## Pilihan umum

| Opsi | Fungsi |
| --- | --- |
| `--help` | Bantuan untuk program atau satu perintah, misalnya `travelcut doctor --help` |
| `-v`, `--verbose` | Tampilkan detail proses, termasuk setiap perintah eksternal yang dijalankan |
| `--data-dir <folder>` | Pakai folder data lain |
| `--version` | Tampilkan versi program |

## Masalah yang sering terjadi

| Gejala | Penyebab dan solusi |
| --- | --- |
| `Ollama: tidak berjalan` | Jalankan `ollama serve`, atau buka aplikasi Ollama (di Windows: cek ikon di tray). Dari WSL, pastikan mode mirrored aktif atau `ollama.url` berisi alamat Windows |
| `RAM` kuning di WSL | WSL hanya memakai sebagian RAM Windows. Buat file `C:\Users\<nama>\.wslconfig` berisi `[wsl2]` dan `memory=10GB`, lalu jalankan `wsl --shutdown` di Windows |
| `GPU ... Direct3D12 (eksperimental)` | GPU AMD/Intel di WSL belum didukung penuh; anggap semuanya berjalan di CPU |
| `config.yaml tidak sesuai format` | Ada salah ketik di `config.yaml`. Pesan error menyebut bagian yang salah, misalnya `/server/port` |
| Unduhan model terputus | Jalankan ulang perintah unduhnya; tambahkan `-C -` pada `curl` agar melanjutkan |
