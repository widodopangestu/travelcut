# 08 · Saran pengambilan footage

Video yang bagus dimulai dari footage yang lengkap. TravelCut membantu di tiga saat:

1. **Sebelum berangkat**: membuat *shot list*, daftar shot yang perlu direkam per hari.
2. **Di lokasi**: mencentang shot di HP, juga tanpa sinyal.
3. **Malam hari**: mengecek footage hari itu dan memberi saran untuk besok.

## Membuat shot list

Buka proyek, lalu tab **Rencana Rekam**.

1. Isi **brief trip**:
   - tujuan, tanggal mulai, dan lama trip;
   - anggota keluarga dengan perannya (Ayah, Ibu, Kakak, Adik) dan umurnya;
   - aktivitas yang direncanakan;
   - peralatan;
   - catatan lokasi.
2. Tekan **Simpan brief**, lalu **Buat shot list**.
3. Tunggu sebentar. Dengan AI butuh sekitar 1–3 menit (lebih cepat jika Ollama memakai GPU);
   dengan pilihan **Tanpa AI** hasilnya langsung muncul. Jika AI terlalu lama atau gagal,
   shot list dari template tetap dibuat dan halaman menjelaskan sebabnya.

Cara TravelCut menyusun shot list:

- Shot list diambil dari template tema proyek (pantai atau pegunungan).
- Template dilengkapi jenis tempatnya:
  - pantai: pasir putih, tebing, muara;
  - pegunungan: kebun teh, curug, danau, camping, bukit sunrise, kawah.
- Jenis tempat dipilih otomatis dari aktivitas dan catatan. Anda juga bisa mencentangnya sendiri.
- AI menyesuaikan deskripsi dengan keluarga Anda. Contohnya, "Kakak berlari ke ombak" kalau ada
  anggota berperan Kakak.

Setiap shot punya:

- **Prioritas**:
  - **wajib**: video sulit jadi tanpa shot ini;
  - **bagus**: menambah cerita;
  - **opsional**: kalau sempat.
- **Jenis shot**, misalnya establishing, reaksi, detail, atau kuliner (lihat Glosarium).
- **Durasi minimal** dan **orientasi**: horizontal untuk video utama, vertikal untuk Shorts.
- **Tips merekam**: posisi kamera, cahaya, dan suara.

Catatan penting:

- **Trip santai** hanya mendapat shot list pendek (maksimal 12 shot) untuk Shorts vertikal.
- Mengubah shot list:
  - Anda bisa mengubah deskripsi dan tips, menambah shot sendiri, dan menghapus shot yang bukan
    wajib;
  - tekan **Simpan perubahan** setelahnya;
  - shot wajib dari template tidak bisa dihapus, tetapi kata-katanya boleh diubah.
- **Catatan lokasi** adalah satu-satunya sumber fakta tempat (harga tiket, jam buka, nama spot).
  TravelCut tidak pernah menambah fakta lain, dan shot list yang menyebut harga atau jam yang
  tidak ada di catatan Anda ditolak.
- **Nama keluarga** hanya disimpan di komputer ini. AI hanya menerima peran dan umur.
- Jika brief diubah setelah shot list dibuat, halaman memberi tanda. Tekan **Buat ulang shot
  list**:
  - centang yang sudah ada tetap dibawa;
  - versi lama disimpan sebagai `shotlist.prev.json`.
- **Unduh checklist** menyimpan shot list sebagai file teks untuk dicetak atau dibagikan.

Dari terminal:

```bash
travelcut shotlist --contoh-brief > brief.yaml   # contoh isi brief (data fiktif), lalu ubah
travelcut shotlist pantai-juli --brief brief.yaml
travelcut shotlist pantai-juli --tanpa-ai        # template saja, tanpa Ollama
travelcut shotlist pantai-juli --tampil          # tampilkan shot list beserta centangnya
travelcut shotlist pantai-juli --ulang           # buat ulang walau brief tidak berubah
```

### Belajar dari video sebelumnya

Saat status proyek diubah ke **Tayang**, TravelCut mencatat jenis shot yang benar-benar dipakai
di video akhir. Catatan ini disimpan di `<DATA>/data/shot_history.json`. Shot list trip berikutnya
dengan tema yang sama memakainya, misalnya untuk menambah shot reaksi jika video-video sebelumnya
kekurangan shot reaksi.

### Template sendiri

Template bawaan ada di `<DATA>/data/shot_templates/`. Anda bisa menambah atau mengubahnya:

- File dengan nama yang sama di folder itu dipakai menggantikan template bawaan.
- Formatnya dicek saat dipakai. Pesan error menyebut bagian yang salah.

## Memasang aplikasi di HP

Mode Di Lokasi bisa dibuka tanpa sinyal jika TravelCut dipasang sebagai aplikasi di HP (PWA).

