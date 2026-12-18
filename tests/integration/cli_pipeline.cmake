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
