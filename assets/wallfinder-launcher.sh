#!/usr/bin/env bash
# ==============================================================================
# Lanzador portátil para WallFinder (sin rutas absolutas fijas de usuario)
# ==============================================================================
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" >/dev/null 2>&1 && pwd)"
APP_DIR="$(cd "${SCRIPT_DIR}/.." >/dev/null 2>&1 && pwd)"
BIN="${APP_DIR}/build/wallpaper_finder"

cd "${APP_DIR}" || exit 1

if [ ! -x "${BIN}" ]; then
    exec "${APP_DIR}/run.sh" "$@"
else
    exec "${BIN}" "$@"
fi
