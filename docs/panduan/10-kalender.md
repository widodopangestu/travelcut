# 10 · Kalender konten dan ritme santai

Kalender membantu keluarga Anda tetap rutin mengunggah video **tanpa** membuat liburan terasa
seperti kerja. Ritme bawaannya: satu video panjang tiap 2 minggu (tayang hari Sabtu), ditambah
3 Shorts. Semua angka bisa diubah, dan pengingatnya selalu berbahasa santai.

> Liburan tetap nomor satu. Kamera cukup sekitar 2 jam per hari, anak yang sedang tidak mau
> direkam tidak dipaksa, dan target berupa **proses** (misalnya 26 video setahun), bukan jumlah
> subscriber.

## Kalender konten

Buka menu **Kalender**. Di bagian atas ada tiga angka:

- **Bank video**: video yang sudah selesai tetapi belum tayang (status *Siap upload*, atau
  *Terjadwal* untuk hari ini dan seterusnya).
- **Jadwal tayang berikutnya**: hari tayang terdekat menurut ritme, dan video yang mengisinya.
- **Tayang tahun ini**: jumlah video panjang yang sudah tayang dibanding target setahun.

Di bawahnya ada tiga tampilan:

| Tampilan | Isinya |
| --- | --- |
| **Bulan** | Kalender bulanan: slot tayang (▶), trip (⛰), dan video yang tayang (✓). Daftar agenda di bawahnya memuat keterangan lengkap. Tombol ◀ ▶ berpindah bulan. |
| **Papan status** | Satu kolom per status, dari Rencana sampai Tayang. Geser kartu ke kolom lain, atau ubah status lewat menu di kartu (lebih mudah di HP). Tombol *Atur jadwal & tipe trip* mengisi tanggal trip, tanggal tayang, dan tipe trip. |
| **Jam kerja** | Grafik jam kerja manual per video dengan garis target, tabel angkanya, dan formulir untuk mencatat kerja di luar TravelCut. |

Dashboard juga menampilkan bank video, jadwal tayang berikutnya, dan dua pengingat teratas.

## Status proyek

| Status | Artinya |
| --- | --- |
| Rencana | Trip direncanakan, atau footage baru disalin |
| Sudah direkam | Footage sudah ada, belum diedit |
| Diedit | Sedang menyusun rencana edit, musik, dan render |
| Siap upload | Render akhir lolos pemeriksa kualitas tanpa temuan merah |
| Terjadwal | Siap upload **dan** sudah punya tanggal tayang |
| Tayang | Sudah tayang di YouTube (tanggal tayang terisi otomatis jika kosong) |

*Siap upload* dan *Terjadwal* hanya bisa dipilih jika laporan pemeriksa kualitas terbaru tidak
punya temuan merah. Saat memilih *Terjadwal*, TravelCut menanyakan tanggal tayangnya.

## Bank video dan slot tayang

**Slot tayang** adalah hari tayang menurut ritme (bawaan: Sabtu, tiap 2 minggu). Video yang
dijadwalkan atau tayang sampai 3 hari sebelum atau sesudah slot dianggap mengisi slot itu.

| Tanda slot | Artinya |
| --- | --- |
| ▶ penuh | Sudah ada video (atau sudah terpenuhi, untuk slot yang lewat) |
| ▶ bergaris putus-putus | Masih kosong |

Sebelum video pertama tayang, sebaiknya kumpulkan dulu 3–4 video jadi. Dengan bank seperti itu,
satu minggu yang sibuk atau sakit tidak membuat jadwal berantakan.

## Pengingat lembut

Pengingat muncul di Dashboard dan Kalender, hanya bila berguna:

- bank video kurang dari patokan (bawaan 2);
- footage menunggu lebih dari 3 minggu sejak trip selesai;
- tanggal tayang sudah lewat tetapi statusnya masih Terjadwal;
- slot tayang dalam seminggu masih kosong;
- dua trip terakhir sama-sama syuting penuh;
- sudah sekitar 3 bulan sejak evaluasi keluarga terakhir.

Pengingat tidak pernah berwarna merah dan tidak menghitung "utang" video. Melewatkan satu slot
itu wajar.

### Notifikasi

Di **Pengaturan → Waktu kerja & pengingat**, centang *Notifikasi pengingat lembut* lalu izinkan
notifikasi di browser. TravelCut lalu menampilkan **paling banyak satu notifikasi per hari**,
hanya pukul 07.00–21.00, dan pengingat yang sama tidak diulang dalam 3 hari. Notifikasi hanya
bisa dari `http://localhost` atau mode LAN dengan HTTPS (lihat 07a-server.md), dan muncul selama
TravelCut terbuka di browser atau terpasang sebagai aplikasi.

## Tipe trip: syuting penuh atau santai

- **Syuting penuh**: shot list lengkap untuk video panjang.
- **Santai**: shot list ringkas untuk Shorts saja (atau tanpa kamera sama sekali).

Ritme yang dianjurkan adalah bergantian: satu trip syuting penuh, lalu satu trip santai. Tipe
trip bisa diubah kapan saja lewat *Atur jadwal & tipe trip* di Papan status, atau di CLI dengan
`travelcut schedule <proyek> --tipe santai`.

