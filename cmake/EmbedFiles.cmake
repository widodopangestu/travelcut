# Embed a directory of text files into a generated C++ source file.
#
# travelcut_embed_dir(<target> FUNCTION <name> DIR <dir> OUTPUT <file.cpp>)
# generates `std::span<const tc::EmbeddedFile> tc::embedded::<name>()` whose entries
# have paths relative to <dir> (always with forward slashes).

set(_TRAVELCUT_EMBED_SCRIPT "${CMAKE_CURRENT_LIST_DIR}/EmbedFilesScript.cmake")

function(travelcut_embed_dir target)
  cmake_parse_arguments(ARG "" "FUNCTION;DIR;OUTPUT" "" ${ARGN})
  file(GLOB_RECURSE _files CONFIGURE_DEPENDS LIST_DIRECTORIES false "${ARG_DIR}/*")
  list(SORT _files)
  set(_list_file "${CMAKE_CURRENT_BINARY_DIR}/${ARG_FUNCTION}.files.txt")
  file(WRITE "${_list_file}" "")
  foreach(_f IN LISTS _files)
    file(APPEND "${_list_file}" "${_f}\n")
  endforeach()
  add_custom_command(
    OUTPUT "${ARG_OUTPUT}"
    COMMAND "${CMAKE_COMMAND}"
            "-DLIST_FILE=${_list_file}"
            "-DBASE_DIR=${ARG_DIR}"
            "-DFUNCTION=${ARG_FUNCTION}"
            "-DOUTPUT=${ARG_OUTPUT}"
            -P "${_TRAVELCUT_EMBED_SCRIPT}"
    DEPENDS ${_files} "${_list_file}" "${_TRAVELCUT_EMBED_SCRIPT}"
    COMMENT "Embedding ${ARG_DIR} as tc::embedded::${ARG_FUNCTION}()"
    VERBATIM)
  target_sources(${target} PRIVATE "${ARG_OUTPUT}")
endfunction()
