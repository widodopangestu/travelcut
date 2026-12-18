# TravelCut

Editor video otomatis untuk channel YouTube liburan keluarga (pantai & pegunungan).
Sumber kebenaran rancangan: docs/DESIGN.md. Baca bagian yang relevan sebelum
mengerjakan sebuah fase. Jika implementasi harus menyimpang dari rancangan,
jelaskan alasannya dan tambahkan catatan di bagian "Catatan implementasi"
di akhir docs/DESIGN.md (baca juga keputusan yang sudah tercatat di sana).

## Stack
- C++20, CMake >= 3.24, vcpkg manifest mode; preset linux-release, linux-debug (ASan + UBSan),
  linux-coverage, dan windows-release
- whisper.cpp (submodule/FetchContent): backend GGML_VULKAN (rilis utama) atau GGML_CUDA
  (varian -cuda), fallback CPU; Ollama via REST (cpr)
- FFmpeg/ffprobe & ImageMagick 7 (`magick`) sebagai proses eksternal lewat reproc;
  pengolahan gambar internal (resize, skor, kontras) lewat OpenCV
- OpenCV, nlohmann-json, json-schema-validator, yaml-cpp, CLI11, spdlog, Drogon, Catch2
- Frontend: web/ (React + Vite + TypeScript + Tailwind + TanStack Query, PWA)

## Aturan kode
- Nama kode & komentar dalam bahasa Inggris; semua pesan untuk pengguna dalam bahasa Indonesia.
- RAII, tanpa raw new/delete, std::filesystem, std::expected (atau tl::expected) untuk error.
- Perintah eksternal selalu vector<string>, tidak pernah string shell; catat di log saat --verbose.
- Setiap stage mengimplementasikan IStage, menerima callback progress dan std::stop_token,
  dan menyimpan hasil ke work/<project>/ agar bisa dilanjutkan.
- Semua path lewat modul Paths; isi defaults/ disalin 1:1 ke <DATA> saat pertama jalan.
- Prompt LLM hanya di prompts/*.md; output LLM selalu structured (JSON schema) + validasi + retry maks 3x.
- Semua panggilan LLM lewat interface ILlmProvider, tidak pernah memanggil OllamaClient langsung dari stage.
- LLM tidak boleh mengarang fakta lokasi (jam buka, harga, nama spot) di luar catatan pengguna.
- Folder footage input bersifat read-only: jangan pernah mengubah, memindahkan, atau menghapus file pengguna.

## Panduan pengguna (wajib tiap fase)
- Tulis/perbarui docs/panduan/<nn>[a-c]-<topik>.md (mis. 02-ingest.md, 06b-pemeriksa-kualitas.md)
  dalam bahasa Indonesia sederhana untuk fitur fase ini.
- Fase GUI: panel Bantuan (tombol ?) per halaman membaca file itu, plus tooltip, empty state
  dengan langkah berikutnya, dan pesan error yang menyebut apa yang harus dilakukan.
- Fase CLI: `--help` setiap perintah berbahasa Indonesia dan sesuai dengan panduan.

## QA & unit test (wajib tiap fase)
- Tulis test untuk setiap fitur baru sesuai tabel "Test wajib" di docs/DESIGN.md (bagian QA).
- Label ctest: unit (cepat, tanpa GPU/internet/Ollama), integration (ffmpeg, media sintetis),
  slow (model sungguhan, dijalankan manual).
- Cakupan minimal 80% untuk travelcut_core dan 70% untuk frontend; jangan sampai turun
  (diukur dengan preset linux-coverage).
- Golden file untuk builder argumen ffmpeg/magick; JSON schema test untuk semua JSON.
- Bug diperbaiki dengan menulis test regresi lebih dulu.
- Preset linux-debug memakai ASan + UBSan; clang-tidy dan clang-format harus bersih.

## Kualitas hasil
- Standar video ada di data/quality.yaml; render baru dianggap selesai jika lolos
  `travelcut check` tanpa temuan merah (mulai Fase 6B).
- Naikkan nomor versi prompt setiap perubahan. Mulai Fase 15, prompt di prompts/ hanya
  boleh diubah jika skor `travelcut eval` tidak turun.
- Rencana edit pertama dari AI disimpan sebagai edit_plan.<format>.ai.json dan tidak pernah
  ditimpa, untuk mengukur selisih AI vs hasil akhir.
- Sebelum menyatakan fase selesai, cek ulang bagian "Ukuran keberhasilan" dan
  "Alur kerja pengguna" di docs/DESIGN.md: fitur baru harus mempercepat alur itu.

## Teknis jangka panjang
- Setiap file JSON punya schema_version; sediakan migrasi otomatis dari versi lama
  (dengan backup file lama) dan test migrasi.
- Log per proyek di work/<project>/logs/ dan perintah/tombol "paket diagnosis"
  (log + config + versi alat, TANPA footage atau data pribadi) untuk debugging.
- Siapkan paket instal (AppImage Linux, installer Windows), cara update, dan opsi
  menjalankan server otomatis saat komputer menyala.
- Catat durasi tiap tahap untuk perkiraan waktu proses; sediakan benchmark dengan
  footage 4K panjang (label slow).

## GitHub & data pribadi
- Repo hanya berisi kode, defaults/, prompts/, docs/, dan data contoh FIKTIF.
- Semua data pengguna (lokasi, nama keluarga, kamus istilah, riwayat, musik, brand,
  model, work/) disimpan di folder data pengguna <DATA> lewat modul Paths, tidak
  pernah di folder repo. Jangan pernah meng-commit footage, audio, model, atau .env.
- Kerjakan tiap fase di cabang fase-NN-nama; CI harus hijau sebelum digabung ke main
  (job Windows boleh gagal tanpa memblokir sampai Fase 16).
- Perbarui CHANGELOG.md di setiap fase.

## Alur kerja
- Kerjakan satu fase per sesi, sesuai prompt fase. Di awal, tulis rencana singkat dulu.
- Setelah perubahan: build (cmake --build --preset linux-release) dan jalankan test (ctest).
  Perbaiki semua error sebelum menyatakan selesai.
- Test tidak boleh membutuhkan GPU, internet, atau Ollama (pakai mock / video sintetis ffmpeg testsrc).
- Di akhir fase: ringkas apa yang dibuat, cara mencobanya, dan kriteria selesai yang sudah/belum terpenuhi.
- Jangan commit work/, music/, models/, samples/, web/dist, atau file *:Zone.Identifier.
