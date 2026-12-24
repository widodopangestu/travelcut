#!/usr/bin/env bash
# Rejects files that must never be committed: footage, audio, models, large files, secrets,
# Windows Zone.Identifier streams and anything from the user data folders.
#
#   tools/check_forbidden_files.sh            # all tracked files (CI)
#   tools/check_forbidden_files.sh --staged   # staged files (pre-commit hook)
set -euo pipefail

mode="all"
if [[ "${1:-}" == "--staged" ]]; then
  mode="staged"
fi

max_bytes=$((5 * 1024 * 1024))
media_ext='mp4|mov|mts|m2ts|avi|mkv|m4v|3gp|insv|lrv|thm|mxf|webm|mp3|wav|m4a|aac|flac|ogg|opus|wma|aif|aiff'
model_ext='bin|gguf|ggml|onnx|pt|pth|safetensors|ckpt|tflite|caffemodel|weights'
blocked_dirs='^(work|music|models|samples|brand|build|vcpkg_installed|web/dist|web/node_modules)/'

list_files() {
  if [[ "$mode" == "staged" ]]; then
    git diff --cached --name-only --diff-filter=ACMR -z
  else
    git ls-files -z
  fi
}

# Works with bash 3.2 (macOS): no mapfile and no ${var,,}. The list goes through a file so that a
# failing git command stops the check instead of looking like an empty list.
list="$(mktemp)"
trap 'rm -f "$list"' EXIT
list_files > "$list"
shopt -s nocasematch

problems=0
report() {
  echo "DITOLAK: $1 ($2)" >&2
  problems=$((problems + 1))
}

count=0
while IFS= read -r -d '' f; do
  count=$((count + 1))
  base="${f##*/}"
  if [[ "$base" =~ \.(${media_ext})$ ]]; then
    report "$f" "file video/audio tidak boleh masuk repo"
  elif [[ "$base" =~ \.(${model_ext})$ ]]; then
    report "$f" "file model tidak boleh masuk repo"
  elif [[ "$base" == ".env" || ( "$base" == .env.* && "$base" != ".env.example" ) ]]; then
    report "$f" "file rahasia .env tidak boleh masuk repo"
  elif [[ "$f" == *:Zone.Identifier || "$base" == *zone.identifier ]]; then
    report "$f" "file Zone.Identifier dari Windows tidak boleh masuk repo"
  elif [[ "$f" =~ $blocked_dirs ]]; then
    report "$f" "folder data pengguna atau hasil build tidak boleh masuk repo"
  elif [[ -f "$f" ]]; then
    size=$(wc -c < "$f")
    if (( size > max_bytes )); then
      report "$f" "lebih dari 5 MB"
    fi
  fi
done < "$list"

if (( problems > 0 )); then
  echo "Ada $problems file terlarang. Keluarkan dari commit (git rm --cached <file>) dan pastikan .gitignore benar." >&2
  exit 1
fi
echo "Pemeriksaan file terlarang: aman (${count} file diperiksa)."
