# End-to-end CLI: travelcut new -> run --to ingest -> clock -> analyze without Ollama, on synthetic
# footage.
# Run with -DTRAVELCUT=<travelcut> -DWORK=<scratch folder>.

function(run_ok)
  execute_process(COMMAND ${ARGN} OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "Perintah gagal (${rc}): ${ARGN}\n${out}\n${err}")
  endif()
  set(out "${out}${err}" PARENT_SCOPE)
endfunction()

function(expect_contains output needle what)
  string(FIND "${output}" "${needle}" pos)
  if(pos EQUAL -1)
    message(FATAL_ERROR "${what}: \"${needle}\" tidak ditemukan dalam:\n${output}")
  endif()
endfunction()

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/footage")
set(data "${WORK}/data")
run_ok(ffmpeg -hide_banner -nostdin -y -loglevel error -f lavfi -i testsrc=size=320x240:rate=25
       -f lavfi -i sine=frequency=440 -t 1 -c:v libx264 -pix_fmt yuv420p -c:a aac
       -movflags use_metadata_tags -metadata creation_time=2026-07-01T02:00:00Z -metadata make=Contoh -metadata model=Ponsel
       "${WORK}/footage/IMG_0001.MP4")
run_ok(ffmpeg -hide_banner -nostdin -y -loglevel error -f lavfi -i testsrc2=size=320x240:rate=25 -t 1
       -c:v libx264 -pix_fmt yuv420p -movflags use_metadata_tags -metadata creation_time=2026-07-01T02:30:00Z
       -metadata make=ContohCam -metadata "model=ContohCam X9" "${WORK}/footage/GX010001.MP4")

run_ok("${TRAVELCUT}" --data-dir "${data}" new uji-cli --input "${WORK}/footage" --tema pantai --nama "Uji CLI")
expect_contains("${out}" "Langkah berikutnya: travelcut run uji-cli" "new")

execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" new uji-cli --input "${WORK}/footage"
                ERROR_VARIABLE err RESULT_VARIABLE rc)
if(rc EQUAL 0)
  message(FATAL_ERROR "proyek ganda seharusnya ditolak")
endif()
expect_contains("${err}" "sudah ada" "new ganda")

execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" new tema-salah --input "${WORK}/footage" --tema hutan
                ERROR_VARIABLE err RESULT_VARIABLE rc)
expect_contains("${err}" "pantai, pegunungan, atau lainnya" "tema salah")

run_ok("${TRAVELCUT}" --data-dir "${data}" run uji-cli --to ingest)
expect_contains("${out}" "✔ ingest" "run")
if(NOT EXISTS "${data}/work/uji-cli/clips.json")
  message(FATAL_ERROR "clips.json tidak dibuat")
endif()

run_ok("${TRAVELCUT}" --data-dir "${data}" run uji-cli --to ingest)
expect_contains("${out}" "ingest: sudah selesai sebelumnya, dilewati" "run ulang")

execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" run uji-cli --to analisis
                ERROR_VARIABLE err RESULT_VARIABLE rc)
expect_contains("${err}" "tidak dikenal" "tahap salah")

# The action cam clock runs 40 minutes fast: after -0:40 its clip comes before the phone clip.
run_ok("${TRAVELCUT}" --data-dir "${data}" clock uji-cli)
expect_contains("${out}" "ContohCam X9: 1 klip" "clock")
run_ok("${TRAVELCUT}" --data-dir "${data}" clock uji-cli --set "ContohCam X9=-0:40")
expect_contains("${out}" "-0:40:00" "clock --set")
file(READ "${data}/work/uji-cli/clips.json" clips)
string(FIND "${clips}" "gx010001" pos_gopro)
string(FIND "${clips}" "img-0001" pos_phone)
if(pos_gopro GREATER pos_phone)
  message(FATAL_ERROR "urutan klip tidak dihitung ulang setelah --set:\n${clips}")
endif()

execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" clock uji-cli --set "tanpa-sama-dengan"
                ERROR_VARIABLE err RESULT_VARIABLE rc)
expect_contains("${err}" "<perangkat>=<selisih>" "clock --set salah")

execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" run belum-ada ERROR_VARIABLE err RESULT_VARIABLE rc)
expect_contains("${err}" "travelcut new belum-ada" "run proyek tidak ada")

# Analyze without Ollama (an unused local port, never a real Ollama): quality results are kept
# and the message says how to continue.
file(READ "${data}/config.yaml" config)
string(REPLACE "http://127.0.0.1:11434" "http://127.0.0.1:9" config "${config}")
file(WRITE "${data}/config.yaml" "${config}")
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" run uji-cli --from analyze
                OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
if(rc EQUAL 0)
  message(FATAL_ERROR "analyze tanpa Ollama seharusnya gagal:\n${out}\n${err}")
endif()
expect_contains("${out}${err}" "Ollama tidak bisa dihubungi di http://127.0.0.1:9." "analyze tanpa Ollama")
expect_contains("${out}${err}" "lanjutkan dengan: travelcut run uji-cli" "analyze tanpa Ollama")
expect_contains("${out}${err}" "transcribe dilewati (mulai dari tahap analyze)" "analyze tanpa Ollama")
if(NOT EXISTS "${data}/work/uji-cli/scenes.json")
  message(FATAL_ERROR "scenes.json (hasil cek kualitas) tidak disimpan")
endif()

# ---------------------------------------------------------------- Fase 8: shotlist and gaps (without AI)

execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" shotlist uji-cli ERROR_VARIABLE err RESULT_VARIABLE rc)
if(rc EQUAL 0)
  message(FATAL_ERROR "shotlist tanpa brief seharusnya gagal")
endif()
expect_contains("${err}" "--contoh-brief" "shotlist tanpa brief")
# The sample brief is printed without creating a data folder.
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${WORK}/tidak-dibuat" shotlist --contoh-brief
                OUTPUT_VARIABLE sample RESULT_VARIABLE rc)
if(NOT rc EQUAL 0 OR EXISTS "${WORK}/tidak-dibuat")
  message(FATAL_ERROR "shotlist --contoh-brief gagal atau membuat folder data")
endif()
expect_contains("${sample}" "destination:" "shotlist --contoh-brief")
file(WRITE "${WORK}/brief.yaml" "${sample}")
run_ok("${TRAVELCUT}" --data-dir "${data}" shotlist uji-cli --brief "${WORK}/brief.yaml" --tanpa-ai)
expect_contains("${out}" "## Hari ke-1" "shotlist")
expect_contains("${out}" "## Keselamatan" "shotlist")
run_ok("${TRAVELCUT}" --data-dir "${data}" shotlist uji-cli --tanpa-ai)
expect_contains("${out}" "Brief belum berubah" "shotlist ulang")
run_ok("${TRAVELCUT}" --data-dir "${data}" gaps uji-cli --tanpa-ai)
expect_contains("${out}" "Belum ada" "gaps")
if(NOT EXISTS "${data}/work/uji-cli/gap_report.json" OR NOT EXISTS "${data}/work/uji-cli/gap_report.md")
  message(FATAL_ERROR "gaps tidak menyimpan gap_report.json dan gap_report.md")
endif()
run_ok("${TRAVELCUT}" --data-dir "${data}" gaps uji-cli --tanpa-ai --json)
string(JSON missing_count LENGTH "${out}" missing)
if(missing_count EQUAL 0)
  message(FATAL_ERROR "footage uji 2 detik seharusnya belum memenuhi shot list:\n${out}")
endif()

# plan-edit: no plan yet, then an invalid plan (the clips are far too short for 60 s).
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" plan-edit uji-cli --cek
                ERROR_VARIABLE err RESULT_VARIABLE rc)
expect_contains("${err}" "travelcut run uji-cli --to plan" "plan-edit tanpa rencana")

