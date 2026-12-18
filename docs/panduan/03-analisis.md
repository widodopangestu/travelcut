# 03 · Analisis scene dan cek kualitas footage

Tahap **analyze** memecah setiap klip menjadi scene, memeriksa kualitas gambar dan suara, lalu
meminta model AI lokal (Ollama) menjelaskan isi setiap scene. Hasilnya dipakai nanti untuk
menyusun rencana edit dan laporan kekurangan footage.

Sebelum mulai:

- Tahap ingest sudah selesai (lihat [02-ingest.md](02-ingest.md)).
- Ollama berjalan dan model vision sudah diunduh. Cek dengan `travelcut doctor`: baris
  **Ollama** dan **Model Ollama** harus hijau (lihat [01-instalasi.md](01-instalasi.md)).

## Menjalankan

Tahap analyze ikut berjalan otomatis setelah ingest dan transcribe:

```bash
travelcut run pantai-juli
```

Seperti tahap lain, Anda bisa berhenti dengan Ctrl+C lalu **melanjutkan** dengan perintah yang
sama (`travelcut run pantai-juli`). Klip yang sudah dicek dan scene yang sudah dijelaskan tidak
diproses lagi.

Untuk **mengulang analisis dari awal** (misalnya setelah mengganti model AI), pakai `--from`.
Semua klip dicek ulang dan semua scene dijelaskan ulang:

```bash
travelcut run pantai-juli --from analyze
```

## Apa yang dilakukan analyze

**Bagian 1: cek kualitas (tanpa AI, cepat).** Untuk setiap klip:

1. Memecah klip menjadi **scene** di setiap pergantian gambar yang jelas. Scene lebih dari 30
   detik dibagi rata supaya setiap bagian mendapat deskripsi sendiri.
2. Memeriksa kualitas setiap scene (tabel di bawah).
3. Menyimpan 1–3 **keyframe** per scene (gambar diam, lebar 768 piksel) dari momen yang paling
   tajam.

**Bagian 2: deskripsi oleh AI.** Untuk setiap scene, keyframe yang paling tajam dikirim ke model
vision di Ollama bersama ucapan yang terdengar di scene itu (dari transkrip). Model menjawab:

- **deskripsi** singkat dalam bahasa Indonesia, misalnya "Dua anak bermain pasir di tepi pantai";
- **kategori shot**: establishing, detail, reaksi, bicara ke kamera, perjalanan, kuliner,
  transisi, timelapse, drone, atau penutup;
- **skor 0–10** untuk keindahan gambar, keterlibatan keluarga, dan menariknya momen.

AI hanya menjelaskan apa yang terlihat. AI dilarang menebak nama tempat, nama orang, harga, atau
jam buka.

**Keyframe yang blur tidak dikirim ke AI.** Jika semua keyframe sebuah scene blur, scene itu
tidak mendapat deskripsi dan hanya ditandai "blur".

## Masalah kualitas yang dicek

| Masalah | Tanda di hasil | Cara mendeteksi |
| --- | --- | --- |
| Goyang | `goyang` | Gerakan kamera yang berubah-ubah arah antar-frame. Pan yang halus tidak dihitung |
| Blur / tidak fokus | `blur` | Ketajaman tepi gambar (variance of Laplacian) |
| Terlalu gelap | `terlalu_gelap` | Kecerahan rata-rata rendah dan banyak bagian hitam pekat |
| Terlalu terang | `terlalu_terang` | Kecerahan tinggi dan banyak bagian putih terpotong |
| Suara angin | `angin` | Dengung frekuensi rendah yang keras |
| Ombak / air terjun keras | `bising` | Desis keras di semua frekuensi; ucapan sulit terdengar |
| Audio pecah | `audio_pecah` | Suara menyentuh batas maksimum |
| Terlalu pendek | `terlalu_pendek` | Klip kurang dari 3 detik |
| Vertikal | `vertikal` | Direkam tegak (cocok untuk Shorts, kurang cocok untuk video utama) |

Setiap masalah punya tingkat **ringan** atau **berat** dan saran perbaikan untuk pengambilan
berikutnya, misalnya "pegang kamera dengan dua tangan atau pakai gimbal". Ambang batasnya masih
awal dan akan disetel ulang setelah dicoba dengan footage sungguhan. Anda bisa mengubahnya di
bagian `footage` pada `data/quality.yaml` di folder data, lalu mengulang analisis dengan
`travelcut run <proyek> --from analyze`.

## Hasil

| File di `work/<proyek>/` | Isi |
| --- | --- |
| `scenes.json` | Daftar scene per klip: waktu mulai/selesai, keyframe, masalah kualitas, deskripsi, kategori, skor, dan model AI yang dipakai |
| `keyframes/<scene>-<n>.jpg` | Keyframe tiap scene |

ID scene berbentuk `<ID klip>-s01`, `-s02`, dan seterusnya.

## Berapa lama?

- **Cek kualitas:** biasanya lebih cepat dari durasi video.
- **Deskripsi AI tanpa GPU:** model `qwen2.5vl:3b` di CPU butuh sekitar setengah sampai satu
  menit per scene. Satu trip dengan 200 scene bisa makan 2–3 jam. Jalankan di malam hari atau
  biarkan berjalan sambil mengerjakan hal lain.

## Memilih model AI

Model untuk deskripsi diatur di `config.yaml` (folder data), bagian `llm.routing`:

```yaml
llm:
  routing:
    vision_keyframe: "ollama:qwen2.5vl:3b"   # komputer tanpa GPU besar
    # vision_keyframe: "ollama:qwen2.5vl:7b" # GPU dengan VRAM >= 8 GB, lebih akurat
```

Model ini harus model **vision** (bisa membaca gambar). Setelah mengganti model, unduh dulu
dengan `ollama pull <nama-model>`, lalu ulangi analisis dengan
`travelcut run <proyek> --from analyze`.

## Masalah yang sering terjadi

| Pesan | Artinya dan solusinya |
| --- | --- |
| `Ollama tidak bisa dihubungi di ...` | Ollama belum berjalan atau alamatnya salah. Nyalakan aplikasi Ollama, cek `ollama.url` di `config.yaml`, lalu `travelcut doctor`. Hasil cek kualitas sudah tersimpan; lanjutkan dengan `travelcut run <proyek>` (tanpa `--from`, supaya tidak mengulang dari awal) |
| `Model ... belum ada di Ollama` | Unduh dengan perintah `ollama pull` yang disebut di pesan |
| `Ollama tidak menjawab dalam N detik` | Model terlalu berat untuk komputer ini. Pakai model yang lebih kecil, atau naikkan `ollama.timeout_s` di `config.yaml` |
| `Model ... 3 kali memberi jawaban yang tidak sesuai format` | Model kecil kadang menjawab asal. Jalankan lagi; jika terus terjadi, coba model lain |
| `Model ... tidak bisa membaca gambar` | `llm.routing.vision_keyframe` diisi model teks biasa. Ganti dengan model vision |
| `Proxy untuk klip ... belum ada` | Ingest belum selesai. Jalankan `travelcut run <proyek> --from ingest` |
| Banyak scene ditandai blur padahal tajam | Pemandangan polos (langit, laut tenang) memang sedikit detail. Laporkan lewat paket diagnosis (`travelcut diagnose <proyek>`) supaya ambangnya bisa disetel |

Detail kesalahan ada di log proyek `work/<proyek>/logs/`. Tambahkan `--verbose` untuk melihat
perintah FFmpeg dan permintaan ke Ollama.
