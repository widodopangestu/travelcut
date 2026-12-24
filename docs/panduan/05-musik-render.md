# 05 · Musik & render

Dua tahap terakhir dalam `travelcut run`:

- **music** memilih lagu untuk tiap bagian cerita.
- **render** membuat video jadi dari rencana edit (lihat [04-rencana-edit.md](04-rencana-edit.md)).

## Menjalankan

Cek dulu dengan preview kecil (640×360, jauh lebih cepat):

```bash
travelcut render pantai-juli --preview
```

Kalau preview sudah bagus, render versi akhir (1920×1080, 30 fps):

```bash
travelcut render pantai-juli
```

`travelcut run pantai-juli` juga berakhir dengan render versi akhir. Tahap yang belum selesai
(misalnya rencana edit) dijalankan lebih dulu.

Pilihan lain:

| Pilihan | Fungsi |
| --- | --- |
| `--preview` | Render cepat 640×360 untuk dicek dulu |
| `--subtitle` | Bakar subtitle ke dalam gambar video. Tanpa pilihan ini subtitle hanya disimpan sebagai file `.srt` |
| `--format <nama>` | Render rencana edit format lain (format tambahan menyusul di Fase 9) |

Hasilnya ada di `work/<proyek>/output/`:

| File | Isi |
| --- | --- |
| `<proyek>.<format>.mp4` | Video jadi, siap upload |
| `<proyek>.<format>.preview.mp4` | Video preview |
| `<proyek>.<format>.srt` | Subtitle dari ucapan di video. Upload ke YouTube sebagai subtitle |

Proses render bisa dihentikan dengan Ctrl+C. Jalankan perintah yang sama lagi untuk melanjutkan:
potongan yang sudah selesai tidak dibuat ulang.

## Menyiapkan lagu

Lagu disimpan di folder data TravelCut:

1. Taruh file lagu (`.mp3`, `.m4a`, `.wav`, `.ogg`) di `music/library/`.
2. Catat lagunya di `music/music_library.json`. Contoh dengan data fiktif:

```json
{
  "schema_version": 1,
  "tracks": [
    {
      "id": "ombak-pagi",
      "file": "ombak-pagi.mp3",
      "title": "Ombak Pagi",
      "artist": "Artis Contoh",
      "moods": ["pantai_ceria", "tropis_santai"],
      "duration_s": 0,
      "source": "YouTube Audio Library",
      "license": "Bebas dipakai di YouTube",
      "credit": "Ombak Pagi oleh Artis Contoh"
    }
  ]
}
```

- `id`: nama pendek tanpa spasi.
- `moods`: pilih dari daftar mood di format video. Untuk panduan keluarga: `pantai_ceria`,
  `tropis_santai`, `gunung_tenang`, `petualangan_hutan`, `hangat_keluarga`, `santai`.
- `duration_s`: boleh `0`, nanti diukur otomatis.
- `license` dan `credit`: isi dari halaman unduhan lagu. Kredit dipakai di deskripsi video
  (Fase 6). Lagu tanpa lisensi masih boleh dipakai di fase ini, tetapi muncul peringatan.
  Mulai Fase 11 (Bank Musik), lagu tanpa lisensi tidak bisa dipakai.

Sumber lagu bebas royalti yang aman: YouTube Audio Library, Pixabay Music, dan Free Music
Archive (cek jenis lisensi tiap lagu). Siapkan sekitar 15–20 lagu dengan mood berbeda.

## Cara lagu dipilih

- Mood lagu harus sama dengan mood bagian di rencana edit (`music_mood`).
- Lagu yang cukup panjang untuk bagian itu didahulukan. Lagu yang lebih pendek diulang.
- Lagu yang dipakai di 5 proyek terakhir dihindari supaya video tidak terdengar sama.
  Riwayatnya ada di `data/music_history.json`.
