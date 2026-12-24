# 06b · Pemeriksa kualitas

Sebelum upload, setiap video diperiksa otomatis terhadap standar channel: suara, gambar, teks
di layar, subtitle, chapter, judul, thumbnail, hak cipta musik, privasi, dan ruang end screen.
Pemeriksaan ini tidak memakai AI, jadi hasilnya selalu sama untuk video yang sama.

## Menjalankan

Pemeriksaan berjalan otomatis sebagai tahap terakhir `travelcut run`. Di akhir ada ringkasan:

```
Pemeriksa kualitas: 27 hijau, 2 kuning, 0 merah. Rincian: travelcut check pantai-juli
```

Untuk melihat laporan lengkap, atau memeriksa ulang setelah memperbaiki sesuatu:

```bash
travelcut check pantai-juli              # video akhir (yang di-upload)
travelcut check pantai-juli --preview    # video preview, untuk cek cepat
travelcut check pantai-juli --json       # laporan dalam format JSON
```

Laporan disimpan di `work/<proyek>/quality_report.json`. `travelcut check` keluar dengan kode
1 jika ada temuan merah, sehingga bisa dipakai di skrip.

## Membaca laporan

```
Audio
  ✖ Hening 6.0 detik di 0:40–0:46. [0:40, isi]
      → Periksa bagian itu; potong lewat travelcut plan-edit atau tambahkan musik.
  ✔ Loudness -14.1 LUFS (target -14).

Hak & privasi
  – Area blur (wajah orang lain, plat nomor) tersedia mulai Fase 7C.
```

| Tanda | Warna | Artinya |
| --- | --- | --- |
| ✔ | hijau | Lolos |
| ! | kuning | Peringatan; boleh upload, tapi sebaiknya dilihat |
| ✖ | merah | Harus diperbaiki sebelum upload |
| – | abu-abu | Belum berlaku: fitur yang dibutuhkan belum ada di versi ini |

Di belakang temuan ada `[waktu, bagian]`, yaitu detik di video dan bagian cerita tempat masalah
itu. Baris **→** menyebut apa yang harus dilakukan.

## Status "siap upload"

Video hanya bisa ditandai siap upload jika **video akhir** sudah diperiksa, laporannya masih
baru, dan tidak ada temuan merah:

```bash
travelcut check pantai-juli
travelcut status pantai-juli siap_upload
```

Hal yang sama berlaku untuk status `terjadwal`. Laporan dianggap lama jika video dirender ulang,
atau jika judul, thumbnail, bank lagu, kamus istilah, atau standar kualitas berubah sesudah
pemeriksaan. Jalankan `travelcut check` lagi.

## Yang diperiksa

| Bagian | Aturan | Merah jika | Kuning jika |
| --- | --- | --- | --- |
| Hook | Bagian pembuka selesai dalam 15 detik | – | lebih lama |
| Ritme | Potongan tanpa suara bicara paling lama 8 detik | lebih dari 20 detik | 8–20 detik |
| Audio | Loudness −14 LUFS | di luar −16…−12 | di luar −15…−13 |
| Audio | True peak paling tinggi −1 dBTP | di atas 0 dBTP | di atas −1 dBTP |
| Audio | Tidak ada hening tak sengaja | hening ≥ 5 detik | hening ≥ 2 detik |
| Gambar | Tidak ada gambar hitam | ≥ 1,5 detik | ≥ 0,5 detik |
| Gambar | Tidak ada gambar beku | ≥ 6 detik | ≥ 3 detik |
| Gambar | Resolusi dan fps sesuai format | tidak sesuai | – |
| Teks di layar | Di dalam area aman (tidak tertutup tombol YouTube) | di luar | – |
| Teks di layar | Maksimal 2 baris, tampil ≥ 2 detik, tidak di area end screen | – | dilanggar |
| Subtitle | ≤ 42 karakter per baris, ≤ 2 baris, tidak tumpang tindih | – | dilanggar |
| Subtitle | Nama tempat ditulis sama dengan kamus istilah | – | beda huruf besar/kecil atau salah ketik |
| Chapter | Dimulai 0:00, minimal 3 bab, tiap bab ≥ 10 detik, cocok dengan video | dilanggar | video tanpa chapter |
| Judul | Maksimal 70 karakter, nama tempat di awal | lebih dari 100 karakter | lebih dari 70, atau nama tempat terlalu belakang |
| Thumbnail | 1280×720, ≤ 2 MB | dilanggar | – |
| Thumbnail | ≤ 4 kata, teks terbaca saat diperkecil seukuran daftar video di HP | kontras sangat rendah | kontras rendah, huruf terlalu kecil |
| Hak & privasi | Lisensi semua lagu lengkap: sumber, jenis lisensi, URL, file bukti, teks kredit (lihat [11-bank-musik.md](11-bank-musik.md)) | lagu tanpa lisensi lengkap, atau lagu tidak ada di Bank Musik | lisensi NC (non-komersial) atau ND (tidak boleh diubah) |
| Hak & privasi | Tidak ada koordinat GPS di file video | ada GPS | – |
| Akhir video | 20 detik terakhir untuk end screen | bagian terakhir terlalu pendek | belum diberi latar end screen |