file(READ "${data}/work/uji-cli/clips.json" clips)
string(JSON first_clip GET "${clips}" clips 0 id)
file(WRITE "${data}/work/uji-cli/edit_plan.panduan_keluarga.json" "{
  \"schema_version\": 1, \"format\": \"panduan_keluarga\", \"target_duration_s\": 60, \"end_screen_s\": 20,
  \"sections\": [{\"id\": \"hook\", \"title\": \"Hook\", \"segments\": [
    {\"id\": \"h1\", \"kind\": \"klip\", \"clip_id\": \"${first_clip}\", \"start_s\": 0, \"end_s\": 1}]}]
}")
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" plan-edit uji-cli --cek
                OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
if(rc EQUAL 0)
  message(FATAL_ERROR "plan-edit --cek seharusnya gagal untuk rencana tidak valid:\n${out}\n${err}")
endif()
expect_contains("${err}" "Rencana edit belum valid" "plan-edit --cek")
expect_contains("${err}" "Bagian wajib \"spot\"" "plan-edit --cek")
expect_contains("${err}" "lebih pendek dari 1.5 detik" "plan-edit --cek")
expect_contains("${out}" "total" "plan-edit --cek")

# With an editor that changes nothing: the plan is checked after the editor closes and a
# backup is kept.
execute_process(COMMAND "${CMAKE_COMMAND}" -E env "EDITOR=${CMAKE_COMMAND} -E true" --unset=VISUAL
                        "${TRAVELCUT}" --data-dir "${data}" plan-edit uji-cli
                OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
expect_contains("${out}" "Membuka edit_plan.panduan_keluarga.json" "plan-edit dengan EDITOR")
expect_contains("${err}" "edit_plan.panduan_keluarga.json.bak" "plan-edit dengan EDITOR")
if(NOT EXISTS "${data}/work/uji-cli/edit_plan.panduan_keluarga.json.bak")
  message(FATAL_ERROR "plan-edit tidak membuat salinan .bak")
endif()

# render runs the unfinished stages first and stops at the first one that cannot run here
# (transcribe: no whisper model in this test data folder).
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" render uji-cli --preview
                OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
if(rc EQUAL 0)
  message(FATAL_ERROR "render seharusnya gagal tanpa model whisper:\n${out}\n${err}")
endif()
expect_contains("${out}${err}" "Tahap transcribe gagal" "render dengan tahap yang belum selesai")

# ---------------------------------------------------------------- Fase 6: worklog, backup, clean, archive

run_ok("${TRAVELCUT}" --data-dir "${data}" worklog uji-cli di_lokasi 90 --catatan "hari pertama" --tanggal 2026-07-01)
expect_contains("${out}" "90 menit untuk di_lokasi dicatat" "worklog")
run_ok("${TRAVELCUT}" --data-dir "${data}" worklog uji-cli di_lokasi 30)
run_ok("${TRAVELCUT}" --data-dir "${data}" worklog uji-cli)
expect_contains("${out}" "di_lokasi           120" "worklog ringkasan")
expect_contains("${out}" "(2.0 jam)" "worklog ringkasan")
expect_contains("${out}" "Waktu proses mesin" "worklog ringkasan")
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" worklog uji-cli ngopi 10 ERROR_VARIABLE err RESULT_VARIABLE rc)
if(NOT rc EQUAL 2)
  message(FATAL_ERROR "langkah worklog yang salah seharusnya ditolak")
endif()
expect_contains("${err}" "Pilihan: rencana_rekam" "worklog langkah salah")
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" worklog uji-cli final 0 ERROR_VARIABLE err RESULT_VARIABLE rc)
expect_contains("${err}" "Menit harus lebih dari 0" "worklog menit salah")

# ---------------------------------------------------------------- Fase 10: schedule, status --tanggal, calendar, review

run_ok("${TRAVELCUT}" --data-dir "${data}" schedule uji-cli --trip-mulai 2026-07-01 --trip-selesai 2026-07-02 --tipe santai)
expect_contains("${out}" "Jadwal proyek uji-cli disimpan" "schedule")
expect_contains("${out}" "santai (Shorts saja)" "schedule")
expect_contains("${out}" "Rabu, 1 Juli 2026" "schedule")
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" schedule uji-cli --trip-selesai 2026-06-01
                ERROR_VARIABLE err RESULT_VARIABLE rc)
if(NOT rc EQUAL 2)
  message(FATAL_ERROR "trip selesai sebelum mulai seharusnya ditolak (${rc})")
endif()
expect_contains("${err}" "tidak boleh sebelum tanggal mulai" "schedule tanggal salah")
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" status uji-cli terjadwal ERROR_VARIABLE err RESULT_VARIABLE rc)
if(rc EQUAL 0)
  message(FATAL_ERROR "terjadwal tanpa tanggal seharusnya ditolak")
endif()
expect_contains("${err}" "--tanggal" "status terjadwal tanpa tanggal")
run_ok("${TRAVELCUT}" --data-dir "${data}" calendar --bulan 2026-07)
expect_contains("${out}" "Kalender 2026-07" "calendar")
expect_contains("${out}" "Bank video: 0" "calendar")
expect_contains("${out}" "trip: Uji CLI (trip santai)" "calendar")
expect_contains("${out}" "Pengingat:" "calendar")
run_ok("${TRAVELCUT}" --data-dir "${data}" calendar --json)
expect_contains("${out}" "\"work\"" "calendar --json")
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" calendar --bulan juli ERROR_VARIABLE err RESULT_VARIABLE rc)
if(NOT rc EQUAL 2)
  message(FATAL_ERROR "bulan yang salah seharusnya ditolak (${rc})")
endif()
run_ok("${TRAVELCUT}" --data-dir "${data}" review)
expect_contains("${out}" "Evaluasi 3 bulanan" "review")
run_ok("${TRAVELCUT}" --data-dir "${data}" review --seru lumayan --pertahankan "trip santai" --ubah "kurangi drone")
expect_contains("${out}" "disimpan" "review --seru")
expect_contains("${out}" "trip santai" "review --seru")
run_ok("${TRAVELCUT}" --data-dir "${data}" review)
expect_contains("${out}" "ubah: kurangi drone" "review daftar")
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" review --seru mungkin ERROR_VARIABLE err RESULT_VARIABLE rc)
if(NOT rc EQUAL 2)
  message(FATAL_ERROR "jawaban review yang salah seharusnya ditolak (${rc})")
endif()

# ---------------------------------------------------------------- Fase 11: Bank Musik

run_ok("${TRAVELCUT}" --data-dir "${data}" music list)
expect_contains("${out}" "Bank Musik masih kosong" "music list kosong")
set(inbox "${data}/music/inbox")
file(MAKE_DIRECTORY "${inbox}")
# 120 BPM: a short 880 Hz ping on every beat over a quiet 220 Hz tone (fictional song).
run_ok(ffmpeg -hide_banner -nostdin -y -loglevel error -f lavfi
       -i "aevalsrc='0.8*sin(2*PI*880*t)*exp(-40*mod(t,0.5))+0.1*sin(2*PI*220*t)':s=44100:d=12"
       -metadata "title=Ombak Contoh" -c:a libmp3lame "${inbox}/lagu-unduhan.mp3")
file(WRITE "${inbox}/lagu-unduhan.lisensi.txt" "Bukti lisensi (contoh fiktif)\n")
file(WRITE "${inbox}/bukan-lagu.mp3" "ini bukan audio")
execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 6)  # files younger than 5 s may still be copying
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" music import --tanpa-ai
                OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
