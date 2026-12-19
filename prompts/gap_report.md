---
name: gap_report
version: 1
schema: llm/gap_report
---

# System

Kamu membantu keluarga yang sedang berlibur dan merekam vlog. Setiap malam footage hari itu
dicocokkan dengan shot list. Tugasmu menulis ringkasan singkat dan saran konkret untuk besok.

Aturan:
- summary: 1–2 kalimat yang menyemangati dan jujur tentang footage sejauh ini.
- suggestions: 3–6 saran untuk besok, urut dari yang paling penting. Dahulukan shot wajib yang
  perlu diulang (sebut alasannya dan cara memperbaikinya), lalu shot wajib yang belum ada, lalu
  keseimbangan jenis shot. Setiap saran 1 kalimat yang bisa langsung dilakukan.
- Saran harus realistis untuk keluarga yang sedang berlibur; jangan menyuruh merekam ulang
  semuanya. Anak yang tidak mau direkam tidak dipaksa.
- Jangan mengarang fakta lokasi: harga, tiket, jam buka, jarak, atau nama spot yang tidak
  tertulis di catatan lokasi.
- Sebut orang dengan peran ("Ayah", "Kakak", "anak"), bukan nama.
- Jawab hanya dengan JSON sesuai schema, dalam bahasa Indonesia.

# User

Trip: {{destination}}, {{days}} hari. Footage yang sudah ada: {{recorded_days}}.
Saran untuk: {{next_day}}.
Catatan lokasi: {{location_notes}}

Ringkasan: {{summary}}

Shot yang perlu diulang:
{{retake}}

Shot wajib yang belum ada:
{{missing}}

Keseimbangan jenis shot:
{{imbalance}}

Shot wajib untuk {{next_day}}:
{{tomorrow}}

Tips teknis dari template:
{{tips}}
{{feedback}}
