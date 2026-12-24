# 06 · Thumbnail, judul & deskripsi, backup, dan bersih-bersih

Panduan ini membahas dua tahap terakhir `travelcut run` dan perintah perawatan proyek:

- **thumbnail**: 3 pilihan gambar thumbnail 1280×720.
- **metadata**: 3 pilihan judul, deskripsi lengkap dengan chapter dan kredit musik, serta tag.
- `travelcut backup`: menyalin footage asli ke disk lain dan memeriksa salinannya.
- `travelcut worklog`: mencatat menit kerja manual.
- `travelcut status`, `travelcut clean`, `travelcut archive`: menandai proyek tayang,
  membersihkan file sementara, dan mengarsipkan proyek lama.

## Thumbnail dan metadata

Keduanya berjalan otomatis di akhir `travelcut run pantai-juli`, setelah render. Hasilnya:

| File (di `work/<proyek>/`) | Isi |
| --- | --- |
| `output/<proyek>.<format>.thumb-1.jpg` … `thumb-3.jpg` | 3 thumbnail 1280×720 JPEG, masing-masing di bawah 2 MB |
| `youtube.txt` | Pilihan judul, deskripsi lengkap, dan tag, siap disalin ke YouTube Studio |
| `thumbnails.json`, `youtube.json` | Data yang sama untuk program (jangan diedit manual) |

Di akhir `travelcut run`, lokasi file-file ini ditampilkan.

### Cara thumbnail dibuat

1. Program memilih 3 frame terbaik dari footage yang **benar-benar dipakai** di rencana edit:
   - skor scene (indah, keluarga, momen) paling tinggi;
   - scene yang Anda beri bintang didahulukan;
   - frame buram dan footage bermasalah berat dilewati;
   - frame diusahakan dari bagian cerita dan klip yang berbeda.
2. AI menulis 3 teks pendek (paling banyak `thumbnail.max_words` kata, bawaan 4) dengan gaya
   berbeda: nama tempat atau momen, rasa penasaran, dan manfaat untuk penonton. Nama tempat
   hanya diambil dari kamus istilah (`data/glossary.yaml`). AI tidak boleh mengarang harga atau
   jam buka.
3. ImageMagick (`magick`) menyusun gambarnya dengan 3 tata letak:

| Thumbnail | Tata letak |
| --- | --- |
| 1 | Teks putih besar di kiri bawah dan garis warna aksen di bawah |
| 2 | Teks berwarna aksen di kiri atas |
| 3 | Teks putih di kotak warna utama di kanan |

Warna dan font diambil dari `style.yaml` di folder data:

```yaml
colors:
  primary: "#1E88E5"   # warna kotak di thumbnail 3
  accent: "#FFC107"    # warna teks thumbnail 2 dan garis thumbnail 1
  text: "#FFFFFF"
fonts:
  title: ""            # kosong = DejaVu Sans Bold (Linux) / Arial Bold (Windows, macOS)
thumbnail:
  max_words: 4
```

Font bisa diisi nama font (`magick -list font` menampilkan daftarnya) atau path file `.ttf`.
Pakai hanya font berlisensi bebas (misalnya OFL).

**Thumbnail adalah bahan awal.** Pilih yang paling menarik, lalu rapikan di aplikasi gambar jika
perlu, misalnya menambahkan wajah anak yang ekspresif atau memperbaiki teks.

### Cara judul, deskripsi, dan chapter dibuat

- **Judul**: 3 pilihan, paling banyak 70 karakter, kata kunci (nama tempat) di awal. Jumlah
  karakter tiap judul ditampilkan di `youtube.txt`.
- **Deskripsi** disusun dari:
  1. 2–3 paragraf pembuka dari AI;
  2. **daftar chapter** dari waktu bagian cerita di video hasil render (bukan dari tebakan);
  3. **kredit musik** dari `music/music_library.json` untuk setiap lagu yang dipakai;
  4. kalimat penutup dengan nama channel (`channel_name` di `style.yaml`).
- **Tag**: 8–15 tag huruf kecil, tanpa tanda `#` dan tanpa duplikat, total di bawah 500 karakter.

Aturan chapter mengikuti syarat YouTube:

- chapter pertama selalu `0:00`;
- bab yang lebih pendek dari 10 detik digabung ke bab di dekatnya;
- jika tersisa kurang dari 3 bab, daftar chapter tidak dibuat dan ada catatan di `youtube.txt`.

Chapter diambil dari render akhir. Jika render akhir belum ada, chapter diambil dari render
preview (waktunya sama selama rencana edit tidak berubah). Mengubah rencana edit membuat
thumbnail dan metadata dibuat ulang pada `travelcut run` berikutnya.

Lengkapi `credit` dan `license` setiap lagu di `music_library.json`. Lagu tanpa data itu
diberi catatan di `youtube.txt`.

## Backup footage

Footage liburan tidak bisa direkam ulang. Simpan **minimal 2 salinan** selain di laptop,
misalnya di HDD eksternal dan di tempat lain (NAS atau disk di rumah keluarga).

```bash
travelcut backup pantai-juli --to /media/hdd-eksternal
```

- Semua file dari folder footage proyek disalin ke `/media/hdd-eksternal/pantai-juli/`,
  dengan struktur folder yang sama.
- Setiap file dihitung **checksum SHA-256** saat disalin, lalu salinannya dibaca ulang dan
  dicocokkan. File yang belum cocok tidak pernah dianggap selesai.
