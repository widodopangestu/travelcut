# 11 · Bank Musik

Bank Musik menyimpan lagu bebas royalti milik channel Anda. Setiap lagu punya mood, tempo, dan
**data lisensi**. Saat merender, TravelCut memilih lagu dari sini sesuai mood tiap bagian
video.

> TravelCut **tidak pernah mengunduh lagu sendiri**. Anda yang mengunduh lagu lewat tombol unduh
> resmi di situs sumbernya, lalu menaruhnya di inbox. Dengan begitu Anda tahu persis dari mana
> asal setiap lagu dan apa syarat lisensinya.

## Mengimpor lagu

1. Unduh lagu dari sumber bebas royalti, misalnya YouTube Audio Library, Pixabay Music, NCS,
   Free Music Archive, atau Incompetech.
2. Simpan juga **bukti lisensinya**: tangkapan layar atau PDF halaman lagu yang memuat jenis
   lisensinya. Beri nama yang sama dengan lagunya, misalnya `Ombak Pagi.mp3` dan
   `Ombak Pagi.png` (atau `Ombak Pagi.lisensi.png`). Bukti dengan nama sama otomatis ikut lagunya.
3. Taruh keduanya di folder `music/inbox/` di folder data TravelCut. Lokasi lengkapnya tertulis
   di kartu **Tambah lagu**, dengan tombol **Salin**. Atau tekan **Unggah lagu** di halaman Bank
   Musik.
4. Lagu di inbox diproses otomatis dalam setengah menit selama server berjalan. Untuk memulai
   sekarang juga, tekan **Proses inbox**, atau jalankan:

   ```bash
   travelcut music import
   ```

Format yang diterima: `.mp3`, `.wav`, `.m4a`, `.aac`, `.ogg`, `.opus`, `.flac` (maksimal 20 menit).
File yang baru disalin ditunggu 5 detik dulu, supaya tidak terbaca setengah jadi.

Untuk setiap lagu, TravelCut mengukur:

| Ukuran | Artinya |
| --- | --- |
| **Tempo** | Ketukan per menit (BPM). Lagu tanpa ketukan tetap, misalnya pad atau ambient, ditulis "tidak tetap" |
| **Energi** | 0 = pelan dan jarang, 10 = keras dan padat |
| **Naik-turun** | Besar berarti ada bagian pelan dan bagian klimaks |
| **Loudness** | Kekerasan rata-rata dalam LUFS. Saat render, musik disesuaikan otomatis |
| **Vokal** | Perkiraan sederhana apakah ada nyanyian. Bisa salah; ubah sendiri bila perlu |
| **Titik mulai & akhir** | Tempat mulai yang bagus (hening di awal dilewati) dan titik untuk fade di akhir |

Lalu AI memberi label **mood** dari daftar tetap, misalnya Pantai ceria, Gunung tenang, atau
Haru. AI juga menandai **bagian cerita** yang cocok (Pembuka, Perjalanan, Momen puncak,
Penutup, dan lainnya) beserta alasannya. Bila AI (Ollama) tidak berjalan, label dibuat dari
tempo dan energi saja; pakai `travelcut music import --tanpa-ai` untuk sengaja melewati AI.

Sesudah diproses, lagu pindah ke `music/library/` dengan nama pendek, misalnya
`ombak-pagi.mp3`. Dua folder lain di inbox:

- `music/inbox/duplikat/`: lagu yang isinya sama persis dengan lagu yang sudah ada.
- `music/inbox/gagal/`: file yang tidak bisa dibaca sebagai audio, atau lebih dari 20 menit.

## Halaman Bank Musik

Buka menu **Musik**. Isinya:

- **Tambah lagu**: lokasi folder inbox, tombol unggah, dan daftar file yang menunggu.
- **Stok per mood**: batang berisi jumlah lagu yang siap dipakai untuk tiap mood. Garis
  putus-putus adalah patokan (bawaannya 3 lagu per mood). Label *kurang* menandai mood yang perlu
  ditambah.
- **Daftar lagu**: tabel lagu dengan saringan mood, rentang BPM, dan status lisensi. Klik judul
  lagu untuk membuka detailnya.
- **Detail lagu**: pemutar dengan waveform (klik untuk pindah posisi; garis putus-putus
  menandai titik mulai dan akhir), hasil pengukuran, formulir mood, dan formulir lisensi.
- **Saran lagu yang perlu dicari**: lihat bagian di bawah.

### Mengoreksi mood

Di detail lagu, centang mood (1–3) dan bagian cerita yang cocok, lalu tekan **Simpan mood**.
Koreksi Anda ditandai *Dikoreksi pengguna* dan tidak diganti saat impor berikutnya. Tombol
**Minta label AI lagi** meminta AI menilai ulang dan mengganti koreksi Anda.

Dari terminal:

```bash
travelcut music edit ombak-pagi --mood pantai_ceria,energik --bagian pembuka,puncak --vokal tidak
travelcut music label ombak-pagi      # minta label AI lagi
```

## Mengisi lisensi

**Lagu baru dipakai saat render bila lisensinya lengkap.** Lima hal wajib diisi:

