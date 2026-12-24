# 07b · Glosarium

Istilah yang muncul di TravelCut, dijelaskan dengan bahasa sehari-hari. Kata bergaris
titik-titik di GUI memakai arti dari tabel ini.

| Istilah | Arti |
| --- | --- |
| **AI premium** | Tugas AI yang paling menentukan kualitas cerita (rencana edit, judul, teks thumbnail). Bawaannya dikerjakan Claude lewat mode tempel manual. |
| **Anonimisasi** | Nama keluarga diganti perannya (Kakak, Adik) sebelum teks dikirim ke Claude, lalu dikembalikan saat jawaban diterima. |
| **B-roll** | Gambar pendukung tanpa orang bicara (pemandangan, detail, suasana) yang ditempel di atas cerita. |
| **Bagian cerita** | Potongan besar video: hook, perjalanan, spot, penutup. Rencana edit disusun per bagian. |
| **Bank Musik** | Kumpulan lagu bebas royalti milik channel di music/library/, lengkap dengan mood, tempo, dan data lisensinya. |
| **Bank video** | Video yang sudah selesai tetapi belum tayang (Siap upload atau Terjadwal). Bank 3–4 video membuat jadwal tetap aman saat minggu sedang sibuk. |
| **Bitrate** | Banyaknya data per detik video. Makin tinggi, makin tajam tetapi makin besar filenya. |
| **Blue hour** | Sekitar 20 menit sebelum matahari terbit dan setelah terbenam; langit biru lembut, cocok untuk suasana tenang. |
| **BPM** | Ketukan per menit (tempo lagu). Lagu tenang sekitar 60–90 BPM, lagu pantai ceria sekitar 100–130 BPM. |
| **Brief trip** | Ringkasan trip sebelum berangkat: tujuan, tanggal, anggota keluarga, aktivitas, peralatan, dan catatan lokasi. Dasar pembuatan shot list. |
| **CA lokal** | "Otoritas sertifikat" buatan komputer Anda sendiri, dipasang sekali di HP agar koneksi HTTPS ke TravelCut dipercaya. |
| **CC BY / NC / ND** | Lisensi Creative Commons. BY: wajib mencantumkan kredit. NC: hanya non-komersial (berisiko bila channel dimonetisasi). ND: tidak boleh diubah atau dipotong. |
| **Chapter** | Daftar waktu di deskripsi YouTube (0:00 Pembuka, 1:20 Pantai, …) yang membagi video menjadi bab. |
| **Crop 9:16** | Memotong gambar horizontal agar pas di layar HP berdiri. TravelCut menggeser potongannya mengikuti orang. |
| **Ducking** | Musik dikecilkan otomatis saat ada orang bicara, lalu dikeraskan lagi. |
| **End screen** | 20 detik terakhir video, tempat YouTube menaruh tombol video lain dan subscribe. |
| **Establishing shot** | Gambar lebar pembuka yang menunjukkan tempat, misalnya pantai dari kejauhan. |
| **Evaluasi 3 bulanan** | Obrolan keluarga tiap 3 bulan: masih menyenangkan? Apa yang dipertahankan dan diubah? Disimpan di komputer ini saja. |
| **Evaluasi footage** | Pengecekan malam hari: footage dicocokkan dengan shot list, lalu muncul daftar yang perlu diulang dan saran untuk besok. |
| **Folder brand** | Folder `brand` di folder data TravelCut berisi logo, intro, outro, gambar end screen, dan font channel. Dipakai otomatis di setiap render dan thumbnail (panduan 13). |
| **Footage** | Video mentah hasil rekaman kamera atau HP. TravelCut tidak pernah mengubahnya. |
| **Format video** | Resep sebuah video: bagian cerita, porsi durasi, mood musik, dan rasio gambar. Contoh: Panduan Keluarga, Shorts. |
| **Golden hour** | Sekitar satu jam setelah matahari terbit dan sebelum terbenam; cahayanya hangat dan lembut. |
| **Hook** | Beberapa detik pertama video yang membuat penonton ingin terus menonton. |
| **Ingest** | Tahap Impor footage: membaca klip, mengurutkan menurut waktu rekam, dan membuat proxy. |
| **Job** | Satu pekerjaan di server, misalnya "jalankan sampai Render". Job berjalan satu per satu. |
| **Kartu rekap** | Panel di atas video yang menampilkan total biaya trip atau nilai dari anak-anak. |
| **Keyframe** | Satu gambar diam yang mewakili sebuah scene. |
| **Lisensi lagu** | Izin memakai lagu: sumber, jenis lisensi, URL halaman lagu, file bukti, dan teks kredit. Lagu baru dipakai saat render bila kelimanya lengkap. |
| **LUFS** | Ukuran kekerasan suara. YouTube menyamakan video ke sekitar −14 LUFS. |
| **Metadata** | Judul, deskripsi, tag, dan chapter video. |
| **Mode Di Lokasi** | Tampilan shot list di HP untuk mencentang shot saat merekam. Tetap bisa dipakai tanpa sinyal. |
| **Mode LAN** | Cara menjalankan server agar bisa dibuka dari HP di Wi-Fi yang sama, dengan HTTPS dan token. |
| **Mode tempel manual** | Cara memakai Claude tanpa API key: salin paket prompt ke chat Claude, lalu tempel jawabannya kembali ke TravelCut. |
| **Model cadangan** | Model lokal (Ollama) yang mengerjakan tugas premium saat dilewati atau saat mode tempel manual tidak dipakai. |
| **Mood musik** | Suasana lagu (misalnya pantai_ceria, haru, energik) yang dipakai untuk memilih lagu tiap bagian cerita. |
| **Narasi** | Suara Anda sendiri yang direkam terpisah (pembuka, rekap biaya, penutup), lalu ditempatkan sebagai segmen di rencana edit dengan gambar B-roll di bawahnya (panduan 13). |
| **OFL** | SIL Open Font License: lisensi font bebas yang boleh dipakai di video komersial dan thumbnail. Semua font di fonts.google.com berlisensi bebas, sebagian besar OFL. |
| **Ollama** | Program yang menjalankan model AI di komputer Anda sendiri, tanpa internet. |
| **Paket prompt** | Teks lengkap untuk chat Claude: instruksi, data ringkas, dan bentuk jawaban yang diminta. |
| **Penyamaan warna** | Koreksi warna per perangkat agar footage HP dan kamera aksi terlihat seragam, mengikuti satu kamera acuan, sebelum preset tema dipakai. |
| **Peredam noise** | Filter yang mengurangi desis, kipas, atau angin di rekaman narasi: afftdn (bawaan) atau arnndn/RNNoise (butuh file model .rnnn). |
| **Pipeline** | Urutan tahap pemrosesan dari footage sampai video siap upload. |
| **Preview** | Render cepat dengan resolusi kecil untuk meninjau urutan sebelum render akhir. |
| **Proxy** | Salinan kecil dari setiap klip agar ringan diputar dan dianalisis. File aslinya tetap utuh. |
| **PWA** | Situs yang bisa dipasang seperti aplikasi di HP dan tetap terbuka tanpa sinyal. |
| **Rencana edit** | Daftar potongan klip per bagian cerita yang disusun AI dan bisa Anda perbaiki. |
| **Render** | Proses membuat file video jadi dari rencana edit, musik, dan subtitle. |
| **Ritme konten** | Kebiasaan unggah yang dipilih sendiri, misalnya satu video panjang tiap 2 minggu plus 3 Shorts. |
| **Scene** | Bagian sebuah klip dengan gambar yang kurang lebih sama, misalnya satu sudut pandang. |
| **Shorts** | Video vertikal 9:16 berdurasi maksimal 60 detik untuk YouTube Shorts. TravelCut membuat 3 Shorts per trip. |
| **Shot list** | Daftar gambar yang ingin direkam selama trip, dibuat sebelum berangkat di halaman Rencana Rekam. |
| **Slot tayang** | Hari tayang menurut ritme konten (bawaan: Sabtu, tiap 2 minggu). |
| **SRT** | Format file subtitle yang bisa diunggah ke YouTube. |
| **Timelapse** | Rekaman panjang yang dipercepat, misalnya awan bergerak atau matahari terbenam dalam beberapa detik. |
| **Token** | Kunci acak yang membuktikan bahwa perangkat Anda boleh membuka TravelCut dalam mode LAN. |
| **Transkripsi** | Mengubah ucapan di video menjadi teks, lengkap dengan waktunya. |
| **Trip santai** | Trip tanpa target video panjang: hanya Shorts atau tanpa kamera sama sekali, supaya liburan tetap nomor satu. |
| **Whisper** | Model pengenal ucapan yang dipakai untuk transkripsi, berjalan di komputer Anda. |