- Jika backup terputus, jalankan perintah yang sama lagi: file yang sudah ada dan cocok
  dilewati.
- Footage asli **hanya dibaca**. Program menolak folder tujuan yang berada di dalam folder
  footage.
- Ruang kosong di disk tujuan dicek lebih dulu.

Di Windows (WSL), disk eksternal biasanya ada di `/mnt/d`, `/mnt/e`, dan seterusnya.

Perintah lain:

| Perintah | Fungsi |
| --- | --- |
| `travelcut backup pantai-juli` | Tampilkan status: jumlah salinan, kapan dibuat dan terakhir diperiksa |
| `travelcut backup pantai-juli --verifikasi` | Hitung ulang checksum semua salinan yang tercatat untuk memastikan tidak rusak (disk harus tersambung) |

Peringatan muncul (juga di akhir `travelcut run`) jika:

- footage belum punya 2 salinan;
- ada file footage baru yang belum masuk ke salah satu salinan.

Status backup disimpan di `work/<proyek>/backup.json`.

## Mencatat jam kerja

Untuk mengukur apakah video makin cepat selesai, catat menit kerja manual per langkah:

```bash
travelcut worklog pantai-juli rencana_edit 45
travelcut worklog pantai-juli di_lokasi 120 --tanggal 2026-07-12 --catatan "hari kedua"
travelcut worklog pantai-juli          # ringkasan
```

Langkah yang bisa dipilih (mengikuti alur kerja di DESIGN.md):

| Langkah | Artinya |
| --- | --- |
| `rencana_rekam` | Rencana rekam (brief, shot list) |
| `di_lokasi` | Merekam di lokasi |
| `malam` | Malam hari: salin, backup, proses |
| `klip_scene` | Cek klip & scene |
| `rencana_edit` | Rencana edit |
| `narasi_musik` | Narasi & musik |
| `preview` | Menonton preview & memperbaiki |
| `final` | Render final & pemeriksa kualitas |
| `publikasi` | Publikasi (thumbnail, judul, upload) |
| `sesudah_tayang` | Sesudah tayang (komentar, analitik) |
| `lainnya` | Lainnya |

Ringkasan juga menampilkan waktu proses mesin per tahap. Mulai Fase 10, sebagian jam kerja
dicatat otomatis.

## Status proyek

```bash
travelcut status pantai-juli           # lihat status
travelcut status pantai-juli tayang    # ubah status
```

Status yang bisa dipilih: `rencana`, `direkam`, `diedit`, `siap_upload`, `terjadwal`, `tayang`.
Ingest otomatis mengubah status `rencana` menjadi `direkam`. `siap_upload` dan `terjadwal` baru
bisa dipasang jika pemeriksa kualitas tidak menemukan temuan merah (lihat
[06b-pemeriksa-kualitas.md](06b-pemeriksa-kualitas.md)).

## Membersihkan dan mengarsipkan

Setelah video tayang, file sementara tidak dibutuhkan lagi:

```bash
travelcut clean pantai-juli
```

Yang dihapus (semuanya bisa dibuat ulang): `render/` (segmen render), `proxy/`, `keyframes/`,
dan `tmp/` di dalam `work/<proyek>/`. Ukurannya ditampilkan dan Anda ditanya dulu.
**Footage asli, rencana edit, transkrip, video hasil, thumbnail, dan `youtube.txt` tidak
dihapus.**

Proyek lama bisa dipindahkan ke arsip agar daftar proyek tetap rapi:

```bash
travelcut archive pantai-juli              # bersihkan lalu pindahkan ke <folder data>/archive/
travelcut archive pantai-juli --pulihkan   # kembalikan ke folder kerja
```

| Pilihan | Fungsi |
| --- | --- |
| `--ya` | Tanpa pertanyaan konfirmasi (wajib jika dijalankan dari skrip) |
| `--paksa` | Juga untuk proyek yang belum berstatus `tayang` |

TravelCut **tidak pernah menghapus footage asli**. Menghapus footage dari kartu SD atau laptop
adalah keputusan Anda; lakukan hanya setelah `travelcut backup` menunjukkan 2 salinan yang
sudah diperiksa.

## Masalah yang sering terjadi

| Pesan | Yang harus dilakukan |
| --- | --- |
| `Chapter diambil dari video hasil render, tetapi render ... belum ada` | Jalankan `travelcut render <proyek> --preview` atau `travelcut run <proyek>` |
| `ImageMagick (magick) tidak bisa dijalankan` | Pasang ImageMagick 7 (lihat 01-instalasi.md), lalu `travelcut doctor` |
| `Hanya ada 2 bab; YouTube butuh minimal 3 bab` | Video terlalu pendek atau bagiannya sedikit. Chapter tidak wajib; abaikan atau tambah bagian lewat `plan-edit` |
| `Folder footage ... tidak ditemukan. Sambungkan lagi disk-nya` | Sambungkan kartu SD atau disk berisi footage, lalu ulangi backup |
| `Folder tujuan backup ... akan menulis ke dalam folder footage` | Pilih folder tujuan lain, sebaiknya di disk lain |
| `isinya berubah: ...` saat `--verifikasi` | Salinan rusak. Jalankan `travelcut backup <proyek> --to <folder itu>` lagi; file yang rusak disalin ulang |
| `Ruang di ... tidak cukup` saat backup | Kosongkan disk tujuan atau pakai disk yang lebih besar |
| `belum berstatus tayang` saat clean/archive | Jalankan `travelcut status <proyek> tayang` setelah video tayang, atau tambahkan `--paksa` |
