# 12 · Pembagian kerja AI dan mode tempel manual

TravelCut memakai dua macam AI:

- **Model lokal** (Ollama di komputer Anda) untuk tugas yang banyak dan berulang: membaca gambar
  keyframe, meringkas klip, memberi label lagu. Gratis dan tidak butuh internet.
- **AI premium** untuk sedikit tugas yang menentukan kualitas cerita: rencana edit, rencana
  Shorts, shot list, laporan kekurangan footage, judul & deskripsi, dan teks thumbnail.

Bawaannya, tugas premium dikerjakan **Claude lewat mode tempel manual**: TravelCut menyiapkan
paket prompt, Anda menyalinnya ke chat Claude (claude.ai), lalu menempel jawabannya kembali.
Tidak perlu API key dan tidak ada biaya tambahan di luar langganan Claude Anda.

Claude hanya menerima **ringkasan teks**: transkrip, ringkasan klip, catatan lokasi. Gambar, video,
dan suara tidak pernah dikirim.

## Siapa mengerjakan apa

Lihat di **Pengaturan → Model AI → Model per tugas**. Kolom *Dikerjakan oleh* menunjukkan siapa
yang mengerjakan tiap tugas dengan pengaturan sekarang.

| Pilihan "Tugas premium dikerjakan oleh" | Artinya |
| --- | --- |
| Claude, tempel manual (tanpa API key) | Pipeline berhenti di tugas premium dan menunggu jawaban yang Anda tempel |
| Model lokal saja (model cadangan) | Tidak ada jeda; tugas premium dikerjakan model cadangan (`llm.fallback`). Hasilnya biasanya kurang bagus |

Di `config.yaml` pilihan ini adalah `llm.premium_provider` (`manual` atau `none`). Nilai
`claude_code` dan `anthropic_api` sudah dipesan untuk versi berikutnya, tetapi belum tersedia.

Untuk memindahkan satu tugas ke model lokal, ganti `premium` di tabel dengan nama model, misalnya
`ollama:qwen2.5:7b`. Tugas yang membaca gambar (*Membaca gambar keyframe*) tidak boleh diarahkan
ke premium; pengaturan seperti itu ditolak saat disimpan.

## Langkah demi langkah mode tempel manual ke chat Claude

1. Jalankan pipeline seperti biasa (**Proses semua tahap** di halaman Pipeline, atau
   `travelcut run <proyek>`).
2. Saat tiba di tugas premium, pipeline berhenti. Di halaman Pipeline muncul kartu
   **Menunggu jawaban Claude**, dan *Langkah berikutnya* menyebut berapa tugas yang menunggu.
   Riwayat pekerjaan menandainya *Menunggu jawaban Claude*. Hasil tahap sebelumnya tetap tersimpan.
3. Klik **Salin prompt**. Isinya juga tampil di bawah tombol, jadi bisa disalin manual kalau
   browser menolak menyalin otomatis (misalnya saat dibuka lewat HP di jaringan rumah).
4. Buka chat baru di claude.ai, tempel paket prompt, lalu kirim.
5. Salin **seluruh** jawaban Claude. Teks pembuka atau penutup tidak apa-apa ikut tersalin; yang
   dipakai hanya blok JSON-nya.
6. Tempel di kotak **Tempel seluruh jawaban Claude di sini**, lalu klik **Kirim jawaban**.
7. Jika jawaban sesuai format, muncul *Jawaban diterima. Pipeline dilanjutkan otomatis.* Pipeline
   jalan lagi sampai selesai atau sampai tugas premium berikutnya (misalnya judul & deskripsi
   setelah rencana edit). Ulangi langkah 3–6 untuk tugas itu.

Satu video biasanya butuh 3 tugas: **Rencana edit**, **Teks thumbnail**, dan **Judul &
deskripsi**. Format tambahan (misalnya Shorts) punya tugasnya sendiri; namanya ditandai dalam
kurung, misalnya *Rencana edit (shorts)*.

### Jika jawaban ditolak

Pesan *Jawaban belum sesuai format* muncul bersama daftar masalahnya, misalnya
`/sections: wajib ada`. Salin daftar itu ke chat Claude yang sama dan minta Claude memperbaiki
jawabannya, lalu tempel jawaban baru.

Untuk rencana edit, TravelCut juga memeriksa isinya, misalnya durasi total dan potongan yang
tidak ada di footage. Jika ada yang perlu diperbaiki, kartu **Menunggu jawaban Claude** muncul
lagi dengan paket prompt baru yang sudah berisi daftar perbaikan. Salin, tempel ke Claude, dan
kirim jawabannya seperti biasa (maksimal 3 putaran perbaikan).

Daftar perbaikannya juga tampil di kartu itu, dan di terminal saat `travelcut run` berhenti:

```text
⏸ Jawaban Claude untuk tugas story_plan-panduan_keluarga sudah terbaca, tetapi perlu diperbaiki:

- Total durasi 137.8 dtk; harus 100.4–135.8 dtk (target 118.1 dtk ±15%).

Paket prompt BARU sudah berisi daftar ini. Jawaban lama tidak perlu dikirim lagi.
```

