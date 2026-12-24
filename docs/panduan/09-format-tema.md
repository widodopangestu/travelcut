# 09 · Format video dan tema

Dari satu trip, TravelCut bisa membuat beberapa video sekaligus: video panduan untuk channel,
ditambah 3 Shorts vertikal untuk YouTube Shorts. Halaman ini menjelaskan format video, Shorts,
kartu biaya dan nilai anak, Perpustakaan Lokasi, jam matahari, dan cara mengubah template format.

## Format video

Setiap proyek punya satu **format utama** dan boleh punya **format tambahan**. Format bawaan:

| Format | Rasio | Durasi | Untuk apa |
| --- | --- | --- | --- |
| **Panduan Keluarga** | 16:9 | ±12 menit | Video utama: rute, persiapan, spot, kuliner, rekap biaya, kesan. |
| **Petualangan Keluarga** | 16:9 | ±15 menit | Cerita perjalanan yang lebih panjang dengan momen puncak. |
| **Sinematik** | 16:9 | ±3 menit | Video pendek berisi pemandangan dan suasana, sedikit bicara. |
| **Peringkat versi Anak** | 16:9 | ±10 menit | Anak-anak memberi nilai tiap tempat, ditutup dengan juaranya. |
| **Shorts** | 9:16 | ±45 detik (maks. 60) | 3 video vertikal dari momen terbaik. |

Durasi akhir boleh meleset ±15% dari target, dan tiap bagian ±20%. Jika footage sedikit, target
diturunkan otomatis agar video tidak diisi gambar yang kurang bagus.

**Memilih format di GUI:** buka proyek, lalu tab **Pipeline**. Di kotak **Video yang dibuat**,
centang format tambahan, misalnya **+ Shorts**. Daftar di bawahnya menunjukkan setiap video
(Shorts 1, Shorts 2, Shorts 3), apakah rencananya sudah ada, dan hasil rendernya.

**Memilih format di CLI:**

```
travelcut new pantai-juli -i /media/kamera --tema pantai --tambahan shorts
travelcut run pantai-juli                       # semua video: panduan + 3 Shorts
travelcut render pantai-juli --format shorts    # hanya ketiga Shorts
travelcut render pantai-juli --format shorts-2  # hanya Short kedua
travelcut check pantai-juli --format shorts-1
travelcut plan-edit pantai-juli --format shorts-3
```

File tiap video diberi nama sesuai formatnya, misalnya `edit_plan.shorts-1.json`,
`output/pantai-juli.shorts-1.mp4`, dan `quality_report.shorts-1.json`.

## Shorts

TravelCut memilih momen untuk ketiga Shorts dalam satu kali tanya ke AI. Setiap Short punya:

- **hook** (±20%): momen paling menarik, dari klip yang berbeda untuk tiap Short;
- **isi** (±65%): momen di dekatnya, berurutan menurut waktu;
- **penutup** (±15%): gambar tenang dan indah.

Jika AI tidak tersedia atau jawabannya salah 4 kali, momen dipilih otomatis tanpa AI. Short yang
sudah valid (misalnya sudah Anda ubah dengan `plan-edit`) tidak ditimpa, kecuali tahap rencana
diulang dari awal: `travelcut run <proyek> --from plan`.

### Crop 9:16 yang mengikuti orang

Klip horizontal harus dipotong agar pas di layar HP. TravelCut mencari orang di gambar memakai
model deteksi orang (OpenCV), lalu menggeser bingkai pelan-pelan mengikuti mereka. Pergeseran
dibatasi agar tidak membuat pusing.

- Jika tidak ada orang, bingkai diam di tengah.
- Jika model belum diunduh, bingkai juga di tengah, dan peringatan muncul di hasil render dan
  di `travelcut doctor` (kuning, bukan merah: Shorts tetap jadi).

**Mengunduh model deteksi orang** (sekali saja, ±30 MB):

1. Unduh dan ekstrak
   `http://download.tensorflow.org/models/object_detection/ssd_mobilenet_v1_coco_2017_11_17.tar.gz`.
2. Ambil file `frozen_inference_graph.pb` dari dalamnya, ganti namanya menjadi
   `ssd_mobilenet_v1_coco_2017_11_17.pb`.
3. Unduh `ssd_mobilenet_v1_coco_2017_11_17.pbtxt` dari repositori opencv_extra
   (`https://raw.githubusercontent.com/opencv/opencv_extra/4.x/testdata/dnn/ssd_mobilenet_v1_coco_2017_11_17.pbtxt`).
4. Taruh kedua file di folder `models` di folder data TravelCut (lihat `travelcut doctor` untuk
   lokasinya), lalu jalankan `travelcut doctor` sampai baris "Model deteksi orang" hijau.

Nama file dan ambang keyakinan bisa diubah di bagian `shorts:` pada `config.yaml`.

## Biaya Perjalanan

Buka proyek, lalu tab **Biaya**.

1. Tambahkan setiap biaya: kategori (Transportasi, Penginapan, Tiket masuk, Makan, Lain-lain),
   keterangan, dan jumlah dalam rupiah. Jumlah adalah total untuk biaya itu, bukan harga per orang.
2. Isi **jumlah orang** agar kartu menampilkan biaya per orang.
3. **Catatan di kartu** muncul kecil di bawah total, misalnya "harga Juli 2026".
4. Tekan **Simpan biaya**.

Pratinjau di sebelah kanan sama dengan kartu di video. Kartu muncul di bagian **rekap** pada
video panduan (bagian ini diatur di template format). Matikan **Tampilkan sebagai kartu di
video** jika tidak ingin menampilkannya. Hanya angka dari Anda yang dipakai; AI tidak pernah
menambah atau menebak harga.

