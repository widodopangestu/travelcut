# 04 · Rencana edit

Tahap **plan** menyusun **rencana edit**: daftar potongan footage (segmen) per bagian cerita,
lengkap dengan judul bab dan mood musik. Rencana ini nanti dipakai tahap render (Fase 5) untuk
membuat video.

Sebelum mulai:

- Tahap ingest, transcribe, dan analyze sudah selesai (lihat [02-ingest.md](02-ingest.md) dan
  [03-analisis.md](03-analisis.md)).
- Ollama berjalan dengan model teks (`qwen2.5:7b`). Cek dengan `travelcut doctor`.

## Menjalankan

Tahap plan ikut berjalan otomatis:

```bash
travelcut run pantai-juli
```

Untuk berhenti setelah rencana jadi (sebelum render di fase berikutnya):

```bash
travelcut run pantai-juli --to plan
```

Untuk membuat rencana baru dari awal (rencana lama ditimpa):

```bash
travelcut run pantai-juli --from plan
```

## Cara AI menyusun rencana

1. **Ringkasan per klip.** AI membaca scene dan ucapan tiap klip, lalu menulis ringkasan singkat,
   bagian cerita yang cocok, dan momen terbaiknya. Disimpan di `clip_summaries.json`; jika
   proses terputus, klip yang sudah diringkas tidak diulang.
2. **Menyusun cerita.** AI memilih momen dari daftar (scene dan momen terbaik) lalu menyusunnya
   per bagian cerita sesuai format video, dengan gaya bahasa dari `style.yaml` (bagian `tone`).
3. **Perapian otomatis.** Dua potongan berurutan dari klip yang sama yang hanya berjarak beberapa
   detik digabung menjadi satu, supaya gambarnya tidak melompat. Lalu program menggeser titik potong yang jatuh di tengah kalimat ke awal
   atau akhir kalimat, lalu memendekkan atau memanjangkan segmen supaya durasi tiap bagian pas.
4. **Pemeriksaan.** Rencana dicek dengan aturan di bawah. Jika masih ada masalah, daftar
   masalahnya dikirim kembali ke AI untuk diperbaiki, paling banyak 3 kali.

AI tidak boleh mengarang nama tempat, harga, atau jam buka. **Teks lokasi** di layar hanya
boleh berisi nama tempat yang ada di kamus istilah (`data/glossary.yaml`, bagian `places`).

## Aturan rencana edit

| Aturan | Keterangan |
| --- | --- |
| Durasi total | Target ±15%. Targetnya mengikuti format (panduan keluarga: 12 menit), tetapi paling banyak 60% dari footage yang layak pakai, dan paling sedikit 1 menit. Trip pendek menghasilkan video pendek |
| Durasi tiap bagian | Porsi bagian di format ±20% |
| Bagian wajib | Hook, Spot wisata, dan Kesan keluarga harus terisi. Perjalanan, Penginapan, Kuliner, dan Rekap boleh kosong jika tidak ada footage-nya |
| Urutan bagian | Sama dengan urutan di format |
| Panjang segmen | Minimal 1,5 detik |
| Kalimat utuh | Segmen tidak boleh mulai atau berhenti di tengah kalimat |
| Footage | Di dalam durasi klip, dan bagian footage yang sama tidak dipakai dua kali |
| End screen | Bagian terakhir minimal 20 detik, karena 20 detik terakhir video tertutup end screen |
| Tanpa lompatan | Dua potongan berurutan di satu bagian tidak diambil dari klip yang sama dengan jarak di bawah 10 detik. Hanya **peringatan**, dan tidak berlaku untuk video vertikal |
| Teks lokasi | Hanya nama tempat dari kamus istilah |

Footage dengan masalah kualitas berat (misalnya sangat goyang) hanya diberi **peringatan**, tidak
ditolak.

## Hasil

