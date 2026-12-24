#!/usr/bin/env bash
# Installs a pre-commit hook that runs the forbidden-file checker on staged files.
set -euo pipefail
root="$(git rev-parse --show-toplevel)"
hook="$root/.git/hooks/pre-commit"
cat > "$hook" <<'EOF'
#!/usr/bin/env bash
exec "$(git rev-parse --show-toplevel)/tools/check_forbidden_files.sh" --staged
EOF
chmod +x "$hook"
echo "Hook pre-commit terpasang: file terlarang akan ditolak sebelum commit."
