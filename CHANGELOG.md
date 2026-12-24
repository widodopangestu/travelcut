# Changelog

Format mengikuti [Keep a Changelog](https://keepachangelog.com/id-ID/1.1.0/); versi mengikuti
semantic versioning.

## [Unreleased]

### Transisi dan ucapan palsu
- Rencana edit dari AI tidak lagi melompat: dua potongan berdekatan dari klip yang sama digabung
  otomatis. Jika tidak bisa digabung, atau lompatan dibuat sendiri, `plan-edit` memberi peringatan.
- Prompt `plan_story` versi 3 meminta AI menghindari lompatan seperti itu.
- Perbaikan: kalimat karangan whisper seperti "Jangan lupa like, share, dan subscribe channel ini"
  dan keterangan suara seperti `*musik*` tidak lagi masuk transkrip dan subtitle. Untuk proyek lama,
  jalankan `travelcut run <proyek> --from transcribe`.

### Mode tempel manual
- Jika jawaban Claude terbaca tetapi isinya perlu diperbaiki, `travelcut run`, `travelcut answer
  <proyek>`, dan kartu di halaman Pipeline menampilkan daftar masalahnya. Sebelumnya pesannya sama
  dengan pertanyaan pertama, sehingga jawaban terlihat seperti tidak terbaca.
- Perbaikan: di browser, tombol **Salin prompt** bisa menyalin paket lama setelah jawaban dikirim.

### Dukungan macOS
- TravelCut bisa di-build dan dijalankan di macOS (Apple Silicon) dengan preset baru
  `macos-release`; petunjuk `doctor` dan panduan instalasi memuat perintah Homebrew.
- Font bawaan di macOS: Arial Bold milik sistem.
- `tools/check_forbidden_files.sh` (dan hook pre-commit) jalan di bash 3.2 bawaan macOS.
- Perbaikan: peredam noise narasi (afftdn) hampir tidak bekerja dengan ffmpeg 9 di semua sistem,
  karena ffmpeg mengganti ejaan `RMS trough` menjadi `RMS through` di laporannya.

### Fase 13 – Narasi, warna antar kamera, dan brand channel
- Narasi:
  - direkam di tab baru **Narasi & Warna** (MediaRecorder; butuh https/localhost) atau diunggah
    sebagai file (`travelcut narration import`);
  - dibersihkan dengan afftdn (bawaan, dengan pengukuran lantai noise), arnndn (RNNoise, file
    `.rnnn` milik pengguna di `models/`), atau tanpa peredam, plus high-pass 80 Hz;
  - levelnya disamakan dengan obrolan di klip (median LUFS, dibatasi −30..−12);
  - ditempatkan sebagai segmen `narasi` (intro, rekap biaya, penutup, atau posisi pilihan) dengan
    B-roll otomatis; rencana dirapikan dan divalidasi. Rekaman asli disimpan agar filter bisa
    diganti;
  - perintah `travelcut narration import|list|place|unplace|filter|delete`;
  - schema baru `narration.schema.json`; `edit_plan` mendapat `narration_id`.
- Warna antar kamera:
  - profil RGB per perangkat dari keyframe, dikoreksi ke satu kamera acuan sebelum preset tema;
  - pratinjau sebelum/sesudah;
  - `travelcut color`; schema baru `color_match.schema.json`.
- Brand channel:
  - halaman **Brand** dan folder `<DATA>/brand` (logo, intro, outro, end screen, font);
  - logo/intro muncul sesudah hook; outro menjadi latar end screen; logo juga di thumbnail;
  - font hanya dipakai bila ada file lisensi bebas (OFL, Apache, Ubuntu, Bitstream Vera, MIT,
    CC0) dan ditolak saat unggah, simpan Pengaturan, render, serta `doctor`;
  - `travelcut brand`, `travelcut brand font <file> --lisensi <file>`; media di `/media/_brand/`.
- Pemeriksa kualitas: aturan baru `hook.logo` dan `thumbnail.gaya`.
- Perbaikan: latar end screen yang diburamkan membuat ffmpeg memotong audio video (sejak Fase 6B).
  Render kini diuji agar panjang audio sama dengan panjang video.
- Perbaikan: panjang audio hasil render dikunci ke panjang timeline setelah loudnorm (ffmpeg 6.1
  bisa menggesernya 0,1 detik).
- `kRenderVersion` naik ke 5 (render lama dibuat ulang).
- Panduan baru `docs/panduan/13-audio-warna-brand.md`, termasuk cara memilih font OFL; glosarium
  bertambah 5 istilah.

### Fase 12 – Pembagian kerja LLM dan mode tempel manual
- `LlmRouter` (pengganti `LlmProviders`): setiap tugas AI dipilihkan penyedianya dari
  `llm.routing`.
  - `premium` diarahkan ke `llm.premium_provider`: `manual` (bawaan) atau `none` (model cadangan).
  - `claude_code` dan `anthropic_api` dikenali tetapi ditolak sebagai "belum tersedia"; tidak
    ada dependensi API baru.
- `ManualProvider` (mode tempel manual):
  - tugas premium membuat paket `work/<proyek>/manual/<tugas>.prompt.md` (instruksi, data
    ringkas, JSON schema, contoh bentuk jawaban), lalu pipeline berhenti dengan status baru
    `menunggu_jawaban`;
  - jawaban yang ditempel diambil blok JSON-nya, divalidasi terhadap schema, dan disimpan per
    hash permintaan (`answers/<hash>.json`), jadi tahap yang diulang dengan data sama tidak
    bertanya lagi dan putaran perbaikan rencana edit tetap jalan;
  - "Lewati, pakai model lokal" memakai `llm.fallback` sampai dipilih "Tanya Claude lagi";
  - nama tugas memuat format atau output (`story_plan-shorts`), jadi tiap format punya paketnya
    sendiri.
- Anonimisasi: nama keluarga dari kamus istilah dan brief diganti perannya (Kakak, Adik; peran
  kembar diberi nomor) sebelum paket dibuat, dan dikembalikan di jawaban. File di `manual/` tidak
  pernah berisi nama asli. Bisa dimatikan dengan `llm.anonymize_names: false`.
- Validasi config: tugas yang mengirim gambar (`vision_keyframe`) tidak boleh diarahkan ke
  premium; rute harus `premium` atau `ollama:<model>`; `llm.fallback` harus model lokal.
- Pekerjaan yang menunggu jawaban tidak menahan antrean. Mengirim jawaban atau melewati tugas
  lewat API melanjutkan pekerjaan itu otomatis.
- CLI: `travelcut answer <proyek> [tugas] [file|-] [--prompt|--lewati|--tanya-lagi]`;
  `travelcut run` keluar dengan kode 3 dan menampilkan langkahnya saat menunggu jawaban.
- Endpoint: `POST /api/projects/{id}/manual/{task}/reopen`. Jawaban dan lewati mengembalikan
  pekerjaan yang dilanjutkan (`job`), dan daftar tugas menyertakan `prompt`.
- Frontend:
  - kartu "Menunggu jawaban Claude" di halaman Pipeline (Salin prompt, kotak tempel, daftar
    masalah format, Lewati, Tanya Claude lagi);
  - Langkah berikutnya dan riwayat pekerjaan menampilkan status menunggu;
  - Pengaturan → Model AI: pilihan penyedia premium, tabel "Dikerjakan oleh" per tugas, dan
    pilihan anonimisasi nama.
- Panduan `docs/panduan/12-pembagian-llm.md`; glosarium, 07a, dan 07b diperbarui.
- Test: unit (router, anonimisasi bolak-balik, ekstraksi dan validasi jawaban, rencana edit lewat
  jawaban yang ditempel, status menunggu dan lanjut), API, CLI, komponen, dan E2E.

### Fase 11 – Bank Musik
- Inbox lagu: file di `music/inbox/` (atau unggahan dari web) dianalisis, dipindah ke
  `music/library/`, lalu dicatat di `music_library.json` (schema v2, migrasi otomatis dari v1
  dengan cadangan).
  - Duplikat (SHA-256 sama) dipindah ke `inbox/duplikat/`, file rusak ke `inbox/gagal/`.
  - Bukti lisensi yang namanya sama ikut lagunya.
  - Tidak ada fitur unduh dari situs mana pun.
- Analisis audio tanpa LLM (ffmpeg + OpenCV): BPM dan tingkat keyakinannya, energi rata-rata dan
  naik-turunnya, LUFS dan true peak, perkiraan vokal, titik mulai/akhir untuk fade, dan waveform.
- AI memberi label mood dan bagian cerita (`prompts/music_tagging.md` v1, JSON schema, maks.
  3 kali). Bila AI gagal, label dibuat dari pengukuran. Koreksi pengguna ditandai dan tidak
  ditimpa saat impor.
- Lisensi wajib: sumber, jenis lisensi, URL halaman, file bukti, dan teks kredit. Lagu yang belum
  lengkap:
  - tidak dipilih tahap music;
  - dilewati saat render;
  - memberi temuan merah di pemeriksa kualitas.
  Lisensi CC NC/ND memberi peringatan kuning.
- Laporan stok per mood, lagu yang sering dipakai, dan saran lagu yang perlu dicari
  (`prompts/music_search.md` v1; tanpa judul, artis, atau URL). Saran disimpan di
  `music/saran_lagu.json`.
- Pemilih lagu mendahulukan lagu yang cocok untuk bagian cerita, dan memutar lagu dari titik
  mulainya.
- CLI: `travelcut music import|list|edit|license|label|report`.
- Endpoint:
  - `GET /api/music` (bentuk baru);
  - `POST /api/music/import`, `POST /api/music/suggestions`, `POST /api/music/{id}/label`;
  - `POST /api/music/upload`, `PATCH /api/music/{id}`, `PUT /api/music/{id}/proof`;
  - file lagu dan bukti di `/media/_musik/` (dengan CSP sandbox).
- Frontend: halaman Bank Musik:
  - tabel dengan saringan mood, BPM, dan lisensi;
  - pemutar dengan waveform;
  - formulir mood dan lisensi;
  - stok per mood dan kartu saran lagu;
  - unggah ke inbox.
- Konfigurasi baru `music:`: 9 mood dengan rentang BPM dan kata kunci, bagian cerita, dan patokan stok.
- Panduan `docs/panduan/11-bank-musik.md`; panduan 05 dan 06b serta glosarium diperbarui.

### Fase 10 – Kalender konten
- Ritme konten di `config.yaml` (`calendar:`): satu video panjang tiap 1–4 minggu pada hari
  tayang tetap, Shorts per siklus, target setahun, patokan bank video, target jam kerja per video.
  Bisa diatur di Pengaturan → Ritme konten.
- Kalender: slot tayang, bank video, trip dan jadwal tayang per bulan, serta pengingat lembut
  (bank menipis, footage menunggu > 3 minggu, jadwal terlewat, slot kosong, dua trip syuting
  penuh berturut-turut, waktunya evaluasi keluarga).
- Status terjadwal wajib punya tanggal tayang (`status --tanggal`, `upload_date` di API).
  Tanggal trip, tanggal tayang, dan tipe trip bisa diubah setelah proyek dibuat.
- Waktu kerja: pencatatan otomatis menit aktif per langkah dari halaman proyek di web, catatan
  manual dari formulir atau CLI, grafik jam kerja per video, dan rata-rata dibanding target 4 jam.
  `worklog.json` kini ditulis dengan kunci agar catatan tidak hilang saat beberapa penulis jalan
  bersamaan.
- Evaluasi 3 bulanan (`data/reviews.json`): ringkasan periode dan jawaban keluarga.
- CLI: `travelcut calendar`, `travelcut schedule`, `travelcut review`, `travelcut status … --tanggal`.
- Endpoint: `GET /api/calendar`, `PATCH /api/projects/{id}`, `GET/POST /api/projects/{id}/worklog`,
  `GET/POST /api/reviews`.
- Frontend:
  - halaman Kalender (bulan, papan status dengan geser-taruh, jam kerja);
  - halaman Evaluasi 3 bulanan;
  - kartu Ritme konten di Dashboard;
  - notifikasi pengingat opsional (maks. 1 per hari, tidak di malam hari).
- Panduan `docs/panduan/10-kalender.md` dan istilah baru di glosarium.

### Fase 9 – Format video dan tema
- Format baru di `data/formats/`: `petualangan_keluarga`, `shorts` (3 video 9:16), `sinematik`,
  dan `peringkat_versi_anak`. Format panduan keluarga mendapat kartu biaya dan nilai anak, aturan
  edit, dan pola judul. Field baru: `outputs`, `planner`, `wide_clips`, `max_duration_s`,
  `cards`, `editing_rules`, `title_patterns`, `extra_shots`.
- Validator struktur format: porsi 100%, id unik, urutan durasi, end screen, Shorts hanya 9:16,
  bagian kartu ada. Rencana edit yang melebihi `max_duration_s` ditolak.
- Multi-output: proyek punya format utama plus `extra_formats`. Plan, musik, render, dan cek
  berjalan per output (`edit_plan.shorts-1.json`, `music.shorts-1.json`,
  `output/<proyek>.shorts-1.mp4`). CLI: `new --tambahan shorts`,
  `render/check/plan-edit --format shorts-2`.
- Penyusun Shorts: satu panggilan AI (`prompts/shorts_plan.md`) memilih momen berbeda untuk
  setiap Short, dengan perbaikan maksimal 3 kali dan cadangan tanpa AI.
- Crop 9:16 yang mengikuti orang: OpenCV DNN (SSD MobileNet, model di `<DATA>/models`, dicek
  `doctor`), gerak dihaluskan dan dibatasi. Tanpa model, crop di tengah.
- Kartu biaya perjalanan dan nilai dari anak-anak di video (ImageMagick), dicek pemeriksa
  kualitas di area aman.
- Kalkulator matahari offline (NOAA): terbit, terbenam, golden hour, blue hour. Ada di
  `GET /api/sun`, di shot list per hari (dari lokasi brief), dan di mode Di Lokasi.
- Perpustakaan Lokasi (`data/locations.json`) dengan peta Leaflet/OpenStreetMap; brief bisa
  memilih lokasi.
- Endpoint: `GET /api/formats`, `GET/PUT/DELETE /api/formats/{format}`,
  `PATCH /api/projects/{id}/formats`, `GET /api/projects/{id}/outputs`,
  `GET/PUT /api/projects/{id}/costs`, `GET/PUT /api/projects/{id}/kids-rating`,
  `GET/PUT /api/locations`, `GET /api/sun`.
- Frontend: halaman Biaya, Nilai Anak, dan Lokasi; editor template format di Pengaturan; pilihan
  format tambahan dan daftar video per output di Pipeline; jam matahari di Rencana Rekam dan
  Di Lokasi.
- Prompt `plan_story` v2 (aturan format), `youtube_metadata` v2 (pola judul), `shorts_plan` v2.
- Panduan `docs/panduan/09-format-tema.md` dan istilah baru di glosarium.

### Fase 8 – Saran pengambilan footage
- Brief trip (`brief.json`: tujuan, tanggal, anggota dengan peran dan umur, aktivitas,
  peralatan, catatan lokasi, jenis tempat, zona waktu) dan template shot list
  `data/shot_templates/pantai.yaml` (sub-tipe pasir putih, tebing, muara) dan `pegunungan.yaml`
  (kebun teh, curug, danau, camping, bukit sunrise, kawah), lengkap dengan tips teknis dan
  checklist keselamatan. Template sendiri bisa ditaruh di `<DATA>/data/shot_templates/`.
- ShotPlanner: shot list dari template, disesuaikan AI (`prompts/shot_plan.md`), divalidasi
  (shot wajib tetap ada, batas per hari, trip santai = Shorts vertikal, tanpa harga/jam
  buka/jarak yang tidak ada di catatan pengguna), diperbaiki maksimal 3 kali, dan kembali ke
  template dengan peringatan jika AI gagal. Nama keluarga tidak pernah dikirim ke AI.
- Evaluasi footage: ShotClassifier (hari rekam, orientasi, ucapan, jenis shot; AI
  `shot_classify` untuk scene tanpa jenis), ShotMatcher (AI `shot_match` memilih di antara
  kandidat), laporan kekurangan dengan saran untuk besok (`prompts/gap_report.md`), statistik
  jenis shot, dan `gap_report.md`.
- Riwayat shot (`<DATA>/data/shot_history.json`) dicatat saat status proyek menjadi Tayang dan
  dipakai shot list trip berikutnya.
- CLI `travelcut shotlist` (`--brief`, `--contoh-brief`, `--tanpa-ai`, `--tampil`, `--ulang`)
  dan `travelcut gaps` (`--tanpa-ai`, `--json`).
- Endpoint: `GET/POST /brief`, `GET/PUT /shotlist`, `POST /shotlist/generate`,
  `PATCH /shotlist/items/{item}`, `POST /shotlist/sync`, `GET /shotlist/export`,
  `GET/POST /gap-report`, `GET /api/shot-templates`; detail proyek memuat `shots`.
- Frontend: halaman Rencana Rekam, mode Di Lokasi (PWA yang bisa dipasang, tetap jalan tanpa
  sinyal: shot list dan centang disimpan di IndexedDB lewat Dexie lalu disinkronkan otomatis,
  bentrok ditampilkan), dan Evaluasi Footage. Kotak Langkah berikutnya menawarkan shot list
  untuk proyek yang belum berangkat.
- Panduan `docs/panduan/08-saran-footage.md` dan istilah baru di glosarium.
- Diuji dengan Ollama sungguhan (qwen2.5:7b, CPU): AI cukup mengirim perubahan terhadap template,
  sehingga shot list jadi dalam ±2 menit, bukan melewati batas waktu.

### Fase 7B – Tampilan web
- Frontend di `web/` (React 19, Vite, TypeScript, Tailwind 4, TanStack Query, React Router),
  bahasa Indonesia, tema terang/gelap/ikut sistem, tiga ukuran teks, responsif sampai 375 px,
  kontras WCAG AA. Klien API dibuat dari `docs/openapi.yaml` (openapi-typescript, kini
  OpenAPI 3.1 yang memakai JSON schema dari `schemas/` langsung).
- Halaman Dashboard (proyek baru dengan pemilih folder, progres langsung, tempat sampah),
  Pipeline (jalankan/ulangi tiap tahap, progres dengan perkiraan sisa waktu, batal, log, riwayat,
  video hasil, ubah status, hapus dengan konfirmasi), Klip & Scene (video proxy, scene dengan
  skor dan masalah, transkrip yang bisa diklik), Pengaturan (cek sistem, tampilan, HP/QR,
  config.yaml dan style.yaml).
- `useJobEvents`: WebSocket dengan sambung ulang otomatis (jeda bertambah sampai 15 detik).
- Sistem panduan: tur pertama (cek sistem, folder musik, proyek contoh dari klip fiktif, atau
  folder `samples/` jika ada), panel Bantuan per halaman yang membaca `docs/panduan/*.md`,
  tooltip, istilah dengan arti dari glosarium, empty state, dan kotak "Langkah berikutnya".
- Endpoint baru: `GET /api/projects/{id}/log`, `GET`/`POST /api/sample-project`.
- Target CMake `web` dan `web-check`; CI: job frontend (lint, tipe, Vitest + cakupan 70%,
  klien API sesuai OpenAPI, build) dan Playwright E2E (desktop dan 375 px). Cakupan C++ kini
  juga menghitung `src/app/`.
- Perbaikan: log proyek baru tertulis ke file saat program berhenti, sehingga log di GUI kosong
  selama job berjalan; kini setiap baris langsung ditulis.
- Perbaikan: server yang dijalankan ulang sebelum server lama selesai berhenti membuat job yang
  dipulihkan gagal ("sedang diproses oleh program TravelCut lain"). Kini hanya satu server per
  folder data (yang baru menunggu sampai 3 menit), dan job di server menunggu giliran jika
  proyeknya sedang dipegang CLI, bukan gagal.
- Perbaikan: alamat Ollama yang koneksinya menggantung (IP LAN mati, firewall) menunggu sampai
  batas waktu permintaan (5 menit) lalu melapor "tidak menjawab". Kini menyambung dibatasi
  10 detik dan pesannya "tidak bisa dihubungi" beserta cara memperbaikinya.

### Fase 7A – Server
- Program baru `travelcut-server` (Drogon). Mode lokal: `127.0.0.1`, HTTP, tanpa token, hanya
  menerima Host localhost. Mode LAN (`--lan`): HTTPS dengan CA lokal dan sertifikat yang dibuat
  dan diperbarui otomatis (OpenSSL, EC P-256), token 256-bit (`--token-baru`), QR di terminal
  untuk membuka dari HP, dan `/ca.crt` untuk memasang CA. Permintaan dari situs lain (Origin)
  selalu ditolak, termasuk WebSocket.
- JobManager: 1 worker, `work/<proyek>/jobs.json`, satu job aktif per proyek, batal (antri atau
  berjalan), pulih setelah restart (job berjalan masuk antrean lagi), 50 riwayat per proyek.
- WebSocket `/ws` untuk progres job; `/media/<proyek>/…` dengan HTTP Range, pencegahan path
  traversal, file tersembunyi, dan symlink keluar.
- Semua endpoint 7A: proyek (buat, detail, status, hapus ke tempat sampah, pulihkan), data
  proyek, rencana edit dengan validasi dan riwayat versi, menjalankan tahap, job, metadata,
  laporan kualitas, backup, paket diagnosis, musik, pengaturan, jelajah folder, doctor, mode
  tempel manual (Fase 12), umpan balik, contoh few-shot, dan riwayat evaluasi (Fase 15).
  `docs/openapi.yaml` diuji sinkron dengan kode.
- Kunci lintas proses: `work/<proyek>/.lock` (CLI dan server tidak memproses proyek yang sama
  bersamaan) dan `gpu.lock` (pekerjaan GPU bergiliran antara CLI dan server).
- Pipeline dan status proyek dipindah ke `travelcut_core` agar CLI dan server memakai kode sama.
- Opsi CMake `EMBED_WEB` (frontend `web/dist` ditanam di binary); `--web-dir` untuk folder lain.
- Token server disamarkan di paket diagnosis.
- Perbaikan: kalimat palsu dari whisper pada suara tanpa ucapan ("Terima kasih telah
  menonton!", "Thanks for watching") dibuang jika waktunya tidak wajar untuk ucapan sungguhan.
  Ditemukan saat mencoba model sungguhan.
- Schema baru: `feedback`, `fewshot`, `eval_history`; `jobs.json` diperluas.
- Panduan `docs/panduan/07a-server.md`.

### Fase 6B – Pemeriksa kualitas
- `data/quality.yaml` (semua standar dari tabel DESIGN, bisa ditimpa per format) dan
  `data/safe_zones.yaml` (area aman teks 16:9 dan 9:16), dengan schema.
- Pemeriksa kualitas tanpa LLM: `ebur128` (loudness, true peak), `blackdetect`, `freezedetect`,
  `silencedetect` dalam satu kali baca; resolusi/fps dan GPS dari ffprobe; teks di layar
  terhadap area aman; subtitle (panjang, baris, tumpang tindih, ejaan nama tempat); chapter;
  judul; thumbnail (ukuran, kata, keterbacaan saat diperkecil dengan OpenCV); lisensi musik;
  hook, ritme B-roll, dan ruang end screen. Fitur yang belum ada dilaporkan "belum berlaku".
- `travelcut check <proyek> [--preview] [--format] [--json]` dan tahap `check` di akhir
  `travelcut run`; laporan di `quality_report.json`. Status `siap_upload`/`terjadwal` ditolak
  tanpa laporan terbaru atau jika ada temuan merah.
- Render: 20 detik terakhir diberi latar end screen (footage di-blur dan digelapkan perlahan,
  atau `brand/end_screen.png`); posisi dan waktu teks lokasi dicatat di `render.json`; teks
  lokasi video vertikal ditempatkan di area aman Shorts.
- Thumbnail mencatat letak teksnya (`text_box`) untuk uji keterbacaan.
- Perbaikan: ukuran PNG teks lokasi dibaca dari header file, karena OpenCV dibangun tanpa PNG.
- Panduan `docs/panduan/06b-pemeriksa-kualitas.md`.

### Fase 6 – Thumbnail, metadata, backup
- Tahap **thumbnail**: 3 thumbnail 1280×720 JPEG dari frame terbaik yang dipakai di rencana edit
  (skor scene, bintang, tanpa frame buram, bagian berbeda), teks pendek dari LLM
  (`prompts/thumbnail_text.md`), 3 tata letak dengan warna dan font dari `style.yaml`, dibuat
  dengan `magick`; `thumbnails.json`.
- Tahap **metadata**: 3 judul, deskripsi, dan tag dari LLM (`prompts/youtube_metadata.md`);
  program menambahkan chapter dari timeline render (0:00, bab < 10 detik digabung, minimal 3),
  kredit musik dari bank lagu, dan kalimat penutup; `youtube.json` dan `youtube.txt` siap salin.
- `render.json` menyimpan `plan_hash` agar chapter selalu cocok dengan rencana edit.
- `travelcut backup <proyek> [--to <folder>] [--verifikasi]`: salin footage dengan checksum
  SHA-256 dan verifikasi, bisa dilanjutkan, status salinan per proyek di `backup.json`,
  peringatan jika footage belum punya 2 salinan (juga di akhir `travelcut run`).
- `travelcut worklog <proyek> [<langkah> <menit>]`: catat menit kerja manual ke `worklog.json`
  dan tampilkan ringkasan beserta waktu proses mesin.
- `travelcut status <proyek> [<status>]`, `travelcut clean <proyek>` (hapus `render/`, `proxy/`,
  `keyframes/`, `tmp/` dengan konfirmasi) dan `travelcut archive <proyek> [--pulihkan]`.
  Footage asli tidak pernah dihapus.
- README: instalasi Linux/WSL2 dan Windows, build CUDA/Vulkan, unduh model, alur kerja lengkap.
- Panduan `docs/panduan/06-thumbnail-metadata.md`.

### Fase 5 – Musik & render
- Tahap **music**: lagu per bagian cerita dari `music/music_library.json` berdasarkan mood dan
  durasi, menghindari lagu 5 proyek terakhir (`data/music_history.json`), meneruskan lagu antar
  bagian bermood sama; tanpa lagu video tetap dirender dengan peringatan.
- Tahap **render** dan perintah `travelcut render <proyek> [--preview] [--format] [--subtitle]`:
  1920×1080 30 fps (preview 640×360), latar blur untuk klip vertikal dan rasio lain, preset warna
  per tema, teks lokasi sebagai PNG dari `magick`, transisi antarbagian dengan `xfade`, ducking
  musik dengan `sidechaincompress`, `loudnorm` 2-pass ke −14 LUFS, subtitle `.srt` (opsional
  dibakar), NVENC dengan fallback libx264.
- File sementara per segmen sehingga render bisa dilanjutkan dan render ulang hanya membuat
  segmen yang berubah; progress dari ffmpeg.
- Semua metadata (termasuk GPS) dihapus dari file hasil; ruang disk dicek sebelum render.
- Manajemen GPU: transkripsi dan render satu per satu, Ollama melepas model (`keep_alive: 0`)
  lebih dulu; `doctor` menampilkan VRAM bebas.
- `render.<format>[.preview].json` menyimpan timeline hasil render untuk chapter (Fase 6).
- Perbaikan: stderr program eksternal kini tertangkap (sebelumnya tercetak ke terminal dan
  hilang dari log).
- Panduan `docs/panduan/05-musik-render.md`.

### Fase 4 – Perencanaan edit
- Tahap **plan** (map-reduce): ringkasan per klip (`prompts/summarize_clip.md`,
  `clip_summaries.json`, bisa dilanjutkan), lalu rencana cerita (`prompts/plan_story.md`) dengan
  gaya vlog keluarga yang hangat dari `style.yaml`.
- Validator rencana edit: total ±15% dari target, porsi bagian ±20%, segmen ≥ 1,5 detik, tidak
  memotong kalimat, di dalam durasi klip, footage tidak dipakai dua kali, bagian wajib terisi dan
  berurutan, bagian terakhir ≥ 20 detik untuk end screen, teks lokasi hanya dari kamus istilah,
  peringatan untuk footage bermasalah berat.
- Perapian otomatis (titik potong ke batas kalimat, durasi bagian) dan maksimal 3 putaran
  perbaikan ke LLM; rencana valid pertama disimpan sebagai `edit_plan.<format>.ai.json` dan
  tidak pernah ditimpa.
- Format video `data/formats/panduan_keluarga.yaml` dengan bagian opsional; target durasi
  menyesuaikan jumlah footage yang layak pakai.
- Perintah `travelcut plan-edit <proyek> [--cek]`: buka rencana di `$EDITOR`, lalu periksa.
- Pengaturan `ollama.num_ctx` (panjang konteks model, bawaan 12288).
- Daftar masalah validasi kini tampil di layar saat tahap gagal.
- Panduan `docs/panduan/04-rencana-edit.md`.

### Fase 3 – Analisis & kualitas
- Tahap **analyze** (`travelcut run`):
  - deteksi scene dengan OpenCV (scene panjang dibagi per ±30 detik);
  - cek kualitas per scene: goyang, blur, terlalu gelap/terang, suara angin, ombak/air terjun
    keras (jenis baru `bising`), audio pecah, klip terlalu pendek, dan rekaman vertikal, lengkap
    dengan tingkat (ringan/berat) dan saran perbaikan;
  - 1–3 keyframe per scene (768 px JPEG) dari momen paling tajam;
  - deskripsi, kategori shot, dan skor (keindahan, keluarga, momen) dari model vision Ollama;
    keyframe blur tidak pernah dikirim ke AI;
  - `scenes.json` disimpan setelah tiap klip dan tiap deskripsi; hasil cek kualitas tetap
    tersimpan walaupun Ollama tidak bisa dihubungi.
- `OllamaClient` (structured output lewat `format`) dan `OllamaProvider` di balik
  `ILlmProvider`; validasi JSON schema + maksimal 3 percobaan dengan penjelasan kesalahan;
  pemilihan model per tugas dari `llm.routing`.
- Prompt pertama `prompts/describe_keyframe.md` (versi 1) beserta schema jawabannya; prompt
  memakai front matter berversi dan di-embed ke binary.
- Perbaikan: `travelcut run --from <tahap>` kini benar-benar mengulang tahap itu dari awal
  (sebelumnya transkripsi melanjutkan hasil lama); pesan "dilewati" membedakan tahap yang sudah
  selesai dan tahap sebelum `--from`.
- Perbaikan: golden file test dikunci ke akhir baris LF (job Windows gagal karena CRLF).
- CI: job Windows hanya berjalan setelah merge ke `main` atau dijalankan manual, untuk menghemat
  menit GitHub Actions.
- CI: pemicu `push` hanya untuk `main`; cabang fase diuji lewat pull request (sebelumnya CI
  berjalan dua kali per push).
- Panduan `docs/panduan/03-analisis.md`; panduan instalasi diperbarui untuk Ollama di Windows
  (WSL mode mirrored) dan alamat unduhan ImageMagick 7 yang baru.

### Fase 2 – Ingest & transkripsi
- Perintah `travelcut new` (buat proyek dari folder footage), `travelcut run` (pipeline dengan
  progress, Ctrl+C berhenti aman dan bisa dilanjutkan, `--from`/`--to`), dan `travelcut clock`
  (selisih jam per kamera lewat `--set` atau `--match` satu momen di dua kamera).
- Tahap **ingest**:
  - membaca metadata dengan ffprobe: rotasi HP, waktu rekam beserta zona waktunya, nama
    kamera, GPS, dan klip tanpa audio; membaca .MOV/.MP4/.MTS/.M2TS;
  - mengurutkan klip secara kronologis setelah koreksi jam kamera;
  - cek ruang disk dengan perkiraan kebutuhan sebelum mulai;
  - proxy 540p H.264 faststart tanpa metadata GPS;
  - file rusak dilewati dan dilaporkan; folder footage tidak pernah ditulis.
- Tahap **transcribe**:
  - whisper.cpp (vcpkg `whisper-cpp`, fitur `vulkan`/`cuda` untuk varian rilis) dengan
    bahasa Indonesia dan timestamp per kata;
  - VAD berbasis energi untuk melewati hening;
  - kamus istilah `data/glossary.yaml` sebagai initial prompt dan untuk koreksi otomatis;
  - `transcript.json` dan SRT per klip; bisa dilanjutkan per klip.
- `FFmpegRunner` dengan progress dari `-progress pipe:1`; process runner kini mendukung
  pembacaan per baris dan pembatalan.
- Test: fixture ffprobe fiktif, golden file argumen ffmpeg, VAD, SRT, kamus istilah,
  integrasi dengan video sintetis (rotasi, tanpa audio, .MTS, folder read-only), CLI ujung ke
  ujung, dan test `slow` dengan model whisper sungguhan.
- Panduan `docs/panduan/02-ingest.md`.

### Fase 1 – Fondasi
- Sistem build: CMake + vcpkg (manifest mode) dengan preset `linux-release`, `linux-debug`
  (ASan + UBSan), `linux-coverage`, dan `windows-release`; `.clang-format` dan `.clang-tidy`.
- Library `travelcut_core`:
  - model data untuk semua file `work/<proyek>/` (project, brief, shotlist, clips, transcript,
    scenes, gap_report, edit_plan, music, youtube, quality_report, backup, worklog, costs,
    kids_rating, jobs) dengan `schema_version`, JSON schema, dan migrasi otomatis + backup;
  - modul Paths (folder data per OS, `--data-dir`, `TRAVELCUT_DATA_DIR`, salin `defaults/` tanpa
    menimpa);
  - Config loader `config.yaml`/`style.yaml` (nilai bawaan + validasi schema);
  - interface `IStage`, `StageRunner` (lewati tahap selesai, `--from`/`--to`, pembatalan,
    durasi tahap ke `worklog.json`) dan `ILlmProvider`;
  - log global dan log per proyek; penulisan file atomik.
- Perintah `travelcut doctor` (FFmpeg, ImageMagick 7, Ollama + model, model whisper, GPU/NVENC,
  VRAM, RAM, disk) dan `travelcut diagnose` (paket diagnosis tanpa data pribadi).
- Bantuan CLI berbahasa Indonesia.
- Pemeriksa file terlarang (`tools/check_forbidden_files.sh`, hook pre-commit opsional) dan
  workflow CI.
- Panduan pengguna `docs/panduan/01-instalasi.md`.
