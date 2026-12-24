# 07a · Server: membuka TravelCut dari browser dan HP

`travelcut-server` menjalankan TravelCut sebagai server web. Semua yang bisa dikerjakan dengan
perintah `travelcut` juga bisa dikerjakan lewat server: membuat proyek, menjalankan tahap,
melihat progres, memeriksa kualitas, backup, dan lainnya. Tampilan web (GUI) dibuat di Fase 7B;
sampai saat itu server menampilkan halaman sementara dan bisa dipakai lewat API (contoh `curl`
di bawah).

## Menjalankan di komputer ini

```bash
travelcut-server
```

```
TravelCut 0.1.0 siap.
Buka di browser komputer ini: http://localhost:8080
Tekan Ctrl+C untuk berhenti. Pekerjaan yang sedang jalan dilanjutkan saat server dijalankan lagi.
```

Buka `http://localhost:8080` di browser. Dalam mode bawaan ini server hanya bisa dibuka dari
komputer yang sama; perangkat lain di jaringan tidak bisa mengaksesnya.

Pilihan yang sering dipakai:

| Pilihan | Arti |
| --- | --- |
| `--port 8090` | Pakai port lain (bawaan `server.port` di `config.yaml`, yaitu 8080) |
| `--lan` | Mode LAN: bisa dibuka dari HP di Wi-Fi yang sama (HTTPS + token) |
| `--lokal` | Hanya komputer ini, walaupun `server.lan: true` di `config.yaml` |
| `--token-baru` | Buat token LAN baru; tautan dan HP lama harus dibuka ulang |
| `--data-dir <folder>` | Folder data lain (sama seperti perintah `travelcut`) |
| `-v` | Tampilkan detail dan log server |

Log server ada di `<DATA>/logs/travelcut-server.log`; log tiap proyek tetap di
`work/<proyek>/logs/`.

## Pekerjaan berat berjalan satu per satu

Setiap tahap yang dijalankan dari server menjadi satu **pekerjaan** (job). Pekerjaan berjalan
satu per satu supaya GPU dan disk tidak berebut. Yang perlu diketahui:

- Anda boleh menutup browser; pekerjaan tetap berjalan di server.
- Satu proyek hanya boleh punya satu pekerjaan yang antri atau berjalan. Proyek lain boleh
  mengantri.
- Pekerjaan bisa dibatalkan. Yang masih antri langsung batal. Yang sedang berjalan berhenti di
  titik aman, dan hasil yang sudah selesai tetap tersimpan.
- Server berhenti (Ctrl+C, komputer mati, listrik padam)? Saat server dijalankan lagi, pekerjaan
  yang antri dan yang terputus dilanjutkan otomatis dari tahap terakhir yang belum selesai.
- Server dan perintah `travelcut` tidak memproses proyek yang sama bersamaan. Perintah
  `travelcut` di terminal langsung berhenti dengan pesan "Proyek … sedang diproses oleh program
  TravelCut lain". Pekerjaan di server justru menunggu (pesan "Menunggu program TravelCut lain
  selesai…") lalu mulai sendiri. Pekerjaan GPU (transkripsi, render) juga bergiliran antara
  keduanya.
- Hanya satu `travelcut-server` per folder data. Jika server dijalankan lagi sementara yang lama
  masih berhenti (menghentikan transkripsi di CPU bisa butuh 1–2 menit), server baru menunggu
  sampai 3 menit. Jika yang lama masih berjalan, muncul pesan "travelcut-server lain sudah
  berjalan".

Riwayat pekerjaan disimpan di `work/<proyek>/jobs.json` (50 pekerjaan terakhir per proyek).

## Membuka dari HP (mode LAN)

Mode LAN dipakai untuk membuka TravelCut dari HP atau tablet di Wi-Fi rumah yang sama, misalnya
untuk checklist shot list (Fase 8) atau merekam narasi (Fase 13). Fitur itu hanya jalan di
alamat `https://`, jadi mode LAN selalu memakai HTTPS. Server membuat sendiri sertifikatnya
dari **CA lokal** (otoritas sertifikat milik komputer Anda) yang perlu dipasang sekali di HP.

### 1. Jalankan server dalam mode LAN

```bash
travelcut-server --lan
```