if(NOT rc EQUAL 1)
  message(FATAL_ERROR "music import dengan file rusak seharusnya keluar dengan kode 1 (${rc})\n${out}${err}")
endif()
expect_contains("${out}" "1 lagu baru masuk Bank Musik" "music import")
expect_contains("${out}" "1 gagal" "music import")
expect_contains("${out}" "+ ombak-contoh" "music import")
if(NOT EXISTS "${data}/music/library/ombak-contoh.mp3" OR NOT EXISTS "${data}/music/library/ombak-contoh.lisensi.txt")
  message(FATAL_ERROR "lagu dan buktinya seharusnya pindah ke music/library/")
endif()
if(NOT EXISTS "${inbox}/gagal/bukan-lagu.mp3")
  message(FATAL_ERROR "file rusak seharusnya pindah ke music/inbox/gagal/")
endif()
run_ok("${TRAVELCUT}" --data-dir "${data}" music list)
expect_contains("${out}" "✖ ombak-contoh" "music list")
expect_contains("${out}" "120 BPM" "music list")
expect_contains("${out}" "lengkapi: sumber, jenis lisensi, URL halaman sumber, teks kredit" "music list")
run_ok("${TRAVELCUT}" --data-dir "${data}" music license ombak-contoh --sumber pixabay --lisensi "CC BY-NC 4.0"
       --url https://contoh.example/ombak --kredit "Ombak Contoh (contoh fiktif)")
expect_contains("${out}" "Lisensi lengkap" "music license")
expect_contains("${out}" "NonCommercial" "music license")
run_ok("${TRAVELCUT}" --data-dir "${data}" music edit ombak-contoh --mood pantai_ceria,energik --vokal tidak)
run_ok("${TRAVELCUT}" --data-dir "${data}" music list --json)
expect_contains("${out}" "\"usable\": true" "music list --json")
expect_contains("${out}" "\"moods_by\": \"pengguna\"" "music list --json")
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" music edit ombak-contoh --mood disko
                ERROR_VARIABLE err RESULT_VARIABLE rc)
