# 07b · Memakai TravelCut dari browser

Semua langkah utama bisa dikerjakan dari browser: membuat proyek, menjalankan tahap, memantau
progres, melihat klip dan scene, dan mengubah pengaturan. Jalankan dulu servernya:

```bash
travelcut-server
```

Lalu buka `http://localhost:8080`. Untuk membuka dari HP, lihat
[07a-server.md](07a-server.md) dan bagian [Pengaturan](#pengaturan) di bawah.

Di setiap halaman ada tombol **?** di kanan atas. Tombol itu membuka panduan ini tepat di bagian
yang sesuai. Kata bergaris titik-titik, misalnya *proxy*, menampilkan artinya saat ditunjuk.
Klik kata itu untuk membuka [glosarium](07b-glosarium.md).

## Tur pertama

Saat TravelCut pertama kali dibuka, muncul tur singkat empat langkah:

1. **Selamat datang**: apa saja yang dikerjakan TravelCut.
2. **Cek sistem**: hasil pemeriksaan ffmpeg, ImageMagick, Ollama, model, dan GPU, sama seperti
   `travelcut doctor`. Yang merah harus diperbaiki dulu; setiap baris menyebut caranya.
3. **Musik**: lokasi folder lagu (`music/library` di folder data). Video tetap bisa dibuat
   tanpa lagu. Cara menambah lagu ada di [05-musik-render.md](05-musik-render.md).
4. **Proyek contoh**: membuat proyek berisi 3 klip **fiktif** buatan komputer (pola warna dan
   nada), sehingga Anda bisa mencoba semua tombol tanpa memakai footage pribadi. Jika di folder
   tempat server dijalankan ada folder `samples/` berisi video, tur menawarkan memakainya juga
   (hanya dibaca).

Tur bisa dilewati, dan bisa dibuka lagi dari **Pengaturan → Tampilan → Buka tur pertama lagi**.

## Dashboard

Halaman **Proyek** menampilkan semua proyek, yang terbaru di atas. Setiap kartu menunjukkan:

- tema dan status proyek (Rencana, Diedit, Siap upload, …);
- progres jika sedang diproses;
- kotak **Langkah berikutnya**, yang menyebut satu hal yang perlu dikerjakan sekarang, lengkap
  dengan tombolnya. Misalnya "Proses semua tahap" untuk proyek baru, atau "Ubah status ke Siap
  upload" setelah semua tahap selesai.

**Membuat proyek baru:**

1. Klik **+ Proyek baru**.
2. Isi nama, misalnya "Pantai Juli 2026". ID proyek dibuat otomatis (`pantai-juli-2026`).
3. Klik **+ Pilih folder** dan pilih folder footage di komputer yang menjalankan server. Boleh
   lebih dari satu folder, misalnya folder kamera dan folder HP. Folder footage hanya dibaca.
4. Pilih tema, centang **Trip santai** jika tidak memakai shot list, lalu **Buat proyek**.

Proyek yang dihapus masuk ke **Tempat sampah** di bawah daftar dan bisa dipulihkan.

## Pipeline

Halaman Pipeline adalah halaman utama sebuah proyek. Di sini Anda menjalankan dan memantau
tahap-tahap pemrosesan:

| Tahap | Isi |
| --- | --- |
| Impor footage | Membaca klip, mengurutkan menurut waktu rekam, membuat proxy |
| Transkripsi | Ucapan menjadi teks dengan waktu per kata |
| Analisis | Scene, skor, dan masalah kualitas (goyang, gelap, angin) |
| Rencana edit | AI menyusun urutan potongan per bagian cerita |
| Musik | Lagu untuk tiap bagian |
| Render | Video jadi dan subtitle |
| Thumbnail | 3 pilihan thumbnail |
| Judul & deskripsi | Judul, deskripsi, tag, chapter |
| Pemeriksa kualitas | Cek terhadap standar channel |

- **Jalankan** di sebuah tahap menjalankan pipeline sampai tahap itu. Tahap sebelumnya yang
  belum selesai ikut dijalankan.
- **Ulangi** menjalankan ulang tahap yang sudah selesai, misalnya setelah mengubah kamus istilah
  atau pengaturan. Hasil lama diganti.
- Saat ada pekerjaan berjalan, kotak di atas menunjukkan tahap, persentase, pesan, dan
  **perkiraan sisa waktu**. Perkiraan dihitung dari kecepatan sejauh ini, jadi di awal masih
  kasar.
- Kartu **Menunggu jawaban Claude** muncul saat pipeline berhenti di tugas premium (rencana edit,
  judul, teks thumbnail). Salin paket prompt ke chat Claude, tempel jawabannya, dan pipeline
  lanjut sendiri. Langkah lengkapnya ada di [12-pembagian-llm.md](12-pembagian-llm.md).
- **Batalkan** menghentikan pekerjaan di titik aman. Hasil tahap yang sudah selesai tetap
  tersimpan.
- Anda boleh menutup browser atau mematikan layar HP: pekerjaan tetap berjalan di server. Jika
  server dihentikan, pekerjaan dilanjutkan saat server dijalankan lagi.
- **Log proses** menampilkan catatan lengkap dari `work/<proyek>/logs/`. Lampirkan isinya
  saat melaporkan masalah, atau buat paket diagnosis.
- Setelah render, video preview dan video akhir bisa ditonton dan diunduh di halaman ini.
- **Status proyek** (kanan atas) bisa diubah langsung: Rencana, Direkam, Diedit, Siap upload,
  Terjadwal, Tayang. *Siap upload* dan *Terjadwal* hanya bisa dipilih jika laporan pemeriksa
  kualitas terbaru tidak punya temuan merah; jika ditolak, pesannya menyebut apa yang harus
  dilakukan.

Hanya satu pekerjaan berjalan dalam satu waktu. Pekerjaan proyek lain menunggu giliran
(status *Antri*).

Tab **Narasi & Warna** di sebuah proyek dipakai untuk merekam narasi sendiri dan menyamakan warna
footage dari beberapa kamera. Menu **Brand** di atas menyimpan logo, intro, outro, dan font
channel. Keduanya dijelaskan di [13-audio-warna-brand.md](13-audio-warna-brand.md).

## Klip & Scene

Tab **Klip & Scene** menampilkan hasil tahap Impor, Transkripsi, dan Analisis:

- **Daftar klip** di kiri (di HP: di atas, bisa digeser). Setiap klip menampilkan durasi dan
  jumlah masalah kualitas.
- **Pemutar video** memutar proxy klip yang dipilih. Footage asli tidak diubah.
- **Transkrip**: klik waktu atau kata untuk melompat ke saat itu di video. Kata yang sedang
  diucapkan ditebalkan.
- **Scene**: setiap scene punya keyframe, kategori shot, skor **Indah**, **Keluarga**, dan
  **Momen** (0–10), deskripsi dari AI, dan masalah kualitas (kuning = ringan, merah = berat).
  Klik gambar scene untuk memutar videonya dari awal scene. Pilihan **Tampilkan** menyaring
  scene yang bermasalah atau berbintang.

Deskripsi dari AI kadang keliru, terutama dengan model kecil. Anggap sebagai petunjuk, bukan
kebenaran. Cara membaca skor dan masalah kualitas ada di [03-analisis.md](03-analisis.md).

## Pengaturan

- **Tampilan**: tema terang, gelap, atau ikuti sistem; ukuran teks (normal, besar, sangat
  besar); membuka tur pertama lagi. Pilihan ini disimpan di browser.
- **Buka dari HP**: dalam mode LAN, tampil dua QR. QR pertama untuk mengunduh sertifikat (sekali
  saja per HP), QR kedua untuk membuka TravelCut. QR kedua berisi token; jangan dibagikan.
  Langkah lengkapnya ada di [07a-server.md](07a-server.md).
- **Cek sistem**: sama dengan `travelcut doctor`. Klik **Periksa ulang** setelah memperbaiki
  sesuatu.
- **Model AI**: siapa yang mengerjakan tugas premium (Claude lewat tempel manual, atau model lokal),
  alamat Ollama, model cadangan, dan model per tugas. Komputer tanpa GPU besar sebaiknya memakai
  model 7B, misalnya `ollama:qwen2.5:7b`. Lihat [12-pembagian-llm.md](12-pembagian-llm.md).
- **Transkripsi**, **Render**, **Server**: isi `config.yaml` yang paling sering diubah. Bagian
  Server baru berlaku setelah `travelcut-server` dijalankan ulang.
- **Lanjutan: gaya video**: isi `style.yaml` (warna, font, subtitle, thumbnail) dalam bentuk
  JSON.

Setiap penyimpanan diperiksa dulu. Jika ada nilai yang salah, pesan menyebut bagian mana, dan
tidak ada yang disimpan. File lama disimpan sebagai `config.yaml.bak` atau `style.yaml.bak`.
Komentar di file YAML tidak ikut tersimpan.

## Di HP dan layar kecil

Semua halaman bisa dipakai di HP (lebar 375 piksel ke atas). Tombol dibuat besar agar mudah
disentuh. Daftar klip berubah menjadi baris yang bisa digeser ke samping. Jika sambungan ke
server terputus, misalnya karena HP keluar dari Wi-Fi, muncul tulisan **Terputus, menyambung
ulang…**, dan halaman menyambung lagi otomatis.

## Kalau ada masalah

| Masalah | Penyebab dan solusi |
| --- | --- |
| "Tidak bisa menghubungi travelcut-server" | Server berhenti. Jalankan lagi `travelcut-server`, lalu muat ulang halaman |
| "Butuh token" | Mode LAN: buka tautan bertoken atau pindai QR di Pengaturan, lalu muat ulang |
| Tombol Jalankan tidak bisa diklik | Proyek sedang diproses. Tunggu, atau Batalkan dulu |
| "Menunggu program TravelCut lain selesai memproses proyek ini" | Perintah `travelcut` di terminal sedang memproses proyek yang sama. Pekerjaan di server mulai sendiri setelah perintah itu selesai, atau klik Batalkan |
| Video tidak bisa diputar | Proxy belum dibuat atau terhapus. Ulangi tahap Impor footage |
| Halaman masih tampilan lama setelah update | Muat ulang paksa (Ctrl+Shift+R) |
| Pengaturan tidak tersimpan | Baca pesan merahnya: menyebut kolom yang salah. Perbaiki lalu simpan lagi |