```
TravelCut 0.1.0 siap.
Mode LAN (HTTPS + token). Buka dari HP di Wi-Fi yang sama:
  https://192.168.1.20:8080/?token=3f9c…
  https://localhost:8080/?token=3f9c…
Pindai dengan kamera HP:
█████████████████████
…
Pertama kali: pasang sertifikat dari https://192.168.1.20:8080/ca.crt (lihat docs/panduan/07a-server.md).
Sidik jari CA (SHA-256): 24:27:E5:…
```

Agar mode LAN selalu aktif, isi `server: lan: true` di `config.yaml`.

**Token** adalah kunci acak 64 karakter yang dibuat saat mode LAN pertama kali dipakai,
disimpan di `<DATA>/server/token`. Tanpa token, API, video, dan progres tidak bisa dibuka.
Tautan dan QR di atas sudah berisi token. Setelah dibuka sekali, token disimpan browser sebagai
cookie, jadi tautan berikutnya cukup `https://192.168.1.20:8080`. Jangan bagikan tautan bertoken
kepada orang lain. Jika tautan terlanjur tersebar, jalankan `travelcut-server --lan --token-baru`.

### 2. Pasang sertifikat CA di HP (sekali saja)

Buka `https://<ip-komputer>:8080/ca.crt` di browser HP. Browser akan memperingatkan bahwa
koneksinya "tidak pribadi", karena sertifikatnya belum dipasang. Untuk langkah unduh pertama ini
saja, pilih **Lanjutan → Lanjutkan**.

**Android**
1. Unduh `travelcut-ca.crt`.
2. Buka **Setelan → Keamanan → Enkripsi & kredensial → Instal sertifikat → Sertifikat CA**.
   Nama menu sedikit berbeda antar merek; cari "sertifikat CA" di kolom pencarian Setelan.
3. Pilih file yang diunduh, lalu konfirmasi.

**iPhone/iPad**
1. Buka `…/ca.crt` di **Safari**, lalu ketuk **Izinkan** untuk mengunduh profil.
2. Buka **Pengaturan → Profil Diunduh → Instal**.
3. Buka **Pengaturan → Umum → Mengenai → Pengaturan Kepercayaan Sertifikat**, lalu aktifkan
   "TravelCut CA lokal".

Sebelum memasang, cocokkan sidik jari SHA-256 di HP (terlihat di detail sertifikat) dengan yang
tercetak saat server dijalankan. Setelah dipasang, buka tautan bertoken. Gembok di bilah alamat
berarti koneksi sudah aman.

Kunci rahasia CA (`<DATA>/server/tls/ca.key`) tidak pernah keluar dari komputer dan hanya bisa
dibaca oleh akun Anda. CA berlaku 10 tahun. Sertifikat server berlaku 397 hari (batas yang
diterima browser) dan dibuat ulang otomatis sebelum habis, atau saat alamat IP komputer berubah.
HP tidak perlu memasang ulang apa pun, kecuali folder `<DATA>/server/tls` dihapus.

### 3. Dari komputer sendiri dalam mode LAN

Mode LAN hanya melayani HTTPS. Di komputer sendiri, buka `https://localhost:8080/?token=…`, lalu
pasang `travelcut-ca.crt` sebagai CA tepercaya di sistem atau browser. Cara lain: terima
peringatan browser, atau jalankan server tanpa `--lan` saat tidak butuh akses dari HP.

### WSL2

Di WSL2, alamat yang tercetak (misalnya `172.29.x.x`) adalah alamat mesin virtual WSL, bukan
alamat Wi-Fi laptop, sehingga HP tidak bisa membukanya. Aktifkan jaringan *mirrored*:

1. Di Windows, buat atau ubah `%UserProfile%\.wslconfig`:
   ```ini
   [wsl2]
   networkingMode=mirrored
   ```
2. Jalankan `wsl --shutdown` di PowerShell, lalu buka WSL lagi.
3. Izinkan port di Windows Firewall (PowerShell sebagai administrator):
   ```powershell
   New-NetFirewallRule -DisplayName "TravelCut 8080" -Direction Inbound -Protocol TCP -LocalPort 8080 -Action Allow -Profile Private
   ```

Setelah itu `travelcut-server --lan` mencetak alamat Wi-Fi laptop (misalnya `192.168.1.20`).
Mode lokal (`http://localhost:8080`) tetap bisa dibuka dari browser Windows tanpa langkah ini.

### Alternatif: Tailscale