if(NOT rc EQUAL 2)
  message(FATAL_ERROR "mood di luar daftar seharusnya ditolak (${rc})")
endif()
expect_contains("${err}" "tidak ada di daftar" "music edit mood salah")
run_ok("${TRAVELCUT}" --data-dir "${data}" music report --tanpa-ai)
expect_contains("${out}" "Saran lagu yang perlu dicari (dari daftar mood)" "music report")
expect_contains("${out}" "calm piano" "music report")

# ---------------------------------------------------------------- Fase 12: travelcut answer (mode tempel manual)

run_ok("${TRAVELCUT}" --data-dir "${data}" answer uji-cli)
expect_contains("${out}" "Tidak ada tugas Claude" "answer tanpa tugas")
set(manual "${data}/work/uji-cli/manual")
file(WRITE "${manual}/thumbnail_text-uji.prompt.md" "Buat teks thumbnail untuk video Kakak di pantai.\n")
file(WRITE "${manual}/thumbnail_text-uji.schema.json"
     "{\"type\":\"object\",\"required\":[\"texts\"],\"properties\":{\"texts\":{\"type\":\"array\",\"items\":{\"type\":\"string\"}}}}")
run_ok("${TRAVELCUT}" --data-dir "${data}" answer uji-cli)
expect_contains("${out}" "thumbnail_text-uji" "answer daftar")
expect_contains("${out}" "menunggu" "answer daftar")
file(WRITE "${manual}/thumbnail_text-uji.request.json" "{\"hash\":\"\",\"problems\":\"- Teks terlalu panjang.\\n\"}")
run_ok("${TRAVELCUT}" --data-dir "${data}" answer uji-cli)
expect_contains("${out}" "- Teks terlalu panjang." "answer daftar perbaikan")
file(REMOVE "${manual}/thumbnail_text-uji.request.json")
run_ok("${TRAVELCUT}" --data-dir "${data}" answer uji-cli thumbnail_text-uji --prompt)
expect_contains("${out}" "video Kakak di pantai" "answer --prompt")
file(WRITE "${WORK}/salah.txt" "Ini jawabannya: {\"teks\": 1}")
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" answer uji-cli thumbnail_text-uji "${WORK}/salah.txt"
                ERROR_VARIABLE err RESULT_VARIABLE rc)