## Nilai dari Anak-Anak

Buka proyek, lalu tab **Nilai Anak**. Setelah trip, tanyakan ke setiap anak:

- **Seru**: seberapa menyenangkan (1–5);
- **Makanan**: seberapa enak (1–5);
- **Pemandangan**: seberapa indah (1–5);
- **Capek**: seberapa lelah (1–5). Nilai ini ditampilkan tetapi tidak masuk nilai rata-rata.

Tulis juga **kata mereka sendiri** (maks. 160 huruf). Pakai panggilan seperti "Kakak" atau
"Adik", bukan nama asli. Kartu muncul di bagian **penutup**:

- untuk 1–2 anak, kartu berisi nilai dan kutipan;
- untuk 3–4 anak, hanya nilainya agar tetap terbaca;
- lebih dari 4 anak diringkas menjadi "dan N anak lainnya".

Format **Peringkat versi Anak** cocok untuk video yang seluruh ceritanya tentang nilai mereka.

## Perpustakaan Lokasi

Menu **Lokasi** menyimpan catatan Anda tentang tempat wisata, untuk dipakai lagi di trip
berikutnya:

- titik di peta (lintang dan bujur);
- daerah dan waktu tempuh;
- tiket dan fasilitas;
- apakah ramah anak dan bisa stroller;
- catatan keamanan.

Cara memakainya:

1. Tekan **+ Lokasi**, isi nama dan tema.
2. Klik peta untuk mengisi lintang dan bujur, atau ketik manual (misalnya dari Google Maps:
   klik kanan titik, salin angkanya).
3. Tekan **Simpan semua lokasi**.

Peta memakai OpenStreetMap dan butuh internet. Tanpa internet, peta tidak muncul tetapi semua
isian tetap bisa diubah. Data lokasi disimpan di komputer Anda (`data/locations.json`) dan tidak
pernah dikirim ke AI sebagai fakta baru; AI hanya memakai catatan yang Anda tulis.

## Jam matahari dan golden hour

Pilih lokasi di **brief trip** (tab Rencana Rekam, kolom **Lokasi dari Perpustakaan Lokasi**).
Jika lokasi punya titik peta, shot list menampilkan untuk setiap hari trip:

- jam matahari terbit dan terbenam;
- **golden hour** pagi dan sore, waktu cahaya hangat untuk pemandangan dan foto keluarga;
- **blue hour** sebelum terbit dan setelah terbenam.

Jam-jam ini juga muncul di mode **Di Lokasi** di HP. Halaman Lokasi menampilkannya untuk tanggal
mana pun. Jam dihitung di komputer Anda dengan rumus NOAA, tanpa internet, dengan selisih sekitar
±2 menit (perhitungan ini mengabaikan bukit dan gunung di sekitar lokasi). Zona waktu diambil
dari brief (WIB, WITA, atau WIT).

## Warna pantai dan pegunungan

Warna video menyesuaikan tema proyek:

- **pantai_cerah**: warna lebih cerah dan sedikit hangat;
- **gunung_sejuk**: kontras sedikit naik dan warna sedikit lebih dingin.

Proyek bertema "lainnya" tidak diberi warna tambahan.

## Mood musik

Selain mood lama, format baru memakai tiga mood baru:

- **haru**: penutup yang menyentuh;
- **epik**: pemandangan besar, format Sinematik;
- **energik**: Shorts.

Tambahkan mood ini di `moods` lagu pada perpustakaan musik agar lagu bisa dipilih (lihat
panduan 05). Jika belum ada lagu dengan mood itu, bagian tersebut memakai lagu dengan mood lain,
dan tahap Musik memberi peringatan.

## Template format

**Pengaturan → Template format video** mengatur setiap format:

- nama dan target durasi;
- **durasi maksimum** (rencana yang lebih panjang ditolak);
- bagian cerita dan porsinya (jumlahnya harus 100%);
- bagian opsional;
- mood musik;
- aturan edit untuk AI;
- pola judul untuk metadata YouTube.

Kesalahan langsung ditandai saat Anda mengetik, dan server memeriksanya lagi sebelum menyimpan.
Perubahan disimpan sebagai file sendiri di `data/formats/<id>.yaml`; file bawaan tidak diubah.
**Kembalikan ke bawaan** menghapus file Anda sehingga isi bawaan dipakai lagi. Rencana edit yang
sudah ada tidak berubah; buat ulang dengan tahap Rencana edit jika perlu.

Pengguna lanjutan bisa membuat format baru dengan menyalin file format bawaan ke
`data/formats/<id-baru>.yaml` lalu mengubah `id` dan isinya. Kesalahan struktur dijelaskan saat
format dipakai.

## Kalau ada masalah

| Pesan | Yang harus dilakukan |
| --- | --- |
| "Short 2 belum valid: footage yang cocok belum cukup" | Tambah footage, ubah rencananya dengan `travelcut plan-edit <proyek> --format shorts-2`, atau kurangi jumlah Shorts di template format. |
| "Model deteksi orang belum ada … crop Shorts di tengah" | Unduh model sesuai bagian *Crop 9:16* di atas. |
| "Kartu … tidak ditampilkan: bagian … tidak ada di rencana edit" | Bagian kartu (rekap atau penutup) terhapus dari rencana edit. Tambahkan lagi atau ubah bagian kartu di template format. |
| "Jumlah porsi semua bagian harus 100%" | Sesuaikan porsi bagian di Template format sampai jumlahnya 100%. |
| Peta kosong | Periksa internet. Lintang dan bujur tetap bisa diketik. |