- Kalau dua bagian berurutan punya mood sama, lagu yang sama diteruskan tanpa jeda.
- Saat ada yang bicara, volume musik otomatis turun (ducking).

Hasil pilihan disimpan di `work/<proyek>/music.json`. Untuk mengganti lagu, ubah `track_id` di
file itu. Lagu dipilih ulang otomatis setiap rencana edit berubah. Kalau belum ada lagu sama
sekali, video tetap dirender **tanpa musik**, dengan peringatan.

## Yang dikerjakan saat render

1. Setiap segmen dipotong dan disamakan ke 1920×1080, 30 fps.
   - Klip vertikal dari HP dan klip dengan rasio lain diberi latar belakang blur dari klip itu
     sendiri.
   - Warna disesuaikan tema: `pantai_cerah` untuk pantai, `gunung_sejuk` untuk pegunungan.
   - Teks lokasi (`location_text` di rencana edit) tampil di kiri bawah selama 4 detik, sesuai
     `location_text.duration_s` di `style.yaml`. Font diatur di `style.yaml` (`fonts.body`);
     bawaannya DejaVu Sans Bold (Linux) atau Arial Bold (Windows).
2. Antarbagian cerita diberi transisi fade 0,5 detik (`render.transition_s` di `config.yaml`).
   Segmen di dalam satu bagian disambung langsung.
3. Musik dicampur dan otomatis turun saat ada yang bicara.
4. Kekerasan suara disamakan ke **−14 LUFS** (standar YouTube) dalam dua kali proses.
5. **Semua metadata dihapus** dari file hasil, termasuk lokasi GPS, nama kamera, dan tanggal
   rekam, supaya lokasi rumah atau keluarga tidak bocor.

Sebelum mulai, TravelCut mengecek ruang disk (sekitar 9 MB per detik video untuk render akhir,
1,5 MB per detik untuk preview) dan meminta Ollama melepas model AI dari memori supaya GPU dan
RAM bebas untuk render.

## Kartu grafis (GPU)

- `render.encoder: auto` di `config.yaml`: memakai NVENC (GPU NVIDIA) jika bisa, selain itu
  CPU (libx264). Hasilnya sama; dengan CPU render hanya lebih lama.
- `travelcut doctor` menampilkan GPU, VRAM total, dan VRAM yang sedang bebas.
- Tugas berat (transkripsi dan render) dijalankan satu per satu.

## Masalah yang sering terjadi

| Pesan | Artinya dan solusinya |
| --- | --- |
| `Ruang disk tidak cukup untuk render` | Kosongkan disk, atau pindahkan folder data ke disk lain dengan `--data-dir`. Coba `--preview` dulu karena butuh jauh lebih sedikit ruang |
| `Rencana edit belum valid` | Perbaiki dengan `travelcut plan-edit <proyek>` |
| `Belum ada lagu di music/music_library.json` | Video tetap jadi tanpa musik. Tambahkan lagu (lihat Menyiapkan lagu) lalu render lagi |
| `Tidak ada lagu dengan mood "..."` | Tambahkan lagu dengan mood itu, atau ubah `music_mood` di rencana edit |
| `Lagu "..." belum punya data lisensi` | Isi `license` dan `credit` di `music_library.json` |
| `Teks lokasi tidak bisa dibuat dengan ImageMagick` | Video jadi tanpa teks lokasi. Pasang ImageMagick 7 (lihat [01-instalasi.md](01-instalasi.md)) lalu cek dengan `travelcut doctor` |
| `NVENC diminta ... tetapi tidak bisa dipakai` | Ubah `render.encoder` ke `auto` di `config.yaml` |
| `ffmpeg gagal saat ...` | Jalankan lagi dengan `--verbose`, lalu lihat log di `work/<proyek>/logs/` |
| Render lama sekali | Normal tanpa GPU NVIDIA: video 12 menit bisa butuh 30–60 menit. Pakai `--preview` untuk mengecek |