**Belum berlaku** (otomatis aktif setelah fiturnya ada):

- logo channel ≤ 3 detik sesudah hook (Fase 13);
- gaya thumbnail konsisten antar video (Fase 13);
- area blur untuk wajah orang lain dan plat nomor (Fase 7C).

### Cara keterbacaan thumbnail diukur

Saat membuat thumbnail, TravelCut mencatat letak teksnya. Pemeriksa memperkecil thumbnail ke
lebar 168 piksel (seukuran video di daftar YouTube di HP), lalu mengukur **rasio kontras**
antara huruf dan sekitarnya. 1 berarti tidak terlihat, 21 berarti hitam di atas putih. Di
bawah 3 diberi kuning, di bawah 1,8 merah. Thumbnail lama yang dibuat sebelum versi ini belum
punya catatan letak teks; buat ulang dengan menghapus `thumbnails.json` lalu `travelcut run`.

## End screen

Di **20 detik terakhir**, render membuat latar yang tenang untuk end screen YouTube (video
berikutnya dan tombol subscribe):

- **tanpa gambar brand**: footage pelan-pelan di-blur dan digelapkan, jadi tetap hidup tetapi
  tidak bersaing dengan kotak end screen;
- **dengan gambar brand**: taruh gambar di `brand/end_screen.png` di folder data (sebaiknya
  1920×1080). Gambar itu muncul perlahan di 20 detik terakhir. Render berikutnya otomatis
  memakainya.

Rencana edit sudah menyisakan bagian penutup minimal 20 detik (lihat
[04-rencana-edit.md](04-rencana-edit.md)). Panjangnya diatur oleh `end_screen_s` di
`data/formats/<format>.yaml`.

## Mengubah standar

Semua angka ada di `data/quality.yaml` di folder data. Ubah angkanya untuk semua video, atau
tulis pengecualian untuk satu format video:

```yaml
audio:
  silence_max_s: 3          # hening baru dianggap masalah setelah 3 detik

formats:
  shorts:
    rhythm:
      broll_max_s: 5        # Shorts lebih cepat
```

Area aman teks ada di `data/safe_zones.yaml`, dalam pecahan lebar dan tinggi video (0 = kiri
atau atas, 1 = kanan atau bawah), untuk video biasa (16:9) dan Shorts (9:16). Sesuaikan jika
tampilan YouTube berubah.

Nilai yang tidak Anda tulis memakai nilai bawaan. Jika ada angka yang tidak valid, misalnya
detik negatif, `travelcut check` menyebut baris yang salah.

## Masalah yang sering terjadi

| Pesan | Yang harus dilakukan |
| --- | --- |
| `Video akhir belum dirender` | Jalankan `travelcut run <proyek>` atau `travelcut render <proyek>`, atau periksa preview dengan `--preview` |
| `Status siap_upload butuh hasil pemeriksa kualitas terbaru` | Jalankan `travelcut check <proyek>` (tanpa `--preview`) |
| `Status siap_upload ditolak: ... temuan merah` | Perbaiki yang merah (lihat baris →), render ulang bila perlu, lalu `travelcut check` lagi |
| `Loudness ... (target -14)` merah | Render ulang; jika tetap, periksa apakah ada bagian sangat keras atau sangat pelan |
| `File video masih berisi koordinat GPS` | Render ulang dengan `travelcut render`; jangan upload file dari kamera langsung |
| `Chapter dibuat untuk rencana edit lain` | Jalankan `travelcut run <proyek>` untuk membuat ulang judul dan chapter |
| `Teks ... keluar dari area aman` | Pendekkan teks lokasi di rencana edit, atau sesuaikan `data/safe_zones.yaml` |
| `Potongan tanpa suara bicara ... detik` | Pecah atau pendekkan potongan itu lewat `travelcut plan-edit` |