if(NOT rc EQUAL 1)
  message(FATAL_ERROR "jawaban yang tidak sesuai schema seharusnya ditolak (${rc})")
endif()
expect_contains("${err}" "belum sesuai format" "answer salah")
expect_contains("${err}" "texts" "answer salah")
file(WRITE "${WORK}/jawaban.txt" "Tentu!\n```json\n{\"texts\": [\"PANTAI SERU\"]}\n```\nSemoga membantu.")
run_ok("${TRAVELCUT}" --data-dir "${data}" answer uji-cli thumbnail_text-uji "${WORK}/jawaban.txt")
expect_contains("${out}" "sesuai format dan tersimpan" "answer")
if(NOT EXISTS "${manual}/thumbnail_text-uji.answer.json")
  message(FATAL_ERROR "jawaban seharusnya tersimpan di manual/")
endif()
run_ok("${TRAVELCUT}" --data-dir "${data}" answer uji-cli)
expect_contains("${out}" "terjawab" "answer daftar terjawab")
run_ok("${TRAVELCUT}" --data-dir "${data}" answer uji-cli thumbnail_text-uji --lewati)
expect_contains("${out}" "model lokal" "answer --lewati")
run_ok("${TRAVELCUT}" --data-dir "${data}" answer uji-cli thumbnail_text-uji --tanya-lagi)
expect_contains("${out}" "ditanyakan ke Claude lagi" "answer --tanya-lagi")
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" answer uji-cli thumbnail_text-uji --prompt --lewati
                ERROR_VARIABLE err RESULT_VARIABLE rc)
if(NOT rc EQUAL 2)
  message(FATAL_ERROR "dua pilihan sekaligus seharusnya ditolak (${rc})")
endif()
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" answer uji-cli tidak_ada --prompt
                ERROR_VARIABLE err RESULT_VARIABLE rc)
if(NOT rc EQUAL 1)
  message(FATAL_ERROR "tugas yang tidak ada seharusnya ditolak (${rc})")
endif()

# ---------------------------------------------------------------- Fase 13: narasi, warna, brand

run_ok("${TRAVELCUT}" --data-dir "${data}" narration list uji-cli)
expect_contains("${out}" "Belum ada rekaman narasi" "narration list kosong")
# A 0.8 s "voice" (440 Hz) with hiss, as a phone would record it.
run_ok(ffmpeg -hide_banner -nostdin -y -loglevel error -f lavfi -i sine=frequency=440:duration=0.8
       -f lavfi -i anoisesrc=color=white:amplitude=0.02:duration=0.8 -filter_complex amix=inputs=2
       -c:a aac "${WORK}/suara.m4a")
run_ok("${TRAVELCUT}" --data-dir "${data}" narration import uji-cli "${WORK}/suara.m4a" --tempat intro
       --label sambutan)
expect_contains("${out}" "Narasi intro-1 tersimpan" "narration import")
if(NOT EXISTS "${data}/work/uji-cli/narration/intro-1.wav" OR NOT EXISTS "${data}/work/uji-cli/narration/intro-1.raw.m4a")
  message(FATAL_ERROR "rekaman asli dan hasil bersih seharusnya ada di work/uji-cli/narration/")
endif()
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" narration import uji-cli "${WORK}/suara.m4a"
                        --filter arnndn OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
if(NOT rc EQUAL 1)
  message(FATAL_ERROR "arnndn tanpa model seharusnya gagal (${rc})")
endif()
expect_contains("${err}" ".rnnn" "narration import arnndn")
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" narration place uji-cli intro-1
                OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
