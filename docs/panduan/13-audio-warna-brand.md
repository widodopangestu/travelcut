# 13 · Narasi, warna antar kamera, dan brand channel

Fase ini membuat video terasa "satu channel":

- **Narasi**: suara Anda sendiri untuk pembuka, rekap biaya, atau penutup. Desis dikurangi dan
  levelnya disamakan dengan obrolan di klip.
- **Warna antar kamera**: footage HP dan kamera aksi disamakan warnanya, supaya pergantian
  potongan tidak terasa loncat.
- **Folder brand**: logo, intro, outro, dan font channel dipakai otomatis di setiap video dan
  thumbnail.

Semuanya opsional. Tanpa narasi, tanpa logo, dan dengan satu kamera, video tetap dirender seperti
sebelumnya.

## Merekam narasi

Buka proyek, lalu tab **Narasi & Warna**.

1. Pilih **Untuk bagian**:
   - *Intro*: sesudah hook.
   - *Rekap biaya*: di bagian yang memuat kartu biaya.
   - *Penutup*: awal bagian terakhir.
   - *Lainnya*: Anda tentukan sendiri.
2. Tulis catatan singkat bila perlu (misalnya "sambutan pagi").
3. Tekan **● Mulai rekam**, bicara, lalu tekan **■ Berhenti**. Rekaman paling lama 3 menit.
   Lebih dari itu berhenti sendiri.
4. Tunggu beberapa detik. Rekaman dibersihkan dan muncul di daftar **Rekaman**, lengkap dengan
   pemutar.

Tips agar suaranya enak didengar:

- Rekam di ruangan yang tenang (kamar dengan kasur dan gorden lebih baik daripada kamar mandi).
- Pegang HP 15–20 cm dari mulut, sedikit ke samping supaya bunyi "p" dan "b" tidak meletup.
- Beri jeda satu detik sebelum mulai bicara. Peredam noise memakai jeda itu untuk mengenali
  desis ruangan.
- Satu rekaman satu gagasan, 5–60 detik. Lebih mudah ditempatkan dan diulang.

**Tombol rekam tidak ada?** Browser hanya mengizinkan mikrofon di alamat `https://` atau
`localhost`. Ada dua jalan keluar:

- Di HP lewat mode LAN, buka alamat https yang tercetak saat server dijalankan (panduan 07a).
- Rekam dengan aplikasi perekam suara HP, lalu tekan **Unggah file rekaman**. Formatnya boleh m4a,
  webm, ogg, wav, mp3, atau flac.

Lewat terminal:

```
travelcut narration import pantai-juli rekaman.m4a --tempat intro --label "sambutan"
travelcut narration list pantai-juli
```

### Peredam noise

| Pilihan | Kapan dipakai |
| --- | --- |
| **afftdn** (bawaan) | Desis ruangan, kipas angin, dengung AC. Bekerja di semua komputer |
| **arnndn** (RNNoise) | Angin, keramaian, suara jalan. Lebih kuat, tetapi butuh file model `.rnnn` |
| **Tanpa peredam** | Rekaman sudah bersih (misalnya dari mikrofon clip-on) |

Di semua pilihan, dengung di bawah 80 Hz (getaran meja, AC) selalu dipotong.

**afftdn** lebih dulu mengukur bagian tersunyi rekaman sebagai "lantai noise", lalu meredam semua
yang setingkat itu. Bila rekaman tidak punya jeda sama sekali, peredamannya dibuat ringan supaya
suara Anda tidak ikut hilang.

**arnndn** membutuhkan file model RNNoise yang Anda simpan sendiri:

1. Unduh salah satu model dari repositori `GregorR/rnnoise-models` di GitHub, misalnya
   `somnolent-hogwash-2018-09-01/sh.rnnn`.
2. Simpan file `.rnnn` itu di folder `models` di folder data TravelCut. Lokasinya terlihat di
   **Pengaturan**.
3. Muat ulang halaman. Pilihan arnndn kini bisa dipilih. Bila ada beberapa file, yang dipakai
   adalah yang namanya paling awal menurut abjad.

Hasil sebuah rekaman bisa dicoba ulang dengan filter lain lewat pilihan **Peredam noise** di
barisnya. Rekaman aslinya selalu disimpan, jadi proses ulang tidak menurunkan kualitas.

```
travelcut narration filter pantai-juli intro-1 arnndn
```

### Level suara

TravelCut mengukur kerasnya obrolan di klip, yaitu median dari paling banyak 4 klip dengan obrolan
terbanyak. Narasi lalu disamakan ke level itu (dalam LUFS), dengan batas −30 sampai −12 LUFS. Bila
klip tidak punya obrolan, narasi memakai −18 LUFS.

Saat render, seluruh video disamakan lagi ke −14 LUFS untuk YouTube. Jadi narasi tidak lebih keras
atau lebih pelan daripada obrolan keluarga di klip.

