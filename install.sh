#!/usr/bin/env bash
# ==============================================================================
# Instalador Universal de WallFinder
# Soporta: Gentoo, Debian/Ubuntu/Mint, Arch, Fedora, openSUSE, Void, Alpine,
#          NixOS, FreeBSD y macOS (con sudo o doas cuando se requiere root).
# ==============================================================================

set -e

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" >/dev/null 2>&1 && pwd)"
BUILD_DIR="${PROJECT_ROOT}/build"

MODE="user"        # user (~/.local) | system (/usr/local) | deb | rpm | uninstall
INSTALL_DEPS=0
 custom_prefix=""

elevate_cmd() {
    if [ "$(id -u)" -eq 0 ]; then
        "$@"
    elif command -v sudo >/dev/null 2>&1; then
        sudo "$@"
    elif command -v doas >/dev/null 2>&1; then
        doas "$@"
    else
        echo " [ERROR] Se requieren permisos de superusuario (instala sudo/doas o ejecuta como root)." >&2
        exit 1
    fi
}

show_help() {
    cat <<EOF
WallFinder - Instalador Multi-Sistema

Uso: ./install.sh [opciones]

Opciones:
  --user            Instala para tu usuario actual en ~/.local (por defecto, sin root)
  --system          Instala para todo el sistema en /usr/local (usa sudo o doas)
  --prefix <ruta>   Instala en un prefijo personalizado
  --deps            Instala automáticamente las dependencias del sistema antes de compilar
  --deb             Genera un paquete instalable .deb (Debian / Ubuntu / Mint)
  --rpm             Genera un paquete instalable .rpm (Fedora / RHEL / openSUSE)
  --uninstall       Desinstala WallFinder limpiando todos sus archivos (usuario o sistema)
  -h, --help        Muestra esta ayuda
EOF
}

while [ $# -gt 0 ]; do
    case "$1" in
        --user)      MODE="user"; shift ;;
        --system)    MODE="system"; shift ;;
        --prefix)    MODE="custom"; custom_prefix="${2:-}"; shift 2 ;;
        --deps)      INSTALL_DEPS=1; shift ;;
        --deb)       MODE="deb"; shift ;;
        --rpm)       MODE="rpm"; shift ;;
        --uninstall) MODE="uninstall"; shift ;;
        -h|--help)   show_help; exit 0 ;;
        *)           echo " [ERROR] Opción desconocida: $1" >&2; show_help; exit 1 ;;
    esac
done

install_system_dependencies() {
    echo " [*] Detectando gestor de paquetes del sistema..."
    if command -v emerge >/dev/null 2>&1; then
        elevate_cmd emerge --ask=n --noreplace dev-build/cmake virtual/pkgconfig net-misc/curl media-libs/glfw dev-cpp/nlohmann_json
    elif command -v apt-get >/dev/null 2>&1; then
        elevate_cmd apt-get update
        elevate_cmd apt-get install -y build-essential cmake pkg-config libcurl4-openssl-dev libglfw3-dev nlohmann-json3-dev libgl1-mesa-dev
    elif command -v pacman >/dev/null 2>&1; then
        elevate_cmd pacman -S --needed --noconfirm base-devel cmake pkgconf curl glfw nlohmann-json
    elif command -v dnf >/dev/null 2>&1; then
        elevate_cmd dnf install -y gcc-c++ cmake pkgconf-pkg-config libcurl-devel glfw-devel json-devel mesa-libGL-devel
    elif command -v zypper >/dev/null 2>&1; then
        elevate_cmd zypper install -y gcc-c++ cmake pkg-config libcurl-devel glfw-devel nlohmann_json-devel Mesa-libGL-devel
    elif command -v xbps-install >/dev/null 2>&1; then
        elevate_cmd xbps-install -Sy base-devel cmake pkg-config libcurl-devel glfw-devel nlohmann-json MesaLib-devel
    elif command -v apk >/dev/null 2>&1; then
        elevate_cmd apk add build-base cmake pkgconf curl-dev glfw-dev nlohmann-json mesa-dev
    elif command -v pkg >/dev/null 2>&1; then
        elevate_cmd pkg install -y cmake pkgconf curl glfw nlohmann-json mesa-libs
    elif command -v brew >/dev/null 2>&1; then
        brew install cmake pkg-config curl glfw nlohmann-json
    else
        echo " [!] No se reconoció automáticamente el gestor de paquetes. Instala manualmente: cmake, curl, glfw3 y nlohmann-json." >&2
    fi
}

