# 02 · Memasukkan footage dan transkripsi

Panduan ini menjelaskan cara membuat proyek dari footage satu trip, lalu menjalankan dua tahap
pertama: **ingest** (membaca dan menyiapkan video) dan **transcribe** (mengubah suara menjadi teks
dan subtitle).

Sebelum mulai, pastikan `travelcut doctor` tidak menunjukkan tanda merah untuk FFmpeg dan model
whisper (lihat [01-instalasi.md](01-instalasi.md)).

## Langkah 1 · Kumpulkan footage dalam satu folder

Salin semua video trip dari HP, action cam, atau kamera ke satu folder, misalnya
`~/Video/pantai-juli`. Boleh berisi subfolder per hari atau per kamera.

Format yang dibaca: `.MP4`, `.MOV`, `.MTS`, `.M2TS`, `.M4V`, `.AVI`, `.MKV`. File lain (foto,
catatan) dan file tersembunyi dilewati.

**TravelCut tidak pernah mengubah, memindahkan, atau menghapus file di folder footage.** Semua
hasil kerja disimpan di folder data (`work/<proyek>/`). Folder footage boleh dibuat read-only.

## Langkah 2 · Buat proyek

```bash
travelcut new pantai-juli --input ~/Video/pantai-juli --tema pantai --nama "Pantai Juli 2026"
```

| Opsi | Isi |
| --- | --- |
| `pantai-juli` | ID proyek: huruf kecil, angka, `-` atau `_`. Dipakai di semua perintah berikutnya |
| `--input` | Folder footage. Bisa diulang untuk beberapa folder: `--input A --input B` |
| `--tema` | `pantai`, `pegunungan`, atau `lainnya` |
| `--nama` | Nama yang mudah dibaca (opsional) |
| `--format` | Format video utama, bawaan `panduan_keluarga` |
| `--santai` | Tandai sebagai trip santai (tanpa syuting penuh) |

## Langkah 3 · Jalankan pipeline

```bash
travelcut run pantai-juli
```

Progress tiap tahap tampil di layar. Kedua tahap bisa memakan waktu lama (transkripsi di komputer
tanpa GPU kira-kira sama dengan durasi video atau lebih). Anda bisa:

- **Berhenti kapan saja dengan Ctrl+C.** Hasil yang sudah selesai tetap tersimpan.
- **Melanjutkan** dengan perintah yang sama. Tahap dan klip yang sudah selesai dilewati.
- **Menjalankan sebagian:** `travelcut run pantai-juli --to ingest` berhenti setelah ingest.
- **Mengulang tahap:** `travelcut run pantai-juli --from transcribe` mengulang transkripsi
  walaupun sudah selesai (misalnya setelah memperbarui kamus istilah).

### Apa yang dilakukan ingest

1. Mengecek ruang disk. Jika tidak cukup, TravelCut berhenti sebelum membuat apa pun dan
   menyebut berapa GB yang dibutuhkan.
2. Membaca metadata setiap video: durasi, resolusi, fps, rotasi HP, ada tidaknya suara, waktu
   rekam, nama kamera, dan lokasi GPS (jika ada).
3. Mengurutkan klip sesuai waktu rekam (setelah koreksi jam kamera, lihat di bawah).
4. Membuat **proxy**: salinan kecil 540p untuk preview di browser. Video HP yang direkam tegak
   tetap tampil tegak. Lokasi GPS tidak ikut ke proxy.

Hasilnya:

| File di `work/<proyek>/` | Isi |
| --- | --- |
| `clips.json` | Daftar klip berurutan beserta metadata, dan daftar file yang dilewati |
| `proxy/<klip>.mp4` | Proxy 540p |

File yang rusak atau tidak bisa dibaca dilewati dan disebutkan di akhir proses, tanpa
menghentikan klip lain.

### Apa yang dilakukan transcribe

1. Mengambil suara tiap klip (klip tanpa suara dilewati).
2. Mencari bagian yang berisi suara orang dan melewati bagian hening, supaya lebih cepat dan
   tidak muncul teks palsu saat hening.
3. Mengubah suara menjadi teks bahasa Indonesia dengan whisper, lengkap dengan waktu per kata.
   Pada suara yang bukan ucapan (angin, ombak, dengung), whisper kadang "mendengar" kalimat
   seperti "Terima kasih telah menonton!" atau "Jangan lupa like, share, dan subscribe". Keterangan
   suara seperti `*musik*` selalu dibuang. Kalimat palsu lainnya dibuang otomatis
   jika waktunya tidak wajar untuk ucapan sungguhan, misalnya satu kata berlangsung beberapa
   detik. Jika seseorang benar-benar mengucapkannya ke kamera, kalimatnya tetap disimpan. Jumlah
   yang dibuang tercatat di `work/<proyek>/logs/`.
4. Membetulkan nama dengan **kamus istilah** (lihat di bawah).
5. Membuat subtitle `.srt` per klip, paling banyak 2 baris × 42 huruf (bisa diubah di
   `style.yaml`, bagian `subtitles`).

| File di `work/<proyek>/` | Isi |
| --- | --- |
| `transcript.json` | Teks per klip, per kalimat, dan per kata dengan waktunya |
| `subtitles/<klip>.srt` | Subtitle tiap klip, bisa dibuka di pemutar video |