### Menempatkan narasi di video

Narasi menjadi satu **segmen narasi** di rencana edit:

- Gambarnya diambil dari potongan klip yang tenang: tanpa obrolan, dan sebisa mungkin belum
  dipakai di video.
- Suara klip di bawahnya dikecilkan (−20 dB), suara Anda di atasnya.
- Musik latar ikut mengecil otomatis (ducking).

Di baris rekaman:

1. Biarkan **Bagian** pada *Otomatis* untuk tempat bawaan, atau pilih bagian dan **Posisi**
   (paling awal, sesudah potongan ke-n, paling akhir).
2. Tekan **Tempatkan** atau **Pindahkan**. Panjang potongan lain di bagian itu dirapikan otomatis,
   supaya durasi bagian tetap sesuai format.
3. Render ulang untuk melihat hasilnya.

Pesan kuning di bawah baris berarti rencana edit masih perlu dicek, misalnya totalnya jadi terlalu
panjang. Perbaiki lewat `travelcut plan-edit`, atau keluarkan narasinya lagi.

- **Keluarkan dari rencana** hanya menghapus segmennya; rekamannya tetap ada.
- **Hapus** membuang rekaman beserta segmennya di semua rencana edit.

Rencana edit pertama dari AI (`edit_plan.<format>.ai.json`) tidak pernah diubah.

```
travelcut narration place pantai-juli intro-1                      # tempat bawaan
travelcut narration place pantai-juli intro-1 --bagian penutup --posisi 1
travelcut narration place pantai-juli intro-1 --klip GX010001 --mulai 12.5
travelcut narration unplace pantai-juli intro-1
travelcut narration delete pantai-juli intro-1
```

Narasi tidak diberi subtitle otomatis. File `.srt` hanya berisi obrolan dari klip.

## Warna antar kamera

Bagian **Warna antar kamera** di tab yang sama menampilkan satu baris per perangkat (diambil dari
merek/model di metadata klip). Untuk tiap perangkat, TravelCut mengukur rata-rata dan sebaran
warna merah, hijau, dan biru dari keyframe yang tajam. Bagian yang terlalu gelap atau terlalu
terang tidak ikut diukur.

- **Kamera acuan** bawaannya adalah perangkat dengan footage terbanyak. Pilih perangkat lain bila
  warnanya lebih Anda sukai. Pilihan Anda tetap dipakai walau footage diukur ulang.
- Perangkat lain dikoreksi ke arah kamera acuan, dengan batas wajar supaya tidak berlebihan.
  Sesudah itu preset tema (pantai cerah / gunung sejuk) dipakai seperti biasa.
- **Lihat sebelum/sesudah** menampilkan satu keyframe tiap perangkat, sebelum dan sesudah
  dikoreksi.
- Hapus centang **Samakan warna saat render** bila hasilnya kurang cocok, misalnya karena satu
  kamera sengaja memakai filter.
- **Ukur ulang** dipakai sesudah ada footage baru. Biasanya tidak perlu, karena pengukuran ulang
  terjadi otomatis saat keyframe berubah.

Dengan satu perangkat saja, bagian ini tidak mengubah apa pun.

```
travelcut color pantai-juli
travelcut color pantai-juli --acuan "GoPro HERO11"
travelcut color pantai-juli --mati
```

Hasil pengukuran disimpan di `work/<proyek>/color_match.json`. Footage asli tidak pernah diubah;
koreksi hanya dipakai saat render.

## Folder brand

Menu **Brand** mengelola folder `brand` di folder data TravelCut. Isinya:

| File | Dipakai untuk |
| --- | --- |
| `logo.png` | Muncul ±2,5 detik di pojok kanan atas tepat sesudah hook, dan di pojok thumbnail |
| `intro.mov` / `.webm` / `.mp4` / `.mkv` | Animasi logo (maks. 3 detik, tanpa suara). Menggantikan logo diam sesudah hook |
| `outro.mp4` (atau format video lain di atas) | Latar video untuk 20 detik terakhir (end screen) |
| `end_screen.png` | Latar gambar end screen bila tidak ada outro |
| `fonts/` | Font channel beserta file lisensinya |

Logo dan intro sengaja muncul *sesudah* hook, bukan di detik pertama. Penonton harus langsung
melihat momen terbaik dulu. Aturan ini juga diperiksa oleh `travelcut check`: logo paling lama
3 detik dan muncul sesudah hook.

Tips logo:

- PNG dengan latar transparan, lebar sekitar 600 px.
- Logo yang terlalu detail tidak terbaca saat kecil.

Intro animasi bisa dibuat di aplikasi edit video HP lalu diekspor sebagai `.mov` dengan latar
transparan, atau `.mp4` biasa.

Lewat terminal: `travelcut brand` menampilkan isi folder brand dan status lisensi tiap font.

### Palet warna

