#!/usr/bin/env bash
# Integration test for tools/check_forbidden_files.sh using a throwaway git repository.
set -euo pipefail
checker="$1"
repo="$(mktemp -d)"
trap 'rm -rf "$repo"' EXIT
cd "$repo"
git init -q
git config user.email test@example.invalid
git config user.name test

expect() { # expect <ok|fail> <description>
  local want="$1" what="$2"
  if bash "$checker" >/dev/null 2>&1; then got=ok; else got=fail; fi
  if [[ "$got" != "$want" ]]; then
    echo "GAGAL: $what (diharapkan $want, hasil $got)" >&2
    exit 1
  fi
}

echo 'int main() {}' > main.cpp
echo 'KEY=example' > .env.example
git add main.cpp .env.example
expect ok "kode biasa dan .env.example"

for bad in "footage/IMG_0001.MOV" "musik.MP3" "models/ggml-base.bin" ".env" "config/.env.local" \
           "CLAUDE.md:Zone.Identifier" "work/p1/clips.json" "samples/a.txt" "web/dist/index.html"; do
  mkdir -p "$(dirname "$bad")"
  echo x > "$bad"
  git add -f "$bad"
  expect fail "$bad harus ditolak"
  git rm -q --cached "$bad"
  rm -f "$bad"
done

head -c $((5 * 1024 * 1024 + 1)) /dev/zero > big.dat
git add big.dat
expect fail "file > 5 MB harus ditolak"
git rm -q --cached big.dat

echo x > staged.wav
git add staged.wav
if bash "$checker" --staged >/dev/null 2>&1; then
  echo "GAGAL: --staged harus menolak staged.wav" >&2
  exit 1
fi
echo "OK"