## Kamus istilah (`data/glossary.yaml`)

Whisper sering salah menulis nama orang dan tempat. Isi kamus di folder data
(`~/.local/share/travelcut/data/glossary.yaml`) dengan nama-nama yang sering muncul:

```yaml
schema_version: 1
family:
  - name: Rara
    role: Kakak
    aliases: [Kak Rara]
  - name: Budi
    role: Ayah
places:
  - Pantai Contohsari
  - Parangtritis
terms:
  - snorkeling
corrections:
  "sun rise": "sunrise"
```

Kamus dipakai dua kali:

- **Sebagai petunjuk awal untuk whisper**, sehingga nama lebih sering langsung benar.
- **Untuk koreksi otomatis** setelah transkripsi:
  - huruf besar/kecil dibetulkan (`rara` → `Rara`);
  - kata yang terpisah atau tergabung disatukan (`parang tritis` → `Parangtritis`);
  - salah ketik kecil pada nama panjang (6 huruf atau lebih) dibetulkan (`snorkling` →
    `snorkeling`). Nama pendek seperti `Budi` hanya dibetulkan jika tulisannya sama persis,
    supaya kata biasa seperti `bagus` tidak berubah;
  - `corrections` dipakai untuk salah dengar yang selalu sama.

`role` dipakai sebagai pengganti nama saat menyensor paket diagnosis dan nanti saat mengirim
teks ke AI premium. Kamus ini data pribadi: tersimpan di folder data, tidak di repo, dan tidak
ikut paket diagnosis.

Setelah mengubah kamus, ulangi transkripsi dengan `travelcut run <proyek> --from transcribe`.

## Jam kamera berbeda (`travelcut clock`)

Jika Anda memakai lebih dari satu kamera, jamnya sering tidak sama, sehingga urutan klip
tercampur. Lihat daftar perangkat dan urutannya:

```bash
travelcut clock pantai-juli
```

```
Perangkat di proyek pantai-juli:
  Apple iPhone 13: 42 klip, 2026-07-01T01:02:10Z s/d 2026-07-03T10:11:00Z, selisih +0:00:00
  GoPro HERO9: 18 klip, 2026-07-01T02:15:00Z s/d 2026-07-03T11:30:00Z, selisih +0:00:00
```

Waktu ditampilkan dalam UTC (WIB dikurangi 7 jam). Ada dua cara memperbaiki:

**Jika tahu selisihnya**, misalnya jam GoPro 1 jam lebih cepat:

```bash
travelcut clock pantai-juli --set "GoPro HERO9=-1:00:00"
```

Selisih ditulis `+J:MM:SS` atau `-J:MM:SS`, atau dalam detik (`-3600`). Nilai positif
menambah waktu kamera itu (untuk jam yang terlambat), nilai negatif menguranginya (untuk jam yang
terlalu cepat). `--set "GoPro HERO9=0"` menghapus koreksi.

**Jika tidak tahu selisihnya**, cari satu momen yang terekam oleh dua kamera (misalnya anak
melompat ke air). Catat ID klip (lihat daftar "Urutan klip") dan detik momen itu di tiap klip:

```bash
travelcut clock pantai-juli --match img-0012-1a2b3c4d@12.5 gx010034-5e6f7a8b@3
```

Klip pertama dianggap acuan yang benar. Selisih jam kamera klip kedua dihitung otomatis, lalu
urutan semua klip dihitung ulang. Transkrip dan proxy tidak perlu dibuat ulang.

Klip dari kamera yang tidak menyimpan waktu rekam (sering terjadi pada file `.MTS`) memakai
tanggal file. Di daftar perangkat ditandai "sebagian waktu dari tanggal file". Tanggal file bisa
berubah saat file disalin, jadi periksa urutan klip dari kamera ini.

## Masalah yang sering terjadi

| Pesan | Artinya dan solusinya |
| --- | --- |
| `Ruang disk tidak cukup: perlu sekitar X GB` | Kosongkan disk, atau pindahkan folder data ke disk lain dengan `--data-dir` |
| `Tidak ada video (.MP4, .MOV, .MTS) di folder footage` | Folder `--input` salah atau kosong |
| `Folder footage ... tidak ditemukan. Sambungkan lagi disk-nya` | Disk eksternal berisi footage belum tersambung |
| `... berada di dalam folder footage` | Folder data tidak boleh di dalam folder footage. Pakai `--data-dir` ke folder lain |
| `Model whisper ... tidak ada` | Unduh model whisper (lihat 01-instalasi.md), lalu `travelcut doctor` |
| `N file dilewati karena tidak bisa dibaca` | File rusak atau belum selesai disalin. Salin ulang dari kartu memori, lalu `travelcut run <proyek> --from ingest` |
| Nama di subtitle salah | Tambahkan ke kamus istilah, lalu `travelcut run <proyek> --from transcribe` |
| Urutan klip dari dua kamera tercampur | Atur selisih jam dengan `travelcut clock` |
| Proses terlalu lama | Normal tanpa GPU. Biarkan berjalan (bisa dihentikan dengan Ctrl+C dan dilanjutkan) |

Detail kesalahan ada di log proyek: `work/<proyek>/logs/`. Tambahkan `--verbose` untuk melihat
setiap perintah FFmpeg yang dijalankan.