refresh_desktop_caches() {
    local prefix="$1"
    local run_as_root="$2"
    local app_dir="${prefix}/share/applications"
    local icon_dir="${prefix}/share/icons/hicolor"

    if command -v update-desktop-database >/dev/null 2>&1 && [ -d "${app_dir}" ]; then
        if [ "${run_as_root}" = "1" ]; then
            elevate_cmd update-desktop-database "${app_dir}" >/dev/null 2>&1 || true
        else
            update-desktop-database "${app_dir}" >/dev/null 2>&1 || true
        fi
    fi

    if command -v gtk-update-icon-cache >/dev/null 2>&1 && [ -d "${icon_dir}" ]; then
        if [ "${run_as_root}" = "1" ]; then
            elevate_cmd gtk-update-icon-cache -f -t "${icon_dir}" >/dev/null 2>&1 || true
        else
            gtk-update-icon-cache -f -t "${icon_dir}" >/dev/null 2>&1 || true
        fi
    fi

    # Refrescar caché de menú de aplicaciones en KDE Plasma 6 / 5 para el usuario actual
    if [ "${run_as_root}" = "0" ]; then
        if command -v kbuildsycoca6 >/dev/null 2>&1; then
            kbuildsycoca6 >/dev/null 2>&1 || true
        elif command -v kbuildsycoca5 >/dev/null 2>&1; then
            kbuildsycoca5 >/dev/null 2>&1 || true
        fi
    fi
}

uninstall_from_prefix() {
    local prefix="$1"
    local need_root="$2"
    local run_rm=()
    if [ "${need_root}" = "1" ]; then
        if [ "$(id -u)" -ne 0 ]; then
            if command -v sudo >/dev/null 2>&1; then run_rm=(sudo); elif command -v doas >/dev/null 2>&1; then run_rm=(doas); fi
        fi
    fi

    local removed=0
    if [ -f "${prefix}/bin/wallpaper_finder" ]; then
        "${run_rm[@]}" rm -f "${prefix}/bin/wallpaper_finder"
        removed=1
    fi
    if [ -d "${prefix}/share/wallpaper-finder" ]; then
        "${run_rm[@]}" rm -rf "${prefix}/share/wallpaper-finder"
        removed=1
    fi
    if [ -f "${prefix}/share/applications/wallfinder.desktop" ]; then
        "${run_rm[@]}" rm -f "${prefix}/share/applications/wallfinder.desktop"
        removed=1
    fi
    for sz in 16 24 32 48 64 128 256 512; do
        if [ -f "${prefix}/share/icons/hicolor/${sz}x${sz}/apps/wallfinder.png" ]; then
            "${run_rm[@]}" rm -f "${prefix}/share/icons/hicolor/${sz}x${sz}/apps/wallfinder.png"
            removed=1
        fi
    done
    if [ -f "${prefix}/share/icons/hicolor/scalable/apps/wallfinder.svg" ]; then
        "${run_rm[@]}" rm -f "${prefix}/share/icons/hicolor/scalable/apps/wallfinder.svg"
        removed=1
    fi

    if [ "${removed}" -eq 1 ]; then
        refresh_desktop_caches "${prefix}" "${need_root}"
        echo " [OK] Desinstalado correctamente de ${prefix}"
    fi
    return 0
}

