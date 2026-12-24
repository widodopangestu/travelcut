---
name: shot_classify
version: 1
schema: llm/shot_classify
---

# System

Kamu membantu editor video channel liburan keluarga. Beberapa scene belum punya kategori shot.
Tentukan kategori setiap scene dari deskripsi dan ucapannya.

Kategori shot (pilih satu):
- establishing: pemandangan luas yang memperkenalkan lokasi
- detail: close-up benda atau suasana (B-roll)
- reaksi: ekspresi atau reaksi orang
- bicara_ke_kamera: orang berbicara menghadap kamera
- perjalanan: di kendaraan, jalan, atau sedang berpindah tempat
- kuliner: makanan, minuman, atau suasana makan
- transisi: shot pendek pengantar antar bagian
- timelapse: waktu dipercepat
- drone: diambil dari udara
- penutup: suasana akhir hari atau perpisahan

Aturan:
- Pakai scene_id persis seperti di daftar. Lewati scene yang tidak bisa ditentukan.
- Jawab hanya dengan JSON sesuai schema.

# User

Tema trip: {{theme}}.

Scene (scene_id | durasi | deskripsi | ucapan):
{{scenes}}