expect_contains("${out}" "Narasi intro-1 ditempatkan" "narration place")
expect_contains("${out}" "[narasi-intro-1]" "narration place")
run_ok("${TRAVELCUT}" --data-dir "${data}" narration list uji-cli)
expect_contains("${out}" "hook posisi" "narration list")
run_ok("${TRAVELCUT}" --data-dir "${data}" narration filter uji-cli intro-1 tanpa)
expect_contains("${out}" "filter tanpa" "narration filter")
run_ok("${TRAVELCUT}" --data-dir "${data}" narration delete uji-cli intro-1)
file(READ "${data}/work/uji-cli/edit_plan.panduan_keluarga.json" plan_json)
string(FIND "${plan_json}" "narasi-intro-1" found)
if(NOT found EQUAL -1)
  message(FATAL_ERROR "narration delete seharusnya juga menghapus segmennya dari rencana edit")
endif()

run_ok("${TRAVELCUT}" --data-dir "${data}" color uji-cli)
expect_contains("${out}" "Penyamaan warna: nyala" "color")
run_ok("${TRAVELCUT}" --data-dir "${data}" color uji-cli --mati --json)
expect_contains("${out}" "\"enabled\": false" "color --mati")

run_ok("${TRAVELCUT}" --data-dir "${data}" brand)
expect_contains("${out}" "Logo         – belum ada" "brand")
file(WRITE "${WORK}/Contoh-Bold.ttf" "bukan font sungguhan")
file(WRITE "${WORK}/hak-cipta.txt" "Hak cipta dilindungi. Dilarang dipakai tanpa izin.")
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" brand font "${WORK}/Contoh-Bold.ttf"
                        --lisensi "${WORK}/hak-cipta.txt" ERROR_VARIABLE err RESULT_VARIABLE rc)
if(NOT rc EQUAL 1)
  message(FATAL_ERROR "font tanpa lisensi bebas seharusnya ditolak (${rc})")
endif()
expect_contains("${err}" "Font ditolak" "brand font tanpa lisensi")
file(WRITE "${WORK}/OFL.txt" "This Font Software is licensed under the SIL Open Font License, Version 1.1.")
run_ok("${TRAVELCUT}" --data-dir "${data}" brand font "${WORK}/Contoh-Bold.ttf" --lisensi "${WORK}/OFL.txt")
expect_contains("${out}" "Contoh-Bold.ttf (SIL Open Font License)" "brand font")
run_ok("${TRAVELCUT}" --data-dir "${data}" brand --json)
expect_contains("${out}" "\"usable\": true" "brand --json")

run_ok("${TRAVELCUT}" --data-dir "${data}" backup uji-cli)
expect_contains("${out}" "Belum ada salinan cadangan" "backup status")
expect_contains("${out}" "baru punya 0 salinan" "backup status")
file(SHA256 "${WORK}/footage/IMG_0001.MP4" original_hash)
run_ok("${TRAVELCUT}" --data-dir "${data}" backup uji-cli --to "${WORK}/hdd1")
expect_contains("${out}" "2 file disalin" "backup")
expect_contains("${out}" "baru punya 1 salinan" "backup satu salinan")
file(SHA256 "${WORK}/hdd1/uji-cli/footage/IMG_0001.MP4" copy_hash)
file(SHA256 "${WORK}/footage/IMG_0001.MP4" after_hash)
if(NOT copy_hash STREQUAL original_hash OR NOT after_hash STREQUAL original_hash)
  message(FATAL_ERROR "salinan backup tidak sama dengan aslinya, atau aslinya berubah")
endif()
run_ok("${TRAVELCUT}" --data-dir "${data}" backup uji-cli --to "${WORK}/hdd2")
run_ok("${TRAVELCUT}" --data-dir "${data}" backup uji-cli --verifikasi)
expect_contains("${out}" "2 file cocok" "backup --verifikasi")
string(FIND "${out}" "baru punya" pos)
if(NOT pos EQUAL -1)
  message(FATAL_ERROR "dua salinan seharusnya tidak memberi peringatan:\n${out}")