if [ "${MODE}" = "uninstall" ]; then
    echo " [*] Buscando instalaciones de WallFinder..."
    uninstall_from_prefix "${HOME}/.local" "0"
    if [ -f "/usr/local/bin/wallpaper_finder" ] || [ -f "/usr/local/share/applications/wallfinder.desktop" ]; then
        uninstall_from_prefix "/usr/local" "1"
    fi
    echo " [OK] Proceso de desinstalación finalizado."
    exit 0
fi

if [ "${INSTALL_DEPS}" -eq 1 ]; then
    install_system_dependencies
fi

NPROCS="$(nproc 2>/dev/null || getconf _NPROCESSORS_ONLN 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 2)"

case "${MODE}" in
    user)
        TARGET_PREFIX="${HOME}/.local"
        cmake -B "${BUILD_DIR}" -S "${PROJECT_ROOT}" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="${TARGET_PREFIX}"
        cmake --build "${BUILD_DIR}" --target wallpaper_finder -j"${NPROCS}"
        cmake --install "${BUILD_DIR}" --prefix "${TARGET_PREFIX}"
        refresh_desktop_caches "${TARGET_PREFIX}" "0"
        echo ""
        echo "============================================================"
        echo " [OK] WallFinder instalado para tu usuario:"
        echo "   - Binario: ${TARGET_PREFIX}/bin/wallpaper_finder"
        echo "   - Menú:    Ya aparece como 'WallFinder' en tu lanzador de aplicaciones"
        echo "============================================================"
        case ":${PATH}:" in
            *":${TARGET_PREFIX}/bin:"*) ;;
            *) echo " [Nota] Si quieres lanzarlo por terminal como 'wallpaper_finder', añade ~/.local/bin a tu PATH." ;;
        esac
        ;;

    system)
        TARGET_PREFIX="/usr/local"
        cmake -B "${BUILD_DIR}" -S "${PROJECT_ROOT}" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="${TARGET_PREFIX}"
        cmake --build "${BUILD_DIR}" --target wallpaper_finder -j"${NPROCS}"
        elevate_cmd cmake --install "${BUILD_DIR}" --prefix "${TARGET_PREFIX}"
        refresh_desktop_caches "${TARGET_PREFIX}" "1"
        refresh_desktop_caches "${HOME}/.local" "0"
        echo ""
        echo "============================================================"
        echo " [OK] WallFinder instalado globalmente en ${TARGET_PREFIX}/bin/wallpaper_finder"
        echo "============================================================"
        ;;

    custom)
        if [ -z "${custom_prefix}" ]; then
            echo " [ERROR] Debes indicar una ruta tras --prefix" >&2
            exit 1
        fi
        cmake -B "${BUILD_DIR}" -S "${PROJECT_ROOT}" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="${custom_prefix}"
        cmake --build "${BUILD_DIR}" --target wallpaper_finder -j"${NPROCS}"
        cmake --install "${BUILD_DIR}" --prefix "${custom_prefix}"
        refresh_desktop_caches "${custom_prefix}" "0"
        echo " [OK] WallFinder instalado en ${custom_prefix}"
        ;;

    deb)
        cmake -B "${BUILD_DIR}" -S "${PROJECT_ROOT}" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
        cmake --build "${BUILD_DIR}" --target wallpaper_finder -j"${NPROCS}"
        (cd "${BUILD_DIR}" && cpack -G DEB)
        echo " [OK] Paquete .deb generado en ${BUILD_DIR}/:"
        ls -1 "${BUILD_DIR}"/*.deb
        echo " Instálalo con: sudo apt install ./build/$(basename "$(ls -1 "${BUILD_DIR}"/*.deb | head -n 1)")"
        ;;

    rpm)
        cmake -B "${BUILD_DIR}" -S "${PROJECT_ROOT}" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
        cmake --build "${BUILD_DIR}" --target wallpaper_finder -j"${NPROCS}"
        (cd "${BUILD_DIR}" && cpack -G RPM)
        echo " [OK] Paquete .rpm generado en ${BUILD_DIR}/"
        ;;
esac