Menjalankan `travelcut run` lagi tanpa jawaban baru tidak mengubah apa pun. `travelcut answer <proyek>`
menampilkan daftar yang sama.

### Lewati, pakai model lokal

Tombol **Lewati, pakai model lokal** membuat tugas itu dikerjakan model cadangan, dan pipeline
dilanjutkan. Pilihan ini berlaku sampai Anda memilih **Tanya Claude lagi** di daftar *Tugas yang
sudah selesai*; setelah itu, jalankan ulang tahapnya agar Claude ditanya.

## Nama keluarga disamarkan

Sebelum paket prompt dibuat, nama keluarga diganti dengan perannya, misalnya *Rara* menjadi
*Kakak* dan *Bima* menjadi *Adik*. Saat jawaban diterima, peran itu dikembalikan menjadi nama.

- Nama dan peran diambil dari **Kamus istilah** (`data/glossary.yaml`, bagian `family`, lihat
  [02-ingest.md](02-ingest.md)) dan dari brief proyek ([08-saran-footage.md](08-saran-footage.md)).
- Ejaan lain di kamus (misalnya *Rara* dan *Raraa*) ikut diganti.
- Dua orang dengan peran sama diberi nomor: *Anak 1*, *Anak 2*.
- File di folder `manual/` hanya berisi peran, tidak pernah nama asli.

Matikan di **Pengaturan → Model AI** (`llm.anonymize_names: false`) hanya jika Anda tidak keberatan
nama anak terkirim ke Claude.

## Lewat terminal

Saat pipeline berhenti, `travelcut run` keluar dengan kode 3 dan menampilkan langkahnya:

```text
⏸ Menunggu jawaban Claude untuk tugas story_plan-panduan_keluarga.
  1. Salin paket prompt ke chat Claude: travelcut answer pantai-juli story_plan-panduan_keluarga --prompt
  2. Simpan seluruh jawaban Claude ke file, lalu: travelcut answer pantai-juli story_plan-panduan_keluarga jawaban.txt
     Atau pakai model lokal saja: travelcut answer pantai-juli story_plan-panduan_keluarga --lewati
  3. Lanjutkan: travelcut run pantai-juli
```

```bash
travelcut answer pantai-juli                                   # daftar tugas dan statusnya
travelcut answer pantai-juli story_plan-panduan_keluarga --prompt | wl-copy   # salin paket prompt
travelcut answer pantai-juli story_plan-panduan_keluarga jawaban.txt          # kirim jawaban
xclip -o | travelcut answer pantai-juli story_plan-panduan_keluarga -         # jawaban dari clipboard
travelcut answer pantai-juli story_plan-panduan_keluarga --lewati             # pakai model lokal
travelcut answer pantai-juli story_plan-panduan_keluarga --tanya-lagi         # batalkan --lewati
travelcut run pantai-juli                                      # lanjutkan pipeline
```

Di terminal pipeline tidak lanjut sendiri: jalankan `travelcut run` lagi setelah menjawab. Di
browser, pipeline lanjut otomatis.

## Isi folder manual

Semua file mode tempel ada di `work/<proyek>/manual/` di folder data:

| File | Isi |
| --- | --- |
| `<tugas>.prompt.md` | Paket prompt: instruksi, data ringkas, JSON schema, contoh bentuk jawaban |
| `<tugas>.schema.json` | Bentuk jawaban yang diterima |
| `<tugas>.answer.json` | Jawaban terakhir yang lolos pemeriksaan (nama masih berupa peran) |
| `answers/` | Semua jawaban, satu per paket prompt, supaya jawaban lama dipakai lagi saat tahap diulang |
| `<tugas>.skipped` | Tanda bahwa tugas ini dilewati |

Menjalankan ulang tahap dengan data yang sama memakai jawaban yang sudah ada, tanpa bertanya lagi.
Jika datanya berubah (misalnya transkrip diperbaiki), paket prompt baru dibuat dan Claude ditanya
lagi.

## Masalah yang sering terjadi

| Pesan | Artinya dan solusinya |
| --- | --- |
| `Jawaban belum sesuai format` | Salin daftar masalahnya ke chat Claude, minta diperbaiki, lalu tempel jawaban baru |
| `Jawaban tidak berisi JSON` | Yang tersalin bukan jawaban Claude, atau terpotong. Salin ulang seluruh jawabannya |
| `... sudah terbaca, tetapi perlu diperbaiki` | Isi jawaban melanggar aturan. Salin paket prompt yang baru, lalu kirim jawaban baru |
| `Tidak ada paket prompt untuk tugas ...` | Nama tugas salah. Lihat daftar dengan `travelcut answer <proyek>` |
| `... mengirim gambar dan tidak bisa dikerjakan lewat Claude` | Arahkan tugas itu ke model lokal di **Model per tugas** |
| `llm.premium_provider = ... belum tersedia` | `claude_code` dan `anthropic_api` belum dibuat. Pilih `manual` atau `none` |
| Pipeline tidak lanjut setelah jawaban dikirim | Ada pekerjaan lain yang sedang berjalan. Tunggu selesai, lalu klik **Lanjutkan semua tahap** |