## Waktu kerja

TravelCut mencatat waktu kerja dengan dua cara:

1. **Otomatis**: saat halaman proyek terbuka **dan** dipakai (ada klik, ketik, atau gulir dalam
   2 menit terakhir, atau video sedang diputar), menitnya dicatat di langkah kerja yang sesuai:

   | Halaman | Langkah |
   | --- | --- |
   | Rencana Rekam | Rencana rekam |
   | Evaluasi | Malam hari |
   | Klip & Scene | Cek klip & scene |
   | Biaya, Nilai Anak | Narasi, musik & biaya |
   | Pipeline | Mengikuti status: rencana edit (Diedit), publikasi (Siap upload/Terjadwal), dst. |

2. **Manual**: kerja di luar TravelCut (rekam narasi, upload di YouTube Studio, balas komentar)
   dicatat lewat formulir di tab **Jam kerja**, atau `travelcut worklog <proyek> <langkah> <menit>`.

Rata-rata jam kerja dihitung dari video yang sudah **tayang**, supaya video yang masih dikerjakan
tidak menurunkan angkanya. Targetnya ≤ 4 jam per video. Waktu proses komputer (render, transkripsi)
dicatat terpisah dan tidak dihitung sebagai kerja Anda.

Pencatatan otomatis bisa dimatikan di **Pengaturan → Waktu kerja & pengingat**. Datanya
tersimpan di `worklog.json` proyek, hanya di komputer ini.

## Evaluasi 3 bulanan

Tiap 3 bulan, luangkan sekitar 15 menit untuk ngobrol bersama keluarga. Buka **Kalender →
Evaluasi 3 bulanan**. Halaman itu menampilkan ringkasan periode: jumlah video tayang, slot
tayang yang terpenuhi, total jam kerja, rata-rata per video, dan jumlah trip. Lalu jawab:

1. Membuat video liburan masih menyenangkan? (ya / lumayan / tidak)
2. Apa yang mau dipertahankan?
3. Apa yang mau diubah?

Jawaban disimpan di `data/reviews.json` di folder data TravelCut. Jawaban ini tidak dikirim ke
AI dan tidak ikut paket diagnosis. Jika jawabannya *lumayan* atau *tidak*, coba ringankan
ritmenya: kurangi target di Pengaturan, atau jadikan trip berikutnya trip santai.

## Mengatur ritme

**Pengaturan → Ritme konten** (atau bagian `calendar:` di `config.yaml`):

| Pengaturan | Bawaan | Artinya |
| --- | --- | --- |
| Satu video panjang tiap | 2 minggu | Panjang siklus (1–4 minggu) |
| Hari tayang | Sabtu | Hari slot tayang |
| Shorts per siklus | 3 | Patokan jumlah Shorts |
| Target video setahun | 26 | Dipakai untuk "Tayang tahun ini" |
| Patokan bank video | 2 | Pengingat jika video siap tayang kurang dari ini |
| Target jam kerja per video | 4 | Garis target di grafik jam kerja |

Di `config.yaml` juga ada `stale_footage_days` (bawaan 21), `review_every_days` (bawaan 90), dan
`cycle_start`. Isi `cycle_start` dengan satu tanggal tayang (misalnya `"2027-01-02"`) jika slot
perlu digeser seminggu.

## Lewat CLI

```bash
travelcut calendar                          # bank video, slot tayang, agenda, pengingat
travelcut calendar --bulan 2027-01          # bulan lain
travelcut calendar --json                   # termasuk jam kerja per video
travelcut schedule pantai-juli --trip-mulai 2026-07-04 --trip-selesai 2026-07-05 --tipe santai
travelcut schedule pantai-juli --tayang 2026-07-18
travelcut status pantai-juli terjadwal --tanggal 2026-07-18
travelcut review                            # ringkasan periode dan evaluasi sebelumnya
travelcut review --seru lumayan --pertahankan "trip santai" --ubah "kamera 1 jam per hari"
```

## Kalau ada masalah

| Pesan atau gejala | Yang perlu dilakukan |
| --- | --- |
| "Status terjadwal butuh tanggal tayang" | Isi tanggal tayang saat memilih Terjadwal, atau tambahkan `--tanggal` di CLI. |
| "Status siap_upload butuh hasil pemeriksa kualitas terbaru" | Jalankan dulu tahap Pemeriksa kualitas (`travelcut check <proyek>`) dan perbaiki temuan merah. |
| Kartu tidak pindah saat digeser di HP | Di HP, ubah status lewat menu di kartu. |
| Notifikasi tidak muncul | Pastikan izin notifikasi diberikan, TravelCut dibuka dari localhost atau HTTPS, dan saat ini bukan pukul 21.00–07.00. Pengingat hanya sekali sehari. |
| Jam kerja otomatis tidak bertambah | Periksa **Pengaturan → Catat waktu kerja otomatis**. Halaman yang dibiarkan tanpa disentuh lebih dari 2 menit tidak dihitung. |
| Tanggal "hari ini" terasa salah | Kalender memakai tanggal di perangkat yang membuka TravelCut. Periksa jam dan zona waktu perangkat itu. |