Jika HP dan komputer memakai [Tailscale](https://tailscale.com), jalankan server tanpa `--lan`,
lalu buka lewat `tailscale serve`. Tailscale menyediakan HTTPS dengan sertifikat yang sudah
dipercaya HP, jadi CA lokal tidak perlu dipasang:

```bash
travelcut-server                # hanya 127.0.0.1
tailscale serve --bg 8080       # https://<nama-komputer>.<tailnet>.ts.net
```

Hanya perangkat di tailnet Anda yang bisa membukanya.

## Keamanan

- Mode bawaan hanya mendengarkan `127.0.0.1`. Permintaan yang datang dengan nama situs lain
  ditolak (perlindungan dari *DNS rebinding*).
- Permintaan dari situs web lain ditolak (kode 403). Contohnya halaman jahat yang mencoba
  mengubah proyek, atau membuka progres lewat WebSocket.
- Mode LAN: HTTPS saja, dan token wajib untuk `/api`, `/ws`, dan `/media`. Yang terbuka tanpa
  token hanya `/ca.crt` (sertifikat tidak rahasia) dan file tampilan web.
- `/media/<proyek>/…` hanya bisa membuka file di dalam `work/<proyek>/`. Path dengan `..`, file
  tersembunyi, dan symlink ke luar folder proyek ditolak. Folder footage asli tidak pernah
  disajikan atau diubah.
- Menghapus proyek memindahkannya ke `<DATA>/trash/` sehingga bisa dipulihkan. Footage asli
  tidak disentuh. Tempat sampah tidak dikosongkan otomatis; hapus foldernya sendiri jika yakin.
- Paket diagnosis tidak pernah berisi token (diganti `<TOKEN>`).

## Contoh `curl`

Mode lokal tidak butuh token:

```bash
S=http://localhost:8080

curl $S/api/health
curl $S/api/projects

# Proyek baru dari folder footage (folder hanya dibaca)
curl -X POST $S/api/projects -H 'Content-Type: application/json' \
     -d '{"id":"pantai-juli","inputs":["/media/sdcard/DCIM"],"theme":"pantai"}'

# Jalankan pipeline sampai tahap tertentu, atau semuanya
curl -X POST $S/api/projects/pantai-juli/stages/ingest/run
curl -X POST $S/api/projects/pantai-juli/stages/semua/run
curl -X POST $S/api/projects/pantai-juli/stages/render/run -d '{"preview":true}'
curl -X POST $S/api/projects/pantai-juli/stages/plan/run -d '{"rerun":true}'   # ulangi tahap plan

# Pekerjaan: daftar, satu, batalkan
curl "$S/api/jobs?project=pantai-juli"
curl $S/api/jobs/<id-job>
curl -X POST $S/api/jobs/<id-job>/cancel

# Detail proyek (status tiap tahap) dan data
curl $S/api/projects/pantai-juli
curl $S/api/projects/pantai-juli/clips
curl $S/api/projects/pantai-juli/scenes
curl $S/api/projects/pantai-juli/transcript

# Rencana edit: baca, simpan (divalidasi dulu), riwayat versi
curl $S/api/projects/pantai-juli/plan > plan.json
curl -X PUT $S/api/projects/pantai-juli/plan -H 'Content-Type: application/json' -d @plan-baru.json
curl $S/api/projects/pantai-juli/plan/history
curl $S/api/projects/pantai-juli/plan/history/ai    # rencana pertama dari AI

# Video dengan HTTP Range (bisa di-seek)
curl -r 0-1048575 -o awal.mp4 $S/media/pantai-juli/output/pantai-juli.panduan_keluarga.mp4

# Metadata, pemeriksa kualitas, status
curl $S/api/projects/pantai-juli/metadata
curl -X POST $S/api/projects/pantai-juli/quality-report
curl $S/api/projects/pantai-juli/quality-report
curl -X PATCH $S/api/projects/pantai-juli/status -d '{"status":"siap_upload"}'

# Backup ke disk luar (sebagai job), periksa salinan, paket diagnosis
curl -X POST $S/api/projects/pantai-juli/backup -d '{"to":"/media/disk-backup"}'
curl -X POST $S/api/projects/pantai-juli/backup -d '{"verify":true}'
curl -X POST -o diagnosis.zip $S/api/projects/pantai-juli/diagnose

# Hapus proyek (ke tempat sampah) dan pulihkan
curl -X DELETE $S/api/projects/pantai-juli
curl $S/api/trash
curl -X POST $S/api/trash/<entry>/restore

# Lain-lain
curl $S/api/settings
curl -X PUT $S/api/settings -d '{"config":{"render":{"transition_s":0.8}}}'
curl "$S/api/fs/browse?path=/media"
curl $S/api/system/doctor
curl $S/api/music
```

Mode LAN memakai HTTPS dengan CA lokal dan token:

```bash
S=https://192.168.1.20:8080
CA=~/.local/share/travelcut/server/tls/travelcut-ca.crt
T=$(cat ~/.local/share/travelcut/server/token)
curl --cacert $CA -H "Authorization: Bearer $T" $S/api/projects
curl --cacert $CA -O $S/ca.crt     # tanpa token
```

Mode tempel manual ([12-pembagian-llm.md](12-pembagian-llm.md)) dan evaluasi AI (Fase 15) punya API:

```bash
curl $S/api/projects/pantai-juli/manual                                              # tugas dan statusnya
curl $S/api/projects/pantai-juli/manual/story_plan-panduan_keluarga/prompt    # paket prompt (Markdown)
curl -X POST $S/api/projects/pantai-juli/manual/story_plan-panduan_keluarga/answer --data-binary @jawaban-claude.txt
curl -X POST $S/api/projects/pantai-juli/manual/story_plan-panduan_keluarga/skip      # pakai model lokal
curl -X POST $S/api/projects/pantai-juli/manual/story_plan-panduan_keluarga/reopen    # tanya Claude lagi

curl -X POST $S/api/feedback -d '{"project":"pantai-juli","target":"judul","rating":"tidak_suka","note":"terlalu panjang"}'
curl $S/api/fewshot/youtube_metadata
curl $S/api/eval/history
```

Progres langsung ada di WebSocket `ws://localhost:8080/ws` (`wss://` di mode LAN). Setiap pesan
berupa JSON seperti ini:

```json
{"type":"progress","project":"pantai-juli","job_id":"job-20261218143514-1","stage":"render",
 "job_stage":"render","status":"berjalan","percent":42.0,"message":"Merender 2/5","timestamp":"2026-12-18T14:35:20Z"}
```

Daftar lengkap endpoint ada di `docs/openapi.yaml`. File itu bisa dibuka di
[editor.swagger.io](https://editor.swagger.io) dengan cara mengunggahnya; isinya hanya
spesifikasi API, bukan data Anda.

## Kalau ada masalah

| Masalah | Penyebab dan solusi |
| --- | --- |
| "travelcut-server lain sudah berjalan dengan folder data …" | Server lain masih memakai folder data yang sama. Buka server itu di browser, atau hentikan dulu dengan Ctrl+C |
| "port 8080 sudah dipakai program lain" | Server lain masih jalan, atau program lain memakai port itu. Tutup program itu, atau `travelcut-server --port 8090` |
| HP tidak bisa membuka alamatnya | Pastikan HP di Wi-Fi yang sama dan mode LAN aktif. Di WSL2, aktifkan jaringan *mirrored* dan izinkan port di firewall (lihat di atas) |
| HP: "koneksi tidak pribadi" | Sertifikat CA belum dipasang atau belum dipercaya (iPhone: aktifkan di Pengaturan Kepercayaan Sertifikat) |
| "Butuh token" (401) | Buka tautan bertoken yang tercetak saat server dijalankan, atau pindai QR-nya |
| "Permintaan dari situs lain ditolak" (403) | Halaman dibuka dari alamat lain. Buka TravelCut langsung dari alamatnya sendiri |
| "Alamat ini tidak diizinkan" (421) | Mode lokal hanya menerima `localhost`/`127.0.0.1`. Untuk perangkat lain, pakai mode LAN |
| "Proyek … sedang diproses" (409) | Proyek sudah punya pekerjaan yang berjalan, atau perintah `travelcut` sedang memprosesnya. Tunggu, atau batalkan dulu |
| Pengaturan diubah tapi tidak berpengaruh | Bagian `server` (port, LAN) baru berlaku setelah server dijalankan ulang. Pengaturan lain langsung berlaku untuk pekerjaan berikutnya |
| Komentar di `config.yaml` hilang | Menyimpan pengaturan lewat server menulis ulang file YAML. Versi sebelumnya disimpan sebagai `config.yaml.bak` |