| File di `work/<proyek>/` | Isi |
| --- | --- |
| `clip_summaries.json` | Ringkasan dan momen terbaik tiap klip |
| `edit_plan.panduan_keluarga.json` | Rencana edit yang dipakai render. Boleh Anda ubah |
| `edit_plan.panduan_keluarga.ai.json` | Salinan rencana pertama dari AI. **Tidak pernah ditimpa**, dipakai untuk mengukur seberapa banyak hasil AI yang Anda ubah |

## Mengubah rencana dengan `travelcut plan-edit`

```bash
travelcut plan-edit pantai-juli
```

Rencana dibuka di editor teks. Ubah, simpan, lalu tutup editornya. TravelCut langsung memeriksa
rencana dan menampilkan durasi tiap bagian. Jika masih ada masalah, daftar masalahnya
ditampilkan dan Anda ditanya apakah ingin membuka editor lagi. Salinan sebelum diedit disimpan
sebagai `edit_plan.<format>.json.bak`.

- Editor yang dipakai: variabel `VISUAL` atau `EDITOR`, misalnya
  `EDITOR="code --wait" travelcut plan-edit pantai-juli`. Tanpa itu: `nano` (Linux) atau Notepad
  (Windows).
- Hanya memeriksa tanpa membuka editor: `travelcut plan-edit pantai-juli --cek`.

Isi rencana yang biasa diubah:

```json
{
  "id": "spot",
  "title": "Spot wisata",
  "chapter_title": "Main ombak sampai sore",
  "music_mood": "pantai_ceria",
  "segments": [
    {"id": "spot-1", "kind": "klip", "clip_id": "img-0012-1a2b3c4d",
     "start_s": 3.5, "end_s": 9.0, "reason": "Anak tertawa kena ombak",
     "location_text": "Pantai Contohsari"}
  ]
}
```

- `start_s` dan `end_s` adalah detik di dalam klip. ID klip ada di `clips.json` atau di daftar
  `travelcut clock <proyek>`.
- `music_mood` dipilih dari daftar `music_moods` di format.
- Hapus baris `location_text` jika tidak perlu teks lokasi.

## Format video

Format disimpan di `data/formats/<nama>.yaml` di folder data. Format bawaan:
`panduan_keluarga`. Anda boleh mengubah porsi bagian, target durasi, atau menandai bagian
sebagai opsional. Jumlah semua `share` harus 1. Format lain (Shorts, petualangan, sinematik)
menyusul di Fase 9.

## Masalah yang sering terjadi

| Pesan | Artinya dan solusinya |
| --- | --- |
| `Rencana edit dari AI masih punya N masalah setelah 4 percobaan` | Model kecil kadang tidak bisa memenuhi semua aturan. Rencana terakhir tetap disimpan: perbaiki dengan `travelcut plan-edit <proyek>`, lalu lanjutkan dengan `travelcut run <proyek>`. Atau coba lagi dengan `travelcut run <proyek> --from plan` |
| `Bagian wajib "spot" belum berisi segmen` | Tidak ada footage yang cocok, atau AI melewatkannya. Tambahkan segmen lewat `plan-edit` |
| `memotong kalimat di detik ...` | Geser `start_s`/`end_s` ke awal atau akhir kalimat (lihat transkrip atau subtitle klip itu) |
| `gambar akan melompat ...` | Gabungkan kedua segmen (pakai `start_s` yang pertama dan `end_s` yang kedua, lalu hapus yang kedua), atau selipkan segmen dari klip lain di antaranya |
| `teks lokasi "..." tidak ada di catatan` | Tambahkan nama tempat ke `data/glossary.yaml` bagian `places`, atau hapus `location_text` |
| `Total durasi ... harus ...` | Tambah atau kurangi segmen. Target ada di `target_duration_s` di rencana |
| `rencana edit ... belum ada` | Buat dulu dengan `travelcut run <proyek> --to plan` |
| `Format video "..." tidak dikenal` | Nama format di `project.json` salah, atau file `data/formats/<nama>.yaml` belum ada |
| Proses lama sekali | Tanpa GPU, ringkasan klip butuh sekitar setengah menit per klip dan penyusunan cerita beberapa menit per percobaan |