endif()
file(WRITE "${WORK}/hdd2/uji-cli/footage/IMG_0001.MP4" "rusak")
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" backup uji-cli --verifikasi
                OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
expect_contains("${err}" "isinya berubah: footage/IMG_0001.MP4" "backup --verifikasi rusak")
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" backup uji-cli --to "${WORK}/footage"
                ERROR_VARIABLE err RESULT_VARIABLE rc)
expect_contains("${err}" "folder footage" "backup ke folder footage")

file(MAKE_DIRECTORY "${data}/work/uji-cli/proxy")
file(WRITE "${data}/work/uji-cli/proxy/a.mp4" "proxy")
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" clean uji-cli ERROR_VARIABLE err RESULT_VARIABLE rc)
if(rc EQUAL 0)
  message(FATAL_ERROR "clean proyek yang belum tayang seharusnya ditolak")
endif()
expect_contains("${err}" "belum berstatus tayang" "clean")
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" clean uji-cli --paksa OUTPUT_VARIABLE out RESULT_VARIABLE rc)
expect_contains("${out}" "Tidak ada yang dihapus" "clean tanpa konfirmasi")
run_ok("${TRAVELCUT}" --data-dir "${data}" clean uji-cli --paksa --ya)
expect_contains("${out}" "dibebaskan" "clean --ya")
if(EXISTS "${data}/work/uji-cli/proxy" OR NOT EXISTS "${WORK}/footage/IMG_0001.MP4")
  message(FATAL_ERROR "clean menghapus yang salah")
endif()

run_ok("${TRAVELCUT}" --data-dir "${data}" status uji-cli)
expect_contains("${out}" "Status proyek uji-cli: direkam" "status")
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" status uji-cli selesai ERROR_VARIABLE err RESULT_VARIABLE rc)
expect_contains("${err}" "Pilihan: rencana" "status salah")
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" check uji-cli OUTPUT_VARIABLE out ERROR_VARIABLE err
                RESULT_VARIABLE rc)
if(rc EQUAL 0)
  message(FATAL_ERROR "check tanpa video seharusnya gagal")
endif()
expect_contains("${err}" "belum dirender" "check tanpa render")
execute_process(COMMAND "${TRAVELCUT}" --data-dir "${data}" status uji-cli siap_upload ERROR_VARIABLE err RESULT_VARIABLE rc)
if(rc EQUAL 0)
  message(FATAL_ERROR "siap_upload tanpa pemeriksa kualitas seharusnya ditolak")
endif()
expect_contains("${err}" "travelcut check uji-cli" "status siap_upload")
if(NOT EXISTS "${data}/data/quality.yaml" OR NOT EXISTS "${data}/data/safe_zones.yaml")
  message(FATAL_ERROR "quality.yaml dan safe_zones.yaml tidak disalin ke folder data")
endif()
run_ok("${TRAVELCUT}" --data-dir "${data}" status uji-cli tayang)
expect_contains("${out}" "travelcut clean uji-cli" "status tayang")
file(READ "${data}/work/uji-cli/project.json" project_json)
expect_contains("${project_json}" "\"status\": \"tayang\"" "status tersimpan")

run_ok("${TRAVELCUT}" --data-dir "${data}" archive uji-cli --ya)
expect_contains("${out}" "Diarsipkan" "archive")
if(EXISTS "${data}/work/uji-cli" OR NOT EXISTS "${data}/archive/uji-cli/project.json")
  message(FATAL_ERROR "archive tidak memindahkan proyek")
endif()
run_ok("${TRAVELCUT}" --data-dir "${data}" archive uji-cli --pulihkan)
expect_contains("${out}" "kembali ke folder kerja" "archive --pulihkan")
if(NOT EXISTS "${data}/work/uji-cli/project.json" OR NOT EXISTS "${WORK}/footage/IMG_0001.MP4")
  message(FATAL_ERROR "archive --pulihkan tidak mengembalikan proyek")
endif()