1. Jalankan server dalam mode LAN dan pasang sertifikat CA di HP (lihat
   [07a-server.md](07a-server.md), bagian "Membuka dari HP"). Tanpa sertifikat CA, HP tidak
   mengizinkan mode offline.
2. Buka tautan bertoken dari komputer di Chrome HP.
3. Pilih menu **⋮ → Instal aplikasi** (atau **Tambahkan ke layar utama**). Di iPhone, pakai
   Safari, lalu **Bagikan → Tambahkan ke Layar Utama**.
4. Buka **Rencana Rekam → Buka mode Di Lokasi** sekali saat masih di Wi-Fi rumah. Shot list
   tersimpan di HP.

Setelah itu ikon TravelCut di layar utama bisa dibuka di pantai atau gunung tanpa sinyal.

## Mode Di Lokasi

- **Centang** shot yang sudah direkam.
- **Tambah catatan** jika perlu, misalnya "ombak terlalu besar, coba sore".
- Pilih **Hari** di atas. Hari ini dipilih otomatis.
- **WAJIB** = jangan sampai terlewat.
- Bilah status:
  - **Tersimpan di server**: aman;
  - **Offline · tersimpan di HP**: tidak ada sinyal, centang tetap aman;
  - **Belum terkirim**: dikirim otomatis saat ada sinyal. Tekan **Kirim sekarang** kalau
    tidak mau menunggu.
- Jika HP lain mengubah shot yang sama lebih baru, muncul pesan kuning. Perubahan terbaru yang
  dipakai.
- Baca **Keselamatan** sebelum mulai. Keluarga lebih penting daripada footage.

## Evaluasi malam hari

Setiap malam, cek apakah footage hari itu sudah cukup:

1. Salin footage hari itu ke folder footage proyek. File asli tidak pernah diubah.
2. Buka tab **Pipeline**, jalankan sampai **Analisis**: tekan "Hanya analisis" di Langkah
   berikutnya.
3. Buka tab **Evaluasi**, tekan **Evaluasi footage**.

Laporan berisi:

- **Ringkasan**: berapa shot wajib sudah terpenuhi.
- **Saran untuk hari berikutnya**: hal yang paling penting direkam besok.
- **Perlu diulang**: shot yang ada tetapi kurang bagus, beserta alasannya. Contohnya "goyang
  berat", "hanya 3 detik, butuh minimal 8", atau "direkam vertikal, butuh horizontal".
- **Belum ada**: shot dari hari yang sudah lewat yang tidak ditemukan.
- **Dicentang di lokasi, belum ditemukan**: Anda mencentangnya, tetapi footage-nya tidak
  ditemukan. Mungkin belum disalin, atau kameranya punya jam yang salah (lihat `travelcut
  clock`).
- **Keseimbangan jenis shot**: misalnya "shot reaksi baru 5%, idealnya minimal 15%".

Cara pencocokan:

- Scene dicocokkan berdasarkan hari rekam, jenis shot, durasi, orientasi, dan kualitas.
- Dengan AI, deskripsi scene juga dibandingkan dengan deskripsi shot.
- Tanpa AI, cara ini lebih cepat tetapi hanya melihat jenis shot.
- Hari rekam dihitung dari jam kamera dan zona waktu di brief (WIB, WITA, atau WIT).

Dari terminal:

```bash
travelcut gaps pantai-juli             # laporan sebagai teks, juga di work/pantai-juli/gap_report.md
travelcut gaps pantai-juli --tanpa-ai
travelcut gaps pantai-juli --json
```

Status setiap shot (sudah ada, perlu diulang, belum) juga terlihat di mode Di Lokasi esok paginya.

## Jika ada masalah

| Pesan | Yang perlu dilakukan |
|---|---|
| "Brief trip … belum diisi" | Isi brief di Rencana Rekam, atau `travelcut shotlist <proyek> --brief brief.yaml`. |
| "Belum ada template shot list untuk tema \"lainnya\"" | Template baru ada untuk pantai dan pegunungan. Buat proyek dengan `--tema pantai` atau `--tema pegunungan`, atau tambahkan template sendiri. |
| "AI belum berhasil menyesuaikan shot list …" | Shot list dari template tetap dibuat. Cek Ollama dengan `travelcut doctor`, lalu buat ulang jika ingin versi AI. |
| "Shot list sudah diubah di perangkat lain" | Muat ulang halaman, lalu ulangi perubahan Anda. |
| "Footage belum dianalisis" | Jalankan Pipeline sampai Analisis dulu. |
| Mode Di Lokasi tidak bisa dibuka tanpa sinyal | Pastikan sertifikat CA terpasang dan halaman sudah pernah dibuka saat ada sinyal. |