Warna utama, aksen, dan teks diambil dari `style.yaml` (bagian `colors`). Halaman Brand
menampilkannya; ubah lewat **Pengaturan → Gaya**. Warna ini dipakai untuk teks lokasi, kartu rekap,
dan thumbnail.

## Memilih font berlisensi bebas (OFL)

Video YouTube yang dimonetisasi adalah penggunaan komersial. Banyak font "gratis untuk pribadi"
(*free for personal use*) tidak boleh dipakai di situ. Karena itu TravelCut **hanya memakai font
yang punya file lisensi bebas di sebelahnya**. Font lain ditolak dan diganti font bawaan.

Pilihan paling aman adalah font dengan **SIL Open Font License (OFL)**: boleh dipakai di video
komersial, boleh disertakan di thumbnail, dan gratis. Lisensi lain yang juga diterima:

- Apache License 2.0
- Ubuntu Font Licence
- Bitstream Vera (keluarga DejaVu)
- MIT
- CC0

Langkahnya:

1. Buka **fonts.google.com**. Semua font di sana berlisensi bebas, sebagian besar OFL.
2. Pilih font yang tebal dan mudah dibaca kecil untuk judul thumbnail, misalnya Nunito Black,
   Poppins ExtraBold, Montserrat Black, atau Baloo 2. Untuk teks di video, pilih yang lebih
   ringan, misalnya Nunito SemiBold atau Inter.
3. Tekan **Get font → Download all**. File zip berisi file `.ttf` dan `OFL.txt`.
4. Di halaman **Brand → Font channel**, pilih file `.ttf` dan file `OFL.txt`-nya, lalu tekan
   **Tambah font**. Bila file lisensinya tidak disertakan, atau isinya bukan lisensi bebas, font
   ditolak.
5. Tekan **Pakai untuk judul** (thumbnail) atau **Pakai untuk teks** (teks lokasi dan kartu rekap).

Lewat terminal:

```
travelcut brand font Nunito-Black.ttf --lisensi OFL.txt
```

Lalu isi `fonts.title: "Nunito-Black.ttf"` di `style.yaml`.

Anda juga bisa menyalin folder font langsung ke `brand/fonts/` (misalnya
`brand/fonts/Nunito/Nunito-Black.ttf` dengan `brand/fonts/Nunito/OFL.txt`). Satu file `OFL.txt`
berlaku untuk semua font di folder yang sama. Di `style.yaml`, cukup tulis nama filenya
(`Nunito-Black.ttf`); bila ada dua file bernama sama di folder berbeda, tulis lengkap
(`Nunito/Nunito-Black.ttf`). Untuk satu font saja, beri nama
`<nama-font>.license.txt`.

`travelcut doctor` memberi peringatan kuning untuk font yang lisensinya tidak ada atau tidak
dikenali.

## Thumbnail

Thumbnail baru memakai font judul channel dan logo di pojok yang tidak tertutup teks.
`travelcut check` memeriksa aturan **thumbnail.gaya**:

| Hasil | Artinya |
| --- | --- |
| Hijau | Font channel dan logo dipakai |
| Kuning | Thumbnail memakai font bawaan atau tidak ada logonya |
| Belum berlaku | Thumbnail dibuat sebelum ada folder brand. Buat ulang lewat tahap Thumbnail |

Sesudah mengganti logo atau font, buat ulang thumbnail supaya ikut berubah. Video perlu dirender
ulang juga, tetapi itu terjadi otomatis: file brand, koreksi warna, dan rekaman narasi termasuk
bahan yang dicek sebelum render.

## Masalah yang sering terjadi

| Gejala | Yang harus dilakukan |
| --- | --- |
| Tombol rekam tidak muncul | Buka lewat `https://` (mode LAN) atau `localhost`, atau unggah file rekaman |
| "Mikrofon tidak bisa dipakai" | Izinkan mikrofon untuk situs ini di pengaturan browser, lalu muat ulang |
| "Rekaman narasi tidak bersuara" | Mikrofon yang dipilih browser salah atau dimatikan. Cek di pengaturan suara |
| "Filter arnndn butuh model RNNoise" | Simpan file `.rnnn` di folder `models`, atau pilih afftdn |
| Suara jadi seperti robot/berair | Peredamannya terlalu kuat untuk rekaman itu. Coba ulang dengan filter *Tanpa peredam* |
| "Tidak ada klip sepanjang … detik untuk gambar narasi" | Rekam narasi yang lebih pendek, atau pecah jadi dua rekaman |
| Warna satu kamera malah aneh | Pilih kamera acuan lain, atau matikan penyamaan warna |
| "Font … ditolak" | Unggah juga file lisensinya (OFL.txt); font tanpa lisensi bebas tidak bisa dipakai |
| Logo tidak muncul | Rencana edit hanya punya satu bagian, jadi tidak ada tempat sesudah hook. Lihat peringatan di hasil render |
