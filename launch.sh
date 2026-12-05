#!/usr/bin/env bash
# Builds if needed, then starts the app.
set -euo pipefail
cd "$(dirname "$0")"
find_exe(){ find build -type f -name 'ASH Studio 45 Native' -perm -u+x 2>/dev/null | head -n1 || true; }
exe="$(find_exe)"
if [ -z "$exe" ]; then bash build.sh; exe="$(find_exe)"; fi
[ -n "$exe" ] || { echo "Executable not found after build" >&2; exit 1; }
exec "$exe" "$@"
