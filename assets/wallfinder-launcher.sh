#!/usr/bin/env bash
# ==============================================================================
# Lanzador portátil para WallFinder (sin rutas absolutas fijas de usuario)
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" >/dev/null 2>&1 && pwd)"
APP_DIR="$(cd "${SCRIPT_DIR}/.." >/dev/null 2>&1 && pwd)"
BIN="${APP_DIR}/build/wallpaper_finder"

cd "${APP_DIR}" || exit 1

if [ -x "${BIN}" ]; then
    exec "${BIN}" "$@"
elif [ -x "${HOME:-}/.local/bin/wallpaper_finder" ]; then
    exec "${HOME}/.local/bin/wallpaper_finder" "$@"
elif command -v wallpaper_finder >/dev/null 2>&1; then
    exec wallpaper_finder "$@"
else
    exec "${APP_DIR}/run.sh" "$@"
fi