| Isian | Contoh (fiktif) |
| --- | --- |
| Sumber | YouTube Audio Library, NCS, Pixabay, Free Music Archive, Incompetech, atau Lainnya (tulis nama situsnya) |
| Jenis lisensi | `CC BY 4.0`, `Pixabay Content License`, `YouTube Audio Library` |
| URL halaman lagu | `https://contoh.example/lagu/ombak-pagi` |
| File bukti | Tangkapan layar atau PDF halaman lisensi |
| Teks kredit | `"Ombak Pagi" oleh Artis Contoh (CC BY 4.0)` |

Tombol **Isi dari judul, sumber, dan lisensi** membuat contoh teks kredit. Cocokkan dengan
teks kredit yang diminta situs sumbernya. Teks kredit otomatis masuk ke deskripsi video.

Dari terminal:

```bash
travelcut music license ombak-pagi --sumber pixabay --lisensi "Pixabay Content License" \
  --url https://contoh.example/lagu/ombak-pagi --bukti ~/Unduhan/ombak-pagi.png \
  --kredit "Ombak Pagi oleh Artis Contoh"
travelcut music list      # ✔ = siap dipakai, ✖ = lisensi belum lengkap
```

`--bukti` menyalin file bukti ke samping lagu. File aslinya tidak diubah.

### Peringatan NC dan ND

Lisensi Creative Commons dengan **NC** (*NonCommercial*) hanya boleh untuk penggunaan
non-komersial. Ini berisiko bila channel dimonetisasi. **ND** (*NoDerivatives*) melarang lagu
diubah, padahal TravelCut memotong lagu dan memberinya fade. Lagu seperti itu tetap bisa dipakai,
tetapi diberi peringatan kuning di Bank Musik dan di pemeriksa kualitas. Sebaiknya ganti dengan
lagu berlisensi CC BY atau CC0.

### Apa yang terjadi pada lagu tanpa lisensi lengkap

- Tahap **music** tidak memilihnya, dan menulis berapa lagu yang dilewati.
- Tahap **render** memutar bagian itu tanpa musik bila lisensi lagu yang sudah dipilih ternyata
  tidak lengkap lagi (misalnya file buktinya terhapus).
- **Pemeriksa kualitas** memberi temuan merah, sehingga video belum bisa ditandai *Siap upload*.

## Membaca saran lagu

Kartu **Saran lagu yang perlu dicari** (atau `travelcut music report`) berisi, untuk setiap
mood yang stoknya kurang:

- **rentang tempo** (BPM) yang cocok;
- **instrumen** yang dicari, misalnya ukulele, piano, atau gitar akustik;
- **kata kunci pencarian** dalam bahasa Inggris, karena situs musik bebas royalti memakai
  bahasa Inggris;
- **situs** yang sebaiknya dicari lebih dulu.

Saran ini **bukan judul lagu**. Ketik kata kuncinya di kolom pencarian situs sumber, dengarkan
beberapa lagu, lalu pilih sendiri yang cocok. Tekan **Perbarui saran** setelah menambah lagu.
Bila AI tidak berjalan, saran dibuat dari daftar mood di `config.yaml` (bagian `music.moods`).

Laporan di terminal juga menampilkan lagu yang **sering dipakai**, yaitu dipakai di 3 dari 5
proyek terakhir. Tambahkan lagu baru dengan mood yang sama supaya video tidak terdengar mirip.

```bash
travelcut music report             # dengan saran dari AI
travelcut music report --tanpa-ai  # cepat, dari daftar mood
```

## Mengatur daftar mood

Daftar mood dan bagian cerita ada di `config.yaml`, bagian `music`:

- `min_tracks_per_mood`: patokan stok per mood (bawaan 3).
- `moods`: id, nama, rentang BPM, petunjuk suasana, dan kata kunci pencarian.
- `story_parts`: bagian cerita dan bagian rencana edit yang termasuk di dalamnya.

Mood di format video (`music_mood` di rencana edit) harus memakai id dari daftar ini.

## Masalah yang sering terjadi

| Pesan | Artinya dan solusinya |
| --- | --- |
| `File ini tidak berisi audio` | File di `music/inbox/gagal/` bukan lagu, atau rusak. Unduh ulang dari situs sumbernya |
| `Lagu lebih dari 20 menit` | Bank Musik hanya untuk lagu latar. Potong lagunya, atau pilih lagu lain |
| `... sudah ada (dipindah ke inbox/duplikat)` | Lagu ini sudah ada di Bank Musik. Salinannya di `music/inbox/duplikat/` boleh dihapus |
| `AI belum bisa memberi label` / `Sebagian mood diberi dari pengukuran saja` | Ollama belum berjalan. Lagu tetap masuk dengan label dari pengukuran; tekan **Minta label AI lagi** nanti |
| `Bank Musik sedang bekerja` | Tunggu pekerjaan yang sedang berjalan selesai, lalu coba lagi |
| `URL halaman sumber harus diawali https://` | Salin alamat lengkap dari kolom alamat browser |
| `music/music_library.json tidak valid` | File diubah manual dan rusak. Kembalikan dari cadangan `music_library.json.v1.bak` atau perbaiki isinya |
